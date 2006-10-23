/*
 * Driver model for batteries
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
 *
 */
#ifndef __LINUX_BATTERY_H__
#define __LINUX_BATTERY_H__

struct device;
struct class_device;

/*
 * Battery Core
 */
#define BAT_STAT_AC		(1<<0)
#define BAT_STAT_PRESENT	(1<<1)
#define BAT_STAT_LOW		(1<<2)
#define BAT_STAT_FULL		(1<<3)
#define BAT_STAT_CHARGING	(1<<4)
#define BAT_STAT_DISCHARGING	(1<<5)
#define BAT_STAT_OVERTEMP	(1<<6)
#define BAT_STAT_FIRE		(1<<7)
#define BAT_STAT_CHARGE_DONE	(1<<8)

#define BAT_STAT_ERROR		(1<<31)

#define BAT_INFO_TEMP1		(0) /* °C/1000 */
#define BAT_INFO_TEMP1_NAME	(1) /* string */

#define BAT_INFO_TEMP2		(2) /* °C/1000 */
#define BAT_INFO_TEMP2_NAME	(3) /* string */

#define BAT_INFO_VOLTAGE	(4) /* mV */
#define BAT_INFO_VOLTAGE_DESIGN	(5) /* mV */

#define BAT_INFO_CURRENT	(6) /* mA */

#define BAT_INFO_CHARGE_RATE	(7) /* BAT_INFO_CHARGE_UNITS */
#define BAT_INFO_CHARGE		(8) /* BAT_INFO_CHARGE_UNITS */
#define BAT_INFO_CHARGE_MAX	(9) /* BAT_INFO_CHARGE_UNITS  */
#define BAT_INFO_CHARGE_LAST	(10) /* BAT_INFO_CHARGE_UNITS  */
#define BAT_INFO_CHARGE_LOW	(11) /* BAT_INFO_CHARGE_UNITS  */
#define BAT_INFO_CHARGE_WARN	(12) /* BAT_INFO_CHARGE_UNITS  */
#define BAT_INFO_CHARGE_UNITS	(13) /* string */
#define BAT_INFO_CHARGE_PCT	(14) /* % */

#define BAT_INFO_TIME_REMAINING	(15) /* seconds */

#define BAT_INFO_MANUFACTURER	(16) /* string */
#define BAT_INFO_TECHNOLOGY	(17) /* string */
#define BAT_INFO_MODEL		(18) /* string */
#define BAT_INFO_SERIAL		(19) /* string */
#define BAT_INFO_TYPE		(20) /* string */
#define BAT_INFO_OEM_INFO	(21) /* string */

struct battery_classdev {
	const char		*name;
	/* Capabilities of this battery driver */
	unsigned long		 capabilities, status_cap;

	/* Query functions */
	unsigned long		(*status)(struct battery_classdev *, unsigned long mask);
	int			(*query_long)(struct battery_classdev *, int attr, long *result);
	int			(*query_str)(struct battery_classdev *, int attr, char *str, ssize_t len);

	struct class_device	*class_dev;
	struct list_head	 node;	/* Battery Device list */
};

extern int battery_classdev_register(struct device *parent,
				     struct battery_classdev *battery_cdev);
extern void battery_classdev_unregister(struct battery_classdev *battery_cdev);

#endif /* __LINUX_BATTERY_H__ */
