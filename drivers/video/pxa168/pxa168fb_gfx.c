/*
 * linux/drivers/video/pxa168fb.c -- Marvell PXA168 LCD Controller
 *
 *  Copyright (C) 2008 Marvell International Ltd.
 *  All rights reserved.
 *
 *  2009-02-16  adapted from original version for PXA168
 *		Green Wan <gwan@marvell.com>
 *              Jun Nie <njun@marvell.com>
 *		Kevin Liu <kliu5@marvell.com>
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of this archive for
 * more details.
 */
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/console.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/cpufreq.h>
#include <linux/dma-mapping.h>
#include <linux/err.h>
#include <linux/fb.h>
#include <linux/uaccess.h>
#include <linux/proc_fs.h>
#include <linux/platform_device.h>
#include <linux/gcd.h>
#include <asm/cacheflush.h>

#include <mach/gpio.h>
#include "pxa168fb.h"
#include "pxa168_common.h"
#include "pxa168_dss.h"

#define DEFAULT_REFRESH         60      /* Hz */
int fb_share = 1;

static unsigned int max_fb_size = 0;
static unsigned int fb_size_from_cmd = 0;
struct fbi_info gfx_info;

static int pxa168fb_power(struct pxa168fb_info *fbi,
		struct pxa168fb_mach_info *mi, int on)
{
	int ret = 0;
	pr_debug("fbi->active %d on %d\n", fbi->active, on);
	if ((mi->spi_ctrl != -1) && (mi->spi_ctrl & CFG_SPI_ENA_MASK))
		dss_writel(mi->spi_ctrl, LCD_SPU_SPI_CTRL);

	if ((mi->pxa168fb_lcd_power) && \
		((fbi->active && !on) || (!fbi->active && on)))
		ret = mi->pxa168fb_lcd_power(fbi, mi->spi_gpio_cs,
					mi->spi_gpio_reset, on);

	if ((mi->spi_ctrl != -1) && (mi->spi_ctrl & CFG_SPI_ENA_MASK))
		dss_writel(mi->spi_ctrl & ~CFG_SPI_ENA_MASK,
			LCD_SPU_SPI_CTRL);
	return ret;
}

static void set_mode(struct pxa168fb_info *fbi, struct fb_var_screeninfo *var,
		     const struct fb_videomode *mode, int pix_fmt, int ystretch)
{
	dev_dbg(fbi->fb_info->dev, "Enter %s mode %dx%d\n", __func__, mode->xres, mode->yres);
	set_pix_fmt(var, pix_fmt);

	var->xres = mode->xres;
	var->yres = mode->yres;
	var->xres_virtual = max(var->xres, var->xres_virtual);
	if (ystretch && !fb_share)
		var->yres_virtual = var->yres * 2;
	else
		var->yres_virtual = max(var->yres, var->yres_virtual);
	var->grayscale = 0;
	var->accel_flags = FB_ACCEL_NONE;
	var->pixclock = mode->pixclock;
	var->left_margin = mode->left_margin;
	var->right_margin = mode->right_margin;
	var->upper_margin = mode->upper_margin;
	var->lower_margin = mode->lower_margin;
	var->hsync_len = mode->hsync_len;
	var->vsync_len = mode->vsync_len;
	var->sync = mode->sync;
	var->vmode = FB_VMODE_NONINTERLACED;
	var->rotate = FB_ROTATE_UR;
}

/*
 * The hardware clock divider has an integer and a fractional
 * stage:
 *
 *	clk2 = clk_in / integer_divider
 *	clk_out = clk2 * (1 - (fractional_divider >> 12))
 *
 * Calculate integer and fractional divider for given clk_in
 * and clk_out.
 */
static void set_clock_divider(struct pxa168fb_info *fbi)
{
	struct pxa168fb_mach_info *mi = fbi->dev->platform_data;
	struct fb_var_screeninfo *var = &fbi->fb_info->var;
	struct dsi_info *di = (struct dsi_info *)mi->phy_info;
	u32 divider_int, needed_pixclk, val, x = 0;
	u64 div_result;

	/* check whether divider is fixed by platform */
	if (mi->sclk_div) {
		val = mi->sclk_div;
		/*for 480i and 576i, pixel clock should be half of
		 * the spec value because of pixel repetition */
		if ((var->yres == 480 || var->yres == 576) &&
			(var->vmode == FB_VMODE_INTERLACED)) {
			val &= ~0xf;
			val |= (mi->sclk_div & 0xf) << 1;
		}

		/* for lcd controller */
		lcd_clk_set(fbi->id, clk_sclk, 0xfffff0ff, val & (~0xf00));

		/* FIXME: for dsi/lvds clock */
		if (mi->phy_type & (DSI | DSI2DPI)) {
			if (di->id == 1)
				lcd_clk_set(0, clk_sclk, 0xf00, val & 0xf00);
			else if (di->id == 2) {
				/* LCD_TCLK_DIV 0x9c: (11:8) for DSI2 */
				lcd_clk_set(1, clk_sclk, 0xf00, val & 0xf00);
				/* LCD_PN2_SCLK_DIV 0x1ec: (31:28) (7:0) for DSI2 */
				lcd_clk_set(2, clk_sclk, 0xfffff0ff, val & (~0xf00));
			}
		} else if (mi->phy_type & LVDS) {
			/* for lcd controller, select LVDS clk as clk source */
			lcd_clk_set(fbi->id, clk_sclk, 0xffffffff, 0x1001);
			lcd_clk_set(fbi->id, clk_lvds_wr, 0xffffffff, val);
		}

		if (!var->pixclock) {
			divider_int = mi->sclk_div & CLK_INT_DIV_MASK;
			if (!divider_int)
				divider_int = 1;

			if (!dss_clk_get_rate()) {
				pr_err("%s: fbi->clk get rate null\n",
						__func__);
				return;
			}

			x = dss_clk_get_rate() / divider_int / 1000;
			var->pixclock = 1000000000 / x;
			pr_debug("%s pixclock %d x %d divider_int %d\n",
				__func__, var->pixclock, x, divider_int);
		}
		x = var->xres + var->left_margin + var->hsync_len +
			var->right_margin;
		fbi->frm_usec = var->pixclock * (var->yres + var->upper_margin
			+ var->vsync_len + var->lower_margin) / 1000 * x / 1000;
		return;
	}

	/* Notice: The field pixclock is used by linux fb
	 * is in pixel second. E.g. struct fb_videomode &
	 * struct fb_var_screeninfo
	 */

	/* Check input values */
	dev_dbg(fbi->fb_info->dev, "Enter %s\n", __func__);
	if (!var->pixclock) {
		pr_err("Input refresh or pixclock is wrong.\n");
		return;
	}

	/* Using PLL/AXI clock. */
	x = 0x40000000;

	/* Calc divider according to refresh rate */
	div_result = 1000000000000ll;
	do_div(div_result, var->pixclock);
	needed_pixclk = (u32)div_result;

	divider_int = dss_clk_get_rate() / needed_pixclk;

	/* check whether divisor is too small. */
	if (divider_int < 2) {
		pr_warning("Warning: clock source is too slow."
				 "Try smaller resolution\n");
		divider_int = 2;
	}

	/* Set setting to reg */
	x |= divider_int;
	if (fbi->id != 1)
		lcd_clk_set(fbi->id, clk_sclk, CLK_INT_DIV_MASK, x);
}

static void set_dumb_panel_control(struct fb_info *info)
{
	struct pxa168fb_info *fbi = info->par;
	struct pxa168fb_mach_info *mi = fbi->dev->platform_data;
	u32 x;

	dev_dbg(info->dev, "Enter %s\n", __func__);

	/* Preserve enable flag */
	x = dss_readl(intf_ctrl(fbi->id)) & 0x00000001;
	x |= (fbi->is_blanked ? 0x7 : mi->dumb_mode) << 28;
	if (fbi->id == 1) {
		/* enable AXI urgent flag and vblank(for 3d formater) */
		x |= (0xff << 16) | TV_VBLNK_VALID_EN;
	} else {
		x |= mi->gpio_output_data << 20;
		x |= mi->gpio_output_mask << 12;
	}
	x |= mi->panel_rgb_reverse_lanes ? 0x00000080 : 0;
	x |= mi->invert_composite_blank ? 0x00000040 : 0;
	x |= (info->var.sync & FB_SYNC_COMP_HIGH_ACT) ? 0x00000020 : 0;
	x |= mi->invert_pix_val_ena ? 0x00000010 : 0;
	x |= (info->var.sync & FB_SYNC_VERT_HIGH_ACT) ? 0 : 0x00000008;
	x |= (info->var.sync & FB_SYNC_HOR_HIGH_ACT) ? 0 : 0x00000004;
	x |= mi->invert_pixclock ? 0x00000002 : 0;
	x |= 0x1;
	dss_writel(x, intf_ctrl(fbi->id));	/* FIXME */
}

static void set_tv_interlace(void)
{
	struct pxa168fb_info *fbi = gfx_info.fbi[1];
	struct fb_info *info = fbi->fb_info;
	struct fb_var_screeninfo *v = &info->var;
	struct lcd_regs *regs = get_regs(fbi->id);
	int x, y, yres, interlaced = 0, vsync_ctrl;
	static int vdma_enabled, vdma_layer;
	struct pxa168fb_vdma_info *lcd_vdma = 0;

	dev_dbg(info->dev, "Enter %s\n", __func__);

	if (v->vmode & FB_VMODE_INTERLACED) {
		/* enable interlaced mode */
		interlaced = CFG_TV_INTERLACE_EN | CFG_TV_NIB;

		x = v->xres + v->right_margin + v->hsync_len + v->left_margin;

		/* interlaced mode, recalculate vertical pixels */
		yres = v->yres >> 1;
		y = yres + v->lower_margin + v->vsync_len + v->upper_margin;

		/* even field */
		dss_writel(((y + 1) << 16) | yres,
			LCD_TV_V_H_TOTAL_FLD);
		dss_writel(((v->upper_margin) << 16) | (v->lower_margin),
			LCD_TV_V_PORCH_FLD);
		vsync_ctrl = (x >> 1) - v->left_margin - v->hsync_len;
		dss_writel(vsync_ctrl << 16 | vsync_ctrl,
			LCD_TV_SEPXLCNT_FLD);

		/* odd field */
		writel((yres << 16) | v->xres, &regs->screen_active);
		writel((y << 16) | x, &regs->screen_size);
	}
	dma_ctrl_set(fbi->id, 1, CFG_TV_INTERLACE_EN | CFG_TV_NIB, interlaced);

	lcd_vdma = request_vdma(fbi->id, 0);
	if (!lcd_vdma) {
		lcd_vdma = request_vdma(fbi->id, 1);
		if (!lcd_vdma)
			return;
	}
	if (v->vmode & FB_VMODE_INTERLACED) {
		/* interlaced mode, TV path VDMA should be disabled */
		if (lcd_vdma->enable) {
			vdma_enabled = 1;
			vdma_layer = lcd_vdma->vid;
			pxa688_vdma_en(lcd_vdma, 0, lcd_vdma->vid);
		}
	} else if (vdma_enabled) {
		/* vdma recovery */
		vdma_enabled = 0;
		pxa688_vdma_en(lcd_vdma, 1, vdma_layer);
	}
}

static void set_dumb_screen_dimensions(struct pxa168fb_info *fbi)
{
	/* FIXME - in hotplug circumstances the mach_info is returning
	 * an incorrect pointer.  Due to time constraints just use
	 * the orignal we have stored
	 */
	//struct pxa168fb_mach_info *mi = fbi->dev->platform_data;
	struct pxa168fb_mach_info *mi = mach_info.mi[fbi->id];
	struct fb_var_screeninfo *var = &fbi->fb_info->var;
	struct lcd_regs *regs = get_regs(fbi->id);
	struct dsi_info *di = (struct dsi_info *)mi->phy_info;
	int x, y, h_porch, vec = 10, vsync_ctrl;

	dev_dbg(fbi->dev, "Enter %s fb %d regs->screen_active 0x%p\n",
			__func__, fbi->id, &regs->screen_active);

	/* resolution, active */
	writel((var->yres << 16) | var->xres, &regs->screen_active);

	if ((mi->phy_type & (DSI2DPI | DSI))) {
		vec = ((di->lanes <= 2) ? 1 : 2) * 10 * di->bpp / 8 / di->lanes;

		h_porch = (var->xres + var->right_margin) * vec / 10 - var->xres;
		h_porch = (var->left_margin * vec / 10) << 16 | h_porch;
		vsync_ctrl = 0x01330133;
		if (di->master_mode)
			dss_writel(timing_master_config(fbi->id,
				di->id - 1, di->id - 1),
				TIMING_MASTER_CONTROL);
	} else {
		h_porch = (var->left_margin) << 16 | var->right_margin;

		if ((fbi->id == 0) || (fbi->id == 2))
			vsync_ctrl = ((var->width + var->left_margin) << 16)
				| (var->width + var->left_margin);
		else
			vsync_ctrl = ((var->xres + var->right_margin) << 16)
				| (var->xres + var->right_margin);
	}

	/* h porch, left/right margin */
	writel(h_porch, &regs->screen_h_porch);

	/* v porch, upper/lower margin */
	writel((var->upper_margin << 16) | var->lower_margin,
			&regs->screen_v_porch);

	x = var->xres + var->right_margin + var->hsync_len + var->left_margin;
	x = x * vec / 10;
	y = var->yres + var->lower_margin + var->vsync_len + var->upper_margin;
	/* screen total size */
	writel((y << 16) | x, &regs->screen_size);

	/* vsync ctrl */
	writel(vsync_ctrl, &regs->vsync_ctrl);	/* FIXME */

}

static void pxa168fb_clear_framebuffer(struct fb_info *info)
{
	struct pxa168fb_info *fbi = info->par;

	memset(fbi->fb_start, 0, fbi->fb_size);
}

static int pxa168fb_set_par(struct fb_info *info)
{
	struct pxa168fb_info *fbi = info->par;
	struct fb_var_screeninfo *var = &info->var;
	struct regshadow *shadowreg = &fbi->shadowreg;
	int pix_fmt;
	u32 flags;

	dev_dbg(info->dev, "Enter %s, graphics layer\n", __func__);

	/* Determine which pixel format we're going to use */
	pix_fmt = determine_best_pix_fmt(var, fbi);
	if (pix_fmt < 0)
		return pix_fmt;
	fbi->pix_fmt = pix_fmt;
	set_pix_fmt(var, pix_fmt);

	if (!var->xres_virtual)
		var->xres_virtual = var->xres;
	if (!var->yres_virtual)
		var->yres_virtual = var->yres * 2;
	var->grayscale = 0;
	var->accel_flags = FB_ACCEL_NONE;
	var->rotate = FB_ROTATE_UR;

	/* Set additional mode info */
	if (fbi->pix_fmt == PIX_FMT_PSEUDOCOLOR)
		info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
	else
		info->fix.visual = FB_VISUAL_TRUECOLOR;

	info->fix.line_length = var->xres_virtual * var->bits_per_pixel / 8;

        /* This probably needs to be refined. For now we want
         * to be able to pan either a fully rotated resolution
         * or a another full screen.  To do this we set the 
         * ypanstep to gcd of x and y of resolution
         */
        info->fix.ypanstep = gcd(var->yres, var->xres);

	/* when lcd is suspend, read or write lcd controller's
	* register is not effective, so just return*/
	if (!dss_active()) {
		printk(KERN_DEBUG"LCD is not active, don't touch hardware\n");
		return 0;
	}

	set_dumb_screen_dimensions(fbi);

	/* Calculate clock divisor. */
	set_clock_divider(fbi);

	/* Configure dumb panel ctrl regs & timings */
	set_dumb_panel_control(info);

	if (gfx_info.fbi[1] && (fbi->id == 1)) {
		set_tv_interlace();
	}

	flags = UPDATE_ADDR | UPDATE_MODE | UPDATE_VIEW;
	pxa168fb_set_var(info, shadowreg, flags);

	if (!NEED_VSYNC(fbi))
		pxa168fb_set_regs(fbi, shadowreg);

	return 0;
}

static unsigned int chan_to_field(unsigned int chan, struct fb_bitfield *bf)
{
	return ((chan & 0xffff) >> (16 - bf->length)) << bf->offset;
}

static u32 to_rgb(u16 red, u16 green, u16 blue)
{
	red >>= 8; green >>= 8; blue >>= 8;

	return (red << 16) | (green << 8) | blue;
}

static int
pxa168fb_setcolreg(unsigned int regno, unsigned int red, unsigned int green,
		 unsigned int blue, unsigned int trans, struct fb_info *info)
{
	struct pxa168fb_info *fbi = info->par;
	u32 val;

	if (info->var.grayscale)
		red = green = blue = (19595 * red + 38470 * green +
					7471 * blue) >> 16;

	if (info->fix.visual == FB_VISUAL_TRUECOLOR && regno < 16) {
		val =  chan_to_field(red,   &info->var.red);
		val |= chan_to_field(green, &info->var.green);
		val |= chan_to_field(blue , &info->var.blue);
		fbi->pseudo_palette[regno] = val;
	}

	if (info->fix.visual == FB_VISUAL_PSEUDOCOLOR && regno < 256) {
		val = to_rgb(red, green, blue);
		dss_writel(val, LCD_SPU_SRAM_WRDAT);
		dss_writel(0x8300 | regno, LCD_SPU_SRAM_CTRL);
	}

	return 0;
}

static void pxa168fb_cursor(struct pxa168fb_info *fbi, int store)
{
	int i;

	if (store) {
		for (i=0; i < 256; i++) {
			dss_writel((0x0 << 14) | (0xc << 8 ) | i, LCD_SPU_SRAM_CTRL);
			fbi->cursor_image[i] = *((u32*)dss_reg(LCD_SPU_HWC_RDDAT));
		}
		fbi->cursor_status = *((u32*)dss_reg(LCD_SPU_DMA_CTRL0));
	} else {
	        dss_writel((0x1 << 15) | (0x0 << 7), LCD_SPU_SRAM_PARA1);

		for (i=0; i < 256; i++) {
			dss_writel(fbi->cursor_image[i], LCD_SPU_SRAM_WRDAT);
			dss_writel((0x2 << 14) | (0xc << 8 ) | i, LCD_SPU_SRAM_CTRL);
		}

		if (fbi->cursor_status & CFG_HWC_ENA_MASK) {
			gfx_info.fbi[0]->cursor_status &= ~CFG_HWC_ENA_MASK;
			dss_writel(fbi->cursor_status |= (CFG_HWC_ENA(0x1) & 0x07000000),
                        LCD_SPU_DMA_CTRL0);
        	}

        }
}

static int pxa168fb_active(struct pxa168fb_info *fbi, int active)
{
	struct pxa168fb_mach_info *mi = fbi->dev->platform_data;

	dev_dbg(fbi->fb_info->dev, "Enter %s fbi[%d] active %d\n",
			__func__, fbi->id, active);

	if (!active && fbi->active) {
		atomic_set(&fbi->w_intr, 1);
		wake_up(&fbi->w_intr_wq);

		/* FIXME: it is a little strange that we save the hardware
		 * cursor contents in this codepath, which is only used for
		 * blanking, at time of writing. Blanking alone does not
		 * destroy the cursor data; suspend/resume is needed for that
		 * to happen. So it would make more sense for this code to be
		 * exclusive to the suspend/resume pm handlers.
		 */
		pxa168fb_cursor(fbi, 1);

		/* disable external panel power */
		if (pxa168fb_power(fbi, mi, 0))
			pr_err("%s %d pxa168fb_power control failed!\n",
				 __func__, __LINE__);

		fbi->active = 0;

		/* disable path clock */
		lcd_clk_set(fbi->id, clk_sclk, SCLK_DISABLE, SCLK_DISABLE);
	}

	if (active && !fbi->active) {
		/* enable path clock */
		lcd_clk_set(fbi->id, clk_sclk, SCLK_DISABLE, 0);

		/* enable external panel power */
		if (pxa168fb_power(fbi, mi, 1))
			pr_err("%s %d pxa168fb_power control failed!\n",
				 __func__, __LINE__);

		/* initialize external phy if needed */
		if (mi->phy_init && mi->phy_init(fbi)) {
			pr_err("%s fbi %d phy error\n", __func__, fbi->id);
			return -EIO;
		}

		pxa168fb_cursor(fbi, 0);

		fbi->active = 1;
		set_dma_active(fbi);
	}
	return 0;
}

static int pxa168fb_blank(int blank, struct fb_info *info)
{
	struct pxa168fb_info *fbi = info->par;
#ifdef CONFIG_PM
	switch (blank) {
	case FB_BLANK_POWERDOWN:
	case FB_BLANK_VSYNC_SUSPEND:
	case FB_BLANK_HSYNC_SUSPEND:
	case FB_BLANK_NORMAL:
			/* de-activate the device */
			pxa168fb_active(fbi, 0);
			break;
	case FB_BLANK_UNBLANK:
			/* activate the device */
			pxa168fb_active(fbi, 1);
			break;
	default:
			break;
	}
	return 0;
#else
	fbi->is_blanked = (blank == FB_BLANK_UNBLANK) ? 0 : 1;
	set_dumb_panel_control(info);

	return 0;
#endif
}

static int pxa168fb_pan_display(struct fb_var_screeninfo *var,
				struct fb_info *info)
{
	struct pxa168fb_info *fbi = info->par;

	//dev_dbg(info->dev, "Enter %s\n", __func__);

	set_start_address(info, var->xoffset, var->yoffset, &fbi->shadowreg);
	fbi->shadowreg.flags |= UPDATE_ADDR;
	if (fbi->shadowreg.flags == UPDATE_ADDR)
		/* only if address needs to be updated */
		pxa168fb_set_regs(fbi, &fbi->shadowreg);

	if (NEED_VSYNC(fbi))
		wait_for_vsync(fbi, SYNC_SELF);

	return 0;
}

#ifdef CONFIG_DYNAMIC_PRINTK_DEBUG
static void debug_identify_called_ioctl(struct fb_info *info, int cmd,
					 unsigned long arg)
{
	switch (cmd) {
	case FB_IOCTL_CLEAR_FRAMEBUFFER:
		dev_dbg(info->dev, "FB_IOCTL_CLEAR_FRAMEBUFFER\n");
		break;
	case FB_IOCTL_PUT_SWAP_GRAPHIC_RED_BLUE:
		dev_dbg(info->dev, "FB_IOCTL_PUT_SWAP_GRAPHIC_RED_BLUE\
			 with arg = %08x\n", (unsigned int)arg);
		break;
	case FB_IOCTL_PUT_SWAP_GRAPHIC_U_V:
		dev_dbg(info->dev, "FB_IOCTL_PUT_SWAP_GRAPHIC_U_V with arg = %08x\n",
			 (unsigned int)arg);
		break;
	case FB_IOCTL_PUT_SWAP_GRAPHIC_Y_UV:
		dev_dbg(info->dev, "FB_IOCTL_PUT_SWAP_GRAPHIC_Y_UV with arg = %08x\n",
			 (unsigned int)arg);
		break;
	case FB_IOCTL_PUT_VIDEO_ALPHABLEND:
		dev_dbg(info->dev, "FB_IOCTL_PUT_VIDEO_ALPHABLEND with arg = %08x\n",
			 (unsigned int)arg);
		break;
	case FB_IOCTL_PUT_GLOBAL_ALPHABLEND:
		dev_dbg(info->dev, "FB_IOCTL_PUT_GLOBAL_ALPHABLEND with arg = %08x\n",
			 (unsigned int) arg);
		break;
	case FB_IOCTL_PUT_GRAPHIC_ALPHABLEND:
		dev_dbg(info->dev, "FB_IOCTL_PUT_GRAPHIC_ALPHABLEND with arg = %08x\n",
			 (unsigned int)arg);
		break;
	case FB_IOCTL_FLIP_VID_BUFFER:
		dev_dbg(info->dev, "FB_IOCTL_FLIP_VID_BUFFER with arg = %08x\n",
			 (unsigned int)arg);
		break;
	case FB_IOCTL_FLIP_VSYNC:
		dev_dbg(info->dev, "FB_IOCTL_FLIP_VSYNC with arg = %08x\n",
			 (unsigned int)arg);
		break;
	case FB_IOCTL_GET_FREELIST:
		dev_dbg(info->dev, "FB_IOCTL_GET_FREELIST with arg = %08x\n",
			 (unsigned int)arg);
		break;
	case FB_IOCTL_SWITCH_GRA_OVLY:
		dev_dbg(info->dev, "FB_IOCTL_SWITCH_GRA_OVLY with arg = %08x\n",
			 (unsigned int)arg);
		break;
	}
}
#endif

static int pxa168_graphic_ioctl(struct fb_info *info, unsigned int cmd,
				 unsigned long arg)
{
	void __user *argp = (void __user *)arg;
	int blendval;
	int val, mask, gra_on;
	unsigned long flags;
	unsigned char param;
	struct pxa168fb_info *fbi = info->par;
	struct pxa168fb_mach_info *mi = fbi->dev->platform_data;
	struct mvdisp_partdisp grap;
	struct mvdisp_vdma vdma;
	struct pxa168fb_vdma_info *lcd_vdma = 0;

#ifdef CONFIG_DYNAMIC_PRINTK_DEBUG
	debug_identify_called_ioctl(info, cmd, arg);
#endif
	dev_dbg(info->dev, "%s cmd 0x%x\n", __func__, cmd);

	switch (cmd) {

	case FB_IOCTL_CLEAR_FRAMEBUFFER:
		pxa168fb_clear_framebuffer(info);
		break;
#ifdef CONFIG_CPU_MMP3
	case FB_IOCTL_ENABLE_3D:
		enable_3d_flg = arg;
		if (arg)
			dss_irq_mask_set(1, vsync_imask(1), vsync_imask(1));
		else /* disable tv vsync interrupts */
			dss_irq_mask_set(1, vsync_imask(1), 0);
		break;
#endif
	case FB_IOCTL_WAIT_VSYNC:
		param = (arg & 0x3);
		wait_for_vsync(fbi, param);
		break;
	case FB_IOCTL_WAIT_VSYNC_ON:
		fbi->wait_vsync = 1;
		break;
	case FB_IOCTL_WAIT_VSYNC_OFF:
		fbi->wait_vsync = 0;
		break;
	case FB_IOCTL_PUT_VIDEO_ALPHABLEND:
		/* This puts the blending control to the Video layer */
		mask = CFG_ALPHA_MODE_MASK | CFG_ALPHA_MASK;
		val = CFG_ALPHA_MODE(0) | CFG_ALPHA(0xff);
		dma_ctrl_set(fbi->id, 1, mask, val);
		break;

	case FB_IOCTL_PUT_GLOBAL_ALPHABLEND:
		/*  The userspace application can specify a byte value for
		 *  the amount of global blend between the video layer and
		 *  the graphic layer.
		 *  The alpha blending is per the formula below:
		 *  P = (V[P] * blendval/255) + (G[P] * (1 - blendval/255))
		 *
		 *  where: P = Pixel value, V = Video Layer, G = Graphic Layer
		 */
		blendval = (arg & 0xff);
		mask = CFG_ALPHA_MODE_MASK | CFG_ALPHA_MASK;
		val = CFG_ALPHA_MODE(2) | CFG_ALPHA(blendval);
		dma_ctrl_set(fbi->id, 1, mask, val);
		break;

	case FB_IOCTL_PUT_GRAPHIC_ALPHABLEND:
		/*  This puts the blending back to the default mode of
		 * allowing the graphic layer to do pixel level blending.
		 */
		mask = CFG_ALPHA_MODE_MASK | CFG_ALPHA_MASK;
		val = CFG_ALPHA_MODE(1) | CFG_ALPHA(0x0);
		dma_ctrl_set(fbi->id, 1, mask, val);
		break;

	case FB_IOCTL_SWAP_GRAPHIC_RED_BLUE:
		param = (arg & 0x1);
		mask = CFG_GRA_SWAPRB_MASK;
		val = CFG_GRA_SWAPRB(param);
		dma_ctrl_set(fbi->id, 0, mask, val);
		break;

	case FB_IOCTL_SWAP_GRAPHIC_U_V:
		param = (arg & 0x1);
		mask = CFG_GRA_SWAPUV_MASK;
		val = CFG_GRA_SWAPUV(param);
		dma_ctrl_set(fbi->id, 0, mask, val);
		break;

	case FB_IOCTL_SWAP_GRAPHIC_Y_UV:
		param = (arg & 0x1);
		mask = CFG_GRA_SWAPYU_MASK;
		val = CFG_GRA_SWAPYU(param);
		dma_ctrl_set(fbi->id, 0, mask, val);
		break;

	case FB_IOCTL_FLIP_VSYNC:
		return flip_buffer_vsync(info, arg);
	case FB_IOCTL_FLIP_VID_BUFFER:
		val = flip_buffer(info, arg);
		return val;
	case FB_IOCTL_GET_FREELIST:
		return get_freelist(info, arg);

	case FB_IOCTL_SWITCH_GRA_OVLY:
		if (copy_from_user(&gra_on, argp, sizeof(int)))
			return -EFAULT;

		spin_lock_irqsave(&fbi->var_lock, flags);
		fbi->dma_on = gra_on ? 1 : 0;
		mask = CFG_GRA_ENA_MASK;
		val = CFG_GRA_ENA(check_modex_active(fbi));
		if (!val && dss_active()) {
			pxa688_vdma_release(fbi->id, fbi->vid);
			/* switch off, disable DMA */
			dma_ctrl_set(fbi->id, 0, mask, val);
		}

		printk(KERN_DEBUG"SWITCH_GRA_OVLY fbi %d dma_on %d, val %d\n",
			fbi->id, fbi->dma_on, val);

		spin_unlock_irqrestore(&fbi->var_lock, flags);
		break;

	case FB_IOCTL_GRA_PARTDISP:
		if (copy_from_user(&grap, argp, sizeof(grap)))
			return -EFAULT;
		return pxa688fb_partdisp_set(grap);
		break;

	case FB_IOCTL_GAMMA_SET:
#ifdef CONFIG_PXA688_MISC
		if (copy_from_user(&fbi->gamma, argp, sizeof(fbi->gamma)))
			return -EFAULT;
		return gamma_set(fbi->id, fbi->gamma.flag, fbi->gamma.table);
#else
		return -EINVAL;
#endif
		break;

	case FB_IOCTL_VDMA_SET:
		if (copy_from_user(&vdma, argp, sizeof(vdma)))
			return -EFAULT;
		lcd_vdma = request_vdma(vdma.path, vdma.layer);
		if (!lcd_vdma) {
			if (vdma.enable)
				pr_err("request fail, vdma is occupied!\n");
			return -EINVAL;
		}
		if (!lcd_vdma->sram_size && vdma.enable) {
			pr_err("ERR: SRAM size is 0KB!!!!\n");
			return -EINVAL;
		}
		return pxa688_vdma_en(lcd_vdma, vdma.enable, vdma.layer);

	default:
		if (mi->ioctl)
			return mi->ioctl(info, cmd, arg);
		else
			pr_warning("%s: unknown IOCTL 0x%x\n", __func__, cmd);
		break;

	}
	return 0;
}

static int pxa168fb_open(struct fb_info *info, int user)
{
	struct pxa168fb_mach_info *mi;
	struct pxa168fb_info *fbi = (struct pxa168fb_info *)info->par;
	struct fb_var_screeninfo *var = &info->var;
	struct _sVideoBufferAddr *new_addr = &fbi->surface.videoBufferAddr;

	if (fbi->debug & (1<<4))
		return 0;

	pr_info("%s GFX layer, fbi %d opened %d times ----\n",
		 __func__, fbi->id, atomic_read(&fbi->op_count));

	/* Save screen info */
	fbi->var_bak = *var;

	mi = fbi->dev->platform_data;

	memset(new_addr, 0, sizeof(struct _sVideoBufferAddr));
	fbi->surface.videoMode = -1;
	fbi->surface.viewPortInfo.srcWidth = var->xres;
	fbi->surface.viewPortInfo.srcHeight = var->yres;

	set_pix_fmt(var, fbi->pix_fmt);

	if (mutex_is_locked(&fbi->access_ok))
		mutex_unlock(&fbi->access_ok);

	/* increase open count */
	atomic_inc(&fbi->op_count);

	return 0;
}

static int pxa168fb_release(struct fb_info *info, int user)
{
	struct fb_var_screeninfo *var = &info->var;
	struct pxa168fb_info *fbi = (struct pxa168fb_info *)info->par;

	if (fbi->debug & (1<<4))
		return 0;

	pr_info("%s GFX layer, fbi %d opened %d times ----\n",
		__func__, fbi->id, atomic_read(&fbi->op_count));

	if (atomic_dec_and_test(&fbi->op_count))
		pxa688_vdma_release(fbi->id, fbi->vid);

	/* Turn off compatibility mode */
	var->nonstd &= ~0xff000000;
	fbi->compat_mode = 0;

	memset(&fbi->surface, 0, sizeof(struct _sOvlySurface));
	fbi->surface.videoMode = -1;

	/* clear buffer list */
	clear_buffer(fbi);

	/* Recovery screen info */
	*var = fbi->var_bak;

	fbi->pix_fmt = determine_best_pix_fmt(var, fbi);

	if (NEED_VSYNC(fbi))
		wait_for_vsync(fbi, SYNC_SELF);

	return 0;
}

static struct fb_ops pxa168fb_ops = {
	.owner		= THIS_MODULE,
	.fb_check_var	= pxa168fb_check_var,
	.fb_open	= pxa168fb_open,
	.fb_release	= pxa168fb_release,
	.fb_set_par	= pxa168fb_set_par,
	.fb_setcolreg	= pxa168fb_setcolreg,
	.fb_blank	= pxa168fb_blank,
	.fb_pan_display	= pxa168fb_pan_display,
	.fb_fillrect	= cfb_fillrect,
	.fb_copyarea	= cfb_copyarea,
	.fb_imageblit	= cfb_imageblit,
	.fb_ioctl       = pxa168_graphic_ioctl,
};

static int pxa168fb_init_mode(struct fb_info *info,
			      struct pxa168fb_mach_info *mi)
{
	struct fb_var_screeninfo *var = &info->var;
	int ret = 0;
	u32 refresh;
	const struct fb_videomode *m;

	dev_dbg(info->dev, "Enter %s\n", __func__);

	/* Set default value */
	refresh = DEFAULT_REFRESH;

	/* If has bootargs, apply it first */
#ifdef FIXME
	if (fbi->dft_vmode.xres && fbi->dft_vmode.yres &&
	    fbi->dft_vmode.refresh) {
		/* set data according bootargs */
		var->xres = fbi->dft_vmode.xres;
		var->yres = fbi->dft_vmode.yres;
		refresh = fbi->dft_vmode.refresh;
	}
#endif

	/* try to find best video mode. */
	m = fb_find_best_mode(&info->var, &info->modelist);
	if (m)
		fb_videomode_to_var(&info->var, m);

	/* Init settings. */
	var->xres_virtual = var->xres;
	var->yres_virtual = var->yres * 2;

#if 0
	if (!var->pixclock) {
		u32 total_w, total_h;
		u64 div_result;

		/* correct pixclock. */
		total_w = var->xres + var->left_margin + var->right_margin +
			var->hsync_len;
		total_h = var->yres + var->upper_margin + var->lower_margin +
			var->vsync_len;

		div_result = 1000000000000ll;
		do_div(div_result, total_w * total_h * refresh);
		var->pixclock = (u32)div_result;
	}
#endif
	return ret;
}

void pxa168fb_init_modes(struct pxa168fb_info *fbi,
			 struct fb_videomode *modes, int num_modes)
{
	struct fb_info *info = fbi->fb_info;
	struct pxa168fb_mach_info *mi = fbi->dev->platform_data;
	int pix_fmt;						 

	pr_info("pxa168fb_init_modes\n");
	
	fb_destroy_modelist(&info->modelist);

	if (fbi->pix_fmt)
		pix_fmt = fbi->pix_fmt;
	else
		pix_fmt = mi->pix_fmt;

	/* Set video mode according to platform data */
        set_mode(fbi, &info->var, modes, pix_fmt, 1);

        fb_videomode_to_modelist(modes, num_modes, &info->modelist);

        /* init video mode data */
        pxa168fb_init_mode(info, mi);

	pxa168fb_set_par(info);
}


static void pxa168fb_set_default(struct pxa168fb_info *fbi,
		struct pxa168fb_mach_info *mi)
{
	struct lcd_regs *regs = get_regs(fbi->id);
	u32 dma_ctrl1 = 0x2032ff81, flag, tmp;
	/*
	 * LCD Global control(LCD_TOP_CTRL) should be configed before
	 * any other LCD registers read/write, or there maybe issues.
	 */
	tmp = dss_readl(LCD_TOP_CTRL);
	tmp |= 0xffc0;		/* FIXME */
	dss_writel(tmp, LCD_TOP_CTRL);
	/* enable 16 cycle burst length to get better formance */
	//dss_writel(mi->io_pad_ctrl, SPU_IOPAD_CONTROL);
	dss_writel(CFG_CYC_BURST_LEN16, SPU_IOPAD_CONTROL);

	writel(0x00000000, &regs->blank_color);
	writel(0x00000000, &regs->g_1);
	writel(0x00000000, &regs->g_start);

	/* Configure default bits: vsync triggers DMA,
	 * power save enable, configure alpha registers to
	 * display 100% graphics, and set pixel command.
	 */
	if (fbi->id == 1) {
		if (mi->phy_type & (DSI2DPI | DSI))
			dma_ctrl1 = 0xa03eff00;
		else
			dma_ctrl1 = 0x203eff00;	/* FIXME */
			//dma_ctrl1 = 0x2003ff00;
	}

	/*
	 * vsync in LCD internal controller is always positive,
	 * we default configure dma trigger @vsync falling edge,
	 * so that DMA idle time between DMA frame done and
	 *  next DMA transfer begin can be as large as possible
	 */
	dma_ctrl1 |= CFG_VSYNC_INV_MASK;
	dma_ctrl_write(fbi->id, 1, dma_ctrl1);

	/*
	 * 1.enable multiple burst request in DMA AXI
	 * bus arbiter for faster read if not tv path;
	 * 2.enable horizontal smooth filter;
	 */
	tmp = CFG_GRA_HSMOOTH_MASK | CFG_DMA_HSMOOTH_MASK;
	flag = CFG_ARBFAST_ENA(1) | tmp;
	if (fbi->id != 1)
		dma_ctrl_set(fbi->id, 0, flag, flag);
	else
		dma_ctrl_set(fbi->id, 0, flag, tmp);
}

static int __init get_fb_size(char *str)
{
	int n;
	if (!get_option(&str, &n))
		return 0;
	max_fb_size = n;
	fb_size_from_cmd = 1;
	return 1;
}
__setup("fb_size=", get_fb_size);

static int __init get_fb_share(char *str)
{
	fb_share = 1;
	return 1;
}
__setup("fb_share", get_fb_share);

static void vsync_notify_work(struct work_struct *data)
{
	struct pxa168fb_info *fbi;

	fbi = container_of(data, struct pxa168fb_info, vsync_work);
	if (!fbi) {
		dev_err(fbi->dev, "failed to get fb info\n");
		return;
	}
	sysfs_notify(&fbi->dev->kobj, NULL, "vsync_ts");
}

static size_t vsync_help(char *buf)
{
	int s = 0, f = DUMP_SPRINTF;

	mvdisp_dump(f, "commands:\n");
	mvdisp_dump(f, " - dump path(pn/tv/pn2:0/1/2) graphics layer"
			" wait vsync @ pan_display or not\n");
	mvdisp_dump(f, "\tcat vsync\n");
	mvdisp_dump(f, " - enable[1]/disable[0] wait vsync @ pan_display\n");
	mvdisp_dump(f, "\techo [en/dis:1/0] > vsync\n");
	mvdisp_dump(f, " - enable[1]/disable[0] vsync uevent report\n");
	mvdisp_dump(f, "\techo [en/dis:u1/u0] > vsync\n");

	return s;
}

static ssize_t vsync_show(struct device *dev, struct device_attribute *attr,
		char *buf)
{
	struct pxa168fb_info *fbi = dev_get_drvdata(dev);
	int s = 0;

	s += sprintf(buf, "path %d wait vsync @ pan_display %s\n",
			 fbi->id, fbi->wait_vsync ? "enabled" : "disabled");
	s += sprintf(buf + s, "%s vsync uevent report\n\n",
			 fbi->vsync_en ? "enable" : "disable");
	s += sprintf(buf + s, "vsyn: irq enable count: %d\n\n",
			 atomic_read(&fbi->irq_en_count));

	s += vsync_help(buf + s);

	return s;
}

static ssize_t vsync_store(
		struct device *dev, struct device_attribute *attr,
		const char *buf, size_t size)
{
	struct pxa168fb_info *fbi = dev_get_drvdata(dev);
	if (sysfs_streq(buf, "u1")) {
		fbi->vsync_en = 1;
		irq_unmask_eof(fbi->id);
	} else if (sysfs_streq(buf, "u0")) {
		fbi->vsync_en = 0;
		irq_mask_eof(fbi->id);
	} else if (sscanf(buf, "%d", &fbi->wait_vsync) != 1)
		pr_err("%s %d erro input of wait vsync flag\n",\
			__func__, __LINE__);

	dev_dbg(fbi->dev, "fbi->vsync_en = %d, fbi->wait_vsync = %d\n",
			fbi->vsync_en, fbi->wait_vsync);
	return size;
}
static DEVICE_ATTR(vsync, S_IRUGO | S_IWUSR, vsync_show, vsync_store);

/* Get time stamp of vsync */
static ssize_t vsync_ts_show(struct device *dev, struct device_attribute *attr,
		char *buf)
{
	struct pxa168fb_info *fbi = dev_get_drvdata(dev);

	if (!fbi->vsync_en)
		return 0;

	return sprintf(buf, "%llx\n", fbi->vsync_ts_nano);
}
static DEVICE_ATTR(vsync_ts, S_IRUGO, vsync_ts_show, NULL);

static int __devinit pxa168fb_gfx_probe(struct platform_device *pdev)
{
	struct pxa168fb_mach_info *mi;
	struct fb_info *info = 0;
	struct pxa168fb_info *fbi = 0;
	struct dsi_info *di = NULL;
	struct pxa168fb_vdma_info *lcd_vdma = 0;
	int irq_mask, irq_enable_value, ret = 0;

	pr_info("pxa168fb_probe: %d\n", pdev->id);

	mi = mach_info.mi[pdev->id];
	if (mi)
		pdev->dev.platform_data = mi;
	else
		mi = pdev->dev.platform_data;

	if (mi == NULL) {
		dev_err(&pdev->dev, "no platform data defined\n");
		return -EINVAL;
	}
	/* if isr_clear_mask not initizlized, set to 0xffffffff as default */
	if (!mi->isr_clear_mask) {
		pr_err("%s: %s isr_clear_mask not been initialized!\n",
			__func__, mi->id);
		mi->isr_clear_mask = 0xffffffff;
	}

	info = framebuffer_alloc(sizeof(struct pxa168fb_info), &pdev->dev);
	if ((info == NULL) || (!info->par)) {
		ret = -ENOMEM;
		goto failed_no_fb;
	}

	/* Initialize private data */
	fbi = info->par;
	fbi->id = pdev->id;
	fbi->vid = 0;
        fbi->dma_on = 1;

	gfx_info.fbi[fbi->id] = fbi;
	if (mi->phy_type & (DSI | DSI2DPI))
		di = (struct dsi_info *)mi->phy_info;
	if (di) {
		pr_info("fb%d dsi %d di->lanes %d di->bpp %d\n",
			fbi->id, di->id, di->lanes, di->bpp);
		if (di->id & 1)
			di->regs = (unsigned)ioremap_nocache\
			(DSI1_REGS_PHYSICAL_BASE, sizeof(struct dsi_regs));
		else
			di->regs = (unsigned)ioremap_nocache\
			(DSI2_REGS_PHYSICAL_BASE, sizeof(struct dsi_regs));
	}

	fbi->fb_info = info;
	platform_set_drvdata(pdev, fbi);
	fbi->dev = &pdev->dev;
	fbi->fb_info->dev = &pdev->dev;
	fbi->is_blanked = 0;
	fbi->active = mi->active;

	/* Initialize boot setting */
	fbi->dft_vmode.xres = mi->modes->xres;
	fbi->dft_vmode.yres = mi->modes->yres;
	fbi->dft_vmode.refresh = mi->modes->refresh;

        init_waitqueue_head(&fbi->w_intr_wq);
	mutex_init(&fbi->access_ok);

	pxa168fb_list_init(fbi);

	/* Initialise static fb parameters */
	info->flags = FBINFO_DEFAULT | FBINFO_PARTIAL_PAN_OK |
			FBINFO_HWACCEL_XPAN | FBINFO_HWACCEL_YPAN;
	info->node = -1;
	strcpy(info->fix.id, mi->id);
	info->fix.type = FB_TYPE_PACKED_PIXELS;
	info->fix.type_aux = 0;
	info->fix.xpanstep = 1;
	info->fix.ypanstep = 1;
	info->fix.ywrapstep = 0;
	info->fix.mmio_start = dss_mmio_start();
	info->fix.mmio_len = dss_mmio_len();
	pr_info("MMIO start 0x%8x, size %d\n", info->fix.mmio_start, info->fix.mmio_len);
	info->fix.accel = FB_ACCEL_NONE;
	info->fbops = &pxa168fb_ops;
	info->pseudo_palette = fbi->pseudo_palette;

	/* Allocate framebuffer memory */
	if (!fb_size_from_cmd) {
		if (mi->max_fb_size)
			max_fb_size = mi->max_fb_size;
		else
			max_fb_size = DEFAULT_FB_SIZE;
	}
	if (fb_share) {
		/* fb_share mode, allocate more memory as frame buffer */
		max_fb_size = max(max_fb_size, 2 * 4 * (mi->modes->xres *
				(mi->modes->xres + mi->modes->yres)));
	}

	max_fb_size = PAGE_ALIGN(max_fb_size);
	if (mi->mmap)
		fbi->fb_size = max_fb_size;

	if (fb_share && (fbi->id == 1) && gfx_info.fbi[0]->fb_start) {
		fbi->fb_size = gfx_info.fbi[0]->fb_size;
		fbi->fb_start = gfx_info.fbi[0]->fb_start;
		fbi->fb_start_dma = gfx_info.fbi[0]->fb_start_dma;
		pr_info("--share--FB DMA buffer phy addr : %x\n",
			(unsigned int)fbi->fb_start_dma);
	} else if (mi->mmap) {
		fbi->fb_start = dma_alloc_writecombine(fbi->dev, max_fb_size,
				&fbi->fb_start_dma, GFP_KERNEL);

		if (!fbi->fb_start || !fbi->fb_start_dma) {
			fbi->fb_start = (void *)__get_free_pages(GFP_DMA |
				GFP_KERNEL, get_order(fbi->fb_size));
			fbi->fb_start_dma =
				(dma_addr_t)__virt_to_phys((int)fbi->fb_start);
		}

		if (fbi->fb_start == NULL) {
			pr_err("%s: no enough memory!\n", __func__);
			ret = -ENOMEM;
			goto failed_free_info;
		}
		pr_info("---------FB DMA buffer phy addr : %x\n",
			(unsigned int)fbi->fb_start_dma);

		memset(fbi->fb_start, 0, fbi->fb_size);
	}

	/* fill backup information for mode switch */
	fbi->fb_start_dma_bak = fbi->fb_start_dma;
	fbi->fb_start_bak = fbi->fb_start;

	info->fix.smem_start = fbi->fb_start_dma;
	info->fix.smem_len = fbi->fb_size;
	info->screen_base = fbi->fb_start;
	info->screen_size = fbi->fb_size;

	/* enable controller clock */
	if (mi->sclk_src)
		dss_clk_set_rate(mi->sclk_src);
	dss_clk_enable();
	pr_info("fb%d: sclk_src %d clk_get_rate = %d\n", fbi->id,
		mi->sclk_src, (int)dss_clk_get_rate());

	/* init vdma clock/sram, etc. */
	lcd_vdma = request_vdma(fbi->id, fbi->vid);
	if (lcd_vdma) {
		lcd_vdma->dev = fbi->dev;
		pxa688_vdma_init(lcd_vdma);
	} else
		pr_warn("path %d layer %d: request vdma fail\n", fbi->id, fbi->vid);

	INIT_LIST_HEAD(&info->modelist);
	/* Fill in sane defaults */
	pxa168fb_init_modes(fbi, mi->modes, mi->num_modes);

	pxa168fb_set_default(fbi, mi);	/* FIXME */

	if (mi->dither_en)
		dither_set(fbi, mi->dither_table, mi->dither_mode, 1);

	/* Allocate color map */
	if (fb_alloc_cmap(&info->cmap, 256, 0) < 0) {
		ret = -ENOMEM;
		goto failed_free_dma;
	}

	/* disable GFX interrupt
	*  enable display done & err interrupt */
	irq_mask = path_imasks(fbi->id) | err_imask(fbi->id);
	irq_enable_value = display_done_imask(fbi->id) | err_imask(fbi->id);
	dss_irq_mask_set(fbi->id, irq_mask, irq_enable_value);
	/* enable vsync interrupt */
	dss_irq_mask_set(fbi->id, vsync_imask(fbi->id), vsync_imask(fbi->id));
	fbi->wait_vsync = 1;

	/* enable power supply */
	fbi->active = 0;
	if (pxa168fb_power(fbi, mi, 1)) {
			ret = -EINVAL;
			goto failed_free_cmap;
		}
	fbi->active = 1;

	/* initialize external phy if needed */
	if (mi->phy_init && mi->phy_init(fbi)) {
		pr_err("%s fbi %d phy error\n", __func__, fbi->id);
		ret = -EIO;
		goto failed_free_cmap;
	}

	/* Register framebuffer */
	ret = register_framebuffer(info);
	if (ret < 0) {
		dev_err(&pdev->dev, "Failed to register pxa168-fb: %d\n", ret);
		ret = -ENXIO;
		goto failed_free_cmap;
	}
	pr_info("pxa168fb: frame buffer device was loaded"
		" to /dev/fb%d <%s>.\n", info->node, info->fix.id);

#ifdef CONFIG_PXA688_PHY
	ret = device_create_file(&pdev->dev, &dev_attr_phy);
	if (ret < 0) {
		pr_err("device attr create fail: %d\n", ret);
		goto failed_free_cmap;
	}
#endif

#ifdef CONFIG_PXA688_VDMA
	ret = device_create_file(&pdev->dev, &dev_attr_vdma);
	if (ret < 0) {
		pr_err("device attr create fail: %d\n", ret);
		return ret;
	}
#endif

#ifdef CONFIG_PXA688_MISC
	ret = device_create_file(&pdev->dev, &dev_attr_misc);
	if (ret < 0) {
		pr_err("device attr misc create fail: %d\n", ret);
		return ret;
	}
#endif

	ret = device_create_file(&pdev->dev, &dev_attr_lcd);
	if (ret < 0) {
		pr_err("device attr lcd create fail: %d\n", ret);
		goto failed_free_cmap;
	}

	ret = device_create_file(&pdev->dev, &dev_attr_vsync);
	if (ret < 0) {
		pr_err("device attr create fail: %d\n", ret);
		goto failed_free_cmap;
	}

	ret = device_create_file(&pdev->dev, &dev_attr_vsync_ts);
	if (ret < 0) {
		pr_err("device attr create fail: %d\n", ret);
		return ret;
	}

	fbi->workqueue = alloc_workqueue(pdev->name, WQ_HIGHPRI | WQ_UNBOUND |
							WQ_MEM_RECLAIM, 1);
	if (!fbi->workqueue) {
		dev_err(&pdev->dev, "alloc_workqueue failed\n");
		goto failed_free_cmap;
	}

	INIT_WORK(&fbi->vsync_work, vsync_notify_work);

	return 0;

failed_free_cmap:
	fb_dealloc_cmap(&info->cmap);
failed_free_dma:
	dma_free_writecombine(fbi->dev, PAGE_ALIGN(info->fix.smem_len),
				info->screen_base, info->fix.smem_start);
failed_free_info:
	platform_set_drvdata(pdev, NULL);

	if (fbi)
		kfree(fbi);

	kfree(info);
failed_no_fb:
	pr_err("pxa168-fb: frame buffer device init failed\n");

	return ret;
}

static int __devexit pxa168fb_remove(struct platform_device *pdev)
{
	struct pxa168fb_info *fbi = platform_get_drvdata(pdev);
	struct fb_info *info;
	unsigned int data;

	if (!fbi)
		return 0;

	/* disable DMA transfer */

	data = dma_ctrl_read(fbi->id, 0);
	data &= ~0x00000100;
	dma_ctrl_write(fbi->id, 0, data);

	info = fbi->fb_info;

	unregister_framebuffer(info);

	dss_irq_mask_set(fbi->id, 0xffffffff, 0);

	if (info->cmap.len)
		fb_dealloc_cmap(&info->cmap);

	dma_free_writecombine(fbi->dev, PAGE_ALIGN(info->fix.smem_len),
				info->screen_base, info->fix.smem_start);

	framebuffer_release(info);

	return 0;
}

static const struct of_device_id pxa168fb_gfx_of_match[] = {
        {
                .compatible = "mrvl,dumb-panel",
        },
        {},
};
MODULE_DEVICE_TABLE(of, pxa168fb_dss_of_match)

static struct platform_driver pxa168fb_gfx_driver = {
	.driver		= {
		.name	= "pxa168fb-gfx",
		.owner	= THIS_MODULE,
		.of_match_table = pxa168fb_gfx_of_match,
	},
	.remove		= __devexit_p(pxa168fb_remove),
};

int __init pxa168fb_gfx_init_platform_driver(struct platform_device *pdev)
{
	pr_info("pxa168fb_gfx_init_platform_driver\n");
        //return platform_driver_probe(&pxa168fb_gfx_driver, pxa168fb_gfx_probe);
        return pxa168fb_gfx_probe(pdev);
}

static void __exit pxa168fb_gfx_exit_platform_driver(void)
{
        platform_driver_unregister(&pxa168fb_gfx_driver);
}

MODULE_AUTHOR("Lennert Buytenhek <buytenh@marvell.com>");
MODULE_DESCRIPTION("Framebuffer driver for PXA168");
MODULE_LICENSE("GPL");
