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

	lbs_dbg_hex("rate1 (AP) rates:", tmp, sizeof(tmp));
	lbs_dbg_hex("rate2 (Card) rates:", rate2, rate2_size);
	lbs_dbg_hex("Common rates:", ptr, rate1_size);
	lbs_pr_debug(1, "Tx datarate is set to 0x%X\n", adapter->datarate);

	if (!adapter->is_datarate_auto) {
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

	if (adapter->inframode == wlan802_11infrastructure &&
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

	if (adapter->inframode == wlan802_11ibss &&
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
 *  @param pbssdesc  Pointer to the BSS descriptor to associate with.
 *
 *  @return          0-success, otherwise fail
 */
int wlan_associate(wlan_private * priv, struct bss_descriptor * pbssdesc)
{
	wlan_adapter *adapter = priv->adapter;
	int ret;

	ENTER();

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_authenticate,
				    0, cmd_option_waitforrsp,
				    0, pbssdesc->macaddress);

	if (ret) {
		LEAVE();
		return ret;
	}

	/* set preamble to firmware */
	if (adapter->capinfo.shortpreamble && pbssdesc->cap.shortpreamble)
		adapter->preamble = HostCmd_TYPE_SHORT_PREAMBLE;
	else 
		adapter->preamble = HostCmd_TYPE_LONG_PREAMBLE;

	libertas_set_radio_control(priv);

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_associate,
				    0, cmd_option_waitforrsp, 0, pbssdesc);

	LEAVE();
	return ret;
}

/**
 *  @brief Start an Adhoc Network
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param adhocssid    The ssid of the Adhoc Network
 *  @return             0--success, -1--fail
 */
int libertas_start_adhoc_network(wlan_private * priv, struct WLAN_802_11_SSID *adhocssid)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	adapter->adhoccreate = 1;

	if (!adapter->capinfo.shortpreamble) {
		lbs_pr_debug(1, "AdhocStart: Long preamble\n");
		adapter->preamble = HostCmd_TYPE_LONG_PREAMBLE;
	} else {
		lbs_pr_debug(1, "AdhocStart: Short preamble\n");
		adapter->preamble = HostCmd_TYPE_SHORT_PREAMBLE;
	}

	libertas_set_radio_control(priv);

	lbs_pr_debug(1, "Adhoc channel = %d\n", adapter->adhocchannel);
	lbs_pr_debug(1, "curbssparams.channel = %d\n",
	       adapter->curbssparams.channel);
	lbs_pr_debug(1, "curbssparams.band = %d\n", adapter->curbssparams.band);

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_ad_hoc_start,
				    0, cmd_option_waitforrsp, 0, adhocssid);

	return ret;
}

/**
 *  @brief Join an adhoc network found in a previous scan
 *
 *  @param priv         A pointer to wlan_private structure
 *  @param pbssdesc     Pointer to a BSS descriptor found in a previous scan
 *                      to attempt to join
 *
 *  @return             0--success, -1--fail
 */
int libertas_join_adhoc_network(wlan_private * priv, struct bss_descriptor * pbssdesc)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	lbs_pr_debug(1, "libertas_join_adhoc_network: CurBss.ssid =%s\n",
	       adapter->curbssparams.ssid.ssid);
	lbs_pr_debug(1, "libertas_join_adhoc_network: CurBss.ssid_len =%u\n",
	       adapter->curbssparams.ssid.ssidlength);
	lbs_pr_debug(1, "libertas_join_adhoc_network: ssid =%s\n", pbssdesc->ssid.ssid);
	lbs_pr_debug(1, "libertas_join_adhoc_network: ssid len =%u\n",
	       pbssdesc->ssid.ssidlength);

	/* check if the requested SSID is already joined */
	if (adapter->curbssparams.ssid.ssidlength
	    && !libertas_SSID_cmp(&pbssdesc->ssid, &adapter->curbssparams.ssid)
	    && (adapter->curbssparams.bssdescriptor.inframode ==
		wlan802_11ibss)) {

        lbs_pr_debug(1,
		       "ADHOC_J_CMD: New ad-hoc SSID is the same as current, "
		       "not attempting to re-join");

		return -1;
	}

	/*Use shortpreamble only when both creator and card supports
	   short preamble */
	if (!pbssdesc->cap.shortpreamble || !adapter->capinfo.shortpreamble) {
		lbs_pr_debug(1, "AdhocJoin: Long preamble\n");
		adapter->preamble = HostCmd_TYPE_LONG_PREAMBLE;
	} else {
		lbs_pr_debug(1, "AdhocJoin: Short preamble\n");
		adapter->preamble = HostCmd_TYPE_SHORT_PREAMBLE;
	}

	libertas_set_radio_control(priv);

	lbs_pr_debug(1, "curbssparams.channel = %d\n",
	       adapter->curbssparams.channel);
	lbs_pr_debug(1, "curbssparams.band = %c\n", adapter->curbssparams.band);

	adapter->adhoccreate = 0;

	ret = libertas_prepare_and_send_command(priv, cmd_802_11_ad_hoc_join,
				    0, cmd_option_waitforrsp,
				    OID_802_11_SSID, pbssdesc);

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
		if (adapter->inframode == wlan802_11infrastructure) {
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
						   adapter->inframode);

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
							   inframode);
				}

				if (i < 0) {
					/* If the BSSID could not be found, try just the SSID */
					i = libertas_find_SSID_in_list(adapter,
							   &adapter->
							   previousssid, NULL,
							   adapter->
							   inframode);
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
							   inframode);
				}

				if (i >= 0) {
					ret =
					    wlan_associate(priv,
							   &adapter->
							   scantable[i]);
				}
			}
		} else if (adapter->inframode == wlan802_11ibss) {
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
		if (adapter->inframode == wlan802_11infrastructure) {
			lbs_pr_debug(1, "Previous SSID = %s\n",
			       adapter->previousssid.ssid);
			memmove(&adapter->previousssid,
				&adapter->curbssparams.ssid,
				sizeof(struct WLAN_802_11_SSID));
			libertas_send_deauth(priv);

		} else if (adapter->inframode == wlan802_11ibss) {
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
	struct cmd_ds_802_11_authenticate *pauthenticate =
	    &cmd->params.auth;
	u8 *bssid = (u8 *) pdata_buf;

	cmd->command = cpu_to_le16(cmd_802_11_authenticate);
	cmd->size =
	    cpu_to_le16(sizeof(struct cmd_ds_802_11_authenticate)
			     + S_DS_GEN);

	pauthenticate->authtype = adapter->secinfo.authmode;
	memcpy(pauthenticate->macaddr, bssid, ETH_ALEN);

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
	struct bss_descriptor *pbssdesc;
	u8 *card_rates;
	u8 *pos;
	int card_rates_size;
	u16 tmpcap;
	struct MrvlIEtypes_ssidParamSet *ssid;
	struct MrvlIEtypes_phyparamset *phy;
	struct MrvlIEtypes_ssparamset *ss;
	struct MrvlIEtypes_ratesParamSet *rates;
	struct MrvlIEtypes_RsnParamSet *rsn;

	ENTER();

	pbssdesc = (struct bss_descriptor *) pdata_buf;
	pos = (u8 *) pAsso;

	if (!adapter) {
		ret = -1;
		goto done;
	}

	cmd->command = cpu_to_le16(cmd_802_11_associate);

	/* Save so we know which BSS Desc to use in the response handler */
	adapter->pattemptedbssdesc = pbssdesc;

	memcpy(pAsso->peerstaaddr,
	       pbssdesc->macaddress, sizeof(pAsso->peerstaaddr));
	pos += sizeof(pAsso->peerstaaddr);

	/* set the listen interval */
	pAsso->listeninterval = adapter->listeninterval;

	pos += sizeof(pAsso->capinfo);
	pos += sizeof(pAsso->listeninterval);
	pos += sizeof(pAsso->bcnperiod);
	pos += sizeof(pAsso->dtimperiod);

	ssid = (struct MrvlIEtypes_ssidParamSet *) pos;
	ssid->header.type = cpu_to_le16(TLV_TYPE_SSID);
	ssid->header.Len = pbssdesc->ssid.ssidlength;
	memcpy(ssid->ssid, pbssdesc->ssid.ssid, ssid->header.Len);
	pos += sizeof(ssid->header) + ssid->header.Len;
	ssid->header.Len = cpu_to_le16(ssid->header.Len);

	phy = (struct MrvlIEtypes_phyparamset *) pos;
	phy->header.type = cpu_to_le16(TLV_TYPE_PHY_DS);
	phy->header.Len = sizeof(phy->fh_ds.DsParamSet);
	memcpy(&phy->fh_ds.DsParamSet,
	       &pbssdesc->phyparamset.DsParamSet.currentchan,
	       sizeof(phy->fh_ds.DsParamSet));
	pos += sizeof(phy->header) + phy->header.Len;
	phy->header.Len = cpu_to_le16(phy->header.Len);

	ss = (struct MrvlIEtypes_ssparamset *) pos;
	ss->header.type = cpu_to_le16(TLV_TYPE_CF);
	ss->header.Len = sizeof(ss->cf_ibss.CfParamSet);
	pos += sizeof(ss->header) + ss->header.Len;
	ss->header.Len = cpu_to_le16(ss->header.Len);

	rates = (struct MrvlIEtypes_ratesParamSet *) pos;
	rates->header.type = cpu_to_le16(TLV_TYPE_RATES);

	memcpy(&rates->rates, &pbssdesc->libertas_supported_rates, WLAN_SUPPORTED_RATES);

	card_rates = libertas_supported_rates;
	card_rates_size = sizeof(libertas_supported_rates);

	if (get_common_rates(adapter, rates->rates, WLAN_SUPPORTED_RATES,
			     card_rates, card_rates_size)) {
		ret = -1;
		goto done;
	}

	rates->header.Len = min_t(size_t, strlen(rates->rates), WLAN_SUPPORTED_RATES);
	adapter->curbssparams.NumOfrates = rates->header.Len;

	pos += sizeof(rates->header) + rates->header.Len;
	rates->header.Len = cpu_to_le16(rates->header.Len);

	if (adapter->secinfo.WPAenabled || adapter->secinfo.WPA2enabled) {
		rsn = (struct MrvlIEtypes_RsnParamSet *) pos;
		rsn->header.type = (u16) adapter->wpa_ie[0];	/* WPA_IE or WPA2_IE */
		rsn->header.type = cpu_to_le16(rsn->header.type);
		rsn->header.Len = (u16) adapter->wpa_ie[1];
		memcpy(rsn->RsnIE, &adapter->wpa_ie[2], rsn->header.Len);
		lbs_dbg_hex("ASSOC_CMD: RSN IE", (u8 *) rsn,
			sizeof(rsn->header) + rsn->header.Len);
		pos += sizeof(rsn->header) + rsn->header.Len;
		rsn->header.Len = cpu_to_le16(rsn->header.Len);
	}

	/* update curbssparams */
	adapter->curbssparams.channel =
	    (pbssdesc->phyparamset.DsParamSet.currentchan);

	/* Copy the infra. association rates into Current BSS state structure */
	memcpy(&adapter->curbssparams.datarates, &rates->rates,
	       min_t(size_t, sizeof(adapter->curbssparams.datarates), rates->header.Len));

	lbs_pr_debug(1, "ASSOC_CMD: rates->header.Len = %d\n", rates->header.Len);

	/* set IBSS field */
	if (pbssdesc->inframode == wlan802_11infrastructure) {
#define CAPINFO_ESS_MODE 1
		pAsso->capinfo.Ess = CAPINFO_ESS_MODE;
	}

	if (libertas_parse_dnld_countryinfo_11d(priv)) {
		ret = -1;
		goto done;
	}

	cmd->size = cpu_to_le16((u16) (pos - (u8 *) pAsso) + S_DS_GEN);

	/* set the capability info at last */
	memcpy(&tmpcap, &pbssdesc->cap, sizeof(pAsso->capinfo));
	tmpcap &= CAPINFO_MASK;
	lbs_pr_debug(1, "ASSOC_CMD: tmpcap=%4X CAPINFO_MASK=%4X\n",
	       tmpcap, CAPINFO_MASK);
	tmpcap = cpu_to_le16(tmpcap);
	memcpy(&pAsso->capinfo, &tmpcap, sizeof(pAsso->capinfo));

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
	int cmdappendsize = 0;
	int i;
	u16 tmpcap;
	struct bss_descriptor *pbssdesc;

	ENTER();

	if (!adapter) {
		ret = -1;
		goto done;
	}

	cmd->command = cpu_to_le16(cmd_802_11_ad_hoc_start);

	pbssdesc = &adapter->curbssparams.bssdescriptor;
	adapter->pattemptedbssdesc = pbssdesc;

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

	memset(pbssdesc->ssid.ssid, 0, IW_ESSID_MAX_SIZE);
	memcpy(pbssdesc->ssid.ssid,
	       ((struct WLAN_802_11_SSID *)pssid)->ssid,
	       ((struct WLAN_802_11_SSID *)pssid)->ssidlength);

	pbssdesc->ssid.ssidlength =
	    ((struct WLAN_802_11_SSID *)pssid)->ssidlength;

	/* set the BSS type */
	adhs->bsstype = HostCmd_BSS_TYPE_IBSS;
	pbssdesc->inframode = wlan802_11ibss;
	adhs->beaconperiod = adapter->beaconperiod;

	/* set Physical param set */
#define DS_PARA_IE_ID   3
#define DS_PARA_IE_LEN  1

	adhs->phyparamset.DsParamSet.ElementId = DS_PARA_IE_ID;
	adhs->phyparamset.DsParamSet.Len = DS_PARA_IE_LEN;

	WARN_ON(!adapter->adhocchannel);

	lbs_pr_debug(1, "ADHOC_S_CMD: Creating ADHOC on channel %d\n",
	       adapter->adhocchannel);

	adapter->curbssparams.channel = adapter->adhocchannel;

	pbssdesc->channel = adapter->adhocchannel;
	adhs->phyparamset.DsParamSet.currentchan = adapter->adhocchannel;

	memcpy(&pbssdesc->phyparamset,
	       &adhs->phyparamset, sizeof(union IEEEtypes_phyparamset));

	/* set IBSS param set */
#define IBSS_PARA_IE_ID   6
#define IBSS_PARA_IE_LEN  2

	adhs->ssparamset.Ibssparamset.ElementId = IBSS_PARA_IE_ID;
	adhs->ssparamset.Ibssparamset.Len = IBSS_PARA_IE_LEN;
	adhs->ssparamset.Ibssparamset.atimwindow = adapter->atimwindow;
	memcpy(&pbssdesc->ssparamset,
	       &adhs->ssparamset, sizeof(union IEEEtypes_ssparamset));

	/* set capability info */
	adhs->cap.Ess = 0;
	adhs->cap.Ibss = 1;
	pbssdesc->cap.Ibss = 1;

	/* probedelay */
	adhs->probedelay = cpu_to_le16(HostCmd_SCAN_PROBE_DELAY_TIME);

	/* set up privacy in adapter->scantable[i] */
	if (adapter->secinfo.WEPstatus == wlan802_11WEPenabled) {

#define AD_HOC_CAP_PRIVACY_ON 1
		lbs_pr_debug(1, "ADHOC_S_CMD: WEPstatus set, Privacy to WEP\n");
		pbssdesc->Privacy = wlan802_11privfilter8021xWEP;
		adhs->cap.Privacy = AD_HOC_CAP_PRIVACY_ON;
	} else {
		lbs_pr_debug(1, "ADHOC_S_CMD: WEPstatus NOT set, Setting "
		       "Privacy to ACCEPT ALL\n");
		pbssdesc->Privacy = wlan802_11privfilteracceptall;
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

	adapter->curbssparams.NumOfrates = i;

	/* Copy the ad-hoc creating rates into Current BSS state structure */
	memcpy(&adapter->curbssparams.datarates,
	       &adhs->datarate, adapter->curbssparams.NumOfrates);

	lbs_pr_debug(1, "ADHOC_S_CMD: rates=%02x %02x %02x %02x \n",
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
			     + S_DS_GEN + cmdappendsize);

	memcpy(&tmpcap, &adhs->cap, sizeof(u16));
	tmpcap = cpu_to_le16(tmpcap);
	memcpy(&adhs->cap, &tmpcap, sizeof(u16));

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
	struct cmd_ds_802_11_ad_hoc_join *padhocjoin = &cmd->params.adj;
	struct bss_descriptor *pbssdesc = (struct bss_descriptor *) pdata_buf;
	int cmdappendsize = 0;
	int ret = 0;
	u8 *card_rates;
	int card_rates_size;
	u16 tmpcap;
	int i;

	ENTER();

	adapter->pattemptedbssdesc = pbssdesc;

	cmd->command = cpu_to_le16(cmd_802_11_ad_hoc_join);

	padhocjoin->bssdescriptor.bsstype = HostCmd_BSS_TYPE_IBSS;

	padhocjoin->bssdescriptor.beaconperiod = pbssdesc->beaconperiod;

	memcpy(&padhocjoin->bssdescriptor.BSSID,
	       &pbssdesc->macaddress, ETH_ALEN);

	memcpy(&padhocjoin->bssdescriptor.SSID,
	       &pbssdesc->ssid.ssid, pbssdesc->ssid.ssidlength);

	memcpy(&padhocjoin->bssdescriptor.phyparamset,
	       &pbssdesc->phyparamset, sizeof(union IEEEtypes_phyparamset));

	memcpy(&padhocjoin->bssdescriptor.ssparamset,
	       &pbssdesc->ssparamset, sizeof(union IEEEtypes_ssparamset));

	memcpy(&tmpcap, &pbssdesc->cap, sizeof(struct ieeetypes_capinfo));

	tmpcap &= CAPINFO_MASK;

	lbs_pr_debug(1, "ADHOC_J_CMD: tmpcap=%4X CAPINFO_MASK=%4X\n",
	       tmpcap, CAPINFO_MASK);
	memcpy(&padhocjoin->bssdescriptor.cap, &tmpcap,
	       sizeof(struct ieeetypes_capinfo));

	/* information on BSSID descriptor passed to FW */
    lbs_pr_debug(1,
	       "ADHOC_J_CMD: BSSID = %2x-%2x-%2x-%2x-%2x-%2x, SSID = %s\n",
	       padhocjoin->bssdescriptor.BSSID[0],
	       padhocjoin->bssdescriptor.BSSID[1],
	       padhocjoin->bssdescriptor.BSSID[2],
	       padhocjoin->bssdescriptor.BSSID[3],
	       padhocjoin->bssdescriptor.BSSID[4],
	       padhocjoin->bssdescriptor.BSSID[5],
	       padhocjoin->bssdescriptor.SSID);

	lbs_pr_debug(1, "ADHOC_J_CMD: Data Rate = %x\n",
	       (u32) padhocjoin->bssdescriptor.datarates);

	/* failtimeout */
	padhocjoin->failtimeout = cpu_to_le16(MRVDRV_ASSOCIATION_TIME_OUT);

	/* probedelay */
	padhocjoin->probedelay =
	    cpu_to_le16(HostCmd_SCAN_PROBE_DELAY_TIME);

	/* Copy Data rates from the rates recorded in scan response */
	memset(padhocjoin->bssdescriptor.datarates, 0,
	       sizeof(padhocjoin->bssdescriptor.datarates));
	memcpy(padhocjoin->bssdescriptor.datarates, pbssdesc->datarates,
	       min(sizeof(padhocjoin->bssdescriptor.datarates),
		   sizeof(pbssdesc->datarates)));

	card_rates = libertas_supported_rates;
	card_rates_size = sizeof(libertas_supported_rates);

	adapter->curbssparams.channel = pbssdesc->channel;

	if (get_common_rates(adapter, padhocjoin->bssdescriptor.datarates,
			     sizeof(padhocjoin->bssdescriptor.datarates),
			     card_rates, card_rates_size)) {
		lbs_pr_debug(1, "ADHOC_J_CMD: get_common_rates returns error.\n");
		ret = -1;
		goto done;
	}

	/* Find the last non zero */
	for (i = 0; i < sizeof(padhocjoin->bssdescriptor.datarates)
	     && padhocjoin->bssdescriptor.datarates[i]; i++) ;

	adapter->curbssparams.NumOfrates = i;

	/*
	 * Copy the adhoc joining rates to Current BSS State structure
	 */
	memcpy(adapter->curbssparams.datarates,
	       padhocjoin->bssdescriptor.datarates,
	       adapter->curbssparams.NumOfrates);

	padhocjoin->bssdescriptor.ssparamset.Ibssparamset.atimwindow =
	    cpu_to_le16(pbssdesc->ATIMWindow);

	if (adapter->secinfo.WEPstatus == wlan802_11WEPenabled) {
		padhocjoin->bssdescriptor.cap.Privacy = AD_HOC_CAP_PRIVACY_ON;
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
			     + S_DS_GEN + cmdappendsize);

	memcpy(&tmpcap, &padhocjoin->bssdescriptor.cap,
	       sizeof(struct ieeetypes_capinfo));
	tmpcap = cpu_to_le16(tmpcap);

	memcpy(&padhocjoin->bssdescriptor.cap,
	       &tmpcap, sizeof(struct ieeetypes_capinfo));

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
	struct IEEEtypes_AssocRsp *passocrsp;
	struct bss_descriptor *pbssdesc;

	ENTER();

	passocrsp = (struct IEEEtypes_AssocRsp *) & resp->params;

	if (passocrsp->statusCode) {

		libertas_mac_event_disconnected(priv);

        lbs_pr_debug(1,
		       "ASSOC_RESP: Association failed, status code = %d\n",
		       passocrsp->statusCode);

		ret = -1;
		goto done;
	}

	lbs_dbg_hex("ASSOC_RESP:", (void *)&resp->params,
		le16_to_cpu(resp->size) - S_DS_GEN);

	/* Send a Media Connected event, according to the Spec */
	adapter->connect_status = libertas_connected;

	/* Set the attempted BSSID Index to current */
	pbssdesc = adapter->pattemptedbssdesc;

	lbs_pr_debug(1, "ASSOC_RESP: %s\n", pbssdesc->ssid.ssid);

	/* Set the new SSID to current SSID */
	memcpy(&adapter->curbssparams.ssid,
	       &pbssdesc->ssid, sizeof(struct WLAN_802_11_SSID));

	/* Set the new BSSID (AP's MAC address) to current BSSID */
	memcpy(adapter->curbssparams.bssid,
	       pbssdesc->macaddress, ETH_ALEN);

	/* Make a copy of current BSSID descriptor */
	memcpy(&adapter->curbssparams.bssdescriptor,
	       pbssdesc, sizeof(struct bss_descriptor));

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
	struct bss_descriptor *pbssdesc;

	ENTER();

	pAdHocresult = &resp->params.result;

	lbs_pr_debug(1, "ADHOC_S_RESP: size = %d\n", le16_to_cpu(resp->size));
	lbs_pr_debug(1, "ADHOC_S_RESP: command = %x\n", command);
	lbs_pr_debug(1, "ADHOC_S_RESP: result = %x\n", result);

	pbssdesc = adapter->pattemptedbssdesc;

	/*
	 * Join result code 0 --> SUCCESS
	 */
	if (result) {
		lbs_pr_debug(1, "ADHOC_RESP failed\n");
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
	lbs_pr_debug(1, "ADHOC_J_RESP  %s\n", pbssdesc->ssid.ssid);

	/* Send a Media Connected event, according to the Spec */
	adapter->connect_status = libertas_connected;

	if (command == HostCmd_RET_802_11_AD_HOC_START) {
		/* Update the created network descriptor with the new BSSID */
		memcpy(pbssdesc->macaddress,
		       pAdHocresult->BSSID, ETH_ALEN);
	} else {

		/* Make a copy of current BSSID descriptor, only needed for join since
		 *   the current descriptor is already being used for adhoc start
		 */
		memmove(&adapter->curbssparams.bssdescriptor,
			pbssdesc, sizeof(struct bss_descriptor));
	}

	/* Set the BSSID from the joined/started descriptor */
	memcpy(&adapter->curbssparams.bssid,
	       pbssdesc->macaddress, ETH_ALEN);

	/* Set the new SSID to current SSID */
	memcpy(&adapter->curbssparams.ssid,
	       &pbssdesc->ssid, sizeof(struct WLAN_802_11_SSID));

	netif_carrier_on(priv->wlan_dev.netdev);
	netif_wake_queue(priv->wlan_dev.netdev);

	memset(&wrqu, 0, sizeof(wrqu));
	memcpy(wrqu.ap_addr.sa_data, adapter->curbssparams.bssid, ETH_ALEN);
	wrqu.ap_addr.sa_family = ARPHRD_ETHER;
	wireless_send_event(priv->wlan_dev.netdev, SIOCGIWAP, &wrqu, NULL);

	lbs_pr_debug(1, "ADHOC_RESP: - Joined/Started Ad Hoc\n");
	lbs_pr_debug(1, "ADHOC_RESP: channel = %d\n", adapter->adhocchannel);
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
