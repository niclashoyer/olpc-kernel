/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil -*- */
/* vi: set expandtab shiftwidth=4 tabstop=4 textwidth=78: */

/** @file wlan_scan.c
  *
  * @brief Functions implementing wlan scan IOCTL and firmware command APIs
  *
  * IOCTL handlers as well as command preperation and response routines
  *  for sending scan commands to the firmware.
  *
  * @sa wlan_scan.h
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
Change Log:
    01/11/06: Initial revision. New scan code, relocate related functions
    01/19/06: Update specific scan routines to discard old results for adhoc
    01/31/06: Add support for selectively enabling the FW Scan channel filter

************************************************************/

#include    "include.h"


/********************************************************
    Local Constants
********************************************************/

//! Approximate amount of data needed to pass a scan result back to iwlist
#define MAX_SCAN_CELL_SIZE  (IW_EV_ADDR_LEN             \
                             + MRVDRV_MAX_SSID_LENGTH   \
                             + IW_EV_UINT_LEN           \
                             + IW_EV_FREQ_LEN           \
                             + IW_EV_QUAL_LEN           \
                             + MRVDRV_MAX_SSID_LENGTH   \
                             + IW_EV_PARAM_LEN          \
                             + 40) /* 40 for WPAIE */

//! Memory needed to store a max sized Channel List TLV for a firmware scan
#define CHAN_TLV_MAX_SIZE  (sizeof(MrvlIEtypesHeader_t)         \
                            + (MRVDRV_MAX_CHANNELS_PER_SCAN     \
                               * sizeof(ChanScanParamSet_t)))

//! Memory needed to store a max number/size SSID TLV for a firmware scan
#define SSID_TLV_MAX_SIZE  (1 * sizeof(MrvlIEtypes_SsIdParamSet_t))

//! Maximum memory needed for a wlan_scan_cmd_config with all TLVs at max
#define MAX_SCAN_CFG_ALLOC (sizeof(wlan_scan_cmd_config)        \
                            + sizeof(MrvlIEtypes_NumProbes_t)   \
                            + CHAN_TLV_MAX_SIZE                 \
                            + SSID_TLV_MAX_SIZE)

//! The maximum number of channels the firmware can scan per command
#define MRVDRV_MAX_CHANNELS_PER_SCAN   14

/**
 * @brief Number of channels to scan per firmware scan command issuance.
 *
 *  Number restricted to prevent hitting the limit on the amount of scan data
 *  returned in a single firmware scan command.
 */
#define MRVDRV_CHANNELS_PER_SCAN_CMD   4

//! Scan time specified in the channel TLV for each channel for passive scans
#define MRVDRV_PASSIVE_SCAN_CHAN_TIME  100

//! Scan time specified in the channel TLV for each channel for active scans
#define MRVDRV_ACTIVE_SCAN_CHAN_TIME   100


//! Macro to enable/disable SSID checking before storing a scan table
#ifdef DISCARD_BAD_SSID
#define CHECK_SSID_IS_VALID(x) ssid_valid(&bssidEntry.Ssid)
#else
#define CHECK_SSID_IS_VALID(x) TRUE
#endif


/********************************************************
    Local Variables and Types
********************************************************/

/**
 * @brief Interally used to send a configured scan cmd between driver routines
 */
typedef union {
    wlan_scan_cmd_config config;  //!< Scan configuration (variable length)
    u8 configAllocBuf[MAX_SCAN_CFG_ALLOC]; //!< Max allocated block
} wlan_scan_cmd_config_tlv;



/**
 *  @brief Check if a scanned network compatible with the driver settings
 *
 *   WEP     WPA     WPA2    ad-hoc  encrypt                      Network
 * enabled enabled  enabled   AES     mode   Privacy  WPA  WPA2  Compatible
 *    0       0        0       0      NONE      0      0    0   yes No security
 *    1       0        0       0      NONE      1      0    0   yes Static WEP
 *    0       1        0       0       x        1x     1    x   yes WPA
 *    0       0        1       0       x        1x     x    1   yes WPA2
 *    0       0        0       1      NONE      1      0    0   yes Ad-hoc AES
 *    0       0        0       0     !=NONE     1      0    0   yes Dynamic WEP
 *
 *
 *  @param Adapter A pointer to wlan_adapter
 *  @param index   Index in ScanTable to check against current driver settings
 *  @param mode    Network mode: Infrastructure or IBSS
 *
 *  @return        Index in ScanTable, or error code if negative
 */
static int IsNetworkCompatible(wlan_adapter* Adapter, int index, int mode)
{
    ENTER();

    if (Adapter->ScanTable[index].InfrastructureMode == mode) {
        if (Adapter->SecInfo.WEPStatus == Wlan802_11WEPDisabled
            && !Adapter->SecInfo.WPAEnabled
            && !Adapter->SecInfo.WPA2Enabled
            && Adapter->ScanTable[index].wpa_supplicant.Wpa_ie[0] != WPA_IE
            && Adapter->ScanTable[index].wpa2_supplicant.Wpa_ie[0] != WPA2_IE
            && Adapter->SecInfo.EncryptionMode == CIPHER_NONE
            && !Adapter->ScanTable[index].Privacy
            ) {
            /* no security */
            LEAVE();
            return index;
        }
        else if (Adapter->SecInfo.WEPStatus == Wlan802_11WEPEnabled
                 && !Adapter->SecInfo.WPAEnabled
                 && !Adapter->SecInfo.WPA2Enabled
                 && Adapter->ScanTable[index].Privacy
            ) {
            /* static WEP enabled */
            LEAVE();
            return index;
        }
        else if (Adapter->SecInfo.WEPStatus == Wlan802_11WEPDisabled
                 && Adapter->SecInfo.WPAEnabled
                 && !Adapter->SecInfo.WPA2Enabled
                 && (Adapter->ScanTable[index].wpa_supplicant.Wpa_ie[0]
                     == WPA_IE)
                 /* Privacy bit may NOT be set in some APs like LinkSys WRT54G
                    && Adapter->ScanTable[index].Privacy */
            ) {
            /* WPA enabled */
            PRINTM(INFO, "IsNetworkCompatible() WPA: index=%d wpa_ie=%#x "
                   "wpa2_ie=%#x WEP=%s WPA=%s WPA2=%s EncMode=%#x "
                   "privacy=%#x\n",
                   index,
                   Adapter->ScanTable[index].wpa_supplicant.Wpa_ie[0],
                   Adapter->ScanTable[index].wpa2_supplicant.Wpa_ie[0],
                   (Adapter->SecInfo.WEPStatus==Wlan802_11WEPEnabled)?"e":"d",
                   (Adapter->SecInfo.WPAEnabled)?"e":"d",
                   (Adapter->SecInfo.WPA2Enabled)?"e":"d",
                   Adapter->SecInfo.EncryptionMode,
                   Adapter->ScanTable[index].Privacy);
            LEAVE();
            return index;
        }
        else if (Adapter->SecInfo.WEPStatus == Wlan802_11WEPDisabled
                 && !Adapter->SecInfo.WPAEnabled
                 && Adapter->SecInfo.WPA2Enabled
                 && (Adapter->ScanTable[index].wpa2_supplicant.Wpa_ie[0]
                     == WPA2_IE)
                 /* Privacy bit may NOT be set in some APs like LinkSys WRT54G
                    && Adapter->ScanTable[index].Privacy */
            ) {
            /* WPA2 enabled */
            PRINTM(INFO, "IsNetworkCompatible() WPA2: index=%d wpa_ie=%#x "
                   "wpa2_ie=%#x WEP=%s WPA=%s WPA2=%s EncMode=%#x "
                   "privacy=%#x\n",
                   index,
                   Adapter->ScanTable[index].wpa_supplicant.Wpa_ie[0],
                   Adapter->ScanTable[index].wpa2_supplicant.Wpa_ie[0],
                   (Adapter->SecInfo.WEPStatus==Wlan802_11WEPEnabled)?"e":"d",
                   (Adapter->SecInfo.WPAEnabled)?"e":"d",
                   (Adapter->SecInfo.WPA2Enabled)?"e":"d",
                   Adapter->SecInfo.EncryptionMode,
                   Adapter->ScanTable[index].Privacy);
            LEAVE();
            return index;
        }
        else if (Adapter->SecInfo.WEPStatus == Wlan802_11WEPDisabled
                 && !Adapter->SecInfo.WPAEnabled
                 && !Adapter->SecInfo.WPA2Enabled
                 && (Adapter->ScanTable[index].wpa_supplicant.Wpa_ie[0]
                     != WPA_IE)
                 && (Adapter->ScanTable[index].wpa2_supplicant.Wpa_ie[0]
                     != WPA2_IE)
                 && Adapter->SecInfo.EncryptionMode != CIPHER_NONE
                 && Adapter->ScanTable[index].Privacy
            ) {
            /* dynamic WEP enabled */
            PRINTM(INFO, "IsNetworkCompatible() dynamic WEP: index=%d "
                   "wpa_ie=%#x wpa2_ie=%#x EncMode=%#x privacy=%#x\n",
                   index,
                   Adapter->ScanTable[index].wpa_supplicant.Wpa_ie[0],
                   Adapter->ScanTable[index].wpa2_supplicant.Wpa_ie[0],
                   Adapter->SecInfo.EncryptionMode,
                   Adapter->ScanTable[index].Privacy);
            LEAVE();
            return index;
        }

        /* security doesn't match */
        PRINTM(INFO, "IsNetworkCompatible() FAILED: index=%d wpa_ie=%#x "
               "wpa2_ie=%#x WEP=%s WPA=%s WPA2=%s EncMode=%#x privacy=%#x\n",
               index,
               Adapter->ScanTable[index].wpa_supplicant.Wpa_ie[0],
               Adapter->ScanTable[index].wpa2_supplicant.Wpa_ie[0],
               (Adapter->SecInfo.WEPStatus==Wlan802_11WEPEnabled)?"e":"d",
               (Adapter->SecInfo.WPAEnabled)?"e":"d",
               (Adapter->SecInfo.WPA2Enabled)?"e":"d",
               Adapter->SecInfo.EncryptionMode,
               Adapter->ScanTable[index].Privacy);
        LEAVE();
        return -ECONNREFUSED;
    }

    /* mode doesn't match */
    LEAVE();
    return -ENETUNREACH;
}

/**
 *  @brief This function validates a SSID as being able to be printed
 *
 *  @param pSsid   SSID structure to validate
 *
 *  @return        TRUE or FALSE
 */
static u8 ssid_valid(struct WLAN_802_11_SSID* pSsid)
{
    int ssidIdx;

    for (ssidIdx = 0; ssidIdx < pSsid->SsidLength; ssidIdx++){
        if (!isprint(pSsid->Ssid[ssidIdx])) {
            return FALSE;
        }
    }

    return TRUE;
}


/**
 *  @brief Post process the scan table after a new scan command has completed
 *
 *  Inspect each entry of the scan table and try to find an entry that
 *    matches our current associated/joined network from the scan.  If
 *    one is found, update the stored copy of the BssDescriptor for our
 *    current network.
 *
 *  Debug dump the current scan table contents if compiled accordingly.
 *
 *  @param priv   A pointer to wlan_private structure
 *
 *  @return       void
 */
static void wlan_scan_process_results(wlan_private* priv)
{
    wlan_adapter* Adapter = priv->adapter;
    int           foundCurrent;
    int           i;

    foundCurrent = FALSE;

    if (Adapter->MediaConnectStatus == WlanMediaStateConnected) {
        /* try to find the current BSSID in the new scan list */
        for (i = 0; i < Adapter->NumInScanTable; i++) {
            if (!SSIDcmp(&Adapter->ScanTable[i].Ssid,
                         &Adapter->CurBssParams.ssid) &&
                !memcmp(Adapter->CurBssParams.bssid,
                        Adapter->ScanTable[i].MacAddress,
                        MRVDRV_ETH_ADDR_LEN)) {
                foundCurrent = TRUE;
            }
        }

        if (foundCurrent) {
            /* Make a copy of current BSSID descriptor */
            memcpy(&Adapter->CurBssParams.BSSDescriptor,
                   &Adapter->ScanTable[i],
                   sizeof(Adapter->CurBssParams.BSSDescriptor));
        }
    }

    for (i = 0; i < Adapter->NumInScanTable; i++) {
        PRINTM(INFO, "Scan:(%02d) %02x:%02x:%02x:%02x:%02x:%02x, "
               "RSSI[%03d], SSID[%s]\n",
               i,
               Adapter->ScanTable[i].MacAddress[0],
               Adapter->ScanTable[i].MacAddress[1],
               Adapter->ScanTable[i].MacAddress[2],
               Adapter->ScanTable[i].MacAddress[3],
               Adapter->ScanTable[i].MacAddress[4],
               Adapter->ScanTable[i].MacAddress[5],
               (s32)Adapter->ScanTable[i].Rssi,
               Adapter->ScanTable[i].Ssid.Ssid);
    }
}

/**
 *  @brief Create a channel list for the driver to scan based on region info
 *
 *  Use the driver region/band information to construct a comprehensive list
 *    of channels to scan.  This routine is used for any scan that is not
 *    provided a specific channel list to scan.
 *
 *  @param priv          A pointer to wlan_private structure
 *  @param scanChanList  Output parameter: Resulting channel list to scan
 *  @param filteredScan  Flag indicating whether or not a BSSID or SSID filter
 *                       is being sent in the command to firmware.  Used to 
 *                       increase the number of channels sent in a scan
 *                       command and to disable the firmware channel scan
 *                       filter.
 *
 *  @return              void
 */
static void wlan_scan_create_channel_list(wlan_private* priv,
                                          ChanScanParamSet_t* scanChanList,
                                          u8 filteredScan)
{

    wlan_adapter*       Adapter = priv->adapter;
    REGION_CHANNEL*     scanRegion;
    CHANNEL_FREQ_POWER* cfp;
    int                 rgnIdx;
    int                 chanIdx;
    int                 nextChan;
    u8                  scanType;

    chanIdx = 0;

    /* Set the default scan type to the user specified type, will later
     *   be changed to passive on a per channel basis if restricted by
     *   regulatory requirements (11d or 11h)
     */
    scanType = Adapter->ScanType;

    for (rgnIdx = 0; rgnIdx < NELEMENTS(Adapter->region_channel); rgnIdx++) {
        if (wlan_get_state_11d(priv) == ENABLE_11D &&
            Adapter->MediaConnectStatus != WlanMediaStateConnected) {
            /* Scan all the supported chan for the first scan */
            if (!Adapter->universal_channel[rgnIdx].Valid)
                continue;
            scanRegion = &Adapter->universal_channel[rgnIdx];

            /* clear the parsed_region_chan for the first scan */
            memset(&Adapter->parsed_region_chan, 0x00,
                   sizeof(Adapter->parsed_region_chan));
        }
        else
        {
            if (!Adapter->region_channel[rgnIdx].Valid)
                continue;
            scanRegion = &Adapter->region_channel[rgnIdx];
        }

        for (nextChan = 0;
             nextChan < scanRegion->NrCFP;
             nextChan++, chanIdx++) {

            cfp = scanRegion->CFP + nextChan;

            if (wlan_get_state_11d(priv) == ENABLE_11D) {
                scanType = wlan_get_scan_type_11d(
                    cfp->Channel, &Adapter->parsed_region_chan);
            }

            switch (scanRegion->Band) {
            case BAND_B:
            case BAND_G:
            default:
                scanChanList[chanIdx].RadioType = HostCmd_SCAN_RADIO_TYPE_BG;
                break;
            }

            if (scanType == HostCmd_SCAN_TYPE_PASSIVE) {
                scanChanList[chanIdx].MaxScanTime =
                    wlan_cpu_to_le16(MRVDRV_PASSIVE_SCAN_CHAN_TIME);
                scanChanList[chanIdx].ChanScanMode.PassiveScan = TRUE;
            } else {
                scanChanList[chanIdx].MaxScanTime =
                    wlan_cpu_to_le16(MRVDRV_ACTIVE_SCAN_CHAN_TIME);
                scanChanList[chanIdx].ChanScanMode.PassiveScan = FALSE;
            }

            scanChanList[chanIdx].ChanNumber = cfp->Channel;

            if (filteredScan)
            {
                scanChanList[chanIdx].ChanScanMode.DisableChanFilt = TRUE;
            }
        }
    }
}


/**
 *  @brief Construct a wlan_scan_cmd_config structure to use in issue scan cmds
 *
 *  Application layer or other functions can invoke wlan_scan_networks
 *    with a scan configuration supplied in a wlan_ioctl_user_scan_cfg struct.
 *    This structure is used as the basis of one or many wlan_scan_cmd_config
 *    commands that are sent to the command processing module and sent to
 *    firmware.
 *
 *  Create a wlan_scan_cmd_config based on the following user supplied
 *    parameters (if present):
 *             - SSID filter
 *             - BSSID filter
 *             - Number of Probes to be sent
 *             - Channel list
 *
 *  If the SSID or BSSID filter is not present, disable/clear the filter.
 *  If the number of probes is not set, use the adapter default setting
 *  Qualify the channel
 *
 *  @param priv             A pointer to wlan_private structure
 *  @param pUserScanIn      NULL or pointer to scan configuration parameters
 *  @param pScanCfgOut      Output parameter: Resulting scan configuration
 *  @param ppChanTlvOut     Output parameter: Pointer to the start of the
 *                          channel TLV portion of the output scan config
 *  @param pScanChanList    Output parameter: Pointer to the resulting channel
 *                          list to scan
 *  @param pMaxChanPerScan  Output parameter: Number of channels to scan for
 *                          each issuance of the firmware scan command
 *  @param pFilteredScan    Output parameter: Flag indicating whether or not
 *                          a BSSID or SSID filter is being sent in the
 *                          command to firmware.  Used to increase the number
 *                          of channels sent in a scan command and to 
 *                          disable the firmware channel scan filter.
 *  @param pScanCurrentOnly Output parameter: Flag indicating whether or not
 *                          we are only scanning our current active channel
 *
 *  @return                 void
 */
static
void wlan_scan_setup_scan_config(wlan_private* priv,
                                 const wlan_ioctl_user_scan_cfg* pUserScanIn,
                                 wlan_scan_cmd_config* pScanCfgOut,
                                 MrvlIEtypes_ChanListParamSet_t** ppChanTlvOut,
                                 ChanScanParamSet_t* pScanChanList,
                                 int* pMaxChanPerScan,
                                 u8* pFilteredScan,
                                 u8* pScanCurrentOnly)
{
    wlan_adapter*               Adapter           = priv->adapter;
    const u8                    zeroMac[ETH_ALEN] = {0, 0, 0, 0, 0, 0};
    MrvlIEtypes_NumProbes_t*    pNumProbesTlv;
    MrvlIEtypes_SsIdParamSet_t* pSsidTlv;
    u8*                         pTlvPos;
    u16                         numProbes;
    u16                         ssidLen;
    int                         chanIdx;
    int                         scanType;
    int                         scanDur;
    int                         channel;
    int                         radioType;

    /* The tlvBufferLen is calculated for each scan command.  The TLVs added
     *   in this routine will be preserved since the routine that sends
     *   the command will append channelTLVs at *ppChanTlvOut.  The difference
     *   between the *ppChanTlvOut and the tlvBuffer start will be used
     *   to calculate the size of anything we add in this routine.
     */
    pScanCfgOut->tlvBufferLen = 0;

    /* Running tlv pointer.  Assigned to ppChanTlvOut at end of function
     *  so later routines know where channels can be added to the command buf
     */
    pTlvPos = pScanCfgOut->tlvBuffer;

    /*
     * Set the initial scan paramters for progressive scanning.  If a specific
     *   BSSID or SSID is used, the number of channels in the scan command
     *   will be increased to the absolute maximum
     */
    *pMaxChanPerScan = MRVDRV_CHANNELS_PER_SCAN_CMD;

    /* Initialize the scan as un-filtered by firmware, set to TRUE below if
     *   a SSID or BSSID filter is sent in the command
     */
    *pFilteredScan = FALSE;

    /* Initialize the scan as not being only on the current channel.  If
     *   the channel list is customized, only contains one channel, and
     *   is the active channel, this is set true and data flow is not halted.
     */
    *pScanCurrentOnly = FALSE;
    
    if (pUserScanIn) {

        /* Set the bss type scan filter, use Adapter setting if unset */
        pScanCfgOut->bssType = (pUserScanIn->bssType ? pUserScanIn->bssType :
                                Adapter->ScanMode);

        /* Set the number of probes to send, use Adapter setting if unset */
        numProbes = (pUserScanIn->numProbes ? pUserScanIn->numProbes :
                     Adapter->ScanProbes);

        /*
         * Set the BSSID filter to the incoming configuration,
         *   if non-zero.  If not set, it will remain disabled (all zeros).
         */
        memcpy(pScanCfgOut->specificBSSID,
               pUserScanIn->specificBSSID,
               sizeof(pScanCfgOut->specificBSSID));

        ssidLen = strlen(pUserScanIn->specificSSID);

        if (ssidLen) {
            pSsidTlv = (MrvlIEtypes_SsIdParamSet_t*)pScanCfgOut->tlvBuffer;
            pSsidTlv->Header.Type = wlan_cpu_to_le16(TLV_TYPE_SSID);
            pSsidTlv->Header.Len = wlan_cpu_to_le16(ssidLen);
            memcpy(pSsidTlv->SsId, pUserScanIn->specificSSID, ssidLen);
            pTlvPos += sizeof(pSsidTlv->Header) + ssidLen;
        }

        /*
         *  The default number of channels sent in the command is low to
         *    ensure the response buffer from the firmware does not truncate
         *    scan results.  That is not an issue with an SSID or BSSID
         *    filter applied to the scan results in the firmware.
         */
        if (ssidLen || (memcmp(pScanCfgOut->specificBSSID,
                               &zeroMac, sizeof(zeroMac)) != 0)) {
            *pMaxChanPerScan = MRVDRV_MAX_CHANNELS_PER_SCAN;
            *pFilteredScan = TRUE;
        }
    } else {
        pScanCfgOut->bssType = Adapter->ScanMode;
        numProbes = Adapter->ScanProbes;
    }

    /* If the input config or adapter has the number of Probes set, add tlv */
    if (numProbes) {
        pNumProbesTlv = (MrvlIEtypes_NumProbes_t*)pTlvPos;
        pNumProbesTlv->Header.Type = wlan_cpu_to_le16(TLV_TYPE_NUMPROBES);
        pNumProbesTlv->Header.Len = sizeof(pNumProbesTlv->NumProbes);
        pNumProbesTlv->NumProbes = wlan_cpu_to_le16(numProbes);

        pTlvPos += sizeof(pNumProbesTlv->Header) + pNumProbesTlv->Header.Len;

        pNumProbesTlv->Header.Len = wlan_cpu_to_le16(pNumProbesTlv
                                                     ->Header.Len);
    }

    /*
     * Set the output for the channel TLV to the address in the tlv buffer
     *   past any TLVs that were added in this fuction (SSID, numProbes).
     *   Channel TLVs will be added past this for each scan command, preserving
     *   the TLVs that were previously added.
     */
    *ppChanTlvOut = (MrvlIEtypes_ChanListParamSet_t*)pTlvPos;

    if (pUserScanIn && pUserScanIn->chanList[0].chanNumber) {

        PRINTM(INFO, "Scan: Using supplied channel list\n");

        for (chanIdx = 0;
             chanIdx < WLAN_IOCTL_USER_SCAN_CHAN_MAX
                 && pUserScanIn->chanList[chanIdx].chanNumber; chanIdx++) {

            channel = pUserScanIn->chanList[chanIdx].chanNumber;
            (pScanChanList + chanIdx)->ChanNumber = channel;

            radioType = pUserScanIn->chanList[chanIdx].radioType;
            (pScanChanList + chanIdx)->RadioType = radioType;

            scanType = pUserScanIn->chanList[chanIdx].scanType;

            if (scanType == HostCmd_SCAN_TYPE_PASSIVE) {
                (pScanChanList + chanIdx)->ChanScanMode.PassiveScan = TRUE;
            } else {
                (pScanChanList + chanIdx)->ChanScanMode.PassiveScan = FALSE;
            }

            if (pUserScanIn->chanList[chanIdx].scanTime) {
                scanDur = pUserScanIn->chanList[chanIdx].scanTime;
            } else {
                if (scanType == HostCmd_SCAN_TYPE_PASSIVE) {
                    scanDur = MRVDRV_PASSIVE_SCAN_CHAN_TIME;
                } else {
                    scanDur = MRVDRV_ACTIVE_SCAN_CHAN_TIME;
                }
            }

            (pScanChanList + chanIdx)->MinScanTime = wlan_cpu_to_le16(scanDur);
            (pScanChanList + chanIdx)->MaxScanTime = wlan_cpu_to_le16(scanDur);
        }

        /* Check if we are only scanning the current channel */
        if ((chanIdx == 1) && (pUserScanIn->chanList[0].chanNumber 
                               == priv->adapter->CurBssParams.channel)) {
            *pScanCurrentOnly = TRUE;
            PRINTM(INFO, "Scan: Scanning current channel only");
        }

    } else {
        PRINTM(INFO, "Scan: Creating full region channel list\n");
        wlan_scan_create_channel_list(priv, pScanChanList, *pFilteredScan);
    }
}


/**
 *  @brief Construct and send multiple scan config commands to the firmware
 *
 *  Previous routines have created a wlan_scan_cmd_config with any requested
 *   TLVs.  This function splits the channel TLV into maxChanPerScan lists
 *   and sends the portion of the channel TLV along with the other TLVs
 *   to the wlan_cmd routines for execution in the firmware.
 *
 *  @param priv            A pointer to wlan_private structure
 *  @param maxChanPerScan  Maximum number channels to be included in each
 *                         scan command sent to firmware
 *  @param filteredScan    Flag indicating whether or not a BSSID or SSID
 *                         filter is being used for the firmware command
 *                         scan command sent to firmware
 *  @param pScanCfgOut     Scan configuration used for this scan.
 *  @param pChanTlvOut     Pointer in the pScanCfgOut where the channel TLV
 *                         should start.  This is past any other TLVs that
 *                         must be sent down in each firmware command.
 *  @param pScanChanList   List of channels to scan in maxChanPerScan segments
 *
 *  @return                WLAN_STATUS_SUCCESS or error return otherwise
 */
static int wlan_scan_channel_list(wlan_private* priv,
                                  int maxChanPerScan,
                                  u8 filteredScan,
                                  wlan_scan_cmd_config* pScanCfgOut,
                                  MrvlIEtypes_ChanListParamSet_t* pChanTlvOut,
                                  ChanScanParamSet_t* pScanChanList)
{
    ChanScanParamSet_t* pTmpChan;
    ChanScanParamSet_t* pStartChan;
    u8                  scanBand;
    int                 doneEarly;
    int                 tlvIdx;
    int                 ret;

    ENTER();

    if (pScanCfgOut == 0 || pChanTlvOut == 0 || pScanChanList == 0) {
        PRINTM(INFO, "Scan: Null detect: %p, %p, %p\n",
               pScanCfgOut, pChanTlvOut, pScanChanList);
        return WLAN_STATUS_FAILURE;
    }

    ret = WLAN_STATUS_SUCCESS;

    pChanTlvOut->Header.Type = wlan_cpu_to_le16(TLV_TYPE_CHANLIST);

    /* Set the temp channel struct pointer to the start of the desired list */
    pTmpChan = pScanChanList;

    /* Loop through the desired channel list, sending a new firmware scan
     *   commands for each maxChanPerScan channels (or for 1,6,11 individually
     *   if configured accordingly)
     */
    while (pTmpChan->ChanNumber) {

        tlvIdx = 0;
        pChanTlvOut->Header.Len  = 0;
        scanBand = pTmpChan->RadioType;
        pStartChan = pTmpChan;
        doneEarly = FALSE;

        /* Construct the Channel TLV for the scan command.  Continue to
         *  insert channel TLVs until:
         *    - the tlvIdx hits the maximum configured per scan command
         *    - the next channel to insert is 0 (end of desired channel list)
         *    - doneEarly is set (controlling individual scanning of 1,6,11)
         */
        while (tlvIdx < maxChanPerScan && pTmpChan->ChanNumber && !doneEarly) {

            PRINTM(INFO, "Scan: Chan(%3d), Radio(%d), Mode(%d,%d), Dur(%d)\n",
                   pTmpChan->ChanNumber,
                   pTmpChan->RadioType,
                   pTmpChan->ChanScanMode.PassiveScan,
                   pTmpChan->ChanScanMode.DisableChanFilt,
                   pTmpChan->MaxScanTime);

            /* Copy the current channel TLV to the command being prepared */
            memcpy(pChanTlvOut->ChanScanParam + tlvIdx,
                   pTmpChan,
                   sizeof(pChanTlvOut->ChanScanParam));

            /* Increment the TLV header length by the size appended */
            pChanTlvOut->Header.Len += sizeof(pChanTlvOut->ChanScanParam);

            /*
             *  The tlv buffer length is set to the number of bytes of the
             *    between the channel tlv pointer and the start of the
             *    tlv buffer.  This compensates for any TLVs that were appended
             *    before the channel list.
             */
            pScanCfgOut->tlvBufferLen = ((u8*)pChanTlvOut
                                         - pScanCfgOut->tlvBuffer);

            /*  Add the size of the channel tlv header and the data length */
            pScanCfgOut->tlvBufferLen += (sizeof(pChanTlvOut->Header)
                                          + pChanTlvOut->Header.Len);

            /* Increment the index to the channel tlv we are constructing */
            tlvIdx++;

            doneEarly = FALSE;

            /* Stop the loop if the *current* channel is in the 1,6,11 set
             *   and we are not filtering on a BSSID or SSID.
             */
            if (!filteredScan && (pTmpChan->ChanNumber == 1
                                  || pTmpChan->ChanNumber == 6
                                  || pTmpChan->ChanNumber == 11)) {
                doneEarly = TRUE;
            }

            /* Increment the tmp pointer to the next channel to be scanned */
            pTmpChan++;

            /* Stop the loop if the *next* channel is in the 1,6,11 set.
             *  This will cause it to be the only channel scanned on the next
             *  interation
             */
            if (!filteredScan && (pTmpChan->ChanNumber == 1
                                  || pTmpChan->ChanNumber == 6
                                  || pTmpChan->ChanNumber == 11)) {
                doneEarly = TRUE;
            }
        }


        /* Send the scan command to the firmware with the specified cfg */
        ret = PrepareAndSendCommand(priv, HostCmd_CMD_802_11_SCAN, 0,
                                    HostCmd_OPTION_WAITFORRSP, 0,
                                    pScanCfgOut);
    }

    LEAVE();

    if (ret) {
        return WLAN_STATUS_FAILURE;
    }

    return WLAN_STATUS_SUCCESS;
}


/**
 *  @brief Internal function used to start a scan based on an input config
 *
 *  Use the input user scan configuration information when provided in
 *    order to send the appropriate scan commands to firmware to populate or
 *    update the internal driver scan table
 *
 *  @param priv          A pointer to wlan_private structure
 *  @param pUserScanIn   Pointer to the input configuration for the requested
 *                       scan.
 *
 *  @return              WLAN_STATUS_SUCCESS or < 0 if error
 */
static int wlan_scan_networks(wlan_private* priv,
                              const wlan_ioctl_user_scan_cfg* pUserScanIn)
{
    wlan_adapter*                   Adapter = priv->adapter;
    MrvlIEtypes_ChanListParamSet_t* pChanTlvOut;

    ChanScanParamSet_t             scanChanList[WLAN_IOCTL_USER_SCAN_CHAN_MAX];
    wlan_scan_cmd_config_tlv       scanCfgOut;
    u8                             keepPreviousScan;
    u8                             filteredScan;
    u8                             scanCurrentChanOnly;
    int                            maxChanPerScan;
    int                            ret;

    ENTER();

    memset(scanChanList, 0x00, sizeof(scanChanList));
    memset(&scanCfgOut, 0x00, sizeof(scanCfgOut));

    keepPreviousScan = FALSE;

    wlan_scan_setup_scan_config(priv,
                                pUserScanIn,
                                &scanCfgOut.config,
                                &pChanTlvOut,
                                scanChanList,
                                &maxChanPerScan,
                                &filteredScan,
                                &scanCurrentChanOnly);

    if (pUserScanIn) {
        keepPreviousScan = pUserScanIn->keepPreviousScan;
    }

    if (keepPreviousScan == FALSE) {
        memset(Adapter->ScanTable, 0x00,
               sizeof(BSSDescriptor_t) * MRVDRV_MAX_BSSID_LIST);
        Adapter->NumInScanTable = 0;
    }

    /* Keep the data path active if we are only scanning our current channel */
    if (!scanCurrentChanOnly) {
        netif_stop_queue(priv->wlan_dev.netdev);
        netif_carrier_off(priv->wlan_dev.netdev);
    }


    ret = wlan_scan_channel_list(priv,
                                 maxChanPerScan,
                                 filteredScan,
                                 &scanCfgOut.config,
                                 pChanTlvOut,
                                 scanChanList);

    /*  Process the resulting scan table:
     *    - Remove any bad ssids
     *    - Update our current BSS information from scan data
     */
    wlan_scan_process_results(priv);

    if (priv->adapter->MediaConnectStatus == WlanMediaStateConnected) {
        netif_carrier_on(priv->wlan_dev.netdev);
        netif_wake_queue(priv->wlan_dev.netdev);
    }

    LEAVE();
    return ret;
}


/**
 *  @brief Create a brief scan resp to relay basic BSS info to the app layer
 *
 *  When the beacon/probe response has not been buffered, use the fixed field
 *    information available to provide a minimum response for the application
 *    ioctl retrieval routines.
 *
 *  @param ppBuffer  Output parameter: Buffer used to create basic scan rsp
 *  @param pBssDesc  Pointer to a BSS entry in the scan table to create
 *                   scan response from for delivery to the application layer
 *
 *  @return          void
 */
static void wlan_scan_create_brief_scan_table(u8** ppBuffer,
                                              BSSDescriptor_t* pBssDesc)
{
    u8* pTmpBuf = *ppBuffer;
    u8  tmpSSIDHdr[2];

    if (copy_to_user(pTmpBuf, pBssDesc->TimeStamp, sizeof(pBssDesc->TimeStamp))) {
        PRINTM(INFO, "Copy to user failed\n");
        return;
    }
    pTmpBuf += sizeof(pBssDesc->TimeStamp);

    if (copy_to_user(pTmpBuf, &pBssDesc->BeaconPeriod,
                 sizeof(pBssDesc->BeaconPeriod))) {
        PRINTM(INFO, "Copy to user failed\n");
        return;
    }
    pTmpBuf += sizeof(pBssDesc->BeaconPeriod);

    if (copy_to_user(pTmpBuf, &pBssDesc->Cap, sizeof(pBssDesc->Cap))) {
        PRINTM(INFO, "Copy to user failed\n");
        return;
    }
    pTmpBuf += sizeof(pBssDesc->Cap);

    tmpSSIDHdr[0] = 0;  /* Element ID for SSID is zero */
    tmpSSIDHdr[1] = pBssDesc->Ssid.SsidLength;
    if (copy_to_user(pTmpBuf, tmpSSIDHdr, sizeof(tmpSSIDHdr))) {
        PRINTM(INFO, "Copy to user failed\n");
        return;
    }
    pTmpBuf += sizeof(tmpSSIDHdr);

    if (copy_to_user(pTmpBuf, pBssDesc->Ssid.Ssid, 
                           pBssDesc->Ssid.SsidLength)) {
        PRINTM(INFO, "Copy to user failed\n");
        return;
    }
    pTmpBuf += pBssDesc->Ssid.SsidLength;

    *ppBuffer = pTmpBuf;
}


/**
 *  @brief Inspect the scan response buffer for pointers to expected TLVs
 *
 *  TLVs can be included at the end of the scan response BSS information.
 *    Parse the data in the buffer for pointers to TLVs that can potentially
 *    be passed back in the response
 *
 *  @param pTlv        Pointer to the start of the TLV buffer to parse
 *  @param tlvBufSize  Size of the TLV buffer
 *  @param pTsfTlv     Output parameter: Pointer to the TSF TLV if found
 *
 *  @return            void
 */
static
void wlan_ret_802_11_scan_get_tlv_ptrs(MrvlIEtypes_Data_t* pTlv,
                                       int tlvBufSize,
                                       MrvlIEtypes_TsfTimestamp_t** pTsfTlv)
{
    MrvlIEtypes_Data_t* pCurrentTlv;
    int                 tlvBufLeft;
    u16                 tlvType;
    u16                 tlvLen;

    pCurrentTlv = pTlv;
    tlvBufLeft  = tlvBufSize;
    *pTsfTlv    = NULL;

    PRINTM(INFO, "SCAN_RESP: tlvBufSize = %d\n", tlvBufSize);
    HEXDUMP("SCAN_RESP: TLV Buf", (u8 *)pTlv, tlvBufSize);

    while (tlvBufLeft >= sizeof(MrvlIEtypesHeader_t)) {
        tlvType = wlan_le16_to_cpu(pCurrentTlv->Header.Type);
        tlvLen  = wlan_le16_to_cpu(pCurrentTlv->Header.Len);

        switch (tlvType) {
        case TLV_TYPE_TSFTIMESTAMP:
            *pTsfTlv = (MrvlIEtypes_TsfTimestamp_t*)pCurrentTlv;
            break;

        default:
            PRINTM(INFO, "SCAN_RESP: Unhandled TLV = %d\n", tlvType);
            /* Give up, this seems corrupted */
            return;
        } /* switch */

        tlvBufLeft -= (sizeof(pTlv->Header) + tlvLen);
        pCurrentTlv = (MrvlIEtypes_Data_t*)(pCurrentTlv->Data + tlvLen);
    } /* while */
}


/**
 *  @brief Interpret a BSS scan response returned from the firmware
 *
 *  Parse the various fixed fields and IEs passed back for a a BSS probe
 *   response or beacon from the scan command.  Record information as needed
 *   in the scan table BSSDescriptor_t for that entry.
 *
 *  @param pBSSIDEntry  Output parameter: Pointer to the BSS Entry
 *
 *  @return             WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int InterpretBSSDescriptionWithIE(BSSDescriptor_t* pBSSEntry,
                                         u8** pBeaconInfo,
                                         int* bytesLeft)
{
    IEEEtypes_ElementId_e       elemID;
    IEEEtypes_FhParamSet_t*     pFH;
    IEEEtypes_DsParamSet_t*     pDS;
    IEEEtypes_CfParamSet_t*     pCF;
    IEEEtypes_IbssParamSet_t*   pIbss;
    IEEEtypes_CapInfo_t*        pCap;
    struct WLAN_802_11_FIXED_IEs       fixedIE;
    u8*                         pCurrentPtr;
    u8*                         pRate;
    u8                          elemLen;
    u8                          bytesToCopy;
    u8                          rateSize;
    u16                         beaconSize;
    u8                          foundDataRateIE;
    int                         bytesLeftForCurrentBeacon;

    struct WPA_SUPPLICANT       *pwpa_supplicant;
    struct WPA_SUPPLICANT       *pwpa2_supplicant;
    struct IE_WPA*              pIe;
    const u8                    oui01[4] = { 0x00, 0x50, 0xf2, 0x01 };

    IEEEtypes_CountryInfoSet_t* pcountryinfo;

    ENTER();

    foundDataRateIE = FALSE;
    rateSize = 0;
    beaconSize = 0;

    if (*bytesLeft >= sizeof(beaconSize)) {
        /* Extract & convert beacon size from the command buffer */
        memcpy(&beaconSize, *pBeaconInfo, sizeof(beaconSize));
        beaconSize = wlan_le16_to_cpu(beaconSize);
        *bytesLeft   -= sizeof(beaconSize);
        *pBeaconInfo += sizeof(beaconSize);
    }

    if (beaconSize == 0 || beaconSize > *bytesLeft) {

        *pBeaconInfo += *bytesLeft;
        *bytesLeft = 0;

        return WLAN_STATUS_FAILURE;
    }

    /* Initialize the current working beacon pointer for this BSS iteration */
    pCurrentPtr = *pBeaconInfo;

    /* Advance the return beacon pointer past the current beacon */
    *pBeaconInfo += beaconSize;
    *bytesLeft   -= beaconSize;

    bytesLeftForCurrentBeacon = beaconSize;

    pwpa_supplicant = &pBSSEntry->wpa_supplicant;
    pwpa2_supplicant = &pBSSEntry->wpa2_supplicant;

    memcpy(pBSSEntry->MacAddress, pCurrentPtr, MRVDRV_ETH_ADDR_LEN);
    PRINTM(INFO, "InterpretIE: AP MAC Addr-%x:%x:%x:%x:%x:%x\n",
           pBSSEntry->MacAddress[0], pBSSEntry->MacAddress[1],
           pBSSEntry->MacAddress[2], pBSSEntry->MacAddress[3],
           pBSSEntry->MacAddress[4], pBSSEntry->MacAddress[5]);

    pCurrentPtr += MRVDRV_ETH_ADDR_LEN;
    bytesLeftForCurrentBeacon -= MRVDRV_ETH_ADDR_LEN;

    if (bytesLeftForCurrentBeacon < 12) {
        PRINTM(INFO, "InterpretIE: Not enough bytes left\n");
        return WLAN_STATUS_FAILURE;
    }

    /*
     * next 4 fields are RSSI, time stamp, beacon interval,
     *   and capability information
     */

    /* RSSI is 1 byte long */
    pBSSEntry->Rssi = wlan_le32_to_cpu((long) (*pCurrentPtr));
    PRINTM(INFO, "InterpretIE: RSSI=%02X\n", *pCurrentPtr );
    pCurrentPtr += 1;
    bytesLeftForCurrentBeacon -= 1;


    /* time stamp is 8 bytes long */
    memcpy(fixedIE.Timestamp, pCurrentPtr, 8);
    memcpy(pBSSEntry->TimeStamp, pCurrentPtr, 8);
    pCurrentPtr += 8;
    bytesLeftForCurrentBeacon -= 8;

    /* beacon interval is 2 bytes long */
    memcpy(&fixedIE.BeaconInterval, pCurrentPtr, 2);
    pBSSEntry->BeaconPeriod = wlan_le16_to_cpu(fixedIE.BeaconInterval);
    pCurrentPtr += 2;
    bytesLeftForCurrentBeacon -= 2;

    /* capability information is 2 bytes long */
    memcpy(&fixedIE.Capabilities, pCurrentPtr, 2);
    PRINTM(INFO, "InterpretIE: fixedIE.Capabilities=0x%X\n",
           fixedIE.Capabilities);
    fixedIE.Capabilities = wlan_le16_to_cpu(fixedIE.Capabilities);
    pCap = (IEEEtypes_CapInfo_t *)&fixedIE.Capabilities;
    memcpy(&pBSSEntry->Cap, pCap, sizeof(IEEEtypes_CapInfo_t));
    pCurrentPtr += 2;
    bytesLeftForCurrentBeacon -= 2;

    /* rest of the current buffer are IE's */
    PRINTM(INFO, "InterpretIE: IELength for this AP = %d\n",
           bytesLeftForCurrentBeacon);

    HEXDUMP("InterpretIE: IE info", (u8 *)pCurrentPtr,
            bytesLeftForCurrentBeacon);


    if (pCap->Privacy) {
        PRINTM(INFO, "InterpretIE: AP WEP enabled\n");
        pBSSEntry->Privacy = Wlan802_11PrivFilter8021xWEP;
    } else {
        pBSSEntry->Privacy = Wlan802_11PrivFilterAcceptAll;
    }

    if (pCap->Ibss == 1) {
        pBSSEntry->InfrastructureMode = Wlan802_11IBSS;
    } else {
        pBSSEntry->InfrastructureMode = Wlan802_11Infrastructure;
    }



    /* process variable IE */
    while (bytesLeftForCurrentBeacon >= 2) {
        elemID = (IEEEtypes_ElementId_e)(*((u8 *)pCurrentPtr));
        elemLen = *((u8 *) pCurrentPtr + 1);

        if (bytesLeftForCurrentBeacon < elemLen) {
            PRINTM(INFO, "InterpretIE: Error in processing IE, "
                   "bytes left < IE length\n");
            bytesLeftForCurrentBeacon = 0;
            continue;
        }

        switch (elemID) {

        case SSID:
            pBSSEntry->Ssid.SsidLength = elemLen;
            memcpy(pBSSEntry->Ssid.Ssid, (pCurrentPtr + 2), elemLen);
            PRINTM(INFO, "Ssid: %32s", pBSSEntry->Ssid.Ssid);
            break;

        case SUPPORTED_RATES:
            memcpy(pBSSEntry->DataRates, (pCurrentPtr + 2), elemLen);
            memmove(pBSSEntry->SupportedRates, (pCurrentPtr + 2), elemLen);
            rateSize = elemLen;
            foundDataRateIE = TRUE;
            break;

        case EXTRA_IE:
            PRINTM(INFO, "InterpretIE: EXTRA_IE Found!\n" );
            pBSSEntry->extra_ie = 1;
            break;

        case FH_PARAM_SET:
            pFH = (IEEEtypes_FhParamSet_t *)pCurrentPtr;
            pBSSEntry->NetworkTypeInUse = Wlan802_11FH;
            memmove(&pBSSEntry->PhyParamSet.FhParamSet, pFH,
                    sizeof(IEEEtypes_FhParamSet_t));
            pBSSEntry->PhyParamSet.FhParamSet.DwellTime
                = wlan_le16_to_cpu(pBSSEntry->PhyParamSet
                                   .FhParamSet.DwellTime);
            break;

        case DS_PARAM_SET:
            pDS = (IEEEtypes_DsParamSet_t *)pCurrentPtr;

            pBSSEntry->NetworkTypeInUse = Wlan802_11DS;
            pBSSEntry->Channel = pDS->CurrentChan;

            memcpy(&pBSSEntry->PhyParamSet.DsParamSet, pDS,
                   sizeof(IEEEtypes_DsParamSet_t));
            break;

        case CF_PARAM_SET:
            pCF = (IEEEtypes_CfParamSet_t *)pCurrentPtr;

            memcpy(&pBSSEntry->SsParamSet.CfParamSet, pCF,
                   sizeof(IEEEtypes_CfParamSet_t));
            break;

        case IBSS_PARAM_SET:
            pIbss = (IEEEtypes_IbssParamSet_t *)pCurrentPtr;
            pBSSEntry->ATIMWindow = wlan_le32_to_cpu(pIbss->AtimWindow);

            memmove(&pBSSEntry->SsParamSet.IbssParamSet, pIbss,
                    sizeof(IEEEtypes_IbssParamSet_t));

            pBSSEntry->SsParamSet.IbssParamSet.AtimWindow
                = wlan_le16_to_cpu(pBSSEntry->SsParamSet
                                   .IbssParamSet.AtimWindow);
            break;

            /* Handle Country Info IE */
        case COUNTRY_INFO:
            pcountryinfo = (IEEEtypes_CountryInfoSet_t *)pCurrentPtr;

            if ( pcountryinfo->Len < sizeof(pcountryinfo->CountryCode)
                 || pcountryinfo->Len > 254 ) {
                PRINTM(INFO, "InterpretIE: 11D- Err "
                       "CountryInfo len =%d min=%d max=254\n",
                       pcountryinfo->Len,
                       sizeof(pcountryinfo->CountryCode) );
                LEAVE();
                return WLAN_STATUS_FAILURE;
            }

            memcpy(&pBSSEntry->CountryInfo,
                   pcountryinfo,
                   pcountryinfo->Len + 2);
            HEXDUMP("InterpretIE: 11D- CountryInfo:",
                    (u8 *)pcountryinfo,
                    (u32)(pcountryinfo->Len + 2));
            break;

        case EXTENDED_SUPPORTED_RATES:
            /*
             * only process extended supported rate
             * if data rate is already found.
             * data rate IE should come before
             * extended supported rate IE
             */
            if (foundDataRateIE) {
                if ((elemLen + rateSize) > WLAN_SUPPORTED_RATES) {
                    bytesToCopy = (WLAN_SUPPORTED_RATES - rateSize);
                } else {
                    bytesToCopy = elemLen;
                }

                pRate = (u8 *)pBSSEntry->DataRates;
                pRate += rateSize;
                memmove(pRate,(pCurrentPtr +2), bytesToCopy);

                pRate = (u8 *)pBSSEntry->SupportedRates;

                pRate += rateSize;
                memmove(pRate,(pCurrentPtr +2), bytesToCopy);
            }
            break;

        case VENDOR_SPECIFIC_221:
#define IE_ID_LEN_FIELDS_BYTES 2
            pIe = (struct IE_WPA *) pCurrentPtr;

            if (!memcmp(pIe->oui, oui01, sizeof(oui01))) {
                pwpa_supplicant->Wpa_ie_len
                    = MIN(elemLen + IE_ID_LEN_FIELDS_BYTES,
                          sizeof(pwpa_supplicant->Wpa_ie));
                memcpy(pwpa_supplicant->Wpa_ie,
                       pCurrentPtr, pwpa_supplicant->Wpa_ie_len);
                HEXDUMP("InterpretIE: Resp WPA_IE",
                        pwpa_supplicant->Wpa_ie, elemLen);
            }
            break;
        case WPA2_IE:
            pIe = (struct IE_WPA *)pCurrentPtr;
            pwpa2_supplicant->Wpa_ie_len
                = MIN(elemLen + IE_ID_LEN_FIELDS_BYTES,
                      sizeof(pwpa2_supplicant->Wpa_ie));
            memcpy(pwpa2_supplicant->Wpa_ie,
                   pCurrentPtr, pwpa2_supplicant->Wpa_ie_len);

            HEXDUMP("InterpretIE: Resp WPA2_IE",
                    pwpa2_supplicant->Wpa_ie, elemLen);
            break;
        case TIM:
            break;

        case CHALLENGE_TEXT:
            break;
        }

        pCurrentPtr += elemLen + 2;

        /* need to account for IE ID and IE Len */
        bytesLeftForCurrentBeacon -= (elemLen + 2);

    } /* while (bytesLeftForCurrentBeacon > 2) */

    return WLAN_STATUS_SUCCESS;
}


/**
 *  @brief Compare two SSIDs
 *
 *  @param ssid1    A pointer to ssid to compare
 *  @param ssid2    A pointer to ssid to compare
 *
 *  @return         0--ssid is same, otherwise is different
 */
int SSIDcmp(struct WLAN_802_11_SSID* ssid1, struct WLAN_802_11_SSID* ssid2)
{
    if (!ssid1 || !ssid2)
        return -1;

    if (ssid1->SsidLength != ssid2->SsidLength)
        return -1;

    return memcmp(ssid1->Ssid, ssid2->Ssid, ssid1->SsidLength);
}


/**
 *  @brief This function finds a specific compatible BSSID in the scan list
 *
 *  @param Adapter  A pointer to wlan_adapter
 *  @param bssid    BSSID to find in the scan list
 *  @param mode     Network mode: Infrastructure or IBSS
 *
 *  @return         index in BSSID list, or error return code (< 0)
 */
int FindBSSIDInList(wlan_adapter* Adapter, u8* bssid, int mode)
{
    int ret = -ENETUNREACH;
    int i;

    if (!bssid)
        return -EFAULT;

    PRINTM(INFO, "FindBSSID: Num of BSSIDs = %d\n", Adapter->NumInScanTable);

    /* Look through the scan table for a compatible match. The ret return
     *   variable will be equal to the index in the scan table (greater
     *   than zero) if the network is compatible.  The loop will continue
     *   past a matched bssid that is not compatible in case there is an
     *   AP with multiple SSIDs assigned to the same BSSID
     */
    for (i = 0; ret < 0 && i < Adapter->NumInScanTable; i++) {
        if (!memcmp(Adapter->ScanTable[i].MacAddress, bssid, ETH_ALEN)) {
            switch (mode) {
            case Wlan802_11Infrastructure:
            case Wlan802_11IBSS:
                ret = IsNetworkCompatible(Adapter, i, mode);
                break;
            default:
                ret = i;
                break;
            }
        }
    }

    return ret;
}

/**
 *  @brief This function finds ssid in ssid list.
 *
 *  @param Adapter  A pointer to wlan_adapter
 *  @param ssid     SSID to find in the list
 *  @param bssid    BSSID to qualify the SSID selection (if provided)
 *  @param mode     Network mode: Infrastructure or IBSS
 *
 *  @return         index in BSSID list
 */
int FindSSIDInList(wlan_adapter* Adapter,
                   struct WLAN_802_11_SSID* ssid, u8* bssid, int mode)
{
    int net      = -ENETUNREACH;
    u8  bestrssi = 0;
    int i;
    int j;

    PRINTM(INFO, "Num of Entries in Table = %d\n", Adapter->NumInScanTable);

    for (i = 0; i < Adapter->NumInScanTable; i++) {
        if (!SSIDcmp(&Adapter->ScanTable[i].Ssid, ssid) &&
            (!bssid ||
             !memcmp(Adapter->ScanTable[i].
                     MacAddress, bssid, ETH_ALEN))) {
            switch (mode) {
            case Wlan802_11Infrastructure :
            case Wlan802_11IBSS :
                j = IsNetworkCompatible(Adapter, i, mode);

                if (j >= 0) {
                    if (bssid) {
                        return i;
                    }

                    if (SCAN_RSSI(Adapter->ScanTable[i].Rssi)
                        > bestrssi) {
                        bestrssi =
                            SCAN_RSSI(Adapter->ScanTable[i].Rssi);
                        net = i;
                    }
                } else {
                    if (net == -ENETUNREACH) {
                        net = j;
                    }
                }
                break;
            case Wlan802_11AutoUnknown :
            default :
                if (SCAN_RSSI(Adapter->ScanTable[i].Rssi)
                    > bestrssi) {
                    bestrssi =
                        SCAN_RSSI(Adapter->ScanTable[i].Rssi);
                    net = i;
                }
                break;
            }
        }
    }

    return net;
}

/**
 *  @brief This function finds the best SSID in the Scan List
 *
 *  Search the scan table for the best SSID that also matches the current
 *   adapter network preference (infrastructure or adhoc)
 *
 *  @param Adapter  A pointer to wlan_adapter
 *
 *  @return         index in BSSID list
 */
int FindBestSSIDInList(wlan_adapter* Adapter)
{
    int mode     = Adapter->InfrastructureMode;
    int bestnet  = -ENETUNREACH;
    u8  bestrssi = 0;
    int i;

    ENTER();

    PRINTM(INFO, "Num of BSSIDs = %d\n", Adapter->NumInScanTable);

    for (i = 0; i < Adapter->NumInScanTable; i++) {
        switch (mode) {
        case Wlan802_11Infrastructure :
        case Wlan802_11IBSS :
            if (IsNetworkCompatible(Adapter, i, mode) >= 0) {
                if (SCAN_RSSI(Adapter->ScanTable[i].Rssi) > bestrssi) {
                    bestrssi = SCAN_RSSI(Adapter->ScanTable[i].Rssi);
                    bestnet = i;
                }
            }
            break;
        case Wlan802_11AutoUnknown :
        default :
            if (SCAN_RSSI(Adapter->ScanTable[i].Rssi) > bestrssi) {
                bestrssi = SCAN_RSSI(Adapter->ScanTable[i].Rssi);
                bestnet = i;
            }
            break;
        }
    }

    LEAVE();
    return bestnet;
}


/**
 *  @brief Find the AP with specific ssid in the scan list
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param pSSID        A pointer to AP's ssid
 *
 *  @return             WLAN_STATUS_SUCCESS--success, otherwise--fail
 */
int FindBestNetworkSsid(wlan_private* priv, struct WLAN_802_11_SSID* pSSID)
{
    wlan_adapter*    Adapter = priv->adapter;
    int              ret     = WLAN_STATUS_SUCCESS;
    BSSDescriptor_t* pReqBSSID;
    int              i;

    ENTER();

    memset(pSSID, 0, sizeof(struct WLAN_802_11_SSID));

    wlan_scan_networks(priv, NULL);

    i = FindBestSSIDInList(Adapter);

    if (i >= 0) {

        pReqBSSID = &Adapter->ScanTable[i];
        memcpy(pSSID, &pReqBSSID->Ssid, sizeof(struct WLAN_802_11_SSID));

        /* Make sure we are in the right mode */
        if (Adapter->InfrastructureMode == Wlan802_11AutoUnknown) {
            Adapter->InfrastructureMode = pReqBSSID->InfrastructureMode;

            ret = PrepareAndSendCommand(priv,
                                        HostCmd_CMD_802_11_SNMP_MIB,
                                        HostCmd_ACT_SET,
                                        HostCmd_OPTION_WAITFORRSP,
                                        OID_802_11_INFRASTRUCTURE_MODE,
                                        NULL);

            if (ret) {
                LEAVE();
                return ret;
            }
        }
    }

    if (!pSSID->SsidLength) {
        ret = WLAN_STATUS_FAILURE;
    }

    LEAVE();
    return ret;
}

/**
 *  @brief Convert radio type scan paramter to a band config used in join cmd
 *
 *  @param scanBand  Scan parameter indicating the band used for a channel
 *                   in a scan command.
 *
 *  @return          Band type conversion of scanBand used in join/assoc cmds
 *
 */
u8 wlan_scan_radio_to_band(u8 scanBand)
{
    u8 retBand = BAND_G;

    switch (scanBand) {
    case HostCmd_SCAN_RADIO_TYPE_BG:
    default:
        retBand = BAND_G;
        break;
    }

    return retBand;
}


/**
 *  @brief Scan Network
 *
 *  @param dev          A pointer to net_device structure
 *  @param info         A pointer to iw_request_info structure
 *  @param vwrq         A pointer to iw_param structure
 *  @param extra        A pointer to extra data buf
 *
 *  @return             WLAN_STATUS_SUCCESS --success, otherwise fail
 */
int wlan_set_scan(struct net_device* dev, struct iw_request_info* info,
                  struct iw_param* vwrq, char* extra)
{
    wlan_private*       priv    = dev->priv;
    wlan_adapter*       Adapter = priv->adapter;
    union iwreq_data    wrqu;

    ENTER();


#ifdef REASSOCIATION
    if (down_interruptible(&Adapter->ReassocSem)) {
        PRINTM(FATAL, "Acquire semaphore error, wlan_set_scan\n");
        return -EBUSY;
    }
#endif

    if (!wlan_scan_networks(priv, NULL)) {
        memset(&wrqu, 0, sizeof(union iwreq_data));
        wireless_send_event(priv->wlan_dev.netdev, SIOCGIWSCAN, &wrqu, NULL);
    }

#ifdef REASSOCIATION
    up(&Adapter->ReassocSem);
#endif

    if (Adapter->SurpriseRemoved)
        return  WLAN_STATUS_FAILURE;

    LEAVE();
    return  WLAN_STATUS_SUCCESS;
}


/**
 *  @brief Send a scan command for all available channels filtered on a spec
 *
 *  @param priv             A pointer to wlan_private structure
 *  @param pRequestedSSID   A pointer to AP's ssid
 *  @param keepPreviousScan Flag used to save/clear scan table before scan
 *
 *  @return                WLAN_STATUS_SUCCESS-success, otherwise fail
 */
int SendSpecificSSIDScan(wlan_private* priv, 
                         struct WLAN_802_11_SSID* pRequestedSSID,
                         u8 keepPreviousScan)
{
    wlan_adapter*            Adapter = priv->adapter;
    wlan_ioctl_user_scan_cfg scanCfg;

    ENTER();

    if (pRequestedSSID == NULL) {
        return WLAN_STATUS_FAILURE;
    }

    memset(&scanCfg, 0x00, sizeof(scanCfg));

    memcpy(scanCfg.specificSSID, pRequestedSSID->Ssid,
           pRequestedSSID->SsidLength);
    scanCfg.keepPreviousScan = keepPreviousScan;

    wlan_scan_networks(priv, &scanCfg);

    if (Adapter->SurpriseRemoved)
        return WLAN_STATUS_FAILURE;

    LEAVE();
    return WLAN_STATUS_SUCCESS;
}


/**
 *  @brief scan an AP with specific BSSID
 *
 *  @param priv             A pointer to wlan_private structure
 *  @param bssid            A pointer to AP's bssid
 *  @param keepPreviousScan Flag used to save/clear scan table before scan
 *
 *  @return          WLAN_STATUS_SUCCESS-success, otherwise fail
 */
int SendSpecificBSSIDScan(wlan_private* priv, 
                          u8* bssid,
                          u8 keepPreviousScan)
{
    wlan_ioctl_user_scan_cfg scanCfg;

    ENTER();

    if (bssid == NULL) {
        return WLAN_STATUS_FAILURE;
    }

    memset(&scanCfg, 0x00, sizeof(scanCfg));
    memcpy(scanCfg.specificBSSID, bssid, sizeof(scanCfg.specificBSSID));
    scanCfg.keepPreviousScan = keepPreviousScan;

    wlan_scan_networks(priv, &scanCfg);

    LEAVE();
    return WLAN_STATUS_SUCCESS;
}


/**
 *  @brief  Retrieve the scan table entries via wireless tools IOCTL call
 *
 *  @param dev          A pointer to net_device structure
 *  @param info         A pointer to iw_request_info structure
 *  @param dwrq         A pointer to iw_point structure
 *  @param extra        A pointer to extra data buf
 *
 *  @return             WLAN_STATUS_SUCCESS --success, otherwise fail
 */
int wlan_get_scan(struct net_device* dev, struct iw_request_info* info,
                  struct iw_point* dwrq, char* extra)
{
    wlan_private*       priv       = dev->priv;
    wlan_adapter*       Adapter    = priv->adapter;
    int                 ret        = WLAN_STATUS_SUCCESS;
    char*               current_ev = extra;
    char*               end_buf    = extra + IW_SCAN_MAX_DATA;
    CHANNEL_FREQ_POWER* cfp;
    BSSDescriptor_t*    pScanTable;
    char*               current_val;   /* For rates */
    struct iw_event     iwe;           /* Temporary buffer */
    int                 i;
    int                 j;
    int                 rate;

    u8                  buf[16+256*2];
    u8*                 ptr;

    ENTER();


    if (Adapter->MediaConnectStatus == WlanMediaStateConnected)
        PRINTM(INFO, "Current Ssid: %32s\n", Adapter->CurBssParams.ssid.Ssid);

    PRINTM(INFO, "Scan: Get: NumInScanTable = %d\n", Adapter->NumInScanTable);

#if WIRELESS_EXT > 13
    /* The old API using SIOCGIWAPLIST had a hard limit of IW_MAX_AP.
     * The new API using SIOCGIWSCAN is only limited by buffer size
     * WE-14 -> WE-16 the buffer is limited to IW_SCAN_MAX_DATA bytes
     * which is 4096.
     */
    for (i = 0; i < Adapter->NumInScanTable; i++) {
        if ((current_ev + MAX_SCAN_CELL_SIZE) >= end_buf) {
            PRINTM(INFO, "i=%d break out: current_ev=%p end_buf=%p "
                   "MAX_SCAN_CELL_SIZE=%d\n",
                   i, current_ev,end_buf, MAX_SCAN_CELL_SIZE);
            break;
        }

        pScanTable = &Adapter->ScanTable[i];

        PRINTM(INFO, "i=%d  Ssid: %32s\n", i, pScanTable->Ssid.Ssid);

        cfp = find_cfp_by_band_and_channel(Adapter, 0, pScanTable->Channel);
        if (!cfp) {
            PRINTM(INFO, "Invalid channel number %d\n", pScanTable->Channel);
            continue;
        }

        if (ssid_valid(&Adapter->ScanTable[i].Ssid) == FALSE) {
            continue;
        }

        /* First entry *MUST* be the AP MAC address */
        iwe.cmd = SIOCGIWAP;
        iwe.u.ap_addr.sa_family = ARPHRD_ETHER;
        memcpy(iwe.u.ap_addr.sa_data,
               &Adapter->ScanTable[i].MacAddress,
               ETH_ALEN);

        iwe.len = IW_EV_ADDR_LEN;
        current_ev = iwe_stream_add_event(current_ev, end_buf, &iwe, iwe.len);

        //Add the ESSID
        iwe.u.data.length = Adapter->ScanTable[i].Ssid.SsidLength;

        if (iwe.u.data.length > 32) {
            iwe.u.data.length = 32;
        }

        iwe.cmd = SIOCGIWESSID;
        iwe.u.data.flags = 1;
        iwe.len = IW_EV_POINT_LEN + iwe.u.data.length;
        current_ev = iwe_stream_add_point(current_ev, end_buf, &iwe,
                                          Adapter->ScanTable[i].Ssid.Ssid);

        //Add mode
        iwe.cmd = SIOCGIWMODE;
        iwe.u.mode = Adapter->ScanTable[i].InfrastructureMode + 1;
        iwe.len = IW_EV_UINT_LEN;
        current_ev = iwe_stream_add_event(current_ev, end_buf, &iwe, iwe.len);

        //frequency
        iwe.cmd = SIOCGIWFREQ;
        iwe.u.freq.m = (long) cfp->Freq * 100000;
        iwe.u.freq.e = 1;
        iwe.len = IW_EV_FREQ_LEN;
        current_ev = iwe_stream_add_event(current_ev, end_buf, &iwe, iwe.len);

        /* Add quality statistics */
        iwe.cmd = IWEVQUAL;
        iwe.u.qual.level = SCAN_RSSI(Adapter->ScanTable[i].Rssi);
        iwe.u.qual.qual = 0;
        if (Adapter->NF[TYPE_BEACON][TYPE_NOAVG] == 0) {
            iwe.u.qual.noise = MRVDRV_NF_DEFAULT_SCAN_VALUE;
        } else {
            iwe.u.qual.noise = CAL_NF(Adapter->NF[TYPE_BEACON][TYPE_NOAVG]);
        }
        if ((Adapter->InfrastructureMode == Wlan802_11IBSS) &&
            !SSIDcmp(&Adapter->CurBssParams.ssid, &Adapter->ScanTable[i].Ssid)
            && Adapter->AdhocCreate) {
            ret = PrepareAndSendCommand(priv,
                                        HostCmd_CMD_802_11_RSSI,
                                        0, HostCmd_OPTION_WAITFORRSP, 0, NULL);

            if (ret) {
                LEAVE();
                return ret;
            }
            iwe.u.qual.level =
                CAL_RSSI(Adapter->SNR[TYPE_RXPD][TYPE_AVG] / AVG_SCALE,
                         Adapter->NF[TYPE_RXPD][TYPE_AVG] / AVG_SCALE);
        }

        iwe.len = IW_EV_QUAL_LEN;
        current_ev = iwe_stream_add_event(current_ev, end_buf, &iwe, iwe.len);

        /* Add encryption capability */
        iwe.cmd = SIOCGIWENCODE;
        if (Adapter->ScanTable[i].Privacy) {
            iwe.u.data.flags = IW_ENCODE_ENABLED | IW_ENCODE_NOKEY;
        } else {
            iwe.u.data.flags = IW_ENCODE_DISABLED;
        }
        iwe.u.data.length = 0;
        iwe.len = IW_EV_POINT_LEN + iwe.u.data.length;
        current_ev = iwe_stream_add_point(current_ev, end_buf, &iwe,
                                          Adapter->ScanTable->Ssid.Ssid);

        current_val = current_ev + IW_EV_LCP_LEN;

        iwe.cmd = SIOCGIWRATE;

        iwe.u.bitrate.fixed = 0;
        iwe.u.bitrate.disabled = 0;
        iwe.u.bitrate.value = 0;

        /* Bit rate given in 500 kb/s units (+ 0x80) */
        for (j = 0; j < sizeof(Adapter->ScanTable[i].SupportedRates); j++){
            if (Adapter->ScanTable[i].SupportedRates[j] == 0) {
                break;
            }
            rate = (Adapter->ScanTable[i].SupportedRates[j] & 0x7F) * 500000;
            if (rate > iwe.u.bitrate.value) {
                iwe.u.bitrate.value = rate;
            }

            iwe.u.bitrate.value = (Adapter->ScanTable[i].SupportedRates[j]
                                   & 0x7f) * 500000;
            iwe.len = IW_EV_PARAM_LEN;
            current_ev = iwe_stream_add_value(current_ev, current_val, end_buf,
                                              &iwe, iwe.len);

        }
        if ((Adapter->ScanTable[i].InfrastructureMode == Wlan802_11IBSS) &&
            !SSIDcmp(&Adapter->CurBssParams.ssid, &Adapter->ScanTable[i].Ssid)
            && Adapter->AdhocCreate) {
            iwe.u.bitrate.value = 22 * 500000;
        }
        iwe.len = IW_EV_PARAM_LEN;
        current_ev = iwe_stream_add_value(current_ev, current_val, end_buf,
                                          &iwe, iwe.len);

        /* Add new value to event */
        current_val = current_ev + IW_EV_LCP_LEN;

        if (Adapter->ScanTable[i].wpa2_supplicant.Wpa_ie[0] == WPA2_IE) {
            memset(&iwe, 0, sizeof(iwe));
            memset(buf, 0, sizeof(buf));
            ptr = buf;
            ptr += sprintf(ptr, "rsn_ie=");

            for (j = 0;
                 j < Adapter->ScanTable[i].wpa2_supplicant.Wpa_ie_len; j++) {
                ptr += sprintf(ptr, "%02x", (Adapter->ScanTable[i]
                                             .wpa2_supplicant.Wpa_ie[j]));
            }
            iwe.u.data.length = strlen(buf);

            PRINTM(INFO, "iwe.u.data.length %d\n",iwe.u.data.length);
            PRINTM(INFO, "WPA2 BUF: %s \n",buf);

            iwe.cmd = IWEVCUSTOM;
            iwe.len = IW_EV_POINT_LEN + iwe.u.data.length;
            current_ev = iwe_stream_add_point(current_ev, end_buf, &iwe, buf);
        }
        if (Adapter->ScanTable[i].wpa_supplicant.Wpa_ie[0] == WPA_IE) {
            memset(&iwe, 0, sizeof(iwe));
            memset(buf, 0, sizeof(buf));
            ptr = buf;
            ptr += sprintf(ptr, "wpa_ie=");

            for (j = 0;
                 j < Adapter->ScanTable[i].wpa_supplicant.Wpa_ie_len; j++) {
                ptr += sprintf(ptr, "%02x",
                               Adapter->ScanTable[i].wpa_supplicant.Wpa_ie[j]);
            }
            iwe.u.data.length = strlen(buf);

            PRINTM(INFO, "iwe.u.data.length %d\n",iwe.u.data.length);
            PRINTM(INFO, "WPA BUF: %s \n",buf);

            iwe.cmd = IWEVCUSTOM;
            iwe.len = IW_EV_POINT_LEN + iwe.u.data.length;
            current_ev = iwe_stream_add_point(current_ev, end_buf, &iwe, buf);
        }


#if WIRELESS_EXT > 14

        if(Adapter->ScanTable[i].extra_ie != 0){
            memset(&iwe, 0, sizeof(iwe));
            memset(buf, 0, sizeof(buf));
            ptr = buf;
            ptr += sprintf(ptr, "extra_ie");
            iwe.u.data.length = strlen(buf);

            PRINTM(INFO, "iwe.u.data.length %d\n",iwe.u.data.length);
            PRINTM(INFO, "BUF: %s \n",buf);

            iwe.cmd = IWEVCUSTOM;
            iwe.len = IW_EV_POINT_LEN + iwe.u.data.length;
            current_ev = iwe_stream_add_point(current_ev, end_buf, &iwe, buf);
        }
#endif

        current_val = current_ev + IW_EV_LCP_LEN;

        /*
         * Check if we added any event
         */
        if ((current_val - current_ev) > IW_EV_LCP_LEN)
            current_ev = current_val;
    }

    dwrq->length = (current_ev - extra);
    dwrq->flags = 0;

    LEAVE();
#endif
    return WLAN_STATUS_SUCCESS;
}

/**
 *  @brief Retrieve the scan response/beacon table
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param wrq          A pointer to iwreq structure
 *
 *  @return             WLAN_STATUS_SUCCESS --success, otherwise fail
 */
int wlan_get_scan_table_ioctl(wlan_private* priv, struct iwreq* wrq)
{
    wlan_adapter*                  Adapter;
    BSSDescriptor_t*               pBssInfo;
    wlan_ioctl_get_scan_table_info*  pRspInfo;
    wlan_ioctl_get_scan_table_entry* pRspEntry;
    wlan_ioctl_get_scan_table_entry  tmpRspEntry;
    int                            retcode;
    int                            retlen;
    int                            spaceNeeded;
    int                            spaceLeft;
    u8*                            pCurrent;
    u8*                            pBufferEnd;
    u32                            scanStart;
    u32                            numScansDone;
    int                            variableSize;

    const int fixedSize = (sizeof(tmpRspEntry.fixedFieldLength)
                           + sizeof(tmpRspEntry.fixedFields)
                           + sizeof(tmpRspEntry.bssInfoLength));

    retlen = 0;

    if (copy_from_user(&scanStart,
                       wrq->u.data.pointer, sizeof(scanStart)) != 0) {
        /* copy_from_user failed  */
        PRINTM(INFO, "GetScanTable: copy from user failed\n");
        retcode = -EFAULT;

    } else {

        PRINTM(INFO, "GetScanTable: scanStart req = %d\n", scanStart);
        PRINTM(INFO, "GetScanTable: length avail = %d\n", wrq->u.data.length);

        Adapter = priv->adapter;

        numScansDone = 0;

        pRspInfo = (wlan_ioctl_get_scan_table_info*)wrq->u.data.pointer;
        pCurrent = pRspInfo->scan_table_entry_buffer;
        pBufferEnd = wrq->u.data.pointer + wrq->u.data.length - 1;
        spaceLeft = pBufferEnd - pCurrent;

        while (spaceLeft &&
               scanStart + numScansDone < Adapter->NumInScanTable) {

            pBssInfo = &Adapter->ScanTable[scanStart + numScansDone];

            /* No beacon stored, variable size set to 0 */
            variableSize = 0;
            
            /* If we stored a beacon and its size was zero, set the variable
             *  size return value to the size of the brief scan response 
             *  wlan_scan_create_brief_scan_table creates.  Also used if 
             *  we are not configured to store beacons in the first place
             */
            if (variableSize == 0)
            {
                variableSize  = pBssInfo->Ssid.SsidLength + 2;
                variableSize += (sizeof(pBssInfo->BeaconPeriod)
                                 + sizeof(pBssInfo->TimeStamp)
                                 + sizeof(pBssInfo->Cap));
            }

            spaceNeeded  = fixedSize + variableSize;
            spaceLeft    = pBufferEnd - pCurrent;

            PRINTM(INFO, "GetScanTable: bss[%d], need(%d), left(%d)\n",
                   scanStart + numScansDone,
                   spaceNeeded,
                   spaceLeft);

            if (spaceNeeded >= spaceLeft) {
                spaceLeft = 0;
            } else {

                PRINTM(INFO, "GetScanTable: bss[%d] = "
                       "%02x:%02x:%02x:%02x:%02x:%02x\n",
                       scanStart + numScansDone,
                       pBssInfo->MacAddress[0], pBssInfo->MacAddress[1],
                       pBssInfo->MacAddress[2], pBssInfo->MacAddress[3],
                       pBssInfo->MacAddress[4], pBssInfo->MacAddress[5]);

                tmpRspEntry.fixedFieldLength
                    = sizeof(pRspEntry->fixedFields);

                memcpy(tmpRspEntry.fixedFields.bssid,
                       pBssInfo->MacAddress,
                       sizeof(pRspEntry->fixedFields.bssid));

                tmpRspEntry.fixedFields.rssi = pBssInfo->Rssi;
                tmpRspEntry.fixedFields.channel = pBssInfo->Channel;
                tmpRspEntry.fixedFields.networkTSF = pBssInfo->networkTSF;
                tmpRspEntry.bssInfoLength = variableSize;

                /*
                 *  Copy fixed fields to user space
                 */
                if (copy_to_user(pCurrent, &tmpRspEntry, fixedSize)) {
                    PRINTM(INFO, "Copy to user failed\n");
                    return -EFAULT;
                }

                pCurrent += fixedSize;

                wlan_scan_create_brief_scan_table(&pCurrent, pBssInfo);

                numScansDone++;

            } /* else */

        } /* while (spaceLeft && ... ) */

        pRspInfo->scanNumber = numScansDone;
        retlen = pCurrent - (u8*)wrq->u.data.pointer;

        retcode = WLAN_STATUS_SUCCESS;
    }

    wrq->u.data.length = retlen;

    return retcode;
}


/**
 *  @brief Private IOCTL entry to perform an app configured immediate scan
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param wrq          A pointer to iwreq structure containing the
 *                      wlan_ioctl_user_scan_cfg requesting this scan
 *
 *  @return             0 if successful; IOCTL error code otherwise
 */
int wlan_set_user_scan_ioctl(wlan_private* priv, struct iwreq* wrq)
{
    wlan_ioctl_user_scan_cfg scanReq;
    int                      retcode;
    union iwreq_data         wrqu;

    if (copy_from_user(&scanReq,
                       wrq->u.data.pointer,
                       MIN(wrq->u.data.length, sizeof(scanReq))) != 0) {
        /* copy_from_user failed  */
        PRINTM(INFO, "SetUserScan: copy from user failed\n");
        retcode = -EFAULT;

    } else {
        retcode = wlan_scan_networks(priv, &scanReq);

        memset(&wrqu, 0x00, sizeof(union iwreq_data));
        wireless_send_event(priv->wlan_dev.netdev, SIOCGIWSCAN, &wrqu, NULL);
    }

    return retcode;
}


/**
 *  @brief Prepare a scan command to be sent to the firmware
 *
 *  Use the wlan_scan_cmd_config sent to the command processing module in
 *   the PrepareAndSendCommand to configure a HostCmd_DS_802_11_SCAN command
 *   struct to send to firmware.
 *
 *  The fixed fields specifying the BSS type and BSSID filters as well as a
 *   variable number/length of TLVs are sent in the command to firmware.
 *
 *  @param priv       A pointer to wlan_private structure
 *  @param cmd        A pointer to HostCmd_DS_COMMAND structure to be sent to
 *                    firmware with the HostCmd_DS_801_11_SCAN structure
 *  @param pdata_buf  Void pointer cast of a wlan_scan_cmd_config struct used
 *                    to set the fields/TLVs for the command sent to firmware
 *
 *  @return           WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 *
 *  @sa wlan_scan_create_channel_list
 */
int wlan_cmd_802_11_scan(wlan_private* priv,
                         struct HostCmd_DS_COMMAND* cmd,
                         void* pdata_buf)
{
    struct HostCmd_DS_802_11_SCAN* pScan = &cmd->params.scan;
    wlan_scan_cmd_config*   pScanCfg;

    ENTER();

    pScanCfg = (wlan_scan_cmd_config*)pdata_buf;

    /* Set fixed field variables in scan command */
    pScan->BSSType = pScanCfg->bssType;
    memcpy(pScan->BSSID, pScanCfg->specificBSSID, sizeof(pScan->BSSID));
    memcpy(pScan->TlvBuffer, pScanCfg->tlvBuffer, pScanCfg->tlvBufferLen);

    cmd->Command = wlan_cpu_to_le16(HostCmd_CMD_802_11_SCAN);

    /* Size is equal to the sizeof(fixed portions) + the TLV len + header */
    cmd->Size = wlan_cpu_to_le16(sizeof(pScan->BSSType)
                                 + sizeof(pScan->BSSID)
                                 + pScanCfg->tlvBufferLen
                                 + S_DS_GEN);

    PRINTM(INFO, "SCAN_CMD: Command=%x, Size=%x, SeqNum=%x\n",
           cmd->Command, cmd->Size, cmd->SeqNum);
    LEAVE();
    return WLAN_STATUS_SUCCESS;
}


/**
 *  @brief This function handles the command response of scan
 *
 *   The response buffer for the scan command has the following
 *      memory layout:
 *
 *     .-----------------------------------------------------------.
 *     |  Header (4 * sizeof(u16)):  Standard command response hdr |
 *     .-----------------------------------------------------------.
 *     |  BufSize (u16) : sizeof the BSS Description data          |
 *     .-----------------------------------------------------------.
 *     |  NumOfSet (u8) : Number of BSS Descs returned             |
 *     .-----------------------------------------------------------.
 *     |  BSSDescription data (variable, size given in BufSize)    |
 *     .-----------------------------------------------------------.
 *     |  TLV data (variable, size calculated using Header->Size,  |
 *     |            BufSize and sizeof the fixed fields above)     |
 *     .-----------------------------------------------------------.
 *
 *  @param priv    A pointer to wlan_private structure
 *  @param resp    A pointer to HostCmd_DS_COMMAND
 *
 *  @return        WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int wlan_ret_802_11_scan(wlan_private* priv, struct HostCmd_DS_COMMAND* resp)
{
    wlan_adapter*               Adapter = priv->adapter;
    struct HostCmd_DS_802_11_SCAN_RSP* pScan;
    BSSDescriptor_t             newBssEntry;
    MrvlIEtypes_Data_t*         pTlv;
    MrvlIEtypes_TsfTimestamp_t* pTsfTlv;
    u8*                         pBssInfo;
    u16                         scanRespSize;
    int                         bytesLeft;
    int                         numInTable;
    int                         bssIdx;
    int                         idx;
    int                         tlvBufSize;
    u64                         tsfVal;

    ENTER();

        pScan = &resp->params.scanresp;

    if (pScan->NumberOfSets > MRVDRV_MAX_BSSID_LIST) {
        PRINTM(INFO, "SCAN_RESP: Invalid number of AP returned (%d)!!\n",
               pScan->NumberOfSets);
        LEAVE();
        return WLAN_STATUS_FAILURE;
    }

    bytesLeft = wlan_le16_to_cpu(pScan->BSSDescriptSize);
    PRINTM(INFO, "SCAN_RESP: BSSDescriptSize %d\n", bytesLeft);

    scanRespSize = wlan_le16_to_cpu(resp->Size);
    PRINTM(INFO, "SCAN_RESP: returned %d AP before parsing\n",
           pScan->NumberOfSets);

    numInTable = Adapter->NumInScanTable;
    pBssInfo = pScan->BssDescAndTlvBuffer;

    /* The size of the TLV buffer is equal to the entire command response
     *   size (scanRespSize) minus the fixed fields (sizeof()'s), the
     *   BSS Descriptions (BSSDescriptSize as bytesLef) and the command
     *   response header (S_DS_GEN)
     */
    tlvBufSize = scanRespSize - (bytesLeft
                                 + sizeof(pScan->BSSDescriptSize)
                                 + sizeof(pScan->NumberOfSets)
                                 + S_DS_GEN);

    pTlv = (MrvlIEtypes_Data_t*)(pScan->BssDescAndTlvBuffer + bytesLeft);

    /* Search the TLV buffer space in the scan response for any valid TLVs */
    wlan_ret_802_11_scan_get_tlv_ptrs(pTlv, tlvBufSize, &pTsfTlv);

    /*
     *  Process each scan response returned (pScan->NumberOfSets).  Save
     *    the information in the newBssEntry and then insert into the
     *    driver scan table either as an update to an existing entry
     *    or as an addition at the end of the table
     */
    for (idx = 0; idx < pScan->NumberOfSets && bytesLeft; idx++) {
        /* Zero out the newBssEntry we are about to store info in */
        memset(&newBssEntry, 0x00, sizeof(newBssEntry));

        /* Process the data fields and IEs returned for this BSS */
        if ((InterpretBSSDescriptionWithIE(&newBssEntry,
                                           &pBssInfo,
                                           &bytesLeft) == WLAN_STATUS_SUCCESS)
            && CHECK_SSID_IS_VALID(&newBssEntry.Ssid)) {

            PRINTM(INFO, "SCAN_RESP: BSSID = %02x:%02x:%02x:%02x:%02x:%02x\n",
                   newBssEntry.MacAddress[0], newBssEntry.MacAddress[1],
                   newBssEntry.MacAddress[2], newBssEntry.MacAddress[3],
                   newBssEntry.MacAddress[4], newBssEntry.MacAddress[5]);

            /*
             * Search the scan table for the same bssid
             */
            for (bssIdx = 0; bssIdx < numInTable; bssIdx++) {
                if (memcmp(newBssEntry.MacAddress,
                           Adapter->ScanTable[bssIdx].MacAddress,
                           sizeof(newBssEntry.MacAddress)) == 0) {
                    /*
                     * If the SSID matches as well, it is a duplicate of
                     *   this entry.  Keep the bssIdx set to this
                     *   entry so we replace the old contents in the table
                     */
                    if ((newBssEntry.Ssid.SsidLength ==
                         Adapter->ScanTable[bssIdx].Ssid.SsidLength)
                        && (memcmp(newBssEntry.Ssid.Ssid,
                                   Adapter->ScanTable[bssIdx].Ssid.Ssid,
                                   newBssEntry.Ssid.SsidLength) == 0)) {
                        PRINTM(INFO, "SCAN_RESP: Duplicate of index: %d\n",
                               bssIdx);
                        break;
                    }
                }
            }
            /*
             * If the bssIdx is equal to the number of entries in the table,
             *   the new entry was not a duplicate; append it to the scan
             *   table
             */
            if (bssIdx == numInTable) {
                /* Range check the bssIdx, keep it limited to the last entry */
                if (bssIdx == MRVDRV_MAX_BSSID_LIST) {
                    bssIdx--;
                } else {
                    numInTable++;
                }
            }

            /*
             * If the TSF TLV was appended to the scan results, save the
             *   this entries TSF value in the networkTSF field.  The
             *   networkTSF is the firmware's TSF value at the time the
             *   beacon or probe response was received.
             */
            if (pTsfTlv) {
                memcpy(&tsfVal, &pTsfTlv->tsfTable[idx], sizeof(tsfVal));
                tsfVal = wlan_le64_to_cpu(tsfVal);

                memcpy(&newBssEntry.networkTSF,
                       &tsfVal,
                       sizeof(newBssEntry.networkTSF));
            }


            /* Copy the locally created newBssEntry to the scan table */
            memcpy(&Adapter->ScanTable[bssIdx],
                   &newBssEntry,
                   sizeof(Adapter->ScanTable[bssIdx]));

        } else {

            /* Error parsing/interpreting the scan response, skipped */
            PRINTM(INFO, "SCAN_RESP: "
                   "InterpretBSSDescriptionWithIE returned ERROR\n");
        }
    }

    PRINTM(INFO, "SCAN_RESP: Scanned %2d APs, %d valid, %d total\n",
           pScan->NumberOfSets, numInTable - Adapter->NumInScanTable,
           numInTable);

    /* Update the total number of BSSIDs in the scan table */
    Adapter->NumInScanTable = numInTable;

    LEAVE();
    return WLAN_STATUS_SUCCESS;
}

/**
 *  @brief scan network with specific ssid
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param req          A pointer to ifreq structure
 *
 *  @return             WLAN_STATUS_SUCCESS --success, otherwise fail
 */
int wlan_extscan_ioctl(wlan_private* priv, struct ifreq* req)
{
    struct WLAN_802_11_SSID Ext_Scan_SSID;
    union iwreq_data wrqu;

    ENTER();

    if (copy_from_user(&Ext_Scan_SSID, req->ifr_data,
                       sizeof(Ext_Scan_SSID))) {
        PRINTM(INFO, "copy of SSID for ext scan from user failed \n");
        LEAVE();
        return -EFAULT;
    }
    SendSpecificSSIDScan(priv, &Ext_Scan_SSID, TRUE);

    memset(&wrqu, 0, sizeof(union iwreq_data));
    wireless_send_event(priv->wlan_dev.netdev, SIOCGIWSCAN, &wrqu , NULL);

    LEAVE();
    return WLAN_STATUS_SUCCESS;
}


