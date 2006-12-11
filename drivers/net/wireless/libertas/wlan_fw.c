/** @file wlan_fw.c
  * @brief This file contains the initialization for FW and HW 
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
	09/28/05: Add Doxygen format comments
	01/05/06: Add kernel 2.6.x support	
	01/11/06: Conditionalize new scan/join functions.
	          Cleanup association response handler initialization.
	01/06/05: Add FW file read
	05/08/06: Remove the 2nd GET_HW_SPEC command and TempAddr/PermanentAddr

********************************************************/

#include <linux/module.h>
#include <linux/moduleparam.h>

#include <linux/vmalloc.h>
#include <linux/firmware.h>
#include <linux/version.h>

#include "host.h"
#include "sbi.h"
#include "wlan_defs.h"
#include "wlan_decl.h"
#include "wlan_dev.h"
#include "wlan_fw.h"
#include "wlan_wext.h"
#include "if_usb.h"

char *libertas_fw_name = NULL;
module_param_named(fw_name, libertas_fw_name, charp, 0644);

unsigned int libertas_debug = 1;
module_param(libertas_debug, int, 0);

/**
 *  @brief This function checks the validity of Boot2/FW image.
 *
 *  @param data              pointer to image
 *         len               image length
 *  @return     WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int check_fwfile_format(u8 *data, u32 totlen)
{
	u8  bincmd, exit;
	u32 blksize, offset, len;
	int ret;

	ret = 1;
	exit = len = 0;

	do {
		bincmd = *data;
		blksize = *(u32*)(data + offsetof(struct FWHeader, DataLength));
		switch (bincmd) {
		case FW_HAS_DATA_TO_RECV:
			offset = sizeof(struct FWHeader) + blksize;
			data += offset;
			len += offset;
			if (len >= totlen)
				exit = 1;
			break;
		case FW_HAS_LAST_BLOCK:
			exit = 1;
			ret = 0;
			break;
		default:
			exit = 1;
			break;
		}
	} while (!exit);

	if (ret)
		printk(KERN_ERR "bin file format check FAIL...\n");
	else
		dprintk(1, "bin file format check PASS...\n");

	return ret;
}

/** 
 *  @brief This function downloads firmware image, gets
 *  HW spec from firmware and set basic parameters to
 *  firmware.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_setup_station_hw(wlan_private * priv)
{
	int ret = WLAN_STATUS_FAILURE;
	wlan_adapter *adapter = priv->adapter;

	ENTER();

	libertas_sbi_disable_host_int(priv);

	if ((ret = request_firmware(&priv->firmware, libertas_fw_name,
				    priv->hotplug_device)) < 0) {
		printk(KERN_ERR "request_firmware() failed, error code = %#x\n",
		       ret);
		printk(KERN_ERR "%s not found in /lib/firmware\n", libertas_fw_name);
		goto done;
	}

	if(check_fwfile_format(priv->firmware->data, priv->firmware->size)) {
		release_firmware(priv->firmware);
		goto done;
	}

	ret = libertas_sbi_prog_firmware(priv);

	release_firmware(priv->firmware);

	if (ret) {
		dprintk(1, "Bootloader in invalid state!\n");
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	/* check if the fimware is downloaded successfully or not */
	if (libertas_sbi_verify_fw_download(priv)) {
		dprintk(1, "Firmware failed to be active in time!\n");
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}
#define RF_REG_OFFSET 0x07
#define RF_REG_VALUE  0xc8

	libertas_sbi_enable_host_int(priv);

	/*
	 * Read MAC address from HW
	 */
	memset(adapter->CurrentAddr, 0xff, ETH_ALEN);

	ret = libertas_prepare_and_send_command(priv, HostCmd_CMD_GET_HW_SPEC,
				    0, HostCmd_OPTION_WAITFORRSP, 0, NULL);

	if (ret) {
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	libertas_set_mac_packet_filter(priv);

	/* Get the supported Data Rates */
	ret = libertas_prepare_and_send_command(priv, HostCmd_CMD_802_11_DATA_RATE,
				    HostCmd_ACT_GET_TX_RATE,
				    HostCmd_OPTION_WAITFORRSP, 0, NULL);

	if (ret) {
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	ret = WLAN_STATUS_SUCCESS;
done:
	LEAVE();

	return (ret);
}

/** 
 *  @brief This function allocates buffer for the member of adapter
 *  structure like command buffer and BSSID list.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_allocate_adapter(wlan_private * priv)
{
	u32 ulBufSize;
	wlan_adapter *Adapter = priv->adapter;

	struct bss_descriptor *pTempScanTable;

	/* Allocate buffer to store the BSSID list */
	ulBufSize = sizeof(struct bss_descriptor) * MRVDRV_MAX_BSSID_LIST;
	if (!(pTempScanTable = kmalloc(ulBufSize, GFP_KERNEL))) {
		libertas_free_adapter(priv);
		return WLAN_STATUS_FAILURE;
	}

	Adapter->ScanTable = pTempScanTable;
	memset(Adapter->ScanTable, 0, ulBufSize);

	/* Allocate the command buffers */
	libertas_allocate_cmd_buffer(priv);

	memset(&Adapter->libertas_ps_confirm_sleep, 0, sizeof(struct PS_CMD_ConfirmSleep));
	Adapter->libertas_ps_confirm_sleep.SeqNum = cpu_to_le16(++Adapter->SeqNum);
	Adapter->libertas_ps_confirm_sleep.Command =
	    cpu_to_le16(HostCmd_CMD_802_11_PS_MODE);
	Adapter->libertas_ps_confirm_sleep.Size =
	    cpu_to_le16(sizeof(struct PS_CMD_ConfirmSleep));
	Adapter->libertas_ps_confirm_sleep.Result = 0;
	Adapter->libertas_ps_confirm_sleep.Action =
	    cpu_to_le16(HostCmd_SubCmd_Sleep_Confirmed);

	return WLAN_STATUS_SUCCESS;
}

/**
 *  @brief This function initializes the adapter structure
 *  and set default value to the member of adapter.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @return 	   n/a
 */
static void wlan_init_adapter(wlan_private * priv)
{
	wlan_adapter *Adapter = priv->adapter;
	int i;

	Adapter->ScanProbes = 0;

	Adapter->bcn_avg_factor = DEFAULT_BCN_AVG_FACTOR;
	Adapter->data_avg_factor = DEFAULT_DATA_AVG_FACTOR;

	/* ATIM params */
	Adapter->AtimWindow = 0;

	Adapter->MediaConnectStatus = WlanMediaStateDisconnected;
	memset(Adapter->CurrentAddr, 0xff, ETH_ALEN);

	/* Status variables */
	Adapter->HardwareStatus = WlanHardwareStatusInitializing;

	/* scan type */
	Adapter->ScanType = HostCmd_SCAN_TYPE_ACTIVE;

	/* scan mode */
	Adapter->ScanMode = HostCmd_BSS_TYPE_ANY;

	/* 802.11 specific */
	Adapter->SecInfo.WEPStatus = Wlan802_11WEPDisabled;
	for (i = 0; i < sizeof(Adapter->wep_keys) / sizeof(Adapter->wep_keys[0]);
	     i++)
		memset(&Adapter->wep_keys[i], 0, sizeof(struct WLAN_802_11_KEY));
	Adapter->wep_tx_keyidx = 0;
	Adapter->SecInfo.WEPStatus = Wlan802_11WEPDisabled;
	Adapter->SecInfo.AuthenticationMode = Wlan802_11AuthModeOpen;
	Adapter->SecInfo.Auth1XAlg = WLAN_1X_AUTH_ALG_NONE;
	Adapter->SecInfo.EncryptionMode = CIPHER_NONE;
	Adapter->InfrastructureMode = Wlan802_11Infrastructure;

	Adapter->assoc_req = NULL;

	Adapter->NumInScanTable = 0;
	Adapter->pAttemptedBSSDesc = NULL;
#ifdef REASSOCIATION
	init_MUTEX(&Adapter->ReassocSem);
#endif
	mutex_init(&Adapter->lock);

	Adapter->Prescan = CMD_ENABLED;

	memset(&Adapter->CurBssParams, 0, sizeof(Adapter->CurBssParams));

	/* PnP and power profile */
	Adapter->SurpriseRemoved = 0;

	Adapter->CurrentPacketFilter =
	    HostCmd_ACT_MAC_RX_ON | HostCmd_ACT_MAC_TX_ON;

	Adapter->RadioOn = RADIO_ON;
#ifdef REASSOCIATION
	Adapter->Reassoc_on = 1;
#endif				/* REASSOCIATION */
	Adapter->TxAntenna = RF_ANTENNA_2;
	Adapter->RxAntenna = RF_ANTENNA_AUTO;

	Adapter->Is_DataRate_Auto = 1;
	Adapter->BeaconPeriod = MRVDRV_BEACON_INTERVAL;

	// set default value of capInfo.
#define SHORT_PREAMBLE_ALLOWED		1
	memset(&Adapter->capInfo, 0, sizeof(Adapter->capInfo));
	Adapter->capInfo.ShortPreamble = SHORT_PREAMBLE_ALLOWED;

	Adapter->AdhocChannel = DEFAULT_AD_HOC_CHANNEL;

	Adapter->PSMode = Wlan802_11PowerModeCAM;
	Adapter->MultipleDtim = MRVDRV_DEFAULT_MULTIPLE_DTIM;

	Adapter->ListenInterval = MRVDRV_DEFAULT_LISTEN_INTERVAL;

	Adapter->PSState = PS_STATE_FULL_POWER;
	Adapter->NeedToWakeup = 0;
	Adapter->LocalListenInterval = 0;	/* default value in firmware will be used */

	Adapter->DataRate = 0;	// Initially indicate the rate as auto 

	Adapter->adhoc_grate_enabled = 0;

	Adapter->IntCounter = 0;

	Adapter->CurrentTxSkb = NULL;
	Adapter->PktTxCtrl = 0;

	memset(&Adapter->tx_queue_ps, 0, NR_TX_QUEUE*sizeof(struct sk_buff*));
	Adapter->tx_queue_idx = 0;
	spin_lock_init(&Adapter->txqueue_lock);

	return;
}

static void command_timer_fn(unsigned long data);

/** 
 *  @brief This function initializes firmware
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_init_fw(wlan_private * priv)
{
	int ret = WLAN_STATUS_FAILURE;
	wlan_adapter *Adapter = priv->adapter;

	ENTER();

	/* Allocate adapter structure */
	if ((ret = wlan_allocate_adapter(priv)) != WLAN_STATUS_SUCCESS) {
		goto done;
	}

	/* init adapter structure */
	wlan_init_adapter(priv);

	/* init timer etc. */
	setup_timer(&Adapter->command_timer, command_timer_fn,
			(unsigned long)priv);

#ifdef REASSOCIATION
        /* Initialize the timer for the reassociation */
	setup_timer(&Adapter->reassoc_timer, libertas_reassoc_timer_fn,
			(unsigned long)priv);	
#endif                          /* REASSOCIATION */

	/* download fimrware etc. */
	if ((ret = wlan_setup_station_hw(priv)) != WLAN_STATUS_SUCCESS) {
		del_timer_sync(&Adapter->command_timer);
#ifdef REASSOCIATION
		del_timer_sync(&Adapter->reassoc_timer);
#endif
		goto done;
	}

	/* init 802.11d */
	libertas_init_11d(priv);

	ret = WLAN_STATUS_SUCCESS;
done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function frees the structure of adapter
 *    
 *  @param priv    A pointer to wlan_private structure
 *  @return 	   n/a
 */
void libertas_free_adapter(wlan_private * priv)
{
	wlan_adapter *Adapter = priv->adapter;

	ENTER();

	if (!Adapter) {
		dprintk(1, "Why double free adapter?:)\n");
		return;
	}

	dprintk(1, "Free Command buffer\n");
	libertas_free_cmd_buffer(priv);

	dprintk(1, "Free CommandTimer\n");
	del_timer(&Adapter->command_timer);
#ifdef REASSOCIATION
	dprintk(1, "Free reassoc_timer\n");
	del_timer(&Adapter->reassoc_timer);
#endif				/* REASSOCIATION */

	dprintk(1, "Free ScanTable\n");
	if (Adapter->ScanTable) {
		kfree(Adapter->ScanTable);
		Adapter->ScanTable = NULL;
	}

	dprintk(1, "Free Adapter\n");

	/* Free the adapter object itself */
	kfree(Adapter);
	priv->adapter = NULL;
	LEAVE();
}

/** 
 *  @brief This function handles the timeout of command sending.
 *  It will re-send the same command again.
 *  
 *  @param FunctionContext    A pointer to FunctionContext
 *  @return 	   n/a
 */
static void command_timer_fn(unsigned long data)
{
	wlan_private *priv = (wlan_private *)data;
	wlan_adapter *Adapter = priv->adapter;
	struct CmdCtrlNode *pTempNode;
	ulong flags;

	ENTER();

	printk(KERN_INFO "command_timer_fn fired.\n");

	pTempNode = Adapter->CurCmd;

	if (!Adapter->fw_ready)
		return;

	if (pTempNode == NULL) {
		dprintk(1, "PTempnode Empty\n");
		return;
	}

	spin_lock_irqsave(&Adapter->driver_lock, flags);
	Adapter->CurCmd = NULL;
	spin_unlock_irqrestore(&Adapter->driver_lock, flags);

	dprintk(1, "Re-sending same command as it timeout...!\n");
	libertas_queue_cmd(Adapter, pTempNode, 0);

	wake_up_interruptible(&priv->MainThread.waitQ);

	LEAVE();
	return;
}

#ifdef REASSOCIATION
/** 
 *  @brief This function triggers re-association by waking up
 *  re-assoc thread.
 *  
 *  @param FunctionContext    A pointer to FunctionContext
 *  @return 	   n/a
 */
void libertas_reassoc_timer_fn(unsigned long data)
{
	wlan_private *priv = (wlan_private *)data;
	wlan_adapter *Adapter = priv->adapter;

	ENTER();

	dprintk(1, "reassoc_timer fired.\n");
	if (Adapter->PSState != PS_STATE_FULL_POWER) {
		/* wait until Exit_PS command returns */
		mod_timer(&Adapter->reassoc_timer, jiffies + 1*HZ);
		dprintk(1, "libertas_reassoc_timer_fn(PSState=%d) waiting"
		       "for Exit_PS done\n", Adapter->PSState);
		LEAVE();
		return;
	}

	dprintk(1, "Waking Up the Event Thread\n");

	wake_up_interruptible(&priv->ReassocThread.waitQ);

	LEAVE();
	return;
}
#endif				/* REASSOCIATION */
