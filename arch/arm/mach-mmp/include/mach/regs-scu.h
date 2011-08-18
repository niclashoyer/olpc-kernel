/*
 * SoC Control Unit Registers
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef __ASM_MACH_REGS_SCU_H
#define __ASM_MACH_REGS_SCU_H

#include <mach/addr-map.h>

#define SCU_VIRT_BASE			(AXI_VIRT_BASE + 0x82c00)
#define SCU_REG(off)			(SCU_VIRT_BASE + (off))

#define SCU_CHIP_ID			SCU_REG(0x0000)
#define SCU_PJ4_CPU_CONF		SCU_REG(0x0008)
#define SCU_PJ4_CPU_SRAM_SPD		SCU_REG(0x0010)
#define SCU_PJ4_CPU_L2C_SRAM_SPD	SCU_REG(0x0018)
#define SCU_MCB_CONF			SCU_REG(0x001c)
#define SCU_SYS_BOOT_CNTRL		SCU_REG(0x0020)
#define SCU_SW_BRANCH_ADDR		SCU_REG(0x0024)
#define SCU_PERF_COUNT0_CNTRL		SCU_REG(0x0028)
#define SCU_PERF_COUNT1_CNTRL		SCU_REG(0x002c)
#define SCU_PERF_COUNT2_CNTRL		SCU_REG(0x0030)
#define SCU_PERF_COUNT3_CNTRL		SCU_REG(0x0034)
#define SCU_PERF_COUNT0			SCU_REG(0x0038)
#define SCU_PERF_COUNT1			SCU_REG(0x003c)
#define SCU_PERF_COUNT2			SCU_REG(0x0040)
#define SCU_PERF_COUNT3			SCU_REG(0x0044)
#define SCU_MC_CONF			SCU_REG(0x0048)
#define SCU_CORESIGHT_CONF		SCU_REG(0x004c)
#define SCU_SP_CONFIG			SCU_REG(0x0050)
#define SCU_AXIFAB_ADDR_MAPPING		SCU_REG(0x0058)
#define SCU_GC2MC_CTLR			SCU_REG(0x005c)
#define SCU_AXIFAB_CKGT_CTRL0		SCU_REG(0x0064)
#define SCU_AXIFAB_CKGT_CTRL1		SCU_REG(0x0068)
#define SCU_VMETA_CTRL			SCU_REG(0x006c)
#define SCU_PJ_CPU_SRAM_SPD2		SCU_REG(0x0070)
#define SCU_VMETA2MC_CTRL		SCU_REG(0x0074)

#endif /* __ASM_MACH_REGS_SCU_H */
