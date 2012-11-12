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

/*
 * Wakeup sources that feed into the MMP's MPMU.  These are what wakeup
 * the SoC, and may or may not correspond to IRQs (many are MFPs).
 * Even for those that correspond to IRQs that Linux is listening for,
 * something else may process the interrupt before Linux ever sees it.
 */
enum mmp3_wakeup_src_t {
	/* WakeUp src 1 */
	MMP_WAKEUP_AUDIO = 1,

	/* WakeUp src 2 */
	MMP_WAKEUP_GPIO = 2,

	/* WakeUp src 5 */
	MMP_WAKEUP_USB_PHY = 5,

	/* WakeUp src 7 */
	MMP_WAKEUP_PMIC = 7,

	/* WakeUp src 4 */
	MMP_WAKEUP_TIMER1_1 = 8,
	MMP_WAKEUP_TIMER1_2 = 9,
	MMP_WAKEUP_TIMER1_3 = 10,
	MMP_WAKEUP_TIMER2_1 = 14,
	MMP_WAKEUP_TIMER2_2 = 15,
	MMP_WAKEUP_TIMER2_3 = 16,
	MMP_WAKEUP_RTC = 17,
	MMP_WAKEUP_WDT2 = 18,

	/* WakeUp src 3 */
	MMP_WAKEUP_ROTARY = 19,
	MMP_WAKEUP_TRACKBALL = 20,
	MMP_WAKEUP_KEYPRESS = 21,

	/* WakeUp src 6 */
	MMP_WAKEUP_SDH3 = 22,
	MMP_WAKEUP_SDH1 = 23,

	/* WakeUp src 4 */
	MMP_WAKEUP_WDT1 = 26,

	/* WakeUp src 0 */
	MMP_WAKEUP_SSP3 = 27,
	MMP_WAKEUP_SSP1 = 28,
	MMP_WAKEUP_MIPI_HSI = 30,
};

void mmp3_set_wakeup(enum mmp3_wakeup_src_t wakeup, bool enable);

#endif
