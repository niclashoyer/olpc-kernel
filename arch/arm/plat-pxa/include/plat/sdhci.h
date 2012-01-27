/* linux/arch/arm/plat-pxa/include/plat/sdhci.h
 *
 * Copyright 2010 Marvell
 *	Zhangfei Gao <zhangfei.gao@marvell.com>
 *
 * PXA Platform - SDHCI platform data definitions
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifdef CONFIG_PM
#include <linux/platform_device.h>
#include <linux/pm.h>
#endif

#ifndef __PLAT_PXA_SDHCI_H
#define __PLAT_PXA_SDHCI_H

/* pxa specific flag */
/* Require clock free running */
#define PXA_FLAG_DISABLE_CLOCK_GATING (1<<0)

/*
 * struct pxa_sdhci_platdata() - Platform device data for PXA SDHCI
 * @max_speed: the maximum speed supported
 * @quirks: quirks of specific device
 * @flags: flags for platform requirement
 * @clk_delay_cycles: 1 ~ 0x1f, each step is roughly 100ps, for tuning timing
*/
struct sdhci_pxa_platdata {
	unsigned int	max_speed;
	unsigned int	quirks;
	unsigned int	flags;
	unsigned int	caps;
	unsigned int	pm_caps;
	unsigned int	clk_delay_cycles;
#ifdef CONFIG_PM
	int (*suspend)	(struct platform_device *, pm_message_t state);	
	int (*resume)	(struct platform_device *);
#endif
};

#endif /* __PLAT_PXA_SDHCI_H */
