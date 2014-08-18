/*
 * Driver for the OLPC XO-1.75 Embedded Controller.
 *
 * Copyright (C) 2011 One Laptop Per Child Foundation.
 *
 * Licensed under the GPL v2 or later.
 */

#include <linux/delay.h>
#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/olpc-ec-1-75.h>
#include <linux/input.h>
#include <linux/of_gpio.h>

#include <plat/mfp.h>
#include <mach/olpc-xo-1-75.h>
#include <asm/errno.h>
#include <linux/module.h>

#define DRIVER_NAME "olpc-switch"

struct olpc_switch_1_75 {
	/*
	 * Lid and Ebook switch support.
	 */
	int gpio_ebook;
	int gpio_lid;
	unsigned long save_ebook_mfpr;
	unsigned long save_lid_mfpr;

	unsigned int wake_on_close;
	unsigned int wake_on_ebook;

	int ebook_state;
	int lid_state;

	struct input_dev *lid_dev;
	struct input_dev *ebook_dev;

	struct platform_device *pdev;
};

struct olpc_switch_1_75_platform_data {
	int	gpio_ebook;
	int	gpio_lid;
};
 
static ssize_t wake_on_close_show(struct device *dev, struct device_attribute *attr,
		char *buf)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75  *sw = platform_get_drvdata(pdev);

	return sprintf(buf, "%u\n", sw->wake_on_close);
}

static ssize_t wake_on_close_store(struct device *dev, struct device_attribute *attr,
		const char *buf, size_t n)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75  *sw = platform_get_drvdata(pdev);
	unsigned int val;

	if (sscanf(buf, "%u", &val) != 1 || val > 1)
		return -EINVAL;

	sw->wake_on_close = !!val;

	return n;
}

static ssize_t wake_on_ebook_show(struct device *dev, struct device_attribute *attr,
		char *buf)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75  *sw = platform_get_drvdata(pdev);

	return sprintf(buf, "%u\n", sw->wake_on_ebook);
}

static ssize_t wake_on_ebook_store(struct device *dev, struct device_attribute *attr,
		const char *buf, size_t n)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75  *sw = platform_get_drvdata(pdev);
	unsigned int val;

	if (sscanf(buf, "%u", &val) != 1 || val > 1)
		return -EINVAL;

	sw->wake_on_ebook = !!val;

	return n;
}

static struct device_attribute dev_attr_wake_on_close =
	__ATTR(wake-on-close, S_IRUGO|S_IWUSR, wake_on_close_show, wake_on_close_store);
static struct device_attribute dev_attr_wake_on_ebook =
	__ATTR(wake-on-ebook, S_IRUGO|S_IWUSR, wake_on_ebook_show, wake_on_ebook_store);

/*
 * ebook and lid switch support
 */
static irqreturn_t olpc_switch_1_75_ebook_irq(int irq, void *dev_id)
{
	struct olpc_switch_1_75  *sw;

	sw = dev_id;
	sw->ebook_state = gpio_get_value(sw->gpio_ebook);
	input_report_switch(sw->ebook_dev, SW_TABLET_MODE, !sw->ebook_state);
	input_sync(sw->ebook_dev);
	pm_wakeup_event(&sw->pdev->dev, 1000);

	return IRQ_HANDLED;
}

static irqreturn_t olpc_switch_1_75_lid_irq(int irq, void *dev_id)
{
	struct olpc_switch_1_75 *sw;

	sw = dev_id;
	sw->lid_state = gpio_get_value(sw->gpio_lid);
	input_report_switch(sw->lid_dev, SW_LID, !sw->lid_state);
	input_sync(sw->lid_dev);
	pm_wakeup_event(&sw->pdev->dev, 1000);

	return IRQ_HANDLED;
}

static void free_inputdevs(struct olpc_switch_1_75 *sw)
{
	if (sw->ebook_dev) {
		input_unregister_device(sw->ebook_dev);
		sw->ebook_dev = NULL;
	}
	if (sw->lid_dev) {
		input_unregister_device(sw->lid_dev);
		sw->lid_dev = NULL;
	}
}

static int alloc_inputdevs(struct olpc_switch_1_75 *sw)
{
	int ret = -ENOMEM;

	sw->lid_dev = input_allocate_device();
	if (!sw->lid_dev)
		goto err;

	sw->lid_dev->name = "OLPC lid switch";
	sw->lid_dev->phys = "olpc_switch/input0";
	set_bit(EV_SW, sw->lid_dev->evbit);
	set_bit(SW_LID, sw->lid_dev->swbit);

	ret = input_register_device(sw->lid_dev);
	if (ret) {
		printk(KERN_ERR "olpc-switch:  failed to register lid input device: %d\n", ret);
		goto err;
	}

	sw->ebook_dev = input_allocate_device();
	if (!sw->ebook_dev)
		goto err;

	sw->ebook_dev->name = "OLPC ebook switch";
	sw->ebook_dev->phys = "olpc_switch/input1";
	set_bit(EV_SW, sw->ebook_dev->evbit);
	set_bit(SW_TABLET_MODE, sw->ebook_dev->swbit);

	ret = input_register_device(sw->ebook_dev);
	if (ret) {
		printk(KERN_ERR "olpc-switch:  failed to register ebook input device: %d\n", ret);
		goto err;
	}

	return ret;
err:
	free_inputdevs(sw);

	return ret;
}

static void olpc_switch_synchronize(struct olpc_switch_1_75 *sw)
{
	sw->ebook_state = gpio_get_value(sw->gpio_ebook);
	input_report_switch(sw->ebook_dev, SW_TABLET_MODE, !!sw->ebook_state);
	input_sync(sw->ebook_dev);
	input_report_switch(sw->ebook_dev, SW_TABLET_MODE, !sw->ebook_state);
	input_sync(sw->ebook_dev);

	sw->lid_state = gpio_get_value(sw->gpio_lid);
	input_report_switch(sw->lid_dev, SW_LID, !sw->lid_state);
	input_sync(sw->lid_dev);

	printk(KERN_INFO "olpc-switch: synchronize requested\n");
}

static ssize_t olpc_switch_show_ebook_state(struct device *dev, struct device_attribute *attr,
                         char *buf)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75  *sw = platform_get_drvdata(pdev);

	return sprintf(buf, "%i\n", !sw->ebook_state);
}

static ssize_t olpc_switch_sync_ebook_state(struct device *dev,
				       struct device_attribute *attr,
				       const char *buf, size_t count) {
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75  *sw = platform_get_drvdata(pdev);

	olpc_switch_synchronize(sw);
	return count;
}

static DEVICE_ATTR(ebook_state_sync, 0644,
		   olpc_switch_show_ebook_state, olpc_switch_sync_ebook_state);

#ifdef CONFIG_OF
static struct of_device_id olpc_switch_driver_dt_ids[] = {
	{ .compatible = "olpc,xo1.75-switch", },
	{}
};
MODULE_DEVICE_TABLE(of, olpc_switch_driver_dt_ids);
#else
#define olpc_switch_driver_dt_ids NULL
#endif


static int olpc_switch_1_75_probe(struct platform_device *pdev)
{
	struct olpc_switch_1_75_platform_data *pd;
	struct olpc_switch_1_75 *sw;
	int ret;
#ifdef CONFIG_OF
	struct device_node *np;
#endif
	printk(KERN_INFO "OLPC XO-1.75 lid and ebook switches\n");

	sw = kzalloc(sizeof(*sw), GFP_KERNEL);
	if (sw == NULL) {
		ret = -ENOMEM;
		goto out;
	}

#ifdef CONFIG_OF
	np = pdev->dev.of_node;
	if (np) {
		sw->gpio_ebook = of_get_named_gpio(np, "ebook-gpios", 0);
		sw->gpio_lid   = of_get_named_gpio(np, "lid-gpios", 0);
		if (!gpio_is_valid(sw->gpio_ebook) ||
				!gpio_is_valid(sw->gpio_lid)) {
			printk(KERN_CRIT "invalid GPIO supplied from device-tree\n");
			ret = -EINVAL;
			goto out_free;
		}
	} else {
#endif
		pd = pdev->dev.platform_data;
		if (pd == NULL) {
			ret = -EINVAL;
			goto out_free;
		}

		sw->gpio_ebook = pd->gpio_ebook;
		sw->gpio_lid = pd->gpio_lid;

#ifdef CONFIG_OF
	}
#endif
	ret = alloc_inputdevs(sw);
	if (ret) {
		goto out_free;
	}

	ret = gpio_request(sw->gpio_ebook, "olpc-ec-1.75 ebook");
	if (ret < 0) {
		ret = -EBUSY;
		goto out_inputdevs;
	}
	gpio_direction_input(sw->gpio_ebook);

	ret = gpio_request(sw->gpio_lid, "olpc-ec-1.75 lid");
	if (ret < 0) {
		ret = -EBUSY;
		goto out_gpio_ebook;
	}
	gpio_direction_input(sw->gpio_lid);

	olpc_switch_synchronize(sw);

	ret = sysfs_create_file(&pdev->dev.kobj, &dev_attr_wake_on_close.attr);
	if (ret)
		goto out_gpio_lid;

	ret = sysfs_create_file(&pdev->dev.kobj, &dev_attr_wake_on_ebook.attr);
	if (ret)
		goto out_sysfs_ebook_1;

	ret = sysfs_create_file(&pdev->dev.kobj, &dev_attr_ebook_state_sync.attr);
	if (ret)
		goto out_sysfs_ebook_2;

	ret = request_irq(gpio_to_irq(sw->gpio_ebook), olpc_switch_1_75_ebook_irq,
			IRQF_SHARED|IRQF_TRIGGER_RISING|IRQF_TRIGGER_FALLING,
			"olpc-switch-1.75-ebook", sw);
	if (ret) {
		printk(KERN_CRIT DRIVER_NAME ": error requesting ebook irq\n");
		ret = -EBUSY;
		goto out_sysfs_ebook_3;
	}

	ret = request_irq(gpio_to_irq(sw->gpio_lid), olpc_switch_1_75_lid_irq,
			IRQF_SHARED|IRQF_TRIGGER_RISING|IRQF_TRIGGER_FALLING,
			"olpc-switch-1.75-lid", sw);
	if (ret) {
		printk(KERN_CRIT DRIVER_NAME ": error requesting lid irq\n");
		ret = -EBUSY;
		goto out_irq_ebook;
	}

	sw->pdev = pdev;
	platform_set_drvdata(pdev, sw);

	device_init_wakeup(&pdev->dev, 1);

	return 0;

out_irq_ebook:
	free_irq(gpio_to_irq(sw->gpio_ebook), olpc_switch_1_75_ebook_irq);

out_sysfs_ebook_3:
	sysfs_remove_file(&pdev->dev.kobj, &dev_attr_ebook_state_sync.attr);

out_sysfs_ebook_2:
	sysfs_remove_file(&pdev->dev.kobj, &dev_attr_wake_on_ebook.attr);

out_sysfs_ebook_1:
	sysfs_remove_file(&pdev->dev.kobj, &dev_attr_wake_on_close.attr);

out_gpio_lid:
	gpio_free(sw->gpio_lid);

out_gpio_ebook:
	gpio_free(sw->gpio_ebook);

out_inputdevs:
	free_inputdevs(sw);

out_free:
	kfree(sw);

out:
	return ret;
}

static int olpc_switch_1_75_remove(struct platform_device *pdev)
{
	struct olpc_switch_1_75  *sw = platform_get_drvdata(pdev);

	platform_set_drvdata(pdev, NULL);

	free_irq(gpio_to_irq(sw->gpio_lid), sw);
	free_irq(gpio_to_irq(sw->gpio_ebook), sw);
	gpio_free(sw->gpio_ebook);
	gpio_free(sw->gpio_lid);

	kfree(sw);

	return 0;
}

static int olpc_switch_1_75_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75 *sw = platform_get_drvdata(pdev);

	if (device_may_wakeup(&pdev->dev)) {

		if (sw->wake_on_ebook) {
			sw->save_ebook_mfpr =
				mfp_setedge(sw->gpio_ebook, MFP_SETEDGE_BOTH);
			enable_irq_wake(gpio_to_irq(sw->gpio_ebook));
		} else {
			sw->save_ebook_mfpr =
				mfp_setedge(sw->gpio_ebook, MFP_SETEDGE_NONE);
		}

		if (sw->wake_on_close) {
			sw->save_lid_mfpr =
				mfp_setedge(sw->gpio_lid, MFP_SETEDGE_BOTH);
		} else {
			sw->save_lid_mfpr =
				mfp_setedge(sw->gpio_lid, MFP_SETEDGE_RISING);
		}
		enable_irq_wake(gpio_to_irq(sw->gpio_lid));
	}

	return 0;
}

static int olpc_switch_1_75_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct olpc_switch_1_75 *sw = platform_get_drvdata(pdev);

	if (device_may_wakeup(&pdev->dev)) {
		mfp_write(sw->gpio_ebook, sw->save_ebook_mfpr);
		mfp_write(sw->gpio_lid, sw->save_lid_mfpr);
		if (sw->wake_on_ebook)
			disable_irq_wake(gpio_to_irq(sw->gpio_ebook));
		disable_irq_wake(gpio_to_irq(sw->gpio_lid));
	}

	olpc_switch_synchronize(sw);

	return 0;
}

static const struct dev_pm_ops olpc_switch_1_75_pm_ops = {
	.suspend	= olpc_switch_1_75_suspend,
	.resume		= olpc_switch_1_75_resume,
};
static struct platform_driver olpc_switch_1_75_driver = {
	.probe		= olpc_switch_1_75_probe,
	.remove		= olpc_switch_1_75_remove,
	.driver = {
		.name	= DRIVER_NAME,
		.owner	= THIS_MODULE,
		.pm = &olpc_switch_1_75_pm_ops,
		.of_match_table = olpc_switch_driver_dt_ids,
	},
};

static int __init olpc_switch_1_75_init_module(void)
{
	return platform_driver_register(&olpc_switch_1_75_driver);

}
module_init(olpc_switch_1_75_init_module);

static void __exit olpc_switch_1_75_cleanup_module(void)
{
	return platform_driver_unregister(&olpc_switch_1_75_driver);
}
module_exit(olpc_switch_1_75_cleanup_module);

MODULE_AUTHOR("Paul Fox <pgf@laptop.org>");
MODULE_LICENSE("GPL");
