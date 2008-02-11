/* Geode LX framebuffer driver
 *
 * Copyright (C) 2006-2007, Advanced Micro Devices,Inc.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 */

#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/fb.h>
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c

#include <asm/uaccess.h>
#include <asm/delay.h>
#include <asm/olpc.h>
=======
#include <linux/uaccess.h>
#include <linux/delay.h>
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c

#include "lxfb.h"

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
#define _GEODELX_
#include "geode_regs.h"

=======
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
/* TODO
 * Support panel scaling
 * Add acceleration
 * Add support for interlacing (TV out)
 * Support compression
 */

/* This is the complete list of PLL frequencies that we can set -
 * we will choose the closest match to the incoming clock.
 * freq is the frequency of the dotclock * 1000 (for example,
 * 24823 = 24.983 Mhz).
 * pllval is the corresponding PLL value
*/

static const struct {
  unsigned int pllval;
  unsigned int freq;
} pll_table[] = {
  { 0x000031AC, 24923 },
  { 0x0000215D, 25175 },
  { 0x00001087, 27000 },
  { 0x0000216C, 28322 },
  { 0x0000218D, 28560 },
  { 0x000010C9, 31200 },
  { 0x00003147, 31500 },
  { 0x000010A7, 33032 },
  { 0x00002159, 35112 },
  { 0x00004249, 35500 },
  { 0x00000057, 36000 },
  { 0x0000219A, 37889 },
  { 0x00002158, 39168 },
  { 0x00000045, 40000 },
  { 0x00000089, 43163 },
  { 0x000010E7, 44900 },
  { 0x00002136, 45720 },
  { 0x00003207, 49500 },
  { 0x00002187, 50000 },
  { 0x00004286, 56250 },
  { 0x000010E5, 60065 },
  { 0x00004214, 65000 },
  { 0x00001105, 68179 },
  { 0x000031E4, 74250 },
  { 0x00003183, 75000 },
  { 0x00004284, 78750 },
  { 0x00001104, 81600 },
  { 0x00006363, 94500 },
  { 0x00005303, 97520 },
  { 0x00002183, 100187 },
  { 0x00002122, 101420 },
  { 0x00001081, 108000 },
  { 0x00006201, 113310 },
  { 0x00000041, 119650 },
  { 0x000041A1, 129600 },
  { 0x00002182, 133500 },
  { 0x000041B1, 135000 },
  { 0x00000051, 144000 },
  { 0x000041E1, 148500 },
  { 0x000062D1, 157500 },
  { 0x000031A1, 162000 },
  { 0x00000061, 169203 },
  { 0x00004231, 172800 },
  { 0x00002151, 175500 },
  { 0x000052E1, 189000 },
  { 0x00000071, 192000 },
  { 0x00003201, 198000 },
  { 0x00004291, 202500 },
  { 0x00001101, 204750 },
  { 0x00007481, 218250 },
  { 0x00004170, 229500 },
  { 0x00006210, 234000 },
  { 0x00003140, 251182 },
  { 0x00006250, 261000 },
  { 0x000041C0, 278400 },
  { 0x00005220, 280640 },
  { 0x00000050, 288000 },
  { 0x000041E0, 297000 },
  { 0x00002130, 320207 }
};


static void lx_set_dotpll(u32 pllval)
{
	u32 dotpll_lo, dotpll_hi;
	int i;

	rdmsr(MSR_LX_GLCP_DOTPLL, dotpll_lo, dotpll_hi);

	if ((dotpll_lo & GLCP_DOTPLL_LOCK) && (dotpll_hi == pllval))
		return;

	dotpll_hi = pllval;
	dotpll_lo &= ~(GLCP_DOTPLL_BYPASS | GLCP_DOTPLL_HALFPIX);
	dotpll_lo |= GLCP_DOTPLL_RESET;

	wrmsr(MSR_LX_GLCP_DOTPLL, dotpll_lo, dotpll_hi);

	/* Wait 100us for the PLL to lock */

	udelay(100);

	/* Now, loop for the lock bit */

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	for(i = 0; i < 1000; i++) {
=======
	for (i = 0; i < 1000; i++) {
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		rdmsr(MSR_LX_GLCP_DOTPLL, dotpll_lo, dotpll_hi);
		if (dotpll_lo & GLCP_DOTPLL_LOCK)
			break;
	}

	/* Clear the reset bit */

	dotpll_lo &= ~GLCP_DOTPLL_RESET;
	wrmsr(MSR_LX_GLCP_DOTPLL, dotpll_lo, dotpll_hi);
}

/* Set the clock based on the frequency specified by the current mode */

static void lx_set_clock(struct fb_info *info)
{
	unsigned int diff, min, best = 0;
	unsigned int freq, i;

	freq = (unsigned int) (0x3b9aca00 / info->var.pixclock);

	min = abs(pll_table[0].freq - freq);

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	for(i = 0; i < ARRAY_SIZE(pll_table); i++) {
=======
	for (i = 0; i < ARRAY_SIZE(pll_table); i++) {
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		diff = abs(pll_table[i].freq - freq);
		if (diff < min) {
			min = diff;
			best = i;
		}
	}

	lx_set_dotpll(pll_table[best].pllval & 0x7FFF);
}

static void lx_graphics_disable(struct fb_info *info)
{
	struct lxfb_par *par = info->par;
	unsigned int val, gcfg;

	/* Note:  This assumes that the video is in a quitet state */

	writel(0, par->df_regs + DF_ALPHA_CONTROL_1);
	writel(0, par->df_regs + DF_ALPHA_CONTROL_1 + 32);
	writel(0, par->df_regs + DF_ALPHA_CONTROL_1 + 64);

	/* Turn off the VGA and video enable */
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	val = readl (par->dc_regs + DC_GENERAL_CFG) & ~(DC_GCFG_VGAE | DC_GCFG_VIDE);
=======
	val = readl (par->dc_regs + DC_GENERAL_CFG) &
		~(DC_GCFG_VGAE | DC_GCFG_VIDE);

>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	writel(val, par->dc_regs + DC_GENERAL_CFG);

	val = readl(par->df_regs + DF_VIDEO_CFG) & ~DF_VCFG_VID_EN;
	writel(val, par->df_regs + DF_VIDEO_CFG);

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	writel( DC_IRQ_MASK | DC_VSYNC_IRQ_MASK | DC_IRQ_STATUS | DC_VSYNC_IRQ_STATUS,
=======
	writel( DC_IRQ_MASK | DC_VSYNC_IRQ_MASK |
		DC_IRQ_STATUS | DC_VSYNC_IRQ_STATUS,
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		par->dc_regs + DC_IRQ);

	val = readl(par->dc_regs + DC_GENLCK_CTRL) & ~DC_GENLCK_ENABLE;
	writel(val, par->dc_regs + DC_GENLCK_CTRL);

	val = readl(par->dc_regs + DC_COLOR_KEY) & ~DC_CLR_KEY_ENABLE;
	writel(val & ~DC_CLR_KEY_ENABLE, par->dc_regs + DC_COLOR_KEY);

	/* We don't actually blank the panel, due to the long latency
	   involved with bringing it back */

	val = readl(par->df_regs + DF_MISC) | DF_MISC_DAC_PWRDN;
	writel(val, par->df_regs + DF_MISC);

	/* Turn off the display */

	val = readl(par->df_regs + DF_DISPLAY_CFG);
	writel(val & ~(DF_DCFG_CRT_EN | DF_DCFG_HSYNC_EN | DF_DCFG_VSYNC_EN |
		       DF_DCFG_DAC_BL_EN), par->df_regs + DF_DISPLAY_CFG);

	gcfg = readl(par->dc_regs + DC_GENERAL_CFG);
	gcfg &= ~(DC_GCFG_CMPE | DC_GCFG_DECE);
	writel(gcfg, par->dc_regs + DC_GENERAL_CFG);

	/* Turn off the TGEN */
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
        val = readl(par->dc_regs + DC_DISPLAY_CFG);
=======
	val = readl(par->dc_regs + DC_DISPLAY_CFG);
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	val &= ~DC_DCFG_TGEN;
	writel(val, par->dc_regs + DC_DISPLAY_CFG);

	/* Wait 1000 usecs to ensure that the TGEN is clear */
	udelay(1000);

	/* Turn off the FIFO loader */

	gcfg &= ~DC_GCFG_DFLE;
	writel(gcfg, par->dc_regs + DC_GENERAL_CFG);

	/* Lastly, wait for the GP to go idle */
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	while(((val = readl(par->gp_regs + GP_BLT_STATUS)) &
	       GP_BS_BLT_BUSY) || !(val & GP_BS_CB_EMPTY));
=======

	do {
		val = readl(par->gp_regs + GP_BLT_STATUS);
	} while ((val & GP_BS_BLT_BUSY) || !(val & GP_BS_CB_EMPTY));
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
}

static void lx_graphics_enable(struct fb_info *info)
{
	struct lxfb_par *par = info->par;
	u32 temp, config;

	/* Set the video request register */
	writel(0, par->df_regs + DF_VIDEO_REQUEST);

	/* Set up the polarities */

	config = readl(par->df_regs + DF_DISPLAY_CFG);

	config &= ~(DF_DCFG_CRT_SYNC_SKW_MASK | DF_DCFG_PWR_SEQ_DLY_MASK |
		  DF_DCFG_CRT_HSYNC_POL     | DF_DCFG_CRT_VSYNC_POL);

	config |= (DF_DCFG_CRT_SYNC_SKW_INIT | DF_DCFG_PWR_SEQ_DLY_INIT  |
		   DF_DCFG_GV_PAL_BYP);

	if (info->var.sync & FB_SYNC_HOR_HIGH_ACT)
		config |= DF_DCFG_CRT_HSYNC_POL;

	if (info->var.sync & FB_SYNC_VERT_HIGH_ACT)
		config |= DF_DCFG_CRT_VSYNC_POL;

	if (par->output & OUTPUT_PANEL) {
		u32 msrlo, msrhi;

		writel(DF_DEFAULT_TFT_PMTIM1,
		       par->df_regs + DF_PANEL_TIM1);
		writel(DF_DEFAULT_TFT_PMTIM2,
		       par->df_regs + DF_PANEL_TIM2);
		writel(DF_DEFAULT_TFT_DITHCTL,
		       par->df_regs + DF_DITHER_CONTROL);

		msrlo = DF_DEFAULT_TFT_PAD_SEL_LOW;
		msrhi = DF_DEFAULT_TFT_PAD_SEL_HIGH;

		wrmsr(MSR_LX_DF_PADSEL, msrlo, msrhi);
	}

	if (par->output & OUTPUT_CRT) {
		config |= DF_DCFG_CRT_EN   | DF_DCFG_HSYNC_EN |
			DF_DCFG_VSYNC_EN | DF_DCFG_DAC_BL_EN;
	}

	writel(config, par->df_regs + DF_DISPLAY_CFG);

	/* Turn the CRT dacs back on */

	if (par->output & OUTPUT_CRT) {
		temp = readl(par->df_regs + DF_MISC);
		temp &= ~(DF_MISC_DAC_PWRDN  | DF_MISC_A_PWRDN);
		writel(temp, par->df_regs + DF_MISC);
	}

	/* Turn the panel on (if it isn't already) */

	if (par->output & OUTPUT_PANEL) {
		temp = readl(par->df_regs + DF_FP_PM);

		if (!(temp & 0x09))
			writel(temp | DF_FP_PM_P, par->df_regs + DF_FP_PM);
	}

	temp = readl(par->df_regs + DF_MISC);
	temp = readl(par->df_regs + DF_DISPLAY_CFG);
}

unsigned int lx_framebuffer_size(void)
{
	unsigned int val;

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
#ifdef CONFIG_OLPC
	 if (machine_is_olpc() && !olpc_has_vsa()) {
		u32 hi,lo;
		rdmsr(MSR_LX_GLIU0_P2D_RO0, lo, hi);

		/* Top page number */
		val = ((hi & 0xff) << 12) | ((lo & 0xfff00000) >> 20);
		val -= (lo & 0x000fffff); /* Subtract bottom page number */
		val += 1;                 /* Adjust page count */
		return (val << 12);
	}
#endif

=======
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	/* The frame buffer size is reported by a VSM in VSA II */
	/* Virtual Register Class    = 0x02                     */
	/* VG_MEM_SIZE (1MB units)   = 0x00                     */

	outw(0xFC53, 0xAC1C);
	outw(0x0200, 0xAC1C);

	val = (unsigned int)(inw(0xAC1E)) & 0xFE;
	return (val << 20);
}

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
void lx_set_gamma(struct fb_info *info, unsigned int *gamma, int len)
{
	int i;
	struct lxfb_par *par = info->par;

	writel(0, par->df_regs + DF_PAR);

	/* Sequential writes to the data register will increment the
	   address automatically  */

	for(i = 0; i < len; i++)
		writel(gamma[i] & 0xFFFFFF, par->df_regs + DF_PDR);

	writel(readl(par->df_regs + DF_MISC) & ~DF_MISC_GAM_BYPASS,
	       par->df_regs + DF_MISC);
}

void lx_get_gamma(struct fb_info *info, unsigned int *gamma, int len)
{
	int i;
	struct lxfb_par *par = info->par;

	writel(0, par->df_regs + DF_PAR);

	for(i = 0; i < len;i++)
		gamma[i] = readl(par->df_regs + DF_PDR);
}

=======
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
void lx_set_mode(struct fb_info *info)
{
	struct lxfb_par *par = info->par;
	u64 msrval;

	unsigned int max, dv, val, size;

	unsigned int gcfg, dcfg;
	int hactive, hblankstart, hsyncstart, hsyncend, hblankend, htotal;
	int vactive, vblankstart, vsyncstart, vsyncend, vblankend, vtotal;

	/* Unlock the DC registers */
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	readl(par->dc_regs + DC_UNLOCK);
=======
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	writel(DC_UNLOCK_CODE, par->dc_regs + DC_UNLOCK);

	lx_graphics_disable(info);

	lx_set_clock(info);

	/* Set output mode */

	rdmsrl(MSR_LX_DF_GLCONFIG, msrval);
	msrval &= ~DF_CONFIG_OUTPUT_MASK;

	if (par->output & OUTPUT_PANEL) {
		msrval |= DF_OUTPUT_PANEL;

		if (par->output & OUTPUT_CRT)
			msrval |= DF_SIMULTANEOUS_CRT_AND_FP;
		else
			msrval &= ~DF_SIMULTANEOUS_CRT_AND_FP;
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	}
	else {
=======
	} else {
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		msrval |= DF_OUTPUT_CRT;
	}

	wrmsrl(MSR_LX_DF_GLCONFIG, msrval);

	/* Clear the various buffers */
	/* FIXME:  Adjust for panning here */

	writel(0, par->dc_regs + DC_FB_START);
	writel(0, par->dc_regs + DC_CB_START);
	writel(0, par->dc_regs + DC_CURSOR_START);

	/* FIXME: Add support for interlacing */
	/* FIXME: Add support for scaling */

	val = readl(par->dc_regs + DC_GENLCK_CTRL);
	val &= ~(DC_GC_ALPHA_FLICK_ENABLE |
		 DC_GC_FLICKER_FILTER_ENABLE | DC_GC_FLICKER_FILTER_MASK);

	/* Default scaling params */

	writel((0x4000 << 16) | 0x4000, par->dc_regs + DC_GFX_SCALE);
	writel(0, par->dc_regs + DC_IRQ_FILT_CTL);
	writel(val, par->dc_regs + DC_GENLCK_CTRL);

	/* FIXME:  Support compression */

	if (info->fix.line_length > 4096)
		dv = DC_DV_LINE_SIZE_8192;
	else if (info->fix.line_length > 2048)
		dv = DC_DV_LINE_SIZE_4096;
	else if (info->fix.line_length > 1024)
		dv = DC_DV_LINE_SIZE_2048;
	else
		dv = DC_DV_LINE_SIZE_1024;

	max = info->fix.line_length * info->var.yres;
	max = (max + 0x3FF) & 0xFFFFFC00;

	writel(max | DC_DV_TOP_ENABLE, par->dc_regs + DC_DV_TOP);

	val = readl(par->dc_regs + DC_DV_CTL) & ~DC_DV_LINE_SIZE_MASK;
	writel(val | dv, par->dc_regs + DC_DV_CTL);

	size = info->var.xres * (info->var.bits_per_pixel >> 3);

	writel(info->fix.line_length >> 3, par->dc_regs + DC_GRAPHICS_PITCH);
	writel((size + 7) >> 3, par->dc_regs + DC_LINE_SIZE);

	/* Set default watermark values */

	rdmsrl(MSR_LX_DC_SPARE, msrval);

	msrval &= ~(DC_SPARE_DISABLE_CFIFO_HGO | DC_SPARE_VFIFO_ARB_SELECT |
		    DC_SPARE_LOAD_WM_LPEN_MASK | DC_SPARE_WM_LPEN_OVRD |
		    DC_SPARE_DISABLE_INIT_VID_PRI | DC_SPARE_DISABLE_VFIFO_WM);
	msrval |= DC_SPARE_DISABLE_VFIFO_WM | DC_SPARE_DISABLE_INIT_VID_PRI;
	wrmsrl(MSR_LX_DC_SPARE, msrval);

	gcfg = DC_GCFG_DFLE;   /* Display fifo enable */
	gcfg |= 0xB600;         /* Set default priority */
	gcfg |= DC_GCFG_FDTY;  /* Set the frame dirty mode */

	dcfg  = DC_DCFG_VDEN;  /* Enable video data */
	dcfg |= DC_DCFG_GDEN;  /* Enable graphics */
	dcfg |= DC_DCFG_TGEN;  /* Turn on the timing generator */
	dcfg |= DC_DCFG_TRUP;  /* Update timings immediately */
	dcfg |= DC_DCFG_PALB;  /* Palette bypass in > 8 bpp modes */
	dcfg |= DC_DCFG_VISL;
	dcfg |= DC_DCFG_DCEN;  /* Always center the display */

	/* Set the current BPP mode */

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	switch(info->var.bits_per_pixel) {
=======
	switch (info->var.bits_per_pixel) {
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	case 8:
		dcfg |= DC_DCFG_DISP_MODE_8BPP;
		break;

	case 16:
		dcfg |= DC_DCFG_DISP_MODE_16BPP | DC_DCFG_16BPP;
		break;

	case 32:
	case 24:
		dcfg |= DC_DCFG_DISP_MODE_24BPP;
		break;
	}

	/* Now - set up the timings */

	hactive = info->var.xres;
	hblankstart = hactive;
	hsyncstart = hblankstart + info->var.right_margin;
	hsyncend =  hsyncstart + info->var.hsync_len;
	hblankend = hsyncend + info->var.left_margin;
	htotal = hblankend;

	vactive = info->var.yres;
	vblankstart = vactive;
	vsyncstart = vblankstart + info->var.lower_margin;
	vsyncend =  vsyncstart + info->var.vsync_len;
	vblankend = vsyncend + info->var.upper_margin;
	vtotal = vblankend;

	writel((hactive - 1) | ((htotal - 1) << 16),
	       par->dc_regs + DC_H_ACTIVE_TIMING);
	writel((hblankstart - 1) | ((hblankend - 1) << 16),
	       par->dc_regs + DC_H_BLANK_TIMING);
	writel((hsyncstart - 1) | ((hsyncend - 1) << 16),
	       par->dc_regs + DC_H_SYNC_TIMING);

	writel((vactive - 1) | ((vtotal - 1) << 16),
	       par->dc_regs + DC_V_ACTIVE_TIMING);

	writel((vblankstart - 1) | ((vblankend - 1) << 16),
	       par->dc_regs + DC_V_BLANK_TIMING);

	writel((vsyncstart - 1)  | ((vsyncend - 1) << 16),
	       par->dc_regs + DC_V_SYNC_TIMING);

	writel( (info->var.xres - 1) << 16 | (info->var.yres - 1),
		par->dc_regs + DC_FB_ACTIVE);

	/* And re-enable the graphics output */
	lx_graphics_enable(info);

	/* Write the two main configuration registers */
	writel(dcfg, par->dc_regs + DC_DISPLAY_CFG);
	writel(0, par->dc_regs + DC_ARB_CFG);
	writel(gcfg, par->dc_regs + DC_GENERAL_CFG);

	/* Lock the DC registers */
	writel(0, par->dc_regs + DC_UNLOCK);
}

void lx_set_palette_reg(struct fb_info *info, unsigned regno,
			unsigned red, unsigned green, unsigned blue)
{
	struct lxfb_par *par = info->par;
	int val;

	/* Hardware palette is in RGB 8-8-8 format. */

	val  = (red   << 8) & 0xff0000;
	val |= (green)      & 0x00ff00;
	val |= (blue  >> 8) & 0x0000ff;

	writel(regno, par->dc_regs + DC_PAL_ADDRESS);
	writel(val, par->dc_regs + DC_PAL_DATA);
}

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
static int lx_blank_mode = FB_BLANK_UNBLANK;

=======
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
int lx_blank_display(struct fb_info *info, int blank_mode)
{
	struct lxfb_par *par = info->par;
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	u32 dcfg, val;

	if (blank_mode == lx_blank_mode)
		return 0;

	writel(DC_UNLOCK_CODE, par->dc_regs + DC_UNLOCK);

	if (lx_blank_mode == FB_BLANK_POWERDOWN) {
		val = readl(par->df_regs + DF_FP_PM);
		writel(val | DF_FP_PM_P, par->df_regs + DF_FP_PM);
		val = readl(par->df_regs + DF_MISC) & ~DF_MISC_DAC_PWRDN;
		writel(val, par->df_regs + DF_MISC);

		val = readl(par->dc_regs + DC_GENERAL_CFG) | DC_GCFG_DFLE;
		writel(val, par->dc_regs + DC_GENERAL_CFG);

		val = readl(par->dc_regs + DC_DISPLAY_CFG) | DC_DCFG_TGEN;
		writel(val, par->dc_regs + DC_DISPLAY_CFG);
	}

	dcfg = readl(par->df_regs + DF_DISPLAY_CFG);
=======
	u32 dcfg, fp_pm;
	int blank, hsync, vsync;
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
=======
	/* CRT power saving modes. */
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	switch (blank_mode) {
	case FB_BLANK_UNBLANK:
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
		dcfg |= DF_DCFG_CRT_EN | DF_DCFG_HSYNC_EN | DF_DCFG_VSYNC_EN;
		dcfg |= DF_DCFG_DAC_BL_EN;
=======
		blank = 0; hsync = 1; vsync = 1;
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		break;
	case FB_BLANK_NORMAL:
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
		dcfg |= DF_DCFG_CRT_EN | DF_DCFG_HSYNC_EN | DF_DCFG_VSYNC_EN;
		dcfg |= DF_DCFG_DAC_BL_EN;
=======
		blank = 1; hsync = 1; vsync = 1;
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		break;
	case FB_BLANK_VSYNC_SUSPEND:
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
		dcfg |= DF_DCFG_CRT_EN | DF_DCFG_HSYNC_EN | DF_DCFG_DAC_BL_EN;
		dcfg &= ~DF_DCFG_VSYNC_EN;
=======
		blank = 1; hsync = 1; vsync = 0;
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		break;
	case FB_BLANK_HSYNC_SUSPEND:
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
		dcfg |= DF_DCFG_CRT_EN | DF_DCFG_VSYNC_EN | DF_DCFG_DAC_BL_EN;
		dcfg &= ~DF_DCFG_HSYNC_EN;
=======
		blank = 1; hsync = 0; vsync = 1;
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		break;
	case FB_BLANK_POWERDOWN:
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
		dcfg &= ~DF_DCFG_DAC_BL_EN;
		dcfg &= ~(DF_DCFG_CRT_EN | DF_DCFG_HSYNC_EN | DF_DCFG_VSYNC_EN);
=======
		blank = 1; hsync = 0; vsync = 0;
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		break;
	default:
<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
		writel(0, par->dc_regs + DC_UNLOCK);
=======
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
		return -EINVAL;
	}

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
=======
	dcfg = readl(par->df_regs + DF_DISPLAY_CFG);
	dcfg &= ~(DF_DCFG_DAC_BL_EN
		  | DF_DCFG_HSYNC_EN | DF_DCFG_VSYNC_EN);
	if (!blank)
		dcfg |= DF_DCFG_DAC_BL_EN;
	if (hsync)
		dcfg |= DF_DCFG_HSYNC_EN;
	if (vsync)
		dcfg |= DF_DCFG_VSYNC_EN;
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	writel(dcfg, par->df_regs + DF_DISPLAY_CFG);

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	/* Turn off the engine when we are in power down mode */
	if (blank_mode == FB_BLANK_POWERDOWN) {
		val = readl(par->df_regs + DF_MISC) | DF_MISC_DAC_PWRDN;
		writel(val, par->df_regs + DF_MISC);

		val = readl(par->dc_regs + DC_DISPLAY_CFG);
		val &= ~DC_DCFG_TGEN;
		writel(val, par->dc_regs + DC_DISPLAY_CFG);

		udelay(1000);

		val = readl(par->dc_regs + DC_GENERAL_CFG) & ~DC_GCFG_DFLE;
		writel(val, par->dc_regs + DC_GENERAL_CFG);

		val = readl(par->df_regs + DF_FP_PM);
		writel(val & ~DF_FP_PM_P, par->df_regs + DF_FP_PM);
	}

	writel(0, par->dc_regs + DC_UNLOCK);

	lx_blank_mode = blank_mode;
	return 0;
}

static struct geoderegs saved_regs;

static void lx_save_regs(struct fb_info *info, struct geoderegs *regs)
{
	struct lxfb_par *par = info->par;
	int i;
	u32 filt;

	/* Wait for the command buffer to empty */
	while(!(readl(par->gp_regs + 0x44) & (1 << 4)));

	/* Unlock the DC */
	writel(DC_UNLOCK_CODE, par->dc_regs + DC_UNLOCK);

	rdmsrl(MSR_LX_DF_PADSEL, regs->msr.padsel);
	rdmsrl(MSR_LX_GLCP_DOTPLL, regs->msr.dotpll);
	rdmsrl(MSR_LX_DF_GLCONFIG, regs->msr.dfglcfg);
	rdmsrl(MSR_LX_DC_SPARE, regs->msr.dcspare);

	writel(0x4758, par->dc_regs + 0x00);

	memcpy(regs->gp.b, par->gp_regs, GP_REG_SIZE);
	memcpy(regs->dc.b, par->dc_regs, DC_REG_SIZE);
	memcpy(regs->vp.b, par->df_regs, VP_REG_SIZE);
	memcpy(regs->fp.b, par->df_regs + VP_FP_START, FP_REG_SIZE);

	/* Save the palette */
	writel(0, par->dc_regs + 0x70);
=======
	/* Power on/off flat panel */
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	for(i = 0; i < DC_PAL_SIZE; i++)
		regs->pal[i] = readl(par->dc_regs + 0x74);

	/* save the filter coefficients */

	filt = readl(par->dc_regs + 0x94);
	filt |= DC_IRQFILT_H_FILT_SEL;

	for(i = 0; i < DC_HFILT_SIZE; i++) {
		writel((filt & 0xFFFFFF00) | i, par->dc_regs + 0x94);
		regs->hcoeff[i << 1] = readl(par->dc_regs + 0x98);
		regs->hcoeff[(i << 1) + 1] = readl(par->dc_regs + 0x9c);
	}

	filt &= ~DC_IRQFILT_H_FILT_SEL;

	for(i = 0; i < DC_VFILT_SIZE; i++) {
		writel((filt & 0xFFFFFF00) | i, par->dc_regs + 0x94);
		regs->vcoeff[i] = readl(par->dc_regs + 0x98);
	}

	/* Save the vg filter coefficients */
	for(i = 0; i < VP_COEFF_COUNT; i++)
		regs->vp_coeff[i] =
			readl(par->df_regs + 0x1000 + (i << 2));

	/* Save the VP gamma */

	writel(0, par->df_regs + 0x38);

	for(i = 0; i <= 0xFF; i++)
		regs->gamma[i] = readl(par->df_regs + 0x40);
}

static void lx_restore_dc(struct lxfb_par *par, struct geoderegs *regs)
{
	u32 filt;
	int i;

	/* Unlock the registers */
	writel(DC_UNLOCK_CODE, par->dc_regs + 0x00);

	/* Restore the framebuffer offset */
	writel(regs->dc.r.gliu0_mem_offset, par->dc_regs + 0x84);

	/* Blank the configuration registers while we restore */
	writel(0, par->dc_regs + 0x04);
	writel(0, par->dc_regs + 0x08);

	/* Restore the bulk of the registers */

	writel(regs->dc.r.arb, par->dc_regs + 0x0C);
	writel(regs->dc.r.fb_st_offset, par->dc_regs + 0x10);
	writel(regs->dc.r.cb_st_offset, par->dc_regs + 0x14);
	writel(regs->dc.r.curs_st_offset, par->dc_regs + 0x18);

	/* skip 0x1c */

	writel(regs->dc.r.vid_y_st_offset, par->dc_regs + 0x20);
	writel(regs->dc.r.vid_u_st_offset, par->dc_regs + 0x24);
	writel(regs->dc.r.vid_v_st_offset, par->dc_regs + 0x28);

	writel(regs->dc.r.dctop, par->dc_regs + 0x2c);
	writel(regs->dc.r.line_size, par->dc_regs + 0x30);
	writel(regs->dc.r.gfx_pitch, par->dc_regs + 0x34);
	writel(regs->dc.r.vid_yuv_pitch, par->dc_regs + 0x38);
	writel(regs->dc.r.h_active_timing, par->dc_regs + 0x40);
	writel(regs->dc.r.h_blank_timing, par->dc_regs + 0x44);
	writel(regs->dc.r.h_sync_timing, par->dc_regs + 0x48);
	writel(regs->dc.r.v_active_timing, par->dc_regs + 0x50);
	writel(regs->dc.r.v_blank_timing, par->dc_regs + 0x54);
	writel(regs->dc.r.v_sync_timing, par->dc_regs + 0x58);
	writel(regs->dc.r.fbactive, par->dc_regs + 0x5c);
	writel(regs->dc.r.dc_cursor_x, par->dc_regs + 0x60);
	writel(regs->dc.r.dc_cursor_y, par->dc_regs + 0x64);

	/* skip 0x68, 0x6c, 0x70, 0x74, 0x78, 0x7c */

	writel(regs->dc.r.dc_vid_ds_delta, par->dc_regs + 0x80);

	/* 0x84 was written above */

	writel(regs->dc.r.dv_ctl | 0x01, par->dc_regs + 0x88);
	writel(regs->dc.r.gfx_scale, par->dc_regs + 0x90);
	writel(regs->dc.r.irq_filt_ctl, par->dc_regs + 0x94);

	/* skip 0x98, 0x9c */

	writel(regs->dc.r.vbi_event_ctl, par->dc_regs + 0xA0);
	writel(regs->dc.r.vbi_odd_ctl, par->dc_regs + 0xA4);
	writel(regs->dc.r.vbi_hor, par->dc_regs + 0xA8);
	writel(regs->dc.r.vbi_ln_odd, par->dc_regs + 0xAC);
	writel(regs->dc.r.vbi_ln_event, par->dc_regs + 0xB0);
	writel(regs->dc.r.vbi_pitch, par->dc_regs + 0xB4);
	writel(regs->dc.r.clr_key, par->dc_regs + 0xB8);
	writel(regs->dc.r.clr_key_mask, par->dc_regs + 0xBC);
	writel(regs->dc.r.clr_key_x, par->dc_regs + 0xC0);
	writel(regs->dc.r.clr_key_y, par->dc_regs + 0xC4);
	writel(regs->dc.r.irq, par->dc_regs + 0xC8);
	writel(regs->dc.r.genlk_ctrl, par->dc_regs + 0xD4);
	writel(regs->dc.r.vid_even_y_st_offset, par->dc_regs + 0xD8);
	writel(regs->dc.r.vid_even_u_st_offset, par->dc_regs + 0xDC);
	writel(regs->dc.r.vid_even_v_st_offset, par->dc_regs + 0xE0);
	writel(regs->dc.r.v_active_even_timing, par->dc_regs + 0xE4);
	writel(regs->dc.r.v_blank_even_timing, par->dc_regs + 0xE8);
	writel(regs->dc.r.v_sync_even_timing, par->dc_regs + 0xEC);

	/* Restore the palette */
	writel(0, par->dc_regs + 0x70);

	for(i = 0; i < DC_PAL_SIZE; i++)
		writel(regs->pal[i], par->dc_regs + 0x74);

	/* Restore the horizontal filter coefficients */
	filt = readl(par->dc_regs + 0x94);
	filt |= DC_IRQFILT_H_FILT_SEL;

	for(i = 0; i < DC_HFILT_SIZE; i++) {
		writel(((filt & 0xFFFFFF00) | i), par->dc_regs + 0x94);
		writel(regs->hcoeff[i << 1], par->dc_regs + 0x98);
		writel(regs->hcoeff[(i << 1) + 1], par->dc_regs + 0x9c);
	}

	filt &= ~DC_IRQFILT_H_FILT_SEL;

	for(i = 0; i < DC_VFILT_SIZE; i++) {
		writel(((filt & 0xFFFFFF00) | i), par->dc_regs + 0x94);
		writel(regs->vcoeff[i], par->dc_regs + 0x98);
	}

	/* Turn on the dotpll */
	lx_set_dotpll((u32) (regs->msr.dotpll >> 32));

	/* Restore MSRs */
	wrmsrl(MSR_LX_DC_SPARE, regs->msr.dcspare);

	/* Restore the configuration registers */

	writel(regs->dc.r.dcfg, par->dc_regs + 0x08);
	writel(regs->dc.r.gcfg, par->dc_regs + 0x04);

	/* Lock the DC again */
	writel(0, par->dc_regs + 0x00);
}

static void lx_restore_vp(struct lxfb_par *par, struct geoderegs *regs)
{
	u32 val;
	int i;

	/* Restore MSRs */

	wrmsrl(MSR_LX_DF_GLCONFIG, regs->msr.dfglcfg);
	wrmsrl(MSR_LX_DF_PADSEL, regs->msr.padsel);

	/* Restore the registers */

	writel((u32) regs->vp.r.vx, par->df_regs + 0x10);
	writel((u32) regs->vp.r.vy, par->df_regs + 0x18);
	writel((u32) regs->vp.r.vs, par->df_regs + 0x20);
	writel((u32) regs->vp.r.vck, par->df_regs + 0x28);
	writel((u32) regs->vp.r.vcm, par->df_regs + 0x30);
	/* skip 0x38 and 0x40 */
	writel((u32) regs->vp.r.slr, par->df_regs + 0x48);
	writel((u32) regs->vp.r.misc, par->df_regs + 0x50);
	/* skip 0x58 */
	writel((u32) regs->vp.r.vys, par->df_regs + 0x60);
	writel((u32) regs->vp.r.vxs, par->df_regs + 0x68);
	writel((u32) regs->vp.r.vde, par->df_regs + 0x98);
	writel((u32) regs->vp.r.cck, par->df_regs + 0xA0);
	writel((u32) regs->vp.r.ccm, par->df_regs + 0xA8);
	writel((u32) regs->vp.r.cc1, par->df_regs + 0xB0);
	writel((u32) regs->vp.r.cc2, par->df_regs + 0xB8);
	writel((u32) regs->vp.r.a1x, par->df_regs + 0xC0);
	writel((u32) regs->vp.r.a1y, par->df_regs + 0xC8);
	writel((u32) regs->vp.r.a1c, par->df_regs + 0xD0);
	writel((u32) regs->vp.r.a1t, par->df_regs + 0xD8);
	writel((u32) regs->vp.r.a2x, par->df_regs + 0xE0);
	writel((u32) regs->vp.r.a2y, par->df_regs + 0xE8);
	writel((u32) regs->vp.r.a2c, par->df_regs + 0xF0);
	writel((u32) regs->vp.r.a2t, par->df_regs + 0xF8);
	writel((u32) regs->vp.r.a3x, par->df_regs + 0x100);
	writel((u32) regs->vp.r.a3y, par->df_regs + 0x108);
	writel((u32) regs->vp.r.a3c, par->df_regs + 0x110);
	writel((u32) regs->vp.r.a3t, par->df_regs + 0x118);
	writel((u32) regs->vp.r.vrr, par->df_regs + 0x120);
	writel((u32) regs->vp.r.vye, par->df_regs + 0x138);
	writel((u32) regs->vp.r.a1ye, par->df_regs + 0x140);
	writel((u32) regs->vp.r.a2ye, par->df_regs + 0x148);
	writel((u32) regs->vp.r.a3ye, par->df_regs + 0x150);

	/* Panel */

	writel((u32) regs->fp.r.pt1, par->df_regs + 0x400);
	writel((u32) regs->fp.r.pt2, par->df_regs + 0x408);
	writel((u32) regs->fp.r.dfc, par->df_regs + 0x418);

	/* Restore panel power */

	val = readl(par->df_regs + 0x410);

	if (regs->fp.r.pm & (1 << 24)) {
		if (!(val & 0x09))
                       writel(regs->fp.r.pm, par->df_regs + 0x410);
	}
	else {
		if (!(val & 0x05))
			writel(regs->fp.r.pm, par->df_regs + 0x410);
=======
	if (par->output & OUTPUT_PANEL) {
		fp_pm = readl(par->df_regs + DF_FP_PM);
		if (blank_mode == FB_BLANK_POWERDOWN)
			fp_pm &= ~DF_FP_PM_P;
		else
			fp_pm |= DF_FP_PM_P;
		writel(fp_pm, par->df_regs + DF_FP_PM);
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	}

<<<<<<< HEAD:drivers/video/geode/lxfb_ops.c
	/* Restore the vp palette */

	writel(0, par->df_regs + 0x38);

	for(i = 0; i <= 0xFF; i++)
		writel((u32) regs->gamma[i], par->df_regs + 0x40);

	/* Restore filter coefficients */

	for(i = 0; i < VP_COEFF_COUNT; i++)
		writel(regs->vp_coeff[i],
		       par->df_regs + 0x1000 + (i << 2));

	/* Restore the configuration registers */

	writel((u32) regs->vp.r.dcfg, par->df_regs + 0x08);
	writel((u32) regs->vp.r.vcfg, par->df_regs + 0x00);
}

static void lx_restore_gp(struct lxfb_par *par, struct geoderegs *regs)
{
	writel(regs->gp.r.dst_offset, par->gp_regs + 0x00);
	writel(regs->gp.r.src_offset, par->gp_regs + 0x04);
	writel(regs->gp.r.stride, par->gp_regs + 0x08);
	writel(regs->gp.r.wid_height, par->gp_regs + 0x0C);
	writel(regs->gp.r.src_color_fg, par->gp_regs + 0x10);
	writel(regs->gp.r.src_color_bg, par->gp_regs + 0x14);
	writel(regs->gp.r.pat_color_0, par->gp_regs + 0x18);
	writel(regs->gp.r.pat_color_1, par->gp_regs + 0x1C);
	writel(regs->gp.r.pat_color_2, par->gp_regs + 0x20);
	writel(regs->gp.r.pat_color_3, par->gp_regs + 0x24);
	writel(regs->gp.r.pat_color_4, par->gp_regs + 0x28);
	writel(regs->gp.r.pat_color_5, par->gp_regs + 0x2C);
	writel(regs->gp.r.pat_data_0, par->gp_regs + 0x30);
	writel(regs->gp.r.pat_data_1, par->gp_regs + 0x34);

	/* Writing to these registers would cause a blt to happen */
	/* 0x38, 0x3c, 0x40 */

	/* Status register (0x44) is read only */

	writel(regs->gp.r.hst_src, par->gp_regs + 0x48);
	writel(regs->gp.r.base_offset, par->gp_regs + 0x4c);
	writel(regs->gp.r.cmd_top, par->gp_regs + 0x50);
	writel(regs->gp.r.cmd_bot, par->gp_regs + 0x54);
	writel(regs->gp.r.cmd_read, par->gp_regs + 0x58);
	writel(regs->gp.r.cmd_write, par->gp_regs + 0x5C);
	writel(regs->gp.r.ch3_offset, par->gp_regs + 0x60);
	writel(regs->gp.r.ch3_mode_str, par->gp_regs + 0x64);
	writel(regs->gp.r.ch3_width, par->gp_regs + 0x6C);
	writel(regs->gp.r.ch3_hsrc, par->gp_regs + 0x70);

	writel(regs->gp.r.int_cntrl, par->gp_regs + 0x70);
}

static void lx_restore_regs(struct fb_info *info, struct geoderegs *regs)
{
	struct lxfb_par *par = info->par;

	lx_restore_gp(par, regs);
	lx_restore_vp(par, regs);
	lx_restore_dc(par, regs);
}

static int lx_power_on = 1;

int lx_shutdown(struct fb_info *info)
{
	if (lx_power_on == 0)
		return 0;

	lx_save_regs(info, &saved_regs);
	lx_graphics_disable(info);

	lx_power_on = 0;
	return 0;
}

int lx_powerup(struct fb_info *info)
{
	if (lx_power_on == 1)
		return 0;

	lx_restore_regs(info, &saved_regs);

	lx_power_on = 1;
=======
>>>>>>> 0eccf60bfa9190d1588b2bf07d23d7b9b3a19d9e:drivers/video/geode/lxfb_ops.c
	return 0;
}
