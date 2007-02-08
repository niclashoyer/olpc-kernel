/* 
 * This file contains the function prototypes, data structure 
 * and defines for all the host/station commands
 */
#ifndef __HOSTCMD__H
#define __HOSTCMD__H

#include <linux/wireless.h>
#include "11d.h"
#include "types.h"

/* 802.11-related definitions */

/* TxPD descriptor */
struct txpd {
	/* Current Tx packet status */
	u32 tx_status;
	/* Tx Control */
	u32 tx_control;
	u32 tx_packet_location;
	/* Tx packet length */
	u16 tx_packet_length;
	/* First 2 byte of destination MAC address */
	u8 tx_dest_addr_high[2];
	/* Last 4 byte of destination MAC address */
	u8 tx_dest_addr_low[4];
	/* Pkt Priority */
	u8 priority;
	/* Pkt Trasnit Power control */
	u8 powermgmt;
	/* Amount of time the packet has been queued in the driver (units = 2ms) */
	u8 pktdelay_2ms;
	/* Reserved */
	u8 reserved1;
};

/* RxPD Descriptor */
struct rxpd {
	/* Current Rx packet status */
	u16 status;

	/* SNR */
	u8 snr;

	/* Tx Control */
	u8 rx_control;

	/* Pkt Length */
	u16 pkt_len;

	/* Noise Floor */
	u8 nf;

	/* Rx Packet Rate */
	u8 rx_rate;

	/* Pkt addr */
	u32 pkt_ptr;

	/* Next Rx RxPD addr */
	u32 next_rxpd_ptr;

	/* Pkt Priority */
	u8 priority;
	u8 reserved[3];
};

struct cmd_ctrl_node {
	/* CMD link list */
	struct list_head list;
	u32 status;
	/* CMD ID */
	u32 cmd_oid;
	/*CMD wait option: wait for finish or no wait */
	u16 wait_option;
	/* command parameter */
	void *pdata_buf;
	/*command data */
	u8 *bufvirtualaddr;
	u16 cmdflags;
	/* wait queue */
	u16 cmdwaitqwoken;
	wait_queue_head_t cmdwait_q;
};

/* WLAN_802_11_KEY
 *
 * Generic structure to hold all key types.  Key type (WEP40, WEP104, TKIP, AES)
 * is determined from the KeyLength field.
 */
struct WLAN_802_11_KEY {
	u32 len;
	u32 flags;  /* KEY_INFO_* from wlan_defs.h */
	u8 key[MRVL_MAX_KEY_WPA_KEY_LENGTH];
	u16 type; /* KEY_TYPE_* from wlan_defs.h */
};

struct IE_WPA {
	u8 elementid;
	u8 len;
	u8 oui[4];
	u16 version;
};

struct WLAN_802_11_SSID {
	/* SSID Length */
	u32 ssidlength;

	/* SSID information field */
	u8 ssid[IW_ESSID_MAX_SIZE];
};

struct WPA_SUPPLICANT {
	u8 wpa_ie[256];
	u8 wpa_ie_len;
};

/* wlan_offset_value */
struct wlan_offset_value {
	u32 offset;
	u32 value;
};

struct WLAN_802_11_FIXED_IEs {
	u8 timestamp[8];
	u16 beaconinterval;
	u16 capabilities;
};

struct WLAN_802_11_VARIABLE_IEs {
	u8 elementid;
	u8 length;
	u8 data[1];
};

/* Define general data structure */
/* HostCmd_DS_GEN */
struct cmd_ds_gen {
	u16 command;
	u16 size;
	u16 seqnum;
	u16 result;
};

#define S_DS_GEN sizeof(struct cmd_ds_gen)
/*
 * Define data structure for HostCmd_CMD_GET_HW_SPEC
 * This structure defines the response for the GET_HW_SPEC command
 */
struct cmd_ds_get_hw_spec {
	/* HW Interface version number */
	u16 hwifversion;
	/* HW version number */
	u16 version;
	/* Max number of TxPD FW can handle */
	u16 nr_txpd;
	/* Max no of Multicast address */
	u16 nr_mcast_adr;
	/* MAC address */
	u8 permanentaddr[6];

	/* Region Code */
	u16 regioncode;

	/* Number of antenna used */
	u16 nr_antenna;

	/* FW release number, example 0x1234=1.2.3.4 */
	u32 fwreleasenumber;

	/* Base Address of TxPD queue */
	u32 wcb_base;
	/* Read Pointer of RxPd queue */
	u32 rxpd_rdptr;

	/* Write Pointer of RxPd queue */
	u32 rxpd_wrptr;

	/*FW/HW Capability */
	u32 fwcapinfo;
} __attribute__ ((packed));

struct cmd_ds_802_11_reset {
	u16 action;
};

struct cmd_ds_802_11_subscribe_event {
	u16 action;
	u16 events;
};

/* 
 * This scan handle Country Information IE(802.11d compliant) 
 * Define data structure for HostCmd_CMD_802_11_SCAN 
 */
struct cmd_ds_802_11_scan {
	u8 bsstype;
	u8 BSSID[ETH_ALEN];
	u8 tlvbuffer[1];
#if 0
	MrvlIEtypes_SsIdParamSet_t SsIdParamSet;
	MrvlIEtypes_ChanListParamSet_t ChanListParamSet;
	MrvlIEtypes_RatesParamSet_t OpRateSet;
#endif
};

struct cmd_ds_802_11_scan_rsp {
	u16 bssdescriptsize;
	u8 nr_sets;
	u8 bssdesc_and_tlvbuffer[1];
};

struct cmd_ds_802_11_get_log {
	u32 mcasttxframe;
	u32 failed;
	u32 retry;
	u32 multiretry;
	u32 framedup;
	u32 rtssuccess;
	u32 rtsfailure;
	u32 ackfailure;
	u32 rxfrag;
	u32 mcastrxframe;
	u32 fcserror;
	u32 txframe;
	u32 wepundecryptable;
};

struct cmd_ds_mac_control {
	u16 action;
	u16 Reserved;
};

struct cmd_ds_mac_multicast_adr {
	u16 action;
	u16 NumOfAdrs;
	u8 MACList[ETH_ALEN * MRVDRV_MAX_MULTICAST_LIST_SIZE];
};

struct cmd_ds_802_11_authenticate {
	u8 MacAddr[ETH_ALEN];
	u8 AuthType;
	u8 Reserved[10];
};

struct cmd_ds_802_11_authenticate_RSP {
	u8 MacAddr[6];
	u8 AuthType;
	u8 AuthStatus;
};

struct cmd_ds_802_11_deauthenticate {
	u8 MacAddr[6];
	u16 ReasonCode;
};

struct cmd_ds_802_11_associate {
	u8 PeerStaAddr[6];
	struct IEEEtypes_CapInfo CapInfo;
	u16 ListenInterval;
	u16 BcnPeriod;
	u8 DtimPeriod;

#if 0
	MrvlIEtypes_SsIdParamSet_t SsIdParamSet;
	MrvlIEtypes_PhyParamSet_t PhyParamSet;
	MrvlIEtypes_SsParamSet_t SsParamSet;
	MrvlIEtypes_RatesParamSet_t RatesParamSet;
#endif
} __attribute__ ((packed));

struct cmd_ds_802_11_disassociate {
	u8 DestMacAddr[6];
	u16 ReasonCode;
};

struct cmd_ds_802_11_associate_RSP {
	struct IEEEtypes_AssocRsp assocRsp;
};

struct cmd_ds_802_11_ad_hoc_result {
	u8 PAD[3];
	u8 BSSID[ETH_ALEN];
};

struct cmd_ds_802_11_set_wep {
	/* ACT_ADD, ACT_REMOVE or ACT_ENABLE */
	u16 action;

	/* Key Index selected for Tx */
	u16 KeyIndex;

	/* 40, 128bit or TXWEP */
	u8 KeyType[4];
	u8 KeyMaterial[4][16];
};

struct cmd_ds_802_3_get_stat {
	u32 XmitOK;
	u32 RcvOK;
	u32 XmitError;
	u32 RcvError;
	u32 RcvNoBuffer;
	u32 RcvCRCError;
};

struct cmd_ds_802_11_get_stat {
	u32 TXFragmentCnt;
	u32 MCastTXFrameCnt;
	u32 FailedCnt;
	u32 RetryCnt;
	u32 MultipleRetryCnt;
	u32 RTSSuccessCnt;
	u32 RTSFailureCnt;
	u32 ACKFailureCnt;
	u32 FrameDuplicateCnt;
	u32 RXFragmentCnt;
	u32 MCastRXFrameCnt;
	u32 FCSErrorCnt;
	u32 BCastTXFrameCnt;
	u32 BCastRXFrameCnt;
	u32 TXBeacon;
	u32 RXBeacon;
	u32 WEPUndecryptable;
};

struct cmd_ds_802_11_snmp_mib {
	u16 QueryType;
	u16 OID;
	u16 BufSize;
	u8 Value[128];
};

struct cmd_ds_mac_reg_map {
	u16 BufferSize;
	u8 RegMap[128];
	u16 Reserved;
};

struct cmd_ds_bbp_reg_map {
	u16 BufferSize;
	u8 RegMap[128];
	u16 Reserved;
};

struct cmd_ds_rf_reg_map {
	u16 BufferSize;
	u8 RegMap[64];
	u16 Reserved;
};

struct cmd_ds_mac_reg_access {
	u16 action;
	u16 Offset;
	u32 Value;
};

struct cmd_ds_bbp_reg_access {
	u16 action;
	u16 Offset;
	u8 Value;
	u8 Reserved[3];
};

struct cmd_ds_rf_reg_access {
	u16 action;
	u16 Offset;
	u8 Value;
	u8 Reserved[3];
};

struct cmd_ds_802_11_radio_control {
	u16 action;
	u16 Control;
};

struct cmd_ds_802_11_sleep_params {
	/* ACT_GET/ACT_SET */
	u16 action;

	/* Sleep clock error in ppm */
	u16 Error;

	/* Wakeup offset in usec */
	u16 Offset;

	/* Clock stabilization time in usec */
	u16 StableTime;

	/* Control periodic calibration */
	u8 CalControl;

	/* Control the use of external sleep clock */
	u8 ExternalSleepClk;

	/* Reserved field, should be set to zero */
	u16 Reserved;
};

struct cmd_ds_802_11_inactivity_timeout {
	/* ACT_GET/ACT_SET */
	u16 action;

	/* Inactivity timeout in msec */
	u16 Timeout;
};

struct cmd_ds_802_11_rf_channel {
	u16 action;
	u16 CurrentChannel;
	u16 RFType;
	u16 Reserved;
	u8 ChannelList[32];
};

struct cmd_ds_802_11_rssi {
	/* weighting factor */
	u16 N;

	u16 Reserved_0;
	u16 Reserved_1;
	u16 Reserved_2;
};

struct cmd_ds_802_11_rssi_RSP {
	u16 SNR;
	u16 NoiseFloor;
	u16 AvgSNR;
	u16 AvgNoiseFloor;
};

struct cmd_ds_802_11_mac_address {
	u16 action;
	u8 MacAdd[ETH_ALEN];
};

struct cmd_ds_802_11_rf_tx_power {
	u16 action;
	u16 CurrentLevel;
};

struct cmd_ds_802_11_rf_antenna {
	u16 action;

	/* Number of antennas or 0xffff(diversity) */
	u16 AntennaMode;

};

struct cmd_ds_802_11_ps_mode {
	u16 action;
	u16 NullPktInterval;
	u16 MultipleDtim;
	u16 Reserved;
	u16 LocalListenInterval;
};

struct PS_CMD_ConfirmSleep {
	u16 Command;
	u16 Size;
	u16 SeqNum;
	u16 Result;

	u16 action;
	u16 Reserved1;
	u16 MultipleDtim;
	u16 Reserved;
	u16 LocalListenInterval;
};

struct cmd_ds_802_11_data_rate {
	u16 action;
	u16 Reserverd;
	u8 DataRate[G_SUPPORTED_RATES];
};

struct cmd_ds_802_11_rate_adapt_rateset {
	u16 action;
	u16 EnableHwAuto;
	u16 Bitmap;
};

struct cmd_ds_802_11_ad_hoc_start {
	u8 SSID[IW_ESSID_MAX_SIZE];
	u8 bsstype;
	u16 BeaconPeriod;
	u8 DTIMPeriod;
	union IEEEtypes_SsParamSet SsParamSet;
	union IEEEtypes_PhyParamSet PhyParamSet;
	u16 ProbeDelay;
	struct IEEEtypes_CapInfo Cap;
	u8 DataRate[G_SUPPORTED_RATES];
	u8 tlv_memory_size_pad[100];
} __attribute__ ((packed));

struct adhoc_bssdesc {
	u8 BSSID[6];
	u8 SSID[32];
	u8 bsstype;
	u16 BeaconPeriod;
	u8 DTIMPeriod;
	u8 TimeStamp[8];
	u8 LocalTime[8];
	union IEEEtypes_PhyParamSet PhyParamSet;
	union IEEEtypes_SsParamSet SsParamSet;
	struct IEEEtypes_CapInfo Cap;
	u8 DataRates[G_SUPPORTED_RATES];

	/* DO NOT ADD ANY FIELDS TO THIS STRUCTURE. It is used below in the
	 * Adhoc join command and will cause a binary layout mismatch with 
	 * the firmware 
	 */
} __attribute__ ((packed));

struct cmd_ds_802_11_ad_hoc_join {
	struct adhoc_bssdesc BssDescriptor;
	u16 FailTimeOut;
	u16 ProbeDelay;

} __attribute__ ((packed));

struct cmd_ds_802_11_enable_rsn {
	u16 action;
	u16 Enable;
};

struct cmd_ds_802_11_query_tkip_reply_cntrs {
	u16 CmdCode;
	u16 Size;
	u16 SeqNum;
	u16 Result;
	u32 NumTkipCntrs;
};

struct cmd_ds_802_11_pairwise_tsc {
	u16 CmdCode;
	u16 Size;
	u16 SeqNum;
	u16 Result;
	u16 action;
	u32 Txlv32;
	u16 Txlv16;
};

struct cmd_ds_802_11_group_tsc {
	u16 CmdCode;
	u16 Size;
	u16 SeqNum;
	u16 Result;
	u16 action;
	u32 Txlv32;
	u16 Txlv16;
};

struct MrvlIEtype_KeyParamSet {
	/* Type ID */
	u16 Type;

	/* Length of Payload */
	u16 Length;

	/* Type of Key: WEP=0, TKIP=1, AES=2 */
	u16 KeyTypeId;

	/* Key Control Info specific to a KeyTypeId */
	u16 KeyInfo;

	/* Length of key */
	u16 KeyLen;

	/* Key material of size KeyLen */
	u8 Key[32];
};

struct cmd_ds_802_11_key_material {
	u16 action;
	struct MrvlIEtype_KeyParamSet KeyParamSet[2];
} __attribute__ ((packed));

struct cmd_ds_802_11_eeprom_access {
	u16 action;

	/* multiple 4 */
	u16 Offset;
	u16 ByteCount;
	u8 Value;
} __attribute__ ((packed));

struct cmd_ds_802_11_tpc_cfg {
	u16 action;
	u8 Enable;
	s8 P0;
	s8 P1;
	s8 P2;
	u8 UseSNR;
} __attribute__ ((packed));

struct cmd_ds_802_11_led_ctrl {
	u16 action;
	u16 NumLed;
	u8 data[256];
} __attribute__ ((packed));

struct cmd_ds_802_11_pwr_cfg {
	u16 action;
	u8 Enable;
	s8 PA_P0;
	s8 PA_P1;
	s8 PA_P2;
} __attribute__ ((packed));

struct cmd_ds_802_11_afc {
	u16 afc_auto;
	union {
		struct {
			u16 threshold;
			u16 period;
		};
		struct {
			s16 timing_offset;
			s16 carrier_offset;
		};
	};
} __attribute__ ((packed));

struct HostCmd_TX_RATE_QUERY {
	u16 TxRate;
} __attribute__ ((packed));

struct cmd_ds_get_tsf {
	__le64 TsfValue;
} __attribute__ ((packed));

struct cmd_ds_bt_access {
	u16 action;
	u32 id;
	u8 addr1[ETH_ALEN];
	u8 addr2[ETH_ALEN];
} __attribute__ ((packed));

struct cmd_ds_fwt_access {
	u16 action;
	u32 id;
	u8 da[ETH_ALEN];
	u8 dir;
	u8 ra[ETH_ALEN];
	u32 ssn;
	u32 dsn;
	u32 metric;
	u8 hopcount;
	u8 ttl;
	u32 expiration;
	u8 sleepmode;
	u32 snr;
	u32 references;
} __attribute__ ((packed));

#define MESH_STATS_NUM 7
struct cmd_ds_mesh_access {
	u16 action;
	u32 data[MESH_STATS_NUM + 1];	/* last position reserved */
} __attribute__ ((packed));

struct cmd_ds_command {
	/* Command Header */
	u16 Command;
	u16 Size;
	u16 SeqNum;
	u16 Result;

	/* Command Body */
	union {
		struct cmd_ds_get_hw_spec hwspec;
		struct cmd_ds_802_11_ps_mode psmode;
		struct cmd_ds_802_11_scan scan;
		struct cmd_ds_802_11_scan_rsp scanresp;
		struct cmd_ds_mac_control macctrl;
		struct cmd_ds_802_11_associate associate;
		struct cmd_ds_802_11_associate_RSP associatersp;
		struct cmd_ds_802_11_deauthenticate deauth;
		struct cmd_ds_802_11_set_wep wep;
		struct cmd_ds_802_11_ad_hoc_start ads;
		struct cmd_ds_802_11_reset reset;
		struct cmd_ds_802_11_ad_hoc_result result;
		struct cmd_ds_802_11_get_log glog;
		struct cmd_ds_802_11_authenticate auth;
		struct cmd_ds_802_11_authenticate_RSP rauth;
		struct cmd_ds_802_11_get_stat gstat;
		struct cmd_ds_802_3_get_stat gstat_8023;
		struct cmd_ds_802_11_snmp_mib smib;
		struct cmd_ds_802_11_rf_tx_power txp;
		struct cmd_ds_802_11_rf_antenna rant;
		struct cmd_ds_802_11_data_rate drate;
		struct cmd_ds_802_11_rate_adapt_rateset rateset;
		struct cmd_ds_mac_multicast_adr madr;
		struct cmd_ds_802_11_ad_hoc_join adj;
		struct cmd_ds_802_11_radio_control radio;
		struct cmd_ds_802_11_rf_channel rfchannel;
		struct cmd_ds_802_11_rssi rssi;
		struct cmd_ds_802_11_rssi_RSP rssirsp;
		struct cmd_ds_802_11_disassociate dassociate;
		struct cmd_ds_802_11_mac_address macadd;
		struct cmd_ds_802_11_enable_rsn enbrsn;
		struct cmd_ds_802_11_key_material keymaterial;
		struct cmd_ds_mac_reg_access macreg;
		struct cmd_ds_bbp_reg_access bbpreg;
		struct cmd_ds_rf_reg_access rfreg;
		struct cmd_ds_802_11_eeprom_access rdeeprom;

		struct hostcmd_ds_802_11d_domain_info domaininfo;
		struct hostcmd_ds_802_11d_domain_info domaininforesp;

		struct cmd_ds_802_11_sleep_params sleep_params;
		struct cmd_ds_802_11_inactivity_timeout inactivity_timeout;
		struct cmd_ds_802_11_tpc_cfg tpccfg;
		struct cmd_ds_802_11_pwr_cfg pwrcfg;
		struct cmd_ds_802_11_afc afc;
		struct cmd_ds_802_11_led_ctrl ledgpio;

		struct HostCmd_TX_RATE_QUERY txrate;
		struct cmd_ds_bt_access bt;
		struct cmd_ds_fwt_access fwt;
		struct cmd_ds_mesh_access mesh;
		struct cmd_ds_get_tsf gettsf;
		struct cmd_ds_802_11_subscribe_event subscribe_event;
	} params;
} __attribute__ ((packed));

#endif
