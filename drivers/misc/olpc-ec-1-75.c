/*
 * Driver for the OLPC XO-1.75 Embedded Controller.
 *
 * The EC protocol is documented at:
 * http://wiki.laptop.org/go/XO_1.75_HOST_to_EC_Protocol
 *
 * Copyright (C) 2010 One Laptop per Child Foundation.
 *
 * Licensed under the GPL v2 or later.
 */


#include <linux/delay.h>
#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/spinlock.h>
#include <linux/completion.h>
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

enum ec_chan_t {
	CHAN_NONE = 0,
	CHAN_SWITCH,
	CHAN_CMD_RESP,
	CHAN_KEYBOARD,
	CHAN_TOUCHPAD,
	CHAN_EVENT,
	CHAN_DEBUG,
	CHAN_CMD_ERROR,
};

#define EC_CMD_LEN		8
#define EC_MAX_RESP_LEN		8

#define LOG_BUF_SIZE		127

enum ec_state_t {
	CMD_STATE_IDLE = 0,
	CMD_STATE_WAITING_FOR_SWITCH,
	CMD_STATE_CMD_IN_TX_FIFO,
	CMD_STATE_CMD_SENT,
	CMD_STATE_RESP_RECEIVED,
	CMD_STATE_ERROR_RECEIVED,
};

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
	int pkts_to_ignore;

	/*
	 * Command handling related state.
	 */
	spinlock_t cmd_state_lock;
	int cmd_state;
	struct completion cmd_done;
	u8 cmd[EC_CMD_LEN];
	int expected_resp_len;
	u8 resp[EC_MAX_RESP_LEN];
	int resp_len;

	/*
	 * Battery/AC
	 */
	struct work_struct battery_status_changed_work;
	struct work_struct ac_status_changed_work;
	struct work_struct ols_report_low;
	struct work_struct ols_report_high;

	struct work_struct ec_reset;
	atomic_t resetting;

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
	unsigned long flags;
	int i;

	/* ignore interrupts in the middle of a reset */
	if (unlikely(atomic_read(&ec->resetting)))
		return;
	
	switch (channel) {

	case CHAN_NONE:
		// the EC zero-fills the fifo when expecting our command,
		// and we toss them as we read them.
		ec->pkts_to_ignore--;
		if (ec->pkts_to_ignore == 0) {
			spin_lock_irqsave(&ec->cmd_state_lock, flags);
			ec->cmd_state = CMD_STATE_CMD_SENT;
			spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
			if (!ec->expected_resp_len)
				complete(&ec->cmd_done);
			olpc_ec_1_75_strobe_ack(ec);
		}
		return;

	case CHAN_SWITCH:
		spin_lock_irqsave(&ec->cmd_state_lock, flags);

		if (ec->cmd_state != CMD_STATE_WAITING_FOR_SWITCH) {
			printk(KERN_ERR DRIVER_NAME ": SWITCH packet "
					"received but no command pending\n");
			spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
			schedule_work(&ec->ec_reset);
			break;
		}
		ec->cmd_state = CMD_STATE_CMD_IN_TX_FIFO;
		ec->pkts_to_ignore = 4;

		spin_unlock_irqrestore(&ec->cmd_state_lock, flags);

		for (i = 0; i < EC_CMD_LEN; i++)
			writel(ec->cmd[i], ec->base + SSDR);
		gpio_set_value(ec->gpio_cmd, 0);
		break;

	case CHAN_CMD_RESP:
		spin_lock_irqsave(&ec->cmd_state_lock, flags);
		if (ec->cmd_state == CMD_STATE_CMD_SENT) {
			if (ec->resp_len < sizeof(ec->resp))
				ec->resp[ec->resp_len++] = byte;

			if (ec->resp_len == ec->expected_resp_len) {
				ec->cmd_state = CMD_STATE_RESP_RECEIVED;
				complete(&ec->cmd_done);
			}
		} else {
			if (printk_ratelimit())
				pr_err(DRIVER_NAME ": spurious response packet?\n");
		}
		spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
		break;

	case CHAN_CMD_ERROR:
		spin_lock_irqsave(&ec->cmd_state_lock, flags);
		if (ec->cmd_state == CMD_STATE_CMD_SENT) {
			ec->resp[0] = byte;
			ec->resp_len = 1;
			ec->cmd_state = CMD_STATE_ERROR_RECEIVED;
			complete(&ec->cmd_done);
		}
		spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
		break;

	case CHAN_KEYBOARD:
	case CHAN_TOUCHPAD:
		printk(KERN_WARNING DRIVER_NAME ": EC-connected kbd/tpad not supported\n");
		break;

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

/*
 * This function is protected with a mutex.  We can safely assume that
 * there will be only one instance of this function running at a time.
 * There's only 1 EC per machine, of course.
 */
static int
olpc_ec_1_75_cmd(void *cookie, u8 *cmd, u8 *resp, int resp_len)
{
	struct olpc_ec_1_75 *ec = cookie;
	unsigned long flags;
	int ret = 0;

	if (resp_len > sizeof(ec->resp))
		return -EOVERFLOW;

	if (atomic_read(&ec->resetting)) {
		/*
		 * Whoops, we just walked in on the EC in the
		 * bathroom.  Our bad!
		 * Should we have a better failure mode here?
		 */
		return -EBUSY;
	}

	/* initialize the state machine */
	spin_lock_irqsave(&ec->cmd_state_lock, flags);

	init_completion(&ec->cmd_done);
	ec->cmd_state = CMD_STATE_WAITING_FOR_SWITCH;
	memcpy(ec->cmd, cmd, EC_CMD_LEN);
	ec->expected_resp_len = resp_len;
	ec->resp_len = 0;

	spin_unlock_irqrestore(&ec->cmd_state_lock, flags);

	/* tickle the cmd gpio to get things started */
	gpio_set_value(ec->gpio_cmd, 1);

	/* the irq handler should do the rest */
	if (!wait_for_completion_timeout(&ec->cmd_done,
			msecs_to_jiffies(10000))) {
		/* TODO: schedule a reset of the EC? */
		pr_err(DRIVER_NAME ": EC cmd error: timeout waiting for STATE 0x%d\n",
				ec->cmd_state);
		return -ETIMEDOUT;
	}

	/*
	 * Work around a protocol bug; if we're not getting data back from
	 * the EC, then we'll wake up immediately after the EC gets the
	 * command packet.  However, the EC won't yet have determined the
	 * validity of the command packet.  So, wait some additional mS for
	 * error reports from the EC, just in case.
	 */
	if (!resp_len)
		msleep(5);

	spin_lock_irqsave(&ec->cmd_state_lock, flags);

	switch (ec->cmd_state) {
	case CMD_STATE_CMD_SENT:
		if (!resp_len)
			break;	/* success */

		printk(KERN_ERR DRIVER_NAME ": command 0x%.2x returned "
				 "fewer bytes (%d) than expected (%d)\n",
				 cmd[0], ec->resp_len, resp_len);
		ret = -ETIMEDOUT;
		break;
	
	case CMD_STATE_ERROR_RECEIVED:
		/* EC-provided error is in the single response byte */
		ret = -EREMOTEIO;
		break;

	case CMD_STATE_RESP_RECEIVED:
		memcpy(resp, ec->resp,
			(ec->resp_len > resp_len) ? resp_len : ec->resp_len);
		break;

	default:
		BUG_ON(1);
	}

	spin_unlock_irqrestore(&ec->cmd_state_lock, flags);

	return ret;
}

/*
 * If we get the EC in a confused state (at least regarding
 * the communications protocol), this will do a reset to
 * unconfuse it.
 */
static void olpc_ec_1_75_reset(struct work_struct *work)
{
	struct olpc_ec_1_75 *ec = container_of(work, struct olpc_ec_1_75,
			ec_reset);

	pr_err(DRIVER_NAME ": resetting the EC\n");

	/* ensure GPIOs don't get changed out from under us */
	atomic_inc(&ec->resetting);

	/* leaving ACK deasserted for 100mS will ensure a reset */
	gpio_set_value(ec->gpio_ack, 0);
	msleep(100);
	gpio_set_value(ec->gpio_ack, 1);
	
	atomic_dec(&ec->resetting);

	/* issue an echo cmd to restart */
	olpc_ec_cmd(0x52, NULL, 0, NULL, 0);
}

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

static void olpc_ec_1_75_init_regs(struct olpc_ec_1_75 *ec)
{

	gpio_direction_output(ec->gpio_ack, 0);
	gpio_direction_output(ec->gpio_cmd, 0);

	gpio_direction_input(ec->gpio_ecirq);

#define APBC_SSP3_CLK_RST  (APB_VIRT_BASE + 0x015058)
	writel(0x00000007, APBC_SSP3_CLK_RST);
	writel(0x00000003, APBC_SSP3_CLK_RST);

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

	ec->pkts_to_ignore = 0;

	spin_lock_init(&ec->cmd_state_lock);
	ec->cmd_state = CMD_STATE_IDLE;
	init_completion(&ec->cmd_done);
	atomic_set(&ec->resetting, 0);

	ec->logbuf_len = 0;

	// shut down the hardware before we start
	writel(0, ec->base + SSCR0);
	writel(0, ec->base + SSCR1);

	ret = gpio_request(ec->gpio_ack, "olpc-ec-1.75 ACK");
	if (ret < 0) {
		ret = -EBUSY;
		goto out_unmap;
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
	INIT_WORK(&ec->ec_reset, olpc_ec_1_75_reset);

	platform_set_drvdata(pdev, ec);
	device_init_wakeup(&pdev->dev, 1);

	olpc_ec_1_75_init_regs(ec);

	olpc_xo_1_75_ec_cmd_handler_set(olpc_ec_1_75_cmd, ec);

	setup_debugfs(ec);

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


out_unmap:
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

	cancel_work_sync(&ec->ec_reset);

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
	
	// always send the resume hint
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
