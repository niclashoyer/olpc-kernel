/*
 *  linux/arch/arm/mach-mmp/mmp2-dt.c
 *
 *  Copyright (C) 2012 Marvell Technology Group Ltd.
 *  Author: Haojian Zhuang <haojian.zhuang@marvell.com>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as
 *  publishhed by the Free Software Foundation.
 */

/* this define, and everything it ifdefs, should go away */
#undef INCLUDE_NON_DT_DEVICES 

#include <linux/io.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <asm/mach/arch.h>
#include <asm/mach/time.h>
#include <mach/irqs.h>
#include <mach/regs-apbc.h>

#ifdef INCLUDE_NON_DT_DEVICES
#include <linux/i2c.h>
#include <mach/mmp2.h>
#endif

#include "common.h"

extern void __init mmp_dt_irq_init(void);
extern void __init mmp_dt_init_timer(void);

static struct sys_timer mmp_dt_timer = {
	.init	= mmp_dt_init_timer,
};

static const struct of_dev_auxdata mmp2_auxdata_lookup[] __initconst = {
	OF_DEV_AUXDATA("mrvl,mmp-uart", 0xd4030000, "pxa2xx-uart.0", NULL),
	OF_DEV_AUXDATA("mrvl,mmp-uart", 0xd4017000, "pxa2xx-uart.1", NULL),
	OF_DEV_AUXDATA("mrvl,mmp-uart", 0xd4018000, "pxa2xx-uart.2", NULL),
	OF_DEV_AUXDATA("mrvl,mmp-uart", 0xd4016000, "pxa2xx-uart.3", NULL),
/*
	OF_DEV_AUXDATA("mrvl,mmp-twsi", 0xd4011000, "pxa2xx-i2c.0", NULL),
	OF_DEV_AUXDATA("mrvl,mmp-twsi", 0xd4025000, "pxa2xx-i2c.1", NULL),
	OF_DEV_AUXDATA("mrvl,mmp-gpio", 0xd4019000, "pxa-gpio", NULL),
	OF_DEV_AUXDATA("mrvl,mmp-rtc", 0xd4010000, "sa1100-rtc", NULL),
	OF_DEV_AUXDATA("mrvl,pxav3-mmc", 0xd4080000, "sdhci-pxav3.0", NULL),
	OF_DEV_AUXDATA("mrvl,pxav3-mmc", 0xd4080800, "sdhci-pxav3.1", NULL),
	OF_DEV_AUXDATA("mrvl,pxav3-mmc", 0xd4081000, "sdhci-pxav3.2", NULL),
	OF_DEV_AUXDATA("mrvl,pxav3-mmc", 0xd4081800, "sdhci-pxav3.3", NULL),
*/
	{}
};

#ifdef INCLUDE_NON_DT_DEVICES
/*
 * Lid and ebook switches
 */
struct olpc_switch_1_75_platform_data {
	int	gpio_ebook;
	int	gpio_lid;
};

static struct olpc_switch_1_75_platform_data olpc_xo_1_75_switch_platform_data = {
	.gpio_ebook	= 128,
	.gpio_lid	= 129,
};

static struct platform_device olpc_xo_1_75_switch = {
	.name		= "olpc-switch",
	.id		= 0,
	.dev		= {
		.platform_data	= &olpc_xo_1_75_switch_platform_data,
	},
};

struct olpc_zforce_platform_data {
	int	gpio_reset;
	int	gpio_test;
	int	gpio_host_disable;
	int	gpio_data_ready;
};

static struct olpc_zforce_platform_data olpc_zforce_platform_data = {
	.gpio_reset		= 152,
	.gpio_test		= 98,
	.gpio_host_disable	= 14,
	.gpio_data_ready	= 99,
};

static struct i2c_board_info olpc_xo_1_75_twsi4_info_zforce[] = {
	[0] = {
		.type   = "zforce",
		.addr   = 0x50,
		.flags  = I2C_CLIENT_WAKE,
		.irq    = MMP_GPIO_TO_IRQ(99),
		.platform_data = &olpc_zforce_platform_data,
	},
};

#endif

static void __init mmp2_dt_init(void)
{
	extern bool olpc_platform_detect(void);

	of_platform_populate(NULL, of_default_bus_match_table,
			     mmp2_auxdata_lookup, NULL);

	olpc_platform_detect();
#ifdef INCLUDE_NON_DT_DEVICES
	platform_device_register(&olpc_xo_1_75_switch);
	mmp2_add_twsi(4, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi4_info_zforce));
#endif
}

static const char *mmp2_dt_board_compat[] __initdata = {
	"mrvl,mmp2-brownstone",
	"olpc,xo-1.75",
	"olpc,xo-cl4",
	NULL,
};

DT_MACHINE_START(MMP2_DT, "Marvell MMP2 (Device Tree Support)")
	.map_io		= mmp_map_io,
	.init_irq	= mmp_dt_irq_init,
	.timer		= &mmp_dt_timer,
	.init_machine	= mmp2_dt_init,
	.dt_compat	= mmp2_dt_board_compat,
MACHINE_END
