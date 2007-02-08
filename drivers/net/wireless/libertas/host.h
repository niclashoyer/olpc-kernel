/** 
  * This file contains definitions of WLAN commands.
  */

#ifndef _HOST_H_
#define _HOST_H_

/** PUBLIC DEFINITIONS */
#define DEFAULT_AD_HOC_CHANNEL       6
#define DEFAULT_AD_HOC_CHANNEL_A    36

/** IEEE 802.11 oids */
#define OID_802_11_SSID                       0x00008002
#define OID_802_11_INFRASTRUCTURE_MODE        0x00008008
#define OID_802_11_FRAGMENTATION_THRESHOLD    0x00008009
#define OID_802_11_RTS_THRESHOLD              0x0000800A
#define OID_802_11_TX_ANTENNA_SELECTED        0x0000800D
#define OID_802_11_SUPPORTED_RATES            0x0000800E
#define OID_802_11_STATISTICS                 0x00008012
#define OID_802_11_TX_RETRYCOUNT              0x0000801D
#define OID_802_11D_ENABLE                    0x00008020

#define cmd_option_waitforrsp             0x0002

/** Host command ID */
#define cmd_code_dnld                 0x0002
#define cmd_get_hw_spec               0x0003
#define cmd_eeprom_update             0x0004
#define cmd_802_11_reset              0x0005
#define cmd_802_11_scan               0x0006
#define cmd_802_11_get_log            0x000b
#define cmd_mac_multicast_adr         0x0010
#define cmd_802_11_authenticate       0x0011
#define cmd_802_11_eeprom_access      0x0059
#define cmd_802_11_associate          0x0050
#define cmd_802_11_set_wep            0x0013
#define cmd_802_11_get_stat           0x0014
#define cmd_802_3_get_stat            0x0015
#define cmd_802_11_snmp_mib           0x0016
#define cmd_mac_reg_map               0x0017
#define cmd_bbp_reg_map               0x0018
#define cmd_mac_reg_access            0x0019
#define cmd_bbp_reg_access            0x001a
#define cmd_rf_reg_access             0x001b
#define cmd_802_11_radio_control      0x001c
#define cmd_802_11_rf_channel         0x001d
#define cmd_802_11_rf_tx_power        0x001e
#define cmd_802_11_rssi               0x001f
#define cmd_802_11_rf_antenna         0x0020

#define cmd_802_11_ps_mode	      0x0021

#define cmd_802_11_data_rate          0x0022
#define cmd_rf_reg_map                0x0023
#define cmd_802_11_deauthenticate     0x0024
#define cmd_802_11_reassociate        0x0025
#define cmd_802_11_disassociate       0x0026
#define cmd_mac_control               0x0028
#define cmd_802_11_ad_hoc_start       0x002b
#define cmd_802_11_ad_hoc_join        0x002c

#define cmd_802_11_query_tkip_reply_cntrs  0x002e
#define cmd_802_11_enable_rsn              0x002f
#define cmd_802_11_pairwise_tsc       0x0036
#define cmd_802_11_group_tsc          0x0037
#define cmd_802_11_key_material       0x005e

#define cmd_802_11_set_afc            0x003c
#define cmd_802_11_get_afc            0x003d

#define cmd_802_11_ad_hoc_stop        0x0040

#define cmd_802_11_beacon_stop        0x0049

#define cmd_802_11_mac_address        0x004D
#define cmd_802_11_eeprom_access      0x0059

#define cmd_802_11_band_config        0x0058

#define cmd_802_11d_domain_info       0x005b

#define cmd_802_11_sleep_params          0x0066

#define cmd_802_11_inactivity_timeout    0x0067

#define cmd_802_11_tpc_cfg               0x0072
#define cmd_802_11_pwr_cfg               0x0073

#define cmd_802_11_led_gpio_ctrl         0x004e

#define cmd_802_11_subscribe_event       0x0075

#define cmd_802_11_rate_adapt_rateset    0x0076

#define cmd_802_11_tx_rate_query	0x007f

#define cmd_get_tsf                      0x0080

#define cmd_bt_access                 0x0087
#define HostCmd_RET_BT_ACCESS                 0x8087

#define cmd_fwt_access                0x0088
#define HostCmd_RET_FWT_ACCESS                0x8088

#define cmd_mesh_access               0x0090
#define HostCmd_RET_MESH_ACCESS               0x8090

/* For the IEEE Power Save */
#define HostCmd_SubCmd_Enter_PS               0x0030
#define HostCmd_SubCmd_Exit_PS                0x0031
#define HostCmd_SubCmd_Sleep_Confirmed        0x0034
#define HostCmd_SubCmd_Full_PowerDown         0x0035
#define HostCmd_SubCmd_Full_PowerUp           0x0036

/* command RET code, MSB is set to 1 */
#define HostCmd_RET_HW_SPEC_INFO              0x8003
#define HostCmd_RET_EEPROM_UPDATE             0x8004
#define HostCmd_RET_802_11_RESET              0x8005
#define HostCmd_RET_802_11_SCAN               0x8006
#define HostCmd_RET_802_11_GET_LOG            0x800b
#define HostCmd_RET_MAC_CONTROL               0x8028
#define HostCmd_RET_MAC_MULTICAST_ADR         0x8010
#define HostCmd_RET_802_11_AUTHENTICATE       0x8011
#define HostCmd_RET_802_11_DEAUTHENTICATE     0x8024
#define HostCmd_RET_802_11_ASSOCIATE          0x8012
#define HostCmd_RET_802_11_REASSOCIATE        0x8025
#define HostCmd_RET_802_11_DISASSOCIATE       0x8026
#define HostCmd_RET_802_11_SET_WEP            0x8013
#define HostCmd_RET_802_11_STAT               0x8014
#define HostCmd_RET_802_3_STAT                0x8015
#define HostCmd_RET_802_11_SNMP_MIB           0x8016
#define HostCmd_RET_MAC_REG_MAP               0x8017
#define HostCmd_RET_BBP_REG_MAP               0x8018
#define HostCmd_RET_RF_REG_MAP                0x8023
#define HostCmd_RET_MAC_REG_ACCESS            0x8019
#define HostCmd_RET_BBP_REG_ACCESS            0x801a
#define HostCmd_RET_RF_REG_ACCESS             0x801b
#define HostCmd_RET_802_11_RADIO_CONTROL      0x801c
#define HostCmd_RET_802_11_RF_CHANNEL         0x801d
#define HostCmd_RET_802_11_RSSI               0x801f
#define HostCmd_RET_802_11_RF_TX_POWER        0x801e
#define HostCmd_RET_802_11_RF_ANTENNA         0x8020
#define HostCmd_RET_802_11_PS_MODE            0x8021
#define HostCmd_RET_802_11_DATA_RATE          0x8022

#define HostCmd_RET_802_11_AD_HOC_START       0x802B
#define HostCmd_RET_802_11_AD_HOC_JOIN        0x802C

#define HostCmd_RET_802_11_QUERY_TKIP_REPLY_CNTRS  0x802e
#define HostCmd_RET_802_11_ENABLE_RSN              0x802f
#define HostCmd_RET_802_11_PAIRWISE_TSC       0x8036
#define HostCmd_RET_802_11_GROUP_TSC          0x8037
#define HostCmd_RET_802_11_KEY_MATERIAL       0x805e

#define HostCmd_ENABLE_RSN                    0x0001
#define HostCmd_DISABLE_RSN                   0x0000

#define HostCmd_ACT_SET                       0x0001
#define HostCmd_ACT_GET                       0x0000

#define HostCmd_ACT_GET_AES                   (HostCmd_ACT_GET + 2)
#define HostCmd_ACT_SET_AES                   (HostCmd_ACT_SET + 2)
#define HostCmd_ACT_REMOVE_AES                (HostCmd_ACT_SET + 3)

#define HostCmd_RET_802_11_SET_AFC            0x803c
#define HostCmd_RET_802_11_GET_AFC            0x803d

#define HostCmd_RET_802_11_AD_HOC_STOP        0x8040

#define HostCmd_RET_802_11_BEACON_STOP        0x8049

#define HostCmd_RET_802_11_MAC_ADDRESS        0x804D
#define HostCmd_RET_802_11_EEPROM_ACCESS      0x8059

#define HostCmd_RET_802_11_BAND_CONFIG        0x8058

#define HostCmd_RET_802_11_SLEEP_PARAMS          0x8066

#define HostCmd_RET_802_11_INACTIVITY_TIMEOUT    0x8067

#define HostCmd_RET_802_11D_DOMAIN_INFO      (0x8000 |                  \
                                              cmd_802_11d_domain_info)

#define HostCmd_RET_802_11_TPC_CFG        (cmd_802_11_tpc_cfg | 0x8000)
#define HostCmd_RET_802_11_PWR_CFG        (cmd_802_11_pwr_cfg | 0x8000)

#define HostCmd_RET_802_11_LED_GPIO_CTRL     0x804e

#define HostCmd_RET_802_11_SUBSCRIBE_EVENT	(cmd_802_11_subscribe_event | 0x8000)

#define HostCmd_RET_802_11_RATE_ADAPT_RATESET	(cmd_802_11_rate_adapt_rateset | 0x8000)

#define HostCmd_RTE_802_11_TX_RATE_QUERY 	(cmd_802_11_tx_rate_query | 0x8000)

#define HostCmd_RET_GET_TSF             0x8080

/* Define action or option for cmd_802_11_set_wep */
#define HostCmd_ACT_ADD                         0x0002
#define HostCmd_ACT_REMOVE                      0x0004
#define HostCmd_ACT_USE_DEFAULT                 0x0008

#define HostCmd_TYPE_WEP_40_BIT                 0x0001
#define HostCmd_TYPE_WEP_104_BIT                0x0002

#define HostCmd_NUM_OF_WEP_KEYS                 4

#define HostCmd_WEP_KEY_INDEX_MASK              0x3fff

/* Define action or option for cmd_802_11_reset */
#define HostCmd_ACT_HALT                        0x0003

/* Define action or option for cmd_802_11_scan */
#define HostCmd_BSS_TYPE_BSS                    0x0001
#define HostCmd_BSS_TYPE_IBSS                   0x0002
#define HostCmd_BSS_TYPE_ANY                    0x0003

/* Define action or option for cmd_802_11_scan */
#define HostCmd_SCAN_TYPE_ACTIVE                0x0000
#define HostCmd_SCAN_TYPE_PASSIVE               0x0001

#define HostCmd_SCAN_RADIO_TYPE_BG		0

#define HostCmd_SCAN_PROBE_DELAY_TIME           0

/* Define action or option for cmd_mac_control */
#define HostCmd_ACT_MAC_RX_ON                   0x0001
#define HostCmd_ACT_MAC_TX_ON                   0x0002
#define HostCmd_ACT_MAC_LOOPBACK_ON             0x0004
#define HostCmd_ACT_MAC_WEP_ENABLE              0x0008
#define HostCmd_ACT_MAC_INT_ENABLE              0x0010
#define HostCmd_ACT_MAC_MULTICAST_ENABLE        0x0020
#define HostCmd_ACT_MAC_BROADCAST_ENABLE        0x0040
#define HostCmd_ACT_MAC_PROMISCUOUS_ENABLE      0x0080
#define HostCmd_ACT_MAC_ALL_MULTICAST_ENABLE    0x0100
#define HostCmd_ACT_MAC_STRICT_PROTECTION_ENABLE  0x0400

/* Define action or option for cmd_802_11_radio_control */
#define HostCmd_TYPE_AUTO_PREAMBLE              0x0001
#define HostCmd_TYPE_SHORT_PREAMBLE             0x0002
#define HostCmd_TYPE_LONG_PREAMBLE              0x0003

#define TURN_ON_RF                              0x01
#define RADIO_ON                                0x01
#define RADIO_OFF                               0x00

#define SET_AUTO_PREAMBLE                       0x05
#define SET_SHORT_PREAMBLE                      0x03
#define SET_LONG_PREAMBLE                       0x01

/* Define action or option for CMD_802_11_RF_CHANNEL */
#define HostCmd_OPT_802_11_RF_CHANNEL_GET       0x00
#define HostCmd_OPT_802_11_RF_CHANNEL_SET       0x01

/* Define action or option for cmd_802_11_rf_tx_power */
#define HostCmd_ACT_TX_POWER_OPT_GET            0x0000
#define HostCmd_ACT_TX_POWER_OPT_SET_HIGH       0x8007
#define HostCmd_ACT_TX_POWER_OPT_SET_MID        0x8004
#define HostCmd_ACT_TX_POWER_OPT_SET_LOW        0x8000

#define HostCmd_ACT_TX_POWER_INDEX_HIGH         0x0007
#define HostCmd_ACT_TX_POWER_INDEX_MID          0x0004
#define HostCmd_ACT_TX_POWER_INDEX_LOW          0x0000

/* Define action or option for cmd_802_11_data_rate */
#define HostCmd_ACT_SET_TX_AUTO                 0x0000
#define HostCmd_ACT_SET_TX_FIX_RATE             0x0001
#define HostCmd_ACT_GET_TX_RATE                 0x0002

#define HostCmd_ACT_SET_RX                      0x0001
#define HostCmd_ACT_SET_TX                      0x0002
#define HostCmd_ACT_SET_BOTH                    0x0003
#define HostCmd_ACT_GET_RX                      0x0004
#define HostCmd_ACT_GET_TX                      0x0008
#define HostCmd_ACT_GET_BOTH                    0x000c

/* Define action or option for cmd_802_11_ps_mode */
#define HostCmd_TYPE_CAM                        0x0000
#define HostCmd_TYPE_MAX_PSP                    0x0001
#define HostCmd_TYPE_FAST_PSP                   0x0002

/* Define action or option for cmd_bt_access */
enum cmd_bt_access_OPTS {
	/* The bt commands start at 5 instead of 1 because the old dft commands
	 * are mapped to 1-4.  These old commands are no longer maintained and
	 * should not be called. 
	 */
	HostCmd_ACT_BT_ACCESS_ADD = 5,
	HostCmd_ACT_BT_ACCESS_DEL,
	HostCmd_ACT_BT_ACCESS_LIST,
	HostCmd_ACT_BT_ACCESS_RESET
};

/* Define action or option for cmd_fwt_access */
enum cmd_fwt_access_OPTS {
	HostCmd_ACT_FWT_ACCESS_ADD = 1,
	HostCmd_ACT_FWT_ACCESS_DEL,
	HostCmd_ACT_FWT_ACCESS_LOOKUP,
	HostCmd_ACT_FWT_ACCESS_LIST,
	HostCmd_ACT_FWT_ACCESS_LIST_ROUTE,
	HostCmd_ACT_FWT_ACCESS_LIST_NEIGHBOR,
	HostCmd_ACT_FWT_ACCESS_RESET,
	HostCmd_ACT_FWT_ACCESS_CLEANUP,
	HostCmd_ACT_FWT_ACCESS_TIME,
};

/* Define action or option for cmd_mesh_access */
enum cmd_mesh_access_OPTS {
	HostCmd_ACT_MESH_GET_TTL = 1,
	HostCmd_ACT_MESH_SET_TTL,
	HostCmd_ACT_MESH_GET_STATS,
	HostCmd_ACT_MESH_GET_MPP,
	HostCmd_ACT_MESH_SET_MPP,
};

/** Card Event definition */
#define MACREG_INT_CODE_TX_PPA_FREE             0x00000000
#define MACREG_INT_CODE_TX_DMA_DONE             0x00000001
#define MACREG_INT_CODE_LINK_LOSE_W_SCAN        0x00000002
#define MACREG_INT_CODE_LINK_LOSE_NO_SCAN       0x00000003
#define MACREG_INT_CODE_LINK_SENSED             0x00000004
#define MACREG_INT_CODE_CMD_FINISHED            0x00000005
#define MACREG_INT_CODE_MIB_CHANGED             0x00000006
#define MACREG_INT_CODE_INIT_DONE               0x00000007
#define MACREG_INT_CODE_DEAUTHENTICATED         0x00000008
#define MACREG_INT_CODE_DISASSOCIATED           0x00000009
#define MACREG_INT_CODE_PS_AWAKE                0x0000000a
#define MACREG_INT_CODE_PS_SLEEP                0x0000000b
#define MACREG_INT_CODE_MIC_ERR_MULTICAST       0x0000000d
#define MACREG_INT_CODE_MIC_ERR_UNICAST         0x0000000e
#define MACREG_INT_CODE_WM_AWAKE                0x0000000f
#define MACREG_INT_CODE_ADHOC_BCN_LOST          0x00000011
#define MACREG_INT_CODE_RSSI_LOW		0x00000019
#define MACREG_INT_CODE_SNR_LOW			0x0000001a
#define MACREG_INT_CODE_MAX_FAIL		0x0000001b
#define MACREG_INT_CODE_RSSI_HIGH		0x0000001c
#define MACREG_INT_CODE_SNR_HIGH		0x0000001d

#endif				/* _HOST_H_ */
