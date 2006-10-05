/*
 * Copyright (C) 2006 Advanced Micro Devices, Inc.
 *
 * This program is free software.  You can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation: either version 1 or
 * (at your option) any later version.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/err.h>
#include <linux/fb.h>
#include <linux/platform_device.h>
#include <linux/backlight.h>
#include "../geode/gxfb_dcon.h"

static struct backlight_device *dconbl_dev;

static int dconbl_set(struct backlight_device *dev) {

	int level = dev->props->brightness;
	int power = dev->props->power;

	/* If we are blanking, then just turn off the backlight all together */

	if (power != FB_BLANK_UNBLANK)
	  level = 0;

	dcon_set_backlight(level);
	return 0;
}

static int dconbl_get(struct backlight_device *dev) {
	return dcon_get_backlight();
}

static struct backlight_properties dcon_data = {
	.owner = THIS_MODULE,
	.get_brightness = dconbl_get,
	.update_status = dconbl_set,
	.max_brightness = 15
};

static int dconbl_probe(struct platform_device *dev) 
{
	dconbl_dev = backlight_device_register("dcon-bl", NULL, &dcon_data);
	
	if (IS_ERR(dconbl_dev))
		return PTR_ERR(dconbl_dev);
	
	dcon_data.brightness = dcon_get_backlight();
	return 0;
}

static int dconbl_remove(struct platform_device *dev) 
{
	backlight_device_unregister(dconbl_dev);
	return 0;
}

/* Note:  We dont define suspend and resume functions here - 
   we cannot assume the user wanted the backlight to be changed
   while in the suspended mode
*/

static struct platform_driver dconbl_driver = {
	.probe = dconbl_probe,
	.remove = dconbl_remove,
	.driver = { 
		.name = "dcon-bl"
	}
};

static int __init dconbl_init(void) {
	return platform_driver_register(&dconbl_driver);
}

static void __exit dconbl_exit(void) {
	platform_driver_unregister(&dconbl_driver);
}

module_init(dconbl_init);
module_exit(dconbl_exit);

MODULE_AUTHOR("Advanced Micro Devices, Inc.");
MODULE_DESCRIPTION("OLPC DCON backlight Driver");
MODULE_LICENSE("GPL");
