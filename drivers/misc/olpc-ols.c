/*
 *  olpc-ols.c - Linux kernel module for reading Outdoor Light Sensor
 *		 value through the EC for OLPC.
 *
 *  Copyright (c) 2011 One Laptop Per Child
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

/*
 * The "level" sysfs node reports the current OLS reading.  This is a raw
 * value, representing a decay time in milliseconds of charge applied to a
 * reverse-biased light-emitting diode.  Bright light causes short values,
 * darkness long values.
 *
 * The "low_lim" and "high_lim" values control the operation of the input
 * device.  The device implements a virtual switch, whcih turns "on" when
 * the low_lim threshold is crossed, and "off" when crossing the high_lim
 * threshold.  If either threshold is zero, no input events are sent.
 *
 * "ceiling" limits the maximum value which will be recorded by the EC. 
 * The maximum value will be the larger of "ceiling" and "high_lim". 
 * Normally "ceiling" will be kept small, since the notification device is
 * the primary driver access, and values larger than "high_lim" aren't
 * useful in that case.  But if a bigger range of values is desired in
 * "level", "ceiling" can be raised.
 *
 * (It's desirable to keep the time spent recording the decay time to a
 * minimum, not only to decrease latency, because the OLS diode is adjacent
 * to the storage LED, which has to be disabled for the duration of the
 * measurement.)
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/platform_device.h>
#include <linux/input.h>
#include <mach/olpc-xo-1-75.h>


#ifdef CONFIG_OF
static struct of_device_id olpc_ols_driver_dt_ids[] = {
	{ .compatible = "olpc,xo-light-sensor", },
	{}
};
MODULE_DEVICE_TABLE(of, olpc_ols_driver_dt_ids);

#else
#define olpc_bat_driver_dt_ids NULL
#endif

#define SW_OLS_BRIGHT SW_CAMERA_LENS_COVER

typedef __le16 ecword_t;
#define ecword_to_cpu(w) le16_to_cpu(w)

struct olpc_ols {
	struct input_dev *ols_notify;
	int low_lim;
	int high_lim;
	int ceiling;
};

static struct olpc_ols *ols;

static int olpc_ols_show_level(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	uint16_t level = 0;
	int ret;

	ret = olpc_ec_cmd(CMD_READ_OLS, NULL, 0, (void *)&level, 2);

	return sprintf(buf, "%d\n", level);
}


static void olpc_ols_set_limits(void)
{
	int ret;
	unsigned char args[4];
	args[0] = ols->low_lim & 0xff;
	args[1] = (ols->low_lim >> 8) & 0xff;
	args[2] = ols->high_lim & 0xff;
	args[3] = (ols->high_lim >> 8) & 0xff;
	ret = olpc_ec_cmd(CMD_OLS_SET_LIMITS, args, 4, NULL, 0);
	if (ret) {
		ols->low_lim = ols->high_lim = 0;
	}
}

static void olpc_ols_get_limits(void)
{
	int ret;
	unsigned char args[4];
	if (ols->high_lim == -1 || ols->low_lim == -1) {
		ret = olpc_ec_cmd(CMD_OLS_GET_LIMITS, NULL, 0, args, 4);
		if (ret) {
			ols->low_lim = 0;
			ols->high_lim = 0;
			return;
		}
		ols->low_lim = (args[1] << 8) | args[0];
		ols->high_lim = (args[3] << 8) | args[2];
	}
}

static int olpc_ols_show_low_lim(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	olpc_ols_get_limits();
	return sprintf(buf, "%d\n", ols->low_lim);
}

static ssize_t olpc_ols_store_low_lim(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	unsigned int tmp;
	if (sscanf(buf, "%u", &tmp) != 1)
		return -EINVAL;

	olpc_ols_get_limits();
	ols->low_lim = tmp;
	olpc_ols_set_limits();

	return count;
}

static int olpc_ols_show_high_lim(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	olpc_ols_get_limits();
	return sprintf(buf, "%d\n", ols->high_lim);
}

static ssize_t olpc_ols_store_high_lim(struct device *dev,
				       struct device_attribute *attr,
				       const char *buf, size_t count)
{
	unsigned int tmp;
	if (sscanf(buf, "%u", &tmp) != 1)
		return -EINVAL;

	olpc_ols_get_limits();
	ols->high_lim = tmp;
	olpc_ols_set_limits();

	return count;
}

static int olpc_ols_show_ceiling(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	int ret;
	unsigned char args[2];
	if (ols->ceiling == -1) {
		ret = olpc_ec_cmd(CMD_OLS_GET_CEILING, NULL, 0, args, 2);
		if (ret)
			ols->ceiling = 0;
		else
			ols->ceiling = (args[1] << 8) | args[0];
	}
	return sprintf(buf, "%d\n", ols->ceiling);
}

static ssize_t olpc_ols_store_ceiling(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	int ret;
	unsigned char args[4];
	unsigned int tmp;

	if (sscanf(buf, "%u", &tmp) != 1)
		return -EINVAL;

	ols->ceiling = tmp;
	args[0] = ols->ceiling & 0xff;
	args[1] = (ols->ceiling >> 8) & 0xff;
	ret = olpc_ec_cmd(CMD_OLS_SET_CEILING, args, 2, NULL, 0);
	if (ret)
		ols->ceiling = 0;

	return count;
}

/* note: name-change transition.  power_state will go away soon. */
static DEVICE_ATTR(power_state, 0444,
		   olpc_ols_show_level, NULL);
static DEVICE_ATTR(level, 0444,
		   olpc_ols_show_level, NULL);
static DEVICE_ATTR(high_lim, 0644,
		   olpc_ols_show_high_lim, olpc_ols_store_high_lim);
static DEVICE_ATTR(low_lim, 0644,
		   olpc_ols_show_low_lim, olpc_ols_store_low_lim);
static DEVICE_ATTR(ceiling, 0644,
		   olpc_ols_show_ceiling, olpc_ols_store_ceiling);

static const struct attribute *olpc_ols_attrs[] = {
	&dev_attr_power_state.attr,
	&dev_attr_level.attr,
	&dev_attr_low_lim.attr,
	&dev_attr_high_lim.attr,
	&dev_attr_ceiling.attr,
	NULL,
};

static void olpc_ols_notify(int event)
{
	pm_wakeup_event(ols->ols_notify->dev.parent, 1000);
	input_report_switch(ols->ols_notify, SW_OLS_BRIGHT,
		(event == EVENT_OLS_LOW_LIMIT));
	input_sync(ols->ols_notify);
}

static int olpc_ols_probe(struct platform_device *pdev)
{
	int ret;

	ols = kzalloc(sizeof(*ols), GFP_KERNEL);
	if (ols == NULL) {
		return -ENOMEM;
	}

	ols->high_lim = -1;
	ols->low_lim = -1;
	ols->ceiling = -1;

	ret = sysfs_create_files(&pdev->dev.kobj, olpc_ols_attrs);
	if (ret)
		goto out1;

	/* set up ols notification input device */
	ols->ols_notify = input_allocate_device();
	if (!ols->ols_notify) {
		ret = -ENOMEM;
		goto out2;
	}

	ols->ols_notify->name       = "OLPC OLS notify";
	ols->ols_notify->dev.parent = &pdev->dev;

	set_bit(EV_SW, ols->ols_notify->evbit);
	set_bit(SW_OLS_BRIGHT, ols->ols_notify->swbit);

	ret = input_register_device(ols->ols_notify);
	if (ret) {
		printk(KERN_ERR "olpc-ols: failed to register notify input device: %d\n", ret);
		goto out3;
	}

	olpc_ec_register_event_callback(olpc_ols_notify, EVENT_OLS_LOW_LIMIT);
	olpc_ec_register_event_callback(olpc_ols_notify, EVENT_OLS_HIGH_LIMIT);

	device_init_wakeup(&pdev->dev, 1);

	printk(KERN_INFO "OLPC Outdoor Light Sensor driver probed\n");
	return 0;

    out3:
	input_free_device(ols->ols_notify);
    out2:
	sysfs_remove_files(&pdev->dev.kobj, olpc_ols_attrs);
    out1:
	olpc_ec_deregister_event_callback(EVENT_OLS_LOW_LIMIT);
	olpc_ec_deregister_event_callback(EVENT_OLS_HIGH_LIMIT);
	return ret;

}

static int olpc_ols_remove(struct platform_device *pdev)
{
	input_free_device(ols->ols_notify);
	sysfs_remove_files(&pdev->dev.kobj, olpc_ols_attrs);
	olpc_ec_deregister_event_callback(EVENT_OLS_LOW_LIMIT);
	olpc_ec_deregister_event_callback(EVENT_OLS_HIGH_LIMIT);

	return 0;
}

#ifdef CONFIG_PM
static int olpc_ols_suspend(struct device *dev)
{
	if (!device_may_wakeup(dev)) {
		olpc_ec_disable_wakeup(EVENT_OLS_LOW_LIMIT);
		olpc_ec_disable_wakeup(EVENT_OLS_HIGH_LIMIT);
	}

	return 0;
}

static const struct dev_pm_ops olpc_ols_pm_ops = {
	.suspend	= olpc_ols_suspend,
};
#endif

static struct platform_driver olpc_ols_driver = {
	.probe		= olpc_ols_probe,
	.remove		= olpc_ols_remove,
	.driver = {
		.name	= "olpc-ols",
		.owner	= THIS_MODULE,
#ifdef CONFIG_PM
		.pm = &olpc_ols_pm_ops,
#endif
		.of_match_table = olpc_ols_driver_dt_ids,
	},
};

static int __init olpc_ols_init_module(void)
{
	return platform_driver_register(&olpc_ols_driver);
}
module_init(olpc_ols_init_module);

static void __exit olpc_ols_cleanup_module(void)
{
	return platform_driver_unregister(&olpc_ols_driver);
}
module_exit(olpc_ols_cleanup_module);

MODULE_AUTHOR("Saadia Baloch <saadia@laptop.org>");
MODULE_AUTHOR("Paul Fox <pgf@laptop.org>");
MODULE_DESCRIPTION("OLPC EC outdoor light sensor driver");
MODULE_LICENSE("GPL v2");
MODULE_VERSION("1.0");
