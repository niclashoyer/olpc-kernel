/** @file wlan_dev.h
  * @brief This file contains definitions and data structures specific
  *        to Marvell 802.11 NIC. It contains the Device Information
  *        structure wlan_adapter.  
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
/*************************************************************
Change log:
	09/26/05: add Doxygen format comments 
	01/11/06: Conditionalize new scan/join structures.
	04/18/06: Remove old Subscrive Event and add new Subscribe Event
		  implementation through generic hostcmd API
	05/08/06: Remove PermanentAddr from Adapter

 ************************************************************/

#ifndef _WLAN_DEV_H_
#define _WLAN_DEV_H_

#include <linux/netdevice.h>
#include <linux/wireless.h>
#include <linux/ethtool.h>

#include "wlan_defs.h"
#include "wlan_scan.h"
#include "wlan_thread.h"

extern struct ethtool_ops libertas_ethtool_ops;

#define	MAX_BSSID_PER_CHANNEL		16

#define NR_TX_QUEUE			3

/* For the extended Scan */
#define MAX_EXTENDED_SCAN_BSSID_LIST    MAX_BSSID_PER_CHANNEL * \
						MRVDRV_MAX_CHANNEL_SIZE + 1

#if 0
typedef struct _PER_CHANNEL_BSSID_LIST_DATA {
	u8 ucStart;
	u8 ucNumEntry;
} PER_CHANNEL_BSSID_LIST_DATA, *PPER_CHANNEL_BSSID_LIST_DATA;

typedef struct _MRV_BSSID_IE_LIST {
	struct WLAN_802_11_FIXED_IEs FixedIE;
	u8 VariableIE[MRVDRV_SCAN_LIST_VAR_IE_SPACE];
} MRV_BSSID_IE_LIST, *PMRV_BSSID_IE_LIST;
#endif

#define	MAX_REGION_CHANNEL_NUM	2

/** Chan-Freq-TxPower mapping table*/
struct chan_freq_power {
	/** Channel Number		*/
	u16 Channel;
	/** Frequency of this Channel	*/
	u32 Freq;
	/** Max allowed Tx power level	*/
	u16 MaxTxPower;
	/** TRUE:channel unsupported;  FLASE:supported*/
	u8 Unsupported;
};

/** region-band mapping table*/
struct region_channel {
	/** TRUE if this entry is valid		     */
	u8 Valid;
	/** Region code for US, Japan ...	     */
	u8 Region;
	/** Band B/G/A, used for BAND_CONFIG cmd	     */
	u8 Band;
	/** Actual No. of elements in the array below */
	u8 NrCFP;
	/** chan-freq-txpower mapping table*/
	struct chan_freq_power *CFP;
};

struct wlan_802_11_security {
	u8 WPAEnabled;
	u8 WPA2Enabled;
	enum WLAN_802_11_WEP_STATUS WEPStatus;
	enum WLAN_802_11_AUTHENTICATION_MODE AuthenticationMode;
	enum WLAN_802_1X_AUTH_ALG Auth1XAlg;
	enum WLAN_802_11_ENCRYPTION_MODE EncryptionMode;
};

/** Current Basic Service Set State Structure */
struct current_bss_params {
	struct bss_descriptor BSSDescriptor;
	/** bssid */
	u8 bssid[ETH_ALEN];
	/** ssid */
	struct WLAN_802_11_SSID ssid;

	/** band */
	u8 band;
	/** channel */
	u8 channel;
	/** number of rates supported */
	int NumOfRates;
	/** supported rates*/
	u8 DataRates[WLAN_SUPPORTED_RATES];
};

/** sleep_params */
struct sleep_params {
	u16 sp_error;
	u16 sp_offset;
	u16 sp_stabletime;
	u8 sp_calcontrol;
	u8 sp_extsleepclk;
	u16 sp_reserved;
};

/** sleep_period */
struct sleep_period {
	u16 period;
	u16 reserved;
};

/** Data structure for the Marvell WLAN device */
typedef struct _wlan_dev {
	/** device name */
	char name[DEV_NAME_LEN];
	/** card pointer */
	void *card;
	/** IO port */
	u32 ioport;
	/** Upload received */
	u32 upld_rcv;
	/** Upload type */
	u32 upld_typ;
	/** Upload length */
	u32 upld_len;
	/** netdev pointer */
	struct net_device *netdev;
	/* Upload buffer */
	u8 upld_buf[WLAN_UPLD_SIZE];
	/* Download sent: 
	   bit0 1/0=data_sent/data_tx_done, 
	   bit1 1/0=cmd_sent/cmd_tx_done, 
	   all other bits reserved 0 */
	u8 dnld_sent;
} wlan_dev_t, *pwlan_dev_t;

/* Mesh statistics */
struct wlan_mesh_stats {
	u32	fwd_bcast_cnt;		/* Fwd: Broadcast counter */
	u32	fwd_unicast_cnt;	/* Fwd: Unicast counter */
	u32	fwd_drop_ttl;		/* Fwd: TTL zero */
	u32	fwd_drop_rbt;		/* Fwd: Recently Broadcasted */ 
	u32	fwd_drop_noroute; 	/* Fwd: No route to Destination */
	u32	fwd_drop_nobuf;		/* Fwd: Run out of internal buffers */
	u32	drop_blind;		/* Rx:  Dropped by blinding table */
};

/** Private structure for the MV device */
struct _wlan_private {
	int open;
	int mesh_open;
	int infra_open;

	wlan_adapter *adapter;
	wlan_dev_t wlan_dev;

	struct net_device_stats stats;
	struct net_device *mesh_dev ; /* Virtual device */

	struct iw_statistics wstats;
	struct wlan_mesh_stats mstats;
	struct dentry *debugfs_dir;
	struct dentry *debugfs_devinfo;
	struct dentry *debugfs_debug;
	struct dentry *debugfs_getscantable;
	struct dentry *debugfs_sleepparams;
	struct dentry *debugfs_extscan;
	struct dentry *debugfs_setuserscan;

	struct dentry *events_dir;
	struct dentry *low_rssi;
	struct dentry *low_snr;
	struct dentry *failure_count;
	struct dentry *beacon_missed;
	struct dentry *high_rssi;
	struct dentry *high_snr;

	struct dentry *regs_dir;
	struct dentry *rdmac;
	struct dentry *wrmac;
	struct dentry *rdbbp;
	struct dentry *wrbbp;
	struct dentry *rdrf;
	struct dentry *wrrf;

	u32 mac_offset;
	u32 bbp_offset;
	u32 rf_offset;

	const struct firmware *firmware;
	struct device *hotplug_device;

	/** thread to service interrupts */
	struct wlan_thread MainThread;

	struct work_struct assoc_work;
	struct workqueue_struct *assoc_thread;

#ifdef REASSOCIATION
	/** thread to service mac events */
	struct wlan_thread ReassocThread;
#endif				/* REASSOCIATION */
};

/** Association request
 *
 * Encapsulates all the options that describe a specific assocation request
 * or configuration of the wireless card's radio, mode, and security settings.
 */
struct assoc_request {
#define ASSOC_FLAG_SSID			1
#define ASSOC_FLAG_CHANNEL		2
#define ASSOC_FLAG_MODE			3
#define ASSOC_FLAG_BSSID		4
#define ASSOC_FLAG_WEP_KEYS		5
#define ASSOC_FLAG_WEP_TX_KEYIDX	6
#define ASSOC_FLAG_WPA_MCAST_KEY	7
#define ASSOC_FLAG_WPA_UCAST_KEY	8
#define ASSOC_FLAG_SECINFO		9
#define ASSOC_FLAG_WPA_IE		10
	unsigned long flags;

	struct WLAN_802_11_SSID ssid;
	u8 channel;
	enum WLAN_802_11_NETWORK_INFRASTRUCTURE mode;
	u8 bssid[ETH_ALEN];

	/** WEP Keys */
	struct WLAN_802_11_KEY wep_keys[4];
	u16 wep_tx_keyidx;

	/** WPA Keys */
	struct WLAN_802_11_KEY wpa_mcast_key;
	struct WLAN_802_11_KEY wpa_unicast_key;

	struct wlan_802_11_security secinfo;

	/** WPA Information Elements*/
#define MAX_WPA_IE_LEN 64
	u8 wpa_ie[MAX_WPA_IE_LEN];
	u8 wpa_ie_len;
};

/** Wlan Adapter data structure*/
struct _wlan_adapter {
	/** STATUS variables */
	enum WLAN_HARDWARE_STATUS HardwareStatus; /* unused */
	u32 FWReleaseNumber; 
	u32 fwCapInfo;
	/* protected with big lock */

	struct mutex lock;

	u8 TmpTxBuf[WLAN_UPLD_SIZE];
	/* protected by hard_start_xmit serialization */

	/** Command-related variables */
	u16 SeqNum;
	/* protected by big lock */

	struct CmdCtrlNode *CmdArray;
	/** Current Command */
	struct CmdCtrlNode *CurCmd;
	int CurCmdRetCode;
	/** Command Queues */
	/** Free command buffers */
	struct list_head CmdFreeQ;
	/** Pending command buffers */
	struct list_head CmdPendingQ;

	wait_queue_head_t cmd_pending;
	u8 is_cmd_pending;
	/* command related variables protected by adapter->driver_lock */

	/** Async and Sync Event variables */
	u32 IntCounter;
	u32 EventCause;
	u8 nodeName[16];	/* nickname */

	/** spin locks */
	spinlock_t driver_lock;

	/** Timers */
	struct timer_list command_timer;

	/* TX queue used in PS mode */
	spinlock_t txqueue_lock;
	struct sk_buff *tx_queue_ps[NR_TX_QUEUE];
	unsigned int tx_queue_idx;

	u8 HisRegCpy;

	/** current ssid/bssid related parameters*/
	struct current_bss_params CurBssParams;

	enum WLAN_802_11_NETWORK_INFRASTRUCTURE InfrastructureMode;

	struct bss_descriptor *pAttemptedBSSDesc;

	struct WLAN_802_11_SSID PreviousSSID;
	u8 PreviousBSSID[ETH_ALEN];

	struct bss_descriptor *ScanTable;
	u32 NumInScanTable;

	u8 ScanType;
	u32 ScanMode;

	u16 BeaconPeriod;
	u8 AdhocCreate;

	/** Capability Info used in Association, start, join */
	struct IEEEtypes_CapInfo capInfo;

#ifdef REASSOCIATION
	/** Reassociation on and off */
	u8 Reassoc_on;
	struct semaphore ReassocSem;
	/**Reassociation timer*/
	struct timer_list reassoc_timer;
#endif				/* REASSOCIATION */

	/** MAC address information */
	u8 CurrentAddr[ETH_ALEN];
	u8 MulticastList[MRVDRV_MAX_MULTICAST_LIST_SIZE][ETH_ALEN];
	u32 NumOfMulticastMACAddr;

	/** 802.11 statistics */
//	struct HostCmd_DS_802_11_GET_STAT wlan802_11Stat;

	u16 EnableHwAuto;
	u16 RateBitmap;
	/** control G Rates */
	u8 adhoc_grate_enabled;

	u32 TxAntenna;
	u32 RxAntenna;

	u8 AdhocChannel;
	u32 FragThsd;
	u32 RTSThsd;

	u32 DataRate;
	u8 Is_DataRate_Auto;

	u16 ListenInterval;
	u16 Prescan;
	u8 TxRetryCount;

	/** Tx-related variables (for single packet tx) */
	struct sk_buff *CurrentTxSkb;
	u16 TxLockFlag;
	u16 gen_null_pkg;

	/** NIC Operation characteristics */
	u16 CurrentPacketFilter;
	u32 MediaConnectStatus;
	u16 RegionCode;
	u16 RegionTableIndex;
	u16 TxPowerLevel;

	/** POWER MANAGEMENT AND PnP SUPPORT */
	u8 SurpriseRemoved;
	u16 AtimWindow;

	u16 PSMode;		/* Wlan802_11PowerModeCAM=disable
				   Wlan802_11PowerModeMAX_PSP=enable */
	u16 MultipleDtim;
	u32 PSState;
	u8 NeedToWakeup;

	struct PS_CMD_ConfirmSleep libertas_ps_confirm_sleep;
	u16 LocalListenInterval;
	u16 NullPktInterval;

	struct assoc_request * assoc_req;

	/** Encryption parameter */
	struct wlan_802_11_security SecInfo;

	/** WEP Keys */
	struct WLAN_802_11_KEY wep_keys[4];
	u16 wep_tx_keyidx;

	/** WPA Keys */
	struct WLAN_802_11_KEY wpa_mcast_key;
	struct WLAN_802_11_KEY wpa_unicast_key;

	/** WPA Information Elements*/
#define MAX_WPA_IE_LEN 64
	u8 Wpa_ie[MAX_WPA_IE_LEN];
	u8 Wpa_ie_len;

	u16 RxAntennaMode;
	u16 TxAntennaMode;

	/** Requested Signal Strength*/
	u16 bcn_avg_factor;
	u16 data_avg_factor;
	u16 SNR[MAX_TYPE_B][MAX_TYPE_AVG];
	u16 NF[MAX_TYPE_B][MAX_TYPE_AVG];
	u8 RSSI[MAX_TYPE_B][MAX_TYPE_AVG];
	u8 rawSNR[DEFAULT_DATA_AVG_FACTOR];
	u8 rawNF[DEFAULT_DATA_AVG_FACTOR];
	u16 nextSNRNF;
	u16 numSNRNF;
	u16 RxPDRate;

	u8 RadioOn;
	u32 Preamble;

	/** Multi Bands Parameter*/
	u8 libertas_supported_rates[G_SUPPORTED_RATES];

	/** Blue Tooth Co-existence Arbitration */

	/** sleep_params */
	struct sleep_params sp;

	/** sleep_period (Enhanced Power Save) */
	struct sleep_period sleep_period;

	/** RF calibration data */

#define	MAX_REGION_CHANNEL_NUM	2
	/** Region Channel data */
	struct region_channel region_channel[MAX_REGION_CHANNEL_NUM];

	struct region_channel universal_channel[MAX_REGION_CHANNEL_NUM];

	/** 11D and Domain Regulatory Data */
	struct wlan_802_11d_domain_reg DomainReg;
	struct parsed_region_chan_11d parsed_region_chan;

	/** FSM variable for 11d support */
	struct wlan_802_11d_state State11D;

	/**	MISCELLANEOUS */
	/* Card Information Structure */
	u8 CisInfoBuf[512];
	u16 CisInfoLen;
	u8 *pRdeeprom;
	struct wlan_offset_value OffsetValue;

	struct HostCmd_DS_802_11_GET_LOG LogMsg;
	u16 ScanProbes;

	u32 PktTxCtrl;

	u16 TxRate;
	u32 linkmode;
	u32 radiomode;
	u32 debugmode;
	u8 fw_ready;
};

#endif				/* _WLAN_DEV_H_ */
