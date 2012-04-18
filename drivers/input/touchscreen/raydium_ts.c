/*
 * This file is free software; you can redistribute it and/or
 * modify it under the terms of the GNU  General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * The MMP2 SOC does not support level triggering.  On interrupt,
 * the interrupt pin is polled to see if the touchscreen is still
 * being touched.
 *
 * This code based on ilitek_aimv1.c, modified for raydium touch
 * panel.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/input.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/sched.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <asm/uaccess.h>
#include <linux/slab.h>

#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <mach/mfp-mmp2.h>
#include <linux/input/mt.h>



#define DRIVER_NAME		"raydium_ts"

#define MAX_TOUCHES 10

#define RAYDIUM_I2C_RETRY_COUNT		3

#define RAYDIUM_TP_CMD_Cmd		0x00
#define   RTP_Cmd_CAL	0x02
#define   RTP_Cmd_SLP	0x08
#define   RTP_Cmd_INIT	0x20
#define RAYDIUM_TP_CMD_IntMode		0x01
#define RAYDIUM_TP_CMD_MaxX		0x0A
#define RAYDIUM_TP_CMD_MaxX2		0x0B
#define RAYDIUM_TP_CMD_MaxY		0x0C
#define RAYDIUM_TP_CMD_MaxY2		0x0D
#define RAYDIUM_TP_CMD_TPoints		0x10
#define RAYDIUM_TP_CMD_READ_ADD_DATA	0x11

static struct i2c_driver raydium_i2c_driver;

MODULE_AUTHOR("Luna Huang");
MODULE_AUTHOR("Paul Fox");
MODULE_DESCRIPTION("Raydium I2C touchscreen driver");
MODULE_LICENSE("GPL");

static irqreturn_t raydium_i2c_handler(int, void *);
static void raydium_i2c_irq_work_queue_func(struct work_struct *);


struct raydium_ts_priv {
	struct input_dev *input;
	struct i2c_client *client;
	int max_x;
	int max_y;
	int protocol_ver;
	struct workqueue_struct *irq_work_queue;
	struct work_struct irq_work;
	bool legacy_mode;
#ifdef CONFIG_MACH_OLPC_XO_1_75
	int save_mfpr;
#endif
};


static const struct i2c_device_id raydium_i2c_id[] = {
	{ DRIVER_NAME, 0}, {}
};

MODULE_DEVICE_TABLE(i2c, raydium_i2c_id);


static int
raydium_i2c_transfer(struct i2c_client *client, struct i2c_msg *msgs, int cnt)
{
	int ret;
	int count = RAYDIUM_I2C_RETRY_COUNT;

	while (count >= 0) {
		count -= 1;
		ret = i2c_transfer(client->adapter, msgs, cnt);
		if (ret < 0) {
			msleep(500);
			continue;
		}
		break;
	}
	return ret;
}

static int
raydium_i2c_readwrite(struct i2c_client *client,
				 uint8_t cmd, int write, uint8_t * data, int length)
{
	int ret;
	uint8_t writebuf[2];
	int cnt = 2;
	struct i2c_msg msgs[] = {
		{.addr = client->addr,.flags = 0,.len = 1,.buf = &cmd,},
		{.addr = client->addr,.flags = write ? 0 : I2C_M_RD,.len = length,.buf = data,}
	};

	if (write) {
		if (length > 1) {
			printk(KERN_ERR "%s, i2c write of more than 1\n", __func__);
			return -1;
		}
		writebuf[0] = cmd;
		writebuf[1] = data[0];
		msgs[0].buf = writebuf;
		msgs[0].len = 2;
		cnt = 1;
	}
	ret = raydium_i2c_transfer(client, msgs, cnt);
	if (ret < 0) {
		printk(KERN_ERR "%s, i2c read/write error, ret %d\n", __func__,
			   ret);
	}
	return ret;
}

static ssize_t raydium_ts_calibrate(struct device *dev,
				     struct device_attribute *attr,
				     const char *buf, size_t count)
{
	struct i2c_client *client = to_i2c_client(dev);
	unsigned long val;
	int error;
	uint8_t cmd;

	error = strict_strtoul(buf, 10, &val);
	if (error)
		return error;

	if (val != 1)
		return -EINVAL;

	if (raydium_i2c_readwrite(client, RAYDIUM_TP_CMD_Cmd,
			1, (cmd = RTP_Cmd_INIT, &cmd), 1) < 0)
		printk("%s: recalibrate command failed", __func__, cmd);
	else
		msleep(2000);

	return count;
}

static ssize_t raydium_ts_legacy_mode_show(struct device *dev,
                                     struct device_attribute *attr,
                                     const char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct raydium_ts_priv *priv = i2c_get_clientdata(client);

	return sprintf(buf, "%d\n", priv->legacy_mode);
}

static ssize_t raydium_ts_legacy_mode_store(struct device *dev,
                                     struct device_attribute *attr,
                                     const char *buf, size_t count)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct raydium_ts_priv *priv = i2c_get_clientdata(client);
	unsigned long val;
	int error;
	uint8_t cmd;

	error = strict_strtoul(buf, 10, &val);
	if (error)
		return error;

	if (val >> 1)
		return -EINVAL;

	if (val == 1)
		priv->legacy_mode = true;
	else
		priv->legacy_mode = false;
		
	printk("raydium_ts legacy mode set to %d\n", priv->legacy_mode);
	return count;
}
	

static DEVICE_ATTR(calibrate, 0200, NULL, raydium_ts_calibrate);
static DEVICE_ATTR(legacy_mode, 0600, raydium_ts_legacy_mode_show,
		   raydium_ts_legacy_mode_store);

static struct attribute *raydium_ts_attributes[] = {
	&dev_attr_calibrate.attr,
	&dev_attr_legacy_mode.attr,
	NULL
};

static const struct attribute_group raydium_ts_attr_group = {
	.attrs		= raydium_ts_attributes,
};

static int
raydium_i2c_process_and_report(struct raydium_ts_priv *priv)
{
	int i, ret, x, y;
	int z = 1;
	unsigned char points;
	unsigned char buf[MAX_TOUCHES * 5] = { 0 };

	// to get correct touch point numbers 
	ret = raydium_i2c_readwrite(priv->client,
		    RAYDIUM_TP_CMD_TPoints, 0, &points, 1);
	if (ret < 0) {
		return ret;
	}

	printk(KERN_DEBUG "%s, %d touchpoints\n", __func__, points);
	if (!points) {
		input_mt_sync(priv->input);
		input_report_key(priv->input, BTN_TOUCH, 0);
		input_sync(priv->input);
		return 0;
	}

	udelay(5);

	// point data starts at address 0x11
	ret = raydium_i2c_readwrite(priv->client,
		    RAYDIUM_TP_CMD_READ_ADD_DATA, 0, buf, 5 * points);
	if (ret < 0) {
		return ret;
	}

	// get point data and report to system 
	for (i = 0; i < points; i++) {
		// point data is reported in 5 byte chunks:
		//  Xhigh, Xlow, Yhigh, Ylow, Z
		x = (int) buf[(i * 5) + 0] << 8 |
		    (int) buf[(i * 5) + 1];
		y = (int) buf[(i * 5) + 2] << 8 |
		    (int) buf[(i * 5) + 3];
		z = (int) buf[(i * 5) + 4];

		/* always report multiple touch */
		input_report_abs(priv->input, ABS_MT_POSITION_X, x);
		input_report_abs(priv->input, ABS_MT_POSITION_Y, y);
		input_report_abs(priv->input, ABS_MT_PRESSURE, z);
		input_report_abs(priv->input, ABS_MT_TRACKING_ID, i);
		input_mt_sync(priv->input);
	}

	input_report_key(priv->input, BTN_TOUCH, points > 0);

	if (priv->legacy_mode)
		input_mt_report_pointer_emulation(priv->input, true);

	input_sync(priv->input);

	return 0;
}

static int
raydium_i2c_read_tp_info(struct raydium_ts_priv *priv)
{
	unsigned char xmax_h, xmax_l, ymax_h, ymax_l, intmode;

	if (raydium_i2c_readwrite(priv->client, RAYDIUM_TP_CMD_MaxX, 0, &xmax_h, 1) < 0) {
		return -1;
	}

	if (raydium_i2c_readwrite(priv->client, RAYDIUM_TP_CMD_MaxX2, 0, &xmax_l, 1) < 0) {
		return -1;
	}

	if (raydium_i2c_readwrite(priv->client, RAYDIUM_TP_CMD_MaxY, 0, &ymax_h, 1) < 0) {
		return -1;
	}

	if (raydium_i2c_readwrite(priv->client, RAYDIUM_TP_CMD_MaxY2, 0, &ymax_l, 1) < 0) {
		return -1;
	}

	if (raydium_i2c_readwrite(priv->client, RAYDIUM_TP_CMD_IntMode, 0, &intmode, 1) < 0) {
		return -1;
	}

	priv->max_x = ((xmax_h << 8) | xmax_l);
	priv->max_y = ((ymax_h << 8) | ymax_l);

	// printk("%s: the max x is %d. max y is %d\n", __func__, priv->max_x,
	// 	   priv->max_y);
	// printk("IntMode value is 0x%x\n", intmode);

	return 0;
}

static inline int
raydium_ts_irq_active(struct raydium_ts_priv *priv)
{
	return !!gpio_get_value(irq_to_gpio(priv->client->irq));
}

static void
raydium_i2c_irq_work_queue_func(struct work_struct *work)
{
	struct raydium_ts_priv *priv =
		container_of(work, struct raydium_ts_priv, irq_work);

	if (raydium_i2c_process_and_report(priv) < 0) {
		msleep(3000);
		printk(KERN_ERR "%s, process error\n", __func__);
	}
	msleep(5);

	// irq transitions high, and stays high while a touch is detected
	while (raydium_ts_irq_active(priv)) {

		if (kthread_should_stop()) {
			printk(KERN_DEBUG "%s, stop\n", __func__);
			break;
		}

		if (raydium_i2c_process_and_report(priv) < 0) {
			msleep(3000);
			printk(KERN_ERR "%s, process error\n", __func__);
		}
	}

	enable_irq(priv->client->irq);
}


static irqreturn_t
raydium_i2c_handler(int irq, void *dev_id)
{
	struct raydium_ts_priv *priv = dev_id;

	// using disable_irq_sync causes hang  - Luna
	disable_irq_nosync(irq);
	queue_work(priv->irq_work_queue, &priv->irq_work);

	return IRQ_HANDLED;
}


#ifdef CONFIG_PM
static int
raydium_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct raydium_ts_priv *priv = i2c_get_clientdata(client);
	unsigned char cmd;

	if (device_may_wakeup(&client->dev)) {
#ifdef CONFIG_MACH_OLPC_XO_1_75
		priv->save_mfpr = mfp_setedge(99, MFP_SETEDGE_BOTH);
#endif
		enable_irq_wake(priv->client->irq);
	} else {
		if (raydium_i2c_readwrite(priv->client, RAYDIUM_TP_CMD_Cmd,
			1, (cmd = RTP_Cmd_SLP, &cmd), 1) < 0)
			printk("%s: SLP command failed", __func__);
	}

	disable_irq(priv->client->irq);
	printk(KERN_DEBUG "%s, disable i2c irq\n", __func__);

	return 0;
}

static int
raydium_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct raydium_ts_priv *priv = i2c_get_clientdata(client);
	unsigned char cmd;

	enable_irq(priv->client->irq);

	if (device_may_wakeup(&client->dev)) {
#ifdef CONFIG_MACH_OLPC_XO_1_75
		mfp_write(99, priv->save_mfpr);
#endif
		disable_irq_wake(priv->client->irq);
	} else {
		// according to datasheet, any command at all will wake
		if (raydium_i2c_readwrite(priv->client, RAYDIUM_TP_CMD_Cmd,
			1, (cmd = 0, &cmd), 1) < 0)
			printk("%s: SLP command failed", __func__);
	}

	return 0;
}

static SIMPLE_DEV_PM_OPS(raydium_ts_pm, raydium_suspend, raydium_resume);

#endif


static int
raydium_i2c_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	struct raydium_ts_priv *priv;
	struct input_dev *input;
	int ret;

	priv = kzalloc(sizeof(*priv), GFP_KERNEL);
	if (!priv) {
		dev_err(&client->dev, "failed to allocate private data\n");
		return -ENOMEM;
	}

	priv->client = client;

	if ((client->addr == 0) || (client->adapter == 0)
		|| (client->driver == 0)) {
		printk(KERN_ERR "%s, invalid register\n", __func__);
		kfree(priv);
		return -1;
	}

	if (raydium_i2c_read_tp_info(priv)) {
		kfree(priv);
		return -1;
	}

	input = input_allocate_device();
	if (input == NULL) {
		printk(KERN_ERR "%s, allocate input device, error\n",
			   __func__);
		kfree(priv);
		return -1;
	}

	input->evbit[0] = BIT_MASK(EV_KEY) | BIT_MASK(EV_ABS);
	input->keybit[BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH);

	input_set_abs_params(input, ABS_X, 0, priv->max_x, 0, 0);
	input_set_abs_params(input, ABS_Y, 0, priv->max_y, 0, 0);

	input_set_abs_params(input, ABS_MT_POSITION_X, 0, priv->max_x, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, priv->max_y, 0, 0);
	input_set_abs_params(input, ABS_MT_PRESSURE, 0, 255, 0, 0);
	input_set_abs_params(input, ABS_MT_TRACKING_ID, 0, 8, 0, 0);

	input->name = DRIVER_NAME;
	input->id.bustype = BUS_I2C;
	input->dev.parent = &client->dev;

	ret = input_register_device(input);
	if (ret) {
		printk(KERN_ERR "%s, register input device, error\n",
			   __func__);
		input_free_device(input);
		kfree(priv);
		return ret;
	}
	printk(KERN_ERR "%s, register input device, success\n",
		   __func__);

	priv->input = input;

	priv->irq_work_queue =
		create_singlethread_workqueue("raydium_i2c_irq_queue");
	if (!priv->irq_work_queue) {
		printk(KERN_ERR "failed to create workqueue\n");
		input_unregister_device(priv->input);
		kfree(priv);
		return 0;
	}

	INIT_WORK(&priv->irq_work, raydium_i2c_irq_work_queue_func);

	i2c_set_clientdata(client, priv);
	input_set_drvdata(input, priv);

	// 0309 aftre check find the raydium INT behaver
	// is low -> high -> low, when detect finger INT
	// pin would become high then to low to get data   -luna
	ret = request_irq(priv->client->irq, raydium_i2c_handler,
					  IRQF_DISABLED | IRQF_TRIGGER_FALLING,
					  "raydium_i2c_irq", priv);
	if (ret) {
		printk(KERN_ERR "%s, request irq, error\n", __func__);
		destroy_workqueue(priv->irq_work_queue);
		input_unregister_device(priv->input);
		kfree(priv);
		return ret;
	}

	ret = sysfs_create_group(&client->dev.kobj, &raydium_ts_attr_group );
	if (ret) {
		printk(KERN_WARNING "%s: failed to create calibration nodes\n", __func__);
	}

	printk(KERN_DEBUG "%s, i2c new style format\n", __func__);
	return 0;
}

static int __devexit 
raydium_i2c_remove(struct i2c_client *client)
{
	struct raydium_ts_priv *priv = i2c_get_clientdata(client);

	free_irq(client->irq, priv);
	if (priv->irq_work_queue) {
		destroy_workqueue(priv->irq_work_queue);
		printk(KERN_DEBUG "%s, destory work queue\n", __func__);
	}

	input_unregister_device(priv->input);
	printk(KERN_DEBUG "%s\n", __func__);
	return 0;
}


static struct i2c_driver raydium_i2c_driver = {
	.driver = {
	    .name = DRIVER_NAME,
	    .owner = THIS_MODULE,
#ifdef CONFIG_PM
	    .pm = &raydium_ts_pm,
#endif
	},
	.probe = raydium_i2c_probe,
	.remove = __devexit_p(raydium_i2c_remove),
	.id_table = raydium_i2c_id,
};

static int
raydium_init(void)
{
	return i2c_add_driver(&raydium_i2c_driver);
}

static void
raydium_exit(void)
{
	i2c_del_driver(&raydium_i2c_driver);
}

module_init(raydium_init);
module_exit(raydium_exit);
