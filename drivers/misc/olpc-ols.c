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

#include <linux/module.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/platform_device.h>
#include <mach/olpc-xo-1-75.h>

typedef __le16 ecword_t;
#define ecword_to_cpu(w) le16_to_cpu(w)

static int olpc_ols_get_power_state(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	uint16_t level = 0;
	olpc_ec_cmd(CMD_READ_OLS, NULL, 0, (void *)&level, 2);
	return (sprintf(buf, "%d", level));
}

static DEVICE_ATTR(power_state, S_IRUGO,
		   olpc_ols_get_power_state, NULL);

static int __devexit olpc_ols_remove(struct platform_device *pdev)
{
	sysfs_remove_file(&pdev->dev.kobj,
				&dev_attr_power_state.attr);
	return 0;
}

static struct platform_driver olpc_ols_driver = {
	.driver = {
		.name	= "olpc-ols",
		.owner	= THIS_MODULE,
	},
	.remove	= __devexit_p(olpc_ols_remove),
};

static int __init olpc_ols_init(void)
{
	struct platform_device *pdev;

	pdev = platform_device_register_simple("olpc-ols", 0, NULL, 0);
	if (pdev == NULL)
		return -ENODEV;
	else
		return(sysfs_create_file(&pdev->dev.kobj, 
					 &dev_attr_power_state.attr));

}
static void __exit olpc_ols_exit(void)
{
	platform_driver_unregister(&olpc_ols_driver);
}

MODULE_AUTHOR("Saadia Baloch <saadia@laptop.org>");
MODULE_DESCRIPTION("OLPC EC outdoor light sensor driver");
MODULE_LICENSE("GPL v2");
MODULE_VERSION("1.0");

module_init(olpc_ols_init);
module_exit(olpc_ols_exit);
