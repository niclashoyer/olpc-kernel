/*
 * Driver for the OLPC XO-1.75 Embedded Controller.
 *
 * Copyright (C) 2010 One Laptop per Child Foundation.
 *
 * Licensed under the GPL v2 or later.
 */

#undef INCLUDE_EC_KBD

#include <linux/delay.h>
#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/serio.h>
#include <linux/ctype.h>
#include <linux/olpc-ec-1-75.h>
#include <linux/pxa2xx_ssp.h>
#include <linux/sched.h>
#include <linux/power_supply.h>
#include <linux/debugfs.h>
#include <linux/input.h>

#include <plat/mfp.h>
#include <mach/olpc-xo-1-75.h>
#include <asm/errno.h>

#define DRIVER_NAME "olpc-ec-1.75"

#define CHAN_SWITCH		1
#define CHAN_CMD_RESP		2
#define CHAN_KEYBOARD		3
#define CHAN_TOUCHPAD		4
#define CHAN_EVENT		5
#define CHAN_DEBUG		6
#define CHAN_CMD_ERROR		7

#define EC_CMD_LEN		8
#define EC_MAX_RESP_LEN		8

#define LOG_BUF_SIZE		127

#define CMD_STATE_IDLE			0
#define CMD_STATE_WAITING_FOR_SWITCH	1
#define CMD_STATE_CMD_IN_TX_FIFO	2
#define CMD_STATE_CMD_SENT		3
#define CMD_STATE_RESP_RECEIVED		4
#define CMD_STATE_ERROR_RECEIVED	5

struct olpc_ec_1_75 {
	void __iomem *base;

	int ssp_irq;

	/*
	 * GPIOs for ACK and CMD signals.
	 */
	int gpio_ack;
	int gpio_cmd;

	/*
	 * GPIO for the EC's wakeup signal, and a place
	 * to save pin config when enabling wakeups.
	 */
	int gpio_ecirq;
	unsigned long save_ecirq_mfpr;

	/*
	 * Receive state machine state.
	 */
	int channel;
	int pkts_to_ignore;

	/*
	 * Command handling related state.
	 */
	struct mutex cmd_mutex;
	int cmd_state;
	wait_queue_head_t cmd_state_change_wait;
	u8 cmd[EC_CMD_LEN];
	int expected_resp_len;
	u8 resp[EC_MAX_RESP_LEN];
	int resp_len;

#ifdef INCLUDE_EC_KBD
	/*
	 * Keyboard handling.
	 */
	struct mutex kb_mutex;
	struct serio *kb_serio;
	u8 kb_tx_queue[16];
	int kb_tx_bytes;
	struct work_struct kb_tx_work;

	/*
	 * Touchpad handling.
	 */
	struct mutex pad_mutex;
	struct serio *pad_serio;
	u8 pad_tx_queue[16];
	int pad_tx_bytes;
	struct work_struct pad_tx_work;
#endif

	/*
	 * Battery/AC
	 */
	struct work_struct battery_status_changed_work;
	struct work_struct ac_status_changed_work;
	struct work_struct ols_report_low;
	struct work_struct ols_report_high;

	/*
	 * Power button.
	 */
	struct input_dev *pwrbtn;

	/*
	 * Debug handling.
	 */
	char logbuf[LOG_BUF_SIZE + 1];
	int logbuf_len;

	/*
	 * debugfs interface.
	 */
	struct olpc_ec_1_75_debugfs *ecd;
};

static void (*ols_callback)(unsigned int);
static DEFINE_SPINLOCK(ols_callback_lock);

static void invoke_ols_callback(unsigned int is_low)
{
	void (*cbk)(unsigned int);
	
	spin_lock(&ols_callback_lock);
	cbk = ols_callback;
	spin_unlock(&ols_callback_lock);

	if (cbk)
		cbk(is_low);
}

static void ols_report_low(struct work_struct *work)
{
	invoke_ols_callback(1);
}

static void ols_report_high(struct work_struct *work)
{
	invoke_ols_callback(0);
}


void olpc_register_ols_callback(void (*f)(unsigned int))
{
	spin_lock(&ols_callback_lock);
	ols_callback = f;
	spin_unlock(&ols_callback_lock);
}
EXPORT_SYMBOL_GPL(olpc_register_ols_callback);

void olpc_deregister_ols_callback(void)
{
	spin_lock(&ols_callback_lock);
	ols_callback = NULL;
	spin_unlock(&ols_callback_lock);
}
EXPORT_SYMBOL_GPL(olpc_deregister_ols_callback);

/*
 * Must not be run from IRQ context, because power_supply_get_by_name
 * interacts with klists which take spinlocks without disabling IRQs.
 */
static void battery_status_changed(struct work_struct *work)
{
	struct power_supply *psy = power_supply_get_by_name("olpc-battery");

	if (psy) {
		power_supply_changed(psy);
		put_device(psy->dev);
	}
}

/*
 * Must not be run from IRQ context, because power_supply_get_by_name
 * interacts with klists which take spinlocks without disabling IRQs.
 */
static void ac_status_changed(struct work_struct *work)
{
	struct power_supply *psy = power_supply_get_by_name("olpc-ac");

	if (psy) {
		power_supply_changed(psy);
		put_device(psy->dev);
	}
}

static void olpc_ec_1_75_flush_logbuf(struct olpc_ec_1_75 *ec)
{
	ec->logbuf[ec->logbuf_len] = 0;
	ec->logbuf_len = 0;

	printk(KERN_DEBUG DRIVER_NAME ": got debug string [%s]\n", ec->logbuf);
}

static void olpc_ec_1_75_strobe_ack(struct olpc_ec_1_75 *ec)
{
	gpio_set_value(ec->gpio_ack, 1);
	udelay(1);
	gpio_set_value(ec->gpio_ack, 0);
}

static void
olpc_ec_1_75_received_pkt(struct olpc_ec_1_75 *ec, u8 channel, u8 byte)
{
	int i;

	// the EC zero-fills the fifo when expecting our command,
	// and we toss them as we read them.
	if (channel == 0) {
		ec->pkts_to_ignore--;
		if (ec->pkts_to_ignore == 0) {
			ec->cmd_state = CMD_STATE_CMD_SENT;
			wake_up(&ec->cmd_state_change_wait);
			olpc_ec_1_75_strobe_ack(ec);
		}
		return;
	}

	switch (channel) {

	case CHAN_SWITCH:
		if (ec->cmd_state == CMD_STATE_WAITING_FOR_SWITCH) {
			for (i = 0; i < EC_CMD_LEN; i++)
				writel(ec->cmd[i], ec->base + SSDR);
		} else {
			printk(KERN_ERR DRIVER_NAME ": SWITCH packet "
					"received but no command pending\n");

			/*
			 * Queue a dummy echo command.
			 */
			writel(0x52, ec->base + SSDR);
			for (i = 1; i < EC_CMD_LEN; i++)
				writel(0, ec->base + SSDR);
		}
		gpio_set_value(ec->gpio_cmd, 0);
		ec->cmd_state = CMD_STATE_CMD_IN_TX_FIFO;
		ec->pkts_to_ignore = 4;
		break;

	case CHAN_CMD_RESP:
		if (ec->cmd_state == CMD_STATE_CMD_SENT) {
			if (ec->resp_len < sizeof(ec->resp))
				ec->resp[ec->resp_len++] = byte;

			if (ec->resp_len == ec->expected_resp_len) {
				ec->cmd_state = CMD_STATE_RESP_RECEIVED;
				wake_up(&ec->cmd_state_change_wait);
			}
		}
		break;
	case CHAN_CMD_ERROR:
		if (ec->cmd_state == CMD_STATE_CMD_SENT) {
			ec->resp[0] = byte;
			ec->resp_len = 1;
			ec->cmd_state = CMD_STATE_ERROR_RECEIVED;
			wake_up(&ec->cmd_state_change_wait);
		}
		break;

#ifdef INCLUDE_EC_KBD
	case CHAN_KEYBOARD:
		serio_interrupt(ec->kb_serio, byte, 0);
		break;

	case CHAN_TOUCHPAD:
		serio_interrupt(ec->pad_serio, byte, 0);
		break;
#else
	case CHAN_KEYBOARD:
	case CHAN_TOUCHPAD:
		printk(KERN_WARNING DRIVER_NAME ": EC-connected kbd/tpad not supported\n");
		break;

#endif

	case CHAN_EVENT:
		printk(KERN_DEBUG DRIVER_NAME ": got event %.2x\n", byte);
		switch (byte) {

		case EVENT_BATTERY_ERROR:
		case EVENT_BATTERY_SOC_CHANGE:
		case EVENT_BATTERY_STATUS:
		case EVENT_BATTERY_CRITICAL:
			schedule_work(&ec->battery_status_changed_work);
			break;

		case EVENT_AC_CHANGE:
			schedule_work(&ec->ac_status_changed_work);
			break;

		case EVENT_OLS_LOW_LIMIT:
			schedule_work(&ec->ols_report_low);
			break;

		case EVENT_OLS_HIGH_LIMIT:
			schedule_work(&ec->ols_report_high);
			break;

		case EVENT_POWER_PRESSED:
			input_report_key(ec->pwrbtn, KEY_POWER, 1);
			input_sync(ec->pwrbtn);
			input_report_key(ec->pwrbtn, KEY_POWER, 0);
			input_sync(ec->pwrbtn);

		case EVENT_POWER_PRESS_WAKE:
			// this is a bit of a hack.  this causes
			// power/wakeup_count for the olpc-ec driver
			// to increment _only_ for power button wakeups.
			// other events (battery/ac) will cause wakeups
			// but won't be counted.
			pm_wakeup_event(ec->pwrbtn->dev.parent, 1000);
		    	break;
		}
		break;

	case CHAN_DEBUG:
		if (byte == '\n') {
			olpc_ec_1_75_flush_logbuf(ec);
		} else if (isprint(byte)) {
			ec->logbuf[ec->logbuf_len++] = byte;
			if (ec->logbuf_len == LOG_BUF_SIZE)
				olpc_ec_1_75_flush_logbuf(ec);
		}
		break;

	default:
		printk(KERN_WARNING DRIVER_NAME ": got packet for unknown "
				    "channel: %d, %.2x\n", channel, byte);
		break;
	}

	/* These bytes will be clocked out of the
	 * TX FIFO when the next packet is received.
	 */
	writel(0, ec->base + SSDR);
	writel(0, ec->base + SSDR);

	olpc_ec_1_75_strobe_ack(ec);

}

static irqreturn_t olpc_ec_1_75_ssp_handler(int irq, void *dev_id)
{
	struct olpc_ec_1_75 *ec;
	u32 sssr;
	u8 channel, byte;

	ec = dev_id;
	sssr = readl(ec->base + SSSR);

	if (sssr & SSSR_TUR) {
		printk(KERN_WARNING DRIVER_NAME ": SSP reports TX underrun\n");
		writel(SSSR_TUR, ec->base + SSSR);
	}

	if (sssr & SSSR_ROR) {
		printk(KERN_WARNING DRIVER_NAME ": SSP reports RX overrun\n");
		writel(SSSR_ROR, ec->base + SSSR);
	}

	if (!(sssr & SSSR_RNE)) {
		printk(KERN_WARNING DRIVER_NAME ": received interrupt "
				    "without data waiting\n");
		return IRQ_NONE;
	}

	/* the fifo threshold is set to two, so there are (at least)
	 * two bytes available.  don't read more.
	 */
	channel = readl(ec->base + SSDR);
	byte = readl(ec->base + SSDR);

	olpc_ec_1_75_received_pkt(ec, channel, byte);

	return IRQ_HANDLED;
}

static irqreturn_t olpc_ec_1_75_ecirq_handle(int irq, void *dev_id)
{
	printk(KERN_DEBUG "got ec irq\n");
	return IRQ_HANDLED;
}

static int
olpc_ec_1_75_cmd(void *cookie, u8 *cmd, u8 *resp, int resp_len)
{
	struct olpc_ec_1_75 *ec = cookie;
	int ret;

	if (resp_len > sizeof(ec->resp))
		return -EOVERFLOW;

	mutex_lock(&ec->cmd_mutex);

	if (ec->cmd_state != CMD_STATE_IDLE) {
		if (printk_ratelimit())
			printk(KERN_ERR DRIVER_NAME ": failing command "
					"because of prior EC protocol error\n");
		mutex_unlock(&ec->cmd_mutex);
		return -EIO;
	}

	ec->cmd_state = CMD_STATE_WAITING_FOR_SWITCH;
	memcpy(ec->cmd, cmd, EC_CMD_LEN);
	ec->expected_resp_len = resp_len;
	ec->resp_len = 0;

	gpio_set_value(ec->gpio_cmd, 1);

	wait_event_timeout(ec->cmd_state_change_wait,
			   ec->cmd_state >= CMD_STATE_CMD_SENT,
			   msecs_to_jiffies(10000));

	if (ec->cmd_state < CMD_STATE_CMD_SENT) {
		printk(KERN_ERR DRIVER_NAME ": EC protocol error: %s\n",
			(ec->cmd_state == CMD_STATE_WAITING_FOR_SWITCH) ?
				"timeout waiting for SWITCH" :
			(ec->cmd_state == CMD_STATE_CMD_IN_TX_FIFO) ?
				"timeout waiting for command to transmit" :
				"unknown error");
		mutex_unlock(&ec->cmd_mutex);
		return -EIO;
	}

	if (resp_len)
		wait_event_timeout(ec->cmd_state_change_wait,
				   ec->cmd_state == CMD_STATE_RESP_RECEIVED ||
				   ec->cmd_state == CMD_STATE_ERROR_RECEIVED,
				   msecs_to_jiffies(10000));

	ret = 0;
	if (resp_len && ec->cmd_state < CMD_STATE_RESP_RECEIVED) {
		printk(KERN_ERR DRIVER_NAME ": command 0x%.2x returned "
				 "fewer bytes (%d) than expected (%d)\n",
				 cmd[0], ec->resp_len, resp_len);
		ret = -ETIMEDOUT;
	}

	if (ec->cmd_state == CMD_STATE_ERROR_RECEIVED) {
		/* EC-provided error is in the single response byte */
		ret = -EREMOTEIO;
	}

	if (ec->resp_len) {
		memcpy(resp, ec->resp,
			(ec->resp_len > resp_len) ? resp_len : ec->resp_len);
	}

	ec->cmd_state = CMD_STATE_IDLE;

	mutex_unlock(&ec->cmd_mutex);

	return ret;
}

#ifdef INCLUDE_EC_KBD
static void olpc_ec_1_75_kb_tx(struct work_struct *work)
{
	struct olpc_ec_1_75 *ec;

	ec = container_of(work, struct olpc_ec_1_75, kb_tx_work);

	mutex_lock(&ec->kb_mutex);

	while (ec->kb_tx_bytes) {
		u8 cmd[8];
		int tosend;

		tosend = ec->kb_tx_bytes;
		if (tosend > 5)
			tosend = 5;

		cmd[0] = 0x46;
		cmd[1] = tosend;
		cmd[2] = 0;
		cmd[3] = ec->kb_tx_queue[0];
		cmd[4] = ec->kb_tx_queue[1];
		cmd[5] = ec->kb_tx_queue[2];
		cmd[6] = ec->kb_tx_queue[3];
		cmd[7] = ec->kb_tx_queue[4];

		olpc_xo_1_75_ec_cmd(cmd, NULL, 0);

		ec->kb_tx_bytes -= tosend;
		memmove(ec->kb_tx_queue, ec->kb_tx_queue + tosend,
			ec->kb_tx_bytes);
	}

	mutex_unlock(&ec->kb_mutex);
}

#ifdef NEEDED
static int olpc_ec_1_75_kb_write(struct serio *serio, unsigned char c)
{
	struct olpc_ec_1_75 *ec = serio->port_data;
	int ret = 0;

	mutex_lock(&ec->kb_mutex);

	if (ec->kb_tx_bytes < sizeof(ec->kb_tx_queue)) {
		ec->kb_tx_queue[ec->kb_tx_bytes] = c;
		ec->kb_tx_bytes++;

		schedule_work(&ec->kb_tx_work);
	} else {
		ret = -EAGAIN;
	}

	mutex_unlock(&ec->kb_mutex);

	return ret;
}
#endif

static void olpc_ec_1_75_tpad_tx(struct work_struct *work)
{
	struct olpc_ec_1_75 *ec;

	ec = container_of(work, struct olpc_ec_1_75, pad_tx_work);

	mutex_lock(&ec->pad_mutex);

	while (ec->pad_tx_bytes) {
		u8 cmd[8];
		int tosend;

		tosend = ec->pad_tx_bytes;
		if (tosend > 5)
			tosend = 5;

		cmd[0] = 0x47;
		cmd[1] = tosend;
		cmd[2] = 0;
		cmd[3] = ec->pad_tx_queue[0];
		cmd[4] = ec->pad_tx_queue[1];
		cmd[5] = ec->pad_tx_queue[2];
		cmd[6] = ec->pad_tx_queue[3];
		cmd[7] = ec->pad_tx_queue[4];

		olpc_xo_1_75_ec_cmd(cmd, NULL, 0);

		ec->pad_tx_bytes -= tosend;
		memmove(ec->pad_tx_queue, ec->pad_tx_queue + tosend,
			ec->pad_tx_bytes);
	}

	mutex_unlock(&ec->pad_mutex);
}

static int olpc_ec_1_75_tpad_write(struct serio *serio, unsigned char c)
{
	struct olpc_ec_1_75 *ec = serio->port_data;
	int ret = 0;

	mutex_lock(&ec->pad_mutex);

	if (ec->pad_tx_bytes < sizeof(ec->pad_tx_queue)) {
		ec->pad_tx_queue[ec->pad_tx_bytes] = c;
		ec->pad_tx_bytes++;

		schedule_work(&ec->pad_tx_work);
	} else {
		ret = -EAGAIN;
	}

	mutex_unlock(&ec->pad_mutex);

	return ret;
}
#endif

/*
 * debugfs support for "generic commands", to allow sending
 * arbitrary EC commands from user programs
 */

#define EC_MAX_CMD_ARGS (5 + 1)   // cmd byte + 5 args
#define EC_MAX_CMD_REPLY (8)
static unsigned char ec_resp[EC_MAX_CMD_REPLY];
static unsigned int ec_resp_bytes;

static ssize_t ec_gen_write(struct file *file, const char __user *buf,
			size_t size, loff_t *ppos)
{
	int i, m;
	unsigned char ec_cmd[EC_MAX_CMD_ARGS];
	unsigned int ec_cmd_int[EC_MAX_CMD_ARGS];
	char cmdbuf[64];
	int ec_cmd_bytes;

	size = simple_write_to_buffer(cmdbuf, sizeof(cmdbuf), ppos, buf, size);

	m = sscanf(cmdbuf, "%x:%u %x %x %x %x %x", &ec_cmd_int[0],
		&ec_resp_bytes,
		&ec_cmd_int[1], &ec_cmd_int[2], &ec_cmd_int[3],
		&ec_cmd_int[4], &ec_cmd_int[5]);
	if (m <= 0 || ec_resp_bytes > EC_MAX_CMD_REPLY) {
		printk(KERN_DEBUG DRIVER_NAME
			": bad ec cmd:  cmd:response-count [arg1 [arg2 ...]]\n");
		return -EINVAL;
	}

	// convert scanf'd ints to char
	for (i = 0; i < EC_MAX_CMD_ARGS; i++)
		ec_cmd[i] = ec_cmd_int[i];

	ec_cmd_bytes = m - 2;

	printk(KERN_DEBUG DRIVER_NAME
		": cmd 0x%02x with %d args %02x %02x %02x %02x %02x, want %d returns\n",
		ec_cmd[0], ec_cmd_bytes, ec_cmd[1], ec_cmd[2], ec_cmd[3],
		ec_cmd[4], ec_cmd[5], ec_resp_bytes);

	olpc_ec_cmd((unsigned char)ec_cmd[0],
		(ec_cmd_bytes == 0) ? NULL : &ec_cmd[1], ec_cmd_bytes,
		ec_resp, ec_resp_bytes);

	printk(KERN_DEBUG DRIVER_NAME ": response "
		"%02x %02x %02x %02x %02x %02x %02x %02x (%d bytes expected)\n",
		ec_resp[0], ec_resp[1], ec_resp[2], ec_resp[3],
		ec_resp[4], ec_resp[5], ec_resp[6], ec_resp[7], ec_resp_bytes);

	return size;
}
 
static ssize_t ec_gen_read(struct file *file, char __user *buf,
			size_t size, loff_t *ppos)
{
	unsigned int i, r;
	char *rp;
	char respbuf[64];

	rp = respbuf;
	rp += sprintf(rp, "%02x", ec_resp[0]);
	for (i = 1; i < ec_resp_bytes; i++)
		rp += sprintf(rp, ", %02x", ec_resp[i]);
	rp += sprintf(rp, "\n");

	r = rp - respbuf;

	return simple_read_from_buffer(buf, size, ppos, respbuf, r);
}
 
 
/*
 * debugfs interface
 */
struct olpc_ec_1_75_debugfs {

	struct dentry *ec_debugfs_dir;

};

static struct file_operations ec_debugfs_genops = {
	.owner	 = THIS_MODULE,
	.write	 = ec_gen_write,
	.read	 = ec_gen_read,
};

char ec_debugfs_help_text[] = 
	"generic write:   CC:N A A A A ...\n"
	" CC is the (hex) command, N is the (optional) count of expected\n"
	" reply bytes, and A A A A are optional (hex) arguments.\n"
	"generic read:  will show hex reply bytes, *whether or not* they\n"
	" came from the immediately previous command\n";

struct debugfs_blob_wrapper ec_debugfs_help = {
	ec_debugfs_help_text,
	sizeof(ec_debugfs_help_text)
};

static void setup_debugfs(struct olpc_ec_1_75 *ec)
{

	struct olpc_ec_1_75_debugfs *ecd;

	ecd = kzalloc(sizeof(*ecd), GFP_KERNEL);
	if (ecd == NULL)
		return;

	ec->ecd = ecd;

	ecd->ec_debugfs_dir = debugfs_create_dir("olpc-ec", 0);
	if (ecd->ec_debugfs_dir == ERR_PTR(-ENODEV))
		return;

	debugfs_create_file("generic", 0600,
					ecd->ec_debugfs_dir, ecd,
					&ec_debugfs_genops);

	debugfs_create_blob("help", 0444, ecd->ec_debugfs_dir,
					&ec_debugfs_help);

}

static void cleanup_debugfs(struct olpc_ec_1_75_debugfs *ecd)
{
	if (ecd->ec_debugfs_dir)
		debugfs_remove_recursive(ecd->ec_debugfs_dir);
}


// Note!  board-id and platform_detect came from OFW on
// XO-1/XO-1.5, and should really do so again.  Then it can be
// retrieved from olpc-xo-1.75.c, which initializes _much_
// earlier.
static u32 __init get_board_revision(void)
{
	__s16 rev;
	int ret;

	ret = olpc_ec_cmd(CMD_READ_BOARD_ID, NULL, 0, (void *)&rev, 2);
	if (ret) {
		printk(KERN_ERR DRIVER_NAME ": failed to get board id\n");
		return 0;
	}
	return (le16_to_cpu(rev) << 4) | 8;
}

static void __init platform_detect(void)
{
	olpc_platform_info.boardrev = get_board_revision();

	if (olpc_platform_info.boardrev) {

		olpc_platform_info.flags |= OLPC_F_PRESENT|OLPC_F_DCON;

		/* all 1.75 machines have a DCON, but not all have the
		 * RAM to store the frozen screen.  */
		switch (olpc_platform_info.boardrev >> 4) {
		case 0x1a1: case 0x1a2: case 0x1a3: case 0x1b2: case 0x1b3:
			olpc_platform_info.flags |= OLPC_F_NO_DCON_RAM;
		}
	}


	/* get the EC revision */
	olpc_ec_cmd(CMD_GET_API_VERSION, NULL, 0,
			(unsigned char *) &olpc_platform_info.ecver, 1);

	printk(KERN_INFO "OLPC board revision %s%X (EC api %x)\n",
			((olpc_platform_info.boardrev & 0xf) < 8) ? "pre" : "",
			olpc_platform_info.boardrev >> 4,
			olpc_platform_info.ecver);
}


static void olpc_ec_1_75_init_regs(struct olpc_ec_1_75 *ec)
{

	mfp_write(ec->gpio_ecirq, 0xc1);  // FIXME should be unncessary after OFW fix

	gpio_direction_output(ec->gpio_ack, 0);
	gpio_direction_output(ec->gpio_cmd, 0);

	gpio_direction_input(ec->gpio_ecirq);

	writel(0x00000007, APB_VIRT_BASE + 0x015058);
	writel(0x00000003, APB_VIRT_BASE + 0x015058);

	writel(SSCR0_Motorola | SSCR0_DataSize(8), ec->base + SSCR0);
	writel(SSCR1_SCFR | SSCR1_SCLKDIR | SSCR1_SFRMDIR |
	       SSCR1_RxTresh(2) | SSCR1_SPH | SSCR1_RIE, ec->base + SSCR1);
	writel(SSCR0_SSE | SSCR0_Motorola | SSCR0_DataSize(8), ec->base + SSCR0);

	while (readl(ec->base + SSSR) & SSSR_RNE) {
		u8 c;

		c = readl(ec->base + SSDR);
		printk(KERN_INFO DRIVER_NAME ": got extra byte %.8x\n", c);
	}

	/*
	 * These bytes will be clocked out of the TX FIFO when the
	 * first packet is received.
	 */
	writel(0, ec->base + SSDR);
	writel(0, ec->base + SSDR);

	/*
	 * ACK the EC in case it is waiting for an ACK for something
	 * it sent us while we were still setting up.
	 */
	olpc_ec_1_75_strobe_ack(ec);
}

static int olpc_ec_1_75_probe(struct platform_device *pdev)
{
	struct olpc_ec_1_75_platform_data *pd;
	struct resource *mem;
	struct resource *irq;
	struct olpc_ec_1_75 *ec;
	int ret;

	printk(KERN_INFO "OLPC XO-1.75 Embedded Controller driver probed\n");

	pd = pdev->dev.platform_data;
	mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	irq = platform_get_resource(pdev, IORESOURCE_IRQ, 0);
	if (pd == NULL || mem == NULL || irq == NULL) {
		ret = -EINVAL;
		goto out;
	}

	ec = kzalloc(sizeof(*ec), GFP_KERNEL);
	if (ec == NULL) {
		ret = -ENOMEM;
		goto out;
	}

	ec->base = ioremap(mem->start, mem->end - mem->start + 1);
	if (ec->base == NULL) {
		ret = -ENOMEM;
		goto out_free;
	}

	ec->ssp_irq = irq->start;

	ec->gpio_ack = pd->gpio_ack;
	ec->gpio_cmd = pd->gpio_cmd;

	ec->gpio_ecirq = pd->gpio_ecirq;

	ec->channel = -1;
	ec->pkts_to_ignore = 0;

	mutex_init(&ec->cmd_mutex);
	ec->cmd_state = CMD_STATE_IDLE;
	init_waitqueue_head(&ec->cmd_state_change_wait);

#ifdef INCLUDE_EC_KBD
	mutex_init(&ec->kb_mutex);
	ec->kb_serio = kzalloc(sizeof(struct serio), GFP_KERNEL);	// @@@
	if (ec->kb_serio == NULL) {
		ret = -ENOMEM;
		goto out_unmap;
	}
	ec->kb_serio->port_data = ec;
	strcpy(ec->kb_serio->name, "ec keyboard");
	strcpy(ec->kb_serio->phys, "ec keyboard (phys)");
#ifdef NEEDED
	ec->kb_serio->write = olpc_ec_1_75_kb_write;
#endif
	ec->kb_serio->id.type = SERIO_8042_XL;
	ec->kb_serio->dev.parent = &pdev->dev;
	serio_register_port(ec->kb_serio);
	ec->kb_tx_bytes = 0;
	INIT_WORK(&ec->kb_tx_work, olpc_ec_1_75_kb_tx);

	mutex_init(&ec->pad_mutex);
	ec->pad_serio = kzalloc(sizeof(struct serio), GFP_KERNEL);	// @@@
	if (ec->pad_serio == NULL) {
		ret = -ENOMEM;
		goto out_kbserio;
	}
	ec->pad_serio->port_data = ec;
	strcpy(ec->pad_serio->name, "ec touchpad");
	strcpy(ec->pad_serio->phys, "ec touchpad (phys)");
	ec->pad_serio->write = olpc_ec_1_75_tpad_write;
	ec->pad_serio->id.type = SERIO_PS_PSTHRU;
	ec->pad_serio->dev.parent = &pdev->dev;
	serio_register_port(ec->pad_serio);
	ec->pad_tx_bytes = 0;
	INIT_WORK(&ec->pad_tx_work, olpc_ec_1_75_tpad_tx);
#endif

	ec->logbuf_len = 0;


	ret = gpio_request(ec->gpio_ack, "olpc-ec-1.75 ACK");
	if (ret < 0) {
		ret = -EBUSY;
#ifdef INCLUDE_EC_KBD
		goto out_padserio;
#else
		goto out_unmap;
#endif
	}

	ret = gpio_request(ec->gpio_cmd, "olpc-ec-1.75 CMD");
	if (ret < 0) {
		ret = -EBUSY;
		goto out_gpio_ack;
	}

	ret = gpio_request(ec->gpio_ecirq, "olpc-ec-1.75 EC_IRQ");
	if (ret < 0) {
		ret = -EBUSY;
		goto out_gpio_cmd;
	}

	ret = request_irq(ec->ssp_irq, olpc_ec_1_75_ssp_handler, 0, "olpc-ec-1.75", ec);
	if (ret) {
		printk(KERN_CRIT DRIVER_NAME ": error requesting irq\n");
		ret = -EBUSY;
		goto out_gpio_ecirq;
	}

	/* set up power button input device */
	ec->pwrbtn = input_allocate_device();
	if (!ec->pwrbtn) {
		ret = -ENOMEM;
		goto out_irq;
	}

	ec->pwrbtn->name       = "Power Button";
	ec->pwrbtn->dev.parent = &pdev->dev;

	input_set_capability(ec->pwrbtn, EV_KEY, KEY_POWER);

	ret = input_register_device(ec->pwrbtn);
	if (ret) {
		printk(KERN_ERR DRIVER_NAME ": failed to register power button: %d\n", ret);
		goto out_input_alloc;
	}

	ret = request_irq(gpio_to_irq(ec->gpio_ecirq), olpc_ec_1_75_ecirq_handle,
		IRQF_TRIGGER_FALLING|IRQF_SHARED|IRQF_NO_SUSPEND, "olpc EC irq", ec);
	if (ret) {
		printk(KERN_CRIT DRIVER_NAME ": error requesting EC irq\n");
		ret = -EBUSY;
		goto out_input_reg;
	}

	INIT_WORK(&ec->battery_status_changed_work, battery_status_changed);
	INIT_WORK(&ec->ac_status_changed_work, ac_status_changed);
	INIT_WORK(&ec->ols_report_low, ols_report_low);
	INIT_WORK(&ec->ols_report_high, ols_report_high);

	platform_set_drvdata(pdev, ec);
	device_init_wakeup(&pdev->dev, 1);

	olpc_ec_1_75_init_regs(ec);

	olpc_xo_1_75_ec_cmd_handler_set(olpc_ec_1_75_cmd, ec);

	setup_debugfs(ec);


	/* see comment above, regarding this call */
	platform_detect();

	return 0;

out_input_reg:
	input_unregister_device(ec->pwrbtn);

out_input_alloc:
	input_free_device(ec->pwrbtn);

out_irq:
	free_irq(ec->ssp_irq, ec);

out_gpio_ecirq:
	gpio_free(ec->gpio_ecirq);

out_gpio_cmd:
	gpio_free(ec->gpio_cmd);

out_gpio_ack:
	gpio_free(ec->gpio_ack);

#ifdef INCLUDE_EC_KBD
out_padserio:
	serio_unregister_port(ec->pad_serio);
	kfree(ec->pad_serio);

out_kbserio:
	mutex_destroy(&ec->pad_mutex);
	serio_unregister_port(ec->kb_serio);
	kfree(ec->kb_serio);
#endif

out_unmap:
#ifdef INCLUDE_EC_KBD
	mutex_destroy(&ec->kb_mutex);
#endif
	mutex_destroy(&ec->cmd_mutex);
	iounmap(ec->base);

out_free:
	kfree(ec);

out:
	return ret;
}

static int olpc_ec_1_75_remove(struct platform_device *pdev)
{
	struct olpc_ec_1_75 *ec;
	ec = platform_get_drvdata(pdev);

	cleanup_debugfs(ec->ecd);

	olpc_xo_1_75_ec_cmd_handler_clear();

	platform_set_drvdata(pdev, NULL);

	free_irq(gpio_to_irq(ec->gpio_ecirq), ec);
	gpio_free(ec->gpio_ecirq);

	input_unregister_device(ec->pwrbtn);
	input_free_device(ec->pwrbtn);
	free_irq(ec->ssp_irq, ec);
	gpio_free(ec->gpio_cmd);
	gpio_free(ec->gpio_ack);

#ifdef INCLUDE_EC_KBD
	serio_unregister_port(ec->pad_serio);
	mutex_destroy(&ec->pad_mutex);
	serio_unregister_port(ec->kb_serio);
	mutex_destroy(&ec->kb_mutex);
#endif

	mutex_destroy(&ec->cmd_mutex);
	iounmap(ec->base);
	kfree(ec);

	return 0;
}

#ifdef CONFIG_PM
static int olpc_ec_1_75_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_ec_1_75 *ec = platform_get_drvdata(pdev);
	unsigned char x;

	/* give B3 and earlier boards a hint that we're going
	 * into suspend since they can't tell otherwise.
	 */
	if (!olpc_board_at_least(olpc_board(0x1b4)))
	    olpc_ec_cmd(CMD_SUSPEND_HINT, (x = 1, &x), 1, NULL, 0);

	/* it's not clear that being able to disable EC wakeups is
	 * such a great idea, since that will disable even the use
	 * of the power button to wake us up.  if we really need
	 * to suppress the battery and AC events, we'll need to
	 * create an EC command to do so.
	 */

	if (device_may_wakeup(&pdev->dev)) {
		ec->save_ecirq_mfpr = mfp_setedge(ec->gpio_ecirq, MFP_SETEDGE_FALLING);
	}

	return 0;
}

static int olpc_ec_1_75_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_ec_1_75 *ec = platform_get_drvdata(pdev);
	unsigned char x;
	
	if (!olpc_board_at_least(olpc_board(0x1b4)))
	    olpc_ec_cmd(CMD_SUSPEND_HINT, (x = 0, &x), 1, NULL, 0);

	if (device_may_wakeup(&pdev->dev)) {
		mfp_write(ec->gpio_ecirq, ec->save_ecirq_mfpr);
	}

	return 0;
}

static const struct dev_pm_ops olpc_ec_1_75_pm_ops = {
	.suspend	= olpc_ec_1_75_suspend,
	.resume		= olpc_ec_1_75_resume,
};
#endif

static struct platform_driver olpc_ec_1_75_driver = {
	.probe		= olpc_ec_1_75_probe,
	.remove		= olpc_ec_1_75_remove,
	.driver = {
		.name	= DRIVER_NAME,
		.owner	= THIS_MODULE,
#ifdef CONFIG_PM
		.pm = &olpc_ec_1_75_pm_ops,
#endif
	},
};

static int __init olpc_ec_1_75_init_module(void)
{
	return platform_driver_register(&olpc_ec_1_75_driver);
}
module_init(olpc_ec_1_75_init_module);

static void __exit olpc_ec_1_75_cleanup_module(void)
{
	return platform_driver_unregister(&olpc_ec_1_75_driver);
}
module_exit(olpc_ec_1_75_cleanup_module);

MODULE_AUTHOR("Lennert Buytenhek <buytenh@wantstofly.org>");
MODULE_LICENSE("GPL");
