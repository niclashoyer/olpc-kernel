/*
 * linux/drivers/leds/leds-olpc.c
 *
 * Copyright (C) 2006 Reynaldo H. Verdejo Pinochet <reynaldo@opendot.cl>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/config.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/leds.h>
#include <linux/io.h>

static unsigned char read_ec_byte(unsigned short adr)
{
	outb(adr >> 8, 0x381);
	outb(adr, 0x382);
	return inb(0x383);
}

static void write_ec_byte(unsigned char datum, unsigned short adr)
{
	outb(adr >> 8, 0x381);
	outb(adr, 0x382);
	outb(datum, 0x383);
}

static ssize_t write_value(enum led_brightness value)
{
	unsigned char tmp, mic, mic1;

	tmp = value;

	mic = read_ec_byte(0xfc11);
	mic1 = read_ec_byte(0xfc21);

	switch (tmp) {
		case 1:
			mic |= 1;
			mic1 |= 1;
			break;

		case 0:
			mic |= 1;
			mic1 &= ~1;
			break;
	}

	write_ec_byte(mic, 0xfc11);
	write_ec_byte(mic1, 0xfc21);

	return 1;
}

static void olpcled_brightness_set(struct led_classdev *led_cdev,
				enum led_brightness value)
{
	/* device doesnt support more than on/off states
	 * there is no brightness ramp
	 */

	if (value > 0) value = 1;
	if (value < 0) value = 0;
	
	write_value(value);

}

static struct led_classdev olpc_led = {
	.name				= "olpc:keyboard",
	.brightness_set		= olpcled_brightness_set,
};

#ifdef CONFIG_PM
static int olpcled_suspend(struct platform_device *dev, pm_message_t state)
{
	led_classdev_suspend(&olpc_led);
	return 0;
}

static int olpcled_resume(struct platform_device *dev)
{
	led_classdev_resume(&olpc_led);
	return 0;
}
#endif
								
static int olpcled_probe(struct platform_device *pdev)
{
	int ret;

	ret = led_classdev_register(&pdev->dev, &olpc_led);
	return ret;
}


static int olpcled_remove(struct platform_device *pdev)
{
	release_region(0x380, 4);
	led_classdev_unregister(&olpc_led);
	return 0;
}

static struct platform_driver olpcled_driver = {
	.probe      = olpcled_probe,
	.remove     = olpcled_remove,
#ifdef CONFIG_PM
	.suspend    = olpcled_suspend,
	.resume     = olpcled_resume,
#endif
	.driver     = {
	.name       = "leds-olpc",
	},
};

static int __init olpcled_init(void)
{
	if (!request_region(0x380, 4, "olpckbdled")) {
		printk("<1>olpckbdled: cannot reserve 0x380\n");
		return -1;
	}
	return platform_driver_register(&olpcled_driver);
}

static void __exit olpcled_exit(void)
{
	release_region(0x380, 4);
	platform_driver_unregister(&olpcled_driver);
}

module_init(olpcled_init);
module_exit(olpcled_exit);

MODULE_AUTHOR("Reynaldo H. Verdejo Pinochet <reynaldo@opendot.cl>");
MODULE_DESCRIPTION("OLPC LED driver");
MODULE_LICENSE("GPL");
