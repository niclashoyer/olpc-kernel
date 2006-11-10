/** @file if_bootcmd.c
  * @brief This file contains functions used in USB Boot command 
  *        and Boot2/FW update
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
	06/29/06: Init Version
	08/04/06: <1> Use kernel interface to request firmware
	          <2> Add Boot2 update by MFG FW support
	          <3> Merge SUPPORT_BOOT_COMMAND and 
	              SUPPORT_UPDATE_STORAGE flags to one
********************************************************/

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/netdevice.h>
#include <linux/usb.h>

#include "wlan_defs.h"
#include "wlan_dev.h"
#include "if_usb.h"

/********************************************************
		Local Variables
********************************************************/

/********************************************************
		Global Variables
********************************************************/

extern struct BootCMDStr	sBootCMD;

/** 
 *  @brief This function issues Boot Command to the Boot2 code
 *  @param iValue   1:Boot from FW by USB-Download
 *                  2:Boot from FW in EEPROM
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int if_usb_issue_boot_command(wlan_private *priv, int iValue)
{
	int i = 0;
	struct usb_card_rec	*cardp = priv->wlan_dev.card;

	/* Prepare Command */
	sBootCMD.u32MagicNumber = BOOT_CMD_MAGIC_NUMBER;
	sBootCMD.u8CMD_Tag = iValue;
	for (i=0; i<11; i++)
		sBootCMD.au8Dumy[i]=0x00;
	memcpy(cardp->bulk_out_buffer, &sBootCMD, sizeof(struct BootCMDStr));

	/* Issue Command */
	cardp->BootCMDACK = 0;
	i = 0;
	usb_tx_block(priv, cardp->bulk_out_buffer, sizeof(struct BootCMDStr));

	/* Wait for the Reault */
	do {
		i ++;
		msleep_interruptible(100);
		if (priv->adapter->SurpriseRemoved || i>=20)
			break;
	} while (!cardp->BootCMDACK);

	return WLAN_STATUS_SUCCESS;
}
