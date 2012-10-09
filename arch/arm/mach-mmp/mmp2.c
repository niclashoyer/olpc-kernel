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
#include <linux/err.h>

#ifdef CONFIG_CACHE_TAUROS2
#include <asm/hardware/cache-tauros2.h>
#endif
#ifdef CONFIG_CACHE_L2X0
#include <asm/hardware/cache-l2x0.h>
#endif

#include <asm/mach/time.h>
#include <mach/addr-map.h>
#include <mach/regs-apbc.h>
#include <mach/regs-apmu.h>
#include <mach/cputype.h>
#include <mach/irqs.h>
#include <mach/dma.h>
#include <mach/mfp.h>
#include <mach/devices.h>
#include <mach/mmp2.h>
#include <linux/dma-mapping.h>
#include <linux/platform_data/mmp_audio.h>

#include "common.h"
#include "clock.h"
#define CONFIG_SND_MMP3_SOC

void mmp2_clear_pmic_int(void)
{
	void __iomem *mfpr_pmic;
	unsigned long data;

	mfpr_pmic = APB_VIRT_BASE + 0x1e000 + 0x2c4;
	data = __raw_readl(mfpr_pmic);
	__raw_writel(data | (1 << 6), mfpr_pmic);
	__raw_writel(data, mfpr_pmic);
}

#ifndef CONFIG_OF
void __init mmp2_init_irq(void)
{
	mmp2_init_icu();
}
#endif

#ifdef CONFIG_CACHE_L2X0
static void mmp2_init_l2x0(void)
{
	void __iomem *l2x0_base = ioremap(SL2C_PHYS_BASE, SZ_4K);
	if (IS_ERR(l2x0_base)) {
		printk(KERN_ERR "L2 map failed %ld\n", PTR_ERR(l2x0_base));
	} else {
		/* Auxiliary Control:
		   TODO: According to the manual, this register should be
		   	written in secure access, we may need to move the
		   	configuration in early stage of boot if TZ enabled

		   [ 0.. 2]     cycles of latency of data RAM read
		   [ 3.. 5]     cycles of latency of data RAM write
		   [ 6.. 8]     cycles of latency of tag RAM
		   [ 9..11]     cycles of latency of dirty RAM
		   [12]         exclusive cache op, 0:disable,1:enable
		   [13..16]     associativity
		   [17..19]     way-size
		   [20]         event monitor bus enable
		   [21]         parity enable
		   [22]         shared attribute override enable
		   [23..24]     force write allocate
		   		0: use AWCACHE
		   		1: force no WA
		   		2: force WA on
		   		3: internal mapped
		   [25]         reserved, SBO/RAO
		   [26]         Non-secure lockdown enable
		   [27]         Non-secure interrupt access enable
		   [28..31]     reserved, SBZ
		*/
		/*
		  force NO WA, for A0 memory performance, bug in WA
		  64KB way-size
		  clear bit[16] to make sure l2x0_init call take it as 8-way
		*/
		l2x0_init(l2x0_base, 0x00860000, 0xE200FFFF);
	}
}
#endif

static int __init mmp2_init(void)
{
	if (cpu_is_mmp2()) {
#ifdef CONFIG_CACHE_TAUROS2
		tauros2_init();
#endif
#ifdef CONFIG_CACHE_L2X0
		mmp2_init_l2x0();
#endif
#ifndef CONFIG_OF
		mfp_init_base(MFPR_VIRT_BASE);
		mfp_init_addr(mmp2_addr_map);
#endif
		pxa_init_dma(IRQ_MMP2_DMA_RIQ, 16);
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

MMP2_DEVICE(twsi1, "pxa2xx-i2c", 0, TWSI1, 0xd4011000, 0x70);
