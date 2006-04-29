/** @file hostcmd.h
  * 
  * @brief This file contains the function prototypes, data structure 
  * and defines for all the host/station commands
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
	01/11/06: Update association struct to reflect IEEE passthrough response
	          Conditionalize new scan/join structures
	04/10/06: Add hostcmd generic API and power_adapt_cfg_ext command
	04/18/06: Remove old Subscrive Event and add new Subscribe Event
		  implementation through generic hostcmd API
	
********************************************************/

#ifndef __HOSTCMD__H
#define __HOSTCMD__H

/*  802.11-related definitions */

/** TxPD descriptor */
typedef struct _TxPD
{
	/** Current Tx packet status */
	u32	TxStatus;
	/** Tx Control */
	u32	TxControl;
	u32	TxPacketLocation;
	/** Tx packet length */
	u16	TxPacketLength;
	/** First 2 byte of destination MAC address */
	u8	TxDestAddrHigh[2];
	/** Last 4 byte of destination MAC address */
	u8	TxDestAddrLow[4];
	/** Pkt Priority */
	u8	Priority;
	/** Pkt Trasnit Power control*/
	u8	PowerMgmt;
	/** Amount of time the packet has been queued in the driver (units = 2ms)*/
	u8 PktDelay_2ms;
    /** Reserved */
    u8 Reserved1;
					
} __ATTRIB_PACK__ TxPD, *PTxPD;


/** RxPD Descriptor */
typedef struct _RxPD {
	/** Current Rx packet status */
	u16	Status;
	
	/** SNR */
	u8	SNR;
	
	/** Tx Control */
	u8	RxControl;
	
	/** Pkt Length */
	u16	PktLen;
	
	/** Noise Floor */	
	u8	NF;
	
	/** Rx Packet Rate */
	u8	RxRate;
	
	/** Pkt addr*/
	u32	PktPtr;
	
	/** Next Rx RxPD addr */
	u32	NextRxPDPtr;
	
	/** Pkt Priority */
	u8	Priority;
	u8	Reserved[3];
				
} __ATTRIB_PACK__ RxPD, *PRxPD;

#if defined(__KERNEL__)

/** CmdCtrlNode */
typedef struct _CmdCtrlNode
{
	/* CMD link list*/
	struct list_head list;

	u32		Status;

	/* CMD ID*/
	WLAN_OID	cmd_oid;
	
	/*CMD wait option: wait for finish or no wait*/
	u16 		wait_option;

	/* command parameter*/
	void		*pdata_buf;

	/*command data*/
	u8 		*BufVirtualAddr;

	u16			CmdFlags;

	/* wait queue*/
	u16			CmdWaitQWoken;
	wait_queue_head_t	cmdwait_q __ATTRIB_ALIGN__;
} __ATTRIB_PACK__ CmdCtrlNode, *PCmdCtrlNode;

#endif

/** MRVL_WEP_KEY */
typedef struct _MRVL_WEP_KEY
{	
	u32 Length;
	u32 KeyIndex;
	u32 KeyLength;
	u8 KeyMaterial[MRVL_KEY_BUFFER_SIZE_IN_BYTE];
} __ATTRIB_PACK__ MRVL_WEP_KEY, *PMRVL_WEP_KEY;

typedef ULONGLONG       WLAN_802_11_KEY_RSC;

/** WLAN_802_11_KEY */
typedef struct _WLAN_802_11_KEY
{
	u32   Length;
	u32   KeyIndex;
	u32   KeyLength;
	WLAN_802_11_MAC_ADDRESS BSSID;
	WLAN_802_11_KEY_RSC KeyRSC;
	u8   KeyMaterial[MRVL_MAX_KEY_WPA_KEY_LENGTH];
} __ATTRIB_PACK__ WLAN_802_11_KEY, *PWLAN_802_11_KEY;

/** MRVL_WPA_KEY */
typedef struct _MRVL_WPA_KEY {
	u32   KeyIndex;
	u32   KeyLength;
	u32	KeyRSC;
	u8   KeyMaterial[MRVL_MAX_KEY_WPA_KEY_LENGTH];
} MRVL_WPA_KEY, *PMRVL_WPA_KEY;

/** MRVL_WLAN_WPA_KEY */
typedef struct _MRVL_WLAN_WPA_KEY {
	u8   EncryptionKey[16];
	u8   MICKey1[8];
	u8   MICKey2[8];
} MRVL_WLAN_WPA_KEY, *PMRVL_WLAN_WPA_KEY;

/** IE_WPA */
typedef struct _IE_WPA {
	u8	Elementid;
	u8	Len;
	u8	oui[4];
	u16	version;
} IE_WPA,*PIE_WPA;


/* Received Signal Strength Indication  in dBm*/
typedef LONG WLAN_802_11_RSSI;

/** WLAN_802_11_WEP */
typedef struct _WLAN_802_11_WEP
{
	/* Length of this structure */
	u32 Length;	
	
	/* 0 is the per-client key, 1-N are the global keys */
	u32 KeyIndex;		
	
	/* length of key in bytes */
	u32 KeyLength;		
	
	/* variable length depending on above field */
	u8 KeyMaterial[1];	
} __ATTRIB_PACK__ WLAN_802_11_WEP, *PWLAN_802_11_WEP;

/** WLAN_802_11_SSID */
typedef struct _WLAN_802_11_SSID {
	/* SSID Length*/
	u32 SsidLength;		
	
	/* SSID information field */
	u8 Ssid[WLAN_MAX_SSID_LENGTH];	
}__ATTRIB_PACK__ WLAN_802_11_SSID, *PWLAN_802_11_SSID;

typedef struct _WPA_SUPPLICANT {
	u8 	Wpa_ie[256];
	u8	Wpa_ie_len;
} WPA_SUPPLICANT, *PWPA_SUPPLICANT;


typedef u32 WLAN_802_11_FRAGMENTATION_THRESHOLD;
typedef u32 WLAN_802_11_RTS_THRESHOLD;
typedef u32 WLAN_802_11_ANTENNA;

/** wlan_offset_value */
typedef struct _wlan_offset_value {
	u32	offset;
	u32	value;
} wlan_offset_value;

/** WLAN_802_11_FIXED_IEs */
typedef struct _WLAN_802_11_FIXED_IEs {
	u8	Timestamp[8];
	u16	BeaconInterval;
	u16	Capabilities;
} WLAN_802_11_FIXED_IEs, *PWLAN_802_11_FIXED_IEs;

/** WLAN_802_11_VARIABLE_IEs */
typedef struct _WLAN_802_11_VARIABLE_IEs {
	u8	ElementID;
	u8	Length;
	u8	data[1];
} WLAN_802_11_VARIABLE_IEs, *PWLAN_802_11_VARIABLE_IEs;

/** WLAN_802_11_AI_RESFI */
typedef struct _WLAN_802_11_AI_RESFI {
	u16	Capabilities;
	u16	StatusCode;
	u16	AssociationId;
} WLAN_802_11_AI_RESFI, *PWLAN_802_11_AI_RESFI;

/** WLAN_802_11_AI_REQFI */
typedef struct _WLAN_802_11_AI_REQFI {
	u16	Capabilities;
	u16	ListenInterval;
	WLAN_802_11_MAC_ADDRESS	CurrentAPAddress;
} WLAN_802_11_AI_REQFI, *PWLAN_802_11_AI_REQFI;


/* Define general data structure */
/** HostCmd_DS_GEN */
typedef struct _HostCmd_DS_GEN {
    u16 Command;
    u16 Size;
    u16 SeqNum;
    u16 Result;
} __ATTRIB_PACK__ HostCmd_DS_GEN, *PHostCmd_DS_GEN
    ;

#define S_DS_GEN    sizeof(HostCmd_DS_GEN)
/*
 * Define data structure for HostCmd_CMD_GET_HW_SPEC
 * This structure defines the response for the GET_HW_SPEC command
 */
/** HostCmd_DS_GET_HW_SPEC */
typedef struct _HostCmd_DS_GET_HW_SPEC
{
	/* HW Interface version number */
	u16	HWIfVersion;
	
	/* HW version number */
	u16	Version;
	
	/* Max number of TxPD FW can handle*/
	u16	NumOfTxPD;
	
	/* Max no of Multicast address  */	
	u16	NumOfMCastAdr;
	
	/* MAC address */	
	u8	PermanentAddr[6];
	
	/* Region Code */
	u16	RegionCode;
	
	/* Number of antenna used */
	u16	NumberOfAntenna;
	
	/* FW release number, example 0x1234=1.2.3.4 */
	u32	FWReleaseNumber;
					
	/* Base Address of TxPD queue */
	u32	WcbBase; 	
	/* Read Pointer of RxPd queue */
	u32	RxPdRdPtr;
	
	/* Write Pointer of RxPd queue */	
	u32	RxPdWrPtr;
	
	/*FW/HW Capability*/
    	u32 fwCapInfo;
} __ATTRIB_PACK__ HostCmd_DS_GET_HW_SPEC, *PHostCmd_DS_GET_HW_SPEC;

/**  HostCmd_CMD_EEPROM_UPDATE */
typedef struct _HostCmd_DS_EEPROM_UPDATE {
	u16	Action;
	u32	Value;
} __ATTRIB_PACK__ HostCmd_DS_EEPROM_UPDATE, *PHostCmd_DS_EEPROM_UPDATE;

/**  HostCmd_CMD_802_11_RESET */
typedef struct _HostCmd_DS_802_11_RESET
{
    u16 Action; 
} __ATTRIB_PACK__ HostCmd_DS_802_11_RESET, *PHostCmd_DS_802_11_RESET;

typedef struct _HostCmd_DS_802_11_SUBSCRIBE_EVENT {
	u16	Action;
	u16	Events;
} __ATTRIB_PACK__ HostCmd_DS_802_11_SUBSCRIBE_EVENT;

/* 
 * This scan handle Country Information IE(802.11d compliant) 
 * Define data structure for HostCmd_CMD_802_11_SCAN 
 */
/** HostCmd_DS_802_11_SCAN */
typedef struct _HostCmd_DS_802_11_SCAN {
	u8	BSSType;
	u8	BSSID[ETH_ALEN];
	u8  TlvBuffer[1];
	/* MrvlIEtypes_SsIdParamSet_t 	SsIdParamSet; 
	 * MrvlIEtypes_ChanListParamSet_t	ChanListParamSet;
	 * MrvlIEtypes_RatesParamSet_t 	OpRateSet; 
	 * */
} __ATTRIB_PACK__ HostCmd_DS_802_11_SCAN, *PHostCmd_DS_802_11_SCAN;

typedef struct _HostCmd_DS_802_11_SCAN_RSP {
	u16	BSSDescriptSize;
	u8	NumberOfSets;
	u8  BssDescAndTlvBuffer[1];

} __ATTRIB_PACK__ HostCmd_DS_802_11_SCAN_RSP,
    *PHostCmd_DS_802_11_SCAN_RSP;

/** HostCmd_CMD_802_11_GET_LOG */
typedef struct _HostCmd_DS_802_11_GET_LOG {
	u32   mcasttxframe;
	u32   failed;
	u32   retry;
	u32   multiretry;
	u32   framedup;
	u32   rtssuccess;
	u32   rtsfailure;
	u32   ackfailure;
	u32   rxfrag;
	u32   mcastrxframe;
	u32   fcserror;
	u32   txframe;
	u32   wepundecryptable;
} __ATTRIB_PACK__ HostCmd_DS_802_11_GET_LOG,
    *PHostCmd_DS_802_11_GET_LOG;

/**  HostCmd_CMD_MAC_CONTROL */
typedef struct _HostCmd_DS_MAC_CONTROL
{
	u16 Action;
	u16 Reserved;
} __ATTRIB_PACK__ HostCmd_DS_MAC_CONTROL, *PHostCmd_DS_MAC_CONTROL;

/**  HostCmd_CMD_MAC_MULTICAST_ADR */
typedef struct _HostCmd_DS_MAC_MULTICAST_ADR {
    u16 Action;
    u16 NumOfAdrs;
    u8  MACList[MRVDRV_ETH_ADDR_LEN * MRVDRV_MAX_MULTICAST_LIST_SIZE];
} __ATTRIB_PACK__ HostCmd_DS_MAC_MULTICAST_ADR,
    *PHostCmd_DS_MAC_MULTICAST_ADR;

/** HostCmd_CMD_802_11_AUTHENTICATE */
typedef struct _HostCmd_DS_802_11_AUTHENTICATE {
	u8	MacAddr[ETH_ALEN];
	u8	AuthType;
	u8	Reserved[10];
} __ATTRIB_PACK__ HostCmd_DS_802_11_AUTHENTICATE,
    *PHostCmd_DS_802_11_AUTHENTICATE;

/** HostCmd_RET_802_11_AUTHENTICATE */
typedef struct _HostCmd_DS_802_11_AUTHENTICATE_RSP
{
    u8  MacAddr[6];
    u8  AuthType;
    u8  AuthStatus;
} __ATTRIB_PACK__ HostCmd_DS_802_11_AUTHENTICATE_RSP,
    *PHostCmd_DS_802_11_AUTHENTICATE_RSP;

/**  HostCmd_CMD_802_11_DEAUTHENTICATE */
typedef struct _HostCmd_DS_802_11_DEAUTHENTICATE
{
    u8  MacAddr[6];
    u16 ReasonCode;
} __ATTRIB_PACK__ HostCmd_DS_802_11_DEAUTHENTICATE,
    *PHostCmd_DS_802_11_DEAUTHENTICATE;

/** HostCmd_DS_802_11_ASSOCIATE */
typedef struct _HostCmd_DS_802_11_ASSOCIATE 
{
	u8				PeerStaAddr[6];
	IEEEtypes_CapInfo_t		CapInfo;
	u16			 	ListenInterval;
	u16				BcnPeriod;
	u8				DtimPeriod;

	/*
	 * 	MrvlIEtypes_SsIdParamSet_t 	SsIdParamSet;
	 * 	MrvlIEtypes_PhyParamSet_t	PhyParamSet;
	 *	MrvlIEtypes_SsParamSet_t	SsParamSet;
	 *	MrvlIEtypes_RatesParamSet_t	RatesParamSet;
	 */
} __ATTRIB_PACK__ HostCmd_DS_802_11_ASSOCIATE,
    *PHostCmd_DS_802_11_ASSOCIATE;

/**  HostCmd_CMD_802_11_DISASSOCIATE */
typedef struct _HostCmd_DS_802_11_DISASSOCIATE
{
	u8 DestMacAddr[6];
	u16 ReasonCode; 
} __ATTRIB_PACK__ HostCmd_DS_802_11_DISASSOCIATE,
    *PHostCmd_DS_802_11_DISASSOCIATE;

/** HostCmd_RET_802_11_ASSOCIATE */
typedef struct
{
    IEEEtypes_AssocRsp_t assocRsp;
} __ATTRIB_PACK__ HostCmd_DS_802_11_ASSOCIATE_RSP;

/**  HostCmd_RET_802_11_AD_HOC_JOIN */
typedef struct _HostCmd_DS_802_11_AD_HOC_RESULT
{
  	u8 PAD[3];
	u8 BSSID[MRVDRV_ETH_ADDR_LEN];
} __ATTRIB_PACK__ HostCmd_DS_802_11_AD_HOC_RESULT,
    *PHostCmd_DS_802_11_AD_HOC_RESULT;

/**  HostCmd_CMD_802_11_SET_WEP */
typedef struct _HostCmd_DS_802_11_SET_WEP
{
	/* ACT_ADD, ACT_REMOVE or ACT_ENABLE  */
	u16 Action;  
	
	/* Key Index selected for Tx */
	u16 KeyIndex; 
	
	/* 40, 128bit or TXWEP */
	u8 WEPTypeForKey1;
	
	u8 WEPTypeForKey2;
	u8 WEPTypeForKey3;
	u8 WEPTypeForKey4;
	u8 WEP1[16];
	u8 WEP2[16];
	u8 WEP3[16];
	u8 WEP4[16];
} __ATTRIB_PACK__ HostCmd_DS_802_11_SET_WEP,
    *PHostCmd_DS_802_11_SET_WEP;

/**  HostCmd_CMD_802_3_GET_STAT */
typedef struct _HostCmd_DS_802_3_GET_STAT
{
	u32 XmitOK;
	u32 RcvOK;
	u32 XmitError;
	u32 RcvError;
	u32 RcvNoBuffer;
	u32 RcvCRCError;
} __ATTRIB_PACK__ HostCmd_DS_802_3_GET_STAT,
    *PHostCmd_DS_802_3_GET_STAT;

/** HostCmd_CMD_802_11_GET_STAT */
typedef struct _HostCmd_DS_802_11_GET_STAT
{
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
} __ATTRIB_PACK__ HostCmd_DS_802_11_GET_STAT,
    *PHostCmd_DS_802_11_GET_STAT;

/** HostCmd_DS_802_11_AD_HOC_STOP */
typedef struct _HostCmd_DS_802_11_AD_HOC_STOP {

} __ATTRIB_PACK__ HostCmd_DS_802_11_AD_HOC_STOP, 
    *PHostCmd_DS_802_11_AD_HOC_STOP;

/** HostCmd_DS_802_11_BEACON_STOP */
typedef struct _HostCmd_DS_802_11_BEACON_STOP {

} __ATTRIB_PACK__ HostCmd_DS_802_11_BEACON_STOP, 
    *PHostCmd_DS_802_11_BEACON_STOP;

/**  HostCmd_CMD_802_11_SNMP_MIB */
typedef struct _HostCmd_DS_802_11_SNMP_MIB
{
	u16 QueryType;	
	u16 OID;	
	u16 BufSize;	
	u8 Value[128];
} __ATTRIB_PACK__ HostCmd_DS_802_11_SNMP_MIB,
    *PHostCmd_DS_802_11_SNMP_MIB;

/**  HostCmd_CMD_MAC_REG_MAP */
typedef struct _HostCmd_DS_MAC_REG_MAP
{
	u16 BufferSize;
	u8 RegMap[128];
	u16 Reserved;
} __ATTRIB_PACK__ HostCmd_DS_MAC_REG_MAP, *PHostCmd_DS_MAC_REG_MAP;

/*  HostCmd_CMD_BBP_REG_MAP */
typedef struct _HostCmd_DS_BBP_REG_MAP
{
	u16 BufferSize;
	u8 RegMap[128];
	u16 Reserved;
} __ATTRIB_PACK__ HostCmd_DS_BBP_REG_MAP, *PHostCmd_DS_BBP_REG_MAP;

/** HostCmd_CMD_RF_REG_MAP */
typedef struct _HostCmd_DS_RF_REG_MAP
{
	u16 BufferSize;
	u8 RegMap[64];
	u16 Reserved;
} __ATTRIB_PACK__ HostCmd_DS_RF_REG_MAP, *PHostCmd_DS_RF_REG_MAP;

/** HostCmd_CMD_MAC_REG_ACCESS */
typedef struct _HostCmd_DS_MAC_REG_ACCESS
{
	u16 Action;
	u16 Offset;
	u32 Value;
} __ATTRIB_PACK__ HostCmd_DS_MAC_REG_ACCESS,
    *PHostCmd_DS_MAC_REG_ACCESS;

/** HostCmd_CMD_BBP_REG_ACCESS */
typedef struct _HostCmd_DS_BBP_REG_ACCESS
{
	u16 Action;
	u16 Offset;
	u8 Value;
	u8 Reserved[3];
} __ATTRIB_PACK__ HostCmd_DS_BBP_REG_ACCESS,
    *PHostCmd_DS_BBP_REG_ACCESS;

/**  HostCmd_CMD_RF_REG_ACCESS */
typedef struct _HostCmd_DS_RF_REG_ACCESS
{
	u16 Action;
	u16 Offset;
	u8 Value;
	u8 Reserved[3];
} __ATTRIB_PACK__ HostCmd_DS_RF_REG_ACCESS,
    *PHostCmd_DS_RF_REG_ACCESS;

/** HostCmd_CMD_802_11_RADIO_CONTROL */
typedef struct _HostCmd_DS_802_11_RADIO_CONTROL
{
	u16 Action;
	u16 Control;
} __ATTRIB_PACK__ HostCmd_DS_802_11_RADIO_CONTROL,
    *PHostCmd_DS_802_11_RADIO_CONTROL;

/* HostCmd_DS_802_11_SLEEP_PARAMS */
typedef struct _HostCmd_DS_802_11_SLEEP_PARAMS
{
	/* ACT_GET/ACT_SET */
	u16 	Action;		
	
	/* Sleep clock error in ppm */
	u16 	Error;		
	
	/* Wakeup offset in usec */
	u16 	Offset; 	
	
	/* Clock stabilization time in usec */
	u16 	StableTime; 	
	
	/* Control periodic calibration */
	u8 	CalControl; 	
	
	/* Control the use of external sleep clock */
	u8 	ExternalSleepClk;
	
	/* Reserved field, should be set to zero */
	u16 	Reserved; 
} __ATTRIB_PACK__ HostCmd_DS_802_11_SLEEP_PARAMS,
    *PHostCmd_DS_802_11_SLEEP_PARAMS;

/* HostCmd_DS_802_11_SLEEP_PERIOD */
typedef struct _HostCmd_DS_802_11_SLEEP_PERIOD
{
	/* ACT_GET/ACT_SET */
	u16 	Action;	
	
	/* Sleep Period in msec */
	u16 	Period; 
} __ATTRIB_PACK__ HostCmd_DS_802_11_SLEEP_PERIOD,
    *PHostCmd_DS_802_11_SLEEP_PERIOD;


/* HostCmd_DS_802_11_INACTIVITY_TIMEOUT */
typedef struct _HostCmd_DS_802_11_INACTIVITY_TIMEOUT
{
    /* ACT_GET/ACT_SET */   
    u16     Action;     
    
    /* Inactivity timeout in msec */
    u16     Timeout;    
} __ATTRIB_PACK__ HostCmd_DS_802_11_INACTIVITY_TIMEOUT,
    *PHostCmd_DS_802_11_INACTIVITY_TIMEOUT;

/** HostCmd_CMD_802_11_RF_CHANNEL */
typedef struct _HostCmd_DS_802_11_RF_CHANNEL
{
	u16	Action;
	u16	CurrentChannel;
	u16	RFType;
	u16	Reserved;
	u8	ChannelList[32];
} __ATTRIB_PACK__ HostCmd_DS_802_11_RF_CHANNEL,
    *PHostCmd_DS_802_11_RF_CHANNEL;

/**  HostCmd_CMD_802_11_RSSI */
typedef struct _HostCmd_DS_802_11_RSSI {
	/* weighting factor */
	u16	N;  
	
	u16	Reserved_0;
	u16	Reserved_1;
	u16	Reserved_2;
} __ATTRIB_PACK__ HostCmd_DS_802_11_RSSI, *PHostCmd_DS_802_11_RSSI;

/** HostCmd_DS_802_11_RSSI_RSP */ 
typedef struct _HostCmd_DS_802_11_RSSI_RSP {
	u16	SNR;
	u16	NoiseFloor;
	u16	AvgSNR;
	u16	AvgNoiseFloor;
} __ATTRIB_PACK__ HostCmd_DS_802_11_RSSI_RSP, *PHostCmd_DS_802_11_RSSI_RSP;

/** HostCmd_DS_802_11_MAC_ADDRESS */
typedef struct _HostCmd_DS_802_11_MAC_ADDRESS {
    u16 Action;
    u8  MacAdd[ETH_ALEN];
} __ATTRIB_PACK__ HostCmd_DS_802_11_MAC_ADDRESS,
    *PHostCmd_DS_802_11_MAC_ADDRESS;

/** HostCmd_CMD_802_11_RF_TX_POWER */
typedef struct _HostCmd_DS_802_11_RF_TX_POWER {
    u16 Action;
    u16 CurrentLevel;
} __ATTRIB_PACK__ HostCmd_DS_802_11_RF_TX_POWER,
    *PHostCmd_DS_802_11_RF_TX_POWER;

/** HostCmd_CMD_802_11_RF_ANTENNA */
typedef struct _HostCmd_DS_802_11_RF_ANTENNA {
    u16 Action;

    /*  Number of antennas or 0xffff(diversity) */
    u16 AntennaMode;           
    
} __ATTRIB_PACK__ HostCmd_DS_802_11_RF_ANTENNA,
    *PHostCmd_DS_802_11_RF_ANTENNA;

/** HostCmd_CMD_802_11_PS_MODE */
typedef struct _HostCmd_DS_802_11_PS_MODE
{
	u16 Action;
	u16 NullPktInterval;
	u16 MultipleDtim;
	u16 Reserved;
	u16 LocalListenInterval;
} __ATTRIB_PACK__ HostCmd_DS_802_11_PS_MODE,
    *PHostCmd_DS_802_11_PS_MODE;

/** PS_CMD_ConfirmSleep */
typedef struct _PS_CMD_ConfirmSleep {
	u16	Command;
	u16	Size;
	u16	SeqNum;
	u16	Result;

	u16	Action;
	u16	Reserved1;
	u16	MultipleDtim;
	u16	Reserved;
	u16 	LocalListenInterval;
} __ATTRIB_PACK__ PS_CMD_ConfirmSleep, *PPS_CMD_ConfirmSleep;


/** HostCmd_CMD_802_11_DATA_RATE */
typedef struct _HostCmd_DS_802_11_DATA_RATE {
	u16	Action;
	u16	Reserverd;
	u8	DataRate[HOSTCMD_SUPPORTED_RATES];
} __ATTRIB_PACK__ HostCmd_DS_802_11_DATA_RATE,
    *PHostCmd_DS_802_11_DATA_RATE;

/** HostCmd_DS_802_11_RATE_ADAPT_RATESET */
typedef struct _HostCmd_DS_802_11_RATE_ADAPT_RATESET {
	u16	Action;
	u16	EnableHwAuto;
	u16	Bitmap;
} __ATTRIB_PACK__ HostCmd_DS_802_11_RATE_ADAPT_RATESET,
	*PHostCmd_DS_802_11_RATE_ADAPT_RATESET;

/** HostCmd_DS_802_11_AD_HOC_START*/
typedef struct _HostCmd_DS_802_11_AD_HOC_START
{
	u8 SSID[MRVDRV_MAX_SSID_LENGTH];
	u8 BSSType;
	u16 BeaconPeriod;
	u8 DTIMPeriod;
	IEEEtypes_SsParamSet_t SsParamSet;
	IEEEtypes_PhyParamSet_t PhyParamSet;
	u16 ProbeDelay;
	IEEEtypes_CapInfo_t Cap;
	u8 DataRate[HOSTCMD_SUPPORTED_RATES];
       	u8 tlv_memory_size_pad[100];
} __ATTRIB_PACK__ HostCmd_DS_802_11_AD_HOC_START,
    *PHostCmd_DS_802_11_AD_HOC_START;

/** AdHoc_BssDesc_t */
typedef struct  _AdHoc_BssDesc_t {
	u8	BSSID[6];
	u8	SSID[32];
	u8	BSSType;
	u16	BeaconPeriod;
	u8	DTIMPeriod;
	u8	TimeStamp[8];
	u8	LocalTime[8];
	IEEEtypes_PhyParamSet_t	PhyParamSet;
	IEEEtypes_SsParamSet_t	SsParamSet;
	IEEEtypes_CapInfo_t	Cap;
	u8  DataRates[HOSTCMD_SUPPORTED_RATES];
	
	/* DO NOT ADD ANY FIELDS TO THIS STRUCTURE.	 It is used below in the
	 *	Adhoc join command and will cause a binary layout mismatch with 
	 *	the firmware 
	 */
} __ATTRIB_PACK__ AdHoc_BssDesc_t;


/** HostCmd_DS_802_11_AD_HOC_JOIN */
typedef struct _HostCmd_DS_802_11_AD_HOC_JOIN
{
	AdHoc_BssDesc_t BssDescriptor;
	u16 FailTimeOut;
	u16 ProbeDelay;
       
} __ATTRIB_PACK__ HostCmd_DS_802_11_AD_HOC_JOIN,
  *PHostCmd_DS_802_11_AD_HOC_JOIN;

/** HostCmd_DS_802_11_ENABLE_RSN */
typedef struct _HostCmd_DS_802_11_ENABLE_RSN {
	u16                  Action;	
	u16                  Enable;
}__ATTRIB_PACK__ HostCmd_DS_802_11_ENABLE_RSN,
    *PHostCmd_DS_802_11_ENABLE_RSN;

/** HostCmd_DS_802_11_QUERY_TKIP_REPLY_CNTRS */
typedef struct _HostCmd_DS_802_11_QUERY_TKIP_REPLY_CNTRS {
	u16                  CmdCode;
	u16                  Size;
	u16                  SeqNum;
	u16                  Result;
	u32                  NumTkipCntrs;
}__ATTRIB_PACK__ HostCmd_DS_802_11_QUERY_TKIP_REPLY_CNTRS,
    *PHostCmd_DS_802_11_QUERY_TKIP_REPLY_CNTRS;

/** HostCmd_DS_802_11_PAIRWISE_TSC */
typedef struct _HostCmd_DS_802_11_PAIRWISE_TSC {
	u16                  CmdCode;
	u16                  Size;
	u16                  SeqNum;
	u16                  Result;
    u16                  Action;
    u32                  Txlv32;
    u16                  Txlv16;
}__ATTRIB_PACK__ HostCmd_DS_802_11_PAIRWISE_TSC, 
    *PHostCmd_DS_802_11_PAIRWISE_TSC;

/** HostCmd_DS_802_11_GROUP_TSC */
typedef struct _HostCmd_DS_802_11_GROUP_TSC {
	u16                  CmdCode;
	u16                  Size;
	u16                  SeqNum;
	u16                  Result;
	u16                  Action;
	u32                  Txlv32;
	u16                  Txlv16;
}__ATTRIB_PACK__ HostCmd_DS_802_11_GROUP_TSC, 
    *PHostCmd_DS_802_11_GROUP_TSC;

typedef union _KeyInfo_WEP_t {
    u8  Reserved;           
    
    /* bits 1-4: Specifies the index of key */
    u8  WepKeyIndex;        
    
    /* bit 0: Specifies that this key is 
     * to be used as the default for TX data packets 
     * */
    u8  isWepDefaultKey;   
} __ATTRIB_PACK__ KeyInfo_WEP_t;

typedef union _KeyInfo_TKIP_t {
    u8  Reserved;           
    
    /* bit 2: Specifies that this key is 
     * enabled and valid to use */
    u8  isKeyEnabled;       
    
    /* bit 1: Specifies that this key is
     * to be used as the unicast key */
    u8  isUnicastKey;       
    
    /* bit 0: Specifies that this key is 
     * to be used as the multicast key */
    u8  isMulticastKey;     
} __ATTRIB_PACK__ KeyInfo_TKIP_t;

typedef union _KeyInfo_AES_t {
    u8  Reserved;           

    /* bit 2: Specifies that this key is
     * enabled and valid to use */
    u8  isKeyEnabled;       

    /* bit 1: Specifies that this key is
     * to be used as the unicast key */
    u8  isUnicastKey;       
    
    /* bit 0: Specifies that this key is 
     * to be used as the multicast key */
    u8  isMulticastKey;     
} __ATTRIB_PACK__ KeyInfo_AES_t;

/** KeyMaterial_TKIP_t */
typedef struct _KeyMaterial_TKIP_t {
    /* TKIP encryption/decryption key */
    u8  TkipKey[16];            
    
    /* TKIP TX MIC Key */
    u8  TkipTxMicKey[16];      
    
    /* TKIP RX MIC Key */
    u8  TkipRxMicKey[16];       
} __ATTRIB_PACK__ KeyMaterial_TKIP_t,
    *PKeyMaterial_TKIP_t;

/** KeyMaterial_AES_t */
typedef struct _KeyMaterial_AES_t {
    /* AES encryption/decryption key */
    u8  AesKey[16];         
} __ATTRIB_PACK__ KeyMaterial_AES_t,
    *PKeyMaterial_AES_t;

/** MrvlIEtype_KeyParamSet_t */
typedef struct _MrvlIEtype_KeyParamSet_t {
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
    u8  Key[32];    
} __ATTRIB_PACK__ MrvlIEtype_KeyParamSet_t,
    *PMrvlIEtype_KeyParamSet_t;

/** HostCmd_DS_802_11_KEY_MATERIAL */
typedef struct _HostCmd_DS_802_11_KEY_MATERIAL {
    u16             Action;     
    
    MrvlIEtype_KeyParamSet_t	KeyParamSet;	
} __ATTRIB_PACK__ HostCmd_DS_802_11_KEY_MATERIAL,
    *PHostCmd_DS_802_11_KEY_MATERIAL;




/** HostCmd_DS_802_11_EEPROM_ACCESS */
typedef struct _HostCmd_DS_802_11_EEPROM_ACCESS {
    u16 Action;
    
   /* multiple 4 */ 
    u16 Offset;
    u16 ByteCount;
    u8  Value; 
} __ATTRIB_PACK__ HostCmd_DS_802_11_EEPROM_ACCESS,
    *pHostCmd_DS_802_11_EEPROM_ACCESS;




/** HostCmd_DS_802_11_TPC_CFG */
typedef struct _HostCmd_DS_802_11_TPC_CFG {
	u16   Action;
	u8    Enable;
	s8    P0;
	s8    P1;
	s8    P2;
	u8    UseSNR;
} __ATTRIB_PACK__ HostCmd_DS_802_11_TPC_CFG;

/** HostCmd_DS_802_11_LED_CTRL */
typedef struct _HostCmd_DS_802_11_LED_CTRL {
  u16 Action;
  u16 NumLed;
  u8 data[256];
} __ATTRIB_PACK__ HostCmd_DS_802_11_LED_CTRL;

/*** HostCmd_DS_802_11_PWR_CFG */
typedef struct _HostCmd_DS_802_11_PWR_CFG {
	u16   Action;
	u8    Enable;
	s8    PA_P0;
	s8    PA_P1;
	s8    PA_P2;
} __ATTRIB_PACK__ HostCmd_DS_802_11_PWR_CFG;


/** HostCmd_DS_802_11_AFC */
typedef struct _HostCmd_DS_802_11_AFC {
    u16 afc_auto;
    union {
        struct {
            u16 threshold;
            u16 period;
        } auto_mode;

        struct {
            s16 timing_offset;
            s16 carrier_offset;
        } manual_mode;
    } b;
} __ATTRIB_PACK__ HostCmd_DS_802_11_AFC;

#define afc_data    b.data
#define afc_thre    b.auto_mode.threshold
#define afc_period  b.auto_mode.period
#define afc_toff    b.manual_mode.timing_offset
#define afc_foff    b.manual_mode.carrier_offset



typedef struct _HostCmd_TX_RATE_QUERY
{
    u16 TxRate; 
} __ATTRIB_PACK__ HostCmd_TX_RATE_QUERY, *PHostCmd_TX_RATE_QUERY;


typedef struct {
	u64 TsfValue;
} __ATTRIB_PACK__ HostCmd_DS_GET_TSF;


/** _HostCmd_DS_COMMAND*/
struct _HostCmd_DS_COMMAND {

    /** Command Header */
    u16 Command;
    u16 Size;
    u16 SeqNum;
    u16 Result;

    /** Command Body */
    union {
        HostCmd_DS_GET_HW_SPEC               hwspec;
        HostCmd_DS_802_11_PS_MODE            psmode;
        HostCmd_DS_802_11_SCAN               scan;
        HostCmd_DS_802_11_SCAN_RSP           scanresp;
        HostCmd_DS_MAC_CONTROL               macctrl;
        HostCmd_DS_802_11_ASSOCIATE          associate;
        HostCmd_DS_802_11_ASSOCIATE_RSP      associatersp;
        HostCmd_DS_802_11_DEAUTHENTICATE     deauth; 
        HostCmd_DS_802_11_SET_WEP            wep;
        HostCmd_DS_802_11_AD_HOC_START       ads;
        HostCmd_DS_802_11_RESET              reset;
        HostCmd_DS_802_11_AD_HOC_RESULT      result;
        HostCmd_DS_802_11_GET_LOG            glog;
        HostCmd_DS_802_11_AUTHENTICATE       auth;
        HostCmd_DS_802_11_AUTHENTICATE_RSP   rauth;
        HostCmd_DS_802_11_GET_STAT           gstat;
        HostCmd_DS_802_3_GET_STAT            gstat_8023;
        HostCmd_DS_802_11_SNMP_MIB           smib;
        HostCmd_DS_802_11_RF_TX_POWER        txp;
        HostCmd_DS_802_11_RF_ANTENNA         rant;
        HostCmd_DS_802_11_DATA_RATE          drate;
        HostCmd_DS_802_11_RATE_ADAPT_RATESET rateset;
        HostCmd_DS_MAC_MULTICAST_ADR         madr;
        HostCmd_DS_802_11_AD_HOC_JOIN        adj;
        HostCmd_DS_802_11_RADIO_CONTROL      radio;
        HostCmd_DS_802_11_RF_CHANNEL         rfchannel;
        HostCmd_DS_802_11_RSSI               rssi;
        HostCmd_DS_802_11_RSSI_RSP           rssirsp;
        HostCmd_DS_802_11_DISASSOCIATE       dassociate;
        HostCmd_DS_802_11_AD_HOC_STOP        adhoc_stop;
        HostCmd_DS_802_11_MAC_ADDRESS        macadd;
        HostCmd_DS_802_11_ENABLE_RSN         enbrsn;
        HostCmd_DS_802_11_KEY_MATERIAL       keymaterial;
        HostCmd_DS_MAC_REG_ACCESS            macreg;
        HostCmd_DS_BBP_REG_ACCESS            bbpreg;
        HostCmd_DS_RF_REG_ACCESS             rfreg;
        HostCmd_DS_802_11_BEACON_STOP        beacon_stop;
        HostCmd_DS_802_11_EEPROM_ACCESS      rdeeprom;

    
        HostCmd_DS_802_11D_DOMAIN_INFO       domaininfo;
        HostCmd_DS_802_11D_DOMAIN_INFO_RSP   domaininforesp;

        HostCmd_DS_802_11_SLEEP_PARAMS       sleep_params;
        HostCmd_DS_802_11_INACTIVITY_TIMEOUT inactivity_timeout;
        HostCmd_DS_802_11_SLEEP_PERIOD       ps_sleeppd;
        HostCmd_DS_802_11_TPC_CFG            tpccfg;
        HostCmd_DS_802_11_PWR_CFG            pwrcfg;
        HostCmd_DS_802_11_AFC                afc;
        HostCmd_DS_802_11_LED_CTRL           ledgpio;

	HostCmd_TX_RATE_QUERY			txrate;	
        HostCmd_DS_GET_TSF                   gettsf;
    } params;
} __ATTRIB_PACK__;

#endif
