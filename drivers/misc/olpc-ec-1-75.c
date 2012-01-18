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

static bool ec_debug;
module_param(ec_debug, bool, 0644);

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
#define EC_MAX_RESP_LEN		16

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

	bool flummoxed;
	bool suspended;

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
	bool cmd_running;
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

	/*
	 * Power button.
	 */
	struct input_dev *pwrbtn;

	/*
	 * Wakeup mask.  (not an event mask -- just wakeups)
	 */
	unsigned int wakeup_mask;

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

static struct olpc_ec_1_75 *olpc_ec;     // only used in one place -- FIXME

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

void olpc_ec_enable_wakeup(int event)
{
	// FIXME -- the per-platform event numbering won't be the
	// same as the global OLPC event numbering, so we'll need a
	// mapping.  also, not all events may exist on all platforms.
	olpc_ec->wakeup_mask |= (1 << event);
}
EXPORT_SYMBOL_GPL(olpc_ec_enable_wakeup);

/*
 * Must not be run from IRQ context, because power_supply_get_by_name
 * interacts with klists which take spinlocks without disabling IRQs.
 * Since the battery driver runs EC commands, this should not run while
 * we're suspending.
 */
static void battery_status_changed(struct work_struct *work)
{
	struct olpc_ec_1_75 *ec = container_of(work, struct olpc_ec_1_75,
			battery_status_changed_work);
	struct power_supply *psy;

	if (ec->suspended)
		return;

	psy = power_supply_get_by_name("olpc-battery");
	if (psy) {
		power_supply_changed(psy);
		put_device(psy->dev);
	}
}

/*
 * Must not be run from IRQ context, because power_supply_get_by_name
 * interacts with klists which take spinlocks without disabling IRQs.
 * Since the battery driver runs EC commands, this should not run while
 * we're suspending.
 */
static void ac_status_changed(struct work_struct *work)
{
	struct power_supply *psy;
	struct olpc_ec_1_75 *ec = container_of(work, struct olpc_ec_1_75,
			ac_status_changed_work);

	if (ec->suspended)
		return;

	psy = power_supply_get_by_name("olpc-ac");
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
	u8 txlen = (readl(ec->base + SSSR) >> 8) & 0xf;

	/* before we ACK, we should always have either 2 or 8 bytes in TxFIFO */
	WARN_ON(txlen != 2 && txlen != 8);

	gpio_set_value(ec->gpio_ack, 1);
	udelay(1);
	gpio_set_value(ec->gpio_ack, 0);
}

static void olpc_ec_1_75_reset_sse(struct olpc_ec_1_75 *ec)
{
	writel(SSCR0_Motorola | SSCR0_DataSize(8), ec->base + SSCR0);
	writel(SSCR1_SCFR | SSCR1_SCLKDIR | SSCR1_SFRMDIR |
			SSCR1_RxTresh(2) | SSCR1_SPH | SSCR1_RIE, ec->base + SSCR1);
	writel(SSCR0_SSE | SSCR0_Motorola | SSCR0_DataSize(8), ec->base + SSCR0);
}


static void olpc_ec_1_75_send_command(struct olpc_ec_1_75 *ec, u8 *cmd, size_t cmdlen)
{
	int i;

 	/*
	 * The falling edge on ACK (below) tells the EC to transfer exactly 8
	 * bytes over the SPI bus.  This routine puts exactly 2 or 8 bytes into
	 * the transmit FIFO, and the FIFO must be empty before we do so, otherwise
	 * the EC will get the wrong bytes.  If the SoC and the EC remain in sync,
	 * the following clause should not be invoked.  If the EC should time out
	 * while CMD remains high - which could happen if the kernel ignores interrupts
	 * for a long time - the EC will re-send a SWITCH packet, probably causing
	 * a TX underrun and making the FIFO wrap around to not-empty.  In that
	 * case, the correct recovery is to force-empty the FIFO so we put our
	 * data in the right place.
	 */
	if ((readl(ec->base + SSSR) & (SSSR_TFL_MASK | SSSR_TNF)) != SSSR_TNF) {
		pr_warning(DRIVER_NAME ": transmit FIFO not empty\n");

		/* clear the fifo by disabling/enabling SSE */
		olpc_ec_1_75_reset_sse(ec);
	}

	for (i = 0; i < cmdlen; i++)
		writel(cmd[i], ec->base + SSDR);

	olpc_ec_1_75_strobe_ack(ec);
}

static void olpc_ec_1_75_prime_fifo(struct olpc_ec_1_75 *ec)
{
	u8 nonce[] = {0xAA,0xAA};

	olpc_ec_1_75_send_command(ec, nonce, sizeof(nonce));
}

static void
olpc_ec_1_75_received_pkt(struct olpc_ec_1_75 *ec, u8 channel, u8 byte)
{
	unsigned long flags;

	switch (channel) {

	case CHAN_NONE:
		spin_lock_irqsave(&ec->cmd_state_lock, flags);

		if (!ec->cmd_running || !ec->pkts_to_ignore) {
			/* we can safely ignore these */
			pr_err(DRIVER_NAME ": spurious FIFO read packet?\n");
			spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
			return;
		}

		// the EC zero-fills the fifo when expecting our command,
		// and we toss them as we read them.
		ec->pkts_to_ignore--;
		if (ec->pkts_to_ignore <= 0) {
			ec->cmd_state = CMD_STATE_CMD_SENT;
			if (!ec->expected_resp_len)
				complete(&ec->cmd_done);
			olpc_ec_1_75_prime_fifo(ec);
			ec->pkts_to_ignore = 0;
		}

		spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
		return;

	case CHAN_SWITCH:
		spin_lock_irqsave(&ec->cmd_state_lock, flags);

		if (!ec->cmd_running) {
			/* just go with the flow */
			pr_err(DRIVER_NAME ": spurious SWITCH packet?\n");
			memset(ec->cmd, 0, sizeof(ec->cmd));
			ec->cmd[0] = CMD_ECHO;
		}

		ec->cmd_state = CMD_STATE_CMD_IN_TX_FIFO;
		ec->pkts_to_ignore = 4;

		/* throw command into TxFIFO */
		gpio_set_value(ec->gpio_cmd, 0);
		olpc_ec_1_75_send_command(ec, ec->cmd, sizeof(ec->cmd));

		spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
		return;

	case CHAN_CMD_RESP:
		spin_lock_irqsave(&ec->cmd_state_lock, flags);

		if (!ec->cmd_running) {
			pr_err(DRIVER_NAME ": spurious response packet?\n");
		} else if (ec->resp_len >= ec->expected_resp_len) {
			pr_err(DRIVER_NAME ": too many response packets from EC?\n");
		} else {
			ec->resp[ec->resp_len++] = byte;

			if (ec->resp_len == ec->expected_resp_len) {
				ec->cmd_state = CMD_STATE_RESP_RECEIVED;
				complete(&ec->cmd_done);
			}
		}

		spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
		break;

	case CHAN_CMD_ERROR:
		spin_lock_irqsave(&ec->cmd_state_lock, flags);

		if (!ec->cmd_running) {
			pr_err(DRIVER_NAME ": spurious cmd error packet?\n");
		} else {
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

	/* most non-command packets get the TxFIFO refilled and an ACK.. */
	olpc_ec_1_75_prime_fifo(ec);
}

static void quiesce_ec(struct olpc_ec_1_75 *ec)
{
	unsigned long flags;

	spin_lock_irqsave(&ec->cmd_state_lock, flags);

	/* leave the command line in a known state */
	gpio_set_value(ec->gpio_cmd, 0);

	/* allow the EC to move on, if it was waiting on an ACK */
	olpc_ec_1_75_strobe_ack(ec);

	/*
	 * Leaving ACK high will tell the EC not to send us anything (so we
	 * shouldn't get new interrupts).  Any outstanding EC commands will
	 * time out.
	 */
	gpio_set_value(ec->gpio_ack, 1);

	/* clear the fifo by disabling/enabling SSE */
	olpc_ec_1_75_reset_sse(ec);

	spin_unlock_irqrestore(&ec->cmd_state_lock, flags);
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
		ec->flummoxed = true;
	}

	if (sssr & SSSR_ROR) {
		printk(KERN_WARNING DRIVER_NAME ": SSP reports RX overrun\n");
		writel(SSSR_ROR, ec->base + SSSR);
		ec->flummoxed = true;
	}

	if (!(sssr & SSSR_RNE)) {
		printk(KERN_WARNING DRIVER_NAME ": received interrupt "
				    "without data waiting\n");
		ec->flummoxed = true;
	}

	/*
	 * If we're confused, ignore all packets, and keep trying to
	 * quiesce the GPIO lines.  The EC will get the idea in short
	 * order and return to a (non-broken) UPSTREAM mode.  Meanwhile,
	 * any outstanding commands will simply time out.
	 */
	if (ec->flummoxed) {
		quiesce_ec(ec);
		return IRQ_HANDLED;
	}

	/* the fifo threshold is set to two, so there are (at least)
	 * two bytes available.  don't read more.
	 */
	channel = readl(ec->base + SSDR);
	byte = readl(ec->base + SSDR);

	olpc_ec_1_75_received_pkt(ec, channel, byte);

	return IRQ_HANDLED;
}


struct ec_cmd_t {
	u8 cmd;
	u8 bytes_returned;
};

/*
 * Accepted EC commands, and how many bytes they return.  There are plenty
 * of EC commands that are no longer implemented, or are implemented only on
 * certain older boards.
 */
static const struct ec_cmd_t olpc_ec_1_75_cmds[] = {
	{ CMD_GET_API_VERSION, 1 },
	{ CMD_READ_VOLTAGE, 2 },
	{ CMD_READ_CURRENT, 2 },
	{ CMD_READ_ACR, 2 },
	{ CMD_READ_BATT_TEMPERATURE, 2 },
	{ CMD_READ_BATTERY_STATUS, 1 },
	{ CMD_READ_SOC, 1 },
	{ CMD_READ_GAUGE_ID, 8 },
	{ CMD_READ_GAUGE_DATA, 1 },
	{ CMD_READ_BOARD_ID, 2 },
	{ CMD_READ_BATT_ERR_CODE, 1 },
	{ CMD_SET_DCON_POWER, 0 },
	{ CMD_RESET_EC, 0 },
	{ CMD_READ_BATTERY_TYPE, 1 },
	{ CMD_ENABLE_RUNIN_DISCHARGE, 0 },
	{ CMD_DISABLE_RUNIN_DISCHARGE, 0 },
	{ CMD_READ_MPPT_ACTIVE, 1 },
	{ CMD_READ_MPPT_LIMIT, 1 },
	{ CMD_SET_MPPT_LIMIT, 0 },
	{ CMD_DISABLE_MPPT, 0 },
	{ CMD_ENABLE_MPPT, 0 },
	{ CMD_READ_VIN, 2 },
	{ CMD_GET_FW_VERSION, 16 },
	{ CMD_POWER_CYCLE, 0 },
	{ CMD_POWER_OFF, 0 },
	{ CMD_RESET_EC_SOFT, 0 },
#ifdef A1_ONLY
	{ CMD_JUMP_TO_UPDATE, 1 },
	{ CMD_UPDATE_FLASH, 0 },
#endif
	{ CMD_ECHO, 5 },
	{ CMD_GET_FW_DATE, 16 },
	{ CMD_GET_FW_USER, 16 },
	{ CMD_TURN_OFF_POWER, 0 },
	{ CMD_READ_OLS, 2 },
	{ CMD_OLS_SMT_LEDON, 0 },
	{ CMD_OLS_SMT_LEDOFF, 0 },
	{ CMD_START_OLS_ASSY, 0 },
	{ CMD_STOP_OLS_ASSY, 0 },
	{ CMD_OLS_SMTTEST_STOP, 0 },
	{ CMD_READ_VIN_SCALED, 2 },
	{ CMD_READ_BAT_MIN_W, 2 },
	{ CMD_READ_BAR_MAX_W, 2 },
	{ CMD_RESET_BAT_MINMAX_W, 0 },

	{ CMD_READ_LOCATION, 1 },
	{ CMD_WRITE_LOCATION, 0 },
	{ CMD_GET_FW_HASH, 16 },
	{ CMD_SUSPEND_HINT, 0 },
	{ CMD_ENABLE_WAKE_TIMER, 0 },
	{ CMD_SET_WAKE_TIMER, 0 },
	{ CMD_ENABLE_WAKE_AUTORESET, 0 },
	{ CMD_OLS_SET_LIMITS, 0 },
	{ CMD_OLS_GET_LIMITS, 4 },
	{ CMD_OLS_SET_CEILING, 0 },
	{ CMD_OLS_GET_CEILING, 2 },
	{ CMD_READ_EXT_SCI_MASK, 2 },
	{ CMD_WRITE_EXT_SCI_MASK, 0 },

	{ 0 },
};

static int olpc_ec_1_75_is_valid_cmd(u8 cmd)
{
	const struct ec_cmd_t *p;

	for (p = olpc_ec_1_75_cmds; p->cmd; p++) {
		if (p->cmd == cmd)
			return p->bytes_returned;
	}

	return -1;
}

/*
 * This function is protected with a mutex.  We can safely assume that
 * there will be only one instance of this function running at a time.
 * One of the ways in which we enforce this is by waiting until we get
 * all response bytes back from the EC, rather than just the number that
 * the caller requests (otherwise, we might start a new command while an
 * old command's response bytes are still incoming).
 */
static int
olpc_ec_1_75_cmd(void *cookie, u8 *cmd, u8 *resp, int resp_len)
{
	struct olpc_ec_1_75 *ec = cookie;
	unsigned long flags;
	int nr_bytes;
	int ret = 0;

	if (ec_debug)
		pr_info(DRIVER_NAME ": CMD %x, %d bytes expected\n",
				cmd[0], resp_len);

	/* suspending in the middle of an EC command hoses things badly! */
	WARN_ON(ec->suspended);
	if (ec->suspended)
		return -EBUSY;

	memset(resp, 0, resp_len);

	/* ensure a valid command and return bytes */
	nr_bytes = olpc_ec_1_75_is_valid_cmd(cmd[0]);
	if (nr_bytes < 0) {
		if (printk_ratelimit())
			pr_err(DRIVER_NAME ": Unknown EC command 0x%x\n",
					cmd[0]);

		/*
		 * Assume the best in our callers, and allow unknown commands
		 * through.  I'm not the charitable type, but it was beaten
		 * into me.  Just maintain a minimum standard of sanity..
		 */

		if (resp_len > sizeof(ec->resp)) {
			pr_err(DRIVER_NAME ": response len %d too big!\n",
					resp_len);
			return -EOVERFLOW;
		}
		nr_bytes = resp_len;
	}
	if (resp_len > nr_bytes)
		resp_len = nr_bytes;

	spin_lock_irqsave(&ec->cmd_state_lock, flags);

	if (ec->flummoxed) {
		ec->flummoxed = false;

		/* the FIFO should have two bytes in it prior to lowering ACK */
		writel(0, ec->base + SSDR);
		writel(0, ec->base + SSDR);

		gpio_set_value(ec->gpio_ack, 0);
	}

	/* initialize the state machine */
	init_completion(&ec->cmd_done);
	ec->cmd_running = true;
	ec->cmd_state = CMD_STATE_WAITING_FOR_SWITCH;
	memcpy(ec->cmd, cmd, EC_CMD_LEN);
	ec->expected_resp_len = nr_bytes;
	ec->resp_len = 0;
	ec->pkts_to_ignore = 0;
	ec->flummoxed = false;

	/* tickle the cmd gpio to get things started */
	gpio_set_value(ec->gpio_cmd, 1);

	spin_unlock_irqrestore(&ec->cmd_state_lock, flags);

	/* the irq handler should do the rest */
	if (!wait_for_completion_timeout(&ec->cmd_done,
			msecs_to_jiffies(4000))) {
		pr_err(DRIVER_NAME ": EC cmd error: timeout in STATE %d\n",
				ec->cmd_state);
		gpio_set_value(ec->gpio_cmd, 0);
		return -ETIMEDOUT;
	}

	/*
	 * Work around a protocol bug; if we're not getting data back from
	 * the EC, then we'll wake up immediately after the EC gets the
	 * command packet.  However, the EC won't yet have determined the
	 * validity of the command packet.  So, wait some additional mS for
	 * error reports from the EC, just in case.
	 */
	if (!nr_bytes)
		msleep(5);

	spin_lock_irqsave(&ec->cmd_state_lock, flags);

	/* deal with the results.. */
	if (ec->cmd_state == CMD_STATE_ERROR_RECEIVED) {
		/* EC-provided error is in the single response byte */
		pr_err(DRIVER_NAME ": command 0x%x returned error 0x%x\n",
				cmd[0], ec->resp[0]);
		ret = -EREMOTEIO;
	} else if (ec->resp_len != nr_bytes) {
		pr_err(DRIVER_NAME ": command 0x%x returned %d bytes, expected %d bytes\n",
				cmd[0], ec->resp_len, nr_bytes);
		ret = -ETIMEDOUT;
	} else {
		/*
		 * We may have 8 bytes in ec->resp, but we only care about
		 * what we've been asked for.  If the caller asked for only 2
		 * bytes, give them that.  We've guaranteed that
		 * resp_len <= ec->resp_len and ec->resp_len == nr_bytes.
		 */
		memcpy(resp, ec->resp, resp_len);
	}

	/* this should already be low, but just in case.. */
	gpio_set_value(ec->gpio_cmd, 0);
	ec->cmd_running = false;

	spin_unlock_irqrestore(&ec->cmd_state_lock, flags);

	return ret;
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
	if (m < 2 || ec_resp_bytes > EC_MAX_CMD_REPLY) {
		printk(KERN_DEBUG DRIVER_NAME
			": bad ec cmd:  cmd:response-count [arg1 [arg2 ...]]\n");
		ec_resp_bytes = 0;
		return -EINVAL;
	}

	// convert scanf'd ints to char
	ec_cmd_bytes = m - 2;
	for (i = 0; i < ec_cmd_bytes + 1; i++)
		ec_cmd[i] = ec_cmd_int[i];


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

	if (ec_resp_bytes > EC_MAX_CMD_REPLY)
	    ec_resp_bytes = EC_MAX_CMD_REPLY;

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

#define APBC_SSP3_CLK_RST  (APB_VIRT_BASE + 0x015058)
	writel(0x00000007, APBC_SSP3_CLK_RST);
	writel(0x00000003, APBC_SSP3_CLK_RST);

	olpc_ec_1_75_reset_sse(ec);

	while (readl(ec->base + SSSR) & SSSR_RNE) {
		u8 c;

		c = readl(ec->base + SSDR);
		printk(KERN_INFO DRIVER_NAME ": got extra byte %.8x\n", c);
	}

	olpc_ec_1_75_prime_fifo(ec);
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

	olpc_ec = ec;   // FIXME?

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

	ret = request_irq(ec->ssp_irq, olpc_ec_1_75_ssp_handler, IRQF_NO_SUSPEND, "olpc-ec-1.75", ec);
	if (ret) {
		printk(KERN_CRIT DRIVER_NAME ": error requesting irq\n");
		ret = -EBUSY;
		goto out_gpio_cmd;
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


	INIT_WORK(&ec->battery_status_changed_work, battery_status_changed);
	INIT_WORK(&ec->ac_status_changed_work, ac_status_changed);
	INIT_WORK(&ec->ols_report_low, ols_report_low);
	INIT_WORK(&ec->ols_report_high, ols_report_high);

	platform_set_drvdata(pdev, ec);
	device_init_wakeup(&pdev->dev, 1);

	olpc_ec_1_75_init_regs(ec);

	olpc_xo_1_75_ec_cmd_handler_set(olpc_ec_1_75_cmd, ec);

	setup_debugfs(ec);

	return 0;

out_input_alloc:
	input_free_device(ec->pwrbtn);

out_irq:
	free_irq(ec->ssp_irq, ec);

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

	cleanup_debugfs(ec->ecd);

	olpc_xo_1_75_ec_cmd_handler_clear();

	platform_set_drvdata(pdev, NULL);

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
	unsigned char hintargs[5];
	unsigned char args[2];

	static unsigned int suspend_count;
	
	suspend_count++;
	printk(KERN_DEBUG "%s: suspend sync %08x\n", __func__, suspend_count);

	// first byte is 1 to indicate suspend, the rest is an
	// integer counter.
	hintargs[0] = 1;
	memcpy(&hintargs[1], &suspend_count, 4);
	olpc_ec_cmd(CMD_SUSPEND_HINT, hintargs, 5, NULL, 0);

	/* some wakeups are always enabled */
	ec->wakeup_mask |=
		(1 << EVENT_POWER_PRESSED) |
		(1 << EVENT_POWER_PRESS_WAKE) |
		(1 << EVENT_BATTERY_CRITICAL) |
		(1 << EVENT_TIMED_HOST_WAKE);

	args[0] = ec->wakeup_mask & 0xff;
	args[1] = (ec->wakeup_mask >> 8) & 0xff;
	olpc_ec_cmd(CMD_WRITE_EXT_SCI_MASK, args, 2, NULL, 0);

	/* it's not clear that being able to disable EC wakeups is
	 * such a great idea, since that will disable even the use
	 * of the power button to wake us up.  if we really need
	 * to suppress the battery and AC events, we'll need to
	 * create an EC command to do so.
	 */

	if (device_may_wakeup(&pdev->dev)) {
		ec->save_ecirq_mfpr = mfp_setedge(ec->gpio_ecirq, MFP_SETEDGE_FALLING);
	}

	/*
	 * After we've sent the suspend hint, don't allow further EC commands
	 * to be run until we've resumed.  Userspace tasks should be frozen,
	 * but kernel threads and interrupts could still schedule EC commands.
	 */
	ec->suspended = true;

	return 0;
}

static int olpc_ec_1_75_resume_noirq(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_ec_1_75 *ec = platform_get_drvdata(pdev);

	ec->suspended = false;

	return 0;
}
	
static int olpc_ec_1_75_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_ec_1_75 *ec = platform_get_drvdata(pdev);
	unsigned char args[2];
	
	ec->suspended = false;	/* just in case.. */

#if 0	
	unsigned char x;
	/* the resume hint is only needed if no other commands are
	 * being sent during resume.  all it does is tell the EC
	 * the SoC is definitely awake.
	 */
	olpc_ec_cmd(CMD_SUSPEND_HINT, (x = 0, &x), 1, NULL, 0);
#endif

	// enable all EC events while we're awake
	args[0] = 0xff;
	args[1] = 0xff;
	olpc_ec_cmd(CMD_WRITE_EXT_SCI_MASK, args, 2, NULL, 0);

	/* always start the wakeup mask with a clean slate. 
	 * drivers will express their interest in causing wakeups
	 * by calling olpc_ec_enable_wakeup() from their suspend
	 * hooks.
	 */
	ec->wakeup_mask = 0;

	if (device_may_wakeup(&pdev->dev)) {
		mfp_write(ec->gpio_ecirq, ec->save_ecirq_mfpr);
	}

	return 0;
}

static const struct dev_pm_ops olpc_ec_1_75_pm_ops = {
	.suspend	= olpc_ec_1_75_suspend,
	.resume_noirq	= olpc_ec_1_75_resume_noirq,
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
