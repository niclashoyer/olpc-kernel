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
#include <asm/io.h>

#define wBAT_VOLTAGE		0xf900 /* *9.76/32,    mV */
#define wBAT_CURRENT		0xf902 /* *15.625/120, mA */
#define wBAT_TEMP		0xf906 /* *256/1000,   °C */
#define wAMB_TEMP		0xf908 /* *256/1000,   °C */
#define SOC			0xf910 /*      percentage */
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

struct olpc_bat_attr_int {
	struct device_attribute dev_attr;
	unsigned short adr1, adr2;
	int mul, div;
};

#define ATTR_INT(_name, _adr1, _adr2, _mul, _div) {		\
	.dev_attr.attr.name = _name,				\
	.dev_attr.attr.mode = 0444,				\
	.dev_attr.show = olpc_bat_attr_int_show,		\
	.adr1 = _adr1,						\
	.adr2 = _adr2,						\
	.mul = _mul,						\
	.div = _div,						\
}

#define ATTR_BYTE(_name, _adr, _mul, _div) \
	ATTR_INT(_name, _adr, _adr+1, _mul, _div)
#define ATTR_WORD(_name, _adr, _mul, _div) \
	ATTR_INT(_name, _adr, _adr+1, _mul, _div)


static int lock_ec(void)
{
	unsigned long timeo = jiffies + HZ/20;

	while (1) {
                unsigned char lock = inb(0x6c) & 0x80;
                if (!lock)
                        return 0;
		if (time_after(jiffies, timeo))
			return 1;
                yield();
        }
}

static void unlock_ec(void)
{
        outb(0xff, 0x6c);
}

unsigned char read_ec_byte(unsigned short adr)
{
        outb(adr >> 8, 0x381);
        outb(adr, 0x382);
        return inb(0x383);
}

unsigned short read_ec_word(unsigned short adr)
{
        return (read_ec_byte(adr) << 8) | read_ec_byte(adr+1);
}
#if 0
unsigned long olpc_bat_status(struct battery_dev *cdev, unsigned long mask)
{
	unsigned long result = 0;
	unsigned short tmp;

	if (lock_ec()) {
		printk(KERN_ERR "Failed to lock EC for battery access\n");
		return BAT_STAT_ERROR;
	}

	if (mask & BAT_STAT_AC) {
		if (read_ec_byte(sPOWER_FLAG) & ADAPTER_IN)
			result |= BAT_STAT_AC;
	}
	if (mask & (BAT_STAT_PRESENT|BAT_STAT_FULL|BAT_STAT_FIRE|BAT_STAT_LOW|BAT_STAT_DISCHARGING)) {
		tmp = read_ec_byte(sMBAT_STATUS);
		
		if (tmp & sBAT_PRESENT)
			result |= BAT_STAT_PRESENT;
		if (tmp & sBAT_FULL)
			result |= BAT_STAT_FULL;
		if (tmp & sBAT_DESTROY)
			result |= BAT_STAT_FIRE;
		if (tmp & sBAT_LOW)
			result |= BAT_STAT_LOW;
		if (tmp & sBAT_DISCHG)
			result |= BAT_STAT_DISCHARGING;
	}
	if (mask & (BAT_STAT_CHARGING|BAT_STAT_OVERTEMP)) {
		tmp = read_ec_byte(sMCHARGE_STATUS);
		if (tmp & sBAT_CHARGE)
			result |= BAT_STAT_CHARGING;
		if (tmp & sBAT_OVERTEMP)
			result |= BAT_STAT_OVERTEMP;
	}
	unlock_ec();
	return result;
}
#endif
static int olpc_bat_attr_int_show(struct device *dev,
				  struct device_attribute *attr,
				  char *buf)
{
	struct olpc_bat_attr_int *battr = (void *)attr;
	long value;

	if (lock_ec())
		return -EIO;

	value = read_ec_byte(battr->adr1);
	if (battr->adr2)
		value |= read_ec_byte(battr->adr2) << 8;

	unlock_ec();

	value *= battr->mul;
	value /= battr->div;

	return 1 + sprintf(buf, "%ld\n", value);
}

static struct olpc_bat_attr_int attrs_int[] = {
	ATTR_WORD(BAT_INFO_VOLTAGE, wBAT_VOLTAGE, 9760,  32000),
	ATTR_WORD(BAT_INFO_CURRENT, wBAT_CURRENT, 15625, 120000),
	ATTR_WORD(BAT_INFO_TEMP1,   wBAT_TEMP,    1000,  256),
	ATTR_WORD(BAT_INFO_TEMP2,   wAMB_TEMP,    1000,  256),
	ATTR_BYTE(BAT_INFO_CHARGE_PCT, SOC,       1,     1)
};
#if 0
static int olpc_bat_attr_str_show(struct battery_dev *dev,
				  struct device_attribute *attr,
				  char *buf)
{
	struct olpc_bat_attr_int *battr = (void *)attr;
	int ret = 0;

	if (attr == BAT_INFO_TYPE) {
		snprintf(str, len, "OLPC");
	} else if (attr == BAT_INFO_TEMP1_NAME) {
		snprintf(str, len, "battery");
	} else if (attr == BAT_INFO_TEMP2_NAME) {
		snprintf(str, len, "ambient");
	} else if (!(read_ec_byte(sMBAT_STATUS) & sBAT_PRESENT)) {
		ret = -ENODEV;
	} else if (attr == BAT_INFO_TECHNOLOGY) {
		if (lock_ec())
			ret = -EIO;
		else {
			unsigned short tmp = read_ec_byte(sMCHARGE_STATUS);
			if (tmp & sBAT_NiMH)
				snprintf(str, len, "NiMH");
			else
				snprintf(str, len, "unknown");
		}
		unlock_ec();
	} else {
		ret = -EINVAL;
	}

	return ret;
}
#endif

static struct battery_dev olpc_bat = {
	.name = "OLPC battery",
	.type = PWRDEV_TYPE_BATTERY,
};

static struct battery_dev olpc_ac = {
	.name = "OLPC AC",
	.type = PWRDEV_TYPE_AC,
};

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

	ret = battery_device_register(NULL, &olpc_bat);
	if (ret)
		goto out_rel;

	ret = battery_device_register(NULL, &olpc_ac);
	if (ret) {
		battery_device_unregister(&olpc_bat);
	out_rel:
		release_region(0x380, 4);
		return ret;
	}
	for (i=0; i < ARRAY_SIZE(attrs_int); i++)
		device_create_file(olpc_bat.dev, &attrs_int[i].dev_attr);
	
	return ret;
}

void __exit olpc_bat_exit(void)
{
	int i;

	for (i=0; i < ARRAY_SIZE(attrs_int); i++)
		device_remove_file(olpc_bat.dev, &attrs_int[i].dev_attr);
	battery_device_unregister(&olpc_ac);
	battery_device_unregister(&olpc_bat);
	release_region(0x380, 4);
}


module_init(olpc_bat_init);
module_exit(olpc_bat_exit);

MODULE_AUTHOR("David Woodhouse <dwmw2@infradead.org>");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Battery class interface");
