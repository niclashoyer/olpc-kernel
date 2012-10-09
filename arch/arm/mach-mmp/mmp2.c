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

#ifdef CONFIG_SND_MMP3_SOC
#define AUDIO_SSPA_ADDRESS 0xc0ffdc00
#define AUDIO_PCM_ADDRESS 0xc0ffd800
#define AUDIO_PCM1_ADDRESS 0xc0ffd900
#else
#define AUDIO_SSPA_ADDRESS 0xd42a0c00
#define AUDIO_PCM_ADDRESS 0xd42a0800
#define AUDIO_PCM1_ADDRESS 0xd42a0900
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

#ifdef CONFIG_SND_MMP3_SOC
static struct resource mmp2_resource_adma0[] = {
	{
		.start	= 0xc0ffd800,
		.end	= 0xc0ffd8ff,
		.flags	= IORESOURCE_MEM,
	}, {
	        .start	= 47,
		.end	= 47,
		.flags	= IORESOURCE_IRQ,
	},
};

static struct resource mmp2_resource_adma1[] = {
	{
		.start	= 0xc0ffd900,
		.end	= 0xc0ffd9ff,
		.flags	= IORESOURCE_MEM,
	}, {
		.start	= 48, 
		.end	= 48, 
		.flags	= IORESOURCE_IRQ,
	},
};

static struct resource mmp2_resource_sspa1[] = {
	{
		.start	= 0xc0ffdc00,
		.end	= 0xc0ffdcaf,
		.flags	= IORESOURCE_MEM,
	},
};

static struct resource mmp2_resource_sspa2[] = {
	{
		.start	= 0xc0ffdd00,
		.end	= 0xc0ffddaf,
		.flags	= IORESOURCE_MEM,
	},
};

MMP2_DEVICE(asram, "asram", -1, NONE, 0xd1030000, 0x8000);

#else // mmp2
static struct resource mmp2_resource_adma0[] = {
	{
		.start	= 0xd42a0800,
		.end	= 0xd42a08ff,
		.flags	= IORESOURCE_MEM,
	}, {
	        .start	= 47,
		.end	= 47, //IRQ_DMA(19),
		.flags	= IORESOURCE_IRQ,
	},
};

static struct resource mmp2_resource_adma1[] = {
	{
		.start	= 0xd42a0900,
		.end	= 0xd42a09ff,
		.flags	= IORESOURCE_MEM,
	}, {
		.start	= 48, 
		.end	= 48, 
		.flags	= IORESOURCE_IRQ,
	},
};

static struct resource mmp2_resource_sspa1[] = {
	{
		.start	= 0xd42a0c00,
		.end	= 0xd42a0caf,
		.flags	= IORESOURCE_MEM,
	},
};

static struct resource mmp2_resource_sspa2[] = {
	{
		.start	= 0xd42a0d00,
		.end	= 0xd42a0daf,
		.flags	= IORESOURCE_MEM,
	},
};
MMP2_DEVICE(asram, "asram", -1, NONE, 0xe0000000, 0x4000);
#endif

struct platform_device mmp2_device_adma0 = {
	.name		= "mmp-adma",
	.id		= 0,
	.num_resources	= ARRAY_SIZE(mmp2_resource_adma0),
	.resource	= mmp2_resource_adma0,
	.dev		= {
		.coherent_dma_mask = DMA_BIT_MASK(64),
	},
};

struct platform_device mmp2_device_adma1 = {
	.name		= "mmp-adma",
	.id		= 1,
	.num_resources	= ARRAY_SIZE(mmp2_resource_adma1),
	.resource	= mmp2_resource_adma1,
	.dev		= {
		.coherent_dma_mask = DMA_BIT_MASK(64),
	},
};

struct platform_device mmp_device_asoc_sspa1 = {
	.name		= "mmp-sspa-dai",
	.id		= 0,
	.num_resources	= ARRAY_SIZE(mmp2_resource_sspa1),
	.resource	= mmp2_resource_sspa1,
};

struct platform_device mmp_device_asoc_sspa2 = {
	.name		= "mmp-sspa-dai",
	.id		= 1,
	.num_resources	= ARRAY_SIZE(mmp2_resource_sspa2),
	.resource	= mmp2_resource_sspa2,
};

static struct resource mmp2_resource_pcm_audio[] = {
	 {
		 /* play back dma */
		.name	= "mmp-adma",
		.start	= 0,
		.flags	= IORESOURCE_DMA,
	},
	 {
		 /* record dma */
		.name	= "mmp-adma",
		.start	= 1,
		.flags	= IORESOURCE_DMA,
	},
};

static struct mmp_audio_platdata mmp_audio_pdata = {
	.period_max_capture = 2048,
	.buffer_max_capture = 4096,
	.period_max_playback = 2048,
	.buffer_max_playback = 4096,
};

struct platform_device mmp_device_asoc_platform = {
	.name		= "mmp-pcm-audio",
	.id		= -1,
	.num_resources	= ARRAY_SIZE(mmp2_resource_pcm_audio),
	.resource	= mmp2_resource_pcm_audio,
	.dev = {
		.platform_data  = &mmp_audio_pdata,
	},
};

struct platform_device mmp_audio_device = {
	.name	= "olpc-xo-1-75-audio",
	.id	= -1,
};

static struct sram_platdata mmp2_asram_platdata = {
	.pool_name	= "asram",
	.granularity	= SRAM_GRANULARITY,
};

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
		//		clkdev_add_table(ARRAY_AND_SIZE(mmp2_clkregs));
	}

	platform_device_register(&mmp_audio_device);

	pxa_register_device(&mmp2_device_asram, &mmp2_asram_platdata, sizeof(mmp2_asram_platdata));

	platform_device_register(&mmp2_device_adma0);
	platform_device_register(&mmp2_device_adma1);
	platform_device_register(&mmp_device_asoc_sspa1);
	platform_device_register(&mmp_device_asoc_sspa2);

	platform_device_register(&mmp_device_asoc_platform);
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


MMP2_DEVICE(twsi1, "pxa2xx-i2c", 0, TWSI1, 0xd4011000, 0x70);
