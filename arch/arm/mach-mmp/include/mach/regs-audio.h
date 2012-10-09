/*
 * linux/arch/arm/mach-mmp/include/mach/regs-audio.h
 *
 *   Audio Subsystem Unit
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef __ASM_MACH_REGS_AUDIO_H
#define __ASM_MACH_REGS_AUDIO_H

#include <mach/addr-map.h>

#define AUD_VIRT_BASE		(AXI_VIRT_BASE + 0xa0c00)
#define AUD_REG(x)		(AUD_VIRT_BASE + (x))

#define AUD_CTL			AUD_REG(0x34)
#define AUD_PLL_CTL0		AUD_REG(0x38)
#define AUD_PLL_CTL1		AUD_REG(0x3c)

/* Audio Control Register */
#define AUD_CTL_S2_CLK_SEL_MASK			(1 << 23)
#define AUD_CTL_S2_CLK_SEL_I2S			(1 << 23)
#define AUD_CTL_S2_CLK_SEL_AUDIO_PLL		(0 << 23)
#define AUD_CTL_S2_CLK_DIV_MASK			(0x3f << 17)
#define AUD_CTL_S2_CLK_DIV(x)			((x) << 17)
#define AUD_CTL_S2_ENA				(1 << 16)

#define AUD_CTL_S1_CLK_SEL_MASK			(1 << 7)
#define AUD_CTL_S1_CLK_SEL_I2S			(1 << 7)
#define AUD_CTL_S1_CLK_SEL_AUDIO_PLL		(0 << 7)
#define AUD_CTL_S1_CLK_DIV_MASK			(0x3f << 9)
#define AUD_CTL_S1_CLK_DIV(x)			((x) << 9)
#define AUD_CTL_S1_ENA				(1 << 8)

#define AUD_CTL_SYSCLK_DIV_MASK			(0x3f << 1)
#define AUD_CTL_SYSCLK_DIV(x)			((x) << 1)
#define AUD_CTL_SYSCLK_ENA			(1 << 0)

/* Audio PLL Control 0 Register */
#define AUD_PLL_CTL0_DIV_OCLK_MODULO(x)		((x) << 28)
#define AUD_PLL_CTL0_FRACT(x)			((x) << 8)
#define AUD_PLL_CTL0_ENA_DITHER			(1 << 7)
#define AUD_PLL_CTL0_ICP_2UA			(0 << 5)
#define AUD_PLL_CTL0_ICP_5UA			(1 << 5)
#define AUD_PLL_CTL0_ICP_7UA			(2 << 5)
#define AUD_PLL_CTL0_ICP_10UA			(3 << 5)
#define AUD_PLL_CTL0_DIV_FBCCLK(x)		((x) << 3)
#define AUD_PLL_CTL0_DIV_MCLK(x)		((x) << 2)
#define AUD_PLL_CTL0_PD_OVPROT_DIS		(1 << 1)
#define AUD_PLL_CTL0_PU				(1 << 0)

/* Audio PLL Control 1 Register */
#define AUD_PLL_CTL1_EN_VCOX2			(1 << 17)
#define AUD_PLL_CTL1_PLL_LOCK			(1 << 16)
#define AUD_PLL_CTL1_CLK_SEL_AUDIO_PLL		(1 << 11)
#define AUD_PLL_CTL1_CLK_SEL_VCXO		(0 << 11)
#define AUD_PLL_CTL1_DIV_OCLK_PATTERN(x)	((x) << 0)

#endif /* __ASM_MACH_REGS_AUDIO_H */
