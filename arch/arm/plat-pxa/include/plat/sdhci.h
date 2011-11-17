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

#ifndef __PLAT_PXA_SDHCI_H
#define __PLAT_PXA_SDHCI_H

/* pxa specific flag */
/* Require clock free running */
#define PXA_FLAG_DISABLE_CLOCK_GATING (1<<0)

/* Board design supports 8-bit data on SD/SDIO BUS */
#define PXA_FLAG_SD_8_BIT_CAPABLE_SLOT (1<<2)

/* Host is nonremovable */
#define PXA_FLAG_CARD_PERMANENT (1<<3)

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
	unsigned int	pm_flags;
	unsigned int	clk_delay_cycles;
};

#endif /* __PLAT_PXA_SDHCI_H */
