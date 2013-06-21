/*
 * Marvell HDMI driver
 * Jiangang Jing
 * Copyright (c) 2009, Marvell International Ltd (jgjing@marvell.com)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * (C) Copyright 2009 Marvell International Ltd.
 * All Rights Reserved
*/
#define DEBUG

#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <asm/types.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/fs.h>
#include <linux/spinlock.h>
#include <linux/interrupt.h>
#include <linux/kthread.h>
#include <linux/jiffies.h>
#include <linux/clk.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/of_i2c.h>

#include <asm-generic/errno.h>
#include <asm/uaccess.h>
#include <asm/irq.h>

#include "pxa688_hdmi.h"
#include "pxa688_hdmi_regs.h"
#include "pxa168fb.h"
#include "pxa168_common.h"

#include <mach/regs-apmu.h>
#include <plat/mfp.h>

static atomic_t hdmi_state = ATOMIC_INIT(0);
static bool timer_inited = 0;
static int late_disable_flag;

struct hdmi_info {
	struct device	*dev;
	struct clk	*clk;

	void		*reg_base;

	u32		gpio;
	unsigned int	irq;
	int		hpd_in;

	struct i2c_adapter	*adapter;
	u8		*edid;
	struct fb_monspecs *monspecs;
	struct list_head modes;
	int		num_modes;

	struct timer_list jitter_timer;
	struct work_struct work;
	struct delayed_work delay_disable;

	/* current hdmiphy conf index */
	struct hdmi_config	cfg;
	struct hdmi_pll_config	pll_cfg;
};

static const struct hdmi_config cea_timings[] = {
{ {640, 480, 25200, 96, 16, 48, 2, 10, 33, 0, 0, 0}, {1, HDMI_HDMI} },
{ {720, 480, 27027, 62, 16, 60, 6, 9, 30, 0, 0, 0}, {2, HDMI_HDMI} },
{ {1280, 720, 74250, 40, 110, 220, 5, 5, 20, 1, 1, 0}, {4, HDMI_HDMI} },
{ {1920, 540, 74250, 44, 88, 148, 5, 2, 15, 1, 1, 1}, {5, HDMI_HDMI} },
{ {1440, 240, 27027, 124, 38, 114, 3, 4, 15, 0, 0, 1}, {6, HDMI_HDMI} },
{ {1920, 1080, 148500, 44, 88, 148, 5, 4, 36, 1, 1, 0}, {16, HDMI_HDMI} },
{ {720, 576, 27000, 64, 12, 68, 5, 5, 39, 0, 0, 0}, {17, HDMI_HDMI} },
{ {1280, 720, 74250, 40, 440, 220, 5, 5, 20, 1, 1, 0}, {19, HDMI_HDMI} },
{ {1920, 540, 74250, 44, 528, 148, 5, 2, 15, 1, 1, 1}, {20, HDMI_HDMI} },
{ {1440, 288, 27000, 126, 24, 138, 3, 2, 19, 0, 0, 1}, {21, HDMI_HDMI} },
{ {1440, 576, 54000, 128, 24, 136, 5, 5, 39, 0, 0, 0}, {29, HDMI_HDMI} },
{ {1920, 1080, 148500, 44, 528, 148, 5, 4, 36, 1, 1, 0}, {31, HDMI_HDMI} },
{ {1920, 1080, 74250, 44, 638, 148, 5, 4, 36, 1, 1, 0}, {32, HDMI_HDMI} },
{ {2880, 480, 108108, 248, 64, 240, 6, 9, 30, 0, 0, 0}, {35, HDMI_HDMI} },
{ {2880, 576, 108000, 256, 48, 272, 5, 5, 39, 0, 0, 0}, {37, HDMI_HDMI} },
};

static const struct hdmi_config vesa_timings[] = {
/* VESA From Here */
{ {640, 480, 25175, 96, 16, 48, 2 , 11, 31, 0, 0, 0}, {4, HDMI_DVI} },
{ {800, 600, 40000, 128, 40, 88, 4 , 1, 23, 1, 1, 0}, {9, HDMI_DVI} },
{ {848, 480, 33750, 112, 16, 112, 8 , 6, 23, 1, 1, 0}, {0xE, HDMI_DVI} },
{ {1280, 768, 79500, 128, 64, 192, 7 , 3, 20, 1, 0, 0}, {0x17, HDMI_DVI} },
{ {1280, 800, 83500, 128, 72, 200, 6 , 3, 22, 1, 0, 0}, {0x1C, HDMI_DVI} },
{ {1360, 768, 85500, 112, 64, 256, 6 , 3, 18, 1, 1, 0}, {0x27, HDMI_DVI} },
{ {1280, 960, 108000, 112, 96, 312, 3 , 1, 36, 1, 1, 0}, {0x20, HDMI_DVI} },
{ {1280, 1024, 108000, 112, 48, 248, 3 , 1, 38, 1, 1, 0}, {0x23, HDMI_DVI} },
{ {1024, 768, 65000, 136, 24, 160, 6, 3, 29, 0, 0, 0}, {0x10, HDMI_DVI} },
{ {1400, 1050, 121750, 144, 88, 232, 4, 3, 32, 1, 0, 0}, {0x2A, HDMI_DVI} },
{ {1440, 900, 106500, 152, 80, 232, 6, 3, 25, 1, 0, 0}, {0x2F, HDMI_DVI} },
{ {1680, 1050, 146250, 176 , 104, 280, 6, 3, 30, 1, 0, 0}, {0x3A, HDMI_DVI} },
{ {1366, 768, 85500, 143, 70, 213, 3, 3, 24, 1, 1, 0}, {0x51, HDMI_DVI} },
{ {1920, 1080, 148500, 44, 148, 80, 5, 4, 36, 1, 1, 0}, {0x52, HDMI_DVI} },
{ {1280, 768, 68250, 32, 48, 80, 7, 3, 12, 0, 1, 0}, {0x16, HDMI_DVI} },
{ {1400, 1050, 101000, 32, 48, 80, 4, 3, 23, 0, 1, 0}, {0x29, HDMI_DVI} },
{ {1680, 1050, 119000, 32, 48, 80, 6, 3, 21, 0, 1, 0}, {0x39, HDMI_DVI} },
{ {1280, 800, 79500, 32, 48, 80, 6, 3, 14, 0, 1, 0}, {0x1B, HDMI_DVI} },
{ {1280, 720, 74250, 40, 110, 220, 5, 5, 20, 1, 1, 0}, {0x55, HDMI_DVI} }
};

static const struct hdmi_pll_config pll_config[] = {
/* These values for operation with a 26 MHz crystal  */
{25, 3, 0x1171d, 39, 0, 0x2},
{27, 3, 0x12710, 42, 0, 0x2},
{54, 2, 0x12710, 42, 0, 0x2},
{74, 2, 0x007e8, 57, 0, 0x4},
{108, 1, 0x1247d, 42, 0, 0x2},
{148, 1, 0x007e8, 57, 0, 0x4}
};

void hdmi_reg_write(struct hdmi_info *hi, unsigned int addr,
			unsigned int data)
{
       dss_writel((data & 0xff), HDMI_OFFSET + HDMI_DATA);
       dss_writel((addr | 1 << 31), HDMI_OFFSET + HDMI_ADDR);
}

unsigned int hdmi_reg_read(struct hdmi_info *hi,unsigned int addr)
{
	dss_writel((addr | 1 << 30), HDMI_OFFSET + HDMI_ADDR);
	return (dss_readl(HDMI_OFFSET + HDMI_DATA) & 0xff);
}

static void hdmi_ref_clock(int en)
{
        u32 val = __raw_readl((void __iomem *)APMU_LCD_CLK_RES_CTRL);
	if (en) {
		pr_info("hdmi_ref_clock enabled\n");
		val |= (1 << 13);
	} else
        	val &= ~(1 << 13);
        __raw_writel(val, (void __iomem *)APMU_LCD_CLK_RES_CTRL);
        return;
}

int hdmi_pll_find_cfg(struct hdmi_info *hi)
{
        int i;

        for (i = 0; i < ARRAY_SIZE(pll_config); i++) {
                if (pll_config[i].freq == (hi->cfg.timings.pixel_clock/1000)) {
                        hi->pll_cfg = pll_config[i];
			break;
		}
        }
        return 0;
}

int hdmi_pll_enable(struct hdmi_info *hi)
{
	volatile unsigned int value;
	
	unsigned int HDMI_CKBIT=1;
	unsigned int VPLL_CALCLK_DIV=1;
	unsigned int VDDM=1;
	unsigned int VDDL=9;
	unsigned int ICP=9;
	unsigned int VREG_IVREF=2;
//	unsigned int RESET_OFFSET=0;
	unsigned int CLK_DET_EN=1;
	unsigned int INTPI=5;
//	unsigned int RESET_INTP_EXT=0;
	unsigned int MODE=1;
	unsigned int VTH_VPLL_CA=2;
	unsigned int EN_PANEL=1;
	int count = 0x10000;

	hdmi_pll_find_cfg(hi);

	value = (INTPI << HDMI_PLL_CFG_0_INTPI_BASE)		|
		(CLK_DET_EN << HDMI_PLL_CFG_0_CLK_DET_EN)	|
		(hi->pll_cfg.kvco << HDMI_PLL_CFG_0_KVCO_BASE)	|
		(VREG_IVREF  << HDMI_PLL_CFG_0_VREG_IVREF_BASE)		|
		(hi->pll_cfg.postdiv << HDMI_PLL_CFG_0_POSTDIV_BASE)	|
		(ICP  << HDMI_PLL_CFG_0_ICP_BASE)		|
		(VDDL << HDMI_PLL_CFG_0_VDDL_BASE)		|
		(VDDM << HDMI_PLL_CFG_0_VDDM_BASE)		|
		(VPLL_CALCLK_DIV << HDMI_PLL_CFG_0_VPLL_CALCLK_DIV_BASE)|
		(HDMI_CKBIT);
	dss_writel(value, HDMI_OFFSET + HDMI_PLL_CFG_0);
	
	value =	(VTH_VPLL_CA << HDMI_PLL_CFG_1_VTH_VPLL_CA_BASE)| 
		(EN_PANEL << HDMI_PLL_CFG_1_EN_PANEL)		|
	        (hi->cfg.cm.mode << HDMI_PLL_CFG_1_EN_HDMI)	|
	        (hi->pll_cfg.freq_offset_inner << HDMI_PLL_CFG_1_FREQ_OFFSET_INNER_BASE)|
	        (MODE << HDMI_PLL_CFG_1_MODE) | 0; 
	dss_writel(value, HDMI_OFFSET + HDMI_PLL_CFG_1);
	value |= 1 << HDMI_PLL_CFG_1_FREQ_OFFSET_READY_ADJ;
	dss_writel(value, HDMI_OFFSET + HDMI_PLL_CFG_1);

	dss_writel(0, HDMI_OFFSET + HDMI_PLL_CFG_2);

	/* Power Down the pll and set the divider ratios*/
	value = (hi->pll_cfg.hdmi_pll_fbdiv << HDMI_PLL_CFG_3_HDMI_PLL_FBDIV_BASE)|
	       (hi->pll_cfg.hdmi_pll_refdiv << HDMI_PLL_CFG_3_HDMI_PLL_REFDIV_BASE);
	dss_writel(value, HDMI_OFFSET + HDMI_PLL_CFG_3);

	/* power up the pll */
	value |= HDMI_PLL_CFG_3_HDMI_PLL_ON;	
	dss_writel(value, HDMI_OFFSET + HDMI_PLL_CFG_3);

	/*wait 10us : just an estimate*/
	udelay(100);

	/* release the pll out of reset*/
	value |= HDMI_PLL_CFG_3_HDMI_PLL_RSTB; 
	dss_writel(value, HDMI_OFFSET + HDMI_PLL_CFG_3);
	
	/* PLL_LOCK should be 1, */
	value = dss_readl(HDMI_OFFSET +HDMI_PLL_CFG_3);
	value &= 0x400000;
	while ( !value )	{
		value = dss_readl(HDMI_OFFSET +HDMI_PLL_CFG_3);
		value &= 0x400000;
		udelay(10);
		count--;
		if (count <= 0) {
			printk("%s PLL lock timeout error, HDMI_PLL_CFG_3 %x\n",
				__func__, value);
			return -EIO;
		}
	}
	 
	mdelay(1);
	
	/* MODE=3;*/
	value = dss_readl(HDMI_OFFSET + HDMI_PLL_CFG_1) |
			(MODE << HDMI_PLL_CFG_1_MODE);
	dss_writel(value, HDMI_OFFSET + HDMI_PLL_CFG_1);

	/*finish HDMI_PLL setup */
	return 0;
}

/* This is very XO centric it needs to be abstracted */

int hdmi_phy_enable(struct hdmi_info *hi)
{
#ifdef FIXME
	unsigned int DAMP=1;
	unsigned int EAMP=1;
	unsigned int CP=1;
	unsigned int AJD=1;
	unsigned int SVTX=1;
	unsigned int IDRV=8;
#endif

	/* Do this as device-tree options */
	 dss_writel(0xaab6ddb6, HDMI_OFFSET + HDMI_PHY_CFG_0);

	if(hi->pll_cfg.freq == 148)
		dss_writel(0x02499999, HDMI_OFFSET + HDMI_PHY_CFG_1);
	else
		dss_writel(0x02488888, HDMI_OFFSET + HDMI_PHY_CFG_1);

	return 0;
}
	
u8 check_sum(u8 *pDataBuf, u8 length)
{
	u8 chkSum = 0;
	u8 count;
	u8 ret;
	if (pDataBuf == NULL || length == 0)
		return 0;

	for (count = 0; count < length; count++)
		chkSum += pDataBuf[count];
	ret = 0x100-chkSum;
	return ret;
}

void hdmi_send_packet(struct hdmi_info *hi, u32 pkt_idx,
			u8 *pDataBuf, u8 length)
{
	u32 pkt_byte_base, i;

	pkt_byte_base = HDTX_PKT0_BYTE0_30 + 0x20*pkt_idx;

	for (i = 0; i < length; i++)
		hdmi_reg_write(hi, pkt_byte_base+i,  pDataBuf[i]);

	hdmi_reg_write(hi, pkt_byte_base+31, 1);

	/* transmit pkt_idx*/
	hdmi_reg_write(hi, HDTX_HOST_PKT_CTRL1,
		(0x1<<pkt_idx) | hdmi_reg_read(hi, HDTX_HOST_PKT_CTRL1));
	hdmi_reg_write(hi, HDTX_HOST_PKT_CTRL0,
		(0x1<<pkt_idx) | hdmi_reg_read(hi, HDTX_HOST_PKT_CTRL0));
}

void hdmi_video_cfg(struct hdmi_info *hi, u32 hd_en)
{
	int mclk_div;

	mclk_div = 6;
	printk("hdmi_video_cfg: mclk_div 0x%x\n", mclk_div);
	printk("hdmi_video_cfg: hd_en %d\n", hd_en);
	dss_writel(0|hd_en<<4|mclk_div<<5|5<<9|5<<13,
		HDMI_OFFSET + HDMI_CLOCK_CFG);

	dss_writel(0, HDMI_OFFSET + HDMI_PHY_CFG_2);
	dss_writel(1<<16, HDMI_OFFSET + HDMI_PHY_CFG_2);
	dss_writel(1<<4, HDMI_OFFSET + HDMI_PHY_CFG_2);
	/*packet header for AVI Packet in pkt1*/
	{
		u8 buf[14];
		buf[0] = 0x82;
		buf[1] = 0x2;
		buf[2] = 0xd;
		buf[3] = 0x0;	/* checksum : 0xb3*/
		buf[4] = 0x10;	/* RGB, Active Format, no bar, no scan*/
		buf[5] = 0xa8;	/* ITU-R 709, 16:9*/
		buf[6] = 0x0;	/* No IT content, xvYCC601, no scaling*/
		switch (hi->cfg.cm.code) {
		case 0:
			buf[7] = 0x3;
			break;
		case 1:
			buf[7] = 0x4;
			break;
		case 2:
			buf[7] = 0x10;
			break;
		case 3:
			buf[7] = 0x1;
			break;
		case 4:
			buf[7] = 0x9;
			break;
		case 5:
			buf[7] = 0x12;
			break;
		case 6:
			buf[7] = 0x18;
			break;
		case 7:
			buf[7] = 0xd;
			break;
		case 8:
			buf[7] = 0xf;
			break;
		case 9:
			buf[7] = 0x1c;
			break;
		case 10:
			buf[7] = 0x16;
			break;
		case 11:
			buf[7] = 0x24;
			break;
		case 12:
			buf[7] = 0x26;
			break;
		}
		buf[8] = 0x0;	/* limited YCC range, graphics, no repeat*/
		buf[9] = 0x0;
		buf[10] = 0x0;
		buf[11] = 0x0;
		buf[12] = 0x0;
		buf[13] = 0x0;

		buf[3] = check_sum(buf, sizeof(buf));
		hdmi_send_packet(hi, 1, buf, sizeof(buf));
	}
	hdmi_reg_write(hi, HDTX_TDATA3_0, 0xe0);
	hdmi_reg_write(hi, HDTX_TDATA3_1, 0x83);
	hdmi_reg_write(hi, HDTX_TDATA3_2, 0xf);
	
	hdmi_phy_enable(hi);
	/* auto detection enabled  Internal Logic Video Format Detect bit 6*/
  	/* HDMI_CTRL, enable HDMI mode*/
  	hdmi_reg_write(hi, HDTX_HDMI_CTRL, HDMI_MODE);
   
	hdmi_reg_write(hi, HDTX_DC_FIFO_WR_PTR,  0x1); /*No deep color support*/
	hdmi_reg_write(hi, HDTX_DC_FIFO_RD_PTR,  0x1A); 

	hdmi_reg_write(hi, HDTX_DC_FIFO_SFT_RST, 0x1);
	hdmi_reg_write(hi, HDTX_DC_FIFO_SFT_RST, 0x0);

	hdmi_reg_write(hi, HDTX_PHY_FIFO_PTRS, 0x08);

	hdmi_reg_write(hi, HDTX_PHY_FIFO_SOFT_RST, 0x1);
	hdmi_reg_write(hi, HDTX_PHY_FIFO_SOFT_RST, 0x0);

	hdmi_reg_write(hi, HDTX_VIDEO_CTRL, 0x0 );
  	hdmi_reg_write(hi, HDTX_VIDEO_CTRL, HDTX_VIDEO_CTRL_INT_FRM_SEL );

	if (hdmi_reg_read(hi, HDTX_VIDEO_STS));
		pr_info("hdmi_video_cfg: I have auto-learned the video frame format\n");
}

static const struct hdmi_config *hdmi_find_timing(struct hdmi_info *hi,
                                        const struct hdmi_config *timings_arr,
                                        int len)
{
        int i;

        for (i = 0; i < len; i++) {
                if (timings_arr[i].cm.code == hi->cfg.cm.code)
                        return &timings_arr[i];
        }
        return NULL;
}

static const struct hdmi_config *hdmi_get_timings(struct hdmi_info *hi)
{
	const struct hdmi_config *arr;
	int len;

	if (hi->cfg.cm.mode == HDMI_DVI) {
		arr = vesa_timings;
		len = ARRAY_SIZE(vesa_timings);
	} else {
		hi->cfg.cm.mode = HDMI_HDMI;
		arr = cea_timings;
		len = ARRAY_SIZE(cea_timings);
	}

	return hdmi_find_timing(hi, arr, len);
}

static void hdmi_get_edidinfo(struct hdmi_info *hi)
{
	if (!hi->adapter)
		return;

	hi->edid = fb_ddc_read(hi->adapter);
	fb_edid_to_monspecs(hi->edid, hi->monspecs);
}

static int hdmi_is_valid_mode(struct fb_videomode *mode,
                const struct hdmi_info *hi, const struct hdmi_config *arr, int len)
{
	int i = 0;

        for (i = 0; i < len; i++) {
                if ((arr[i].timings.x_res == mode->xres) &&
                    (arr[i].timings.y_res == mode->yres)) {
        		pr_info("%dx%d @ %d Hz valid mode\n", mode->xres, mode->yres,
                		mode->refresh);
                        return i;
		}
        }
	pr_info("REJECT: %dx%d @ %d Hz valid mode\n", mode->xres, mode->yres,
            		mode->refresh);

        return -1;
}

static void hdmi_get_config(struct hdmi_info *hi)
{
	const struct hdmi_config *arr;
	const struct hdmi_config *timing;
	struct fb_videomode *modes;
	int len, i, cfg, num_modes;
	int prefered = 0;

	hdmi_get_edidinfo(hi);
#ifdef FIXME
	/* We need to to extended edid parsing to
	 * figure out if we are DVI or HDMI, for now
	 * we just do hdmi timings as DVI hasn't been
	 * tested extensively
	 */
	/*if (hdmi_find_cea_extension(hi->edid)) {
	} else {
		hi->cfg.cm.mode == HDMI_DVI;
		arr = vesa_timings;
		len = ARRAY_SIZE(vesa_timings);
	}
	*/
#endif
	hi->cfg.cm.mode = HDMI_HDMI;
	arr = cea_timings;
	len = ARRAY_SIZE(cea_timings);
	
        if (hi->monspecs->modedb_len > 0) {
		modes = kzalloc(hi->monspecs->modedb_len * sizeof(*modes), GFP_KERNEL);
		num_modes = 0;
		if (!modes)
			return;
                for (i = 0; i < hi->monspecs->modedb_len; i++) {
                        cfg = hdmi_is_valid_mode(&hi->monspecs->modedb[i], hi, arr, len);
                        if (cfg >= 0) {
				if (i == 0) {
					hi->cfg = arr[cfg];
					prefered = 1;
				} else if ((prefered == 0) && ((arr[cfg].timings.x_res == 1920) &&
						 (arr[cfg].timings.y_res == 1080))) {
					hi->cfg = arr[cfg];
					prefered = 1;
				} else if ((prefered == 0) && ((arr[cfg].timings.x_res == 1280) &&
						 (arr[cfg].timings.y_res == 720))) {
					hi->cfg = arr[cfg];
					prefered = 1;
				}

				if ((prefered == 0) && !hi->cfg.timings.x_res)
					hi->cfg = arr[cfg];

				if ((prefered == 0) && (arr[cfg].timings.x_res > hi->cfg.timings.x_res))
					hi->cfg = arr[cfg];

				modes[num_modes] = hi->monspecs->modedb[i];

				pr_info("Adding mode %dx%d\n", modes[num_modes].xres, modes[num_modes].yres);
				num_modes++;
                                fb_add_videomode(&hi->monspecs->modedb[i],
                                        &hi->modes);
                        } else {
                                if (i == 0)
                                        /* if we've removed top/best mode */
					pr_info("We don't support the monitor's preferred mode for HDMI\n");
                        }
                }
		if (num_modes > 0)
			dss_configure_fb_for_hdmi(modes, num_modes);
		if (modes)
			kfree(modes);
        } else {
		timing = hdmi_get_timings(hi);

        	if (timing == NULL) {
                	/* HDMI code 4 corresponds to 640 * 480 VGA */
                	hi->cfg.cm.code = 4;
                	/* DVI mode 1 corresponds to HDMI 0 to DVI */
                	hi->cfg.cm.mode = HDMI_DVI;
                	hi->cfg = vesa_timings[0];
        	} else {
                	hi->cfg = *timing;
        	}
	}
}
		
static int hdmi_power_on(struct hdmi_info *hi)
{
	int ret;

	hdmi_get_config(hi);

	pr_info("Using config for %dx%d %s\n", hi->cfg.timings.x_res, hi->cfg.timings.y_res, hi->cfg.cm.code ? "CEA" :"VESA");

	ret = hdmi_pll_enable(hi);
	if (ret)
		return -EIO;

	ret = hdmi_phy_enable(hi);
	if (ret)
		return -EIO;

	hdmi_video_cfg(hi, 1);

	return 0;
}

static void delayed_disable(struct work_struct *work)
{
        if (late_disable_flag) {
		hdmi_ref_clock(0);
                late_disable_flag = 0;
        }
}

static void hdmi_hpd_work(struct work_struct *work)
{
        struct hdmi_info *hi =
               container_of(work, struct hdmi_info, work);
        int state = gpio_get_value(hi->gpio);
        if(state != hi->hpd_in) {
                if (atomic_cmpxchg(&hdmi_state, 1, 0) == 1) {
                        late_disable_flag = 1; /*wait for hdmi disabled*/
                        /*if hdmi_state change, report hpd*/
                        //uio_event_notify(&hi->uio_info);
                }
        } else {
                if (atomic_cmpxchg(&hdmi_state, 0, 1) == 0) {
			hdmi_ref_clock(1);
			hdmi_power_on(hi);
                        /*if hdmi_state change, report hpd*/
                        //uio_event_notify(&hi->uio_info);
                }
        }
        pr_debug("++++++++++++ %s state %x hdmi_state %d\n", __func__,
                state, atomic_read(&hdmi_state));
}

void work_launch(unsigned long data)
{
        struct hdmi_info *hi = (struct hdmi_info *)data;
        pr_debug("%s\n", __func__);
        schedule_work(&hi->work);
}

static irqreturn_t hdmi_hpd_handler(int irq, void *dev_id)
{
	struct hdmi_info *hi = dev_id;

	pr_debug("%s\n", __func__);

	if (timer_inited)
		mod_timer(&hi->jitter_timer, jiffies + HZ);

	/*Don't report hpd in top half, wait for jitter is gone.*/
        return IRQ_NONE;
}

static ssize_t hdmi_show_hpd(struct device *dev,
                struct device_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", atomic_read(&hdmi_state));
}

static DEVICE_ATTR(hpd, S_IRUGO , hdmi_show_hpd, NULL);

#ifdef CONFIG_OF
static const struct of_device_id pxa688_hdmi_of_match[] = {
        {
                .compatible = "mrvl,pxa688-hdmi",
        },
        {},
};
MODULE_DEVICE_TABLE(of, pxa688_hdmi_of_match);

static struct pxa688_hdmi_mach_info *pxa688_hdmi_dt_get_mi(struct device_node *np)
{
        struct pxa688_hdmi_mach_info *mi;
	struct device_node *child;

        mi = kzalloc(sizeof(*mi), GFP_KERNEL);
        if (!mi)
                return NULL;

	mi->hpd_gpio = of_get_gpio(np, 0);

	if (!gpio_is_valid(mi->hpd_gpio)) {
		pr_info("hdmi: gpio is invalid\n");
                return NULL;
	}

	child = of_parse_phandle(np, "ddc-i2c-bus", 0);
        if (!child) {
		pr_info("hdmi: failed to parse phandle\n");
                return NULL;
	}

	mi->ddc_port = of_find_i2c_adapter_by_node(child);
        if (!mi->ddc_port) {
		pr_info("hdmi: failed to find i2c adapter\n");
                return NULL;
	}

        return mi;
}
#else
static inline struct pxa688_hdmi_mach_info *pxa688_hdmi_dt_get_mi(struct device *dev)
{
        return NULL;
}
#endif

static int __init pxa688_hdmi_probe(struct platform_device *pdev)
{
	struct pxa688_hdmi_mach_info *mi;
	struct fb_monspecs *monspecs;
        struct hdmi_info *hi;
        int ret;

	mi = pxa688_hdmi_dt_get_mi(pdev->dev.of_node);
        if (mi)
                pdev->dev.platform_data = mi;
        else
                mi = pdev->dev.platform_data;

        if (mi == NULL) {
                dev_err(&pdev->dev, "no platform data defined\n");
                return -EINVAL;
        }
 
	hi = kzalloc(sizeof(struct hdmi_info), GFP_KERNEL);
        if (hi == NULL) {
                printk(KERN_ERR "hdmi_probe: out of memory\n");
                return -ENOMEM;
        }

        ret = gpio_request(mi->hpd_gpio, "hdmi-hpd");
        if (ret) {
                dev_err(&pdev->dev, "Can't get hdmi hpd gpio\n");
                goto failed_freemem;
        }

        ret = gpio_direction_input(mi->hpd_gpio);
        if (ret) {
                dev_err(&pdev->dev, "Failed to set hdmi hpd gpio direction\n");
                goto failed_freemem;
        }

        hi->irq = gpio_to_irq(mi->hpd_gpio);
        ret = request_irq(hi->irq, hdmi_hpd_handler,
                          IRQF_TRIGGER_FALLING | IRQF_TRIGGER_RISING, "hdmi-hpd", hi);

        if (ret)  {
                printk(KERN_WARNING "failed to request IRQ\n");
                goto failed_freemem;
        }
	hi->gpio = mi->hpd_gpio;

	hi->adapter = mi->ddc_port;
	monspecs = kzalloc(sizeof(struct fb_monspecs), GFP_KERNEL);
	if (!monspecs) {
		ret = -ENOMEM;
		goto failed_freemem;
	}
	hi->monspecs = monspecs;
	INIT_LIST_HEAD(&hi->modes);
	
	/* avoid cable hot plug/pull out jitter within 1s*/
	setup_timer(&hi->jitter_timer, work_launch, (unsigned long)hi);
	INIT_WORK(&hi->work, hdmi_hpd_work);
	timer_inited = 1;

	/* silicon issue on MMP: delayed 300ms to disable clk when cable pull out*/
        INIT_DELAYED_WORK(&hi->delay_disable, delayed_disable);

	hdmi_hpd_work(&hi->work);
        platform_set_drvdata(pdev, hi);

	ret = device_create_file(&pdev->dev, &dev_attr_hpd);
        if (ret < 0) {
                pr_err("device attr create fail: %d\n", ret);
                goto failed_freemem;
        }

        return 0;

failed_freemem:
	kfree(hi);

        return ret;
}

static int __devexit pxa688_hdmi_remove(struct platform_device *pdev)
{
	//struct hdmi_info *hi = platform_get_drvdata(pdev);

	return 0;
}

static struct platform_driver pxa688_hdmi_driver = {
	.remove         = pxa688_hdmi_remove,
        .driver = {
		.name           = "pxa688-hdmi",
		.owner          = THIS_MODULE,
		.of_match_table = pxa688_hdmi_of_match,
	},
};

int __init pxa688_hdmi_init_platform_driver(struct platform_device *pdev)
{
        pr_info("pxa688_hdmi_init_platform_driver\n");
        //return platform_driver_probe(&pxa688_hdmi_driver, pxa688_hdmi_probe);
        return pxa688_hdmi_probe(pdev);
}

static void __exit pxa688_hdmi_exit(void)
{
	platform_driver_unregister(&pxa688_hdmi_driver);
}

MODULE_AUTHOR("Jon Nettleton <jon@laptop.org>");
MODULE_LICENSE("GPL v2");
