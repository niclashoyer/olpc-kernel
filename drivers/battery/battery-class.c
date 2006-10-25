/*
 * Battery class core
 *
 *	© 2006 David Woodhouse <dwmw2@infradead.org>
 *
 * Based on LED Class support, by John Lenz and Richard Purdie:
 *
 *	© 2005 John Lenz <lenz@cs.wisc.edu>
 *	© 2005-2006 Richard Purdie <rpurdie@openedhand.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/battery.h>
#include <linux/spinlock.h>
#include <linux/err.h>
#include <linux/idr.h>

static struct class *battery_class;

static DEFINE_IDR(battery_idr);
static DEFINE_SPINLOCK(idr_lock);

ssize_t battery_attribute_show_status(char *buf, unsigned long status)
{
	ssize_t ret = 0;

	if (status & BAT_STAT_PRESENT)
		sprintf(buf, "present");
	else
		sprintf(buf, "absent");

	if (status & BAT_STAT_LOW)
		strcat(buf, " low");

	if (status & BAT_STAT_FULL)
		strcat(buf, " full");

	if (status & BAT_STAT_CHARGING)
		strcat(buf, " charging");

	if (status & BAT_STAT_DISCHARGING)
		strcat(buf, " discharging");

	if (status & BAT_STAT_OVERTEMP)
		strcat(buf, " overtemp");

	if (status & BAT_STAT_CRITICAL)
		strcat(buf, " critical");

	if (status & BAT_STAT_CHARGE_DONE)
		strcat(buf, " charge-done");

	strcat(buf, "\n");
	ret = strlen(buf) + 1;
	return ret;
}

EXPORT_SYMBOL_GPL(battery_attribute_show_status);

ssize_t battery_attribute_show_ac_status(char *buf, unsigned long status)
{
	return 1 + sprintf(buf, "o%s-line\n", status ? "n" : "ff");
}

EXPORT_SYMBOL_GPL(battery_attribute_show_ac_status);

static ssize_t battery_attribute_show_caps(struct device *dev,
					   struct device_attribute *attr,
					   char *buf)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);

	if (battery_dev->type == PWRDEV_TYPE_AC)
		return battery_attribute_show_ac_status(buf,
						     battery_dev->status_cap);
	else
		return battery_attribute_show_status(buf,
						     battery_dev->status_cap);
}

static ssize_t battery_attribute_show_name(struct device *dev,
					   struct device_attribute *attr,
					   char *buf)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);
	return 1 + sprintf(buf, "%s\n", battery_dev->name);
}

static const char *dev_types[] = { "battery", "ac" };

static ssize_t battery_attribute_show_type(struct device *dev,
					   struct device_attribute *attr,
					   char *buf)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);

	return 1 + sprintf(buf, "%s\n", dev_types[battery_dev->type]);
}

static DEVICE_ATTR(status_cap, 0444, battery_attribute_show_caps, NULL);
static DEVICE_ATTR(name, 0444, battery_attribute_show_name, NULL);
static DEVICE_ATTR(type, 0444, battery_attribute_show_type, NULL);

/**
 * battery_dev_register - register a new object of battery_dev class.
 * @dev: The device to register.
 * @battery_dev: the battery_dev structure for this device.
 */
int battery_device_register(struct device *parent,
			    struct battery_dev *battery_dev)
{
	int err;

	if (battery_dev->type < PWRDEV_TYPE_BATTERY
	    || battery_dev->type > PWRDEV_TYPE_AC)
		return -EINVAL;

	do {
		if (unlikely(!idr_pre_get(&battery_idr, GFP_KERNEL)))
			return -ENOMEM;

		spin_lock(&idr_lock);
		err = idr_get_new(&battery_idr, NULL, &battery_dev->id);
		spin_unlock(&idr_lock);
	} while (err == -EAGAIN);

	if (unlikely(err))
		return err;

	battery_dev->dev = device_create(battery_class, parent, 0,
					 "psu_%d", battery_dev->id);

	if (unlikely(IS_ERR(battery_dev->dev))) {
		spin_lock(&idr_lock);
		idr_remove(&battery_idr, battery_dev->id);
		spin_unlock(&idr_lock);
		return PTR_ERR(battery_dev->dev);
	}

	dev_set_drvdata(battery_dev->dev, battery_dev);

	/* register the attributes */
	device_create_file(battery_dev->dev, &dev_attr_status_cap);
	device_create_file(battery_dev->dev, &dev_attr_type);
	device_create_file(battery_dev->dev, &dev_attr_name);

	dev_info(battery_dev->dev, "Registered power source\n");

	return 0;
}

EXPORT_SYMBOL_GPL(battery_device_register);

/**
 * battery_dev_unregister - unregisters a object of battery_properties class.
 * @battery_dev: the battery device to unreigister
 *
 * Unregisters a previously registered via battery_dev_register object.
 */
void battery_device_unregister(struct battery_dev *battery_dev)
{
	device_remove_file(battery_dev->dev, &dev_attr_status_cap);
	device_remove_file(battery_dev->dev, &dev_attr_type);
	device_remove_file(battery_dev->dev, &dev_attr_name);

	device_unregister(battery_dev->dev);

	spin_lock(&idr_lock);
	idr_remove(&battery_idr, battery_dev->id);
	spin_unlock(&idr_lock);
}

EXPORT_SYMBOL_GPL(battery_device_unregister);

static int __init battery_init(void)
{
	battery_class = class_create(THIS_MODULE, "battery");
	if (IS_ERR(battery_class))
		return PTR_ERR(battery_class);
	return 0;
}

static void __exit battery_exit(void)
{
	class_destroy(battery_class);
}

subsys_initcall(battery_init);
module_exit(battery_exit);

MODULE_AUTHOR("David Woodhouse <dwmw2@infradead.org>");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Battery class interface");
