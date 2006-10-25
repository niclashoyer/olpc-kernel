/*
 * Battery driver for One Laptop Per Child ($100 laptop) board.
 *
 *	© 2006 David Woodhouse <dwmw2@infradead.org>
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
#include <linux/platform_device.h>
#include <asm/io.h>

#define wBAT_VOLTAGE		0xf900	/* *9.76/32,    mV */
#define wBAT_CURRENT		0xf902	/* *15.625/120, mA */
#define wBAT_TEMP		0xf906	/* *256/1000,   °C */
#define wAMB_TEMP		0xf908	/* *256/1000,   °C */
#define SOC			0xf910	/*      percentage */
#define sMBAT_STATUS		0xfaa4
#define		sBAT_PRESENT		1
#define		sBAT_FULL		2
#define		sBAT_DESTROY		4
#define		sBAT_LOW			32
#define		sBAT_DISCHG		64
#define sMCHARGE_STATUS		0xfaa5
#define		sBAT_CHARGE		1
#define		sBAT_OVERTEMP		4
#define		sBAT_NiMH		8
#define sPOWER_FLAG		0xfa40
#define		ADAPTER_IN		1

/*********************************************************************
 *		EC locking and access
 *********************************************************************/

static int lock_ec(void)
{
	unsigned long timeo = jiffies + HZ / 20;

	while (1) {
		unsigned char lock = inb(0x6c) & 0x80;
		if (!lock)
			return 0;
		if (time_after(jiffies, timeo)) {
			printk(KERN_ERR "Failed to lock EC for battery access\n");
			return 1;
		}
		yield();
	}
}

static void unlock_ec(void)
{
	outb(0xff, 0x6c);
}

static unsigned char read_ec_byte(unsigned short adr)
{
	outb(adr >> 8, 0x381);
	outb(adr, 0x382);
	return inb(0x383);
}

unsigned short read_ec_word(unsigned short adr)
{
	return (read_ec_byte(adr) << 8) | read_ec_byte(adr + 1);
}

/*********************************************************************
 *		Status flags
 *********************************************************************/
static ssize_t olpc_ac_status_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	unsigned long status;

	if (lock_ec())
		return -EIO;

	if (!(read_ec_byte(sMBAT_STATUS) & sBAT_PRESENT)) {
		unlock_ec();
		return -ENODEV;
	}

	status = read_ec_byte(sPOWER_FLAG) & ADAPTER_IN;

	unlock_ec();

	return battery_attribute_show_ac_status(buf, status);
}

static struct device_attribute dev_attr_ac_status =
__ATTR(status, 0444, olpc_ac_status_show, NULL);

static ssize_t olpc_bat_status_show(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	unsigned long status = 0;
	unsigned short tmp;

	if (lock_ec())
		return -EIO;

	tmp = read_ec_byte(sMBAT_STATUS);

	if (tmp & sBAT_PRESENT)
		status |= BAT_STAT_PRESENT;
	if (tmp & sBAT_FULL)
		status |= BAT_STAT_FULL;
	if (tmp & sBAT_DESTROY)
		status |= BAT_STAT_CRITICAL;
	if (tmp & sBAT_LOW)
		status |= BAT_STAT_LOW;
	if (tmp & sBAT_DISCHG)
		status |= BAT_STAT_DISCHARGING;

	tmp = read_ec_byte(sMCHARGE_STATUS);
	if (tmp & sBAT_CHARGE)
		status |= BAT_STAT_CHARGING;
	if (tmp & sBAT_OVERTEMP)
		status |= BAT_STAT_OVERTEMP;

	unlock_ec();
	return battery_attribute_show_status(buf, status);
}
static struct device_attribute dev_attr_bat_status =
__ATTR(status, 0444, olpc_bat_status_show, NULL);

/*********************************************************************
 *		Integer attributes
 *********************************************************************/

struct olpc_bat_attr_int {
	struct device_attribute dev_attr;
	unsigned short adr;
	int mul, div;
};

#define ATTR_INT(_name, _adr, _mul, _div) {			\
	.dev_attr.attr.name = _name,				\
	.dev_attr.attr.mode = 0444,				\
	.dev_attr.show = olpc_bat_attr_int_show,		\
	.adr = _adr,						\
	.mul = _mul,						\
	.div = _div,						\
}

static int olpc_bat_attr_int_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct olpc_bat_attr_int *battr = (void *)attr;
	long value;

	if (lock_ec())
		return -EIO;

	if (!(read_ec_byte(sMBAT_STATUS) & sBAT_PRESENT)) {
		unlock_ec();
		return -ENODEV;
	}

	if (battr->adr == SOC) {
		value = read_ec_byte(battr->adr);
	} else {
		value = (signed short)read_ec_word(battr->adr);

		value *= battr->mul;
		value /= battr->div;
	}
	unlock_ec();

	return 1 + sprintf(buf, "%ld\n", value);
}

static struct olpc_bat_attr_int attrs_int[] = {
	ATTR_INT(BAT_INFO_VOLTAGE, wBAT_VOLTAGE, 9760, 32000),
	ATTR_INT(BAT_INFO_CURRENT, wBAT_CURRENT, 15625, 120000),
	ATTR_INT(BAT_INFO_TEMP1, wBAT_TEMP, 1000, 256),
	ATTR_INT(BAT_INFO_TEMP2, wAMB_TEMP, 1000, 256),
	ATTR_INT(BAT_INFO_CHARGE_PCT, SOC, 1, 1)
};

/*********************************************************************
 *		String attributes
 *********************************************************************/

struct olpc_bat_attr_str {
	struct device_attribute dev_attr;
	char *str;
};

#define ATTR_STR(_name, _str) {					\
	.dev_attr.attr.name = _name,				\
	.dev_attr.attr.mode = 0444,				\
	.dev_attr.show = olpc_bat_attr_str_show,		\
	.str = (char *)_str,					\
}

static int olpc_bat_attr_str_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct olpc_bat_attr_str *sattr = (void *)attr;
	unsigned short tmp;
	int ret = 0;

	/* Static strings are simple */
	if ((unsigned long)sattr->str > PAGE_SIZE) {
		return 1 + sprintf(buf, "%s\n", sattr->str);
	}

	if (lock_ec())
		ret = -EIO;

	if (!(read_ec_byte(sMBAT_STATUS) & sBAT_PRESENT))
		ret = -ENODEV;
	else
		switch ((unsigned long)sattr->str) {
		case 1:
			tmp = read_ec_byte(sMCHARGE_STATUS);
			if (tmp & sBAT_NiMH)
				ret = 1 + sprintf(buf, "NiMH\n");
			else
				ret = 1 + sprintf(buf, "unknown\n");
			break;
		default:
			printk(KERN_ERR "Unknown string type %p\n", sattr->str);
		}

	unlock_ec();
	return ret;
}

static struct olpc_bat_attr_str attrs_str[] = {
	ATTR_STR(BAT_INFO_TEMP1_NAME, "battery"),
	ATTR_STR(BAT_INFO_TEMP2_NAME, "ambient"),
	ATTR_STR(BAT_INFO_TECHNOLOGY, 1),
};

/*********************************************************************
 *		Initialisation
 *********************************************************************/

static struct battery_dev olpc_bat = {
	.name = "OLPC battery",
	.type = PWRDEV_TYPE_BATTERY,
	.status_cap = BAT_STAT_PRESENT|BAT_STAT_FULL|BAT_STAT_CRITICAL|
		      BAT_STAT_LOW|BAT_STAT_CHARGING|BAT_STAT_DISCHARGING|
		      BAT_STAT_OVERTEMP;
};

static struct battery_dev olpc_ac = {
	.name = "OLPC AC",
	.type = PWRDEV_TYPE_AC,
	.status_cap = BAT_STAT_PRESENT
};
static struct platform_device *bat_plat_dev;

int __init olpc_bat_init(void)
{
	int ret = -ENODEV;
	unsigned short tmp;
	int i;

	if (!request_region(0x380, 4, "battery"))
		return -EIO;

	if (lock_ec())
		goto out_rel;

	tmp = read_ec_word(0xfe92);
	unlock_ec();

	if (tmp != 0x380) {
		/* Doesn't look like OLPC EC, but unlock anyway */
		return -ENODEV;
	}

	bat_plat_dev =
	    platform_device_register_simple("olpc-battery", 0, NULL, 0);
	if (IS_ERR(bat_plat_dev))
		goto out_rel;

	ret = battery_device_register(&bat_plat_dev->dev, &olpc_bat);
	if (ret)
		goto out_plat;

	ret = battery_device_register(&bat_plat_dev->dev, &olpc_ac);
	if (ret) {
		battery_device_unregister(&olpc_bat);
	      out_plat:
		platform_device_unregister(bat_plat_dev);
	      out_rel:
		release_region(0x380, 4);
		return ret;
	}
	for (i = 0; i < ARRAY_SIZE(attrs_int); i++)
		device_create_file(olpc_bat.dev, &attrs_int[i].dev_attr);
	for (i = 0; i < ARRAY_SIZE(attrs_str); i++)
		device_create_file(olpc_bat.dev, &attrs_str[i].dev_attr);

	device_create_file(olpc_bat.dev, &dev_attr_bat_status);
	device_create_file(olpc_ac.dev, &dev_attr_ac_status);

	return ret;
}

void __exit olpc_bat_exit(void)
{
	int i;

	device_remove_file(olpc_bat.dev, &dev_attr_bat_status);
	device_remove_file(olpc_ac.dev, &dev_attr_ac_status);

	for (i = 0; i < ARRAY_SIZE(attrs_int); i++)
		device_remove_file(olpc_bat.dev, &attrs_int[i].dev_attr);
	for (i = 0; i < ARRAY_SIZE(attrs_str); i++)
		device_remove_file(olpc_bat.dev, &attrs_str[i].dev_attr);
	battery_device_unregister(&olpc_ac);
	battery_device_unregister(&olpc_bat);
	platform_device_unregister(bat_plat_dev);
	release_region(0x380, 4);
}

module_init(olpc_bat_init);
module_exit(olpc_bat_exit);

MODULE_AUTHOR("David Woodhouse <dwmw2@infradead.org>");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Battery class interface");
