/** @file wlan_main.c
  *  
  * @brief This file contains the major functions in WLAN
  * driver. It includes init, exit, open, close and main
  * thread etc..
  * 
  */
/**
  * @mainpage M-WLAN Linux Driver
  *
  * @section overview_sec Overview
  *
  * The M-WLAN is a Linux reference driver for Marvell
  * 802.11 (a/b/g) WLAN chipset.
  * 
  * @section copyright_sec Copyright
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
	09/30/05: Add Doxygen format comments
	12/09/05: Add TX_QUEUE support	
	01/05/06: Add kernel 2.6.x support	
	01/11/06: Change compile flag BULVERDE_SDIO to SD to support
	          Monahans/Zylonite
	01/11/06: Conditionalize new scan/join functions.
	01/12/06: Add TxLockFlag for UAPSD power save mode 
	          and Proprietary Periodic sleep support
	02/13/06: Add a patch for USB interoperability issue
********************************************************/

#include <linux/delay.h>
#include <linux/freezer.h>
#include <linux/etherdevice.h>
#include <linux/netdevice.h>
#include <linux/if_arp.h>

#include <net/iw_handler.h>

#include "host.h"
#include "sbi.h"
#include "wlan_decl.h"
#include "wlan_dev.h"
#include "wlan_fw.h"
#include "wlan_wext.h"
#include "wlan_debugfs.h"
#include "wlan_assoc.h"

#ifdef REASSOCIATION
#include "wlan_join.h"
#endif

#ifdef ENABLE_PM
static struct pm_dev *wlan_pm_dev = NULL;
#endif

#define WLAN_TX_PWR_DEFAULT		20	/*100mW */
#define WLAN_TX_PWR_US_DEFAULT		20	/*100mW */
#define WLAN_TX_PWR_JP_DEFAULT		16	/*50mW */
#define WLAN_TX_PWR_FR_DEFAULT		20	/*100mW */
#define WLAN_TX_PWR_EMEA_DEFAULT	20	/*100mW */

/* Format { Channel, Frequency (MHz), MaxTxPower } */
/* Band: 'B/G', Region: USA FCC/Canada IC */
static struct chan_freq_power channel_freq_power_US_BG[] = {
	{1, 2412, WLAN_TX_PWR_US_DEFAULT},
	{2, 2417, WLAN_TX_PWR_US_DEFAULT},
	{3, 2422, WLAN_TX_PWR_US_DEFAULT},
	{4, 2427, WLAN_TX_PWR_US_DEFAULT},
	{5, 2432, WLAN_TX_PWR_US_DEFAULT},
	{6, 2437, WLAN_TX_PWR_US_DEFAULT},
	{7, 2442, WLAN_TX_PWR_US_DEFAULT},
	{8, 2447, WLAN_TX_PWR_US_DEFAULT},
	{9, 2452, WLAN_TX_PWR_US_DEFAULT},
	{10, 2457, WLAN_TX_PWR_US_DEFAULT},
	{11, 2462, WLAN_TX_PWR_US_DEFAULT}
};

/* Band: 'B/G', Region: Europe ETSI */
static struct chan_freq_power channel_freq_power_EU_BG[] = {
	{1, 2412, WLAN_TX_PWR_EMEA_DEFAULT},
	{2, 2417, WLAN_TX_PWR_EMEA_DEFAULT},
	{3, 2422, WLAN_TX_PWR_EMEA_DEFAULT},
	{4, 2427, WLAN_TX_PWR_EMEA_DEFAULT},
	{5, 2432, WLAN_TX_PWR_EMEA_DEFAULT},
	{6, 2437, WLAN_TX_PWR_EMEA_DEFAULT},
	{7, 2442, WLAN_TX_PWR_EMEA_DEFAULT},
	{8, 2447, WLAN_TX_PWR_EMEA_DEFAULT},
	{9, 2452, WLAN_TX_PWR_EMEA_DEFAULT},
	{10, 2457, WLAN_TX_PWR_EMEA_DEFAULT},
	{11, 2462, WLAN_TX_PWR_EMEA_DEFAULT},
	{12, 2467, WLAN_TX_PWR_EMEA_DEFAULT},
	{13, 2472, WLAN_TX_PWR_EMEA_DEFAULT}
};

/* Band: 'B/G', Region: Spain */
static struct chan_freq_power channel_freq_power_SPN_BG[] = {
	{10, 2457, WLAN_TX_PWR_DEFAULT},
	{11, 2462, WLAN_TX_PWR_DEFAULT}
};

/* Band: 'B/G', Region: France */
static struct chan_freq_power channel_freq_power_FR_BG[] = {
	{10, 2457, WLAN_TX_PWR_FR_DEFAULT},
	{11, 2462, WLAN_TX_PWR_FR_DEFAULT},
	{12, 2467, WLAN_TX_PWR_FR_DEFAULT},
	{13, 2472, WLAN_TX_PWR_FR_DEFAULT}
};

/* Band: 'B/G', Region: Japan */
static struct chan_freq_power channel_freq_power_JPN_BG[] = {
	{1, 2412, WLAN_TX_PWR_JP_DEFAULT},
	{2, 2417, WLAN_TX_PWR_JP_DEFAULT},
	{3, 2422, WLAN_TX_PWR_JP_DEFAULT},
	{4, 2427, WLAN_TX_PWR_JP_DEFAULT},
	{5, 2432, WLAN_TX_PWR_JP_DEFAULT},
	{6, 2437, WLAN_TX_PWR_JP_DEFAULT},
	{7, 2442, WLAN_TX_PWR_JP_DEFAULT},
	{8, 2447, WLAN_TX_PWR_JP_DEFAULT},
	{9, 2452, WLAN_TX_PWR_JP_DEFAULT},
	{10, 2457, WLAN_TX_PWR_JP_DEFAULT},
	{11, 2462, WLAN_TX_PWR_JP_DEFAULT},
	{12, 2467, WLAN_TX_PWR_JP_DEFAULT},
	{13, 2472, WLAN_TX_PWR_JP_DEFAULT},
	{14, 2484, WLAN_TX_PWR_JP_DEFAULT}
};

/**
 * the structure for channel, frequency and power
 */
struct region_cfp_table {
	u8 region;
	struct chan_freq_power *cfp_BG;
	int cfp_no_BG;
};

/**
 * the structure for the mapping between region and CFP
 */
static struct region_cfp_table region_cfp_table[] = {
	{0x10,			/*US FCC */
	 channel_freq_power_US_BG,
	 sizeof(channel_freq_power_US_BG) / sizeof(struct chan_freq_power),
	 }
	,
	{0x20,			/*CANADA IC */
	 channel_freq_power_US_BG,
	 sizeof(channel_freq_power_US_BG) / sizeof(struct chan_freq_power),
	 }
	,
	{0x30, /*EU*/ channel_freq_power_EU_BG,
	 sizeof(channel_freq_power_EU_BG) / sizeof(struct chan_freq_power),
	 }
	,
	{0x31, /*SPAIN*/ channel_freq_power_SPN_BG,
	 sizeof(channel_freq_power_SPN_BG) / sizeof(struct chan_freq_power),
	 }
	,
	{0x32, /*FRANCE*/ channel_freq_power_FR_BG,
	 sizeof(channel_freq_power_FR_BG) / sizeof(struct chan_freq_power),
	 }
	,
	{0x40, /*JAPAN*/ channel_freq_power_JPN_BG,
	 sizeof(channel_freq_power_JPN_BG) / sizeof(struct chan_freq_power),
	 }
	,
/*Add new region here */
};

/**
 * the rates supported by the card
 */
u8 libertas_wlan_data_rates[WLAN_SUPPORTED_RATES] =
    { 0x02, 0x04, 0x0B, 0x16, 0x00, 0x0C, 0x12,
	0x18, 0x24, 0x30, 0x48, 0x60, 0x6C, 0x00
};

/**
 * the rates supported
 */
u8 libertas_supported_rates[G_SUPPORTED_RATES] =
    { 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6c,
0 };

/**
 * the rates supported for ad-hoc G mode
 */
u8 libertas_adhoc_rates_g[G_SUPPORTED_RATES] =
    { 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6c,
0 };

/**
 * the rates supported for ad-hoc B mode
 */
u8 libertas_adhoc_rates_b[4] = { 0x82, 0x84, 0x8b, 0x96 };

/**
 * the global variable of a pointer to wlan_private
 * structure variable
 */
static wlan_private *wlanpriv = NULL;

#define MAX_DEVS 5
static struct net_device *libertas_devs[MAX_DEVS];
static int libertas_found = 0;

/**
 * the table to keep region code
 */
u16 libertas_region_code_to_index[MRVDRV_MAX_REGION_CODE] =
    { 0x10, 0x20, 0x30, 0x31, 0x32, 0x40 };

static u8 *default_fw_name = "usb8388.bin";
extern u8 *libertas_fw_name;

/** 
 * Attributes exported through sysfs 
 */
#define to_net_dev(class) container_of(class, struct net_device, class_dev)

/**
 * @brief Get function for sysfs attribute libertas_mpp 
 */
ssize_t libertas_mpp_get(struct class_device * dev, char * buf) {
	static struct HostCmd_DS_MESH_ACCESS mesh_access;

	memset(&mesh_access, 0, sizeof(mesh_access));
	libertas_prepare_and_send_command(to_net_dev(dev)->priv,
			HostCmd_CMD_MESH_ACCESS, 
			HostCmd_ACT_MESH_GET_MPP,
			HostCmd_OPTION_WAITFORRSP, 0, (void *)&mesh_access);

	return snprintf(buf, 3, "%d\n", mesh_access.data[0]); 
}

/**
 * @brief Set function for sysfs attribute libertas_mpp 
 */
ssize_t libertas_mpp_set(struct class_device * dev, const char * buf, 
		size_t count) { 
	static struct HostCmd_DS_MESH_ACCESS mesh_access;


	memset(&mesh_access, 0, sizeof(mesh_access));
	sscanf(buf, "%d", &(mesh_access.data[0])); 
	libertas_prepare_and_send_command((to_net_dev(dev))->priv, 
			HostCmd_CMD_MESH_ACCESS,
			HostCmd_ACT_MESH_SET_MPP,
			HostCmd_OPTION_WAITFORRSP, 0, (void *)&mesh_access);
	return strlen(buf);
}

/** 
 * libertas_mpp attribute to be exported per mshX interface
 * through sysfs (/sys/class/net/mshX/libertas-mpp)
 */
static CLASS_DEVICE_ATTR(libertas_mpp, 0644, libertas_mpp_get, 
		libertas_mpp_set );

/** 
 *  @brief Check if the device can be open and wait if necessary.
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS
 *
 * For USB adapter, on some systems the device open handler will be 
 * called before FW ready. Use the following flag check and wait 
 * function to work around the issue.
 *
 */
static int pre_open_check(struct net_device *dev) {
	wlan_private *priv = (wlan_private *) dev->priv;
	wlan_adapter *adapter = priv->adapter;
	int i = 0;

	while (!adapter->fw_ready && i < 20) {
		i++;
		msleep_interruptible(100);
	}
	if (!adapter->fw_ready) {
		printk(KERN_INFO
		       "FW not ready, pre_open_check() return failure\n");
		LEAVE();
		return WLAN_STATUS_FAILURE;
	}

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function opens the device
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int wlan_dev_open(struct net_device *dev)
{
	wlan_private *priv = (wlan_private *) dev->priv;
	wlan_adapter *adapter = priv->adapter;

	ENTER();


	priv->open = 1;

	if (adapter->MediaConnectStatus == WlanMediaStateConnected) {
		netif_carrier_on(priv->wlan_dev.netdev);
	} else
		netif_carrier_off(priv->wlan_dev.netdev);

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}
/** 
 *  @brief This function opens the mshX interface
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int mesh_open(struct net_device *dev)
{
	wlan_private *priv = (wlan_private *) dev->priv ;
	
	if(pre_open_check(dev) == WLAN_STATUS_FAILURE)
		return WLAN_STATUS_FAILURE;
	priv->mesh_open = 1 ;
	netif_start_queue(priv->mesh_dev);
	if (priv->infra_open == 0)
		return wlan_dev_open(priv->wlan_dev.netdev) ;
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function opens the ethX interface
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int wlan_open(struct net_device *dev)
{
	wlan_private *priv = (wlan_private *) dev->priv ;
	
	if(pre_open_check(dev) == WLAN_STATUS_FAILURE)
		return WLAN_STATUS_FAILURE;
	priv->infra_open = 1 ;
	netif_wake_queue(priv->wlan_dev.netdev);
	if (priv->open == 0)
		return wlan_dev_open(priv->wlan_dev.netdev) ;
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function closes the network device
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int wlan_dev_close(struct net_device *dev)
{
	wlan_private *priv = dev->priv;

	ENTER();

	netif_carrier_off(priv->wlan_dev.netdev);
	priv->open = 0;

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function closes the mshX interface
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int mesh_close(struct net_device *dev)
{
	wlan_private *priv = (wlan_private *) (dev->priv);
	
	priv->mesh_open = 0;
	netif_stop_queue(priv->mesh_dev);
	if (priv->infra_open == 0)
		return wlan_dev_close( ((wlan_private *) dev->priv)->wlan_dev.netdev) ;
	else
		return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function closes the ethX interface
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int wlan_close(struct net_device *dev) {
	wlan_private *priv = (wlan_private *) dev->priv;
	
	netif_stop_queue(priv->wlan_dev.netdev);
	priv->infra_open = 0;
	if (priv->mesh_open == 0)
		return wlan_dev_close( ((wlan_private *) dev->priv)->wlan_dev.netdev) ;
	else
		return WLAN_STATUS_SUCCESS;
}


#ifdef ENABLE_PM

/** 
 *  @brief This function is a callback function. it is called by
 *  kernel to enter or exit power saving mode.
 *  
 *  @param pmdev   A pointer to pm_dev
 *  @param pmreq   pm_request_t
 *  @param pmdata  A pointer to pmdata
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_pm_callback(struct pm_dev *pmdev, pm_request_t pmreq,
			    void *pmdata)
{
	wlan_private *priv = wlanpriv;
	wlan_adapter *Adapter = priv->adapter;
	struct net_device *dev = priv->wlan_dev.netdev;

	dprintk(1, "WPRM_PM_CALLBACK: pmreq = %d.\n", pmreq);

	switch (pmreq) {
	case PM_SUSPEND:
		dprintk(1, "WPRM_PM_CALLBACK: enter PM_SUSPEND.\n");

		/* in associated mode */
		if (Adapter->MediaConnectStatus == WlanMediaStateConnected) {
			if ((Adapter->PSState != PS_STATE_SLEEP)
			    ) {
				dprintk(1,
				       "wlan_pm_callback: can't enter sleep mode\n");
				return WLAN_STATUS_FAILURE;
			} else {

				/*
				 * Detach the network interface
				 * if the network is running
				 */
				if (netif_running(dev)) {
					netif_device_detach(dev);
					dprintk(1,
					       "netif_device_detach().\n");
				}
				libertas_sbi_suspend(priv);
			}
			break;
		}

		/* in non associated mode */

		/*
		 * Detach the network interface 
		 * if the network is running
		 */
		if (netif_running(dev))
			netif_device_detach(dev);

		/* 
		 * Storing and restoring of the regs be taken care 
		 * at the driver rest will be done at wlan driver
		 * this makes driver independent of the card
		 */

		libertas_sbi_suspend(priv);

		break;

	case PM_RESUME:
		/* in associated mode */
		if (Adapter->MediaConnectStatus == WlanMediaStateConnected) {
			{
				/*
				 * Bring the inteface up first
				 * This case should not happen still ...
				 */
				libertas_sbi_resume(priv);

				/*
				 * Attach the network interface
				 * if the network is running
				 */
				if (netif_running(dev)) {
					netif_device_attach(dev);
					dprintk(1,
					       "after netif_device_attach().\n");
				}
				dprintk(1,
				       "After netif attach, in associated mode.\n");
			}
			break;
		}

		/* in non associated mode */

		/*
		 * Bring the inteface up first 
		 * This case should not happen still ...
		 */

		libertas_sbi_resume(priv);

		if (netif_running(dev))
			netif_device_attach(dev);

		dprintk(1, "after netif attach, in NON associated mode.\n");
		break;
	}

	return WLAN_STATUS_SUCCESS;
}
#endif				/* ENABLE_PM */

/** 
 *  @brief This function handles packet transmission
 *  
 *  @param skb     A pointer to sk_buff structure
 *  @param dev     A pointer to net_device structure
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_hard_start_xmit(struct sk_buff *skb, struct net_device *dev)
{
	int ret = 0;
	wlan_private *priv = dev->priv;

	ENTER();

	if (priv->wlan_dev.dnld_sent || priv->adapter->TxLockFlag) {
		priv->stats.tx_dropped++;
		goto done;
	}

	netif_stop_queue(priv->wlan_dev.netdev);

	if (libertas_process_tx(priv, skb) == 0)
		dev->trans_start = jiffies;
done:
	LEAVE();
	return ret;
}

/**
 * @brief Mark mesh packets and handover them to wlan_hard_start_xmit
 *
 */
static int mesh_pre_start_xmit(struct sk_buff *skb, struct net_device *dev)
{
	wlan_private *priv = dev->priv;
	ENTER();
	SET_MESH_FRAME(skb);
	LEAVE();

	return wlan_hard_start_xmit(skb, priv->wlan_dev.netdev);
}

/**
 * @brief Mark non-mesh packets and handover them to wlan_hard_start_xmit
 *
 */
static int wlan_pre_start_xmit(struct sk_buff *skb, struct net_device *dev) {
	ENTER();
	UNSET_MESH_FRAME(skb);
	LEAVE();
	return wlan_hard_start_xmit(skb, dev);
}

/** 
 *  @brief This function handles the timeout of packet
 *  transmission
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   n/a
 */
static void wlan_tx_timeout(struct net_device *dev)
{
	wlan_private *priv = (wlan_private *) dev->priv;

	ENTER();

	printk(KERN_ERR "tx watch dog timeout!\n");

	priv->wlan_dev.dnld_sent = DNLD_RES_RECEIVED;
	dev->trans_start = jiffies;

	if (priv->adapter->CurrentTxSkb) {
		if (priv->adapter->radiomode == WLAN_RADIOMODE_RADIOTAP) {
			/* If we are here, we have not received feedback from
			   the previous packet.  Assume TX_FAIL and move on. */
			priv->adapter->EventCause = 0x01000000;
			libertas_send_tx_feedback(priv);
		} else
			wake_up_interruptible(&priv->MainThread.waitQ);
	} else if (priv->adapter->MediaConnectStatus == WlanMediaStateConnected)
		netif_wake_queue(priv->wlan_dev.netdev);

	LEAVE();
}

/** 
 *  @brief This function returns the network statistics
 *  
 *  @param dev     A pointer to wlan_private structure
 *  @return 	   A pointer to net_device_stats structure
 */
static struct net_device_stats *wlan_get_stats(struct net_device *dev)
{
	wlan_private *priv = (wlan_private *) dev->priv;

	return &priv->stats;
}

/** 
 *  @brief This function sets the MAC address to firmware.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @param pRxPD   A pointer to RxPD structure of received packet
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_set_mac_address(struct net_device *dev, void *addr)
{
	int ret = WLAN_STATUS_SUCCESS;
	wlan_private *priv = (wlan_private *) dev->priv;
	wlan_adapter *Adapter = priv->adapter;
	struct sockaddr *pHwAddr = (struct sockaddr *)addr;

	ENTER();

	memset(Adapter->CurrentAddr, 0, ETH_ALEN);

	/* dev->dev_addr is 8 bytes */
	HEXDUMP("dev->dev_addr:", dev->dev_addr, ETH_ALEN);

	HEXDUMP("addr:", pHwAddr->sa_data, ETH_ALEN);
	memcpy(Adapter->CurrentAddr, pHwAddr->sa_data, ETH_ALEN);

	ret = libertas_prepare_and_send_command(priv, HostCmd_CMD_802_11_MAC_ADDRESS,
				    HostCmd_ACT_SET,
				    HostCmd_OPTION_WAITFORRSP, 0, NULL);

	if (ret) {
		dprintk(1, "set mac address failed.\n");
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	HEXDUMP("Adapter->MacAddr:", Adapter->CurrentAddr, ETH_ALEN);
	memcpy(dev->dev_addr, Adapter->CurrentAddr, ETH_ALEN);
	memcpy(((wlan_private *) dev->priv)->mesh_dev->dev_addr, Adapter->CurrentAddr, ETH_ALEN);

      done:
	LEAVE();
	return ret;
}

static int wlan_copy_multicast_address(wlan_adapter * Adapter,
				     struct net_device *dev)
{
	int i = 0;
	struct dev_mc_list *mcptr = dev->mc_list;

	for (i = 0; i < dev->mc_count; i++) {
		memcpy(&Adapter->MulticastList[i], mcptr->dmi_addr, ETH_ALEN);
		mcptr = mcptr->next;
	}

	return i;

}

/** 
 *  @brief This function sets multicast addresses to firmware
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   n/a
 */
static void wlan_set_multicast_list(struct net_device *dev)
{
	wlan_private *priv = dev->priv;
	wlan_adapter *Adapter = priv->adapter;
	int OldPacketFilter;

	ENTER();

	OldPacketFilter = Adapter->CurrentPacketFilter;

	if (dev->flags & IFF_PROMISC) {
		dprintk(1, "Enable Promiscuous mode\n");
		Adapter->CurrentPacketFilter |=
		    HostCmd_ACT_MAC_PROMISCUOUS_ENABLE;
		Adapter->CurrentPacketFilter &=
		    ~(HostCmd_ACT_MAC_ALL_MULTICAST_ENABLE |
		      HostCmd_ACT_MAC_MULTICAST_ENABLE);
	} else {
		/* Multicast */
		Adapter->CurrentPacketFilter &=
		    ~HostCmd_ACT_MAC_PROMISCUOUS_ENABLE;

		if (dev->flags & IFF_ALLMULTI || dev->mc_count >
		    MRVDRV_MAX_MULTICAST_LIST_SIZE) {
			dprintk(1, "Enabling All Multicast!\n");
			Adapter->CurrentPacketFilter |=
			    HostCmd_ACT_MAC_ALL_MULTICAST_ENABLE;
			Adapter->CurrentPacketFilter &=
			    ~HostCmd_ACT_MAC_MULTICAST_ENABLE;
		} else {
			Adapter->CurrentPacketFilter &=
			    ~HostCmd_ACT_MAC_ALL_MULTICAST_ENABLE;

			if (!dev->mc_count) {
				dprintk(1, "No multicast addresses - "
				       "disabling multicast!\n");
				Adapter->CurrentPacketFilter &=
				    ~HostCmd_ACT_MAC_MULTICAST_ENABLE;
			} else {
				int i;

				Adapter->CurrentPacketFilter |=
				    HostCmd_ACT_MAC_MULTICAST_ENABLE;

				Adapter->NumOfMulticastMACAddr =
				    wlan_copy_multicast_address(Adapter, dev);

				dprintk(1, "Multicast addresses: %d\n",
				       dev->mc_count);

				for (i = 0; i < dev->mc_count; i++) {
					dprintk(1, "Multicast address %d:"
					       "%x %x %x %x %x %x\n", i,
					       Adapter->MulticastList[i][0],
					       Adapter->MulticastList[i][1],
					       Adapter->MulticastList[i][2],
					       Adapter->MulticastList[i][3],
					       Adapter->MulticastList[i][4],
					       Adapter->MulticastList[i][5]);
				}
				/* set multicast addresses to firmware */
				libertas_prepare_and_send_command(priv,
						      HostCmd_CMD_MAC_MULTICAST_ADR,
						      HostCmd_ACT_GEN_SET, 0, 0,
						      NULL);
			}
		}
	}

	if (Adapter->CurrentPacketFilter != OldPacketFilter) {
		libertas_set_mac_packet_filter(priv);
	}

	LEAVE();
}

/** 
 *  @brief This function hanldes the major job in WLAN driver.
 *  it handles the event generated by firmware, rx data received
 *  from firmware and tx data sent from kernel.
 *  
 *  @param data    A pointer to wlan_thread structure
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int wlan_service_main_thread(void *data)
{
	struct wlan_thread *thread = data;
	wlan_private *priv = thread->priv;
	wlan_adapter *Adapter = priv->adapter;
	wait_queue_t wait;
	u8 ireg = 0;

	ENTER();

	wlan_activate_thread(thread);

	init_waitqueue_entry(&wait, current);

	for (;;) {
		dprintk(1, "main-thread 111: IntCounter=%d "
		       "CurrentTxSkb=%p dnld_sent=%d\n",
		       Adapter->IntCounter,
		       Adapter->CurrentTxSkb, priv->wlan_dev.dnld_sent);

		add_wait_queue(&thread->waitQ, &wait);
		set_current_state(TASK_INTERRUPTIBLE);
		spin_lock_irq(&Adapter->driver_lock);
		if ((Adapter->PSState == PS_STATE_SLEEP) ||
		    (!Adapter->IntCounter
		     && (priv->wlan_dev.dnld_sent || Adapter->CurCmd ||
			 list_empty(&Adapter->CmdPendingQ)))) {
			dprintk(1,
			       "main-thread sleeping... Conn=%d IntC=%d PS_Mode=%d PS_State=%d\n",
			       Adapter->MediaConnectStatus, Adapter->IntCounter,
			       Adapter->PSMode, Adapter->PSState);
			spin_unlock_irq(&Adapter->driver_lock);
			schedule();
		} else
			spin_unlock_irq(&Adapter->driver_lock);


		dprintk(1,
		       "main-thread 222 (waking up): IntCounter=%d CurrentTxSkb=%p "
		       "dnld_sent=%d\n", Adapter->IntCounter,
		       Adapter->CurrentTxSkb, priv->wlan_dev.dnld_sent);

		set_current_state(TASK_RUNNING);
		remove_wait_queue(&thread->waitQ, &wait);
		try_to_freeze();

		dprintk(1, "main-thread 333: IntCounter=%d CurrentTxSkb=%p "
		       "dnld_sent=%d\n",
		       Adapter->IntCounter,
		       Adapter->CurrentTxSkb, priv->wlan_dev.dnld_sent);

		if (kthread_should_stop()
		    || Adapter->SurpriseRemoved) {
			dprintk(1,
			       "main-thread: break from main thread: SurpriseRemoved=0x%x\n",
			       Adapter->SurpriseRemoved);
			break;
		}


		spin_lock_irq(&Adapter->driver_lock);
		if (Adapter->IntCounter) {
			u8 int_status;
			Adapter->IntCounter = 0;
			int_status = libertas_sbi_get_int_status(priv, &ireg);

			if (int_status) {
				dprintk(1,
				       "main-thread: reading HOST_INT_STATUS_REG failed\n");
				spin_unlock_irq(&Adapter->driver_lock);
				continue;
			}
			Adapter->HisRegCpy |= ireg;
		} 

		dprintk(1, "main-thread 444: IntCounter=%d CurrentTxSkb=%p "
		       "dnld_sent=%d\n",
		       Adapter->IntCounter,
		       Adapter->CurrentTxSkb, priv->wlan_dev.dnld_sent);

		/* Command response? */
		if (Adapter->HisRegCpy & HIS_CmdUpLdRdy) {
			dprintk(1, "main-thread: Cmd response ready.\n");

			Adapter->HisRegCpy &= ~HIS_CmdUpLdRdy;
			spin_unlock_irq(&Adapter->driver_lock);
			libertas_process_rx_command(priv);
			spin_lock_irq(&Adapter->driver_lock);
		}

		/* Any Card Event */
		if (Adapter->HisRegCpy & HIS_CardEvent) {
			dprintk(1, "main-thread: Card Event Activity.\n");

			Adapter->HisRegCpy &= ~HIS_CardEvent;

			if (libertas_sbi_read_event_cause(priv)) {
				printk(KERN_ALERT
				       "main-thread: libertas_sbi_read_event_cause failed.\n");
				spin_unlock_irq(&Adapter->driver_lock);
				continue;
			}
			spin_unlock_irq(&Adapter->driver_lock);
			libertas_process_event(priv);
		} else
			spin_unlock_irq(&Adapter->driver_lock);

		/* Check if we need to confirm Sleep Request received previously */
		if (Adapter->PSState == PS_STATE_PRE_SLEEP) {
			if (!priv->wlan_dev.dnld_sent && !Adapter->CurCmd) {
				if (Adapter->MediaConnectStatus ==
				    WlanMediaStateConnected) {
					dprintk(1,
					       "main_thread: PRE_SLEEP--IntCounter=%d CurrentTxSkb=%p "
					       "dnld_sent=%d CurCmd=%p, confirm now\n",
					       Adapter->IntCounter,
					       Adapter->CurrentTxSkb,
					       priv->wlan_dev.dnld_sent,
					       Adapter->CurCmd);

					libertas_ps_confirm_sleep(priv,
						       (u16) Adapter->PSMode);
				} else {
					/* workaround for firmware sending 
					 * deauth/linkloss event immediately 
					 * after sleep request, remove this
					 * after firmware fixes it
					 */
					Adapter->PSState = PS_STATE_AWAKE;
					printk(KERN_ALERT
					       "main-thread: ignore PS_SleepConfirm in non-connected state\n");
				}
			}
		}

		/* The PS state is changed during processing of Sleep Request
		 * event above
		 */
		if ((priv->adapter->PSState == PS_STATE_SLEEP) ||
		    (priv->adapter->PSState == PS_STATE_PRE_SLEEP))
			continue;

		/* Execute the next command */
		if (!priv->wlan_dev.dnld_sent && !Adapter->CurCmd)
			libertas_execute_next_command(priv);

		/* Wake-up command waiters which can't sleep in 
		 * libertas_prepare_and_send_command
		 */
		if (!Adapter->CurCmd && list_empty(&Adapter->CmdPendingQ)) {
			Adapter->is_cmd_pending = 0;
			wake_up_all(&Adapter->cmd_pending);
		}

		libertas_tx_runqueue(priv);
	}

	del_timer(&Adapter->command_timer);
	Adapter->is_cmd_pending = 0;
	wake_up_all(&Adapter->cmd_pending);
	wlan_deactivate_thread(thread);

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/**
 * @brief This function adds the card. it will probe the
 * card, allocate the wlan_priv and initialize the device. 
 *  
 *  @param card    A pointer to card
 *  @return 	   A pointer to wlan_private structure
 */
static wlan_private *wlan_add_card(void *card)
{
	struct net_device *dev = NULL;
	struct net_device *mesh_dev = NULL;
	wlan_private *priv = NULL;

	ENTER();

	/* Allocate an Ethernet device and register it */
	if (!(dev = alloc_etherdev(sizeof(wlan_private)))) {
		printk(KERN_ALERT "Init ethernet device failed!\n");
		return NULL;
	}

	priv = dev->priv;

	/* allocate buffer for wlan_adapter */
	if (!(priv->adapter = kmalloc(sizeof(wlan_adapter), GFP_KERNEL))) {
		printk(KERN_ALERT "Allocate buffer for wlan_adapter failed!\n");
		goto err_kmalloc;
	}

	/* Allocate a virtual mesh device */
	if (!(mesh_dev = alloc_netdev(0, "msh%d", ether_setup))) {
		dprintk(1, "Init ethernet device failed!\n");
		return NULL;
	}
	
	/* Both intervaces share the priv structure */
	mesh_dev->priv = priv;
		
	/* init wlan_adapter */
	memset(priv->adapter, 0, sizeof(wlan_adapter));

	priv->wlan_dev.netdev = dev;
	priv->wlan_dev.card = card;
	priv->mesh_open = 0;
	priv->infra_open = 0;
	priv->mesh_dev = mesh_dev;
	wlanpriv = priv;

	SET_MODULE_OWNER(dev);
	SET_MODULE_OWNER(mesh_dev);

	/* Setup the OS Interface to our functions */
	dev->open = wlan_open;
	dev->hard_start_xmit = wlan_pre_start_xmit;
	dev->stop = wlan_close;
	dev->do_ioctl = libertas_do_ioctl;
	dev->set_mac_address = wlan_set_mac_address;
	mesh_dev->open = mesh_open;
	mesh_dev->hard_start_xmit = mesh_pre_start_xmit;
	mesh_dev->stop = mesh_close;
	mesh_dev->do_ioctl = libertas_do_ioctl; 
	memcpy(mesh_dev->dev_addr, wlanpriv->wlan_dev.netdev->dev_addr, 
			sizeof(wlanpriv->wlan_dev.netdev->dev_addr));

#define	WLAN_WATCHDOG_TIMEOUT	(5 * HZ)

	dev->tx_timeout = wlan_tx_timeout;
	dev->get_stats = wlan_get_stats;
	dev->watchdog_timeo = WLAN_WATCHDOG_TIMEOUT;
	dev->ethtool_ops = &libertas_ethtool_ops;
	mesh_dev->get_stats = wlan_get_stats; 
	mesh_dev->ethtool_ops = &libertas_ethtool_ops;

#ifdef	WIRELESS_EXT
	dev->wireless_handlers = (struct iw_handler_def *)&libertas_handler_def;
	mesh_dev->wireless_handlers = (struct iw_handler_def *)&libertas_handler_def;
#endif
#define NETIF_F_DYNALLOC 16
	dev->features |= NETIF_F_DYNALLOC;
	dev->flags |= IFF_BROADCAST | IFF_MULTICAST;
	dev->set_multicast_list = wlan_set_multicast_list;

	INIT_LIST_HEAD(&priv->adapter->CmdFreeQ);
	INIT_LIST_HEAD(&priv->adapter->CmdPendingQ);

	spin_lock_init(&priv->adapter->driver_lock);
	init_waitqueue_head(&priv->adapter->cmd_pending);
	priv->adapter->is_cmd_pending = 0;

	dprintk(1, "Starting kthread...\n");
	priv->MainThread.priv = priv;
	wlan_create_thread(wlan_service_main_thread,
			   &priv->MainThread, "wlan_main_service");

	priv->assoc_thread =
		create_singlethread_workqueue("libertas_assoc");
	INIT_DELAYED_WORK(&priv->assoc_work, wlan_association_worker);

#ifdef REASSOCIATION
	priv->ReassocThread.priv = priv;
	wlan_create_thread(libertas_reassociation_thread,
			   &priv->ReassocThread, "wlan_reassoc_service");
#endif				/* REASSOCIATION */

	/*
	 * Register the device. Fillup the private data structure with
	 * relevant information from the card and request for the required
	 * IRQ. 
	 */
	if (libertas_sbi_register_dev(priv) < 0) {
		printk(KERN_INFO "Failed to register wlan device!\n");
		goto err_registerdev;
	}

	/* init FW and HW */
	if (libertas_init_fw(priv)) {
		dprintk(1, "Firmware Init Failed\n");
		goto err_registerdev;
	}

	if (register_netdev(dev)) {
		printk(KERN_ERR "Cannot register network device!\n");
		goto err_init_fw;
	}

	/* Register virtual mesh interface */
	if (register_netdev(mesh_dev)) {
		printk(KERN_INFO "Cannot register mesh virtual interface!\n");
		goto err_init_fw;
	}

	printk(KERN_INFO "%s: Marvell Wlan 802.11 Adapter ", dev->name);

	libertas_debugfs_init_one(priv, dev);
	
	if (libertas_found == MAX_DEVS)
		goto err_init_fw;
	libertas_devs[libertas_found] = dev;
	libertas_found++;
#ifdef ENABLE_PM
	if (!(wlan_pm_dev = pm_register(PM_UNKNOWN_DEV, 0, wlan_pm_callback)))
		printk(KERN_ALERT "Failed to register PM callback\n");
#endif
	if (class_device_create_file(&(mesh_dev->class_dev), &class_device_attr_libertas_mpp))
		goto err_create_file;

	LEAVE();
	return priv;

err_create_file:
	class_device_remove_file(&(mesh_dev->class_dev), &class_device_attr_libertas_mpp);
err_init_fw:
	libertas_sbi_unregister_dev(priv);
err_registerdev:
	/* Stop the thread servicing the interrupts */
	wake_up_interruptible(&priv->MainThread.waitQ);
	wlan_terminate_thread(&priv->MainThread);
#ifdef REASSOCIATION
	wake_up_interruptible(&priv->ReassocThread.waitQ);
	wlan_terminate_thread(&priv->ReassocThread);
#endif				/* REASSOCIATION */
	kfree(priv->adapter);
err_kmalloc:
	free_netdev(dev);
	free_netdev(mesh_dev);
	wlanpriv = NULL;

	LEAVE();
	return NULL;
}

void wake_pending_cmdnodes(wlan_private *priv)
{
	struct CmdCtrlNode *cmdnode;
	unsigned long flags;

	spin_lock_irqsave(&priv->adapter->driver_lock, flags);
	list_for_each_entry(cmdnode, &priv->adapter->CmdPendingQ, list) {
		cmdnode->CmdWaitQWoken = 1;
		wake_up_interruptible(&cmdnode->cmdwait_q);
	}
	spin_unlock_irqrestore(&priv->adapter->driver_lock, flags);
}


/** 
 *  @brief This function removes the card.
 *  
 *  @param priv    A pointer to card
 *  @return 	   WLAN_STATUS_SUCCESS
 */
static int wlan_remove_card(void *card)
{
	wlan_private *priv = libertas_sbi_get_priv(card);
	wlan_adapter *Adapter;
	struct net_device *dev;
	struct net_device *mesh_dev;
	union iwreq_data wrqu;
	int i;

	ENTER();

	if (!priv) {
		LEAVE();
		return WLAN_STATUS_SUCCESS;
	}

	Adapter = priv->adapter;

	if (!Adapter) {
		LEAVE();
		return WLAN_STATUS_SUCCESS;
	}

	dev = priv->wlan_dev.netdev;
	mesh_dev = priv->mesh_dev;

	netif_stop_queue(mesh_dev);
	netif_stop_queue(priv->wlan_dev.netdev);
	netif_carrier_off(priv->wlan_dev.netdev);

	wake_pending_cmdnodes(priv);

	class_device_remove_file(&(mesh_dev->class_dev), &class_device_attr_libertas_mpp);
	unregister_netdev(mesh_dev);
	unregister_netdev(dev);

	cancel_delayed_work(&priv->assoc_work);
	destroy_workqueue(priv->assoc_thread);

	if (Adapter->PSMode == Wlan802_11PowerModeMAX_PSP) {
		Adapter->PSMode = Wlan802_11PowerModeCAM;
		libertas_ps_wakeup(priv, HostCmd_OPTION_WAITFORRSP);
	}

	memset(wrqu.ap_addr.sa_data, 0xaa, ETH_ALEN);
	wrqu.ap_addr.sa_family = ARPHRD_ETHER;
	wireless_send_event(priv->wlan_dev.netdev, SIOCGIWAP, &wrqu, NULL);

#ifdef ENABLE_PM
	pm_unregister(wlan_pm_dev);
#endif

	Adapter->SurpriseRemoved = 1;

	/* Stop the thread servicing the interrupts */
	wlan_terminate_thread(&priv->MainThread);

#ifdef REASSOCIATION
	wlan_terminate_thread(&priv->ReassocThread);
#endif				/* REASSOCIATION */

	libertas_debugfs_remove_one(priv);

	dprintk(1, "Free Adapter\n");
	libertas_free_adapter(priv);
	
	for (i = 0; i<libertas_found; i++) {
		if (libertas_devs[i]==priv->wlan_dev.netdev) {
			libertas_devs[i] = libertas_devs[--libertas_found];
			libertas_devs[libertas_found] = NULL ;
			break ;
		}
	}

	dprintk(1, "Unregister finish\n");

	priv->wlan_dev.netdev = NULL;
	priv->mesh_dev = NULL ;
	free_netdev(mesh_dev);
	free_netdev(dev);
	wlanpriv = NULL;

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function finds the CFP in 
 *  region_cfp_table based on region and band parameter.
 *  
 *  @param region  The region code
 *  @param band	   The band
 *  @param cfp_no  A pointer to CFP number
 *  @return 	   A pointer to CFP
 */
struct chan_freq_power *libertas_get_region_cfp_table(u8 region, u8 band, int *cfp_no)
{
	int i, end;

	ENTER();

	end = sizeof(region_cfp_table)/sizeof(struct region_cfp_table);

	for (i = 0; i < end ; i++) {
		dprintk(1, "region_cfp_table[i].region=%d\n",
			region_cfp_table[i].region);
		if (region_cfp_table[i].region == region) {
			*cfp_no = region_cfp_table[i].cfp_no_BG;
			LEAVE();
			return region_cfp_table[i].cfp_BG;
		}
	}

	LEAVE();
	return NULL;
}

/** 
 *  @brief This function sets region table. 
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @param region  The region code
 *  @param band	   The band
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_set_regiontable(wlan_private * priv, u8 region, u8 band)
{
	wlan_adapter *Adapter = priv->adapter;
	int i = 0;

	struct chan_freq_power *cfp;
	int cfp_no;

	ENTER();

	memset(Adapter->region_channel, 0, sizeof(Adapter->region_channel));

	{
		cfp = libertas_get_region_cfp_table(region, band, &cfp_no);
		if (cfp != NULL) {
			Adapter->region_channel[i].NrCFP = cfp_no;
			Adapter->region_channel[i].CFP = cfp;
		} else {
			dprintk(1, "wrong region code %#x in Band B-G\n",
			       region);
			return WLAN_STATUS_FAILURE;
		}
		Adapter->region_channel[i].Valid = 1;
		Adapter->region_channel[i].Region = region;
		Adapter->region_channel[i].Band = band;
		i++;
	}
	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function handles the interrupt. it will change PS
 *  state if applicable. it will wake up main_thread to handle
 *  the interrupt event as well.
 *  
 *  @param dev     A pointer to net_device structure
 *  @return 	   n/a
 */
void libertas_interrupt(struct net_device *dev)
{
	wlan_private *priv = dev->priv;

	ENTER();

	dprintk(1, "libertas_interrupt: IntCounter=%d\n",
	       priv->adapter->IntCounter);

	priv->adapter->IntCounter++;

	if (priv->adapter->PSState == PS_STATE_SLEEP) {
		priv->adapter->PSState = PS_STATE_AWAKE;
		netif_wake_queue(dev);
	}

	wake_up_interruptible(&priv->MainThread.waitQ);

	LEAVE();
}

/** 
 *  @brief This function initializes module.
 *  
 *  @param	   n/a    A pointer to wlan_private structure
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_init_module(void)
{
	int ret = WLAN_STATUS_SUCCESS;

	ENTER();

	if (libertas_fw_name == NULL) {
		libertas_fw_name = default_fw_name;
	}

	libertas_debugfs_init();

	if (libertas_sbi_register(wlan_add_card, wlan_remove_card, NULL) == NULL) {
		ret = WLAN_STATUS_FAILURE;
		libertas_debugfs_remove();
		goto done;
	}

done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function cleans module
 *  
 *  @param priv    n/a
 *  @return 	   n/a
 */
static void wlan_cleanup_module(void)
{
	int i;

	ENTER();

	for (i = 0; i<libertas_found; i++) {
		wlan_private *priv = libertas_devs[i]->priv;
		reset_device(priv);
	}

	libertas_sbi_unregister();
	libertas_debugfs_remove();

	LEAVE();
}

module_init(wlan_init_module);
module_exit(wlan_cleanup_module);

MODULE_DESCRIPTION("M-WLAN Driver");
MODULE_AUTHOR("Marvell International Ltd.");
MODULE_LICENSE("GPL");
