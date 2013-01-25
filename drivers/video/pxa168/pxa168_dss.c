/*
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
#include <linux/interrupt.h>
#include <linux/console.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/cpufreq.h>
#include <linux/dma-mapping.h>
#include <linux/clk.h>
#include <linux/err.h>
#include <linux/fb.h>
#include <linux/uaccess.h>
#include <linux/of_platform.h>
#include <linux/proc_fs.h>
#include <linux/platform_device.h>
#include <linux/suspend.h>
#include <mach/irqs.h>
#include <mach/gpio.h>
#include "pxa168_common.h"
#include <asm/cacheflush.h>

struct mach_info mach_info;

static struct {
        struct platform_device *pdev;
        void __iomem *base;
	int irq;

        struct clk *clk;
	void *reg_base;

	u32 mmio_start; 
	u32 mmio_len;

	struct fbi_info gfx_info;
	struct fbi_info ovly_info;
	struct mach_info mach_info;

	int active;
} pxa168fb_dss;

/* interrupt timestamp collection to get:
 * 0. ITC_NONE		don't enable any timestamp collection
 * 1. ITC_INTERVAL	collect timestamps each time enter lcd interrupt
 *			service, normally only display done interrupt is
 *			enabled, should be same as LCD refresh period;
 *			while test results shows it takes longer time
 * 2. ITC_VSYNC		collect timestamp for display done interrupt and
 *			vsync interrupt
 * 3. ITC_GFX_DONE	collect timestamp for display done interrupt and
 *			graphics layer frame done(dma finish) interrupt
 * 4. ITC_VID_DONE	collect timestamp for display done interrupt and
 *			video layer frame done(dma finish) interrupt
 * 5. ITC_HANDLER	collect timestamp for display done interrupt and
 *			main handler finish time
 * usage:
 * "echo x > /sys/devices/platform/pxa168-fb.0/itc" to enable/disable
 * "cat /sys/devices/platform/pxa168-fb.0/itc" to get timestamps
 *
 * note: only panel path timestamp collection is supported now
 */
#define ITC_MAX_NUM		32
#define ITC_NONE		(irqtm_check == 0)
#define ITC_INTERVAL		(irqtm_check == 1)
#define ITC_VSYNC		(irqtm_check == 2)
#define ITC_GFX_DONE		(irqtm_check == 3)
#define ITC_VID_DONE		(irqtm_check == 4)
#define ITC_HANDLER		(irqtm_check == 5)
#define gettime(val, count, update) do {			\
	count %= ITC_MAX_NUM;					\
	do_gettimeofday(&val[update ? count++ : count]);	\
} while (0)
static int ct1, ct2, irqtm_check;
static struct timeval t0, t1[ITC_MAX_NUM], t2[ITC_MAX_NUM];
#ifdef CONFIG_CPU_MMP3
static atomic_t framedone = ATOMIC_INIT(0);
#endif

/* interrupt number collection to get real frame rate */
#define VSYNC_CHECK_TIME	(10 * HZ)
static int vsync_check;
static int irq_count;
static int vsync_count;
static int dispd_count;
static int f0_count;
static int f1_count;
static int vf0_count;
static int vf1_count;
static struct timer_list vsync_timer;
#ifdef CONFIG_CPU_MMP3
static int enable_3d_flg = 0;
#endif

static void vsync_check_timer(unsigned long data)
{
	int id = DBG_VSYNC_PATH;

	/* disable count interrupts */
	dss_irq_mask_set(id, vsync_imask(id) | gf0_imask(id) |
		gf1_imask(id) | vf0_imask(id) | vf1_imask(id), 0);

	vsync_check = 0;
	del_timer(&vsync_timer);
	pr_info("fbi %d: irq_count %d\n", id, irq_count);
	pr_info("\tvsync_count %d\n",  vsync_count);
	pr_info("\tdispd_count %d\n",  dispd_count);
	pr_info("\tf0_count %d\n", f0_count);
	pr_info("\tf1_count %d\n", f1_count);
	pr_info("\tvf0_count %d\n", vf0_count);
	pr_info("\tvf1_count %d\n", vf1_count);
}

void vsync_check_count()
{
	int path = DBG_VSYNC_PATH;
	int mask = vsync_imask(path) | gf0_imask(path) | gf1_imask(path)
		| vf0_imask(path) | vf1_imask(path);

	if (vsync_check) {
		pr_alert("count vsync ongoing, try again after 10s\n");
		return;
	}
	/* enable count interrupts */
	dss_irq_mask_set(path, mask, mask);
	dss_irq_status_clear(path, mask);

	/* clear counts */
	vsync_count = dispd_count = irq_count = 0;
	f0_count = f1_count = vf0_count = vf1_count = 0;
	ct1 = 0; memset(t1, 0, sizeof(t1));
	ct2 = 0; memset(t2, 0, sizeof(t2));

	/* trigger vsync check */
	vsync_check = 1;
	init_timer(&vsync_timer);
	vsync_timer.function = vsync_check_timer;
	mod_timer(&vsync_timer, jiffies + 10*HZ);
}

#define DEFAULT_REFRESH		60	/* Hz */

/* Globals: */
int gfx_udflow_count = 0;
int vid_udflow_count = 0;
int axi_err_count = 0;
int debug_flag = 0;

struct lcd_regs *get_regs(int id)
{
	struct lcd_regs *regs = NULL;

	if (id == 0)
		regs = (struct lcd_regs *)((unsigned)pxa168fb_dss.reg_base + 0xc0);
	else if (id == 1)
		regs = (struct lcd_regs *)((unsigned)pxa168fb_dss.reg_base);
	else if (id == 2)
		regs = (struct lcd_regs *)((unsigned)pxa168fb_dss.reg_base + 0x200);

	return regs;
}

u32 dss_reg(u16 id)
{
	return (u32)pxa168fb_dss.reg_base + id;
}

u32 dss_mmio_start()
{
	return (u32)pxa168fb_dss.mmio_start;
}

u32 dss_mmio_len()
{
	return (u32)pxa168fb_dss.mmio_len;
}

u32 dss_readl(u16 id)
{
	u32 reg = (u32)pxa168fb_dss.reg_base + id;

        return readl(reg);
}

void dss_writel(u32 value, u16 id)
{
	u32 reg = (u32)pxa168fb_dss.reg_base + id;

        writel(value, reg);
}

u32 dma_ctrl_read(int id, int ctrl1)
{
	u32 reg = (u32)pxa168fb_dss.reg_base + dma_ctrl(ctrl1, id);

	return __raw_readl(reg);
}

void dma_ctrl_write(int id, int ctrl1, u32 value)
{
	u32 reg = (u32)pxa168fb_dss.reg_base + dma_ctrl(ctrl1, id);

	__raw_writel(value, reg);
}

void dma_ctrl_set(int id, int ctrl1, u32 mask, u32 value)
{
	u32 reg = (u32)pxa168fb_dss.reg_base + dma_ctrl(ctrl1, id);
	u32 tmp1, tmp2;

	tmp1 = tmp2 = __raw_readl(reg);
	tmp2 &= ~mask;
	tmp2 |= value;
	if (tmp1 != tmp2)
		__raw_writel(tmp2, reg);
}

void dss_irq_mask_set(int id, u32 mask, u32 val)
{
	u32 temp = readl(pxa168fb_dss.reg_base + SPU_IRQ_ENA);

	temp &= ~mask; temp |= val;
	writel(temp, pxa168fb_dss.reg_base + SPU_IRQ_ENA);
}

void dss_irq_status_clear(int id, u32 mask)
{
	struct pxa168fb_info *fbi = gfx_info.fbi[0];
	struct pxa168fb_mach_info *mi = fbi->dev->platform_data;

	if (!mi)
	writel(0xffffffff & (~mask), pxa168fb_dss.reg_base + SPU_IRQ_ISR);
	else
	writel(mi->isr_clear_mask & (~mask), pxa168fb_dss.reg_base + SPU_IRQ_ISR);
}

int dss_active(void)
{
	return pxa168fb_dss.active;
}

void dss_enable_mirror_mode(void)
{
}	

void dss_configure_fb_for_hdmi(struct fb_videomode *modes, int num_modes)
{
	if (gfx_info.fbi[1])
		pxa168fb_init_modes(gfx_info.fbi[1], modes, num_modes);
}

u32 clk_reg(int id, u32 type)
{
	u32 offset = 0;

	switch (type) {
	case clk_sclk:
		offset = id ? (id & 1 ? LCD_TCLK_DIV : LCD_PN2_SCLK_DIV)
				: LCD_CFG_SCLK_DIV;
		break;
	case clk_lvds_rd:
		offset = LCD_LVDS_SCLK_DIV_RD;
		break;
	case clk_lvds_wr:
		offset = LCD_LVDS_SCLK_DIV_WR;
		break;
	case clk_tclk:
		if (id == 1)
			offset = LCD_TCLK_DIV;
		else if (id == 2)
			offset = LCD_PN2_TCLK_DIV;
		break;
	default:
		pr_err("%s path %d type %x not found\n", __func__, id, type);
		break;
	}

	if (offset)
		return (u32)pxa168fb_dss.reg_base + offset;

	return 0;
}

int dss_clk_enable(void)
{
	return clk_enable(pxa168fb_dss.clk);
}

unsigned long dss_clk_set_rate(unsigned long rate)
{
	return clk_set_rate(pxa168fb_dss.clk, rate);
}

unsigned long dss_clk_get_rate(void)
{
	return clk_get_rate(pxa168fb_dss.clk);
}

int lcd_clk_get(int id, u32 type)
{
	u32 reg = clk_reg(id, type), val;

	if (!reg)
		return 0;

	val = __raw_readl(reg);
	pr_debug("%s path %d type %d: 0x%x (@ 0x%x)\n", __func__,
		id, type, val, clk_reg(id, type));
	return val;
}

void lcd_clk_set(int id, u32 type, u32 mask, u32 val)
{
	u32 reg = clk_reg(id, type), tmp1, tmp2;

	if (!reg)
		return;

	tmp1 = tmp2 = __raw_readl(reg);
	tmp2 &= ~mask;
	tmp2 |= val;
	if (tmp1 != tmp2)
		__raw_writel(tmp2, reg);

	pr_debug("%s type %d mask %x val %x: 0x%x -> 0x%x (@ 0x%x)\n",
		__func__, type, mask, val, tmp1, tmp2,
		clk_reg(id, type) & 0xfff);
}

int pxa168fb_spi_send(struct pxa168fb_info *fbi, void *value,
		int count, unsigned int spi_gpio_cs)
{
	u32 x, spi_byte_len;
	u8 *cmd = (u8 *)value;
	int i, err, isr, iopad;
	unsigned int timeout = 0;

	if (spi_gpio_cs != -1) {
		err = gpio_request(spi_gpio_cs, "LCD_SPI_CS");
		if (err) {
			pr_err("failed to request GPIO for LCD CS\n");
			return -1;
		}
		gpio_direction_output(spi_gpio_cs, 1);
	}
	/* get spi data size */
	spi_byte_len = readl(pxa168fb_dss.reg_base + LCD_SPU_SPI_CTRL);
	spi_byte_len = (spi_byte_len >> 8) & 0xff;
	/* It should be (spi_byte_len + 7) >> 3, but spi controller
	 * request set one less than bit length */
	spi_byte_len = (spi_byte_len + 8) >> 3;
	/* spi command provided by platform should be 1, 2, or 4 byte aligned */
	if (spi_byte_len == 3)
		spi_byte_len = 4;

	/*After set mode1 it need a time to pull up the spi singals,
	 * or it would cause the wrong waveform when send spi command,
	 * especially on pxa910h*/
	iopad = readl(pxa168fb_dss.reg_base + SPU_IOPAD_CONTROL);
	if ((iopad & CFG_IOPADMODE_MASK) != PIN_MODE_DUMB_18_SPI)
		writel(PIN_MODE_DUMB_18_SPI |
			(iopad & ~CFG_IOPADMODE_MASK),
			pxa168fb_dss.reg_base + SPU_IOPAD_CONTROL);
	udelay(20);

	for (i = 0; i < count; i++) {
		if (spi_gpio_cs != -1)
			gpio_direction_output(spi_gpio_cs, 0);

		dss_irq_status_clear(fbi->id, SPI_IRQ_MASK);

		switch (spi_byte_len) {
		case 1:
			writel(*cmd, pxa168fb_dss.reg_base + LCD_SPU_SPI_TXDATA);
			break;
		case 2:
			writel(*(u16 *)cmd, pxa168fb_dss.reg_base + LCD_SPU_SPI_TXDATA);
			break;
		case 4:
			writel(*(u32 *)cmd, pxa168fb_dss.reg_base + LCD_SPU_SPI_TXDATA);
			break;
		default:
			pr_err("Wrong spi bit length\n");
		}
		cmd += spi_byte_len;
		x = readl(pxa168fb_dss.reg_base + LCD_SPU_SPI_CTRL);
		x |= 0x1;
		writel(x, pxa168fb_dss.reg_base + LCD_SPU_SPI_CTRL);
		isr = readl(pxa168fb_dss.reg_base + SPU_IRQ_ISR);
		timeout = 0;
		while (!(isr & SPI_IRQ_ENA_MASK)) {
			udelay(100);
			isr = readl(pxa168fb_dss.reg_base + SPU_IRQ_ISR);
			if (timeout++ > 100) {
				pr_err("SPI IRQ may miss, just skip and send "
				"the following command, count %d!\n", i);
				break;
			}
		}
		dss_irq_status_clear(fbi->id, SPI_IRQ_MASK);
		x = readl(pxa168fb_dss.reg_base + LCD_SPU_SPI_CTRL);
		x &= ~0x1;
		writel(x, pxa168fb_dss.reg_base + LCD_SPU_SPI_CTRL);
		if (spi_gpio_cs != -1)
			gpio_direction_output(spi_gpio_cs, 1);
	}

	if ((iopad & CFG_IOPADMODE_MASK) != PIN_MODE_DUMB_18_SPI)
		writel(iopad, pxa168fb_dss.reg_base + SPU_IOPAD_CONTROL);

	if (spi_gpio_cs != -1)
		gpio_free(spi_gpio_cs);
	return 0;
}

void enable_graphic_layer(int id)
{
	int val;

	val = check_modex_active(pxa168fb_dss.gfx_info.fbi[id]);
	if (!(dma_ctrl_read(id, 0) & CFG_GRA_ENA_MASK)) {
		dma_ctrl_set(id, 0, CFG_GRA_ENA_MASK, CFG_GRA_ENA(val));
	}
}

void dss_register_gfx_info(struct pxa168fb_info *fbi)
{
	pxa168fb_dss.gfx_info.fbi[fbi->id] = fbi;
	return;
}

void dss_register_ovly_info(struct pxa168fb_info *fbi)
{
	pxa168fb_dss.ovly_info.fbi[fbi->id] = fbi;
	return;
}

#ifdef CONFIG_CPU_MMP3
static irqreturn_t pxa168fb_threaded_handle_irq(int irq, void *dev_id)
{
	if (atomic_read(&framedone)) {
		atomic_set(&framedone, 0);
	}

	return IRQ_HANDLED;
}

static u32 dss_irq_mask_get(int id)
{
	return readl(pxa168fb_dss.reg_base + SPU_IRQ_ENA);
}

static u32 dss_irq_status_get(int id)
{
	return readl(pxa168fb_dss.reg_base + SPU_IRQ_ISR);
}

extern void hdmi_3d_sync_view(int right);
#endif
static irqreturn_t pxa168fb_handle_irq(int irq, void *dev_id)
{
	u32 isr_en = readl(pxa168fb_dss.reg_base + SPU_IRQ_ISR) &
		readl(pxa168fb_dss.reg_base + SPU_IRQ_ENA);
	u32 id, dispd, err, sts;

#ifdef CONFIG_CPU_MMP3
	u32 val;
	if ((isr_en & TVSYNC_IRQ_MASK) && enable_3d_flg) {
		/* hiden register bit22 is frame cnt for all video timing,
		 * it is counting increasingly even no DMA is on */
		val = readl(pxa168fb_dss.reg_base + LCD_FRAME_CNT);
		hdmi_3d_sync_view(val & (1 << 22));
	}
#endif

	if (ITC_INTERVAL) {
		gettime(t1, ct1, 0);

		t0 = ct1 ? t1[ct1 - 1] : t1[ITC_MAX_NUM - 1];
		if (t0.tv_sec) {
			t2[ct2].tv_usec = t1[ct1].tv_usec -
				t0.tv_usec;
			if (t1[ct1].tv_sec > t0.tv_sec)
				t2[ct2].tv_usec += 1000000;
		}
		ct1++; ct2++; ct2 %= ITC_MAX_NUM;
	}

	do {
		dss_irq_status_clear(0, isr_en);
		/* display done irq */
		dispd = isr_en & display_done_imasks;
		if (dispd) {
			for (id = 0; id < 2; id++) {
				sts = dispd & display_done_imask(id);
				if (sts) {
					if (vsync_check &&
						id == DBG_VSYNC_PATH) {
						if (!ITC_INTERVAL)
							gettime(t1, ct1, 1);
						dispd_count++;
					}
#if defined(CONFIG_CPU_MMP3)
					if ((id == 0) &&
					    !((isr_en |
					    (dss_irq_status_get(id) &
					    dss_irq_mask_get(id))) &
					    vsync_imask(0)))
						atomic_set(&framedone, 1);
#endif
#if defined(CONFIG_CPU_MMP2) && defined(CONFIG_CPU_FREQ) && defined(CONFIG_PM)
					wakeup_freq_seq();
#endif
#ifdef CONFIG_PXA168_V4L2_OVERLAY
					pxa168_v4l2_isr(id);
#endif
					pxa168_fb_isr(id);

					if (ITC_HANDLER && vsync_check &&
						id == DBG_VSYNC_PATH)
						gettime(t2, ct2, 1);
				}
			}
		}

		/* LCD under run error detect */
		err = isr_en & err_imasks;
		if (err) {
			for (id = 0; id < 3; id++) {
				if (err & gfx_udflow_imask(id)) {
					gfx_udflow_count++;
					if (DBG_ERR_IRQ)
						pr_err("fb%d gfx udflow\n", id);
				}
				if (err & vid_udflow_imask(id)) {
					vid_udflow_count++;
					if (DBG_ERR_IRQ)
						pr_err("fb%d vid udflow\n", id);
				}
			}
			if (err & AXI_BUS_ERROR_IRQ_ENA_MASK) {
				axi_err_count++;
				if (DBG_ERR_IRQ)
					pr_info("axi bus err\n");
			}
			if (err & AXI_LATENCY_TOO_LONG_IRQ_ENA_MASK) {
				axi_err_count++;
				if (DBG_ERR_IRQ)
					pr_info("axi lantency too long\n");
			}
		}

		/* count interrupts numbers in 10s */
		if (vsync_check) {
			id = DBG_VSYNC_PATH;
			if (isr_en & path_imasks(id))
				irq_count++;
			if (isr_en & gf0_imask(id)) {
				if (ITC_GFX_DONE)
					gettime(t2, ct2, 1);
				f0_count++;
			}
			if (isr_en & gf1_imask(id)) {
				if (ITC_GFX_DONE)
					gettime(t2, ct2, 1);
				f1_count++;
			}
			if (isr_en & vf0_imask(id)) {
				if (ITC_VID_DONE)
					gettime(t2, ct2, 1);
				vf0_count++;
			}
			if (isr_en & vf1_imask(id)) {
				if (ITC_VID_DONE)
					gettime(t2, ct2, 1);
				vf1_count++;
			}
			if (isr_en & vsync_imask(id)) {
				if (ITC_VSYNC)
					gettime(t2, ct2, 1);
				vsync_count++;
			}
		}
	} while (((isr_en = readl(pxa168fb_dss.reg_base + SPU_IRQ_ISR) &
			readl(pxa168fb_dss.reg_base + SPU_IRQ_ENA)) &
			(path_imasks(0) | path_imasks(1) | err_imasks)) &&
			!(irqtm_check && vsync_check));

#if defined(CONFIG_CPU_MMP3)
	return IRQ_WAKE_THREAD;
#else
	return IRQ_HANDLED;
#endif
}

#ifdef CONFIG_PM

static int pxa168fb_dss_suspend(struct device *dev)
{
	u32 mask = CFG_GRA_ENA_MASK;
	pr_info("PXA168FB going down!!!\n");

	/* stop all dma transaction */
#ifndef CONFIG_PXA168_V4L2_OVERLAY
	mask |= CFG_DMA_ENA_MASK;
#endif
	dma_ctrl_set(0, 0, mask, 0);
	dma_ctrl_set(1, 0, mask, 0);

	/* Before disable lcd clk, disable all lcd interrupts */
#ifdef FIXME
	fbi->irq_mask = readl(pxa168fb_dss.reg_base + SPU_IRQ_ENA);
	dss_irq_mask_set(fbi->id, 0xffffffff, 0);

	/* disable external panel power */
	if (pxa168fb_power(fbi, mi, 0))
		pr_err("%s %d pxa168fb_power control failed!\n",
			 __func__, __LINE__);

	fbi->active = 0;

	if (fbi->id != 1) {
		/* disable pixel clock, expect TV path which need it
		 * for audio playback @ early suspend */
		lcd_clk_set(fbi->id, clk_sclk, SCLK_DISABLE, SCLK_DISABLE);
	}
#endif

	/* disable clock */
	clk_disable(pxa168fb_dss.clk);

//	pr_debug("pxa168fb.%d suspended\n", fbi->id);
	return 0;

}

static int pxa168fb_dss_resume(struct device *dev)
{
#ifdef FIXME
	/* enable clock */
	if (mi->sclk_src)
		clk_set_rate(pxa168fb_dss.clk, mi->sclk_src);
	clk_enable(pxa168fb_dss.clk);

	if (fbi->id != 1) {
		/* enable pixel clock */
		lcd_clk_set(fbi->id, clk_sclk, SCLK_DISABLE, 0);
	}

	/* enable external panel power */
	if (pxa168fb_power(fbi, mi, 1))
		pr_err("%s %d pxa168fb_power control failed!\n",
			 __func__, __LINE__);

	/* register setting should retain so no need to set again.
	 * pxa168fb_set_par(info);
	 * pxa168fb_set_default(fbi, mi);
	 */

	/* initialize external phy if needed */
	if (mi->phy_init && mi->phy_init(fbi)) {
		pr_err("%s fbi %d phy error\n", __func__, fbi->id);
		return -EIO;
	}

	/*After enable lcd clk, restore lcd interrupts*/
	dss_irq_mask_set(fbi->id, 0xffffffff, fbi->irq_mask);

	/* restore gamma correction table */
	gamma_set(fbi->id, fbi->gamma.flag, fbi->gamma.table);

	/* restore dma after resume */
	fbi->active = 1;

	set_dma_active(fbi);
#ifndef CONFIG_PXA168_V4L2_OVERLAY
	set_dma_active(ovly_info.fbi[fbi->id]);
#endif

	/* notify others */
	fb_set_suspend(info, 0);

	pr_debug("pxa168fb.%d resumed.\n", fbi->id);
#endif
	return 0;
}

#endif /* CONFIG_PM */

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
			 fbi->vsync_u_en ? "enable" : "disable");

	s += vsync_help(buf + s);

	return s;
}

static ssize_t vsync_store(
		struct device *dev, struct device_attribute *attr,
		const char *buf, size_t size)
{
	struct pxa168fb_info *fbi = dev_get_drvdata(dev);
	char vol[30];

	if ('u' == buf[0]) {
		memcpy(vol, (void *)((u32)buf + 1), size - 1);
		if (sscanf(vol, "%d", &fbi->vsync_u_en) != 1)
			pr_err("%s %d erro input of vsync uevent flag\n",\
				__func__, __LINE__);
	} else if (sscanf(buf, "%d", &fbi->wait_vsync) != 1)
		pr_err("%s %d erro input of wait vsync flag\n",\
			__func__, __LINE__);
	return size;
}
static DEVICE_ATTR(vsync, S_IRUGO | S_IWUSR, vsync_show, vsync_store);

static ssize_t itc_help(char *buf)
{
	int s = 0, f = DUMP_SPRINTF;

	mvdisp_dump(f, "\ncommands:\n");
	mvdisp_dump(f, " - dump display controller interrupt timestamps\n");
	mvdisp_dump(f, "\tcat itc\n");
	mvdisp_dump(f, " - set interrupt timestamp collection flag\n");
	mvdisp_dump(f, "   [0]: disable all timestamps collection\n");
	mvdisp_dump(f, "   [1]: collect timestamp each time enter lcd"
			" interrupts service\n");
	mvdisp_dump(f, "   [2]: collect timestamp for display done interrupt"
			" and vsync interrupt\n");
	mvdisp_dump(f, "   [3]: collect timestamp for display done interrupt"
			" and graphic frame done interrupt\n");
	mvdisp_dump(f, "   [4]: collect timestamp for display done interrupt"
			" and video frame done interrupt\n");
	mvdisp_dump(f, "   [5]: collect timestamp for display done interrupt"
			" and main handler finish time\n");
	mvdisp_dump(f, "\techo [0/1/2/3/4/5] > itc\n");

	return s;
}

static ssize_t itc_show(struct device *dev, struct device_attribute *attr,
		char *buf)
{
	struct pxa168fb_info *fbi = dev_get_drvdata(dev);
	int i, j, s = 0, val, f = 1;

	mvdisp_dump(f, "irqtm_check %d: t1 - %s, t2 - ", irqtm_check,
			irqtm_check ? "display done" : "none");
	if (ITC_INTERVAL)
		mvdisp_dump(f, "irq interval\n");
	else if (ITC_VSYNC)
		mvdisp_dump(f, "vsync\n");
	else if (ITC_GFX_DONE)
		mvdisp_dump(f, "gfx frame done\n");
	else if (ITC_VID_DONE)
		mvdisp_dump(f, "vid frame done\n");
	else if (ITC_HANDLER)
		mvdisp_dump(f, "main handler\n");
	else
		mvdisp_dump(f, "none\n");

	mvdisp_dump(f, "     t1     t2 :   ");
	if (ITC_INTERVAL)
		mvdisp_dump(f, "t2-frm_usec\n");
	else
		mvdisp_dump(f, "t2-t1\n");
	for (i = 0; i < ITC_MAX_NUM; i++) {
		if (ITC_INTERVAL) {
			val = 0;
			if ((int)t2[i].tv_usec > 10000)
				val = (int)t2[i].tv_usec - fbi->frm_usec;
		} else
			val = t2[i].tv_usec - t1[i].tv_usec;

		for (j = 0; j < ITC_MAX_NUM; j++) {
			val = (val < -10000 || val > 10000) ?
				(t2[j].tv_usec - t1[i].tv_usec) : val;
		}

		mvdisp_dump(f, " %6ld %6ld :  %6d", t1[i].tv_usec,
			t2[i].tv_usec, val);
		mvdisp_dump(f, "\n");
	}

	s += itc_help(buf + s);
	return s;
}

static ssize_t itc_store(struct device *dev, struct device_attribute *attr,
		const char *buf, size_t size)
{
	sscanf(buf, "%d", &irqtm_check);

	if (irqtm_check && !ITC_INTERVAL)
		vsync_check_count();

	return size;
}
static DEVICE_ATTR(itc, S_IRUGO | S_IWUSR, itc_show, itc_store);

#ifdef CONFIG_OF
#define OF_VIDEOMODE_CELLS 13
/* xres, yres, refresh, clockhz, left, right, top, bottom, hsync, vsync, flags, widthmm, heightmm */
#define DT_FBFLAGS_HSYNC_ACTIVE_HIGH 1
#define DT_FBFLAGS_VSYNC_ACTIVE_HIGH 2
#define DT_FBFLAGS_INTERLACED 0x100
#define DT_FBFLAGS_DOUBLESCAN 0x200

static struct fb_videomode *of_get_video_modes(struct device_node *np, int *num_modes)
{
        u32 width_mm = 0, height_mm = 0;
        u32 clockhz, flags;
        struct fb_videomode *modes, *mode;
        __be32 *timing_prop;
        const char *names_prop;
        int nmodes, len, modelen;

        *num_modes = 0;   /* In case of error exit */
        if (!np)
                return NULL;

        names_prop = of_get_property(np, "linux,mode-names", &len);

        timing_prop = (__be32 *)of_get_property(np, "linux,timing-modes", &len);
        if (!timing_prop)
                return NULL;

        modelen = OF_VIDEOMODE_CELLS * sizeof(__be32);
        if ((len % modelen) != 0) {
                pr_err("Display timing-modes property is the wrong length\n");
                return NULL;
        }
        nmodes = len / modelen;

        modes = kzalloc(nmodes * sizeof(*modes), GFP_KERNEL);
        if (!modes)
                return NULL;
        *num_modes = nmodes;    /* No error exits; set final value of num_modes */
        mode = modes;
        while (nmodes--) {
                if (names_prop && *names_prop) {
                        mode->name = names_prop;
                        names_prop += strlen(names_prop) + 1;
                } else
                        mode->name = NULL;

                mode->xres = be32_to_cpup(timing_prop++);
                mode->yres = be32_to_cpup(timing_prop++);
                mode->refresh = be32_to_cpup(timing_prop++);
                clockhz = be32_to_cpup(timing_prop++);
                mode->left_margin  = be32_to_cpup(timing_prop++);
                mode->right_margin = be32_to_cpup(timing_prop++);
                mode->upper_margin = be32_to_cpup(timing_prop++);
                mode->lower_margin = be32_to_cpup(timing_prop++);
                mode->hsync_len = be32_to_cpup(timing_prop++);
                mode->vsync_len = be32_to_cpup(timing_prop++);
                flags = be32_to_cpup(timing_prop++);
                width_mm = be32_to_cpup(timing_prop++);
                height_mm = be32_to_cpup(timing_prop++);

                mode->pixclock = KHZ2PICOS(clockhz / 1000);

                mode->sync = 0;
                if (flags & DT_FBFLAGS_HSYNC_ACTIVE_HIGH)
                        mode->sync |= FB_SYNC_HOR_HIGH_ACT;
                if (flags & DT_FBFLAGS_VSYNC_ACTIVE_HIGH)
                        mode->sync |= FB_SYNC_VERT_HIGH_ACT;

                mode->vmode = 0;
                if (flags & DT_FBFLAGS_INTERLACED)
                        mode->vmode |= FB_VMODE_INTERLACED;
                if (flags & DT_FBFLAGS_DOUBLESCAN)
                        mode->vmode |= FB_VMODE_DOUBLE;

                mode->flag = 0;

                mode++;
        }

        return modes;
}

static const struct of_device_id pxa168fb_dss_of_match[] = {
        {
                .compatible = "mrvl,pxa168fb",
        },
        {},
};
MODULE_DEVICE_TABLE(of, pxa168fb_dss_of_match);

static struct pxa168fb_mach_info *pxa168fb_dss_dt_get_mi(struct device_node *child)
{
        struct pxa168fb_mach_info *mi;
        u32 propval;
        const char *id;

        mi = kzalloc(sizeof(*mi), GFP_KERNEL);
        if (!mi)
                return NULL;

	mi->device_node = child;

        if(0 == of_property_read_string(child, "model", &id))
                strlcpy(mi->id, id, 16);
        else
                strlcpy(mi->id, "DUMB PANEL", 16);

        mi->modes = of_get_video_modes(child, &mi->num_modes);

        /* Nonzero default values, possibly overridden below */
        mi->pix_fmt = PIX_FMT_RGB565;   /* Default value if property is missing */
	mi->phy_type = 0;
        mi->active = 1;
	mi->mmap = 1;
	mi->spi_ctrl = -1;
	mi->pxa168fb_lcd_power = NULL; 

        /* XXX I need to work out some generic way to describe pixel formats */
        if (0 == of_property_read_u32(child, "lcd-pn-ctrl0-regval", &propval)) {
                mi->pix_fmt = ((propval >> 16) & 0xf) << 1;
                mi->panel_rbswap = (propval & 0x1000);
        }

        if (0 == of_property_read_u32(child, "pin-allocation", &propval))
                mi->io_pad_ctrl = propval;

        if (0 == of_property_read_u32(child, "lcd-dumb-ctrl-regval", &propval)) {
                /* The property value is the verbatim value of the
                 * LCD_DUMB_CTRL register.  There are too many bits
                 * to bother with naming them with individual properties.
                 * This code is sort of the inverse of set_dumb_panel_control();
                 */
                mi->dumb_mode = (propval >> 28) & 0xf;
                mi->gpio_output_data = (propval >> 20) & 0xff;
                mi->gpio_output_mask = (propval >> 12) & 0xff;
                mi->panel_rgb_reverse_lanes = !!(propval & 0x80);
                mi->invert_composite_blank = !!(propval & 0x40);
                mi->invert_pix_val_ena = !!(propval & 0x10);
                mi->invert_pixclock = !!(propval & 0x02);
        }

        if (0 == of_property_read_u32(child, "clock-divider-regval", &propval))
                mi->sclk_div = propval;

        if (0 == of_property_read_u32(child, "sram-size", &propval))
                mi->sram_size = propval;

        if (0 == of_property_read_u32(child, "isr-clear-mask", &propval))
                mi->isr_clear_mask = propval;

        return mi;
}
#else
static inline struct pxa168fb_mach_info *pxav2_get_mi(struct device *dev)
{
        return NULL;
}
#endif


//static void pxa168fb_dss_init_fbs(struct platform_device *pdev)
static int __init pxa168fb_dss_init_devices(void)
{
	struct platform_device *pdev;
        struct pxa168fb_mach_info *mi;
        struct device_node *dss, *child;
	char devname[16];
	int id = 0;

	dss = pxa168fb_dss.pdev->dev.of_node;

	pr_debug("pxa168fb_dss_init_fbs: Enter\n");

	memset(&mach_info, 0, sizeof(mach_info));

	mi = kzalloc(sizeof(*mi), GFP_KERNEL);
        if (!mi) {
		pr_info("pxa168fb_dss_init_fbs: Unable to alloc mi\n");
                return 0;
	}
		
	for_each_child_of_node(dss, child) {
		mi = pxa168fb_dss_dt_get_mi(child);
        	if (mi) {
			/* TV is always display device 1 */
			if (of_device_is_compatible(child, "mrvl,pxa688-hdmi"))
				mach_info.mi[1] = mi;

			if (of_device_is_compatible(child, "mrvl,dumb-panel")) {
				if (mach_info.mi[0])
					mach_info.mi[2] = mi;
				else
					mach_info.mi[0] = mi;
			}

		}
	} 

	for (id = 0; id < 3; id++ ) {
		if (!mach_info.mi[id])
			continue;
		sprintf(&devname[0], "pxa168fb_gfx.%d", id);
		pdev = of_platform_device_create(mach_info.mi[id]->device_node,
						 devname, &pxa168fb_dss.pdev->dev);

		if (!pdev)
			continue;

		pdev->id = id;
		pxa168fb_gfx_init_platform_driver(pdev);

		if (of_device_is_compatible(mach_info.mi[id]->device_node, "mrvl,pxa688-hdmi"))
			pxa688_hdmi_init_platform_driver(pdev);

		sprintf(&devname[0], "pxa168fb_ovly.%d", id);
		pdev = of_platform_device_create(mach_info.mi[id]->device_node,
						 devname, &pxa168fb_dss.pdev->dev);
		if (!pdev)
			continue;

		pdev->id = id;
		pxa168fb_ovly_init_platform_driver(pdev);
	}

	return 0;
}

static int __init pxa168fb_dss_probe(struct platform_device *pdev)
{
	struct resource *res;
	int ret = 0;

	pr_info("pxa168fb_dss_probe\n");

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (res == NULL) {
		dev_err(&pdev->dev, "no IO memory defined\n");
		ret = -ENOENT;
		goto failed_put_clk;
	}

	pxa168fb_dss.clk = clk_get(&pdev->dev, "LCDCLK");
	if (IS_ERR(pxa168fb_dss.clk)) {
		dev_err(&pdev->dev, "unable to get LCDCLK");
		return PTR_ERR(pxa168fb_dss.clk);
	}

	pxa168fb_dss.irq = platform_get_irq(pdev, 0);
	if (pxa168fb_dss.irq < 0) {
		dev_err(&pdev->dev, "no IRQ defined\n");
		ret = -ENOENT;
		goto failed_put_clk;
	}

	pxa168fb_dss.mmio_start = res->start;
	pxa168fb_dss.mmio_len = res->end - res->start + 1;

	/* Map LCD controller registers */
	pxa168fb_dss.reg_base = devm_ioremap_nocache(&pdev->dev, res->start,
					     resource_size(res));
	if (pxa168fb_dss.reg_base == NULL) {
		ret = -ENOMEM;
		goto failed_free_info;
	}

	/* Register irq handler */
	/* Clear the irq status before kernel startup */
	//dss_irq_status_clear(0, 0xFFFFFFFF);

#if defined(CONFIG_CPU_MMP3)
	ret = request_threaded_irq(pxa168fb_dss.irq, pxa168fb_dss_handle_irq,
				   pxa168fb_dss_threaded_handle_irq,
				   IRQF_DISABLED, mi->id, fbi);
#else
	ret = request_irq(pxa168fb_dss.irq, pxa168fb_handle_irq, IRQF_DISABLED,
				 "pxa168fb-dss", &pxa168fb_dss);
#endif
	if (ret < 0) {
		dev_err(&pdev->dev, "unable to request IRQ\n");
		ret = -ENXIO;
		goto failed_free_clk;
	}

	pxa168fb_dss.pdev = pdev;

        /*
         * Disable VT switching during a suspend.
         */
        pm_set_vt_switch(0);

	ret = device_create_file(&pdev->dev, &dev_attr_itc);
	if (ret < 0) {
		pr_err("device attr create fail: %d\n", ret);
		goto failed_free_irq;
	}

        ret = device_create_file(&pdev->dev, &dev_attr_vsync);
        if (ret < 0) {
                pr_err("device attr create fail: %d\n", ret);
                goto failed_free_irq;
        }

	pxa168fb_dss.active = 1;

	return 0;

failed_free_irq:
	free_irq(pxa168fb_dss.irq, 0);
failed_free_clk:
	clk_disable(pxa168fb_dss.clk);
failed_free_info:
	platform_set_drvdata(pdev, NULL);

	if (pxa168fb_dss.reg_base) {
		iounmap(pxa168fb_dss.reg_base);
	}
failed_put_clk:
	clk_put(pxa168fb_dss.clk);
	pr_err("pxa168fb_dss: display subsystem init failed\n");

	return ret;
}

static int __devexit pxa168fb_remove(struct platform_device *pdev)
{
	struct pxa168fb_info *fbi = platform_get_drvdata(pdev);
	struct fb_info *info;
	int irq;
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

	irq = platform_get_irq(pdev, 0);
	free_irq(irq, fbi);

	iounmap(pxa168fb_dss.reg_base);

	clk_disable(pxa168fb_dss.clk);
	clk_put(pxa168fb_dss.clk);

	framebuffer_release(info);

	return 0;
}

static const struct dev_pm_ops pxa168fb_pm_ops = {
#ifdef CONFIG_PM
        .suspend = pxa168fb_dss_suspend,
        .resume = pxa168fb_dss_resume,
#endif
};


static struct platform_driver pxa168fb_dss_driver = {
	.driver		= {
		.name	= "pxa168fb-dss",
		.owner	= THIS_MODULE,
		.of_match_table = pxa168fb_dss_of_match,
	},
//	.probe		= pxa168fb_dss_probe,
	.remove		= __devexit_p(pxa168fb_remove),
};


static int __init pxa168fb_dss_init_platform_driver(void)
{
	return platform_driver_probe(&pxa168fb_dss_driver, pxa168fb_dss_probe);
}

subsys_initcall(pxa168fb_dss_init_platform_driver);

//module_platform_driver(pxa168fb_dss_driver);

static int __init pxa168fb_dss_init(void)
{
	return pxa168fb_dss_init_devices();
}

module_init(pxa168fb_dss_init);

MODULE_AUTHOR("Jon Nettleton <jon@laptop.org>");
MODULE_DESCRIPTION("Display subsystem driver for PXA168");
MODULE_LICENSE("GPL");
