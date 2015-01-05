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

#include <linux/io.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <asm/system_misc.h>
#include <asm/mach/arch.h>
#include <asm/mach/time.h>
#include <mach/irqs.h>
#include <mach/regs-apbc.h>


#include <linux/i2c.h>
#include <mach/mmp2.h>


#include "common.h"

extern void __init mmp_dt_irq_init(void);
extern void __init mmp_dt_init_timer(void);

#ifdef CONFIG_MACH_OLPC_XO_1_75
extern void olpc_xo_1_75_restart(char mode, const char *cmd);
extern void  olpc_xo_1_75_poweroff(void);
#endif /* CONFIG_MACH_OLPC_XO_1_75 */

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

static void __init mmp2_dt_init(void)
{
	extern bool olpc_platform_detect(void);

	of_platform_populate(NULL, of_default_bus_match_table,
			     mmp2_auxdata_lookup, NULL);

#ifdef CONFIG_OLPC
	olpc_platform_detect();
#endif

#ifdef CONFIG_MACH_OLPC_XO_1_75
	/* We build in OLPC_XO_1_75 on mmp2-dt; so we can reuse the EC fns. */
	pm_power_off = olpc_xo_1_75_poweroff;
	arm_pm_restart = olpc_xo_1_75_restart;
#endif /* CONFIG_MACH_OLPC_XO_1_75 */
}

static const char *mmp2_dt_board_compat[] __initdata = {
	"mrvl,mmp2-brownstone",
	NULL,
};

static const char *xo_1_75_dt_board_compat[] __initdata = {
	"olpc,xo-1.75",
	NULL,
};

static const char *xo_4_dt_board_compat[] __initdata = {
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

DT_MACHINE_START(XO_1_75_DT, "Marvell MMP2 (Device Tree Support) OLPC XO-1.75")
	.map_io		= mmp_map_io,
	.init_irq	= mmp_dt_irq_init,
	.timer		= &mmp_dt_timer,
	.init_machine	= mmp2_dt_init,
	.dt_compat	= xo_1_75_dt_board_compat,
MACHINE_END

DT_MACHINE_START(XO_4_DT, "Marvell MMP3 (Device Tree Support) OLPC XO-4")
	.map_io		= mmp_map_io,
	.init_irq	= mmp_dt_irq_init,
	.timer		= &mmp_dt_timer,
	.init_machine	= mmp2_dt_init,
	.dt_compat	= xo_4_dt_board_compat,
MACHINE_END
