/*
 * linux/drivers/leds/leds-olpc.c
 *
 * Copyright (C) 2006 Reynaldo H. Verdejo Pinochet <reynaldo@opendot.cl>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/leds.h>
#include <linux/olpc.h>
#include <linux/io.h>
#include <linux/err.h>

#define DRVNAME "leds-olpc"
#define GPIO_WRITE 0xfc11
#define GPIO_DATA 0xfc21

/* XXX: Should we move write_ec_byte() to arch/i386/kernel/olpc.c? */
static void write_ec_byte(unsigned char datum, unsigned short adr)
{
	outb(adr >> 8, 0x381);
	outb(adr, 0x382);
	outb(datum, 0x383);
}

static void olpcled_brightness_set(struct led_classdev *led_cdev,
		enum led_brightness value)
{
	unsigned char wr, led;

	/* device doesnt support more than on/off states
	 * there is no brightness ramp
	 */

	if (lock_ec())
		return;	/* XXX: is it possible to do something.. better? */

	wr = read_ec_byte(GPIO_WRITE);
	led = read_ec_byte(GPIO_DATA);

	wr |= 1;
	if (value > 0)
		led &= ~1;
	else
		led |= 1;

	write_ec_byte(wr, GPIO_WRITE);
	write_ec_byte(led, GPIO_DATA);
	unlock_ec();
}

static struct led_classdev olpc_kbd_led = {
	.name			= "olpc:keyboard",
	.brightness_set		= olpcled_brightness_set,
};

#ifdef CONFIG_PM
static int olpcled_suspend(struct platform_device *dev, pm_message_t state)
{
	led_classdev_suspend(&olpc_kbd_led);
	return 0;
}

static int olpcled_resume(struct platform_device *dev)
{
	led_classdev_resume(&olpc_kbd_led);
	return 0;
}
#endif

static int olpcled_probe(struct platform_device *pdev)
{
/* XXX: something common should be requesting this region; as it stands, we
 * attempt to exclusively lock it while the olpc-battery does the same thing.
 * obviously, that doesn't work.  for now, we're going to assume the battery
 * driver has done the work for us already.
	if (!request_region(0x380, 4, "olpckbdled")) {
		printk("<1>olpckbdled: cannot reserve 0x380\n");
		return -1;
	}
*/
	return led_classdev_register(&pdev->dev, &olpc_kbd_led);
}

static int olpcled_remove(struct platform_device *pdev)
{
/* XXX: see above!
	release_region(0x380, 4);
*/
	led_classdev_unregister(&olpc_kbd_led);
	return 0;
}

static struct platform_driver olpcled_driver = {
	.probe		= olpcled_probe,
	.remove		= olpcled_remove,
#ifdef CONFIG_PM
	.suspend	= olpcled_suspend,
	.resume		= olpcled_resume,
#endif
	.driver		= {
		.name		= DRVNAME,
		.owner		= THIS_MODULE,
	},
};

static struct platform_device *olpcled_device;

static int __init olpcled_init(void)
{
	int ret;

	ret = platform_driver_register(&olpcled_driver);
	if (!ret) {
		olpcled_device = platform_device_register_simple(DRVNAME, -1, NULL, 0);
		if (IS_ERR(olpcled_device)) {
			ret = PTR_ERR(olpcled_device);
			platform_driver_unregister(&olpcled_driver);
		}
	}

	return ret;
}

static void __exit olpcled_exit(void)
{
	platform_device_unregister(olpcled_device);
	platform_driver_unregister(&olpcled_driver);
}

module_init(olpcled_init);
module_exit(olpcled_exit);

MODULE_AUTHOR("Reynaldo H. Verdejo Pinochet <reynaldo@opendot.cl>");
MODULE_DESCRIPTION("OLPC LED driver");
MODULE_LICENSE("GPL");
