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
#include <linux/memblock.h>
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
#include <mach/regs-ciu.h>
#include <mach/cputype.h>
#include <mach/irqs.h>
#include <mach/dma.h>
#include <mach/mfp.h>
#include <mach/devices.h>
#include <mach/mmp2.h>
#include <linux/dma-mapping.h>
#include <linux/platform_data/mmp_audio.h>

#if defined(CONFIG_ION_MMP)
#include <linux/ion.h>
#endif

#include "common.h"
#include "clock.h"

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
		l2x0_init(l2x0_base, 0x30860000, 0xC200FFFF);
	}
}
#endif

#define DMCU_REG(mcu, x) (DMCU_VIRT_BASE + ((mcu) * 0x10000) + (x))
#define DMCU0_PORT_PRIORITY_VA DMCU_REG(0, 0x140)
#define DMCU1_PORT_PRIORITY_VA DMCU_REG(1, 0x140)
/* raise display related DDR ports to critical with low latency requirement*/
#define DEFAULT_DDR_PORT_PRI (0xff003030)

static void mmp3_fabric_ddr_config(void)
{
        u32  regval;

        /* fabric dynamic clock gating */
        regval = __raw_readl(CIU_FABRIC_CKGT_CTRL0);
        regval &= ~(0xFE00AAAA);        /* clear reserved bits */
                                        /* [31:25] reserved*/
        regval &= ~(0x1 << 24);         /*Fab11 aclk, VMETA AXI*/
        regval &= ~(0x1 << 23);         /*Fab9 aclk, MDMA/VDMA*/
        regval &= ~(0x7f << 16);        /*MC1x2 fabrics*/
                                        /* 15, reserved*/
        regval &= ~(0x1 << 14);         /*fabric2 aclk, LCD/FE/IRE/Fabric5*/
                                        /* 13, reserved*/
        /* disable DCG on fabric 3, JIRA:MMP3-1586 */
        regval |= (0x1 << 12);          /*fabric3 aclk3, ISP/CCIC/Fabric4*/
                                        /* 11, reserved*/
        regval &= ~(0x1 << 10);         /*fabric1 aclk2, PJ/SP/APB/AHB*/
                                        /* 9, reserved*/
        regval &= ~(0x1 << 8);          /*fabric4 aclk, USB/SD/NFC/SMC*/
                                        /* 7, reserved*/
        regval &= ~(0x1 << 6);          /*fabric4 aclk2, USB/SD/NFC/SMC*/
                                        /* 5, reserved*/
        regval &= ~(0x1 << 4);          /*fabric10 aclk, USB/SD/NFC/SMC*/
                                        /* 3, reserved*/
        regval &= ~(0x1 << 2);          /*fabric10 aclk2, USB/SD/NFC/SMC*/
                                        /* 1, reserved*/
        regval &= ~(0x1 << 0);          /*fabric5 aclk5, HSI/SPMI/SLIMBUS0*/
        __raw_writel(regval, CIU_FABRIC_CKGT_CTRL0);

        regval = __raw_readl(CIU_FABRIC_CKGT_CTRL1);
        regval &= ~(0xFFFFFFFC);        /* clear reserved bits */
                                        /* [31:2] reserved*/
        regval &= ~(0x1 << 1);          /*audio fabric*/
        regval &= ~(0x1 << 0);          /*DDR P5*/
        __raw_writel(regval, CIU_FABRIC_CKGT_CTRL1);

        regval = __raw_readl(CIU_FABRIC_CKGT_CTRL2);
        regval &= ~(0xFFFFFFFE);        /* clear reserved bits */
                                        /* [31:1] reserved*/
        regval &= ~(0x1 << 0);          /*GC Fabric*/
        __raw_writel(regval, CIU_FABRIC_CKGT_CTRL2);

        dsb();
        pr_info("%s: 0x%08x, 0x%08x, 0x%08x\n", __func__
                , __raw_readl(CIU_FABRIC_CKGT_CTRL0)
                , __raw_readl(CIU_FABRIC_CKGT_CTRL1)
                , __raw_readl(CIU_FABRIC_CKGT_CTRL2)
                );

        /* update priority*/
        pr_info("%s: DDR interleave size %d KB\n", __func__
                , ciu_ddr_ilv_size()/1024);
        if (ciu_ddr_ilv_on()) {
                __raw_writel(DEFAULT_DDR_PORT_PRI, DMCU0_PORT_PRIORITY_VA);
                __raw_writel(DEFAULT_DDR_PORT_PRI, DMCU1_PORT_PRIORITY_VA);
                pr_info("%s: DDR Port Priority %x, %x\n", __func__
                        , __raw_readl(DMCU0_PORT_PRIORITY_VA)
                        , __raw_readl(DMCU1_PORT_PRIORITY_VA)
                        );
        } else {
                __raw_writel(DEFAULT_DDR_PORT_PRI, DMCU0_PORT_PRIORITY_VA);
                pr_info("%s: DDR Port Priority %x\n", __func__
                        , __raw_readl(DMCU0_PORT_PRIORITY_VA));

                /* make sure 2nd MC is off */
                regval = __raw_readl(APMU_BUS);
                regval &= ~(1u << 1);
                __raw_writel(regval, APMU_BUS);

                /* force 2nd MC clock generating block to be clock gated*/
                regval = __raw_readl(APMU_REG(0x40));
                regval &= ~(3u << 18);
                regval |= (1u << 18);
                __raw_writel(regval, APMU_REG(0x40));
        }

        dsb();

}

#if defined(CONFIG_ION_MMP)
struct ion_platform_heap mmp2_ion_heaps[] = {
	/* [0] = { */
		/* .type = ION_HEAP_TYPE_DMA, */
		/* .id = ION_HEAP_TYPE_DMA, */
		/* .name = "ion-cma-heap-1", */
		/* .base = 0, */
		/* .size = 0, */
	/* }, */

    // 64M reserved for all ion memory usage
    [0] = {
        .type	= ION_HEAP_TYPE_CARVEOUT,
        .id	= ION_HEAP_TYPE_CARVEOUT,
        .name	= "carveout_heap",
        .size   = 0x08000000,
        .base   = 0x10000000,
    },
    [1] = {
        .type	= ION_HEAP_TYPE_SYSTEM,
        .id	= ION_HEAP_TYPE_SYSTEM,
        .name	= "system_heap",
    },

};

static struct ion_platform_data mmp2_ion_data = {
	.heaps = mmp2_ion_heaps,
	.nr = ARRAY_SIZE(mmp2_ion_heaps),
};

static struct platform_device mmp2_ion_device = {
        .name = "pxa-ion",
        .id = -1,
        .dev = {
                .platform_data = &mmp2_ion_data,
        },
	.num_resources = 0,
};

static struct platform_device *mmp2_platform_devs[] __initdata = {
        &mmp2_ion_device,
};

static void __init mmp2_ion_mm(void)
{
        platform_add_devices(ARRAY_AND_SIZE(mmp2_platform_devs));
}

static void __init mmp2_reserve_ion(void)
{
	BUG_ON(memblock_reserve(mmp2_ion_heaps[0].base,
		mmp2_ion_heaps[0].size));

	pr_info("ION carveout memory: 0x%08x@0x%08x\n",
		(u32)mmp2_ion_heaps[0].size, (u32)mmp2_ion_heaps[0].base);
}

#endif

extern void __init mmp2_reserve(void) 
{
#if defined(CONFIG_ION_MMP)
    mmp2_reserve_ion();
#endif
}

static int __init mmp2_init(void)
{
	if (cpu_is_mmp2()) {
#ifdef CONFIG_CACHE_TAUROS2
		tauros2_init();
#endif
#ifdef CONFIG_CACHE_L2X0
		mmp2_init_l2x0();
		mmp3_fabric_ddr_config();
#endif
#ifndef CONFIG_OF
		mfp_init_base(MFPR_VIRT_BASE);
		mfp_init_addr(mmp2_addr_map);
		pxa_init_dma(IRQ_MMP2_DMA_RIQ, 16);
#endif
	}
#if defined(CONFIG_ION_MMP)
	mmp2_ion_mm();
#endif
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
