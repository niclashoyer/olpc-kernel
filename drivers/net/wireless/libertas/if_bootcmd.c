/** 
  * This file contains functions used in USB Boot command 
  * and Boot2/FW update
  */

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/netdevice.h>
#include <linux/usb.h>

#include "defs.h"
#include "dev.h"
#include "if_usb.h"

/** 
 *  @brief This function issues Boot command to the Boot2 code
 *  @param ivalue   1:Boot from FW by USB-Download
 *                  2:Boot from FW in EEPROM
 *  @return 	   	0
 */
int if_usb_issue_boot_command(wlan_private *priv, int ivalue)
{
	struct usb_card_rec	*cardp = priv->wlan_dev.card;
	struct BootCMDStr	sBootCMD;
	int i;

	/* Prepare command */
	sBootCMD.u32MagicNumber = BOOT_CMD_MAGIC_NUMBER;
	sBootCMD.u8CMD_Tag = ivalue;
	for (i=0; i<11; i++)
		sBootCMD.au8Dumy[i]=0x00;
	memcpy(cardp->bulk_out_buffer, &sBootCMD, sizeof(struct BootCMDStr));

	/* Issue command */
	usb_tx_block(priv, cardp->bulk_out_buffer, sizeof(struct BootCMDStr));

	return 0;
}
