/*
 * MMP3 Power Management Routines
 *
 * This software program is licensed subject to the GNU General Public License
 * (GPL).Version 2,June 1991, available at http://www.fsf.org/copyleft/gpl.html
 *
 * (C) Copyright 2010 Marvell International Ltd.
 * All Rights Reserved
 */

#ifndef __MMP3_PM_H__
#define __MMP3_PM_H__

#include <mach/addr-map.h>

#define MPMU_AWUCRS  MPMU_REG(0x1048)
#define MPMU_AWUCRM  MPMU_REG(0x104c)

#define APMU_CCIC_RST        APMU_REG(0x050)
#define APMU_GC      APMU_REG(0x0cc)
#define APMU_VMETA   APMU_REG(0x0A4)

#define APMU_AUDIO_CLK_RES_CTRL              APMU_REG(0x010c)
#define APMU_AUDIO_DSA                       APMU_REG(0x0164)
#define APMU_ISLD_DSPA_CTRL          APMU_REG(0x01e4)
#define APMU_AUDIO_SRAM_PWR          APMU_REG(0x0240)

#define MPMU_CPCR    MPMU_REG(0x0000)
#define MPMU_APCR    MPMU_REG(0x1000)

#define MMP3_ICU_GBL_IRQ1_MSK         ICU1_REG(0x110)
#define MMP3_ICU_GBL_IRQ2_MSK         ICU1_REG(0x114)
#define MMP3_ICU_GBL_IRQ3_MSK         ICU2_REG(0x10C)
#define MMP3_ICU_GBL_IRQ4_MSK         ICU2_REG(0x110)
#define MMP3_ICU_GBL_IRQ5_MSK         ICU2_REG(0x114)
#define MMP3_ICU_GBL_IRQ6_MSK         ICU2_REG(0x190)

#define APMU_DEBUG              APMU_REG(0x0088)
#define APMU_DEBUG2          APMU_REG(0x0190)
#define APMU_IRWC            APMU_REG(0x009c)
#define APMU_IMR                APMU_REG(0x0098)

#define ICU1_VIRT_BASE   (AXI_VIRT_BASE + 0x82000)
#define ICU1_REG(x)      (ICU1_VIRT_BASE + (x))

#define ICU2_VIRT_BASE   (AXI_VIRT_BASE + 0x84000)
#define ICU2_REG(x)      (ICU2_VIRT_BASE + (x))

#endif
