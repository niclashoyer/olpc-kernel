/*
 *
 * Touch Screen driver for EETI's EXC7200 I2C touchscreen controller
 *
 * Based on eeti_ts.c, migor_ts.c, and raydium_ts.c:
 *   Copyright (c) 2009 Daniel Mack <daniel@caiaq.de>
 *   Copyright (c) 2008 Magnus Damm
 *   Copyright (c) 2007 Ujjwal Pande <ujjwal@kenati.com>
 *
 * This file is free software; you can redistribute it and/or
 * modify it under the terms of the GNU  General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/kernel.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/i2c.h>
#include <linux/timer.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/gpio.h>
#include <linux/slab.h>
#include <mach/mfp-mmp2.h>

#define EXC7200_FLIP 0

static int flip_x = EXC7200_FLIP;
module_param(flip_x, bool, 0644);
MODULE_PARM_DESC(flip_x, "flip x coordinate");

static int flip_y = EXC7200_FLIP;
module_param(flip_y, bool, 0644);
MODULE_PARM_DESC(flip_y, "flip y coordinate");

struct exc7200_ts_priv {
	struct i2c_client *client;
	struct input_dev *input;
	struct work_struct work;
	struct mutex mutex;
	int irq;
	int ntouches;
	int contacts[10];
	int single;
#ifdef CONFIG_MACH_OLPC_XO_3
	int save_mfpr;
#endif
};

// special values for single
#define NO_TOUCHES -1
#define SINGLE_TOUCH_UP -2

#define EXC7200_MAXVAL	32767

static inline int exc7200_ts_irq_active(struct exc7200_ts_priv *priv)
{
	return !gpio_get_value(irq_to_gpio(priv->client->irq));
}


static int exc7200_i2c_process_and_report(struct exc7200_ts_priv *priv)
{
	char buf[8];
	unsigned int x, y, z, pressed, contact;
	int ret = 0;

	mutex_lock(&priv->mutex);

	ret = i2c_master_recv(priv->client, buf, sizeof(buf));
	if (ret < 0) {
		goto out;
	}

	if (buf[0] != 4) {  // 4 for multitouch, 1 for single touch
		goto out;
	}

	/* 
	 *   ID : == 4, multitouch report
	 *   D0 : B7 = Touch Valid. B7 = 1 is valid touch
	 *       [B6:B2] = Contact ID.
	 *       B1 = In Range bit, this bit should be always 1
	 *       B0 = Down/Up bit, B0 = 1 for Touch Down, B0 = 0 for Lift Off
	 *   D1 = Low byte of X coordination
	 *   D2 = High byte of X coordination
	 *   D3 = Low byte of Y coordination
	 *   D4 = High byte of Y coordination
	 *   D5 = Low byte of Z coordination
	 *   D6 = High byte of Z coordination
	 *   D7,D8 = reserved and must be zero.
	 */

	if (!(buf[1] & 0x80) || !(buf[1] & 2)) {
		goto out;
	}

	contact = (buf[1] >> 2) & 0x1f;
	pressed = buf[1] & 1;
	x = buf[2] | (buf[3] << 8);
	y = buf[4] | (buf[5] << 8);
	z = buf[6] | (buf[7] << 8);

	// printk("exc7200: %d %d %d %d %d\n", contact, pressed, x, y, z);

	if (flip_x)
		x = EXC7200_MAXVAL - x;

	if (flip_y)
		y = EXC7200_MAXVAL - y;

	if (priv->ntouches == 0)
		priv->single = NO_TOUCHES;

	if (pressed) {
		if (!priv->contacts[contact]) {
			priv->contacts[contact] = 1;
			priv->ntouches++;
		}
		if (priv->single == NO_TOUCHES)
			priv->single = contact;
	} else {
		priv->contacts[contact] = 0;
		priv->ntouches--;
		if (priv->ntouches < 0)
		    priv->ntouches = 0;
		if (priv->single == contact)
			priv->single = SINGLE_TOUCH_UP;
	}

	if (priv->single == contact) {
		input_report_abs(priv->input, ABS_X, x);
		input_report_abs(priv->input, ABS_Y, y);
		input_report_key(priv->input, BTN_TOUCH, !!pressed);
		input_sync(priv->input);
	}

	if (pressed) {
		input_report_key(priv->input, ABS_MT_TRACKING_ID, contact);
		input_report_abs(priv->input, ABS_MT_POSITION_X, x);
		input_report_abs(priv->input, ABS_MT_POSITION_Y, y);
		input_report_abs(priv->input, ABS_MT_TOUCH_MAJOR, z);
		input_mt_sync(priv->input);
	}

	if (priv->ntouches == 0) {
		input_report_key(priv->input, BTN_TOUCH, 0);
		// input_report_key(priv->input, BTN_2, 0);

		input_report_abs(priv->input, ABS_MT_TOUCH_MAJOR, 0);
		input_report_abs(priv->input, ABS_MT_POSITION_X, 0);
		input_report_abs(priv->input, ABS_MT_POSITION_Y, 0);

		input_mt_sync(priv->input);
		input_sync(priv->input);
	}

out:
	mutex_unlock(&priv->mutex);
	return ret;
}
static void
exc7200_i2c_irq_work_queue_func(struct work_struct *work)
{
	struct exc7200_ts_priv *priv =
		container_of(work, struct exc7200_ts_priv, work);

	if (exc7200_i2c_process_and_report(priv) < 0) {
		msleep(3000);
		printk(KERN_ERR "%s, process error\n", __func__);
	}
	msleep(5);

	// irq transitions high, and stays high while a touch is detected
	while (exc7200_ts_irq_active(priv)) {

		if (kthread_should_stop()) {
			printk(KERN_DEBUG "%s, stop\n", __func__);
			break;
		}

		if (exc7200_i2c_process_and_report(priv) < 0) {
			msleep(3000);
			printk(KERN_ERR "%s, process error\n", __func__);
		}
	}

	input_sync(priv->input);

	enable_irq(priv->client->irq);
}

static irqreturn_t exc7200_ts_isr(int irq, void *dev_id)
{
	struct exc7200_ts_priv *priv = dev_id;

	disable_irq_nosync(irq);
	schedule_work(&priv->work);

	return IRQ_HANDLED;
}

static void exc7200_ts_start(struct exc7200_ts_priv *priv)
{
	enable_irq(priv->irq);
}

static void exc7200_ts_stop(struct exc7200_ts_priv *priv)
{
	disable_irq(priv->irq);
	cancel_work_sync(&priv->work);
}

static int exc7200_ts_open(struct input_dev *dev)
{
	struct exc7200_ts_priv *priv = input_get_drvdata(dev);

	exc7200_ts_start(priv);

	return 0;
}

static void exc7200_ts_close(struct input_dev *dev)
{
	struct exc7200_ts_priv *priv = input_get_drvdata(dev);

	exc7200_ts_stop(priv);
}

static int __devinit exc7200_ts_probe(struct i2c_client *client,
				   const struct i2c_device_id *idp)
{
	struct exc7200_ts_priv *priv;
	struct input_dev *input;
	int err = -ENOMEM;

	/*
	 * FIXME -- is there a way to probe the EXC7200?
	 *
	 * from eeti_ts.c:  In contrast to what's described in
	 * the datasheet, there seems to be no way of probing the
	 * presence of that device using I2C commands.  So we
	 * need to blindly believe it is there, and wait for
	 * interrupts to occur.
	 */

	priv = kzalloc(sizeof(*priv), GFP_KERNEL);
	if (!priv) {
		dev_err(&client->dev, "failed to allocate driver data\n");
		goto err0;
	}

	mutex_init(&priv->mutex);
	input = input_allocate_device();

	if (!input) {
		dev_err(&client->dev, "Failed to allocate input device.\n");
		goto err1;
	}

	input->evbit[0] = BIT_MASK(EV_KEY) | BIT_MASK(EV_ABS);
	input->keybit[BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH);

	input_set_abs_params(input, ABS_X, 0, EXC7200_MAXVAL, 0, 0);
	input_set_abs_params(input, ABS_Y, 0, EXC7200_MAXVAL, 0, 0);
	input_set_abs_params(input, ABS_PRESSURE, 0, 0xff, 0, 0);

	input_set_abs_params(input, ABS_MT_POSITION_X, 0, EXC7200_MAXVAL, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, EXC7200_MAXVAL, 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	input_set_abs_params(input, ABS_MT_WIDTH_MAJOR, 0, 255, 0, 0);
	input_set_abs_params(input, ABS_MT_TRACKING_ID, 0, 10, 0, 0);

	input->name = client->name;
	input->id.bustype = BUS_I2C;
	input->dev.parent = &client->dev;
	input->open = exc7200_ts_open;
	input->close = exc7200_ts_close;

	priv->client = client;

	if ((client->addr == 0) || (client->adapter == 0)
		|| (client->driver == 0)) {
		printk(KERN_ERR "%s, invalid register\n", __func__);
		kfree(priv);
		return -1;
	}

	priv->input = input;
	priv->irq = client->irq;

	priv->ntouches = 0;
	priv->single = NO_TOUCHES;

	INIT_WORK(&priv->work, exc7200_i2c_irq_work_queue_func);
	i2c_set_clientdata(client, priv);
	input_set_drvdata(input, priv);

	err = input_register_device(input);
	if (err)
		goto err1;

	err = request_irq(priv->irq, exc7200_ts_isr, IRQF_TRIGGER_FALLING,
			  client->name, priv);
	if (err) {
		dev_err(&client->dev, "Unable to request touchscreen IRQ.\n");
		goto err2;
	}

	/*
	 * Disable the device for now. It will be enabled once the
	 * input device is opened.
	 */
	exc7200_ts_stop(priv);

	return 0;

err2:
	input_unregister_device(input);
	input = NULL; /* so we dont try to free it below */
err1:
	input_free_device(input);
	kfree(priv);
err0:
	return err;
}

static int __devexit exc7200_ts_remove(struct i2c_client *client)
{
	struct exc7200_ts_priv *priv = i2c_get_clientdata(client);

	free_irq(priv->irq, priv);
	/*
	 * exc7200_ts_stop() leaves IRQ disabled. We need to re-enable it
	 * so that device still works if we reload the driver.
	 */
	enable_irq(priv->irq);

	input_unregister_device(priv->input);
	kfree(priv);

	return 0;
}

#ifdef CONFIG_PM
static int exc7200_ts_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct exc7200_ts_priv *priv = i2c_get_clientdata(client);
	struct input_dev *input_dev = priv->input;

	mutex_lock(&input_dev->mutex);

	if (input_dev->users)
		exc7200_ts_stop(priv);

	mutex_unlock(&input_dev->mutex);

	if (device_may_wakeup(&client->dev)) {
#ifdef CONFIG_MACH_OLPC_XO_3
		priv->save_mfpr = mfp_setedge(irq_to_gpio(priv->client->irq), MFP_SETEDGE_FALLING);
#endif
		enable_irq_wake(priv->irq);
	}

	return 0;
}

static int exc7200_ts_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct exc7200_ts_priv *priv = i2c_get_clientdata(client);
	struct input_dev *input_dev = priv->input;

	if (device_may_wakeup(&client->dev)) {
#ifdef CONFIG_MACH_OLPC_XO_3
		mfp_write(irq_to_gpio(priv->client->irq), priv->save_mfpr);
#endif
		disable_irq_wake(priv->irq);
	}

	mutex_lock(&input_dev->mutex);

	if (input_dev->users)
		exc7200_ts_start(priv);

	mutex_unlock(&input_dev->mutex);

	return 0;
}

static SIMPLE_DEV_PM_OPS(exc7200_ts_pm, exc7200_ts_suspend, exc7200_ts_resume);
#endif

static const struct i2c_device_id exc7200_ts_id[] = {
	{ "exc7200_ts", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, exc7200_ts_id);

static struct i2c_driver exc7200_ts_driver = {
	.driver = {
		.name = "exc7200_ts",
#ifdef CONFIG_PM
		.pm = &exc7200_ts_pm,
#endif
	},
	.probe = exc7200_ts_probe,
	.remove = __devexit_p(exc7200_ts_remove),
	.id_table = exc7200_ts_id,
};

static int __init exc7200_ts_init(void)
{
	return i2c_add_driver(&exc7200_ts_driver);
}

static void __exit exc7200_ts_exit(void)
{
	i2c_del_driver(&exc7200_ts_driver);
}

MODULE_DESCRIPTION("EXC7200 Touchscreen driver");
MODULE_AUTHOR("Paul Fox <pgf@laptop.org>");
MODULE_LICENSE("GPL");

module_init(exc7200_ts_init);
module_exit(exc7200_ts_exit);

