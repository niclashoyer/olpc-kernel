/*
 *  OLPC 1.75 Keyboard driver for multiplexed input from
 *  Marvell Armada 610 SP
 *
 *  Copyright (C) 2011 One Laptop Per Child
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/init.h>
#include <linux/serio.h>
#include <linux/err.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <asm/irq.h>
#include <mach/hardware.h>
#include <mach/pm-mmp3.h>
#include <asm/system.h>
#include <linux/delay.h>
#include <plat/mfp.h>

static bool olpc_kbd_debug;
module_param_named(debug, olpc_kbd_debug, bool, 0600);
MODULE_PARM_DESC(debug, "Turn debugging mode on and off");

#define dbg(format, arg...)							\
	do {									\
		if (olpc_kbd_debug)						\
			printk(KERN_DEBUG KBUILD_MODNAME ": " format, ##arg);	\
	} while (0)


#define SECURE_PROCESSOR_COMMAND 0x40

/*
 * These are all offset from the SECURE_PROCESSOR_COMMAND register
 * in the Wireless Trusted Module.
 */
#define COMMAND_RETURN_STATUS 	0x40
#define COMMAND_FIFO_STATUS 	0x84
#define PJ_RST_INTERRUPT	0x88
#define PJ_INTERRUPT_MASK	0x8C

struct olpcif {
	struct serio *kbio;
	struct serio *padio;
	void __iomem *base;
	struct device *dev;
	unsigned irq;
	unsigned long save_kbd_mfpr, save_tpad_mfpr, save_kpad_mfpr[8];
};

static int olpc_kbd_pad_write(struct serio *port, unsigned char val)
{
	struct olpcif *if_priv = port->port_data;
	unsigned int i;
	u32 which = 0;

	if (port == if_priv->padio)
		which = 0x100; /* bit 8 is set for a touchpad write */
	dbg("olpc_kbd_pad_write which=%x val=%x\n", which, val);
	for (i=0; i < 50; i++) {
		if ((readl(if_priv->base + COMMAND_FIFO_STATUS) & 0x03) != 3) {
			writel(which | (u32)val, if_priv->base);
			return 0;
		}
		msleep(1);
	}
	dbg("olpc_kbd_pad_write timeout, status=%x\n",
	    readl(if_priv->base + COMMAND_FIFO_STATUS));
	return -1;
}

static irqreturn_t olpc_input_rx(int irq, void *dev_id)
{
	struct olpcif *if_priv = dev_id;
	unsigned int w, tmp;
	int handled = IRQ_NONE;

	/*
	 * Verify that PJ_RST_INTERRUPT bit 0 is set.
	 * Read COMMAND_RETURN_STATUS: Bits 7:0 are data, bit 15:8 are the port.
	 * (0 for keyboard, 1 for touchpad).
	 * Write 1 to PJ_RST_INTERRUPT to acknowledge and clear the interrupt
	 * Write 0xff00 to SECURE_PROCESSOR_COMMAND.
	 */
	tmp = readl(if_priv->base + PJ_RST_INTERRUPT);
	if ((tmp & 0x1) == 1) {
		w = readl(if_priv->base + COMMAND_RETURN_STATUS);
		dbg("olpc_input_rx %x\n", w);

		if ((w & 0xff00) == 0)
			serio_interrupt(if_priv->kbio, w & 0xff, 0);
		else
			serio_interrupt(if_priv->padio, w & 0xff, 0);

		writel(tmp | 0x1, if_priv->base + PJ_RST_INTERRUPT);
		writel(0xff00, if_priv->base);

		handled = IRQ_HANDLED;

		pm_wakeup_event(if_priv->dev, 1000);
	} else {
		pr_warn(KBUILD_MODNAME ": spurious interrupt?\n");
	}
	
	return handled;
}

static int olpc_kbd_pad_open(struct serio *port)
{
	unsigned int tmp;
	struct olpcif *if_priv = port->port_data;
	dbg("olpc_kbd_pad_open\n");

	/* Clear bit 0 to enable */
	tmp = readl(if_priv->base + PJ_INTERRUPT_MASK);
	writel(tmp & 0xfffffffe, if_priv->base + PJ_INTERRUPT_MASK);

	return 0;
}

#ifdef CONFIG_OF
static struct of_device_id olpc_kbd_driver_dt_ids[] = {
	{ .compatible = "olpc,ap-sp", },
	{}
};
MODULE_DEVICE_TABLE(of, olpc_kbd_driver_dt_ids);

#else
#define olpc_kbd_driver_dt_ids NULL
#endif

static int __devinit olpc_keyboard_probe(struct platform_device *pdev)
{
	struct serio *kb_serio, *pad_serio;
	struct olpcif *if_priv;
	struct resource r;
	struct resource *res;
	int ret = -ENOMEM;
	struct device_node *np;
	unsigned long l;

	if_priv = kzalloc(sizeof(struct olpcif), GFP_KERNEL);
	if (!if_priv)
		goto out;

	np = pdev->dev.of_node;
	if (np != NULL) {
		if_priv->irq = irq_of_parse_and_map(np, 0);
		if (if_priv->irq == 0) {
			dev_err(&pdev->dev, "no irq from device-tree\n");
			goto free;
		}
		if (of_address_to_resource(np, 0, &r) != 0) {
			dev_err(&pdev->dev, "no mem from device-tree\n");
			goto free;
		}

		res = &r;
		if_priv->base = ioremap(res->start, resource_size(res));
		if (if_priv->base == NULL) {
			dev_err(&pdev->dev, "MMIO ioremap failed\n");
			goto free;
		}

		/* the driver constants assume base starts at the
		 * SECURE_PROCESSOR_COMMAND register.
		 */
		if_priv->base += SECURE_PROCESSOR_COMMAND;
	} else {
		res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
		if (res == NULL) {
			dev_err(&pdev->dev, "no iomem resource\n");
			goto free;
		}
		if_priv->base = ioremap(res->start, resource_size(res));
		if (if_priv->base == NULL) {
			dev_err(&pdev->dev, "MMIO ioremap failed\n");
			goto free;
		}
		res = platform_get_resource(pdev, IORESOURCE_IRQ, 0);
		if (res == NULL) {
			ret = -ENODEV;
			goto free;
		}
		if_priv->irq = res->start;
	}


	l = readl(if_priv->base + COMMAND_FIFO_STATUS);
	if ((l & 0x100) != 0x100) {
		printk(KERN_INFO "OLPC SP keyboard/touchpad not installed\n");
		ret = -ENODEV;
		goto free;
	}

	ret = request_irq(if_priv->irq, olpc_input_rx, 0, "olpc-kbd", if_priv);
	if (ret) {
		dev_err(&pdev->dev,
			"request irq %d failed: %d\n", if_priv->irq, ret);
		goto free;
	}

	/* KEYBOARD */
	kb_serio = kzalloc(sizeof(struct serio), GFP_KERNEL);
	if (!kb_serio)
		goto free;
	kb_serio->id.type	= SERIO_8042_XL;
	kb_serio->write		= olpc_kbd_pad_write;
	kb_serio->open		= olpc_kbd_pad_open;
	kb_serio->port_data 	= if_priv;
	kb_serio->dev.parent	= &pdev->dev;
	strlcpy(kb_serio->name, "sp keyboard", sizeof(kb_serio->name));
	strlcpy(kb_serio->phys, "olpc_keyboard/serio0", sizeof(kb_serio->phys));
	if_priv->kbio 		= kb_serio;

	serio_register_port(kb_serio);

	/* TOUCHPAD */
	pad_serio = kzalloc(sizeof(struct serio), GFP_KERNEL);
	if (!pad_serio) {
		serio_unregister_port(kb_serio);
		kfree(kb_serio);
		goto free;
	}
	pad_serio->id.type	= SERIO_PS_PSTHRU;
	pad_serio->write	= olpc_kbd_pad_write;
	pad_serio->open		= olpc_kbd_pad_open;
	pad_serio->port_data 	= if_priv;
	pad_serio->dev.parent	= &pdev->dev;
	strlcpy(pad_serio->name, "sp touchpad", sizeof(pad_serio->name));
	strlcpy(pad_serio->phys, 
		"olpc_touchpad/serio0", sizeof(pad_serio->phys));
	if_priv->padio 		= pad_serio;

	serio_register_port(pad_serio);

	if_priv->dev = &pdev->dev;
	device_init_wakeup(if_priv->dev, 1);

	platform_set_drvdata(pdev, if_priv);

	pr_info("OLPC SP keyboard/touchpad driver probed\n");

	return 0;
free:
	kfree(if_priv);
out:
	return ret;
}

static int __devexit olpc_keyboard_remove(struct platform_device *pdev)
{
	struct olpcif *if_priv = platform_get_drvdata(pdev);
	serio_unregister_port(if_priv->kbio);
	serio_unregister_port(if_priv->padio);
	free_irq(if_priv->irq, if_priv);
	return 0;
}

#ifdef CONFIG_PM

#define KBDCLK_MFPR	71
#define TPADCLK_MFPR	160
#define KPAD_START_MFPR	15   // 9 pins, through #23

static int olpc_keyboard_pm_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpcif *if_priv = platform_get_drvdata(pdev);
	int i;

	if (device_may_wakeup(dev)) {
		mmp3_set_wakeup(MMP_WAKEUP_GPIO, true);
		if_priv->save_kbd_mfpr =
			mfp_setedge(KBDCLK_MFPR, MFP_SETEDGE_FALLING);
		if_priv->save_tpad_mfpr =
			mfp_setedge(TPADCLK_MFPR, MFP_SETEDGE_FALLING);
		for (i = 0; i < 9; i++)
		    if_priv->save_kpad_mfpr[i] =
		    	mfp_setedge(KPAD_START_MFPR + i, MFP_SETEDGE_FALLING);
	}

	return 0;
}

static int olpc_keyboard_pm_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpcif *if_priv = platform_get_drvdata(pdev);
	int i;

	if (device_may_wakeup(dev)) {
		mfp_write(KBDCLK_MFPR, if_priv->save_kbd_mfpr);
		mfp_write(TPADCLK_MFPR, if_priv->save_tpad_mfpr);
		for (i = 0; i < 9; i++)
		    mfp_write(KPAD_START_MFPR + i, if_priv->save_kpad_mfpr[i]);
		mmp3_set_wakeup(MMP_WAKEUP_GPIO, false);
	}

	return 0;
}

static const struct dev_pm_ops olpc_keyboard_pm_ops = {
	.suspend	= olpc_keyboard_pm_suspend,
	.resume		= olpc_keyboard_pm_resume,
};
#endif // CONFIG_PM

static struct platform_driver olpc_keyboard_driver = {
	.probe		= olpc_keyboard_probe,
	.remove		= __devexit_p(olpc_keyboard_remove),
	.driver		= {
		.name	= "olpc-kbd",
		.owner	= THIS_MODULE,
#ifdef CONFIG_PM
		.pm	= &olpc_keyboard_pm_ops,
#endif
		.of_match_table = olpc_kbd_driver_dt_ids,
	},
};

static int __init olpc_keyboard_init(void)
{
	return platform_driver_register(&olpc_keyboard_driver);
}

static void __exit olpc_keyboard_exit(void)
{
	platform_driver_unregister(&olpc_keyboard_driver);
}

MODULE_AUTHOR("Saadia Baloch <saadia@laptop.org>");
MODULE_DESCRIPTION("OLPC 1.75 Keyboard/Touchpad Driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("olpc-kbd");


module_init(olpc_keyboard_init);
module_exit(olpc_keyboard_exit);
