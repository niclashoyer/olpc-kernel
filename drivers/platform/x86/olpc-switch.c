/*
 *  olpc-switch.c
 *  (copied and trimmed from acpi/button.c)
 *
 *  Copyright (C) 2001, 2002 Andy Grover <andrew.grover@intel.com>
 *  Copyright (C) 2001, 2002 Paul Diefenbaugh <paul.s.diefenbaugh@intel.com>
 *  Copyright (C) 2009 Paul Fox <pgf@laptop.org>
 *
 * ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or (at
 *  your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful, but
 *  WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  59 Temple Place, Suite 330, Boston, MA 02111-1307 USA.
 *
 * ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/input.h>
#include <linux/pci.h>
#include <acpi/acpi_bus.h>
#include <acpi/acpi_drivers.h>

#define OLPC_SWITCH_CLASS		"olpc-switch"
#define OLPC_SWITCH_FILE_INFO		"info"
#define OLPC_SWITCH_FILE_STATE		"state"
#define OLPC_SWITCH_TYPE_UNKNOWN	0x00
#define OLPC_SWITCH_NOTIFY_STATUS	0x80

#define OLPC_SWITCH_SUBCLASS_EBOOK	"ebook"
#define OLPC_SWITCH_HID_EBOOK		"XO15EBK"
#define OLPC_SWITCH_DEVICE_NAME_EBOOK	"EBook Switch"
#define OLPC_SWITCH_TYPE_EBOOK		0x01

#define PREFIX 				"OLPC ACPI:"

// #define _COMPONENT		OLPC_SWITCH_COMPONENT
ACPI_MODULE_NAME("OLPC-switch");

MODULE_AUTHOR("Paul Fox");
MODULE_DESCRIPTION("OLPC XO-1.5 ebook switch driver");
MODULE_LICENSE("GPL");

static const struct acpi_device_id olpcswitch_device_ids[] = {
	{OLPC_SWITCH_HID_EBOOK,    0},
	{"", 0},
};
MODULE_DEVICE_TABLE(acpi, olpcswitch_device_ids);

static int olpc_switch_add(struct acpi_device *device);
static int olpc_switch_remove(struct acpi_device *device, int type);
static int olpc_switch_resume(struct acpi_device *device);
static void olpc_switch_notify(struct acpi_device *device, u32 event);
static int olpc_switch_info_open_fs(struct inode *inode, struct file *file);
static int olpc_switch_state_open_fs(struct inode *inode, struct file *file);

static struct acpi_driver olpc_switch_driver = {
	.name = "olpc-switch",
	.class = OLPC_SWITCH_CLASS,
	.ids = olpcswitch_device_ids,
	.ops = {
		.add = olpc_switch_add,
		.resume = olpc_switch_resume,
		.remove = olpc_switch_remove,
		.notify = olpc_switch_notify,
	},
};

struct olpc_switch {
	unsigned int type;
	struct input_dev *input;
	char phys[32];			/* for input device */
	unsigned long pushed;
};

static const struct file_operations olpc_switch_info_fops = {
	.owner = THIS_MODULE,
	.open = olpc_switch_info_open_fs,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static const struct file_operations olpc_switch_state_fops = {
	.owner = THIS_MODULE,
	.open = olpc_switch_state_open_fs,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

/* --------------------------------------------------------------------------
                              FS Interface (/proc)
   -------------------------------------------------------------------------- */

static struct proc_dir_entry *olpc_switch_dir;

static int olpc_switch_info_seq_show(struct seq_file *seq, void *offset)
{
	struct acpi_device *device = seq->private;

	seq_printf(seq, "type:                    %s\n",
		   acpi_device_name(device));
	return 0;
}

static int olpc_switch_info_open_fs(struct inode *inode, struct file *file)
{
	return single_open(file, olpc_switch_info_seq_show, PDE(inode)->data);
}

static int olpc_switch_state_seq_show(struct seq_file *seq, void *offset)
{
	struct acpi_device *device = seq->private;
	acpi_status status;
	unsigned long long state;

	status = acpi_evaluate_integer(device->handle, "EBK", NULL, &state);
	seq_printf(seq, "state:      %s\n",
		   ACPI_FAILURE(status) ? "unsupported" :
			(state ? "open" : "closed"));
	return 0;
}

static int olpc_switch_state_open_fs(struct inode *inode, struct file *file)
{
	return single_open(file, olpc_switch_state_seq_show, PDE(inode)->data);
}

static struct proc_dir_entry *acpi_ebook_dir;

static int olpc_switch_add_fs(struct acpi_device *device)
{
	struct olpc_switch *button = acpi_driver_data(device);
	struct proc_dir_entry *entry = NULL;

	switch (button->type) {
	case OLPC_SWITCH_TYPE_EBOOK:
		if (!acpi_ebook_dir)
			acpi_ebook_dir = proc_mkdir(OLPC_SWITCH_SUBCLASS_EBOOK,
						  olpc_switch_dir);
		entry = acpi_ebook_dir;
		break;
	}

	if (!entry)
		return -ENODEV;

	acpi_device_dir(device) = proc_mkdir(acpi_device_bid(device), entry);
	if (!acpi_device_dir(device))
		return -ENODEV;

	/* 'info' [R] */
	entry = proc_create_data(OLPC_SWITCH_FILE_INFO,
				 S_IRUGO, acpi_device_dir(device),
				 &olpc_switch_info_fops, device);
	if (!entry)
		return -ENODEV;

	/* show ebook state [R] */
	if (button->type == OLPC_SWITCH_TYPE_EBOOK) {
		entry = proc_create_data(OLPC_SWITCH_FILE_STATE,
					 S_IRUGO, acpi_device_dir(device),
					 &olpc_switch_state_fops, device);
		if (!entry)
			return -ENODEV;
	}

	return 0;
}

static int olpc_switch_remove_fs(struct acpi_device *device)
{
	struct olpc_switch *button = acpi_driver_data(device);

	if (acpi_device_dir(device)) {
		if (button->type == OLPC_SWITCH_TYPE_EBOOK)
			remove_proc_entry(OLPC_SWITCH_FILE_STATE,
					  acpi_device_dir(device));
		remove_proc_entry(OLPC_SWITCH_FILE_INFO,
				  acpi_device_dir(device));

		remove_proc_entry(acpi_device_bid(device),
				  acpi_device_dir(device)->parent);
		acpi_device_dir(device) = NULL;
	}

	return 0;
}

/* --------------------------------------------------------------------------
                                Driver Interface
   -------------------------------------------------------------------------- */
static int olpc_ebook_send_state(struct acpi_device *device)
{
	struct olpc_switch *button = acpi_driver_data(device);
	unsigned long long state;
	acpi_status status;

	status = acpi_evaluate_integer(device->handle, "EBK", NULL, &state);
	if (ACPI_FAILURE(status))
		return -ENODEV;

	/* input layer checks if event is redundant */
	input_report_switch(button->input, SW_TABLET_MODE, !state);
	input_sync(button->input);
	return 0;
}

static void olpc_switch_notify(struct acpi_device *device, u32 event)
{
	struct olpc_switch *button = acpi_driver_data(device);
	struct input_dev *input;

	switch (event) {
	case ACPI_FIXED_HARDWARE_EVENT:
		event = OLPC_SWITCH_NOTIFY_STATUS;
		/* fall through */
	case OLPC_SWITCH_NOTIFY_STATUS:
		input = button->input;
		if (button->type == OLPC_SWITCH_TYPE_EBOOK)
			olpc_ebook_send_state(device);

		acpi_bus_generate_proc_event(device, event, ++button->pushed);
		break;
	default:
		ACPI_DEBUG_PRINT((ACPI_DB_INFO,
				  "Unsupported event [0x%x]\n", event));
		break;
	}
}

static int olpc_switch_hw_enable(void)
{
	u_int8_t tmp;
	struct pci_dev *pdev;
	pdev = pci_get_device(PCI_VENDOR_ID_VIA,
			      PCI_DEVICE_ID_VIA_VX855, NULL);
	if (!pdev) {
		printk(KERN_ERR "olpc_switch_init: can't find VX855 PCI ID\n");
		return -ENODEV;
	}

	/* set the THRM# enable bit in Host Power Management Control reg */
	/* 8C (D1750) */
	pci_read_config_byte(pdev, 0x8c, &tmp);
	pci_write_config_byte(pdev, 0x8c, tmp|0x08);
	pci_dev_put(pdev);

	return 0;
}

static int olpc_switch_resume(struct acpi_device *device)
{
	struct olpc_switch *button = acpi_driver_data(device);
	int result;

	result = olpc_switch_hw_enable();
	if (result)
		return result;

	if (button->type == OLPC_SWITCH_TYPE_EBOOK)
		return olpc_ebook_send_state(device);
	return 0;
}

static int olpc_switch_add(struct acpi_device *device)
{
	struct olpc_switch *button;
	struct input_dev *input;
	char *hid, *name, *class;
	int error;

	button = kzalloc(sizeof(struct olpc_switch), GFP_KERNEL);
	if (!button)
		return -ENOMEM;

	device->driver_data = button;

	button->input = input = input_allocate_device();
	if (!input) {
		error = -ENOMEM;
		goto err_free_button;
	}

	hid = acpi_device_hid(device);
	name = acpi_device_name(device);
	class = acpi_device_class(device);

	if (!strcmp(hid, OLPC_SWITCH_HID_EBOOK)) {
		button->type = OLPC_SWITCH_TYPE_EBOOK;
		strcpy(name, OLPC_SWITCH_DEVICE_NAME_EBOOK);
		sprintf(class, "%s/%s",
			OLPC_SWITCH_CLASS, OLPC_SWITCH_SUBCLASS_EBOOK);
	} else {
		printk(KERN_ERR PREFIX "Unsupported hid [%s]\n", hid);
		error = -ENODEV;
		goto err_free_input;
	}

	error = olpc_switch_add_fs(device);
	if (error)
		goto err_free_input;

	snprintf(button->phys, sizeof(button->phys), "%s/button/input0", hid);

	input->name = name;
	input->phys = button->phys;
	input->id.bustype = BUS_HOST;
	input->id.product = button->type;
	input->dev.parent = &device->dev;

	switch (button->type) {
	case OLPC_SWITCH_TYPE_EBOOK:
		input->evbit[0] = BIT_MASK(EV_SW);
		set_bit(SW_TABLET_MODE, input->swbit);
		break;
	}

	error = input_register_device(input);
	if (error)
		goto err_remove_fs;
	if (button->type == OLPC_SWITCH_TYPE_EBOOK)
		olpc_ebook_send_state(device);

	if (device->wakeup.flags.valid) {
		/* Button's GPE is run-wake GPE */
		acpi_set_gpe(device->wakeup.gpe_device,
				  device->wakeup.gpe_number,
				  ACPI_GPE_ENABLE);
		acpi_enable_gpe(device->wakeup.gpe_device,
				device->wakeup.gpe_number,
				  ACPI_GPE_TYPE_WAKE_RUN);
		device->wakeup.state.enabled = 1;
	}

	printk(KERN_INFO PREFIX "%s [%s]\n", name, acpi_device_bid(device));
	return 0;

 err_remove_fs:
	olpc_switch_remove_fs(device);
 err_free_input:
	input_free_device(input);
 err_free_button:
	kfree(button);
	return error;
}

static int olpc_switch_remove(struct acpi_device *device, int type)
{
	struct olpc_switch *button = acpi_driver_data(device);

	olpc_switch_remove_fs(device);
	input_unregister_device(button->input);
	kfree(button);
	return 0;
}

static int __init olpc_switch_init(void)
{
	int result;

	result = olpc_switch_hw_enable();
	if (result)
		return result;

	olpc_switch_dir = proc_mkdir(OLPC_SWITCH_CLASS, acpi_root_dir);
	if (!olpc_switch_dir)
		return -ENODEV;

	result = acpi_bus_register_driver(&olpc_switch_driver);
	if (result < 0) {
		remove_proc_entry(OLPC_SWITCH_CLASS, acpi_root_dir);
		return -ENODEV;
	}

	return 0;
}

static void __exit olpc_switch_exit(void)
{
	acpi_bus_unregister_driver(&olpc_switch_driver);

	if (acpi_ebook_dir)
		remove_proc_entry(OLPC_SWITCH_SUBCLASS_EBOOK, olpc_switch_dir);
	remove_proc_entry(OLPC_SWITCH_CLASS, acpi_root_dir);
}

module_init(olpc_switch_init);
module_exit(olpc_switch_exit);
