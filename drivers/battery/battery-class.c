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

static struct class *battery_class;

/* OMFG we can't just have a single 'show' routine which is given the
   'class_attribute' as an argument -- we have to have 20-odd copies
   of almost identical routines */

static ssize_t battery_attribute_show_int(struct device *dev,
					  struct device_attribute *dev_attr,
					  char *buf, int attr)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);
	ssize_t ret = 0;
	long value;

	ret =  battery_dev->query_long(battery_dev, attr, &value);
	if (ret)
		return ret;

	sprintf(buf, "%ld\n", value);
	ret = strlen(buf) + 1;

	return ret;
}

static ssize_t battery_attribute_show_milli(struct device *dev,
					    struct device_attribute *dev_attr,
					    char *buf, int attr)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);
	ssize_t ret = 0;
	long value;

	ret = battery_dev->query_long(battery_dev, attr, &value);
	if (ret)
		return ret;

	sprintf(buf, "%ld.%03ld\n", value/1000, value % 1000);
	ret = strlen(buf) + 1;
	return ret;
}

static ssize_t battery_attribute_show_string(struct device *dev,
					     struct device_attribute *dev_attr,
					     char *buf, int attr)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);
	ssize_t ret = 0;

	ret = battery_dev->query_str(battery_dev, attr, buf, PAGE_SIZE-1);
	if (ret)
		return ret;

	strcat(buf, "\n");
	ret = strlen(buf) + 1;
	return ret;
}

static ssize_t battery_attribute_show_status(struct device *dev,
					     struct device_attribute *dev_attr,
					     char *buf)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);
	ssize_t ret = 0;
	unsigned long status;

	status = battery_dev->status(battery_dev, ~BAT_STAT_AC);
	if (status & BAT_STAT_ERROR)
		return -EIO;

	if (status & BAT_STAT_PRESENT)
		sprintf(buf, "present");
	else
		sprintf(buf, "absent");

	if (status & BAT_STAT_LOW)
		strcat(buf, ",low");

	if (status & BAT_STAT_FULL)
		strcat(buf, ",full");

	if (status & BAT_STAT_CHARGING)
		strcat(buf, ",charging");

	if (status & BAT_STAT_DISCHARGING)
		strcat(buf, ",discharging");

	if (status & BAT_STAT_OVERTEMP)
		strcat(buf, ",overtemp");

	if (status & BAT_STAT_FIRE)
		strcat(buf, ",on-fire");

	if (status & BAT_STAT_CHARGE_DONE)
		strcat(buf, ",charge-done");

	strcat(buf, "\n");
	ret = strlen(buf) + 1;
	return ret;
}

static ssize_t battery_attribute_show_ac_status(struct device *dev,
						struct device_attribute *dev_attr,
						char *buf)
{
	struct battery_dev *battery_dev = dev_get_drvdata(dev);
	ssize_t ret = 0;
	unsigned long status;

	status = battery_dev->status(battery_dev, BAT_STAT_AC);
	if (status & BAT_STAT_ERROR)
		return -EIO;

	if (status & BAT_STAT_AC)
		sprintf(buf, "on-line");
	else
		sprintf(buf, "off-line");

	strcat(buf, "\n");
	ret = strlen(buf) + 1;
	return ret;
}

/* Ew. We can't even use DEVICE_ATTR() if we want one named 'current' */
#define BATTERY_DEVICE_ATTR(_name, _attr, _type) \
static ssize_t battery_attr_show_##_attr(struct device *dev, struct device_attribute *attr, char *buf)	\
{										\
	return battery_attribute_show_##_type(dev, attr, buf, BAT_INFO_##_attr);	\
}										\
static struct device_attribute dev_attr_##_attr  = {		\
        .attr = { .name = _name, .mode = 0444, .owner = THIS_MODULE },		\
	.show = battery_attr_show_##_attr };

static DEVICE_ATTR(status,0444,battery_attribute_show_status, NULL);
static DEVICE_ATTR(ac,0444,battery_attribute_show_ac_status, NULL);
BATTERY_DEVICE_ATTR("temp1",TEMP1,milli);
BATTERY_DEVICE_ATTR("temp1_name",TEMP1_NAME,string);
BATTERY_DEVICE_ATTR("temp2",TEMP2,milli);
BATTERY_DEVICE_ATTR("temp2_name",TEMP2_NAME,string);
BATTERY_DEVICE_ATTR("voltage",VOLTAGE,milli);
BATTERY_DEVICE_ATTR("voltage_design",VOLTAGE_DESIGN,milli);
BATTERY_DEVICE_ATTR("current",CURRENT,milli);
BATTERY_DEVICE_ATTR("charge_rate",CHARGE_RATE,milli);
BATTERY_DEVICE_ATTR("charge_max",CHARGE_MAX,milli);
BATTERY_DEVICE_ATTR("charge_last",CHARGE_LAST,milli);
BATTERY_DEVICE_ATTR("charge_low",CHARGE_LOW,milli);
BATTERY_DEVICE_ATTR("charge_warn",CHARGE_WARN,milli);
BATTERY_DEVICE_ATTR("charge_unit",CHARGE_UNITS,string);
BATTERY_DEVICE_ATTR("charge_percent",CHARGE_PCT,int);
BATTERY_DEVICE_ATTR("time_remaining",TIME_REMAINING,int);
BATTERY_DEVICE_ATTR("manufacturer",MANUFACTURER,string);
BATTERY_DEVICE_ATTR("technology",TECHNOLOGY,string);
BATTERY_DEVICE_ATTR("model",MODEL,string);
BATTERY_DEVICE_ATTR("serial",SERIAL,string);
BATTERY_DEVICE_ATTR("type",TYPE,string);
BATTERY_DEVICE_ATTR("oem_info",OEM_INFO,string);

#define REGISTER_ATTR(_attr)						\
	if (battery_dev->capabilities & (1<<BAT_INFO_##_attr))		\
		device_create_file(battery_dev->dev, &dev_attr_##_attr);
#define UNREGISTER_ATTR(_attr)						\
	if (battery_dev->capabilities & (1<<BAT_INFO_##_attr))		\
		device_remove_file(battery_dev->dev, &dev_attr_##_attr);
/**
 * battery_dev_register - register a new object of battery_dev class.
 * @dev: The parent of the device to register.
 * @battery_dev: the battery_dev structure for this device.
 */
int battery_dev_register(struct device *parent,
			 struct battery_dev *battery_dev)
{
	battery_dev->dev = device_create(battery_class, parent, 0,
					 "%s", battery_dev->name);

	if (unlikely(IS_ERR(battery_dev->dev)))
		return PTR_ERR(battery_dev->dev);

	dev_set_drvdata(battery_dev->dev, battery_dev);

	/* register the attributes */
	device_create_file(battery_dev->dev, &dev_attr_status);

	if (battery_dev->status_cap & (1<<BAT_STAT_AC))
		device_create_file(battery_dev->dev, &dev_attr_ac);

	REGISTER_ATTR(TEMP1);
	REGISTER_ATTR(TEMP1_NAME);
	REGISTER_ATTR(TEMP2);
	REGISTER_ATTR(TEMP2_NAME);
	REGISTER_ATTR(VOLTAGE);
	REGISTER_ATTR(VOLTAGE_DESIGN);
	REGISTER_ATTR(CHARGE_PCT);
	REGISTER_ATTR(CURRENT);
	REGISTER_ATTR(CHARGE_RATE);
	REGISTER_ATTR(CHARGE_MAX);
	REGISTER_ATTR(CHARGE_LAST);
	REGISTER_ATTR(CHARGE_LOW);
	REGISTER_ATTR(CHARGE_WARN);
	REGISTER_ATTR(CHARGE_UNITS);
	REGISTER_ATTR(TIME_REMAINING);
	REGISTER_ATTR(MANUFACTURER);
	REGISTER_ATTR(TECHNOLOGY);
	REGISTER_ATTR(MODEL);
	REGISTER_ATTR(SERIAL);
	REGISTER_ATTR(TYPE);
	REGISTER_ATTR(OEM_INFO);

	dev_info(battery_dev->dev, "Registered battery device\n");

	return 0;
}
EXPORT_SYMBOL_GPL(battery_dev_register);

/**
 * battery_dev_unregister - unregisters a object of battery_properties class.
 * @battery_dev: the battery device to unreigister
 *
 * Unregisters a previously registered via battery_dev_register object.
 */
void battery_dev_unregister(struct battery_dev *battery_dev)
{
	device_remove_file(battery_dev->dev, &dev_attr_status);

	if (battery_dev->status_cap & (1<<BAT_STAT_AC))
		device_remove_file(battery_dev->dev, &dev_attr_ac);

	UNREGISTER_ATTR(TEMP1);
	UNREGISTER_ATTR(TEMP1_NAME);
	UNREGISTER_ATTR(TEMP2);
	UNREGISTER_ATTR(TEMP2_NAME);
	UNREGISTER_ATTR(VOLTAGE);
	UNREGISTER_ATTR(VOLTAGE_DESIGN);
	UNREGISTER_ATTR(CHARGE_PCT);
	UNREGISTER_ATTR(CURRENT);
	UNREGISTER_ATTR(CHARGE_RATE);
	UNREGISTER_ATTR(CHARGE_MAX);
	UNREGISTER_ATTR(CHARGE_LAST);
	UNREGISTER_ATTR(CHARGE_LOW);
	UNREGISTER_ATTR(CHARGE_WARN);
	UNREGISTER_ATTR(CHARGE_UNITS);
	UNREGISTER_ATTR(TIME_REMAINING);
	UNREGISTER_ATTR(MANUFACTURER);
	UNREGISTER_ATTR(TECHNOLOGY);
	UNREGISTER_ATTR(MODEL);
	UNREGISTER_ATTR(SERIAL);
	UNREGISTER_ATTR(TYPE);
	UNREGISTER_ATTR(OEM_INFO);

	device_unregister(battery_dev->dev);
}
EXPORT_SYMBOL_GPL(battery_dev_unregister);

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
