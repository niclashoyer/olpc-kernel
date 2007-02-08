/** 
  *  Functions implementing wlan infrastructure and adhoc join routines,
  *  IOCTL handlers as well as command preperation and response routines
  *  for sending adhoc start, adhoc join, and association commands
  *  to the firmware.
  */
#include <linux/netdevice.h>
#include <linux/if_arp.h>
#include <linux/wireless.h>

#include <net/iw_handler.h>

#include "host.h"
#include "decl.h"
#include "join.h"
#include "dev.h"

/**
 *  @brief This function finds out the common rates between rate1 and rate2.
 *
 * It will fill common rates in rate1 as output if found.
 *
 * NOTE: Setting the MSB of the basic rates need to be taken
 *   care, either before or after calling this function
 *
 *  @param adapter     A pointer to wlan_adapter structure
 *  @param rate1       the buffer which keeps input and output
 *  @param rate1_size  the size of rate1 buffer
 *  @param rate2       the buffer which keeps rate2
 *  @param rate2_size  the size of rate2 buffer.
 *
 *  @return            0 or -1
 */
static int get_common_rates(wlan_adapter * adapter, u8 * rate1,
			    int rate1_size, u8 * rate2, int rate2_size)
{
	u8 *ptr = rate1;
	int ret = 0;
	u8 tmp[30];
	int i;

	memset(&tmp, 0, sizeof(tmp));
	memcpy(&tmp, rate1, min_t(size_t, rate1_size, sizeof(tmp)));
	memset(rate1, 0, rate1_size);

	/* Mask the top bit of the original values */
	for (i = 0; tmp[i] && i < sizeof(tmp); i++)
		tmp[i] &= 0x7F;

	for (i = 0; rate2[i] && i < rate2_size; i++) {
		/* Check for Card Rate in tmp, excluding the top bit */
		if (strchr(tmp, rate2[i] & 0x7F)) {
			/* values match, so copy the Card Rate to rate1 */
			*rate1++ = rate2[i];
		}
	}

	lbs_dbg_hex("rate1 (AP) Rates:", tmp, sizeof(tmp));
	lbs_dbg_hex("rate2 (Card) Rates:", rate2, rate2_size);
	lbs_dbg_hex("Common Rates:", ptr, rate1_size);
	lbs_pr_debug(1, "Tx datarate is set to 0x%X\n", adapter->datarate);

	if (!adapter->Is_datarate_Auto) {
		while (*ptr) {
			if ((*ptr & 0x7f) == adapter->datarate) {
				ret = 0;
				goto done;
			}
			ptr++;
		}
		lbs_pr_alert( "Previously set fixed data rate %#x isn't "
		       "compatible with the network.\n", adapter->datarate);

		ret = -1;
		goto done;
	}

	ret = 0;
done:
	return ret;
}

int libertas_send_deauth(wlan_private * priv)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	if (adapter->InfrastructureMode == wlan802_11infrastructure &&
	    adapter->connect_status == libertas_connected)
		ret = libertas_send_deauthentication(priv);
	else
		ret = -ENOTSUPP;

	return ret;
}

int libertas_do_adhocstop_ioctl(wlan_private * priv)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	if (adapter->InfrastructureMode == wlan802_11ibss &&
	    adapter->connect_status == libertas_connected)
		ret = libertas_stop_adhoc_network(priv);
	else 
		ret = -ENOTSUPP;

	return ret;
}

/**
 *  @brief Associate to a specific BSS discovered in a scan
 *
 *  @param priv      A pointer to wlan_private structure
 *  @param pBSSDesc  Pointer to the BSS descriptor to associate with.
 *
 *  @return          0-success, otherwise fail
 */
int wlan_associate(wlan_private * priv, struct bss_descriptor * pBSSDesc)
{
	wlan_adapter *adapter = priv->adapter;
	int ret;

	ENTER();

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_authenticate,
				    0, cmd_option_waitforrsp,
				    0, pBSSDesc->macaddress);

	if (ret) {
		LEAVE();
		return ret;
	}

	/* set preamble to firmware */
	if (adapter->capInfo.ShortPreamble && pBSSDesc->cap.ShortPreamble)
		adapter->Preamble = HostCmd_TYPE_SHORT_PREAMBLE;
	else 
		adapter->Preamble = HostCmd_TYPE_LONG_PREAMBLE;

	libertas_set_radio_control(priv);

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_associate,
				    0, cmd_option_waitforrsp, 0, pBSSDesc);

	LEAVE();
	return ret;
}

/**
 *  @brief Start an Adhoc Network
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param AdhocSSID    The ssid of the Adhoc Network
 *  @return             0--success, -1--fail
 */
int libertas_start_adhoc_network(wlan_private * priv, struct WLAN_802_11_SSID *AdhocSSID)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	adapter->AdhocCreate = 1;

	if (!adapter->capInfo.ShortPreamble) {
		lbs_pr_debug(1, "AdhocStart: Long Preamble\n");
		adapter->Preamble = HostCmd_TYPE_LONG_PREAMBLE;
	} else {
		lbs_pr_debug(1, "AdhocStart: Short Preamble\n");
		adapter->Preamble = HostCmd_TYPE_SHORT_PREAMBLE;
	}

	libertas_set_radio_control(priv);

	lbs_pr_debug(1, "Adhoc channel = %d\n", adapter->Adhocchannel);
	lbs_pr_debug(1, "curbssparams.channel = %d\n",
	       adapter->curbssparams.channel);
	lbs_pr_debug(1, "curbssparams.band = %d\n", adapter->curbssparams.band);

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_ad_hoc_start,
				    0, cmd_option_waitforrsp, 0, AdhocSSID);

	return ret;
}

/**
 *  @brief Join an adhoc network found in a previous scan
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param pBSSDesc     Pointer to a BSS descriptor found in a previous scan
 *                      to attempt to join
 *
 *  @return             0--success, -1--fail
 */
int libertas_join_adhoc_network(wlan_private * priv, struct bss_descriptor * pBSSDesc)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	lbs_pr_debug(1, "libertas_join_adhoc_network: CurBss.ssid =%s\n",
	       adapter->curbssparams.ssid.ssid);
	lbs_pr_debug(1, "libertas_join_adhoc_network: CurBss.ssid_len =%u\n",
	       adapter->curbssparams.ssid.ssidlength);
	lbs_pr_debug(1, "libertas_join_adhoc_network: ssid =%s\n", pBSSDesc->ssid.ssid);
	lbs_pr_debug(1, "libertas_join_adhoc_network: ssid len =%u\n",
	       pBSSDesc->ssid.ssidlength);

	/* check if the requested SSID is already joined */
	if (adapter->curbssparams.ssid.ssidlength
	    && !libertas_SSID_cmp(&pBSSDesc->ssid, &adapter->curbssparams.ssid)
	    && (adapter->curbssparams.bssdescriptor.InfrastructureMode ==
		wlan802_11ibss)) {

        lbs_pr_debug(1,
		       "ADHOC_J_CMD: New ad-hoc SSID is the same as current, "
		       "not attempting to re-join");

		return -1;
	}

	/*Use ShortPreamble only when both creator and card supports
	   short preamble */
	if (!pBSSDesc->cap.ShortPreamble || !adapter->capInfo.ShortPreamble) {
		lbs_pr_debug(1, "AdhocJoin: Long Preamble\n");
		adapter->Preamble = HostCmd_TYPE_LONG_PREAMBLE;
	} else {
		lbs_pr_debug(1, "AdhocJoin: Short Preamble\n");
		adapter->Preamble = HostCmd_TYPE_SHORT_PREAMBLE;
	}

	libertas_set_radio_control(priv);

	lbs_pr_debug(1, "curbssparams.channel = %d\n",
	       adapter->curbssparams.channel);
	lbs_pr_debug(1, "curbssparams.band = %c\n", adapter->curbssparams.band);

	adapter->AdhocCreate = 0;

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_ad_hoc_join,
				    0, cmd_option_waitforrsp,
				    OID_802_11_SSID, pBSSDesc);

	return ret;
}

int libertas_stop_adhoc_network(wlan_private * priv)
{
	return libertas_prepare_and_send_command(priv, cmd_802_11_ad_hoc_stop,
				     0, cmd_option_waitforrsp, 0, NULL);
}

/**
 *  @brief Send Deauthentication Request
 *
 *  @param priv      A pointer to wlan_private structure
 *  @return          0--success, -1--fail
 */
int libertas_send_deauthentication(wlan_private * priv)
{
	return libertas_prepare_and_send_command(priv, cmd_802_11_deauthenticate,
				     0, cmd_option_waitforrsp, 0, NULL);
}

/**
 *  @brief Set Idle Off
 *
 *  @param priv         A pointer to wlan_private structure
 *  @return             0 --success, otherwise fail
 */
int libertas_idle_off(wlan_private * priv)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;
	const u8 zeromac[] = { 0, 0, 0, 0, 0, 0 };
	int i;

	ENTER();

	if (adapter->connect_status == libertas_disconnected) {
		if (adapter->InfrastructureMode == wlan802_11infrastructure) {
			if (memcmp(adapter->previousbssid, zeromac,
				   sizeof(zeromac)) != 0) {

				lbs_pr_debug(1, "Previous SSID = %s\n",
				       adapter->previousssid.ssid);
				lbs_pr_debug(1, "Previous BSSID = "
				       "%02x:%02x:%02x:%02x:%02x:%02x:\n",
				       adapter->previousbssid[0],
				       adapter->previousbssid[1],
				       adapter->previousbssid[2],
				       adapter->previousbssid[3],
				       adapter->previousbssid[4],
				       adapter->previousbssid[5]);

				i = libertas_find_SSID_in_list(adapter,
						   &adapter->previousssid,
						   adapter->previousbssid,
						   adapter->InfrastructureMode);

				if (i < 0) {
					libertas_send_specific_BSSID_scan(priv,
							      adapter->
							      previousbssid,
							      1);
					i = libertas_find_SSID_in_list(adapter,
							   &adapter->
							   previousssid,
							   adapter->
							   previousbssid,
							   adapter->
							   InfrastructureMode);
				}

				if (i < 0) {
					/* If the BSSID could not be found, try just the SSID */
					i = libertas_find_SSID_in_list(adapter,
							   &adapter->
							   previousssid, NULL,
							   adapter->
							   InfrastructureMode);
				}

				if (i < 0) {
					libertas_send_specific_SSID_scan(priv,
							     &adapter->
							     previousssid,
							     1);
					i = libertas_find_SSID_in_list(adapter,
							   &adapter->
							   previousssid, NULL,
							   adapter->
							   InfrastructureMode);
				}

				if (i >= 0) {
					ret =
					    wlan_associate(priv,
							   &adapter->
							   scantable[i]);
				}
			}
		} else if (adapter->InfrastructureMode == wlan802_11ibss) {
			ret = libertas_prepare_and_send_command(priv,
						    cmd_802_11_ad_hoc_start,
						    0,
						    cmd_option_waitforrsp,
						    0, &adapter->previousssid);
		}
	}
	/* else it is connected */

	lbs_pr_debug(1, "\nwlanidle is off");
	LEAVE();
	return ret;
}

/**
 *  @brief Set Idle On
 *
 *  @param priv         A pointer to wlan_private structure
 *  @return             0 --success, otherwise fail
 */
int libertas_idle_on(wlan_private * priv)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	if (adapter->connect_status == libertas_connected) {
		if (adapter->InfrastructureMode == wlan802_11infrastructure) {
			lbs_pr_debug(1, "Previous SSID = %s\n",
			       adapter->previousssid.ssid);
			memmove(&adapter->previousssid,
				&adapter->curbssparams.ssid,
				sizeof(struct WLAN_802_11_SSID));
			libertas_send_deauth(priv);

		} else if (adapter->InfrastructureMode == wlan802_11ibss) {
			ret = libertas_stop_adhoc_network(priv);
		}

	}

	lbs_pr_debug(1, "\nwlanidle is on");

	return ret;
}

/**
 *  @brief This function prepares command of authenticate.
 *
 *  @param priv      A pointer to wlan_private structure
 *  @param cmd       A pointer to cmd_ds_command structure
 *  @param pdata_buf Void cast of pointer to a BSSID to authenticate with
 *
 *  @return         0 or -1
 */
int libertas_cmd_80211_authenticate(wlan_private * priv,
				 struct cmd_ds_command *cmd,
				 void *pdata_buf)
{
	wlan_adapter *adapter = priv->adapter;
	struct cmd_ds_802_11_authenticate *pAuthenticate =
	    &cmd->params.auth;
	u8 *bssid = (u8 *) pdata_buf;

	cmd->command = cpu_to_le16(cmd_802_11_authenticate);
	cmd->size =
	    cpu_to_le16(sizeof(struct cmd_ds_802_11_authenticate)
			     + S_DS_GEN);

	pAuthenticate->authtype = adapter->secinfo.AuthenticationMode;
	memcpy(pAuthenticate->macaddr, bssid, ETH_ALEN);

	lbs_pr_debug(1, "AUTH_CMD: Bssid is : %x:%x:%x:%x:%x:%x\n",
	       bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);

	return 0;
}

int libertas_cmd_80211_deauthenticate(wlan_private * priv,
				   struct cmd_ds_command *cmd)
{
	wlan_adapter *adapter = priv->adapter;
	struct cmd_ds_802_11_deauthenticate *dauth = &cmd->params.deauth;

	ENTER();

	cmd->command = cpu_to_le16(cmd_802_11_deauthenticate);
	cmd->size =
	    cpu_to_le16(sizeof(struct cmd_ds_802_11_deauthenticate) +
			     S_DS_GEN);

	/* set AP MAC address */
	memmove(dauth->macaddr, adapter->curbssparams.bssid,
		ETH_ALEN);

	/* Reason code 3 = Station is leaving */
#define REASON_CODE_STA_LEAVING 3
	dauth->reasoncode = cpu_to_le16(REASON_CODE_STA_LEAVING);

	LEAVE();
	return 0;
}

int libertas_cmd_80211_associate(wlan_private * priv,
			      struct cmd_ds_command *cmd, void *pdata_buf)
{
	wlan_adapter *adapter = priv->adapter;
	struct cmd_ds_802_11_associate *pAsso = &cmd->params.associate;
	int ret = 0;
	struct bss_descriptor *pBSSDesc;
	u8 *card_rates;
	u8 *pos;
	int card_rates_size;
	u16 Tmpcap;
	struct MrvlIEtypes_ssidParamSet *ssid;
	struct MrvlIEtypes_phyparamset *phy;
	struct MrvlIEtypes_ssparamset *ss;
	struct MrvlIEtypes_RatesParamSet *rates;
	struct MrvlIEtypes_RsnParamSet *rsn;

	ENTER();

	pBSSDesc = (struct bss_descriptor *) pdata_buf;
	pos = (u8 *) pAsso;

	if (!adapter) {
		ret = -1;
		goto done;
	}

	cmd->command = cpu_to_le16(cmd_802_11_associate);

	/* Save so we know which BSS Desc to use in the response handler */
	adapter->pAttemptedBSSDesc = pBSSDesc;

	memcpy(pAsso->peerstaaddr,
	       pBSSDesc->macaddress, sizeof(pAsso->peerstaaddr));
	pos += sizeof(pAsso->peerstaaddr);

	/* set the listen interval */
	pAsso->listeninterval = adapter->listeninterval;

	pos += sizeof(pAsso->capinfo);
	pos += sizeof(pAsso->listeninterval);
	pos += sizeof(pAsso->bcnperiod);
	pos += sizeof(pAsso->dtimperiod);

	ssid = (struct MrvlIEtypes_ssidParamSet *) pos;
	ssid->Header.type = cpu_to_le16(TLV_TYPE_SSID);
	ssid->Header.Len = pBSSDesc->ssid.ssidlength;
	memcpy(ssid->ssid, pBSSDesc->ssid.ssid, ssid->Header.Len);
	pos += sizeof(ssid->Header) + ssid->Header.Len;
	ssid->Header.Len = cpu_to_le16(ssid->Header.Len);

	phy = (struct MrvlIEtypes_phyparamset *) pos;
	phy->Header.type = cpu_to_le16(TLV_TYPE_PHY_DS);
	phy->Header.Len = sizeof(phy->fh_ds.DsParamSet);
	memcpy(&phy->fh_ds.DsParamSet,
	       &pBSSDesc->phyparamset.DsParamSet.CurrentChan,
	       sizeof(phy->fh_ds.DsParamSet));
	pos += sizeof(phy->Header) + phy->Header.Len;
	phy->Header.Len = cpu_to_le16(phy->Header.Len);

	ss = (struct MrvlIEtypes_ssparamset *) pos;
	ss->Header.type = cpu_to_le16(TLV_TYPE_CF);
	ss->Header.Len = sizeof(ss->cf_ibss.CfParamSet);
	pos += sizeof(ss->Header) + ss->Header.Len;
	ss->Header.Len = cpu_to_le16(ss->Header.Len);

	rates = (struct MrvlIEtypes_RatesParamSet *) pos;
	rates->Header.type = cpu_to_le16(TLV_TYPE_RATES);

	memcpy(&rates->Rates, &pBSSDesc->libertas_supported_rates, WLAN_SUPPORTED_RATES);

	card_rates = libertas_supported_rates;
	card_rates_size = sizeof(libertas_supported_rates);

	if (get_common_rates(adapter, rates->Rates, WLAN_SUPPORTED_RATES,
			     card_rates, card_rates_size)) {
		ret = -1;
		goto done;
	}

	rates->Header.Len = min_t(size_t, strlen(rates->Rates), WLAN_SUPPORTED_RATES);
	adapter->curbssparams.NumOfRates = rates->Header.Len;

	pos += sizeof(rates->Header) + rates->Header.Len;
	rates->Header.Len = cpu_to_le16(rates->Header.Len);

	if (adapter->secinfo.WPAenabled || adapter->secinfo.WPA2enabled) {
		rsn = (struct MrvlIEtypes_RsnParamSet *) pos;
		rsn->Header.type = (u16) adapter->wpa_ie[0];	/* WPA_IE or WPA2_IE */
		rsn->Header.type = cpu_to_le16(rsn->Header.type);
		rsn->Header.Len = (u16) adapter->wpa_ie[1];
		memcpy(rsn->RsnIE, &adapter->wpa_ie[2], rsn->Header.Len);
		lbs_dbg_hex("ASSOC_CMD: RSN IE", (u8 *) rsn,
			sizeof(rsn->Header) + rsn->Header.Len);
		pos += sizeof(rsn->Header) + rsn->Header.Len;
		rsn->Header.Len = cpu_to_le16(rsn->Header.Len);
	}

	/* update curbssparams */
	adapter->curbssparams.channel =
	    (pBSSDesc->phyparamset.DsParamSet.CurrentChan);

	/* Copy the infra. association rates into Current BSS state structure */
	memcpy(&adapter->curbssparams.datarates, &rates->Rates,
	       min_t(size_t, sizeof(adapter->curbssparams.datarates), rates->Header.Len));

	lbs_pr_debug(1, "ASSOC_CMD: rates->Header.Len = %d\n", rates->Header.Len);

	/* set IBSS field */
	if (pBSSDesc->InfrastructureMode == wlan802_11infrastructure) {
#define CAPINFO_ESS_MODE 1
		pAsso->capinfo.Ess = CAPINFO_ESS_MODE;
	}

	if (libertas_parse_dnld_countryinfo_11d(priv)) {
		ret = -1;
		goto done;
	}

	cmd->size = cpu_to_le16((u16) (pos - (u8 *) pAsso) + S_DS_GEN);

	/* set the capability info at last */
	memcpy(&Tmpcap, &pBSSDesc->cap, sizeof(pAsso->capinfo));
	Tmpcap &= CAPINFO_MASK;
	lbs_pr_debug(1, "ASSOC_CMD: Tmpcap=%4X CAPINFO_MASK=%4X\n",
	       Tmpcap, CAPINFO_MASK);
	Tmpcap = cpu_to_le16(Tmpcap);
	memcpy(&pAsso->capinfo, &Tmpcap, sizeof(pAsso->capinfo));

      done:
	LEAVE();
	return ret;
}

int libertas_cmd_80211_ad_hoc_start(wlan_private * priv,
				 struct cmd_ds_command *cmd, void *pssid)
{
	wlan_adapter *adapter = priv->adapter;
	struct cmd_ds_802_11_ad_hoc_start *adhs = &cmd->params.ads;
	int ret = 0;
	int cmdAppendsize = 0;
	int i;
	u16 Tmpcap;
	struct bss_descriptor *pBSSDesc;

	ENTER();

	if (!adapter) {
		ret = -1;
		goto done;
	}

	cmd->command = cpu_to_le16(cmd_802_11_ad_hoc_start);

	pBSSDesc = &adapter->curbssparams.bssdescriptor;
	adapter->pAttemptedBSSDesc = pBSSDesc;

	/*
	 * Fill in the parameters for 2 data structures:
	 *   1. cmd_ds_802_11_ad_hoc_start command
	 *   2. adapter->scantable[i]
	 *
	 * Driver will fill up SSID, bsstype,IBSS param, Physical Param,
	 *   probe delay, and cap info.
	 *
	 * Firmware will fill up beacon period, DTIM, Basic rates
	 *   and operational rates.
	 */

	memset(adhs->SSID, 0, IW_ESSID_MAX_SIZE);

	memcpy(adhs->SSID, ((struct WLAN_802_11_SSID *)pssid)->ssid,
	       ((struct WLAN_802_11_SSID *)pssid)->ssidlength);

	lbs_pr_debug(1, "ADHOC_S_CMD: SSID = %s\n", adhs->SSID);

	memset(pBSSDesc->ssid.ssid, 0, IW_ESSID_MAX_SIZE);
	memcpy(pBSSDesc->ssid.ssid,
	       ((struct WLAN_802_11_SSID *)pssid)->ssid,
	       ((struct WLAN_802_11_SSID *)pssid)->ssidlength);

	pBSSDesc->ssid.ssidlength =
	    ((struct WLAN_802_11_SSID *)pssid)->ssidlength;

	/* set the BSS type */
	adhs->bsstype = HostCmd_BSS_TYPE_IBSS;
	pBSSDesc->InfrastructureMode = wlan802_11ibss;
	adhs->beaconperiod = adapter->beaconperiod;

	/* set Physical param set */
#define DS_PARA_IE_ID   3
#define DS_PARA_IE_LEN  1

	adhs->phyparamset.DsParamSet.ElementId = DS_PARA_IE_ID;
	adhs->phyparamset.DsParamSet.Len = DS_PARA_IE_LEN;

	WARN_ON(!adapter->Adhocchannel);

	lbs_pr_debug(1, "ADHOC_S_CMD: Creating ADHOC on channel %d\n",
	       adapter->Adhocchannel);

	adapter->curbssparams.channel = adapter->Adhocchannel;

	pBSSDesc->channel = adapter->Adhocchannel;
	adhs->phyparamset.DsParamSet.CurrentChan = adapter->Adhocchannel;

	memcpy(&pBSSDesc->phyparamset,
	       &adhs->phyparamset, sizeof(union IEEEtypes_phyparamset));

	/* set IBSS param set */
#define IBSS_PARA_IE_ID   6
#define IBSS_PARA_IE_LEN  2

	adhs->ssparamset.IbssParamSet.ElementId = IBSS_PARA_IE_ID;
	adhs->ssparamset.IbssParamSet.Len = IBSS_PARA_IE_LEN;
	adhs->ssparamset.IbssParamSet.AtimWindow = adapter->AtimWindow;
	memcpy(&pBSSDesc->ssparamset,
	       &adhs->ssparamset, sizeof(union IEEEtypes_ssparamset));

	/* set capability info */
	adhs->cap.Ess = 0;
	adhs->cap.Ibss = 1;
	pBSSDesc->cap.Ibss = 1;

	/* probedelay */
	adhs->probedelay = cpu_to_le16(HostCmd_SCAN_PROBE_DELAY_TIME);

	/* set up privacy in adapter->scantable[i] */
	if (adapter->secinfo.WEPstatus == wlan802_11WEPenabled) {

#define AD_HOC_CAP_PRIVACY_ON 1
		lbs_pr_debug(1, "ADHOC_S_CMD: WEPstatus set, Privacy to WEP\n");
		pBSSDesc->Privacy = wlan802_11privfilter8021xWEP;
		adhs->cap.Privacy = AD_HOC_CAP_PRIVACY_ON;
	} else {
		lbs_pr_debug(1, "ADHOC_S_CMD: WEPstatus NOT set, Setting "
		       "Privacy to ACCEPT ALL\n");
		pBSSDesc->Privacy = wlan802_11privfilteracceptall;
	}

	memset(adhs->datarate, 0, sizeof(adhs->datarate));

	if (adapter->adhoc_grate_enabled) {
		memcpy(adhs->datarate, libertas_adhoc_rates_g,
		       min(sizeof(adhs->datarate), sizeof(libertas_adhoc_rates_g)));
	} else {
		memcpy(adhs->datarate, libertas_adhoc_rates_b,
		       min(sizeof(adhs->datarate), sizeof(libertas_adhoc_rates_b)));
	}

	/* Find the last non zero */
	for (i = 0; i < sizeof(adhs->datarate) && adhs->datarate[i]; i++) ;

	adapter->curbssparams.NumOfRates = i;

	/* Copy the ad-hoc creating rates into Current BSS state structure */
	memcpy(&adapter->curbssparams.datarates,
	       &adhs->datarate, adapter->curbssparams.NumOfRates);

	lbs_pr_debug(1, "ADHOC_S_CMD: Rates=%02x %02x %02x %02x \n",
	       adhs->datarate[0], adhs->datarate[1],
	       adhs->datarate[2], adhs->datarate[3]);

	lbs_pr_debug(1, "ADHOC_S_CMD: AD HOC Start command is ready\n");

	if (libertas_create_dnld_countryinfo_11d(priv)) {
		lbs_pr_debug(1, "ADHOC_S_CMD: dnld_countryinfo_11d failed\n");
		ret = -1;
		goto done;
	}

	cmd->size =
	    cpu_to_le16(sizeof(struct cmd_ds_802_11_ad_hoc_start)
			     + S_DS_GEN + cmdAppendsize);

	memcpy(&Tmpcap, &adhs->cap, sizeof(u16));
	Tmpcap = cpu_to_le16(Tmpcap);
	memcpy(&adhs->cap, &Tmpcap, sizeof(u16));

	ret = 0;
done:
	LEAVE();
	return ret;
}

int libertas_cmd_80211_ad_hoc_stop(wlan_private * priv,
				struct cmd_ds_command *cmd)
{
	cmd->command = cpu_to_le16(cmd_802_11_ad_hoc_stop);
	cmd->size = cpu_to_le16(S_DS_GEN);

	return 0;
}

int libertas_cmd_80211_ad_hoc_join(wlan_private * priv,
				struct cmd_ds_command *cmd, void *pdata_buf)
{
	wlan_adapter *adapter = priv->adapter;
	struct cmd_ds_802_11_ad_hoc_join *pAdHocJoin = &cmd->params.adj;
	struct bss_descriptor *pBSSDesc = (struct bss_descriptor *) pdata_buf;
	int cmdAppendsize = 0;
	int ret = 0;
	u8 *card_rates;
	int card_rates_size;
	u16 Tmpcap;
	int i;

	ENTER();

	adapter->pAttemptedBSSDesc = pBSSDesc;

	cmd->command = cpu_to_le16(cmd_802_11_ad_hoc_join);

	pAdHocJoin->bssdescriptor.bsstype = HostCmd_BSS_TYPE_IBSS;

	pAdHocJoin->bssdescriptor.beaconperiod = pBSSDesc->beaconperiod;

	memcpy(&pAdHocJoin->bssdescriptor.BSSID,
	       &pBSSDesc->macaddress, ETH_ALEN);

	memcpy(&pAdHocJoin->bssdescriptor.SSID,
	       &pBSSDesc->ssid.ssid, pBSSDesc->ssid.ssidlength);

	memcpy(&pAdHocJoin->bssdescriptor.phyparamset,
	       &pBSSDesc->phyparamset, sizeof(union IEEEtypes_phyparamset));

	memcpy(&pAdHocJoin->bssdescriptor.ssparamset,
	       &pBSSDesc->ssparamset, sizeof(union IEEEtypes_ssparamset));

	memcpy(&Tmpcap, &pBSSDesc->cap, sizeof(struct ieeetypes_capinfo));

	Tmpcap &= CAPINFO_MASK;

	lbs_pr_debug(1, "ADHOC_J_CMD: Tmpcap=%4X CAPINFO_MASK=%4X\n",
	       Tmpcap, CAPINFO_MASK);
	memcpy(&pAdHocJoin->bssdescriptor.cap, &Tmpcap,
	       sizeof(struct ieeetypes_capinfo));

	/* information on BSSID descriptor passed to FW */
    lbs_pr_debug(1,
	       "ADHOC_J_CMD: BSSID = %2x-%2x-%2x-%2x-%2x-%2x, SSID = %s\n",
	       pAdHocJoin->bssdescriptor.BSSID[0],
	       pAdHocJoin->bssdescriptor.BSSID[1],
	       pAdHocJoin->bssdescriptor.BSSID[2],
	       pAdHocJoin->bssdescriptor.BSSID[3],
	       pAdHocJoin->bssdescriptor.BSSID[4],
	       pAdHocJoin->bssdescriptor.BSSID[5],
	       pAdHocJoin->bssdescriptor.SSID);

	lbs_pr_debug(1, "ADHOC_J_CMD: Data Rate = %x\n",
	       (u32) pAdHocJoin->bssdescriptor.datarates);

	/* failtimeout */
	pAdHocJoin->failtimeout = cpu_to_le16(MRVDRV_ASSOCIATION_TIME_OUT);

	/* probedelay */
	pAdHocJoin->probedelay =
	    cpu_to_le16(HostCmd_SCAN_PROBE_DELAY_TIME);

	/* Copy Data Rates from the Rates recorded in scan response */
	memset(pAdHocJoin->bssdescriptor.datarates, 0,
	       sizeof(pAdHocJoin->bssdescriptor.datarates));
	memcpy(pAdHocJoin->bssdescriptor.datarates, pBSSDesc->datarates,
	       min(sizeof(pAdHocJoin->bssdescriptor.datarates),
		   sizeof(pBSSDesc->datarates)));

	card_rates = libertas_supported_rates;
	card_rates_size = sizeof(libertas_supported_rates);

	adapter->curbssparams.channel = pBSSDesc->channel;

	if (get_common_rates(adapter, pAdHocJoin->bssdescriptor.datarates,
			     sizeof(pAdHocJoin->bssdescriptor.datarates),
			     card_rates, card_rates_size)) {
		lbs_pr_debug(1, "ADHOC_J_CMD: get_common_rates returns error.\n");
		ret = -1;
		goto done;
	}

	/* Find the last non zero */
	for (i = 0; i < sizeof(pAdHocJoin->bssdescriptor.datarates)
	     && pAdHocJoin->bssdescriptor.datarates[i]; i++) ;

	adapter->curbssparams.NumOfRates = i;

	/*
	 * Copy the adhoc joining rates to Current BSS State structure
	 */
	memcpy(adapter->curbssparams.datarates,
	       pAdHocJoin->bssdescriptor.datarates,
	       adapter->curbssparams.NumOfRates);

	pAdHocJoin->bssdescriptor.ssparamset.IbssParamSet.AtimWindow =
	    cpu_to_le16(pBSSDesc->ATIMWindow);

	if (adapter->secinfo.WEPstatus == wlan802_11WEPenabled) {
		pAdHocJoin->bssdescriptor.cap.Privacy = AD_HOC_CAP_PRIVACY_ON;
	}

	if (adapter->psmode == wlan802_11powermodemax_psp) {
		/* wake up first */
		enum WLAN_802_11_POWER_MODE Localpsmode;

		Localpsmode = wlan802_11powermodecam;
		ret = libertas_prepare_and_send_command(priv,
					    cmd_802_11_ps_mode,
					    HostCmd_ACT_SET,
					    0, 0, &Localpsmode);

		if (ret) {
			ret = -1;
			goto done;
		}
	}

	if (libertas_parse_dnld_countryinfo_11d(priv)) {
		ret = -1;
		goto done;
	}

	cmd->size =
	    cpu_to_le16(sizeof(struct cmd_ds_802_11_ad_hoc_join)
			     + S_DS_GEN + cmdAppendsize);

	memcpy(&Tmpcap, &pAdHocJoin->bssdescriptor.cap,
	       sizeof(struct ieeetypes_capinfo));
	Tmpcap = cpu_to_le16(Tmpcap);

	memcpy(&pAdHocJoin->bssdescriptor.cap,
	       &Tmpcap, sizeof(struct ieeetypes_capinfo));

      done:
	LEAVE();
	return ret;
}

int libertas_ret_80211_associate(wlan_private * priv,
			      struct cmd_ds_command *resp)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;
	union iwreq_data wrqu;
	struct IEEEtypes_AssocRsp *pAssocRsp;
	struct bss_descriptor *pBSSDesc;

	ENTER();

	pAssocRsp = (struct IEEEtypes_AssocRsp *) & resp->params;

	if (pAssocRsp->statusCode) {

		libertas_mac_event_disconnected(priv);

        lbs_pr_debug(1,
		       "ASSOC_RESP: Association Failed, status code = %d\n",
		       pAssocRsp->statusCode);

		ret = -1;
		goto done;
	}

	lbs_dbg_hex("ASSOC_RESP:", (void *)&resp->params,
		le16_to_cpu(resp->size) - S_DS_GEN);

	/* Send a Media Connected event, according to the Spec */
	adapter->connect_status = libertas_connected;

	/* Set the attempted BSSID Index to current */
	pBSSDesc = adapter->pAttemptedBSSDesc;

	lbs_pr_debug(1, "ASSOC_RESP: %s\n", pBSSDesc->ssid.ssid);

	/* Set the new SSID to current SSID */
	memcpy(&adapter->curbssparams.ssid,
	       &pBSSDesc->ssid, sizeof(struct WLAN_802_11_SSID));

	/* Set the new BSSID (AP's MAC address) to current BSSID */
	memcpy(adapter->curbssparams.bssid,
	       pBSSDesc->macaddress, ETH_ALEN);

	/* Make a copy of current BSSID descriptor */
	memcpy(&adapter->curbssparams.bssdescriptor,
	       pBSSDesc, sizeof(struct bss_descriptor));

	lbs_pr_debug(1, "ASSOC_RESP: CurrentPacketFilter is %x\n",
	       adapter->CurrentPacketFilter);

	adapter->SNR[TYPE_RXPD][TYPE_AVG] = 0;
	adapter->NF[TYPE_RXPD][TYPE_AVG] = 0;

	memset(adapter->rawSNR, 0x00, sizeof(adapter->rawSNR));
	memset(adapter->rawNF, 0x00, sizeof(adapter->rawNF));
	adapter->nextSNRNF = 0;
	adapter->numSNRNF = 0;

	netif_carrier_on(priv->wlan_dev.netdev);
	netif_wake_queue(priv->wlan_dev.netdev);

	lbs_pr_debug(1, "ASSOC_RESP: Associated \n");

	memcpy(wrqu.ap_addr.sa_data, adapter->curbssparams.bssid, ETH_ALEN);
	wrqu.ap_addr.sa_family = ARPHRD_ETHER;
	wireless_send_event(priv->wlan_dev.netdev, SIOCGIWAP, &wrqu, NULL);

      done:
	LEAVE();
	return ret;
}

int libertas_ret_80211_disassociate(wlan_private * priv,
				 struct cmd_ds_command *resp)
{
	ENTER();

	libertas_mac_event_disconnected(priv);

	LEAVE();
	return 0;
}

int libertas_ret_80211_ad_hoc_start(wlan_private * priv,
				 struct cmd_ds_command *resp)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;
	u16 command = le16_to_cpu(resp->command);
	u16 result = le16_to_cpu(resp->result);
	struct cmd_ds_802_11_ad_hoc_result *pAdHocresult;
	union iwreq_data wrqu;
	struct bss_descriptor *pBSSDesc;

	ENTER();

	pAdHocresult = &resp->params.result;

	lbs_pr_debug(1, "ADHOC_S_RESP: size = %d\n", le16_to_cpu(resp->size));
	lbs_pr_debug(1, "ADHOC_S_RESP: command = %x\n", command);
	lbs_pr_debug(1, "ADHOC_S_RESP: result = %x\n", result);

	pBSSDesc = adapter->pAttemptedBSSDesc;

	/*
	 * Join result code 0 --> SUCCESS
	 */
	if (result) {
		lbs_pr_debug(1, "ADHOC_RESP Failed\n");
		if (adapter->connect_status == libertas_connected) {
			libertas_mac_event_disconnected(priv);
		}

		memset(&adapter->curbssparams.bssdescriptor,
		       0x00, sizeof(adapter->curbssparams.bssdescriptor));

		LEAVE();
		return -1;
	}

	/*
	 * Now the join cmd should be successful
	 * If BSSID has changed use SSID to compare instead of BSSID
	 */
	lbs_pr_debug(1, "ADHOC_J_RESP  %s\n", pBSSDesc->ssid.ssid);

	/* Send a Media Connected event, according to the Spec */
	adapter->connect_status = libertas_connected;

	if (command == HostCmd_RET_802_11_AD_HOC_START) {
		/* Update the created network descriptor with the new BSSID */
		memcpy(pBSSDesc->macaddress,
		       pAdHocresult->BSSID, ETH_ALEN);
	} else {

		/* Make a copy of current BSSID descriptor, only needed for join since
		 *   the current descriptor is already being used for adhoc start
		 */
		memmove(&adapter->curbssparams.bssdescriptor,
			pBSSDesc, sizeof(struct bss_descriptor));
	}

	/* Set the BSSID from the joined/started descriptor */
	memcpy(&adapter->curbssparams.bssid,
	       pBSSDesc->macaddress, ETH_ALEN);

	/* Set the new SSID to current SSID */
	memcpy(&adapter->curbssparams.ssid,
	       &pBSSDesc->ssid, sizeof(struct WLAN_802_11_SSID));

	netif_carrier_on(priv->wlan_dev.netdev);
	netif_wake_queue(priv->wlan_dev.netdev);

	memset(&wrqu, 0, sizeof(wrqu));
	memcpy(wrqu.ap_addr.sa_data, adapter->curbssparams.bssid, ETH_ALEN);
	wrqu.ap_addr.sa_family = ARPHRD_ETHER;
	wireless_send_event(priv->wlan_dev.netdev, SIOCGIWAP, &wrqu, NULL);

	lbs_pr_debug(1, "ADHOC_RESP: - Joined/Started Ad Hoc\n");
	lbs_pr_debug(1, "ADHOC_RESP: channel = %d\n", adapter->Adhocchannel);
	lbs_pr_debug(1, "ADHOC_RESP: BSSID = %02x:%02x:%02x:%02x:%02x:%02x\n",
	       pAdHocresult->BSSID[0], pAdHocresult->BSSID[1],
	       pAdHocresult->BSSID[2], pAdHocresult->BSSID[3],
	       pAdHocresult->BSSID[4], pAdHocresult->BSSID[5]);

	LEAVE();
	return ret;
}

int libertas_ret_80211_ad_hoc_stop(wlan_private * priv,
				struct cmd_ds_command *resp)
{
	ENTER();

	libertas_mac_event_disconnected(priv);

	LEAVE();
	return 0;
}
