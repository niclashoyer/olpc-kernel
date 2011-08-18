/*
 * linux/arch/arm/mach-mmp/mmp2.c
 *
 * code name MMP2
 *
 * Copyright (C) 2009 Marvell International Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/syscore_ops.h>
#include <linux/interrupt.h>
#include <linux/clk.h>
#include <linux/delay.h>

#include <asm/hardware/cache-tauros2.h>

#include <asm/mach/time.h>
#include <mach/addr-map.h>
#include <mach/regs-apbc.h>
#include <mach/regs-apmu.h>
#include <mach/cputype.h>
#include <mach/irqs.h>
#include <mach/dma.h>
#include <mach/mfp.h>
#include <mach/gpio.h>
#include <mach/devices.h>
#include <mach/mmp2.h>

#include "common.h"
#include "clock.h"

#define MFPR_VIRT_BASE	(APB_VIRT_BASE + 0x1e000)

#define APMASK(i)	(GPIO_REGS_VIRT + BANK_OFF(i) + 0x9c)

#define MPMU_VIRT_BASE  (APB_VIRT_BASE + 0x50000)
#define MPMU_REG(off)   (MPMU_VIRT_BASE + (off))
#define MPMU_PLL2_CTRL1 MPMU_REG(0x0414)

static struct mfp_addr_map mmp2_addr_map[] __initdata = {

	MFP_ADDR_X(GPIO0, GPIO58, 0x54),
	MFP_ADDR_X(GPIO59, GPIO73, 0x280),
	MFP_ADDR_X(GPIO74, GPIO101, 0x170),

	MFP_ADDR(GPIO102, 0x0),
	MFP_ADDR(GPIO103, 0x4),
	MFP_ADDR(GPIO104, 0x1fc),
	MFP_ADDR(GPIO105, 0x1f8),
	MFP_ADDR(GPIO106, 0x1f4),
	MFP_ADDR(GPIO107, 0x1f0),
	MFP_ADDR(GPIO108, 0x21c),
	MFP_ADDR(GPIO109, 0x218),
	MFP_ADDR(GPIO110, 0x214),
	MFP_ADDR(GPIO111, 0x200),
	MFP_ADDR(GPIO112, 0x244),
	MFP_ADDR(GPIO113, 0x25c),
	MFP_ADDR(GPIO114, 0x164),
	MFP_ADDR_X(GPIO115, GPIO122, 0x260),

	MFP_ADDR(GPIO123, 0x148),
	MFP_ADDR_X(GPIO124, GPIO141, 0xc),

	MFP_ADDR(GPIO142, 0x8),
	MFP_ADDR_X(GPIO143, GPIO151, 0x220),
	MFP_ADDR_X(GPIO152, GPIO153, 0x248),
	MFP_ADDR_X(GPIO154, GPIO155, 0x254),
	MFP_ADDR_X(GPIO156, GPIO159, 0x14c),

	MFP_ADDR(GPIO160, 0x250),
	MFP_ADDR(GPIO161, 0x210),
	MFP_ADDR(GPIO162, 0x20c),
	MFP_ADDR(GPIO163, 0x208),
	MFP_ADDR(GPIO164, 0x204),
	MFP_ADDR(GPIO165, 0x1ec),
	MFP_ADDR(GPIO166, 0x1e8),
	MFP_ADDR(GPIO167, 0x1e4),
	MFP_ADDR(GPIO168, 0x1e0),

	MFP_ADDR_X(TWSI4_SCL, TWSI4_SDA, 0x2bc),

	MFP_ADDR(PMIC_INT, 0x2c4),
	MFP_ADDR(G_CLK_REQ, 0x160),

	MFP_ADDR_END,
};

void mmp2_clear_pmic_int(void)
{
	unsigned long mfpr_pmic, data;

	mfpr_pmic = APB_VIRT_BASE + 0x1e000 + 0x2c4;
	data = __raw_readl(mfpr_pmic);
	__raw_writel(data | (1 << 6), mfpr_pmic);
	__raw_writel(data, mfpr_pmic);
}

static int mmp2_set_wake(struct irq_data *d, unsigned int on)
{
	printk(KERN_DEBUG "useless call to mmp2_set_wake(%d, %d)\n", d->irq, on);
	return 0;
}
static int mmp2_gpio_set_wake(struct irq_data *d, unsigned int on) {
	printk(KERN_DEBUG "useless call to mmp2_gpio_set_wake(%d, %d)\n", d->irq, on);
	return 0;
}

static void __init mmp2_init_gpio(void)
{
	int i;

	/* enable GPIO clock */
	__raw_writel(APBC_APBCLK | APBC_FNCLK, APBC_MMP2_GPIO);

	/* unmask GPIO edge detection for all 6 banks -- APMASKx */
	for (i = 0; i < 6; i++)
		__raw_writel(0xffffffff, APMASK(i));

	pxa_init_gpio(IRQ_MMP2_GPIO, 0, 167, mmp2_gpio_set_wake);
}

extern struct syscore_ops pxa_gpio_syscore_ops;

void __init mmp2_init_irq(void)
{
	mmp2_init_icu(&mmp2_set_wake);
	mmp2_init_gpio();
	register_syscore_ops(&pxa_gpio_syscore_ops);
}

static void gc800_clk_enable(struct clk *clk)
{
	u32 tmp;

    tmp = __raw_readl(clk->clk_rst);
    tmp &= ~(0xf<<4);
    if(!cpu_is_mmp2_z0() && !cpu_is_mmp2_z1()){
        /* FIXME enable OTG PHY clock to feed GC
         * for now we rely on OFW to set this up
         */
        // clk_enable(&clk_usb_phy);
        tmp |= ((2<<4) | (1<<6));
        tmp |= ((1<<12) | (1<<14));
        printk(KERN_DEBUG "Bus Clock: USB PLL 480MHz\n");
        printk(KERN_DEBUG "GC Controller Clock: USB PLL 480MHz\n");
    }else{
        u32 pll2_speed;
        pll2_speed = __raw_readl(MPMU_PLL2_CTRL1);
        printk(KERN_DEBUG "GC800: PLL 0x%8x \n", pll2_speed);
        pll2_speed = (pll2_speed >> 6) & 0x1f;
        if(pll2_speed >= 0x10){/*PLL2 >= 650MHz*/
            if(pll2_speed <= 0x13){ /*PLL2 <= 811MHz*/
                if(cpu_is_mmp2_z0()){
                    tmp |= ((3<<4) | (3<<6));
                    printk(KERN_DEBUG "Bus Clock: PLL2/2\n");
                    printk(KERN_DEBUG "GC Controller Clock: PLL2/2\n");
                }else{
                    tmp |= ((0<<4) | (0<<6));
                    printk(KERN_DEBUG "Bus Clock: PLL1/4\n");
                    printk(KERN_DEBUG "GC Controller Clock: PLL1/2\n");
                }
            }else{/*PLL2 >= 811MHz*/
                if(cpu_is_mmp2_z0() || cpu_is_mmp2_z1()){
                    tmp |= ((3<<4) | (3<<6));
                    printk(KERN_DEBUG "Bus Clock: PLL2/2\n");
                    printk(KERN_DEBUG "GC Controller Clock: PLL2/2\n");
                }else{
                    tmp |= ((2<<4) | (3<<6));
                    printk(KERN_DEBUG "Bus Clock: PLL2/3\n");
                    printk(KERN_DEBUG "GC Controller Clock: PLL2/2\n");
                }
            }
        }else if(pll2_speed >= 0xa){/*PLL2: 403MHz~650MHz*/
            if(cpu_is_mmp2_z0() || cpu_is_mmp2_z1()){
                tmp |= ((3<<4) | (2<<6));
                printk(KERN_DEBUG "Bus Clock: PLL2/2\n");
                printk(KERN_DEBUG "GC Controller Clock: PLL2\n");
            }else{
                tmp |= ((3<<4) | (2<<6));
                printk(KERN_DEBUG "Bus Clock: PLL2\n");
                printk(KERN_DEBUG "GC Controller Clock: PLL2\n");
            }
        }else{/*PLL2 <= 403MHz*/
            if(cpu_is_mmp2_z0()){
                tmp |= ((2<<4) | (2<<6));
                printk(KERN_DEBUG "Bus Clock: PLL2\n");
                printk(KERN_DEBUG "GC Controller Clock: PLL2\n");
            }else{
                tmp |= ((0<<4) | (0<<6));
                printk(KERN_DEBUG "Bus Clock: PLL1/4\n");
                printk(KERN_DEBUG "GC Controller Clock: PLL1/2\n");
            }
        }
    }

    tmp |= (3<<9);
    __raw_writel(tmp, clk->clk_rst);

    tmp |= ((1<<3) | (1<<2));
    __raw_writel(tmp, clk->clk_rst);

    udelay(150);

    tmp |= (1<<8);
    __raw_writel(tmp, clk->clk_rst);

    udelay(1);
    if(!cpu_is_mmp2_z0() && !cpu_is_mmp2_z1()) {
        if((tmp & (1<<15)) == 0){
            tmp |= (1<<15);
            __raw_writel(tmp, clk->clk_rst);
        }
    }

    tmp |= (1<<0);
    __raw_writel(tmp, clk->clk_rst);

    udelay(100);

    tmp |= (1<<1);
    __raw_writel(tmp, clk->clk_rst);
    udelay(100);
}

static void gc800_clk_disable(struct clk *clk)
{
	u32 tmp;

    tmp = __raw_readl(clk->clk_rst);
    tmp &= ~(1<<0);
    __raw_writel(tmp, clk->clk_rst);

    tmp &= ~(1<<1);
    __raw_writel(tmp, clk->clk_rst);

    tmp &= ~(1<<8);
    __raw_writel(tmp, clk->clk_rst);

    tmp &= ~((1<<2) | (1<<3));
    __raw_writel(tmp, clk->clk_rst);

    tmp &= ~(3<<9);
    __raw_writel(tmp, clk->clk_rst);

    /* FIXME disable OTG PHY clock?
     * again we need to work this out
     */
    // clk_disable(&clk_usb_phy);
}

static int gc800_clk_setrate(struct clk *clk, unsigned long target_rate)
{
	return 0;
}

static unsigned long gc800_clk_getrate(struct clk *clk)
{
	return 520000000;
}

struct clkops gc800_clk_ops = {
	.enable		= gc800_clk_enable,
	.disable	= gc800_clk_disable,
	.setrate	= gc800_clk_setrate,
	.getrate	= gc800_clk_getrate,
};

static void rtc_clk_enable(struct clk *clk)
{
	uint32_t clk_rst;

	clk_rst = APBC_APBCLK | APBC_FNCLK | APBC_FNCLKSEL(clk->fnclksel);
	clk_rst |= 1 << 7;
	__raw_writel(clk_rst, clk->clk_rst);
}

static void rtc_clk_disable(struct clk *clk)
{
	__raw_writel(0, clk->clk_rst);
}

struct clkops rtc_clk_ops = {
	.enable		= rtc_clk_enable,
	.disable	= rtc_clk_disable,
};

static void sdhc_clk_enable(struct clk *clk)
{
	uint32_t clk_rst;

	clk_rst  =  __raw_readl(clk->clk_rst);
	clk_rst |= clk->enable_val;
	__raw_writel(clk_rst, clk->clk_rst);
}

static void sdhc_clk_disable(struct clk *clk)
{
	uint32_t clk_rst;

	clk_rst  =  __raw_readl(clk->clk_rst);
	clk_rst &= ~clk->enable_val;
	__raw_writel(clk_rst, clk->clk_rst);
}

struct clkops sdhc_clk_ops = {
	.enable		= sdhc_clk_enable,
	.disable	= sdhc_clk_disable,
};

/* APB peripheral clocks */
static APBC_CLK(uart1, MMP2_UART1, 1, 26000000);
static APBC_CLK(uart2, MMP2_UART2, 1, 26000000);
static APBC_CLK(uart3, MMP2_UART3, 1, 26000000);
static APBC_CLK(uart4, MMP2_UART4, 1, 26000000);
static APBC_CLK(twsi1, MMP2_TWSI1, 0, 26000000);
static APBC_CLK(twsi2, MMP2_TWSI2, 0, 26000000);
static APBC_CLK(twsi3, MMP2_TWSI3, 0, 26000000);
static APBC_CLK(twsi4, MMP2_TWSI4, 0, 26000000);
static APBC_CLK(twsi5, MMP2_TWSI5, 0, 26000000);
static APBC_CLK(twsi6, MMP2_TWSI6, 0, 26000000);

static APMU_CLK(nand, NAND, 0xbf, 100000000);
static APBC_CLK_OPS(rtc, MMP2_RTC, 0, 32768, &rtc_clk_ops);
static APMU_CLK_OPS(sdh0, SDH0, 480000000, &sdhc_clk_ops);
static APMU_CLK_OPS(sdh1, SDH1, 480000000, &sdhc_clk_ops);
static APMU_CLK_OPS(sdh2, SDH2, 480000000, &sdhc_clk_ops);
static APMU_CLK_OPS(sdh3, SDH3, 480000000, &sdhc_clk_ops);

/* 400MHz, HCLK, CLK, AXICLK */
static APMU_CLK(lcd, LCD, 0x71b, 400000000);

static APMU_CLK_OPS(gc, GC, 0, &gc800_clk_ops);

static struct clk_lookup mmp2_clkregs[] = {
	INIT_CLKREG(&clk_uart1, "pxa2xx-uart.0", NULL),
	INIT_CLKREG(&clk_uart2, "pxa2xx-uart.1", NULL),
	INIT_CLKREG(&clk_uart3, "pxa2xx-uart.2", NULL),
	INIT_CLKREG(&clk_uart4, "pxa2xx-uart.3", NULL),
	INIT_CLKREG(&clk_twsi1, "pxa2xx-i2c.0", NULL),
	INIT_CLKREG(&clk_twsi2, "pxa2xx-i2c.1", NULL),
	INIT_CLKREG(&clk_twsi3, "pxa2xx-i2c.2", NULL),
	INIT_CLKREG(&clk_twsi4, "pxa2xx-i2c.3", NULL),
	INIT_CLKREG(&clk_twsi5, "pxa2xx-i2c.4", NULL),
	INIT_CLKREG(&clk_twsi6, "pxa2xx-i2c.5", NULL),
	INIT_CLKREG(&clk_nand, "pxa3xx-nand", NULL),
	INIT_CLKREG(&clk_rtc, "mmp-rtc", NULL),
	INIT_CLKREG(&clk_sdh0, "sdhci-pxa.0", "PXA-SDHCLK"),
	INIT_CLKREG(&clk_sdh1, "sdhci-pxa.1", "PXA-SDHCLK"),
	INIT_CLKREG(&clk_sdh2, "sdhci-pxa.2", "PXA-SDHCLK"),
	INIT_CLKREG(&clk_sdh3, "sdhci-pxa.3", "PXA-SDHCLK"),
	INIT_CLKREG(&clk_lcd, "pxa168-fb.0", "LCDCLK"),
	INIT_CLKREG(&clk_gc, NULL, "GCCLK"),
};

static struct resource mmp2_resource_rtc[] = {
	[0] = {
		.start  = 0xd4010000,
		.end    = 0xd40100ff,
		.flags  = IORESOURCE_MEM,
	},
	[1] = {
		.start  = IRQ_MMP2_RTC,
		.end    = IRQ_MMP2_RTC,
		.flags  = IORESOURCE_IRQ,
		.name   = "RTC_1HZ",
	},
	[2] = {
		.start  = IRQ_MMP2_RTC_ALARM,
		.end    = IRQ_MMP2_RTC_ALARM,
		.flags  = IORESOURCE_IRQ,
		.name   = "RTC_ALARM",
	},
};

struct platform_device mmp2_device_rtc = {
	.name           = "mmp-rtc",
	.id             = -1,
	.resource       = mmp2_resource_rtc,
	.num_resources  = ARRAY_SIZE(mmp2_resource_rtc),
};

int u2o_phy_init(u32 base);

static int __init mmp2_init(void)
{
	if (cpu_is_mmp2()) {
#ifdef CONFIG_CACHE_TAUROS2
		tauros2_init();
#endif
		mfp_init_base(MFPR_VIRT_BASE);
		mfp_init_addr(mmp2_addr_map);
		clkdev_add_table(ARRAY_AND_SIZE(mmp2_clkregs));

		/*
		 * Enable USB AXI clock.
		 */
		writel(1, AXI_VIRT_BASE + 0x8285c);
		udelay(1);
		writel(9, AXI_VIRT_BASE + 0x8285c);
		udelay(1);

		u2o_phy_init(AXI_VIRT_BASE + 0x07000);

		/*
		 * Enable audio unit power and clock.
		 */
		writel(0x600, AXI_VIRT_BASE + 0x8290c);
		udelay(10);
		writel(0x610, AXI_VIRT_BASE + 0x8290c);
		udelay(10);
		writel(0x710, AXI_VIRT_BASE + 0x8290c);
		udelay(10);
		writel(0x712, AXI_VIRT_BASE + 0x8290c);

		/* Enable the graphics clock */
		clk_enable(clk_get(NULL, "GCCLK"));
	}

	return 0;
}
postcore_initcall(mmp2_init);

static void __init mmp2_timer_init(void)
{
	unsigned long clk_rst;

	__raw_writel(APBC_APBCLK | APBC_RST, APBC_MMP2_TIMERS);

	/*
	 * enable bus/functional clock, enable 6.5MHz (divider 4),
	 * release reset
	 */
	clk_rst = APBC_APBCLK | APBC_FNCLK | APBC_FNCLKSEL(1);
	__raw_writel(clk_rst, APBC_MMP2_TIMERS);

	timer_init(IRQ_MMP2_TIMER1);
}

struct sys_timer mmp2_timer = {
	.init	= mmp2_timer_init,
};

/* on-chip devices */
MMP2_DEVICE(uart1, "pxa2xx-uart", 0, UART1, 0xd4030000, 0x30, 4, 5);
MMP2_DEVICE(uart2, "pxa2xx-uart", 1, UART2, 0xd4017000, 0x30, 20, 21);
MMP2_DEVICE(uart3, "pxa2xx-uart", 2, UART3, 0xd4018000, 0x30, 22, 23);
MMP2_DEVICE(uart4, "pxa2xx-uart", 3, UART4, 0xd4016000, 0x30, 18, 19);
MMP2_DEVICE(twsi1, "pxa2xx-i2c", 0, TWSI1, 0xd4011000, 0x70);
MMP2_DEVICE(twsi2, "pxa2xx-i2c", 1, TWSI2, 0xd4031000, 0x70);
MMP2_DEVICE(twsi3, "pxa2xx-i2c", 2, TWSI3, 0xd4032000, 0x70);
MMP2_DEVICE(twsi4, "pxa2xx-i2c", 3, TWSI4, 0xd4033000, 0x70);
MMP2_DEVICE(twsi5, "pxa2xx-i2c", 4, TWSI5, 0xd4033800, 0x70);
MMP2_DEVICE(twsi6, "pxa2xx-i2c", 5, TWSI6, 0xd4034000, 0x70);
MMP2_DEVICE(nand, "pxa3xx-nand", -1, NAND, 0xd4283000, 0x100, 28, 29);
MMP2_DEVICE(sdh0, "sdhci-pxa", 0, MMC, 0xd4280000, 0x120);
MMP2_DEVICE(sdh1, "sdhci-pxa", 1, MMC2, 0xd4280800, 0x120);
MMP2_DEVICE(sdh2, "sdhci-pxa", 2, MMC3, 0xd4281000, 0x120);
MMP2_DEVICE(sdh3, "sdhci-pxa", 3, MMC4, 0xd4281800, 0x120);
MMP2_DEVICE(fb, "pxa168-fb", 0, LCD, 0xd420b000, 0x400);
MMP2_DEVICE(i2s0, "mmp2-i2s", 0, NONE, 0xd42a0c00, 0x100);
MMP2_DEVICE(i2s1, "mmp2-i2s", 1, NONE, 0xd42a0d00, 0x100);
MMP2_DEVICE(pcmaudio0, "mmp2-pcm-audio", 0, DMA_RIQ, 0xd42a0800, 0x100);
MMP2_DEVICE(pcmaudio1, "mmp2-pcm-audio", 1, DMA_RIQ, 0xd42a0900, 0x100);
MMP2_DEVICE(vsram, "vsram", -1, NONE, 0xd1021000, 0x7000);
