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
#include <media/ov7670.h>	// TODO: Remove ov7670 dependency

// TODO: add debug switch
//static int debug;
//module_param(debug, bool, 0644);
//MODULE_PARM_DESC(debug, "Debug level (0-1)");
static int debug = 1;

struct regval_list {
	unsigned char reg_num;
	unsigned char value;
};

static struct regval_list siv120d_default_control_regs[] = {
	{0x04,	0x04},
	{0x05,	0x03},
	{0x07,	0x20},
	{0x10,	0x34},
	{0x11,	0x27},
	{0x12,	0x21},
	{0x16,	0xc6},
	{0x17,	0xaa},

	{0x20,	0x00},	//P_BNKT
	{0x21,	0x01},	//P_HBNKT
	{0x22,	0x01},	//P_ROWFIL
	{0x23,	0x01},	//P_VBNK
	{0xff,	0xff},	// end marker
};

static struct regval_list siv120d_default_AE_regs[] = {
	{0x11,	0x14},  // 6fps at lowlux
	{0x12,	0x78},	// D65 target 0x74
	{0x13,	0x78},	// CWF target 0x74
	{0x14,	0x78},	// A target   0x74
	{0x1E,	0x08},	// ini gain	0x08
	{0x34,	0x7d},
	{0x40,	0x60}, 	// Max x8

//0x41	0x20	//AG_TOP1	0x28	0x38
//0x42	0x20	//AG_TOP0	0x28	0x38
//0x43	0x00	//AG_MIN1	0x08	0x08
//0x44	0x00	//AG_MIN0	0x08	0x08
//0x45	0x00	//G50_dec	0x09	0x18
//0x46	0x0a	//G33_dec	0x17	0x25
//0x47	0x10	//G25_dec	0x1d	0x2a
//0x48	0x13	//G20_dec	0x21	0x2c
//0x49	0x15	//G12_dec	0x23	0x2f
//0x4a	0x18	//G09_dec	0x24	0x31
//0x4b	0x1a	//G06_dec	0x26	0x33
//0x4c	0x1d	//G03_dec	0x27	0x35
//0x4d	0x20	//G100_inc	0x27	0x28
//0x4e	0x10	//G50_inc	0x1a	0x1c
//0x4f	0x0a	//G33_inc	0x14	0x15
//0x50	0x08	//G25_inc	0x11	0x12
//0x51	0x06	//G20_inc	0x0f	0x10
//0x52	0x05	//G12_inc	0x0d	0x0e
//0x53	0x04	//G09_inc	0x0c	0x0c
//0x54	0x02	//G06_inc	0x0a	0x0b
//0x55	0x01	//G03_inc	0x09	0x0a
	{0xff,	0xff},	// end marker
};

static struct regval_list siv120d_default_AWB_regs[] = {
	{0x10,	0xd0},
	{0x11,	0xc0},
	{0x12,	0x80},
	{0x13,	0x7f},
	{0x14,	0x7f},
	{0x15,	0xfe},	// R gain Top
	{0x16,	0x80},	// R gain bottom
	{0x17,	0xcb},	// B gain Top
	{0x18,	0x70},	// B gain bottom 0x80
	{0x19,	0x94},	// Cr top value 0x90
	{0x1a,	0x6c},	// Cr bottom value 0x70
	{0x1b,	0x94},	// Cb top value 0x90
	{0x1c,	0x6c},	// Cb bottom value 0x70
	{0x1d,	0x94},	// 0xa0
	{0x1e,	0x6c},	// 0x60
	{0x20,	0xe8},	// AWB luminous top value
	{0x21,	0x30},	// AWB luminous bottom value 0x20
	{0x22,	0xa4},
	{0x23,	0x20},
	{0x25,	0x20},
	{0x26,	0x0f},
	{0x27,	0x01},	// BRTSRT
	{0x28,	0xb4},	// BRTRGNTOP result 0xb2
	{0x29,	0xb0},	// BRTRGNBOT
	{0x2a,	0x92},	// BRTBGNTOP result 0x90
	{0x2b,	0x8e},  // BRTBGNBOT
	{0x2c,	0x88},	// RGAINCONT
	{0x2d,	0x88},	// BGAINCONT

	{0x30,	0x00},
	{0x31,	0x10},
	{0x32,	0x00},
	{0x33,	0x10},
	{0x34,	0x02},
	{0x35,	0x76},
	{0x36,	0x01},
	{0x37,	0xd6},
	{0x40,	0x01},
	{0x41,	0x04},
	{0x42,	0x08},
	{0x43,	0x10},
	{0x44,	0x12},
	{0x45,	0x35},
	{0x46,	0x64},
	{0x50,	0x33},
	{0x51,	0x20},
	{0x52,	0xe5},
	{0x53,	0xfb},
	{0x54,	0x13},
	{0x55,	0x26},
	{0x56,	0x07},
	{0x57,	0xf5},
	{0x58,	0xea},
	{0x59,	0x21},

	{0x62,	0x88},	// G gain

	{0x63,	0xb3},	// R D30 to D20
	{0x64,	0xc3},	// B D30 to D20
	{0x65,	0xb3},	// R D20 to D30
	{0x66,	0xc3},	// B D20 to D30

	{0x67,	0xdd},	// R D65 to D30
	{0x68,	0xa0},	// B D65 to D30
	{0x69,	0xdd},	// R D30 to D65
	{0x6a,	0xa0},	// B D30 to D65
	{0xff,	0xff},	// end marker
};

static struct regval_list siv120d_default_IDP_regs[] = {
	{0x10,	0xff},
	{0x11,	0x0d},
	{0x12,	0x3d},/////////// 0xcb
	{0x14,	0x04}, // don't change

// DPCNR
	{0x17,	0x28},  // DPCNRCTRL
	{0x18,	0x00},  // DPTHR
	{0x19,	0x56},  // C DP Number ( Normal [7:6] Dark [5:4] ) | [3:0] DPTHRMIN
	{0x1A,	0x56},  // G DP Number ( Normal [7:6] Dark [5:4] ) | [3:0] DPTHRMAX
	{0x1B,	0x12},  // DPTHRSLP( [7:4] @ Normal | [3:0] @ Dark )
	{0x1C,	0x04},  // NRTHR
	{0x1D,	0x00},  // [5:0] NRTHRMIN 0x48
	{0x1E,	0x00},  // [5:0] NRTHRMAX 0x48
	{0x1F,	0x08},  // NRTHRSLP( [7:4] @ Normal | [3:0] @ Dark )	0x2f
	{0x20,	0x04},  // IllumiInfo STRTNOR
	{0x21,	0x0f},  // IllumiInfo STRTDRK

// Gamma
	{0x30,	0x0}, 	//0x0
	{0x31,	0x4}, 	//0x3
	{0x32,	0xb}, 	//0xb
	{0x33,	0x24},	//0x1f
	{0x34,	0x49},	//0x43
	{0x35,	0x66},	//0x5f
	{0x36,	0x7C},	//0x74
	{0x37,	0x8D},	//0x85
	{0x38,	0x9B},	//0x94
	{0x39,	0xAA},	//0xA2
	{0x3a,	0xb6},	//0xAF
	{0x3b,	0xca},	//0xC6
	{0x3c,	0xdc},	//0xDB
	{0x3d,	0xef},	//0xEF
	{0x3e,	0xf8},	//0xF8
	{0x3f,	0xFF},	//0xFF

// Shading Register Setting
	{0x40,	0x11},
	{0x41,	0x11},
	{0x42,	0x22},
	{0x43,	0x33},
	{0x44,	0x44},
	{0x45,	0x55},
	{0x46,	0x10},	// left R gain[7:4], right R gain[3:0]
	{0x47,	0x01},	// top R gain[7:4], bottom R gain[3:0]
	{0x48,	0x10},	// left Gr gain[7:4], right Gr gain[3:0] 0x21
	{0x49,	0x01},	// top Gr gain[7:4], bottom Gr gain[3:0]
	{0x4a,	0x10},	// left Gb gain[7:4], right Gb gain[3:0] 0x02
	{0x4b,	0x01},	// top Gb gain[7:4], bottom Gb gain[3:0]
	{0x4c,	0x10},	// left B gain[7:4], right B gain[3:0]
	{0x4d,	0x01},	// top B gain[7:4], bottom B gain[3:0]
	{0x4e,	0x04},	// X-axis center high[3:2], Y-axis center high[1:0]
	{0x4f,	0x50},	// X-axis center low[7:0] 0x50
	{0x50,	0xd0},	// Y-axis center low[7:0] 0xf6
	{0x51,	0x80},	// Shading Center Gain
	{0x52,	0x00},	// Shading R Offset
	{0x53,	0x00},	// Shading Gr Offset
	{0x54,	0x00},	// Shading Gb Offset
	{0x55,	0x00},	// Shading B Offset

// Interpolation
	{0x60,	0x57},	//INT outdoor condition
	{0x61,	0xff},	//INT normal condition

	{0x62,	0x77},	//ASLPCTRL 7:4 GE, 3:0 YE
	{0x63,	0x38},	//YDTECTRL (YE) [7] fixed,
	{0x64,	0x38},	//GPEVCTRL (GE) [7] fixed,

	{0x66,	0x0c},	//SATHRMIN
	{0x67,	0xff},
	{0x68,	0x04},	//SATHRSRT
	{0x69,	0x08},	//SATHRSLP

	{0x6a,	0xaf},	//PTDFATHR [7] fixed, [5:0] value
	{0x6b,	0x78},	//PTDLOTHR [6] fixed, [5:0] value

//
	{0x6d,	0x84},	//YFLTCTRL

// Color matrix (D65) - Daylight
	{0x71,	0x42},	//0x40
	{0x72,	0xbf},	//0xb9
	{0x73,	0x00},	//0x07
	{0x74,	0x0f},	//0x15
	{0x75,	0x31},	//0x21
	{0x76,	0x00},	//0x0a
	{0x77,	0x00},	//0xf8
	{0x78,	0xbc},	//0xc5
	{0x79,	0x44},	//0x46

// Color matrix (D30) - CWF
	{0x7a,	0x56},	//0x3a
	{0x7b,	0xbf},  //0xcd
	{0x7c,	0xeb},  //0xfa
	{0x7d,	0x1a},  //0x12
	{0x7e,	0x22},  //0x2c
	{0x7f,	0x04},  //0x02
	{0x80,	0xdc},  //0xf7
	{0x81,	0xc9},  //0xc7
	{0x82,	0x5b},  //0x42

// Color matrix (D20) - A
	{0x83,	0x4d},	//0x38
	{0x84,	0xc0},  //0xc4
	{0x85,	0xf3},  //0x04
	{0x86,	0x18},  //0x07
	{0x87,	0x24},  //0x25
	{0x88,	0x04},  //0x14
	{0x89,	0xe0},  //0xf0
	{0x8a,	0xcb},  //0xc2
	{0x8b,	0x55},  //0x4f

	{0x8c,	0x10},	//CMA select

//
	{0x8d,	0xa4},	//programmable edge
	{0x8e,	0x06},	//PROGEVAL
	{0x8f,	0x00},	//Cb/Cr coring

	{0x90,	0x15},	//GEUGAIN
	{0x91,	0x15},	//GEDGAIN
	{0x92,	0xf0},	//Ucoring [7:4] max, [3:0] min
	{0x94,	0x00},	//Uslope (1/128)
	{0x96,	0xf0},	//Dcoring [7:4] max, [3:0] min
	{0x98,	0x00},	//Dslope (1/128)

	{0x9a,	0x08},
	{0x9b,	0x18},

	{0x9f,	0x0c},	//YEUGAIN
	{0xa0,	0x0c},	//YEDGAIN
	{0xa1,	0x33},	//Yecore [7:4]upper [3:0]down

	{0xa9,	0x10},	// Cr saturation 0x12
	{0xaa,	0x10},	// Cb saturation 0x12
	{0xab,	0x82},	// Brightness
	{0xae,	0x40},	// Hue
	{0xaf,	0x86},	// Hue
	{0xb9,	0x10},	// 0x20 lowlux color
	{0xba,	0x20},	// 0x10 lowlux color

// inverse color space conversion
	{0xcc,	0x40},
	{0xcd,	0x00},
	{0xce,	0x58},
	{0xcf,	0x40},
	{0xd0,	0xea},
	{0xd1,	0xd3},
	{0xd2,	0x40},
	{0xd3,	0x6f},
	{0xd4,	0x00},

// ee/nr
	{0xd9,	0x08},
	{0xda,	0x1f},
	{0xdb,	0x05},
	{0xdc,	0x08},
	{0xdd,	0x3c},
	{0xde,	0xfb},	//NOIZCTRL

// dark offset
//	{0xdf,	0x10},
//	{0xe0,	0x60},
//	{0xe1,	0x90},
//	{0xe2,	0x08},
//	{0xe3,	0x0a},

// memory speed
	{0xe5,	0x15},
	{0xe6,	0x20},
	{0xe7,	0x04},
	{0xff,	0xff},
};

static struct regval_list siv120d_yuv422_regs[] = {
	{REG_BLK_SEL, BANK_3_IDP},
	{REG_OUTFMT, 0x3d},
	{0xff, 0xff},
};

static struct regval_list siv120d_rgb565_regs[] = {
	{REG_BLK_SEL, BANK_3_IDP},
	{REG_OUTFMT, 0xcb},
	{0xff, 0xff},
};

static struct regval_list siv120d_vga_regs[] = {
	{REG_BLK_SEL, BANK_0_CONTROL},
	{REG_VMODE, 0x2},
	{0xff, 0xff},
};

static struct regval_list siv120d_qvga_regs[] = {
	{REG_BLK_SEL, BANK_0_CONTROL},
	{REG_VMODE, 0x1},
	{0xff, 0xff},
};

static struct regval_list siv120d_qqvga_regs[] = {
	{REG_BLK_SEL, BANK_0_CONTROL},
	{REG_VMODE, 0x0},
	{0xff, 0xff},
};

static struct siv120d_format_struct {
	enum v4l2_mbus_pixelcode mbus_code;
	enum v4l2_colorspace colorspace;
	struct regval_list *regs;
} siv120d_formats[] = {
	{
		.mbus_code	= V4L2_MBUS_FMT_YUYV8_2X8,
		.colorspace	= V4L2_COLORSPACE_JPEG,
		.regs 		= siv120d_yuv422_regs,
	},
	{
		.mbus_code	= V4L2_MBUS_FMT_RGB565_2X8_LE,
		.colorspace	= V4L2_COLORSPACE_SRGB,
		.regs		= siv120d_rgb565_regs,
	},
};
#define N_SIV120D_FMTS ARRAY_SIZE(siv120d_formats)

static struct siv120d_win_size {
	int	width;
	int	height;
	struct regval_list *regs; /* Regs to tweak */
/* h/vref stuff */
} siv120d_win_sizes[] = {
	/* VGA */
	{
		.width		= 640,
		.height		= 480,
		.regs 		= siv120d_vga_regs,
	},
	/* QVGA */
	{
		.width		= 320,
		.height		= 240,
		.regs 		= siv120d_qvga_regs,
	},
	/* QQVGA */
	{
		.width		= 160,
		.height		= 120,
		.regs 		= siv120d_qqvga_regs,
	},
};
#define N_WIN_SIZES (ARRAY_SIZE(siv120d_win_sizes))

struct siv120d_info {
	struct v4l2_subdev sd;
	struct siv120d_format_struct *fmt;  /* Current format */
	unsigned int sat;		/* Saturation value */
	int hue;			/* Hue value */
	int min_width;			/* Filter out smaller sizes */
	int min_height;			/* Filter out smaller sizes */
	int clock_speed;		/* External clock speed (MHz) */
	u8 clkrc;			/* Clock divider value */
	int ae_enable;			/* Auto-Exposure enabled */
	int ae_target;			/* Target luminance for AE */
//	bool use_smbus;			/* Use smbus I/O instead of I2C */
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

/*
 * Write a list of register settings; ff/ff stops the process.
 */
static int siv120d_write_array(struct v4l2_subdev *sd, struct regval_list *vals)
{
	while (vals->reg_num != 0xff || vals->value != 0xff) {
		int ret = siv120d_write_i2c(sd, vals->reg_num, vals->value);
		if (ret < 0)
			return ret;
		vals++;
	}
	return 0;
}

static int siv120d_g_chip_ident(struct v4l2_subdev *sd,
		struct v4l2_dbg_chip_ident *chip)
{
	struct i2c_client *client = v4l2_get_subdevdata(sd);

	/* TODO: add V4L2_IDENT_SIV120D to v4l2-chip-ident.h later */
	return v4l2_chip_ident_i2c_client(client, chip, V4L2_IDENT_UNKNOWN, 0);
}

#define SIN_STEP 5
static const int siv120d_sin_table[] = {
	0, 6, 11, 17, 22,
	27, 32, 37, 41, 45,
	49, 52, 55, 58, 60,
	62, 63, 64, 64
};

static unsigned int siv120d_sine(int theta)
{
	int chs = 0;
	int sine;

	if (theta < 0) {
		theta = -theta;
		chs = 0x80;
	}
	if (theta <= 90)
		sine = siv120d_sin_table[theta/SIN_STEP];
	else {
		theta -= 90;
		sine = 64 - siv120d_sin_table[theta/SIN_STEP];
	}
	return sine ^ chs;
}

static unsigned int siv120d_cosine(int theta)
{
	theta = 90 - theta;
	if (theta > 180)
		theta -= 360;
	else if (theta < -180)
		theta += 360;
	return siv120d_sine(theta);
}

static int siv120d_s_sat(struct v4l2_subdev *sd, int value)
{
	struct siv120d_info *info = to_state(sd);
	int ret;

	if(value < 0 || value > 63)
		return -ERANGE;

	info->sat = value;

	ret = siv120d_switch_bank(sd, BANK_3_IDP);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_CRGAIN, value);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_CBGAIN, value);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_sat(struct v4l2_subdev *sd, __s32 *value)
{
	struct siv120d_info *info = to_state(sd);
	*value = info->sat;
	return 0;
}

static int siv120d_s_hue(struct v4l2_subdev *sd, int value)
{
	struct siv120d_info *info = to_state(sd);
	int ret;
	unsigned int sinth, costh;

	if (value < -180 || value > 180)
		return -ERANGE;

	info->hue = value;

	sinth = siv120d_sine(value);
	costh = siv120d_cosine(value);

	ret = siv120d_switch_bank(sd, BANK_3_IDP);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_HUECOS, (unsigned char)costh);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_HUESIN, (unsigned char)sinth);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_hue(struct v4l2_subdev *sd, __s32 *value)
{
	struct siv120d_info *info = to_state(sd);
	*value = info->hue;
	return 0;
}

static int siv120d_s_brightness(struct v4l2_subdev *sd, int value)
{
	int ret;

	if (value < -127 || value > 127)
		return -ERANGE;

	if(value < 0) {
		value = -value;
		value |= 0x80;
	}

	ret = siv120d_switch_bank(sd, BANK_3_IDP);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_BRTCNT, (unsigned char)value);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_brightness(struct v4l2_subdev *sd, __s32 *value)
{
	unsigned char tmp;
	int ret, v;

	ret = siv120d_switch_bank(sd, BANK_3_IDP);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_BRTCNT, &tmp);
	if(ret < 0)
		return ret;

	v = tmp & BRTCNT_MASK;
	v = (tmp & BRTCNT_SIGN) ? -v : v;

	*value = v;

	return 0;
}

static int siv120d_s_contrast(struct v4l2_subdev *sd, int value)
{
	int ret;

	if (value < 0 || value > 63)
		return -ERANGE;

	ret = siv120d_switch_bank(sd, BANK_3_IDP);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_CONTGAIN,
		(unsigned char)(value | CONTGAIN_ENABLE));
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_contrast(struct v4l2_subdev *sd, __s32 *value)
{
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_3_IDP);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_CONTGAIN, &tmp);
	if(ret < 0)
		return ret;
	*value = tmp & CONTGAIN_MASK;
	return 0;
}

static int siv120d_g_hflip(struct v4l2_subdev *sd, __s32 *value)
{
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_0_CONTROL);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_CNTR_B, &tmp);
	if(ret < 0)
		return ret;

	*value = (tmp & CNTR_B_HFLIP) == CNTR_B_HFLIP;

	return 0;
}


static int siv120d_s_hflip(struct v4l2_subdev *sd, int value)
{
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_0_CONTROL);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_CNTR_B, &tmp);
	if(ret < 0)
		return ret;

	if(value)
		tmp |= CNTR_B_HFLIP;
	else
		tmp &= ~CNTR_B_HFLIP;

	ret = siv120d_write_i2c(sd, REG_CNTR_B, tmp);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_vflip(struct v4l2_subdev *sd, __s32 *value)
{
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_0_CONTROL);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_CNTR_B, &tmp);
	if(ret < 0)
		return ret;

	*value = (tmp & CNTR_B_VFLIP) == CNTR_B_VFLIP;

	return 0;
}

static int siv120d_s_vflip(struct v4l2_subdev *sd, int value)
{
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_0_CONTROL);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_CNTR_B, &tmp);
	if(ret < 0)
		return ret;

	if(value)
		tmp |= CNTR_B_VFLIP;
	else
		tmp &= ~CNTR_B_VFLIP;

	ret = siv120d_write_i2c(sd, REG_CNTR_B, tmp);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_gain(struct v4l2_subdev *sd, __s32 *value)
{
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_1_AE);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_AGAIN, &tmp);
	if(ret < 0)
		return ret;

	*value = tmp;

	return 0;
}

static int siv120d_s_gain(struct v4l2_subdev *sd, int value)
{
	struct siv120d_info *info = to_state(sd);
	int ret;

	if(info->ae_enable)
		return -EBUSY;

	if (value < 0 || value > 0x9f)
		return -ERANGE;

	ret = siv120d_switch_bank(sd, BANK_1_AE);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_AGAIN, (unsigned char)value);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_autogain(struct v4l2_subdev *sd, __s32 *value)
{
	/* Not feasible for siv120d? AE also handles gain control */
	*value = 0;
	return 0;
}

static int siv120d_s_autogain(struct v4l2_subdev *sd, int value)
{
	/* Not feasible for siv120d? AE also handles gain control */
	return 0;
}

static int siv120d_g_exp(struct v4l2_subdev *sd, __s32 *value)
{
	struct siv120d_info *info = to_state(sd);
	*value = info->ae_target;
	return 0;
}

static int siv120d_s_exp(struct v4l2_subdev *sd, int value)
{
	struct siv120d_info *info = to_state(sd);
	int ret;

	/* Exposure target values are input parameters for AE */
	if(!info->ae_enable)
		return -EBUSY;

	if (value < 0 || value > 0xff)
		return -ERANGE;

	info->ae_target = value;

	ret = siv120d_switch_bank(sd, BANK_1_AE);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_Y_TARGET_N, (unsigned char)value);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_Y_TARGET_CWF, (unsigned char)value);
	if(ret < 0)
		return ret;
	ret = siv120d_write_i2c(sd, REG_Y_TARGET_A, (unsigned char)value);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_g_autoexp(struct v4l2_subdev *sd, __s32 *value)
{
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_1_AE);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_AE_CNTR, &tmp);
	if(ret < 0)
		return ret;

	*value = ((tmp & AE_CNTR_AE_ENABLE) == AE_CNTR_AE_ENABLE) ?
			V4L2_EXPOSURE_AUTO : V4L2_EXPOSURE_MANUAL;

	return 0;
}

static int siv120d_s_autoexp(struct v4l2_subdev *sd,
		enum v4l2_exposure_auto_type value)
{
	struct siv120d_info *info = to_state(sd);
	int ret;
	unsigned char tmp;

	ret = siv120d_switch_bank(sd, BANK_1_AE);
	if(ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_AE_CNTR, &tmp);
	if(ret < 0)
		return ret;

	if(value == V4L2_EXPOSURE_AUTO) {
		tmp |= AE_CNTR_AE_ENABLE;
		info->ae_enable = 1;
	}
	else {
		tmp &= ~AE_CNTR_AE_ENABLE;
		info->ae_enable = 0;
	}

	ret = siv120d_write_i2c(sd, REG_AE_CNTR, tmp);
	if(ret < 0)
		return ret;

	return 0;
}

static int siv120d_queryctrl(struct v4l2_subdev *sd,
		struct v4l2_queryctrl *qc)
{
	struct siv120d_info *info = to_state(sd);
	int ret;

	/* Fill in min, max, step and default value for these controls. */
	switch (qc->id) {
	case V4L2_CID_BRIGHTNESS:
		return v4l2_ctrl_query_fill(qc, -127, 127, 1, 0);
	case V4L2_CID_CONTRAST:
		return v4l2_ctrl_query_fill(qc, 0, 63, 1, 16);
	case V4L2_CID_VFLIP:
	case V4L2_CID_HFLIP:
		return v4l2_ctrl_query_fill(qc, 0, 1, 1, 0);
	case V4L2_CID_SATURATION:
		return v4l2_ctrl_query_fill(qc, 0, 63, 1, 32);
	case V4L2_CID_HUE:
		return v4l2_ctrl_query_fill(qc, -180, 180, 5, 0);
	case V4L2_CID_GAIN:
		ret = v4l2_ctrl_query_fill(qc, 0, 0x9f, 1, 8);
		if(info->ae_enable)
			qc->flags |= V4L2_CTRL_FLAG_INACTIVE;
		return ret;
	case V4L2_CID_AUTOGAIN:
		ret = v4l2_ctrl_query_fill(qc, 0, 1, 1, 1);
		qc->flags |= V4L2_CTRL_FLAG_DISABLED;
		return ret;
	case V4L2_CID_EXPOSURE:
		ret = v4l2_ctrl_query_fill(qc, 0, 0xff, 1, 0x80);
		if(!info->ae_enable)
			qc->flags |= V4L2_CTRL_FLAG_INACTIVE;
		return ret;
	case V4L2_CID_EXPOSURE_AUTO:
		return v4l2_ctrl_query_fill(qc, 0, 1, 1, 1);
	}
	return -EINVAL;
}

static int siv120d_g_ctrl(struct v4l2_subdev *sd, struct v4l2_control *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_BRIGHTNESS:
		return siv120d_g_brightness(sd, &ctrl->value);
	case V4L2_CID_CONTRAST:
		return siv120d_g_contrast(sd, &ctrl->value);
	case V4L2_CID_SATURATION:
		return siv120d_g_sat(sd, &ctrl->value);
	case V4L2_CID_HUE:
		return siv120d_g_hue(sd, &ctrl->value);
	case V4L2_CID_VFLIP:
		return siv120d_g_vflip(sd, &ctrl->value);
	case V4L2_CID_HFLIP:
		return siv120d_g_hflip(sd, &ctrl->value);
	case V4L2_CID_GAIN:
		return siv120d_g_gain(sd, &ctrl->value);
	case V4L2_CID_AUTOGAIN:
		return siv120d_g_autogain(sd, &ctrl->value);
	case V4L2_CID_EXPOSURE:
		return siv120d_g_exp(sd, &ctrl->value);
	case V4L2_CID_EXPOSURE_AUTO:
		return siv120d_g_autoexp(sd, &ctrl->value);
	}
	return -EINVAL;
}

static int siv120d_s_ctrl(struct v4l2_subdev *sd, struct v4l2_control *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_BRIGHTNESS:
		return siv120d_s_brightness(sd, ctrl->value);
	case V4L2_CID_CONTRAST:
		return siv120d_s_contrast(sd, ctrl->value);
	case V4L2_CID_SATURATION:
		return siv120d_s_sat(sd, ctrl->value);
	case V4L2_CID_HUE:
		return siv120d_s_hue(sd, ctrl->value);
	case V4L2_CID_VFLIP:
		return siv120d_s_vflip(sd, ctrl->value);
	case V4L2_CID_HFLIP:
		return siv120d_s_hflip(sd, ctrl->value);
	case V4L2_CID_GAIN:
		return siv120d_s_gain(sd, ctrl->value);
	case V4L2_CID_AUTOGAIN:
		return siv120d_s_autogain(sd, ctrl->value);
	case V4L2_CID_EXPOSURE:
		return siv120d_s_exp(sd, ctrl->value);
	case V4L2_CID_EXPOSURE_AUTO:
		return siv120d_s_autoexp(sd,
				(enum v4l2_exposure_auto_type) ctrl->value);
	}
	return -EINVAL;
}

static int siv120d_reset(struct v4l2_subdev *sd, u32 val)
{
	printk("siv120d: reset!\n");
	return 0;
}

static int siv120d_init(struct v4l2_subdev *sd, u32 val)
{
	struct siv120d_info *info = to_state(sd);

	printk("siv120d: init!\n");

	siv120d_switch_bank(sd, BANK_0_CONTROL);
	siv120d_write_array(sd, siv120d_default_control_regs);
	siv120d_switch_bank(sd, BANK_1_AE);
	siv120d_write_array(sd, siv120d_default_AE_regs);
	siv120d_switch_bank(sd, BANK_2_AWB);
	siv120d_write_array(sd, siv120d_default_AWB_regs);
	siv120d_switch_bank(sd, BANK_3_IDP);
	siv120d_write_array(sd, siv120d_default_IDP_regs);

	siv120d_switch_bank(sd, BANK_0_CONTROL);
	siv120d_write_i2c(sd, REG_CNTR_A, 0x5);

	/* Initialize private info */
	info->fmt = &siv120d_formats[0];
	info->sat = 32;
	info->hue = 0;
	info->clkrc = info->clock_speed / 30;
	info->ae_enable = 1;
	info->ae_target = 0x80;

	return 0;
}

static int siv120d_enum_mbus_fmt(struct v4l2_subdev *sd, unsigned index,
					enum v4l2_mbus_pixelcode *code)
{
	if(index >= N_SIV120D_FMTS)
		return -EINVAL;

	*code = siv120d_formats[index].mbus_code;
	return 0;
}

static int siv120d_try_fmt_internal(struct v4l2_subdev *sd,
		struct v4l2_mbus_framefmt *fmt,
		struct siv120d_format_struct **ret_fmt,
		struct siv120d_win_size **ret_wsize)
{
	int index;
	struct siv120d_win_size *wsize;

	for (index = 0; index < N_SIV120D_FMTS; index++)
		if (siv120d_formats[index].mbus_code == fmt->code)
			break;
	if (index >= N_SIV120D_FMTS) {
		/* default to first format */
		index = 0;
		fmt->code = siv120d_formats[0].mbus_code;
	}
	if (ret_fmt != NULL)
		*ret_fmt = siv120d_formats + index;
	/*
	 * Fields: the OV devices claim to be progressive.
	 */
	fmt->field = V4L2_FIELD_NONE;
	/*
	 * Round requested image size down to the nearest
	 * we support, but not below the smallest.
	 */
	for (wsize = siv120d_win_sizes; wsize < siv120d_win_sizes + N_WIN_SIZES;
	     wsize++)
		if (fmt->width >= wsize->width && fmt->height >= wsize->height)
			break;
	if (wsize >= siv120d_win_sizes + N_WIN_SIZES)
		wsize--;   /* Take the smallest one */
	if (ret_wsize != NULL)
		*ret_wsize = wsize;
	/*
	 * Note the size we'll actually handle.
	 */
	fmt->width = wsize->width;
	fmt->height = wsize->height;
	fmt->colorspace = siv120d_formats[index].colorspace;
	return 0;
}

static int siv120d_try_mbus_fmt(struct v4l2_subdev *sd,
			    struct v4l2_mbus_framefmt *fmt)
{
	return siv120d_try_fmt_internal(sd, fmt, NULL, NULL);
}

static int siv120d_s_mbus_fmt(struct v4l2_subdev *sd,
			  struct v4l2_mbus_framefmt *fmt)
{
	struct siv120d_format_struct *tfmt;
	struct siv120d_win_size *wsize;
	struct siv120d_info *info = to_state(sd);
	int ret;

	ret = siv120d_try_fmt_internal(sd, fmt, &tfmt, &wsize);

	if (ret)
		return ret;

	/*
	 * Now write the rest of the array.  Also store start/stops
	 */
	siv120d_write_array(sd, tfmt->regs);
	siv120d_write_array(sd, wsize->regs);
	info->fmt = tfmt;

	return 0;
}

static int siv120d_g_parm(struct v4l2_subdev *sd, struct v4l2_streamparm *parms)
{
	struct v4l2_captureparm *cp = &parms->parm.capture;
	struct siv120d_info *info = to_state(sd); //TODO

	if (parms->type != V4L2_BUF_TYPE_VIDEO_CAPTURE)
		return -EINVAL;

	memset(cp, 0, sizeof(struct v4l2_captureparm));
	cp->capability = V4L2_CAP_TIMEPERFRAME;
	cp->timeperframe.numerator = 1;
	cp->timeperframe.denominator = info->clock_speed;
	if ((info->clkrc & 0x40) == 0 && (info->clkrc & 0x3f) > 1)
		cp->timeperframe.denominator /= (info->clkrc & 0x3f);
	return 0;
}

static int siv120d_s_parm(struct v4l2_subdev *sd, struct v4l2_streamparm *parms)
{
	struct v4l2_captureparm *cp = &parms->parm.capture;
	struct v4l2_fract *tpf = &cp->timeperframe;
	struct siv120d_info *info = to_state(sd); //TODO
	int div;

	if (parms->type != V4L2_BUF_TYPE_VIDEO_CAPTURE)
		return -EINVAL;
	if (cp->extendedmode != 0)
		return -EINVAL;

	if (tpf->numerator == 0 || tpf->denominator == 0)
		div = 1;  /* Reset to full rate */
	else
		div = (tpf->numerator * info->clock_speed) / tpf->denominator;
	if (div == 0)
		div = 1;
	else if (div > 0x3f)
		div = 0x3f;
	info->clkrc = (info->clkrc & 0x80) | div;
	tpf->numerator = 1;
	tpf->denominator = info->clock_speed / div;

	// TODO write register

	return 0;
}

/*
 *  * Frame intervals.  Since frame rates are controlled with the clock
 *   * divider, we can only do 30/n for integer n values.  So no continuous
 *    * or stepwise options.  Here we just pick a handful of logical values.
 *     */

static int siv120d_enum_frameintervals(struct v4l2_subdev *sd,
		struct v4l2_frmivalenum *interval)
{
	if (interval->index != 0)
		return -EINVAL;

	interval->type = V4L2_FRMIVAL_TYPE_DISCRETE;
	interval->discrete.numerator = 1;
	interval->discrete.denominator = 30;

	return 0;
}

/*
 *  * Frame size enumeration
 *   */
static int siv120d_enum_framesizes(struct v4l2_subdev *sd,
		struct v4l2_frmsizeenum *fsize)
{
	if(fsize->index != 0)
		return -EINVAL;

	fsize->type = V4L2_FRMSIZE_TYPE_DISCRETE;
	fsize->discrete.width = 640;
	fsize->discrete.height = 480;

	return 0;
}

static int siv120d_detect(struct v4l2_subdev *sd)
{
	unsigned char v;
	int ret;

	ret = siv120d_init(sd, 0);
	if (ret < 0)
		return ret;
	ret = siv120d_read_i2c(sd, REG_CHIPID, &v);
	if (ret < 0)
		return ret;
	if (v != 0x12)
		return -ENODEV;
	ret = siv120d_read_i2c(sd, REG_INFO, &v);
	if (ret < 0)
		return ret;
	if (v != 0x13)
		return -ENODEV;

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

	.g_ctrl = siv120d_g_ctrl,
	.s_ctrl = siv120d_s_ctrl,
	.queryctrl = siv120d_queryctrl,
	.reset = siv120d_reset,
	.init = siv120d_init,
#ifdef CONFIG_VIDEO_ADV_DEBUG
	.g_register = siv120d_g_register,
	.s_register = siv120d_s_register,
#endif

};

static const struct v4l2_subdev_video_ops siv120d_video_ops = {
	.enum_mbus_fmt = siv120d_enum_mbus_fmt,
	.try_mbus_fmt = siv120d_try_mbus_fmt,
	.s_mbus_fmt = siv120d_s_mbus_fmt,
	.s_parm = siv120d_s_parm,
	.g_parm = siv120d_g_parm,
	.enum_frameintervals = siv120d_enum_frameintervals,
	.enum_framesizes = siv120d_enum_framesizes,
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
	int ret;

	info = kzalloc(sizeof(struct siv120d_info), GFP_KERNEL);
	if (info == NULL)
		return -ENOMEM;
	sd = &info->sd;
	v4l2_i2c_subdev_init(sd, client, &siv120d_ops);

	info->clock_speed = 30; /* default: a guess */
	if (client->dev.platform_data) {
		/* TODO: Extract i2c_board_info to board config file */
		struct ov7670_config *config = client->dev.platform_data;

		info->min_width = config->min_width;
		info->min_height = config->min_height;
	//TODO: support smbus	info->use_smbus = config->use_smbus;

		if (config->clock_speed)
			info->clock_speed = config->clock_speed;
	}

	/* Make sure it's an siv120d */
	ret = siv120d_detect(sd);
	if (ret) {
		v4l_dbg(1, debug, client,
			"chip found @ 0x%x (%s) is not an siv120d chip.\n",
			client->addr << 1, client->adapter->name);
		kfree(info);
		return ret;
	}
	v4l_info(client, "chip found @ 0x%02x (%s)\n",
			client->addr << 1, client->adapter->name);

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

MODULE_AUTHOR("Peyton Huang <peyton.huang@quantatw.com>");
MODULE_DESCRIPTION("A low-level driver for SETi SIV120D sensors");
MODULE_LICENSE("GPL");
