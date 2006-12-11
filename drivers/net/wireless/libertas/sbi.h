/** @file sbi.h
  * 
  * @brief This file contains IF layer definitions.
  *  
  * (c) Copyright © 2003-2006, Marvell International Ltd. 
  * All Rights Reserved
  *
  * This software file (the "File") is distributed by Marvell International 
  * Ltd. under the terms of the GNU General Public License Version 2, June 1991 
  * (the "License").  You may use, redistribute and/or modify this File in 
  * accordance with the terms and conditions of the License, a copy of which 
  * is available along with the File in the license.txt file or by writing to 
  * the Free Software Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 
  * 02111-1307 or on the worldwide web at http://www.gnu.org/licenses/gpl.txt.
  *
  * THE FILE IS DISTRIBUTED AS-IS, WITHOUT WARRANTY OF ANY KIND, AND THE 
  * IMPLIED WARRANTIES OF MERCHANTABILITY OR FITNESS FOR A PARTICULAR PURPOSE 
  * ARE EXPRESSLY DISCLAIMED.  The License provides additional details about 
  * this warranty disclaimer.
  *
  */
/********************************************************
Change log:
	10/11/05: Add Doxygen format comments
	01/05/06: Add kernel 2.6.x support	
	
********************************************************/

#ifndef	_SBI_H_
#define	_SBI_H_

#include <linux/interrupt.h>

#include "wlan_defs.h"

/**Bit Definition*/
#define B_BIT_0		0x01
#define B_BIT_1		0x02
#define B_BIT_2		0x04
#define B_BIT_3		0x08
#define B_BIT_4		0x10
#define B_BIT_5		0x20
#define B_BIT_6		0x40
#define B_BIT_7		0x80
#define B_BIT_8		0x100
#define B_BIT_9		0X200
#define B_BIT_10	0x400

/** INT Status Bit Definition*/
#define HIS_CmdDnLdRdy			B_BIT_2
#define HIS_CardEvent			B_BIT_3
#define HIS_CmdUpLdRdy			B_BIT_4
#define HIS_WrFifoOvrflow		B_BIT_5
#define HIS_RdFifoUndrflow		B_BIT_6
#define HIS_WlanReady			B_BIT_7

#define	HIM_DISABLE			0xff
#define HIM_ENABLE			0x03

#define FIRMWARE_READY			0xfedc
#ifndef DEV_NAME_LEN
#define DEV_NAME_LEN			32
#endif
#define MAXKEYLEN			13

/* The number of times to try when polling for status bits */
#define MAX_POLL_TRIES			100

/* The number of times to try when waiting for downloaded firmware to 
     become active. (polling the scratch register). */

#define MAX_FIRMWARE_POLL_TRIES		100

#define FIRMWARE_TRANSFER_NBLOCK	2
#define SBI_EVENT_CAUSE_SHIFT		3

enum mv_sd_type {
	MVSD_DAT,
	MVSD_CMD,
	MVSD_TXDONE,
	MVSD_EVENT,
};

/** Function Prototype Declaration */
typedef wlan_private *(*wlan_notifier_fn_add) (void *dev_id);
typedef int (*wlan_notifier_fn_remove) (void *dev_id);

typedef irqreturn_t(*isr_notifier_fn_t) (s32 irq, void *dev_id,
					 struct pt_regs * reg);
typedef irqreturn_t(*handler_fn_t) (s32 irq, void *dev_id, struct pt_regs *);

/* Probe and Check if the card is present*/
int libertas_sbi_probe_card(void *card);
int libertas_sbi_register_dev(wlan_private * priv);
int libertas_sbi_unregister_dev(wlan_private *);
int libertas_sbi_disable_host_int(wlan_private * priv);
int libertas_sbi_get_int_status(wlan_private * priv, u8 *);
int *libertas_sbi_register(wlan_notifier_fn_add, wlan_notifier_fn_remove, void *);
void libertas_sbi_unregister(void);
int libertas_sbi_prog_firmware(wlan_private *);
int libertas_sbi_verify_fw_download(wlan_private *);

int libertas_sbi_read_event_cause(wlan_private *);
int libertas_sbi_reenable_host_interrupt(wlan_private *, u8);
int libertas_sbi_host_to_card(wlan_private * priv, u8 type, u8 * payload, u16 nb);
int libertas_sbi_enable_host_int(wlan_private *);
wlan_private *libertas_sbi_get_priv(void *card);

#ifdef ENABLE_PM
int libertas_sbi_suspend(wlan_private *);
int libertas_sbi_resume(wlan_private *);
#endif

int libertas_sbi_get_cis_info(wlan_private * priv);

static inline u32 libertas_get_utimeofday(void)
{
	struct timeval t;
	u32 ut;

	do_gettimeofday(&t);
	ut = (u32) t.tv_sec * 1000000 + ((u32) t.tv_usec);
	return ut;
}

#endif				/* _SBI_H */
