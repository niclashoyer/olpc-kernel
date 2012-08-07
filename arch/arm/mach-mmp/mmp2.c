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

#include "common.h"

#ifndef CONFIG_OF
#define MFPR_VIRT_BASE	(APB_VIRT_BASE + 0x1e000)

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

	MFP_ADDR_X(TWSI1_SCL, TWSI1_SDA, 0x140),
	MFP_ADDR_X(TWSI4_SCL, TWSI4_SDA, 0x2bc),

	MFP_ADDR(PMIC_INT, 0x2c4),
	MFP_ADDR(CLK_REQ, 0x160),

	MFP_ADDR_END,
};
#endif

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

struct platform_device mmp_audio_device = {
	.name	= "olpc-xo-1-75-audio",
	.id	= -1,
};

#ifdef CONFIG_SND_MMP3_SOC
#define AUDIO_SSPA_ADDRESS 0xc0ffdc00
#define AUDIO_PCM_ADDRESS 0xc0ffd800
#define AUDIO_PCM1_ADDRESS 0xc0ffd900
#else
#define AUDIO_SSPA_ADDRESS 0xd42a0c00
#define AUDIO_PCM_ADDRESS 0xd42a0800
#define AUDIO_PCM1_ADDRESS 0xd42a0900
#endif

MMP2_DEVICE(sspa, "mmp-sspa-dai", 0, NONE, AUDIO_SSPA_ADDRESS, 0x100);
MMP2_DEVICE(pcmaudio0, "mmp2-pcm-audio", 0, DMA_RIQ, AUDIO_PCM_ADDRESS, 0x100);
//MMP2_DEVICE(pcmaudio1, "mmp2-pcm-audio", 1, DMA_RIQ, , 0x100);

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
	pxa_register_device(&mmp2_device_pcmaudio0, NULL, 0);
	// pxa_register_device(&mmp2_device_pcmaudio1, NULL, 0);
	pxa_register_device(&mmp2_device_sspa, NULL, 0);
	platform_device_register(&mmp_audio_device);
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

static struct sram_platdata mmp2_asram_platdata = {
	.pool_name	= "asram",
	.granularity	= SRAM_GRANULARITY,
};

