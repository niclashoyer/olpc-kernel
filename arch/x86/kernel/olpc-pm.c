/* olpc-pm.c
 * © 2006 Red Hat, Inc.
 * Portions also copyright 2006 Advanced Micro Devices, Inc.
 * GPLv2
 */

#include <linux/kernel.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/input.h>
#include <linux/suspend.h>
#include <linux/bootmem.h>
#include <linux/platform_device.h>
#include <linux/rtc.h>
#include <linux/mc146818rtc.h>
#include <asm/io.h>

#include <asm/olpc.h>

/* A few words about accessing the ACPI and PM registers.  Long story short,
   byte and word accesses of the ACPI and PM registers is broken.  The only
   way to do it really correctly is to use dword accesses, which we do
   throughout this code.  For more details, please consult Eratta 17 and 18
   here:

   http://www.amd.com/files/connectivitysolutions/geode/geode_gx/34472D_CS5536_B1_specupdate.pdf
*/

#define PM_IRQ 3

#define CS5536_PM_PWRBTN (1 << 8)
#define CS5536_PM_RTC    (1 << 10)
#define CS5536_PM_WAK    (1 << 15)

#define GPIO_WAKEUP_EC (1 << 31)
#define GPIO_WAKEUP_LID (1 << 30)

#define PM_MODE_NORMAL 0
#define PM_MODE_TEST   1
#define PM_MODE_MAX    2


#define WAKE_ON_OPEN  1
#define WAKE_ON_CLOSE 2

extern void do_olpc_suspend_lowlevel(void);

static struct {
	unsigned long address;
	unsigned short segment;
} ofw_bios_entry = { 0, __KERNEL_CS };

static int olpc_pm_mode = PM_MODE_NORMAL;
static unsigned long acpi_base;
static unsigned long pms_base;
static int sci_irq;

static struct input_dev *pm_inputdev;
static struct input_dev *lid_inputdev;
static struct input_dev *ebook_inputdev;
static struct input_dev *acpwr_inputdev;
static struct platform_suspend_ops olpc_pm_ops;

static int gpio_wake_events = 0;
static int acpwr_state = -1;
static int lid_state = -1;
static u16 olpc_wakeup_mask = 0;
static unsigned int wake_on_lid = WAKE_ON_OPEN;

static unsigned int test_timeout = 0;
static char *wackup_source = "none";

static unsigned int wlan_enabled = 1;

struct platform_device olpc_powerbutton_dev = {
	.name = "powerbutton",
	.id = -1,
};

struct platform_device olpc_lid_dev = {
	.name = "lid",
	.id = -1,
};

static int get_ebook_state(void)
{
	char state;
	if (olpc_ec_cmd(EC_READ_EB_MODE, NULL, 0, (unsigned char *) &state, 1)) {
		printk(KERN_WARNING "olpc-pm:  failed to get EBOOK state!\n");
		state = 0;
	}
	return state;  // returns true when closed
}

static void send_ebook_state(void)
{
	int ebook_state = get_ebook_state();
	input_report_switch(ebook_inputdev, SW_TABLET_MODE, ebook_state);
	input_sync(ebook_inputdev);
}

static void set_acpwr_state(int propagate)
{
	uint8_t status;
	if (olpc_ec_cmd(EC_BAT_STATUS, NULL, 0, &status, 1)) {
		printk(KERN_WARNING "olpc-pm:  failed to get ACPWR state!\n");
		acpwr_state = 0;
	}
	acpwr_state = !!(status & BAT_STAT_AC);

	if (propagate) {
		input_report_switch(acpwr_inputdev, SW_DOCK, acpwr_state);
		input_sync(acpwr_inputdev);
	}
}

static void (*battery_callback)(unsigned long);
static DEFINE_SPINLOCK(battery_callback_lock);

static void invoke_battery_callback(unsigned long events);

/* propagate_events is non-NULL if run from workqueue,
   NULL when called at init time to flush SCI queue */
static void process_sci_queue(struct work_struct *propagate_events)
{
	unsigned char data = 0;
	unsigned char battery_events = 0;
	int ret;

	do {
		ret = olpc_ec_cmd(EC_SCI_QUERY, NULL, 0, &data, 1);
		if (!ret) {
			printk(KERN_DEBUG "olpc-pm:  SCI 0x%x received\n",
					data);

			if (wackup_source && !strcmp(wackup_source, "sci")) {
				/*
				 * XXX: in order for this to not be racy, we
				 * need assurance that we will never get
				 * preempted by olpc_do_sleep here!
				 */
				switch (data) {
				case EC_SCI_SRC_EMPTY:
					wackup_source = "empty sci";
					break;
				case EC_SCI_SRC_GAME:
					wackup_source = "key press";
					break;
				case EC_SCI_SRC_BATTERY:
					wackup_source = "battery";
					break;
				case EC_SCI_SRC_BATSOC:
					wackup_source = "battery state change";
					break;
				case EC_SCI_SRC_BATERR:
					wackup_source = "battery error";
					break;
				case EC_SCI_SRC_EBOOK:
					wackup_source = "ebook";
					break;
				case EC_SCI_SRC_WLAN:
					wackup_source = "wlan packet";
					break;
				case EC_SCI_SRC_ACPWR:
					wackup_source = "ac power";
					break;
				case EC_SCI_SRC_BATCRIT:
					wackup_source = "battery critical";
					break;
				default:
					wackup_source = "unknown";
				}
			}

			if (data & (EC_SCI_SRC_BATERR | EC_SCI_SRC_BATSOC |
				    EC_SCI_SRC_BATTERY | EC_SCI_SRC_ACPWR |
				    EC_SCI_SRC_BATCRIT )) {
				battery_events |= data;
			} else if (data == EC_SCI_SRC_EBOOK) {
				if (propagate_events)
					send_ebook_state();
			}

			if (data == EC_SCI_SRC_ACPWR)
				set_acpwr_state(!!propagate_events);
		}
	} while (data && !ret);

	if (wackup_source && battery_events == 0) {
		/* gratuitous, in case status changed while we
		 * slept.  we want user-level to reexamine
		 * current battery and AC state.
		 */
		battery_events = EC_SCI_SRC_ACPWR |
		    EC_SCI_SRC_BATSOC | EC_SCI_SRC_BATTERY;
	}

	if (battery_events && battery_callback && propagate_events) {
		
		/* Older EC versions didn't distinguish between AC and battery
		   events */
		if (olpc_platform_info.ecver < 0x51)
			battery_events = EC_SCI_SRC_BATTERY | EC_SCI_SRC_ACPWR;

		invoke_battery_callback(battery_events);
	}

	if (ret)
		printk(KERN_WARNING "Failed to clear SCI queue!\n");
}

static void battery_event_queue(struct work_struct *unused)
{
	invoke_battery_callback(EC_SCI_SRC_ACPWR |
		    EC_SCI_SRC_BATSOC | EC_SCI_SRC_BATTERY);
}

static DECLARE_WORK(sci_work, process_sci_queue);
static DECLARE_WORK(battery_event_work, battery_event_queue);

static void invoke_battery_callback(unsigned long events)
{
	void (*cbk)(unsigned long);
	
	spin_lock(&battery_callback_lock);
	cbk = battery_callback;
	spin_unlock(&battery_callback_lock);

	if (cbk)
		cbk(events);
}

void olpc_register_battery_callback(void (*f)(unsigned long))
{
	spin_lock(&battery_callback_lock);
	battery_callback = f;
	spin_unlock(&battery_callback_lock);
}
EXPORT_SYMBOL_GPL(olpc_register_battery_callback);

void olpc_deregister_battery_callback(void)
{
	spin_lock(&battery_callback_lock);
	battery_callback = NULL;
	spin_unlock(&battery_callback_lock);
	cancel_work_sync(&sci_work);
}
EXPORT_SYMBOL_GPL(olpc_deregister_battery_callback);

void olpc_ec_disable_wlan(void)
{
	olpc_ec_cmd(EC_WLAN_ENTER_RESET, NULL, 0, NULL, 0);
	wlan_enabled = 0;
}
EXPORT_SYMBOL_GPL(olpc_ec_disable_wlan);

void olpc_ec_enable_wlan(void)
{
	olpc_ec_cmd(EC_WLAN_LEAVE_RESET, NULL, 0, NULL, 0);
	wlan_enabled = 1;
}
EXPORT_SYMBOL_GPL(olpc_ec_enable_wlan);

int olpc_ec_wlan_enabled(void)
{
	return wlan_enabled;
}
EXPORT_SYMBOL_GPL(olpc_ec_wlan_enabled);

static irqreturn_t olpc_pm_interrupt(int irq, void *id)
{
	uint32_t sts, gpe = 0;
	int scheduled_ec = 0;

	sts = inl(acpi_base + PM1_STS);
	outl(sts | 0xFFFF, acpi_base + PM1_STS);

	if (olpc_board_at_least(olpc_board(BOARD_XO_1_B2))) {
		gpe = inl(acpi_base + PM_GPE0_STS);
		outl(0xFFFFFFFF, acpi_base + PM_GPE0_STS);
	}

	if (sts & CS5536_PM_RTC) {
		if (!wackup_source)
			wackup_source = "rtc alarm";
		printk(KERN_DEBUG "olpc-pm:  RTC wakeup event received\n");
	}

	if (sts & CS5536_PM_PWRBTN) {
		if (!wackup_source)
			wackup_source = "power button";
		printk(KERN_DEBUG "olpm-pm:  PM_PWRBTN %sevent received\n",
				sts & CS5536_PM_WAK ? "wakeup " : "");
		if (!(sts & CS5536_PM_WAK)) {
			input_report_key(pm_inputdev, KEY_POWER, 1);
			input_sync(pm_inputdev);
			/* Do we need to delay this? */
			input_report_key(pm_inputdev, KEY_POWER, 0);
			input_sync(pm_inputdev);
		}
	}

	if (gpe & GPIO_WAKEUP_EC) {
		geode_gpio_clear(OLPC_GPIO_ECSCI, GPIO_NEGATIVE_EDGE_STS);
		if (!wackup_source)
			wackup_source = "sci";
		schedule_work(&sci_work);
		scheduled_ec = 1;
	}

	/*
 	 * See http://dev.laptop.org/ticket/5703 for details
 	 * on why we do what we do below, specifically the udelay().
 	 */
	geode_gpio_clear(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);

	if (geode_gpio_isset(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_STS)) {
		geode_gpio_set(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_STS);
	}

	if (geode_gpio_isset(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_STS)) {
		geode_gpio_set(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_STS);
	}

	geode_gpio_clear(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_EN);
	geode_gpio_clear(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_EN);

	udelay(100);

	lid_state = !geode_gpio_isset(OLPC_GPIO_LID, GPIO_READ_BACK);
	input_report_switch(lid_inputdev, SW_LID, lid_state);

	input_sync(lid_inputdev);

	if (gpe & GPIO_WAKEUP_LID) {
		if (!wackup_source)
			wackup_source = "lid";
	}

	/* Re-enable both events */
	geode_gpio_set(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_EN);
	geode_gpio_set(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_EN);
	geode_gpio_set(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);

	if (!scheduled_ec && wackup_source) {
		// sole purpose of this work is to signal gratuitous
		// battery events for non-EC wakeups
		schedule_work(&battery_event_work);
	}


	return IRQ_HANDLED;
}

static int olpc_ec_mask_write(unsigned int bits)
{
	u8 ec_byte;
	int ret;

	ec_byte = bits & 0xff;
	ret = olpc_ec_cmd(EC_WRITE_SCI_MASK, &ec_byte, 1, NULL, 0);

	return ret;
}

/*
 * For now, only support STR.  We also don't support suspending on
 * B1s, due to difficulties with the cafe FPGA.
 */
static int olpc_pm_state_valid(suspend_state_t pm_state)
{
        if (pm_state == PM_SUSPEND_MEM &&
			olpc_board_at_least(olpc_board(BOARD_XO_1_B2)))
                return 1;

        return 0;
}

/* This is a catchall function for operations that just don't belong
 * anywhere else.  Later we will evaluate if these belong in the
 * individual device drivers or the firmware.
 * If you add something to this function, please explain yourself with
 * a comment.
 */

extern void gxfb_flatpanel_control(int state);

static u32 gpio_wakeup[2];
static u64 irq_sources[4];
static u64 mfgpt_irq_msr, mfgpt_nr_msr;

void olpc_fixup_wakeup(void)
{
	u32 base = geode_gpio_base();
	int i;

	/* Enable the flatpanel sequencing as early as possible, because
	   it takes ~64ms to resume.  This probably belongs in the firmware */

	//gxfb_flatpanel_control(1);

	/* Tell the EC to stop inhibiting SCIs */
	olpc_ec_cmd(EC_SET_SCI_INHIBIT_RELEASE, NULL, 0, NULL, 0);

	/* Restore the interrupt sources */
	wrmsrl(MSR_PIC_YSEL_LOW, irq_sources[0]);
	wrmsrl(MSR_PIC_ZSEL_LOW, irq_sources[1]);
	wrmsrl(MSR_PIC_YSEL_HIGH, irq_sources[2]);
	wrmsrl(MSR_PIC_ZSEL_HIGH, irq_sources[3]);

	/* Restore the X and Y sources for GPIO */
	outl(gpio_wakeup[0], base + GPIO_MAP_X);
	outl(gpio_wakeup[1], base + GPIO_MAP_Y);

	/* Resture the MFGPT MSRs */
	wrmsrl(MSR_MFGPT_IRQ, mfgpt_irq_msr);
	wrmsrl(MSR_MFGPT_NR, mfgpt_nr_msr);

	for (i=0;i<2;i++) {
		/* tell the wireless module to restart USB communication */
		olpc_ec_cmd(EC_WAKE_UP_WLAN, NULL, 0, NULL, 0);
	}

	/*
	 * Re-enable all LID events
	 */
	if (olpc_board_at_least(olpc_board(BOARD_XO_1_B2))) {
		geode_gpio_clear(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);
		if (geode_gpio_isset(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_STS)) {
			geode_gpio_set(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_STS);
		}
		if (geode_gpio_isset(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_STS)) {
			geode_gpio_set(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_STS);
		}
		udelay(100);
		geode_gpio_set(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_EN);
		geode_gpio_set(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_EN);
		geode_gpio_set(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);
	}
}

int olpc_fixup_sleep(void)
{
	u32 base = geode_gpio_base();
	int i;

	/* Save the X and Y sources for GPIO */
	gpio_wakeup[0] = inl(base + GPIO_MAP_X);
	gpio_wakeup[1] = inl(base + GPIO_MAP_Y);

	/* Save the Y and Z  unrestricted sources */

	rdmsrl(MSR_PIC_YSEL_LOW, irq_sources[0]);
	rdmsrl(MSR_PIC_ZSEL_LOW, irq_sources[1]);
	rdmsrl(MSR_PIC_YSEL_HIGH, irq_sources[2]);
	rdmsrl(MSR_PIC_ZSEL_HIGH, irq_sources[3]);

	/* Turn off the MFGPT timers on the way down */

	for(i = 0; i < 8; i++) {
		u32 val = geode_mfgpt_read(i, MFGPT_REG_SETUP);

		if (val & MFGPT_SETUP_SETUP) {
			val &= ~MFGPT_SETUP_CNTEN;
			geode_mfgpt_write(i, MFGPT_REG_SETUP, val);
		}
	}

	/* Save the MFGPT MSRs */
	rdmsrl(MSR_MFGPT_IRQ, mfgpt_irq_msr);
	rdmsrl(MSR_MFGPT_NR, mfgpt_nr_msr);

	if (device_may_wakeup(&olpc_powerbutton_dev.dev))
		olpc_wakeup_mask |= CS5536_PM_PWRBTN;
	else
		olpc_wakeup_mask &= ~(CS5536_PM_PWRBTN);

	/*
	 * Optionally wake on lid open or close.
	 */
	if (device_may_wakeup(&olpc_lid_dev.dev)) {
		if (wake_on_lid & WAKE_ON_CLOSE)
		    geode_gpio_set(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_EN);
		else
		    geode_gpio_clear(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_EN);
		if (wake_on_lid & WAKE_ON_OPEN)
		    geode_gpio_set(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_EN);
		else
		    geode_gpio_clear(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_EN);

		// it seems like we shouldn't have to request LID wakeups
		// if we're not enabling either edge, but in practice, if
		// we don't do this, we don't get any lid events at all
		// following the resume in the neither-edge-enabled case.
		gpio_wake_events |= GPIO_WAKEUP_LID;
		if (wake_on_lid) {
			geode_gpio_set(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);
		} else {
			geode_gpio_clear(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);
		}
	} else {
		geode_gpio_clear(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);
		gpio_wake_events &= ~(GPIO_WAKEUP_LID);
	}

	/* 
	 * Cmd 0x32 tells the EC that we're going into suspend; this was
	 * added to work around hardware races related to SCI events.  This
	 * should cause the EC to inhibit further SCIs while MAIN_ON is
	 * transitioning low.
	 *
	 * There's also some sort of EC race whereby the EC gets its
	 * IBF/OBF flags confused and all future communication (after
	 * resuming) fails if we suspend too soon after updating
	 * the EC SCI mask.  Having this command after updating the
	 * SCI mask allows the EC enough time to finish doing what it's
	 * doing.
	 */
	return olpc_ec_cmd(EC_SET_SCI_INHIBIT, NULL, 0, NULL, 0);
}

static int olpc_pm_enter(suspend_state_t pm_state)
{
	int ret = -EINVAL;

        /* Only STR is supported */
        if (pm_state != PM_SUSPEND_MEM)
		goto fail;

	ret = olpc_fixup_sleep();
	if (ret)
		goto fail;

	/* Set the GPIO wakeup bits */
	outl(gpio_wake_events, acpi_base + PM_GPE0_EN);
	outl(0xFFFFFFFF, acpi_base + PM_GPE0_STS);

        /* Save CPU state */
        do_olpc_suspend_lowlevel();

	olpc_fixup_wakeup();

	/* Restore the SCI wakeup events */
	outl(gpio_wake_events, acpi_base + PM_GPE0_EN);

fail:
	return ret;
}

int asmlinkage olpc_do_sleep(u8 sleep_state)
{
	void *pgd_addr = __va(read_cr3());
	printk(KERN_ERR "olpc_do_sleep!\n"); /* this needs to remain here so
					      * that gcc doesn't optimize
					      * away our __va! */
	/* FIXME: Set the SCI bits we want to wake up on here */

	/* FIXME:  Set any other SCI events that we might want here */

	outl((olpc_wakeup_mask << 16) | 0xFFFF, acpi_base + PM1_STS);

	wackup_source = NULL;

	/* If we are in test mode, then just return (simulate a successful
	   suspend/resume).  Otherwise, if we are doing the real thing,
	   then go for the gusto */

 	if (olpc_pm_mode != PM_MODE_TEST) {
		__asm__ __volatile__("movl %0,%%eax" : : "r" (pgd_addr));
		__asm__("call *(%%edi); cld"
			: : "D" (&ofw_bios_entry));
		__asm__ __volatile__("movb $0x34, %al\n\t"
				     "outb %al, $0x70\n\t"
				     "movb $0x30, %al\n\t"
				     "outb %al, $0x71\n\t");

	}
	else if (test_timeout > 0) {
	  int t;

	  /* Delay N seconds for testing purposes */

	  for(t = 0; t < test_timeout; t++)
	    mdelay(1000);
	}

	return 0;
}

static void olpc_power_off(void)
{
	printk(KERN_INFO "OLPC power off sequence...\n");

	/* Enable all of these controls with 0 delay */
	outl(0x40000000, pms_base + PM_SCLK);
	outl(0x40000000, pms_base + PM_IN_SLPCTL);
	outl(0x40000000, pms_base + PM_WKXD);
	outl(0x40000000, pms_base + PM_WKD);

	/* Clear status bits (possibly unnecessary) */
	outl(0x0002ffff, pms_base  + PM_SSC);
	outl(0xffffffff, acpi_base + PM_GPE0_STS);

	/* Write SLP_EN bit to start the machinery */
	outl(0x00002000, acpi_base + PM1_CNT);
}

/* This code will slowly disappear as we fixup the issues in the BIOS */
#define OLPC_F_VSA             0x04
static void __init olpc_fixup_bios(void)
{
	unsigned long hi, lo;

	if (olpc_platform_info.flags & OLPC_F_VSA) {
		/* The VSA aggressively sets up the ACPI and PM register for
		 * trapping - its not enough to force these values in the BIOS -
		 * they seem to be changed during PCI init as well.
		 */

		/* Change the PM registers to decode to the DD */

		rdmsr(0x510100e2, lo, hi);
		hi |= 0x80000000;
		wrmsr(0x510100e2, lo, hi);

		/* Change the ACPI registers to decode to the DD */

		rdmsr(0x510100e3, lo, hi);
		hi |= 0x80000000;
		wrmsr(0x510100e3, lo, hi);
	}

	/* GPIO24 controls WORK_AUX */

	geode_gpio_set(OLPC_GPIO_WORKAUX, GPIO_OUTPUT_ENABLE);
	geode_gpio_set(OLPC_GPIO_WORKAUX, GPIO_OUTPUT_AUX1);

	if (olpc_board_at_least(olpc_board(BOARD_XO_1_B2))) {
		/* GPIO10 is connected to the thermal alarm */
		geode_gpio_set(OLPC_GPIO_THRM_ALRM, GPIO_INPUT_ENABLE);
		geode_gpio_set(OLPC_GPIO_THRM_ALRM, GPIO_INPUT_AUX1);

		/* Set up to get LID events */
		geode_gpio_set(OLPC_GPIO_LID, GPIO_INPUT_ENABLE);

		/* Clear edge detection and event enable for now */
		geode_gpio_clear(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);
		geode_gpio_clear(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_EN);
		geode_gpio_clear(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_EN);

		geode_gpio_set(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_STS);
		geode_gpio_set(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_STS);

		/* Set the LID to cause an PME event on group 6 */
		geode_gpio_event_pme(OLPC_GPIO_LID, 6);

		/* Set PME group 6 to fire the SCI interrupt */
		geode_gpio_set_irq(6, sci_irq);
	}

	geode_gpio_set(OLPC_GPIO_ECSCI, GPIO_INPUT_ENABLE);

	/* Clear pending events */

	geode_gpio_set(OLPC_GPIO_ECSCI, GPIO_NEGATIVE_EDGE_STS);
	geode_gpio_set(OLPC_GPIO_ECSCI, GPIO_POSITIVE_EDGE_STS);

	//geode_gpio_set(OLPC_GPIO_ECSCI, GPIO_NEGATIVE_EDGE_EN);
	geode_gpio_set(OLPC_GPIO_ECSCI, GPIO_EVENTS_ENABLE);

	/* Set the SCI to cause a PME event on group 7 */
	geode_gpio_event_pme(OLPC_GPIO_ECSCI, 7);

	/* And have group 6 also fire the SCI interrupt */
	geode_gpio_set_irq(7, sci_irq);
}

/* This provides a control file for setting up testing of the
   power management system.  For now, there is just one setting:
   "test" which means that we don't actually enter the power
   off routine.
*/

static const char * const pm_states[] = {
	[PM_MODE_NORMAL]  = "normal",
	[PM_MODE_TEST]    = "test",
};

extern struct mutex pm_mutex;

static ssize_t control_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	return sprintf(buf, "%s\n", pm_states[olpc_pm_mode]);
}

static ssize_t control_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
	int i, len;
	char *p;

	p = memchr(buf, '\n', n);
	len = p ? p - buf : n;

	/* Grab the mutex */
	mutex_lock(&pm_mutex);
	
	for(i = 0; i < PM_MODE_MAX; i++) {
		if (!strncmp(buf, pm_states[i], len)) {
			olpc_pm_mode = i;
			break;
		}
	}

	mutex_unlock(&pm_mutex);

	return (i == PM_MODE_MAX) ? -EINVAL : n;
}
       
static ssize_t timeout_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf) 
{
	return sprintf(buf, "%d\n", test_timeout);
}

static ssize_t timeout_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
	unsigned int t = simple_strtoul(buf, NULL, 0);
	test_timeout = t;

	return n;
}

static ssize_t wackup_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	return sprintf(buf, "%s\n", wackup_source ? wackup_source : "none");
}

static ssize_t wake_on_lid_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	char *when;
	switch (wake_on_lid) {
	case WAKE_ON_OPEN:
		when = "open";
		break;
	case WAKE_ON_CLOSE:
		when = "close";
		break;
	case WAKE_ON_OPEN|WAKE_ON_CLOSE:
		when = "always";
		break;
	default:
	    	when = "never";
		break;
	}
	return sprintf(buf, "%s\n", when);
}

static ssize_t wake_on_lid_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
	int len;
	char *p;

	p = memchr(buf, '\n', n);
	len = p ? p - buf : n;

	if (!strncmp(buf, "never", len))
		wake_on_lid = 0;
	else if (!strncmp(buf, "open", len))
		wake_on_lid = WAKE_ON_OPEN;
	else if (!strncmp(buf, "close", len))
		wake_on_lid = WAKE_ON_CLOSE;
	else if (!strncmp(buf, "always", len))
		wake_on_lid = WAKE_ON_OPEN|WAKE_ON_CLOSE;
	else
		return -EINVAL;
	
	return n;
}


static ssize_t lid_state_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	char *state;
	/* state may be unknown until we start tracking it in the interrupt
	 * handler.  better to do all the tracking there than introduce
	 * races by also playing with the enable bits here.
	 */
	if (lid_state == -1)
		state = "unknown";
	else if (lid_state)
		state = "closed";
	else
		state = "open";
	return sprintf(buf, "%s\n", state);
}

static ssize_t ebook_state_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	char *state;
	if (get_ebook_state())
		state = "closed";
	else
		state = "open";
	return sprintf(buf, "%s\n", state);
}


static ssize_t wlan_enabled_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	return sprintf(buf, "%u\n", olpc_ec_wlan_enabled());
}

#ifdef CONFIG_OLPC_RFKILL
extern void olpc_rfkill_block_xo_1(bool);
extern void olpc_rfkill_device_add_xo_1(void);
#else
void olpc_rfkill_block_xo_1(bool) { }
void olpc_rfkill_device_add_xo_1(void) { }
#endif

static ssize_t wlan_enabled_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
	unsigned int val;
	if (sscanf(buf, "%u", &val) != 1)
		return -EINVAL;
	if (val == 1) {
		olpc_ec_enable_wlan();
		olpc_rfkill_block_xo_1(0);
	} else if (val == 0) {
		olpc_ec_disable_wlan();
		olpc_rfkill_block_xo_1(1);
	}
	return n;
}

static struct kobj_attribute control_attr =
	__ATTR(olpc-pm, 0644, control_show, control_store);

static struct kobj_attribute test_attr =
	__ATTR(test-timeout, 0644, timeout_show, timeout_store);

static struct kobj_attribute wackup_attr =
	__ATTR(wakeup-source, 0400, wackup_show, NULL);

static struct kobj_attribute wake_on_lid_attr =
	__ATTR(wake-on-lid, 0644, wake_on_lid_show, wake_on_lid_store);

static struct kobj_attribute lid_state_attr =
	__ATTR(lid-state, 0400, lid_state_show, NULL);

static struct kobj_attribute ebook_state_attr =
	__ATTR(ebook-state, 0400, ebook_state_show, NULL);

static struct kobj_attribute wlanenabled_attr =
	__ATTR(wlan-enabled, 0644, wlan_enabled_show, wlan_enabled_store);

static struct attribute * olpc_attributes[] = {
	&control_attr.attr,
	&ebook_state_attr.attr,
	&lid_state_attr.attr,
	&test_attr.attr,
	&wackup_attr.attr,
	&wake_on_lid_attr.attr,
	&wlanenabled_attr.attr,
	NULL
};

static struct attribute_group olpc_attrs = {
	.attrs = olpc_attributes,
};

static ssize_t wackup_event_show(struct kobject *s, struct kobj_attribute *attr, char *buf);
static ssize_t wackup_event_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n);

static ssize_t wackup_all_show(struct kobject *s, struct kobj_attribute *attr, char *buf);
static ssize_t wackup_all_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n);

static struct kobj_attribute wackup_event_attr[] = {
	__ATTR(ps2event, 0600, wackup_event_show, wackup_event_store),
	__ATTR(battery_state, 0600, wackup_event_show, wackup_event_store),
	__ATTR(battery_soc, 0600, wackup_event_show, wackup_event_store),
	__ATTR(battery_error, 0600, wackup_event_show, wackup_event_store),
	__ATTR(ebook_mode_change, 0600, wackup_event_show, wackup_event_store),
	__ATTR(wlan, 0600, wackup_event_show, wackup_event_store),
	__ATTR(ac_power, 0600, wackup_event_show, wackup_event_store),
	__ATTR(battery_critical, 0600, wackup_event_show, wackup_event_store),
	__ATTR(all, 0600, wackup_all_show, wackup_all_store)
};

static DEFINE_RWLOCK(wackup_event_lock);

static ssize_t wackup_event_show(struct kobject *s, struct kobj_attribute *attr, char *buf) 
{
	u8 data;
	unsigned char shift = attr - wackup_event_attr;

	read_lock(&wackup_event_lock);
	olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &data, 1);
	read_unlock(&wackup_event_lock);

	return sprintf(buf, "%d\n", (data >> shift) & 1);
}

static ssize_t wackup_event_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n)
{
	u8 data;
	unsigned enabled;
	unsigned char shift = attr - wackup_event_attr;

	if (sscanf(buf, "%d\n", &enabled) != 1)
		return -EINVAL;

	write_lock(&wackup_event_lock);
	olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &data, 1);

	if (enabled)
		data |= 1 << shift;
	else
		data &= ~(1 << shift);

	olpc_ec_cmd(EC_WRITE_SCI_MASK, &data, 1, NULL, 0);
	write_unlock(&wackup_event_lock);

	return n;
}

static ssize_t wackup_all_show(struct kobject *s, struct kobj_attribute *attr, char *buf) 
{
	u8 data;

	read_lock(&wackup_event_lock);
	olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &data, 1);
	read_unlock(&wackup_event_lock);

	if (data == 0xff) 
		return sprintf(buf, "1\n");
	else
		return sprintf(buf, "0\n");
}

static ssize_t wackup_all_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n)
{
	unsigned enabled;
	u8 data;

	if (sscanf(buf, "%d\n", &enabled) != 1)
		return -EINVAL;

	if (enabled == 1)
		data = 0xff;
	else if (!enabled)
		data = 0;
	else
		return -EINVAL;

	write_lock(&wackup_event_lock);
	olpc_ec_cmd(EC_WRITE_SCI_MASK, &data, 1, NULL, 0);
	write_unlock(&wackup_event_lock);

	return n;
}

static struct attribute * olpc_wackup_event_attributes[] = {
	&wackup_event_attr[0].attr,
	&wackup_event_attr[1].attr,
	&wackup_event_attr[2].attr,
	&wackup_event_attr[3].attr,
	&wackup_event_attr[4].attr,
	&wackup_event_attr[5].attr,
	&wackup_event_attr[6].attr,
	&wackup_event_attr[7].attr,
	&wackup_event_attr[8].attr,
	NULL
};

static struct attribute_group olpc_wackup_event_attrs = {
	.attrs	= olpc_wackup_event_attributes,
	.name	= "wakeup_events"
};

static int __init alloc_inputdevs(void)
{
	int ret = -ENOMEM;

	pm_inputdev = input_allocate_device();
	if (!pm_inputdev)
		goto err;

	pm_inputdev->name = "OLPC PM";
	pm_inputdev->phys = "olpc_pm/input0";
	set_bit(EV_KEY, pm_inputdev->evbit);
	set_bit(KEY_POWER, pm_inputdev->keybit);

	ret = input_register_device(pm_inputdev);
	if (ret) {
		printk(KERN_ERR "olpc-pm:  failed to register PM input device: %d\n", ret);
		goto err;
	}

	lid_inputdev = input_allocate_device();
	if (!lid_inputdev)
		goto err;

	lid_inputdev->name = "OLPC lid switch";
	lid_inputdev->phys = "olpc_pm/input1";
	set_bit(EV_SW, lid_inputdev->evbit);
	set_bit(SW_LID, lid_inputdev->swbit);

	ret = input_register_device(lid_inputdev);
	if (ret) {
		printk(KERN_ERR "olpc-pm:  failed to register lid input device: %d\n", ret);
		goto err;
	}

	ebook_inputdev = input_allocate_device();
	if (!ebook_inputdev)
		goto err;

	ebook_inputdev->name = "OLPC ebook switch";
	ebook_inputdev->phys = "olpc_pm/input2";
	set_bit(EV_SW, ebook_inputdev->evbit);
	set_bit(SW_TABLET_MODE, ebook_inputdev->swbit);

	ret = input_register_device(ebook_inputdev);
	if (ret) {
		printk(KERN_ERR "olpc-pm:  failed to register ebook input device: %d\n", ret);
		goto err;
	}

	acpwr_inputdev = input_allocate_device();
	if (!acpwr_inputdev)
		goto err;

	acpwr_inputdev->name = "OLPC AC power jack";
	acpwr_inputdev->phys = "olpc_pm/input3";
	set_bit(EV_SW, acpwr_inputdev->evbit);
	set_bit(SW_DOCK, acpwr_inputdev->swbit);

	ret = input_register_device(acpwr_inputdev);
	if (ret) {
		printk(KERN_ERR "olpc-pm:  failed to register acpwr input device: %d\n", ret);
		goto err;
	}

	return ret;
err:
	if (acpwr_inputdev) {
		input_unregister_device(acpwr_inputdev);
		acpwr_inputdev = NULL;
	}
	if (ebook_inputdev) {
		input_unregister_device(ebook_inputdev);
		ebook_inputdev = NULL;
	}
	if (lid_inputdev) {
		input_unregister_device(lid_inputdev);
		lid_inputdev = NULL;
	}
	if (pm_inputdev) {
		input_unregister_device(pm_inputdev);
		pm_inputdev = NULL;
	}

	return ret;
}

static int __init olpc_pm_init(void)
{
	uint32_t lo, hi;
	int ret;

	if (!machine_is_olpc())
		return -ENODEV;

	acpi_base = geode_acpi_base();
	pms_base = geode_pms_base();

	if (!acpi_base || !pms_base)
	  return -ENODEV;

	pm_power_off = olpc_power_off;

	ret = alloc_inputdevs();
	if (ret)
		return ret;

	rdmsr(0x51400020, lo, hi);
	sci_irq = (lo >> 20) & 15;

	if (sci_irq) {
		printk(KERN_INFO "SCI is mapped to IRQ %d\n", sci_irq);
	} else {
		/* Zero doesn't mean zero -- it means masked */
		printk(KERN_INFO "SCI unmapped. Mapping to IRQ 3\n");
		sci_irq = 3;
		lo |= 0x00300000;
		wrmsrl(0x51400020, lo);
	}

	olpc_fixup_bios();

	lo = inl(pms_base + PM_FSD);

	/* Lock, enable failsafe, 4 seconds */
	outl(0xc001f400, pms_base + PM_FSD);

	/* Here we set up the SCI events we're interested in during
	 * real-time.  We have no sleep button, and the RTC doesn't make
	 * sense, so set up the power button
	 */

	outl(inl(acpi_base) | ((CS5536_PM_PWRBTN) << 16), acpi_base);

	if (olpc_board_at_least(olpc_board(BOARD_XO_1_B2))) {
		gpio_wake_events |= GPIO_WAKEUP_LID;

		/* Watch for both edges at startup */
		geode_gpio_set(OLPC_GPIO_LID, GPIO_NEGATIVE_EDGE_EN);
		geode_gpio_set(OLPC_GPIO_LID, GPIO_POSITIVE_EDGE_EN);

		/* Enable the event */
		geode_gpio_set(OLPC_GPIO_LID, GPIO_EVENTS_ENABLE);
	}

	/* Set up the EC SCI */

	gpio_wake_events |= GPIO_WAKEUP_EC;

	outl(gpio_wake_events, acpi_base + PM_GPE0_EN);
	outl(0xFFFFFFFF, acpi_base + PM_GPE0_STS);

	/* Select level triggered in PIC */

	if (sci_irq < 8) {
		lo = inb(0x4d0);
		lo |= 1 << sci_irq;
		outb(lo, 0x4d0);
	} else {
		lo = inb(0x4d1);
		lo |= 1 << (sci_irq - 8);
		outb(lo, 0x4d1);
	}
	/* Clear pending interrupt */
	outl(inl(acpi_base) | 0xFFFF, acpi_base);
	process_sci_queue(0);	/* we just want to flush the queue here */
	send_ebook_state();
	set_acpwr_state(1);

	/* Enable the interrupt */

	ret = request_irq(sci_irq, &olpc_pm_interrupt, 0, "SCI", &acpi_base);

	if (ret) {
		printk(KERN_ERR "Error registering SCI: %d\n", ret);
		return ret;
	}

	/* Enable wakeup from all events */
	olpc_ec_mask_write(EC_SCI_SRC_ALL);

	ofw_bios_entry.address = 0xF0000 + PAGE_OFFSET;
	suspend_set_ops(&olpc_pm_ops);

	sysfs_create_group(power_kobj, &olpc_attrs);
	sysfs_create_group(power_kobj, &olpc_wackup_event_attrs);

	return 0;
}


#if defined (CONFIG_RTC_DRV_CMOS) || defined (CONFIG_RTC_DRV_CMOS_MODULE)
struct resource rtc_platform_resource[2] = {
	{
		.flags		= IORESOURCE_IO,
		.start		= RTC_PORT(0),
		.end		= RTC_PORT(0) + RTC_IO_EXTENT
	},
	{
		.flags = IORESOURCE_IRQ,
		.start = 8,
		.end = 8,
	},
};


static void rtc_wake_on(struct device *dev)
{
	olpc_wakeup_mask |= CS5536_PM_RTC;
}

static void rtc_wake_off(struct device *dev)
{
	olpc_wakeup_mask &= ~(CS5536_PM_RTC);
}

static struct cmos_rtc_board_info rtc_info = {
	.rtc_day_alarm = 0,
	.rtc_mon_alarm = 0,
	.rtc_century = 0,
	.wake_on = rtc_wake_on,
	.wake_off = rtc_wake_off,
};

struct platform_device olpc_rtc_device = {
	.name = "rtc_cmos",
	.id = -1,
	.num_resources = ARRAY_SIZE(rtc_platform_resource),
	.dev.platform_data = &rtc_info,
	.resource = rtc_platform_resource,
};

static int __init olpc_platform_init(void)
{
	rdmsrl(MSR_RTC_DOMA_OFFSET, rtc_info.rtc_day_alarm);
	rdmsrl(MSR_RTC_MONA_OFFSET, rtc_info.rtc_mon_alarm);
	rdmsrl(MSR_RTC_CEN_OFFSET, rtc_info.rtc_century);

	(void)platform_device_register(&olpc_rtc_device);
	device_init_wakeup(&olpc_rtc_device.dev, 1);

	(void)platform_device_register(&olpc_powerbutton_dev);
	device_init_wakeup(&olpc_powerbutton_dev.dev, 1);

	(void)platform_device_register(&olpc_lid_dev);
	device_init_wakeup(&olpc_lid_dev.dev, 1);

	olpc_rfkill_device_add_xo_1();

	return 0;
}
arch_initcall(olpc_platform_init);
#endif /* CONFIG_RTC_DRV_CMOS */

static void olpc_pm_exit(void)
{
	/* Clear any pending events, and disable them */
	outl(0xFFFF, acpi_base+2);

	free_irq(sci_irq, &acpi_base);
	input_unregister_device(pm_inputdev);
	input_unregister_device(lid_inputdev);
	input_unregister_device(ebook_inputdev);
	input_unregister_device(acpwr_inputdev);
}

static struct platform_suspend_ops olpc_pm_ops = {
        .valid = olpc_pm_state_valid,
        .enter = olpc_pm_enter,
};

module_init(olpc_pm_init);
module_exit(olpc_pm_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("David Woodhouse <dwmw2@infradead.org>");
MODULE_DESCRIPTION("AMD Geode power management for OLPC CL1");
