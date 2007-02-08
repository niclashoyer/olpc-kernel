/** 
  * This header file contains definition for global types
  */
#ifndef _WLAN_TYPES_
#define _WLAN_TYPES_

#include <linux/if_ether.h>

/** IEEE type definitions  */
enum ieeetypes_elementid {
	SSID = 0,
	SUPPORTED_RATES,
	FH_PARAM_SET,
	DS_PARAM_SET,
	CF_PARAM_SET,
	TIM,
	IBSS_PARAM_SET,
	COUNTRY_INFO = 7,

	CHALLENGE_TEXT = 16,

	EXTENDED_SUPPORTED_RATES = 50,

	VENDOR_SPECIFIC_221 = 221,

	WPA_IE = 221,
	WPA2_IE = 48,

	EXTRA_IE = 133,
} __attribute__ ((packed));

#define CAPINFO_MASK	(~(0xda00))

struct ieeetypes_capinfo {
	u8 Ess:1;
	u8 Ibss:1;
	u8 CfPollable:1;
	u8 CfPollRqst:1;
	u8 Privacy:1;
	u8 ShortPreamble:1;
	u8 Pbcc:1;
	u8 ChanAgility:1;
	u8 SpectrumMgmt:1;
	u8 Rsrvd3:1;
	u8 ShortSlotTime:1;
	u8 Apsd:1;
	u8 Rsvrd2:1;
	u8 DSSSOFDM:1;
	u8 Rsrvd1:2;
} __attribute__ ((packed));

/** ieeetypes_cfparamset */
struct ieeetypes_cfparamset {
	u8 ElementId;
	u8 Len;
	u8 CfpCnt;
	u8 CfpPeriod;
	u16 CfpMaxDuration;
	u16 CfpDurationRemaining;
} __attribute__ ((packed));

struct ieeetypes_ibssparamset {
	u8 ElementId;
	u8 Len;
	u16 AtimWindow;
} __attribute__ ((packed));

/** IEEEtypes_ssparamset */
union IEEEtypes_ssparamset {
	struct ieeetypes_cfparamset CfParamSet;
	struct ieeetypes_ibssparamset IbssParamSet;
} __attribute__ ((packed));

/** IEEEtypes_FhParamSet */
struct IEEEtypes_FhParamSet {
	u8 ElementId;
	u8 Len;
	u16 DwellTime;
	u8 HopSet;
	u8 HopPattern;
	u8 HopIndex;
} __attribute__ ((packed));

struct IEEEtypes_DsParamSet {
	u8 ElementId;
	u8 Len;
	u8 CurrentChan;
} __attribute__ ((packed));

/** IEEEtypes_DsParamSet */
union IEEEtypes_phyparamset {
	struct IEEEtypes_FhParamSet FhParamSet;
	struct IEEEtypes_DsParamSet DsParamSet;
} __attribute__ ((packed));

struct IEEEtypes_AssocRsp {
	struct ieeetypes_capinfo capability;
	u16 statusCode;
	u16 AId;
	u8 IEBuffer[1];
} __attribute__ ((packed));

/** TLV  type ID definition */
#define PROPRIETARY_TLV_BASE_ID		0x0100

/* Terminating TLV type */
#define MRVL_TERMINATE_TLV_ID		0xffff

#define TLV_TYPE_SSID				0x0000
#define TLV_TYPE_RATES				0x0001
#define TLV_TYPE_PHY_FH				0x0002
#define TLV_TYPE_PHY_DS				0x0003
#define TLV_TYPE_CF				    0x0004
#define TLV_TYPE_IBSS				0x0006

#define TLV_TYPE_DOMAIN				0x0007

#define TLV_TYPE_POWER_CAPABILITY	0x0021

#define TLV_TYPE_KEY_MATERIAL       (PROPRIETARY_TLV_BASE_ID + 0)
#define TLV_TYPE_CHANLIST           (PROPRIETARY_TLV_BASE_ID + 1)
#define TLV_TYPE_NUMPROBES          (PROPRIETARY_TLV_BASE_ID + 2)
#define TLV_TYPE_RSSI_LOW           (PROPRIETARY_TLV_BASE_ID + 4)
#define TLV_TYPE_SNR_LOW            (PROPRIETARY_TLV_BASE_ID + 5)
#define TLV_TYPE_FAILCOUNT          (PROPRIETARY_TLV_BASE_ID + 6)
#define TLV_TYPE_BCNMISS            (PROPRIETARY_TLV_BASE_ID + 7)
#define TLV_TYPE_LED_GPIO           (PROPRIETARY_TLV_BASE_ID + 8)
#define TLV_TYPE_LEDBEHAVIOR        (PROPRIETARY_TLV_BASE_ID + 9)
#define TLV_TYPE_PASSTHROUGH        (PROPRIETARY_TLV_BASE_ID + 10)
#define TLV_TYPE_REASSOCAP          (PROPRIETARY_TLV_BASE_ID + 11)
#define TLV_TYPE_POWER_TBL_2_4GHZ   (PROPRIETARY_TLV_BASE_ID + 12)
#define TLV_TYPE_POWER_TBL_5GHZ     (PROPRIETARY_TLV_BASE_ID + 13)
#define TLV_TYPE_BCASTPROBE	    (PROPRIETARY_TLV_BASE_ID + 14)
#define TLV_TYPE_NUMSSID_PROBE	    (PROPRIETARY_TLV_BASE_ID + 15)
#define TLV_TYPE_WMMQSTATUS   	    (PROPRIETARY_TLV_BASE_ID + 16)
#define TLV_TYPE_CRYPTO_DATA	    (PROPRIETARY_TLV_BASE_ID + 17)
#define TLV_TYPE_WILDCARDSSID	    (PROPRIETARY_TLV_BASE_ID + 18)
#define TLV_TYPE_TSFTIMESTAMP	    (PROPRIETARY_TLV_BASE_ID + 19)
#define TLV_TYPE_RSSI_HIGH          (PROPRIETARY_TLV_BASE_ID + 22)
#define TLV_TYPE_SNR_HIGH           (PROPRIETARY_TLV_BASE_ID + 23)

/** TLV related data structures*/
/** MrvlIEtypesHeader */
struct MrvlIEtypesHeader {
	u16 type;
	u16 Len;
} __attribute__ ((packed));

/** MrvlIEtypes_Data */
struct MrvlIEtypes_Data {
	struct MrvlIEtypesHeader Header;
	u8 Data[1];
} __attribute__ ((packed));

/** MrvlIEtypes_RatesParamSet */
struct MrvlIEtypes_RatesParamSet {
	struct MrvlIEtypesHeader Header;
	u8 Rates[1];
} __attribute__ ((packed));

/** MrvlIEtypes_ssidParamSet */
struct MrvlIEtypes_ssidParamSet {
	struct MrvlIEtypesHeader Header;
	u8 ssid[1];
} __attribute__ ((packed));

/** MrvlIEtypes_WildCardssidParamSet */
struct MrvlIEtypes_WildCardssidParamSet {
	struct MrvlIEtypesHeader Header;
	u8 MaxSsidlength;
	u8 ssid[1];
} __attribute__ ((packed));

/** chanscanmode */
struct chanscanmode {
	u8 passivescan:1;
	u8 disablechanfilt:1;
	u8 Reserved_2_7:6;
} __attribute__ ((packed));

/** ChanScanParamSet */
struct ChanScanParamSet {
	u8 radiotype;
	u8 channumber;
	struct chanscanmode chanscanmode;
	u16 minscantime;
	u16 maxscantime;
} __attribute__ ((packed));

/** MrvlIEtypes_ChanListParamSet */
struct MrvlIEtypes_ChanListParamSet {
	struct MrvlIEtypesHeader Header;
	struct ChanScanParamSet ChanScanParam[1];
} __attribute__ ((packed));

/** CfParamSet */
struct CfParamSet {
	u8 CfpCnt;
	u8 CfpPeriod;
	u16 CfpMaxDuration;
	u16 CfpDurationRemaining;
} __attribute__ ((packed));

/** IbssParamSet */
struct IbssParamSet {
	u16 AtimWindow;
} __attribute__ ((packed));

/** MrvlIEtypes_ssparamset */
struct MrvlIEtypes_ssparamset {
	struct MrvlIEtypesHeader Header;
	union {
		struct CfParamSet CfParamSet[1];
		struct IbssParamSet IbssParamSet[1];
	} cf_ibss;
} __attribute__ ((packed));

/** FhParamSet */
struct FhParamSet {
	u16 DwellTime;
	u8 HopSet;
	u8 HopPattern;
	u8 HopIndex;
} __attribute__ ((packed));

/** DsParamSet */
struct DsParamSet {
	u8 CurrentChan;
} __attribute__ ((packed));

/** MrvlIEtypes_phyparamset */
struct MrvlIEtypes_phyparamset {
	struct MrvlIEtypesHeader Header;
	union {
		struct FhParamSet FhParamSet[1];
		struct DsParamSet DsParamSet[1];
	} fh_ds;
} __attribute__ ((packed));

/** MrvlIEtypes_RsnParamSet */
struct MrvlIEtypes_RsnParamSet {
	struct MrvlIEtypesHeader Header;
	u8 RsnIE[1];
} __attribute__ ((packed));

struct mrvlietypes_tsftimestamp {
	struct MrvlIEtypesHeader Header;
	__le64 tsfTable[1];
} __attribute__ ((packed));

/**  Local Power capability */
struct MrvlIEtypes_Powercapability {
	struct MrvlIEtypesHeader Header;
	s8 MinPower;
	s8 MaxPower;
} __attribute__ ((packed));

/** MrvlIEtypes_RssiParamSet */
struct MrvlIEtypes_RssiThreshold {
	struct MrvlIEtypesHeader Header;
	u8 RSSIvalue;
	u8 RSSIFreq;
} __attribute__ ((packed));

/** MrvlIEtypes_SnrThreshold */
struct MrvlIEtypes_SnrThreshold {
	struct MrvlIEtypesHeader Header;
	u8 SNRvalue;
	u8 SNRFreq;
} __attribute__ ((packed));

/** MrvlIEtypes_FailureCountt */
struct MrvlIEtypes_FailureCount {
	struct MrvlIEtypesHeader Header;
	u8 Failvalue;
	u8 FailFreq;
} __attribute__ ((packed));

/** MrvlIEtypes_BeaconsMissed */
struct MrvlIEtypes_BeaconsMissed {
	struct MrvlIEtypesHeader Header;
	u8 BeaconMissed;
	u8 Reserved;
} __attribute__ ((packed));

/** MrvlIEtypes_numprobes */
struct MrvlIEtypes_numprobes {
	struct MrvlIEtypesHeader Header;
	u16 numprobes;
} __attribute__ ((packed));

/** MrvlIEtypes_BcastProbe */
struct MrvlIEtypes_BcastProbe {
	struct MrvlIEtypesHeader Header;
	u16 BcastProbe;
} __attribute__ ((packed));

/** MrvlIEtypes_NumSSIDProbe */
struct MrvlIEtypes_NumSSIDProbe {
	struct MrvlIEtypesHeader Header;
	u16 NumSSIDProbe;
} __attribute__ ((packed));

struct Led_Pin {
	u8 Led;
	u8 Pin;
} __attribute__ ((packed));

/* MrvlIEtypes_LedGpio */
struct MrvlIEtypes_LedGpio {
	struct MrvlIEtypesHeader Header;
	struct Led_Pin LedPin[1];
} __attribute__ ((packed));

#endif				/* _WLAN_TYPES_ */
