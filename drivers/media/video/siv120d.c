/*
 * SETi Co.,Ltd. VGA CMOS IMAGE SENSOR Driver
 *
 * A V4L2 driver for SETi SIV120D cameras.
 *
 * Copyright (C) 2011 Quanta Computer Inc.
 * Written by Peyton Huang <Peyton.Huang@quantatw.com>
 *
 * Based on ov7670 camera driver,
 * Copyright 2006-7 Jonathan Corbet <corbet@lwn.net>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version 2
 * as published by the Free Software Foundation.
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/videodev2.h>
#include <media/v4l2-device.h>
#include <media/v4l2-chip-ident.h>
#include <media/v4l2-mediabus.h>
#include <media/siv120d.h>

//MODULE_AUTHOR("Peyton Huang <peyton.huang@quantatw.com>");
//MODULE_DESCRIPTION("A low-level driver for SETi SIV120D sensors");
//MODULE_LICENSE("GPL");

struct siv120d_info {
	struct v4l2_subdev sd;
};

static inline struct siv120d_info *to_state(struct v4l2_subdev *sd)
{
	return container_of(sd, struct siv120d_info, sd);
}

static int siv120d_switch_bank(struct v4l2_subdev *sd, unsigned char bank)
{
        struct i2c_client *client = v4l2_get_subdevdata(sd);
        u8 data[2] = {REG_BLK_SEL, bank};
        struct i2c_msg msg;
        int ret;

	/*
	 * Switch to designated bank
	 */
	msg.addr = client->addr;
	msg.flags = 0;
	msg.len = sizeof(data);
	msg.buf = data;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 0) {
		printk(KERN_ERR "Error %d on register bank switching\n", ret);
		return ret;
	}

	return 0;
}

static int siv120d_read_i2c(struct v4l2_subdev *sd, unsigned char reg, 
		unsigned char *value)
{
	struct i2c_client *client = v4l2_get_subdevdata(sd);
	u8 data = reg;
	struct i2c_msg msg;
	int ret;

	/*
	 * Send out the register address...
	 */
	msg.addr = client->addr;
	msg.flags = 0;
	msg.len = 1;
	msg.buf = &data;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 0) {
		printk(KERN_ERR "Error %d on register write\n", ret);
		return ret;
	}
	/*
	 * ...then read back the result.
	 */
	msg.flags = I2C_M_RD;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret >= 0) {
		*value = data;
		ret = 0;
	}
	return ret;
}


static int siv120d_write_i2c(struct v4l2_subdev *sd, unsigned char reg,
		unsigned char value)
{
	struct i2c_client *client = v4l2_get_subdevdata(sd);
	struct i2c_msg msg;
	unsigned char data[2] = { reg, value };
	int ret;

	msg.addr = client->addr;
	msg.flags = 0;
	msg.len = 2;
	msg.buf = data;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret > 0)
		ret = 0;
	return ret;
}

static int siv120d_g_chip_ident(struct v4l2_subdev *sd,
		struct v4l2_dbg_chip_ident *chip)
{
	struct i2c_client *client = v4l2_get_subdevdata(sd);

	/* TODO: add V4L2_IDENT_SIV120D to v4l2-chip-ident.h later */
	return v4l2_chip_ident_i2c_client(client, chip, V4L2_IDENT_UNKNOWN, 0);
}

static int siv120d_reset(struct v4l2_subdev *sd, u32 val)
{
	printk("siv120d: reset!\n");
	return 0;
}


static int siv120d_init(struct v4l2_subdev *sd, u32 val)
{
	printk("siv120d: init!\n");
	return 0;
}

#ifdef CONFIG_VIDEO_ADV_DEBUG
static int siv120d_g_register(struct v4l2_subdev *sd, struct v4l2_dbg_register *reg)
{
	struct i2c_client *client = v4l2_get_subdevdata(sd);
	unsigned char val = 0;
	int ret;

	if (!v4l2_chip_match_i2c_client(client, &reg->match))
		return -EINVAL;
	if (!capable(CAP_SYS_ADMIN))
		return -EPERM;
	siv120d_switch_bank(sd, (reg->reg >> 8) & 0x3);
	ret = siv120d_read_i2c(sd, reg->reg & 0xff, &val);
	reg->val = val;
	reg->size = 1;
	return ret;
}

static int siv120d_s_register(struct v4l2_subdev *sd, struct v4l2_dbg_register *reg)
{
	struct i2c_client *client = v4l2_get_subdevdata(sd);

	if (!v4l2_chip_match_i2c_client(client, &reg->match))
		return -EINVAL;
	if (!capable(CAP_SYS_ADMIN))
		return -EPERM;
	siv120d_switch_bank(sd, (reg->reg >> 8) & 0x3);
	siv120d_write_i2c(sd, reg->reg & 0xff, reg->val & 0xff);
	return 0;
}
#endif

static const struct v4l2_subdev_core_ops siv120d_core_ops = {
	.g_chip_ident = siv120d_g_chip_ident,

//	.g_ctrl = siv120d_g_ctrl,
//	.s_ctrl = siv120d_s_ctrl,
//	.queryctrl = siv120d_queryctrl,
	.reset = siv120d_reset,
	.init = siv120d_init,
#ifdef CONFIG_VIDEO_ADV_DEBUG
	.g_register = siv120d_g_register,
	.s_register = siv120d_s_register,
#endif

};

static const struct v4l2_subdev_video_ops siv120d_video_ops = {
/*
	.enum_mbus_fmt = siv120d_enum_mbus_fmt,
	.try_mbus_fmt = siv120d_try_mbus_fmt,
	.s_mbus_fmt = siv120d_s_mbus_fmt,
	.s_parm = siv120d_s_parm,
	.g_parm = siv120d_g_parm,
	.enum_frameintervals = siv120d_enum_frameintervals,
	.enum_framesizes = siv120d_enum_framesizes,
*/
};

static const struct v4l2_subdev_ops siv120d_ops = {
	.core = &siv120d_core_ops,
	.video = &siv120d_video_ops,
};

static int siv120d_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct v4l2_subdev *sd;
	struct siv120d_info *info;

	info = kzalloc(sizeof(struct siv120d_info), GFP_KERNEL);
	if (info == NULL)
		return -ENOMEM;
	sd = &info->sd;
	v4l2_i2c_subdev_init(sd, client, &siv120d_ops);

	return 0;
}

static int siv120d_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	v4l2_device_unregister_subdev(sd);
	kfree(to_state(sd));
	return 0;
}

static const struct i2c_device_id siv120d_id[] = {
	{ "siv120d", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, siv120d_id);

static struct i2c_driver siv120d_driver = {
	.driver = {
		.owner	= THIS_MODULE,
		.name	= "siv120d",
	},
	.probe		= siv120d_probe,
	.remove		= siv120d_remove,
	.id_table	= siv120d_id,
};

static __init int init_siv120d(void)
{
	return i2c_add_driver(&siv120d_driver);
}

static __exit void exit_siv120d(void)
{
	i2c_del_driver(&siv120d_driver);
}

module_init(init_siv120d);
module_exit(exit_siv120d);

