/** @file wlan_tx.c
  * @brief This file contains the handling of TX in wlan driver.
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
	12/13/05: Add Proprietary periodic sleep support
	01/05/06: Add kernel 2.6.x support	
	04/06/06: Add TSPEC, queue metrics, and MSDU expiry support
********************************************************/

#include <linux/netdevice.h>

#include "hostcmd.h"
#include "radiotap.h"
#include "sbi.h"
#include "wlan_decl.h"
#include "wlan_defs.h"
#include "wlan_dev.h"
#include "wlan_wext.h"

/**
 *  @brief This function converts Tx/Rx rates from IEEE80211_RADIOTAP_RATE 
 *  units (500 Kb/s) into Marvell WLAN format (see Table 8 in Section 3.2.1)
 *
 *  @param rate    Input rate
 *  @return      Output Rate (0 if invalid)
 */
static u32 convert_radiotap_rate_to_mv(u8 rate)
{
	switch (rate) {
	case 2:		/*   1 Mbps */
		return 0 | (1 << 4);
	case 4:		/*   2 Mbps */
		return 1 | (1 << 4);
	case 11:		/* 5.5 Mbps */
		return 2 | (1 << 4);
	case 22:		/*  11 Mbps */
		return 3 | (1 << 4);
	case 12:		/*   6 Mbps */
		return 4 | (1 << 4);
	case 18:		/*   9 Mbps */
		return 5 | (1 << 4);
	case 24:		/*  12 Mbps */
		return 6 | (1 << 4);
	case 36:		/*  18 Mbps */
		return 7 | (1 << 4);
	case 48:		/*  24 Mbps */
		return 8 | (1 << 4);
	case 72:		/*  36 Mbps */
		return 9 | (1 << 4);
	case 96:		/*  48 Mbps */
		return 10 | (1 << 4);
	case 108:		/*  54 Mbps */
		return 11 | (1 << 4);
	}
	return 0;
}

/** 
 *  @brief This function processes a single packet and sends
 *  to IF layer
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @param skb     A pointer to skb which includes TX packet
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int SendSinglePacket(wlan_private * priv, struct sk_buff *skb)
{
	wlan_adapter *Adapter = priv->adapter;
	int ret = WLAN_STATUS_SUCCESS;
	struct TxPD LocalTxPD;
	struct TxPD *pLocalTxPD = &LocalTxPD;
	u8 *p802x_hdr;
	struct TxRadiotapHdr *pradiotap_hdr;
	u32 new_rate;
	u8 *ptr = priv->adapter->TmpTxBuf;

	ENTER();

	if (priv->adapter->SurpriseRemoved)
		return WLAN_STATUS_FAILURE;

	if ((priv->adapter->debugmode & MRVDRV_DEBUG_TX_PATH) != 0)
		HEXDUMP("TX packet: ", skb->data,
			 min_t(unsigned int, skb->len, 100));

	if (!skb->len || (skb->len > MRVDRV_ETH_TX_PACKET_BUFFER_SIZE)) {
		dprintk(1, "Tx Error: Bad skb length %d : %d\n",
		       skb->len, MRVDRV_ETH_TX_PACKET_BUFFER_SIZE);
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	memset(pLocalTxPD, 0, sizeof(struct TxPD));

	pLocalTxPD->TxPacketLength = skb->len;
#if 0
	if (Adapter->PSState != PS_STATE_FULL_POWER) {
		if (libertas_check_last_packet_indication(priv)) {
			Adapter->TxLockFlag = 1;
			pLocalTxPD->PowerMgmt =
			    MRVDRV_TxPD_POWER_MGMT_LAST_PACKET;
		}
	}
#endif
	/* offset of actual data */
	pLocalTxPD->TxPacketLocation = sizeof(struct TxPD);

	/* TxCtrl set by user or default */
	pLocalTxPD->TxControl = Adapter->PktTxCtrl;

	p802x_hdr = skb->data;
	if (priv->adapter->radiomode == WLAN_RADIOMODE_RADIOTAP) {

		/* locate radiotap header */
		pradiotap_hdr = (struct TxRadiotapHdr *)skb->data;

		/* set TxPD fields from the radiotap header */
		new_rate = convert_radiotap_rate_to_mv(pradiotap_hdr->rate);
		if (new_rate != 0) {
			/* erase TxControl[4:0] */
			pLocalTxPD->TxControl &= ~0x1f;
			/* write new TxControl[4:0] */
			pLocalTxPD->TxControl |= new_rate;
		}

		/* skip the radiotap header */
		p802x_hdr += sizeof(struct TxRadiotapHdr);
		pLocalTxPD->TxPacketLength -= sizeof(struct TxRadiotapHdr);

	}
	/* copy destination address from 802.3 or 802.11 header */
	if (priv->adapter->linkmode == WLAN_LINKMODE_802_11)
		memcpy(pLocalTxPD->TxDestAddrHigh, p802x_hdr + 4, ETH_ALEN);
	else
		memcpy(pLocalTxPD->TxDestAddrHigh, p802x_hdr, ETH_ALEN);

	HEXDUMP("TxPD", (u8 *) pLocalTxPD, sizeof(struct TxPD));
	
	if (IS_MESH_FRAME(skb)) {
		pLocalTxPD->TxControl |= TxPD_MESH_FRAME;
	}

	memcpy(ptr, pLocalTxPD, sizeof(struct TxPD));

	ptr += sizeof(struct TxPD);

	HEXDUMP("Tx Data", (u8 *) p802x_hdr, pLocalTxPD->TxPacketLength);
	memcpy(ptr, p802x_hdr, pLocalTxPD->TxPacketLength);
	ret = libertas_sbi_host_to_card(priv, MVMS_DAT,
			       priv->adapter->TmpTxBuf,
			       pLocalTxPD->TxPacketLength +
			       sizeof(struct TxPD));

	if (ret) {
		dprintk(1, "Tx Error: libertas_sbi_host_to_card failed: 0x%X\n", ret);
		goto done;
	}

	dprintk(1, "SendSinglePacket succeeds\n");

      done:
	if (!ret) {
		priv->stats.tx_packets++;
		priv->stats.tx_bytes += skb->len;
	} else {
		priv->stats.tx_dropped++;
		priv->stats.tx_errors++;
	}

	if (!ret && priv->adapter->radiomode == WLAN_RADIOMODE_RADIOTAP) {
		/* Keep the skb to echo it back once Tx feedback is 
		   received from FW */
		skb_orphan(skb);
		/* stop processing outgoing pkts */
		netif_stop_queue(priv->wlan_dev.netdev);
		/* freeze any packets already in our queues */
		priv->adapter->TxLockFlag = 1;
	} else {
		dev_kfree_skb_any(skb);
		priv->adapter->CurrentTxSkb = NULL;
	}

	LEAVE();
	return ret;
}


void libertas_tx_runqueue(wlan_private *priv)
{
	wlan_adapter *adapter = priv->adapter;
	int i;

	spin_lock(&adapter->txqueue_lock);
	for (i = 0; i < adapter->tx_queue_idx; i++) {
	 	struct sk_buff *skb = adapter->tx_queue_ps[i];
		spin_unlock(&adapter->txqueue_lock);
		SendSinglePacket(priv, skb);
		spin_lock(&adapter->txqueue_lock);
	}
	adapter->tx_queue_idx = 0;
	spin_unlock(&adapter->txqueue_lock);
}

static void wlan_tx_queue(wlan_private *priv, struct sk_buff *skb)
{
	wlan_adapter *adapter = priv->adapter;

	spin_lock(&adapter->txqueue_lock);

	WARN_ON(priv->adapter->tx_queue_idx >= NR_TX_QUEUE);
	adapter->tx_queue_ps[adapter->tx_queue_idx++] = skb;
	if (adapter->tx_queue_idx == NR_TX_QUEUE)
		netif_stop_queue(priv->wlan_dev.netdev);
	else
		netif_start_queue(priv->wlan_dev.netdev);

	spin_unlock(&adapter->txqueue_lock);
}

/** 
 *  @brief This function checks the conditions and sends packet to IF
 *  layer if everything is ok.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @return 	   n/a
 */
int libertas_process_tx(wlan_private * priv, struct sk_buff *skb)
{
	int ret = WLAN_STATUS_FAILURE;

	ENTER();

	HEXDUMP("TX Data", skb->data, min_t(unsigned int, skb->len, 100));

	if (priv->wlan_dev.dnld_sent) {
		printk(KERN_ALERT "TX Error: dnld_sent = %d, not sending\n",
		       priv->wlan_dev.dnld_sent);
		goto done;
	}

	if ((priv->adapter->PSState == PS_STATE_SLEEP) ||
	    (priv->adapter->PSState == PS_STATE_PRE_SLEEP)) {
		wlan_tx_queue(priv, skb);
		return ret;
	}

	priv->adapter->CurrentTxSkb = skb;

	ret = SendSinglePacket(priv, skb);
done:
	LEAVE();
	return ret;
}

#if 0
/** 
 *  @brief This function tells firmware to send a NULL data packet.
 *  
 *  @param priv     A pointer to wlan_private structure
 *  @param pwr_mgmt indicate if power management bit should be 0 or 1
 *  @return 	    n/a
 */
int libertas_send_null_packet(wlan_private * priv, u8 pwr_mgmt)
{
	wlan_adapter *Adapter = priv->adapter;
	struct TxPD txpd;
	int ret = WLAN_STATUS_SUCCESS;
	u8 *ptr = priv->adapter->TmpTxBuf;

	ENTER();

	if (priv->adapter->SurpriseRemoved) {
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	if (priv->adapter->MediaConnectStatus == WlanMediaStateDisconnected) {
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	memset(&txpd, 0, sizeof(struct TxPD));

	txpd.TxControl = Adapter->PktTxCtrl;
	txpd.PowerMgmt = pwr_mgmt;
	txpd.TxPacketLocation = sizeof(struct TxPD);

	memcpy(ptr, &txpd, sizeof(struct TxPD));

	ret = libertas_sbi_host_to_card(priv, MVMS_DAT,
			       priv->adapter->TmpTxBuf, sizeof(struct TxPD));

	if (ret != 0) {
		dprintk(1, "TX Error: libertas_send_null_packet failed!\n");
		goto done;
	}

done:
	LEAVE();
	return ret;
}
#endif

/** 
 *  @brief This function check if we need send last packet indication.
 *  
 *  @param priv     A pointer to wlan_private structure
 *
 *  @return 	   TRUE or FALSE
 */
u8 libertas_check_last_packet_indication(wlan_private * priv)
{
	wlan_adapter *Adapter = priv->adapter;
	u8 ret = 0;
	if (Adapter->sleep_period.period == 0)
		goto done;
done:
	return ret;
}

/** 
 *  @brief This function sends to the host the last transmitted packet,
 *  filling the radiotap headers with transmission information.
 *  
 *  @param priv     A pointer to wlan_private structure
 *  @param status   A 32 bit value containing transmission status.
 *
 *  @returns void
 */
void libertas_send_tx_feedback(wlan_private * priv)
{
	wlan_adapter *Adapter = priv->adapter;
	struct TxRadiotapHdr *radiotap_hdr;
	u32 status = Adapter->EventCause;
	int txfail;
	int try_count;

	if (Adapter->radiomode != WLAN_RADIOMODE_RADIOTAP ||
	    Adapter->CurrentTxSkb == NULL)
		return;

	radiotap_hdr = (struct TxRadiotapHdr *)Adapter->CurrentTxSkb->data;

	if ((Adapter->debugmode & MRVDRV_DEBUG_TX_PATH) != 0)
		HEXDUMP("TX feedback: ", (u8 *) radiotap_hdr,
			min_t(unsigned int, Adapter->CurrentTxSkb->len, 100));

	txfail = (status >> 24);

#if 0
	/* The version of roofnet that we've tested does not use this yet 
	 * But it may be used in the future.
	 */
	if (txfail)
		radiotap_hdr->flags &= IEEE80211_RADIOTAP_F_TX_FAIL;
#endif
	try_count = (status >> 16) & 0xff;
	radiotap_hdr->data_retries = (try_count) ?
	    (1 + Adapter->TxRetryCount - try_count) : 0;
	libertas_upload_rx_packet(priv, Adapter->CurrentTxSkb);
	Adapter->CurrentTxSkb = NULL;
	priv->adapter->TxLockFlag = 0;
	if (priv->adapter->MediaConnectStatus == WlanMediaStateConnected)
		netif_wake_queue(priv->wlan_dev.netdev);
}
