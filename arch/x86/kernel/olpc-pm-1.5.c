/* olpc-pm-1.5.c
 * (c) 2009 One Laptop per Child
 * based on olpc-pm.c, (c) 2006 Red Hat, Inc.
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
#include <linux/acpi.h>
#include <linux/pci.h>
#include <linux/pci_ids.h>
#include <asm/io.h>

#include <asm/olpc.h>

#define PROVIDE_EBOOK 0
#define PROVIDE_WLAN_ENABLED 0

#define OLPC_PM_CLASS			"olpc_pm"
#define OLPC_PM_DEVICE_NAME		"OLPC EC power management"

#undef PREFIX
#define PREFIX				"olpc-pm-1.5: "

// save a reference to the pci dev, to save time on resume
struct pci_dev *olpc_pm_pdev;

struct olpc_pm {
	acpi_handle handle;
	unsigned long gpe;
	unsigned long flags;
};

enum {
	OLPC_PM_FLAGS_HANDLERS_INSTALLED	/* GPE handler installed */
};

static const struct acpi_device_id olpc_pm_device_ids[] = {
	{"XO15EC", 0},
	{"", 0},
};


#if PROVIDE_EBOOK
static struct input_dev *ebook_inputdev;
static int ebook_state = -1;
#endif

static struct input_dev *acpwr_inputdev;
static int acpwr_state = -1;

static char *wakeup_source = "none";

#if PROVIDE_WLAN_ENABLED
static unsigned int wlan_enabled = 1;
#endif

static unsigned int wake_on_close = 0;

#if PROVIDE_EBOOK
static void __init init_ebook_state(void)
{
	if (olpc_ec_cmd(EC_READ_EB_MODE, NULL, 0, (unsigned char *) &ebook_state, 1)) {
		printk(KERN_WARNING PREFIX "failed to get EBOOK state!\n");
		ebook_state = 0;
	}
	ebook_state &= 1;

	/* the input layer needs to know what value to default to as well */
	input_report_switch(ebook_inputdev, SW_TABLET_MODE, ebook_state);
	input_sync(ebook_inputdev);
}
#endif

static void __init init_acpwr_state(void)
{
	uint8_t status;
	if (olpc_ec_cmd(EC_BAT_STATUS, NULL, 0, &status, 1)) {
		printk(KERN_WARNING PREFIX "failed to get ACPWR state!\n");
		acpwr_state = 0;
	}
	acpwr_state = !!(status & BAT_STAT_AC);

	/* the input layer needs to know what value to default to as well */
	input_report_switch(acpwr_inputdev, SW_DOCK, acpwr_state);
	input_sync(acpwr_inputdev);
}

static void (*battery_callback)(unsigned long);
static DEFINE_SPINLOCK(battery_callback_lock);

/* propagate_events is non-NULL if run from workqueue,
   NULL when called at init time to flush SCI queue */
static void process_sci_queue(struct work_struct *propagate_events)
{
	unsigned char data = 0;
	unsigned char battery_events = 0;
	int ret;

	while(1) {
		ret = olpc_ec_cmd(EC_SCI_QUERY, NULL, 0, &data, 1);
		if (ret)
			break;

		if (propagate_events)
			printk(KERN_DEBUG PREFIX "SCI 0x%x received\n", data);

		if (wakeup_source && !strcmp(wakeup_source, "ec")) {

			switch (data) {
			case EC_SCI_SRC_EMPTY: // 0
				wakeup_source = "empty sci";
				break;
			case EC_SCI_SRC_GAME:
				wakeup_source = "key press";
				break;
			case EC_SCI_SRC_BATTERY:
				wakeup_source = "battery";
				break;
			case EC_SCI_SRC_BATSOC:
				wakeup_source = "battery state change";
				break;
			case EC_SCI_SRC_BATERR:
				wakeup_source = "battery error";
				break;
			case EC_SCI_SRC_GPWAKE:
				wakeup_source = "timer";
				break;
			case EC_SCI_SRC_ACPWR:
				wakeup_source = "ac power";
				break;
			case EC_SCI_SRC_BATCRIT:
				wakeup_source = "battery critical";
				break;
			default:
				wakeup_source = "unknown";
			}
		}

		if (!data)
			break;

		if (data & (EC_SCI_SRC_BATERR | EC_SCI_SRC_BATSOC |
			    EC_SCI_SRC_BATTERY | EC_SCI_SRC_ACPWR |
			    EC_SCI_SRC_BATCRIT )) {
			battery_events |= data;
		}
#if PROVIDE_EBOOK
		else if (data == EC_SCI_SRC_EBOOK) {
			ebook_state = !ebook_state;
			if (propagate_events) {
				input_report_switch(ebook_inputdev,
					SW_TABLET_MODE, ebook_state);
				input_sync(ebook_inputdev);
			}
		}
#endif

		if (data == EC_SCI_SRC_ACPWR) {
			acpwr_state = !acpwr_state;
			if (propagate_events) {
				input_report_switch(acpwr_inputdev,
					SW_DOCK, acpwr_state);
				input_sync(acpwr_inputdev);
			}
		}
	}

	if (battery_events && battery_callback && propagate_events) {
		void (*cbk)(unsigned long);
		
		spin_lock(&battery_callback_lock);
		cbk = battery_callback;
		spin_unlock(&battery_callback_lock);

		cbk(battery_events);
	}

	if (ret)
		printk(KERN_WARNING PREFIX "Failed to clear SCI queue!\n");
}

static DECLARE_WORK(sci_work, process_sci_queue);



#define PCI_SDHCI_PM_CONTROL_STATUS	0x84
#define  PCI_SDHCI_PM_PME_STATUS	(1 << 15)
#define  PCI_SDHCI_PM_PME_ENABLE	(1 <<  8)

#define VX855_PMIO_GP_STATUS		0x420
#define VX855_PMIO_GP_RESUME_ENABLE	0x422
#define  VX855_PMIO_GP_EC       	(1 <<  1)
#define  VX855_PMIO_GP_EBOOK    	(1 << 10)
#define  VX855_PMIO_GP_LID      	(1 << 11)
#define  VX855_PMIO_GP_USB      	(1 << 14)

#define VX855_PMIO_PM_STATUS		0x400
#define VX855_PMIO_PM_RESUME_ENABLE	0x402
#define  VX855_PMIO_PM_RTC      	(1 << 10)
#define  VX855_PMIO_PM_PWR_BTN  	(1 <<  8)


/* determine wakeup reason.  examine the pertinent bits right
 * after wakeup, so we can record why it occurred.
 */
static void olpc_pm_wakeup_discover(int wakeup)
{
	u32 scratch;
	unsigned short enabled, status;

	if (!wakeup) {
		// suspending
		wakeup_source = NULL;
		return;
	}

	// look at wlan, rtc, lid, ebook, and ec sources, then
	//  subdivide the possible ec sources
	
	if (!olpc_pm_pdev)
		return;

	// WLAN, on sdhci slot 0
	pci_read_config_dword(olpc_pm_pdev,
		PCI_SDHCI_PM_CONTROL_STATUS, &scratch);
	status = (scratch & PCI_SDHCI_PM_PME_STATUS);
	enabled = (scratch & PCI_SDHCI_PM_PME_ENABLE);

	if (status && enabled ) {
		if (!wakeup_source)
			wakeup_source = "wlan packet";
	}

	// PM1-based devices
	enabled = inw(VX855_PMIO_PM_RESUME_ENABLE);
	status = inw(VX855_PMIO_PM_STATUS);

	if (status & enabled & VX855_PMIO_PM_RTC) {
		if (!wakeup_source)
			wakeup_source = "rtc alarm";
	}
	if (status & enabled & VX855_PMIO_PM_PWR_BTN) {
		if (!wakeup_source)
			wakeup_source = "power button";
	}

	// GPE-based devices
	enabled = inw(VX855_PMIO_GP_RESUME_ENABLE);
	status = inw(VX855_PMIO_GP_STATUS);

	if (status & enabled & VX855_PMIO_GP_EC) {
		if (!wakeup_source)
			wakeup_source = "ec";
		schedule_work(&sci_work);
	}
	if (status & enabled & VX855_PMIO_GP_EBOOK) {
		if (!wakeup_source)
			wakeup_source = "ebook";
	}
	if (status & enabled & VX855_PMIO_GP_LID) {
		if (!wakeup_source)
			wakeup_source = "lid";
	}

	if (!wakeup_source) {
		wakeup_source = "undetermined";
	}

	printk(KERN_INFO PREFIX "wakeup_source is '%s'\n", wakeup_source);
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


static u32 olpc_pm_gpe_handler(void *data)
{

	schedule_work(&sci_work);

	return ACPI_INTERRUPT_HANDLED;
}

int olpc_ec_mask_set(u8 bits)
{
	int ret;
	u8 byte;

	ret = olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &byte, 1);
	if (ret) { 
		printk(KERN_ERR PREFIX "error getting SCI mask: %d\n", ret);
		return ret;
	}

	byte |= bits;
	ret = olpc_ec_cmd(EC_WRITE_SCI_MASK, &byte, 1, NULL, 0);
	if (ret)
		printk(KERN_ERR PREFIX "error setting SCI mask: %d\n", ret);

	return ret;
}
EXPORT_SYMBOL_GPL(olpc_ec_mask_set);

int olpc_ec_mask_unset(u8 bits)
{
	int ret;
	u8 byte;

	ret = olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &byte, 1);
	if (ret) { 
		printk(KERN_ERR PREFIX "error getting SCI mask: %d\n", ret);
		return ret;
	}

	byte &= ~bits;
	ret = olpc_ec_cmd(EC_WRITE_SCI_MASK, &byte, 1, NULL, 0);
	if (ret)
		printk(KERN_ERR PREFIX "error setting SCI mask: %d\n", ret);

	return ret;
}
EXPORT_SYMBOL_GPL(olpc_ec_mask_unset);

/* This is a catchall function for operations that just don't belong
 * anywhere else.  Later we will evaluate if these belong in the
 * individual device drivers or the firmware.
 * If you add something to this function, please explain yourself with
 * a comment.
 */

void olpc_fixup_wakeup(void)
{

	/* Tell the EC to stop inhibiting SCIs */
	olpc_ec_cmd(EC_SET_SCI_INHIBIT_RELEASE, NULL, 0, NULL, 0);

}

int olpc_fixup_sleep(void)
{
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


static ssize_t wakeup_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	return sprintf(buf, "%s\n", wakeup_source ? wakeup_source : "none");
}

#if PROVIDE_WLAN_ENABLED
static ssize_t wlan_enabled_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	return sprintf(buf, "%u\n", wlan_enabled);
}

static ssize_t wlan_enabled_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
	unsigned int val;
	if (!sscanf(buf, "%u", &val) == 1) {
		return -EINVAL;
	}
	if (val == 1) {
		olpc_ec_cmd(EC_WLAN_LEAVE_RESET, NULL, 0, NULL, 0);
		wlan_enabled = 1;
	}
	else if (val == 0) {
		olpc_ec_cmd(EC_WLAN_ENTER_RESET, NULL, 0, NULL, 0);
		wlan_enabled = 0;
	}
	return n;
}
#endif

int lid_wake_on_close(int w_o_c)
{
	struct acpi_object_list arg_list;
	union acpi_object arg;
	acpi_status status;

	arg_list.count = 1;
	arg_list.pointer = &arg;
	arg.type = ACPI_TYPE_INTEGER;
	arg.integer.value = !!w_o_c;
	status = acpi_evaluate_object(NULL, "\\_SB.PCI0.LID.LIDW", &arg_list, NULL);
	if (ACPI_FAILURE(status)) {
		printk(KERN_WARNING PREFIX "failed to affect lid wake-on-close\n");
		return 1;
	}

	wake_on_close = !!w_o_c;

	return 0;
}

static ssize_t wake_on_close_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	return sprintf(buf, "%u\n", wake_on_close);
}

static ssize_t wake_on_close_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
	unsigned int val;
	if (!sscanf(buf, "%u", &val) == 1) {
		return -EINVAL;
	}

	lid_wake_on_close(val);
	
	return n;
}

static unsigned char ec_resp[4];
static unsigned int ec_resp_bytes;

static ssize_t user_ec_cmd_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
    	int i;
	char *p = buf;
	p += sprintf(p, "%02x", ec_resp[0]);
	for (i = 1; i < ec_resp_bytes; i++)
		p += sprintf(p, ", %02x", ec_resp[i]);
	return sprintf(p, "\n");
}

static ssize_t user_ec_cmd_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
#define EC_MAX_CMD_ARGS (4 + 1)   // cmd byte + 4 args
	unsigned char ec_cmd[EC_MAX_CMD_ARGS];
	unsigned int ec_cmd_int[EC_MAX_CMD_ARGS];
	int ec_cmd_bytes;
	int i, m;
	m = sscanf(buf, "%x:%u %x %x %x %x", &ec_cmd_int[0],
		&ec_resp_bytes,
		&ec_cmd_int[1], &ec_cmd_int[2], &ec_cmd_int[3], &ec_cmd_int[4]);
	if (m <= 0 || ec_resp_bytes > EC_MAX_CMD_ARGS) {
		printk(KERN_DEBUG PREFIX
			"bad ec cmd:  cmd:respcnt [arg ...]\n");
		return -EINVAL;
	}

	for (i = 0; i < EC_MAX_CMD_ARGS; i++)
		ec_cmd[i] = ec_cmd_int[i];

	ec_cmd_bytes = m - 2;

	printk(KERN_DEBUG PREFIX
		"sending cmd 0x%02x with %d args %02x %02x %02x %02x, expecting %d returns\n",
		ec_cmd[0], ec_cmd_bytes,
		ec_cmd[1], ec_cmd[2], ec_cmd[3], ec_cmd[4], ec_resp_bytes);

	olpc_ec_cmd((unsigned char)ec_cmd[0],
		(ec_cmd_bytes == 0) ? NULL : &ec_cmd[1], ec_cmd_bytes,
		ec_resp, ec_resp_bytes);

	printk(KERN_DEBUG PREFIX "response %02x %02x %02x %02x\n",
		ec_resp[0], ec_resp[1], ec_resp[2], ec_resp[3]);

	return n;
}
static struct kobj_attribute ec_cmd_attr =
	__ATTR(ec, 0644, user_ec_cmd_show, user_ec_cmd_store);


#ifdef EC_MS_TIMER_CMDS


static unsigned long ec_timer_value;

static ssize_t ec_timer_show(struct kobject *s, struct kobj_attribute *attr,
		char *buf)
{
	return sprintf(buf, "%lu\n", ec_timer_value);
}

static ssize_t ec_timer_store(struct kobject *s, struct kobj_attribute *attr,
		const char *buf, size_t n)
{
	unsigned long val;
	unsigned char ec_cmd[4];

	if (!sscanf(buf, "%lu", &val) == 1) {
		return -EINVAL;
	}
	if (val == 0) {
		olpc_ec_cmd(EC_CLEAR_GP_WAKEUP, NULL, 0, NULL, 0);
		ec_timer_value = 0;
		printk(KERN_DEBUG PREFIX "EC wakeup timer cleared\n");
	}
	else {
		ec_cmd[3] = (val & 0xff);
		ec_cmd[2] = (val & 0xff00) >> 8;
		ec_cmd[1] = (val & 0xff0000) >> 16;
		ec_cmd[0] = (val & 0xff000000) >> 24;
		olpc_ec_cmd(EC_SET_GP_WAKEUP, ec_cmd, 4, NULL, 0);
		ec_timer_value = val;
		printk(KERN_DEBUG PREFIX "EC wakeup timer set, %lu ms\n", val);
	}
	return n;
}
static struct kobj_attribute ec_timer_attr =
	__ATTR(wake-timer, 0644, ec_timer_show, ec_timer_store);
#endif

static struct kobj_attribute wakeup_attr =
	__ATTR(wakeup-source, 0400, wakeup_show, NULL);

#if PROVIDE_WLAN_ENABLED
static struct kobj_attribute wlanenabled_attr =
	__ATTR(wlan-enabled, 0644, wlan_enabled_show, wlan_enabled_store);
#endif

static struct kobj_attribute wake_on_close_attr =
	__ATTR(wake-on-close, 0644, wake_on_close_show, wake_on_close_store);

static struct attribute * olpc_attributes[] = {
	&ec_cmd_attr.attr,
#ifdef EC_MS_TIMER_CMDS
	&ec_timer_attr.attr,
#endif
	&wakeup_attr.attr,
#if PROVIDE_WLAN_ENABLED
	&wlanenabled_attr.attr,  // skip wlan (for now)
#endif
	&wake_on_close_attr.attr,  // skip wlan (for now)
	NULL
};

static struct attribute_group olpc_attrs = {
	.attrs = olpc_attributes,
};

static ssize_t wakeup_event_show(struct kobject *s, struct kobj_attribute *attr, char *buf);
static ssize_t wakeup_event_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n);

static ssize_t wakeup_all_show(struct kobject *s, struct kobj_attribute *attr, char *buf);
static ssize_t wakeup_all_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n);

static struct kobj_attribute wakeup_event_attr[] = {
	__ATTR(ps2event, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(battery_state, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(battery_soc, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(battery_error, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(ebook_mode_change, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(wlan, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(ac_power, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(battery_critical, 0600, wakeup_event_show, wakeup_event_store),
	__ATTR(all, 0600, wakeup_all_show, wakeup_all_store)
};

static DEFINE_RWLOCK(wakeup_event_lock);

static ssize_t wakeup_event_show(struct kobject *s, struct kobj_attribute *attr, char *buf) 
{
	u8 data;
	unsigned char shift = attr - wakeup_event_attr;

	read_lock(&wakeup_event_lock);
	olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &data, 1);
	read_unlock(&wakeup_event_lock);

	return sprintf(buf, "%d\n", (data >> shift) & 1);
}

static ssize_t wakeup_event_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n)
{
	u8 data;
	unsigned enabled;
	unsigned char shift = attr - wakeup_event_attr;

	if (sscanf(buf, "%d\n", &enabled) != 1)
		return -EINVAL;

	write_lock(&wakeup_event_lock);
	olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &data, 1);

	if (enabled)
		data |= 1 << shift;
	else
		data &= ~(1 << shift);

	olpc_ec_cmd(EC_WRITE_SCI_MASK, &data, 1, NULL, 0);
	write_unlock(&wakeup_event_lock);

	return n;
}

static ssize_t wakeup_all_show(struct kobject *s, struct kobj_attribute *attr, char *buf) 
{
	u8 data;

	read_lock(&wakeup_event_lock);
	olpc_ec_cmd(EC_READ_SCI_MASK, NULL, 0, &data, 1);
	read_unlock(&wakeup_event_lock);

	if (data == 0xff) 
		return sprintf(buf, "1\n");
	else
		return sprintf(buf, "0\n");
}

static ssize_t wakeup_all_store(struct kobject *s, struct kobj_attribute *attr, const char *buf, size_t n)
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

	write_lock(&wakeup_event_lock);
	olpc_ec_cmd(EC_WRITE_SCI_MASK, &data, 1, NULL, 0);
	write_unlock(&wakeup_event_lock);

	return n;
}

static struct attribute * olpc_wakeup_event_attributes[] = {
	&wakeup_event_attr[0].attr,
	&wakeup_event_attr[1].attr,
	&wakeup_event_attr[2].attr,
	&wakeup_event_attr[3].attr,
	// &wakeup_event_attr[4].attr,   // skip
#if PROVIDE_WLAN_ENABLED
	&wakeup_event_attr[5].attr,	 // skip
#endif
	&wakeup_event_attr[6].attr,
	&wakeup_event_attr[7].attr,
	&wakeup_event_attr[8].attr,
	NULL
};

static struct attribute_group olpc_wakeup_event_attrs = {
	.attrs	= olpc_wakeup_event_attributes,
	.name	= "wakeup_events"
};

static int __init alloc_inputdevs(void)
{
	int ret = -ENOMEM;

#if PROVIDE_EBOOK
	ebook_inputdev = input_allocate_device();
	if (!ebook_inputdev)
		goto err;

	ebook_inputdev->name = "OLPC ebook switch";
	ebook_inputdev->phys = "olpc_pm/input2";
	set_bit(EV_SW, ebook_inputdev->evbit);
	set_bit(SW_TABLET_MODE, ebook_inputdev->swbit);

	ret = input_register_device(ebook_inputdev);
	if (ret) {
		printk(KERN_ERR PREFIX "failed to register ebook input device: %d\n", ret);
		goto err;
	}
#endif

	acpwr_inputdev = input_allocate_device();
	if (!acpwr_inputdev)
		goto err;

	acpwr_inputdev->name = "OLPC AC power jack";
	acpwr_inputdev->phys = "olpc_pm/input3";
	set_bit(EV_SW, acpwr_inputdev->evbit);
	set_bit(SW_DOCK, acpwr_inputdev->swbit);

	ret = input_register_device(acpwr_inputdev);
	if (ret) {
		printk(KERN_ERR PREFIX "failed to register acpwr input device: %d\n", ret);
		goto err;
	}

	return ret;
err:
	if (acpwr_inputdev) {
		input_unregister_device(acpwr_inputdev);
		acpwr_inputdev = NULL;
	}
#if PROVIDE_EBOOK
	if (ebook_inputdev) {
		input_unregister_device(ebook_inputdev);
		ebook_inputdev = NULL;
	}
#endif

	return ret;
}

static int olpc_pm_install_handlers(struct olpc_pm *ec)
{
	acpi_status status;
	if (test_bit(OLPC_PM_FLAGS_HANDLERS_INSTALLED, &ec->flags))
		return 0;

	status = acpi_install_gpe_handler(NULL, ec->gpe,
				  ACPI_GPE_EDGE_TRIGGERED,
				  &olpc_pm_gpe_handler, ec);
	if (ACPI_FAILURE(status))
		return -ENODEV;
	acpi_set_gpe(NULL, ec->gpe, ACPI_GPE_ENABLE);
	acpi_enable_gpe(NULL, ec->gpe, ACPI_GPE_TYPE_WAKE_RUN);

	set_bit(OLPC_PM_FLAGS_HANDLERS_INSTALLED, &ec->flags);
	return 0;
}

static acpi_status
olpc_pm_parse_device(acpi_handle handle, u32 Level, void *context, void **retval)
{
	acpi_status status;
	unsigned long long tmp = 0;

	struct olpc_pm *ec = context;

	/* Get GPE bit assignment (EC events). */
	status = acpi_evaluate_integer(handle, "_GPE", NULL, &tmp);
	if (ACPI_FAILURE(status))
		return status;
	ec->gpe = tmp;

	ec->handle = handle;
	return AE_CTRL_TERMINATE;
}

static void olpc_pm_remove_handlers(struct olpc_pm *ec)
{
	if (ACPI_FAILURE(acpi_remove_gpe_handler(NULL, ec->gpe,
				&olpc_pm_gpe_handler)))
		printk(KERN_WARNING PREFIX "failed to remove gpe handler\n");
	clear_bit(OLPC_PM_FLAGS_HANDLERS_INSTALLED, &ec->flags);
}

static int olpc_pm_add(struct acpi_device *device)
{
	struct olpc_pm *ec = NULL;

	if (!device)
		return -EINVAL;
	strcpy(acpi_device_name(device), OLPC_PM_DEVICE_NAME);
	strcpy(acpi_device_class(device), OLPC_PM_CLASS);

	ec = kzalloc(sizeof(struct olpc_pm), GFP_KERNEL);
	if (!ec)
		return -ENOMEM;

	if (olpc_pm_parse_device(device->handle, 0, ec, NULL) !=
		AE_CTRL_TERMINATE) {
			kfree(ec);
			return -EINVAL;
	}

	ec->handle = device->handle;

	device->driver_data = ec;
	printk(KERN_INFO PREFIX "GPE = 0x%lx\n", ec->gpe);
#ifdef NEEDED
	olpc_pm_add_fs(device);
#endif
	return 0;
}

static int olpc_pm_remove(struct acpi_device *device, int type)
{
	struct olpc_pm *ec;

	if (!device)
		return -EINVAL;

	ec = acpi_driver_data(device);
	// olpc_pm_remove_fs(device);
	device->driver_data = NULL;
	kfree(ec);
	return 0;
}

static int olpc_pm_start(struct acpi_device *device)
{
	struct olpc_pm *ec;
	int ret = 0;

	if (!device)
		return -EINVAL;

	ec = acpi_driver_data(device);

	if (!ec)
		return -EINVAL;

	ret = olpc_pm_install_handlers(ec);

	return ret;
}

static int olpc_pm_stop(struct acpi_device *device, int type)
{
	struct olpc_pm *ec;
	if (!device)
		return -EINVAL;
	ec = acpi_driver_data(device);
	if (!ec)
		return -EINVAL;
	olpc_pm_remove_handlers(ec);

	return 0;
}

static struct acpi_driver olpc_pm_driver = {
	.name = "olpc_pm",
	.class = OLPC_PM_CLASS,
	.ids = olpc_pm_device_ids,
	.ops = {
		.add = olpc_pm_add,
		.remove = olpc_pm_remove,
		.start = olpc_pm_start,
//		.stop = olpc_pm_stop,
	},
};

void acpi_register_wakeup_examine_callback(void (*f)(int));

static int olpc_pm_init(void)
{
	int ret;

	if (!machine_is_olpc())
		return -ENODEV;

	/* Now register the driver for the EC */
	ret = acpi_bus_register_driver(&olpc_pm_driver);
	if (ret < 0) {
		return -ENODEV;
	}

	ret = alloc_inputdevs();
	if (ret)
		return ret;

	process_sci_queue(0);	/* we just want to flush the queue here */
#if PROVIDE_EBOOK
	init_ebook_state();
#endif
	init_acpwr_state();

	acpi_register_wakeup_examine_callback(olpc_pm_wakeup_discover);

	/* Enable wakeup from all events */
	olpc_ec_mask_set(EC_SCI_SRC_ALL);

	sysfs_create_group(power_kobj, &olpc_attrs);
	sysfs_create_group(power_kobj, &olpc_wakeup_event_attrs);

	olpc_pm_pdev = pci_get_device(PCI_VENDOR_ID_VIA, 0x95d0, NULL);
	if (!olpc_pm_pdev) {
		printk(KERN_ERR "olpc_pm_init: can't find VX855 PCI ID\n");
	}

    	printk(KERN_INFO PREFIX "EC manager initialized\n");

	return 0;
}


module_init(olpc_pm_init);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Paul Fox <pgf@laptop.org>, David Woodhouse <dwmw2@infradead.org>");
MODULE_DESCRIPTION("EC management for OLPC XO-1.5");
