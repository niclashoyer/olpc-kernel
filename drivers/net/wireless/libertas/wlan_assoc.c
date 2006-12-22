/* Copyright (C) 2006, Red Hat, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include <linux/bitops.h>
#include <net/ieee80211.h>

#include "wlan_assoc.h"
#include "wlan_join.h"
#include "wlan_decl.h"
#include "hostcmd.h"
#include "host.h"


static const u8 bssid_any[ETH_ALEN] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static const u8 bssid_off[ETH_ALEN] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

static int assoc_helper_essid(wlan_private *priv,
                              struct assoc_request * assoc_req)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;
	int i;

	ENTER();

	dprintk(1, "New SSID requested: %s\n", assoc_req->ssid.Ssid);
	if (assoc_req->mode == Wlan802_11Infrastructure) {
		if (adapter->Prescan) {
			libertas_send_specific_SSID_scan(priv, &assoc_req->ssid, 1);
		}

		i = libertas_find_SSID_in_list(adapter, &assoc_req->ssid,
				NULL, Wlan802_11Infrastructure);
		if (i >= 0) {
			dprintk(1,
			       "SSID found in scan list ... associating...\n");

			ret = wlan_associate(priv, &adapter->ScanTable[i]);
			if (ret == 0) {
				memcpy(&assoc_req->bssid,
				       &adapter->ScanTable[i].MacAddress,
				       ETH_ALEN);
			}
		} else {
			dprintk(1, "SSID '%s' not found; cannot associate\n",
				assoc_req->ssid.Ssid);
		}
	} else if (assoc_req->mode == Wlan802_11IBSS) {
		/* Scan for the network, do not save previous results.  Stale
		 *   scan data will cause us to join a non-existant adhoc network
		 */
		libertas_send_specific_SSID_scan(priv, &assoc_req->ssid, 0);

		/* Search for the requested SSID in the scan table */
		i = libertas_find_SSID_in_list(adapter, &assoc_req->ssid, NULL,
				Wlan802_11IBSS);
		if (i >= 0) {
			dprintk(1, "SSID found at %d in List, so join\n", ret);
			libertas_join_adhoc_network(priv, &adapter->ScanTable[i]);
		} else {
			/* else send START command */
			dprintk(1, "SSID not found in list, so creating adhoc"
				" with SSID '%s'\n", assoc_req->ssid.Ssid);
			libertas_start_adhoc_network(priv, &assoc_req->ssid);
		}
		memcpy(&assoc_req->bssid, &adapter->CurrentAddr, ETH_ALEN);
	}

	LEAVE();
	return ret;
}


static int assoc_helper_bssid(wlan_private *priv,
                              struct assoc_request * assoc_req)
{
	wlan_adapter *adapter = priv->adapter;
	int i, ret = 0;

	ENTER();

	dprintk(1, "ASSOC: WAP: BSSID = " MAC_FMT "\n",
		MAC_ARG(assoc_req->bssid));

	/* Search for index position in list for requested MAC */
	i = libertas_find_BSSID_in_list(adapter, assoc_req->bssid,
			    assoc_req->mode);
	if (i < 0) {
		dprintk(1, "ASSOC: WAP: BSSID " MAC_FMT " not found, "
			"cannot associate.\n", MAC_ARG(assoc_req->bssid));
		goto out;
	}

	if (assoc_req->mode == Wlan802_11Infrastructure) {
		ret = wlan_associate(priv, &adapter->ScanTable[i]);
		dprintk(1, "ASSOC: return from wlan_associate(bssd) was %d\n", ret);
	} else if (assoc_req->mode == Wlan802_11IBSS) {
		libertas_join_adhoc_network(priv, &adapter->ScanTable[i]);
	}
	memcpy(&assoc_req->ssid, &adapter->ScanTable[i].Ssid,
		sizeof(struct WLAN_802_11_SSID));

out:
	LEAVE();
	return ret;
}


static int assoc_helper_associate(wlan_private *priv,
                                  struct assoc_request * assoc_req)
{
	int ret = 0, done = 0;

	/* If we're given and 'any' BSSID, try associating based on SSID */

	if (test_bit(ASSOC_FLAG_BSSID, &assoc_req->flags)) {
		if (memcmp(bssid_any, assoc_req->bssid, ETH_ALEN)
		    && memcmp(bssid_off, assoc_req->bssid, ETH_ALEN)) {
			ret = assoc_helper_bssid(priv, assoc_req);
			done = 1;
			if (ret) {
				dprintk(1, "ASSOC: bssid: ret = %d\n", ret);
			}
		}
	}

	if (!done && test_bit(ASSOC_FLAG_SSID, &assoc_req->flags)) {
		ret = assoc_helper_essid(priv, assoc_req);
		if (ret) {
			dprintk(1, "ASSOC: bssid: ret = %d\n", ret);
		}
	}

	return ret;
}


static int assoc_helper_mode(wlan_private *priv,
                             struct assoc_request * assoc_req)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	ENTER();

	if (assoc_req->mode == adapter->InfrastructureMode) {
		LEAVE();
		return 0;
	}

	if (assoc_req->mode == Wlan802_11Infrastructure) {
		if (adapter->PSState != PS_STATE_FULL_POWER)
			libertas_ps_wakeup(priv, HostCmd_OPTION_WAITFORRSP);
		adapter->PSMode = Wlan802_11PowerModeCAM;
	}

	adapter->InfrastructureMode = assoc_req->mode;
	ret = libertas_prepare_and_send_command(priv,
				    HostCmd_CMD_802_11_SNMP_MIB,
				    0, HostCmd_OPTION_WAITFORRSP,
				    OID_802_11_INFRASTRUCTURE_MODE,
				    (void *) assoc_req->mode);

	LEAVE();
	return ret;
}


static int assoc_helper_wep_keys(wlan_private *priv,
                                 struct assoc_request * assoc_req)
{
	wlan_adapter *adapter = priv->adapter;
	int i;
	int ret = 0;

	ENTER();

	/* Set or remove WEP keys */
	if (   assoc_req->wep_keys[0].len
	    || assoc_req->wep_keys[1].len
	    || assoc_req->wep_keys[2].len
	    || assoc_req->wep_keys[3].len) {
		ret = libertas_prepare_and_send_command(priv,
					    HostCmd_CMD_802_11_SET_WEP,
					    HostCmd_ACT_ADD,
					    HostCmd_OPTION_WAITFORRSP,
					    0, assoc_req);
	} else {
		ret = libertas_prepare_and_send_command(priv,
					    HostCmd_CMD_802_11_SET_WEP,
					    HostCmd_ACT_REMOVE,
					    HostCmd_OPTION_WAITFORRSP,
					    0, NULL);
	}

	if (ret)
		goto out;

	/* Enable/disable the MAC's WEP packet filter */
	if (assoc_req->secinfo.WEPStatus == Wlan802_11WEPEnabled)
		adapter->CurrentPacketFilter |= HostCmd_ACT_MAC_WEP_ENABLE;
	else
		adapter->CurrentPacketFilter &= ~HostCmd_ACT_MAC_WEP_ENABLE;
	ret = libertas_set_mac_packet_filter(priv);
	if (ret)
		goto out;

	mutex_lock(&adapter->lock);

	/* Copy WEP keys into adapter wep key fields */
	for (i = 0; i < 4; i++) {
		memcpy(&adapter->wep_keys[i], &assoc_req->wep_keys[i],
			sizeof(struct WLAN_802_11_KEY));
	}
	adapter->wep_tx_keyidx = assoc_req->wep_tx_keyidx;

	mutex_unlock(&adapter->lock);

out:
	LEAVE();
	return ret;
}

static int assoc_helper_secinfo(wlan_private *priv,
                                struct assoc_request * assoc_req)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	ENTER();

	memcpy(&adapter->SecInfo, &assoc_req->secinfo,
		sizeof(struct wlan_802_11_security));

	ret = libertas_set_mac_packet_filter(priv);

	LEAVE();
	return ret;
}


static int assoc_helper_wpa_keys(wlan_private *priv,
                                 struct assoc_request * assoc_req)
{
	int ret = 0;

	ENTER();

	/* Enable/Disable RSN */
	ret = libertas_prepare_and_send_command(priv,
				    HostCmd_CMD_802_11_ENABLE_RSN,
				    HostCmd_ACT_SET,
				    HostCmd_OPTION_WAITFORRSP,
				    0, assoc_req);
	if (ret)
		goto out;

	ret = libertas_prepare_and_send_command(priv,
				    HostCmd_CMD_802_11_KEY_MATERIAL,
				    HostCmd_ACT_SET,
				    HostCmd_OPTION_WAITFORRSP,
				    0, assoc_req);

out:
	LEAVE();
	return ret;
}


static int assoc_helper_wpa_ie(wlan_private *priv,
                               struct assoc_request * assoc_req)
{
	wlan_adapter *adapter = priv->adapter;
	int ret = 0;

	ENTER();

	if (assoc_req->secinfo.WPAEnabled || assoc_req->secinfo.WPA2Enabled) {
		memcpy(&adapter->Wpa_ie, &assoc_req->wpa_ie, assoc_req->wpa_ie_len);
		adapter->Wpa_ie_len = assoc_req->wpa_ie_len;
	} else {
		memset(&adapter->Wpa_ie, 0, MAX_WPA_IE_LEN);
		adapter->Wpa_ie_len = 0;
	}

	LEAVE();
	return ret;
}


static int should_deauth_infrastructure(wlan_adapter *adapter,
                                        struct assoc_request * assoc_req)
{
	if (adapter->MediaConnectStatus != WlanMediaStateConnected)
		return 0;

	if (test_bit(ASSOC_FLAG_SSID, &assoc_req->flags)) {
		dprintk(1, "Deauthenticating due to new SSID in "
			" configuration request.\n");
		return 1;
	}

	if (test_bit(ASSOC_FLAG_SECINFO, &assoc_req->flags)) {
		if (adapter->SecInfo.AuthenticationMode != 
		    assoc_req->secinfo.AuthenticationMode) {
			dprintk(1, "Deauthenticating due to updated security "
				"info in configuration request.\n");
			return 1;
		}
	}

	if (test_bit(ASSOC_FLAG_BSSID, &assoc_req->flags)) {
		dprintk(1, "Deauthenticating due to new BSSID in "
			" configuration request.\n");
		return 1;
	}

	/* FIXME: deal with 'auto' mode somehow */
	if (test_bit(ASSOC_FLAG_MODE, &assoc_req->flags)) {
		if (assoc_req->mode != Wlan802_11Infrastructure)
			return 1;
	}

	return 0;
}


static int should_stop_adhoc(wlan_adapter *adapter,
                             struct assoc_request * assoc_req)
{
	if (adapter->MediaConnectStatus != WlanMediaStateConnected)
		return 0;

	if (adapter->CurBssParams.ssid.SsidLength != assoc_req->ssid.SsidLength)
		return 1;
	if (memcmp(adapter->CurBssParams.ssid.Ssid, assoc_req->ssid.Ssid,
			sizeof(struct WLAN_802_11_SSID)))
		return 1;

	/* FIXME: deal with 'auto' mode somehow */
	if (test_bit(ASSOC_FLAG_MODE, &assoc_req->flags)) {
		if (assoc_req->mode != Wlan802_11IBSS)
			return 1;
	}

	return 0;
}


void wlan_association_worker(void *user_data)
{
	struct net_device *dev = (struct net_device *) user_data;
	wlan_private *priv = dev->priv;
	wlan_adapter *adapter = priv->adapter;
	struct assoc_request * assoc_req = NULL;
	int ret = 0;
	int find_any_ssid = 0;

	ENTER();

	mutex_lock(&adapter->lock);
	assoc_req = adapter->assoc_req;
	adapter->assoc_req = NULL;
	mutex_unlock(&adapter->lock);

	if (!assoc_req) {
		LEAVE();
		return;
	}

	dprintk(1, "ASSOC: starting new association request: flags = 0x%lX\n",
		assoc_req->flags);

	/* If 'any' SSID was specified, find an SSID to associate with */
	if (test_bit(ASSOC_FLAG_SSID, &assoc_req->flags)
	    && !assoc_req->ssid.SsidLength)
		find_any_ssid = 1;

	/* But don't use 'any' SSID if there's a valid locked BSSID to use */
	if (test_bit(ASSOC_FLAG_BSSID, &assoc_req->flags)) {
		if (memcmp(&assoc_req->bssid, bssid_any, ETH_ALEN)
		    && memcmp(&assoc_req->bssid, bssid_off, ETH_ALEN))
			find_any_ssid = 0;
	}

	if (find_any_ssid) {
		enum WLAN_802_11_NETWORK_INFRASTRUCTURE new_mode;

		ret = libertas_find_best_network_SSID(priv, &assoc_req->ssid,
				assoc_req->mode, &new_mode);
		if (ret) {
			dprintk(1, "Could not find best network\n");
			ret = -ENETUNREACH;
			goto out;
		}

		/* Ensure we switch to the mode of the AP */
		if (assoc_req->mode == Wlan802_11AutoUnknown) {
			set_bit(ASSOC_FLAG_MODE, &assoc_req->flags);
			assoc_req->mode = new_mode;
		}
	}

	/* 
	 * Check if the attributes being changing require deauthentication
	 * from the currently associated infrastructure access point.
	 */
	if (adapter->InfrastructureMode == Wlan802_11Infrastructure) {
		if (should_deauth_infrastructure(adapter, assoc_req)) {
			ret = libertas_send_deauthentication(priv);
			if (ret) {
				dprintk(1, "Deauthentication due to new "
					"configuration request failed: %d\n",
					ret);
			}
		}
	} else if (adapter->InfrastructureMode == Wlan802_11IBSS) {
		if (should_stop_adhoc(adapter, assoc_req)) {
			ret = libertas_stop_adhoc_network(priv);
			if (ret) {
				dprintk(1, "Teardown of AdHoc network due to "
					"new configuration request failed: %d\n",
					ret);
			}

		}
	}

	/* Send the various configuration bits to the firmware */
	if (test_bit(ASSOC_FLAG_MODE, &assoc_req->flags)) {
		ret = assoc_helper_mode(priv, assoc_req);
		if (ret) {
dprintk(1, "ASSOC(:%d) mode: ret = %d\n", __LINE__, ret);
			goto out;
		}
	}

	if (   test_bit(ASSOC_FLAG_WEP_KEYS, &assoc_req->flags)
	    || test_bit(ASSOC_FLAG_WEP_TX_KEYIDX, &assoc_req->flags)) {
		ret = assoc_helper_wep_keys(priv, assoc_req);
		if (ret) {
dprintk(1, "ASSOC(:%d) wep_keys: ret = %d\n", __LINE__, ret);
			goto out;
		}
	}

	if (test_bit(ASSOC_FLAG_SECINFO, &assoc_req->flags)) {
		ret = assoc_helper_secinfo(priv, assoc_req);
		if (ret) {
dprintk(1, "ASSOC(:%d) secinfo: ret = %d\n", __LINE__, ret);
			goto out;
		}
	}

	if (test_bit(ASSOC_FLAG_WPA_IE, &assoc_req->flags)) {
		ret = assoc_helper_wpa_ie(priv, assoc_req);
		if (ret) {
dprintk(1, "ASSOC(:%d) wpa_ie: ret = %d\n", __LINE__, ret);
			goto out;
		}
	}

	if (test_bit(ASSOC_FLAG_WPA_MCAST_KEY, &assoc_req->flags)
	    || test_bit(ASSOC_FLAG_WPA_UCAST_KEY, &assoc_req->flags)) {
		ret = assoc_helper_wpa_keys(priv, assoc_req);
		if (ret) {
dprintk(1, "ASSOC(:%d) wpa_keys: ret = %d\n", __LINE__, ret);
			goto out;
		}
	}

	/* SSID/BSSID should be the _last_ config option set, because they
	 * trigger the association attempt.
	 */
	if (test_bit(ASSOC_FLAG_BSSID, &assoc_req->flags)
	    || test_bit(ASSOC_FLAG_SSID, &assoc_req->flags)) {
		int success = 1;

		ret = assoc_helper_associate(priv, assoc_req);
		if (ret) {
			dprintk(1, "ASSOC: association attempt unsuccessful: %d\n",
				ret);
			success = 0;
		}

		if (adapter->MediaConnectStatus != WlanMediaStateConnected) {
			dprintk(1, "ASSOC: assoication attempt unsuccessful, "
				"not connected.\n");
			success = 0;
		}

		if (success) {
			dprintk(1, "ASSOC: association attempt successful. "
				"Associated to '%s' (" MAC_FMT ")\n",
				assoc_req->ssid.Ssid, MAC_ARG(assoc_req->bssid));
			libertas_prepare_and_send_command(priv,
				HostCmd_CMD_802_11_RSSI,
				0, HostCmd_OPTION_WAITFORRSP, 0, NULL);

			libertas_prepare_and_send_command(priv,
				HostCmd_CMD_802_11_GET_LOG,
				0, HostCmd_OPTION_WAITFORRSP, 0, NULL);
		} else {
			
			ret = WLAN_STATUS_FAILURE;
		}
	}

out:
	if (ret) {
		dprintk(1, "ASSOC: reconfiguration attempt unsuccessful: %d\n",
			ret);
	}
	kfree(assoc_req);
	LEAVE();
}


/*
 * Caller MUST hold any necessary locks
 */
struct assoc_request * wlan_get_association_request(wlan_adapter *adapter)
{
	struct assoc_request * assoc_req;

	if (!adapter->assoc_req) {
		adapter->assoc_req = kzalloc(sizeof(struct assoc_request), GFP_KERNEL);
		if (!adapter->assoc_req) {
			printk(KERN_INFO "Not enough memory to allocate association"
				" request!\n");
			return NULL;
		}
	}

	/* Copy current configuration attributes to the association request,
	 * but don't overwrite any that are already set.
	 */
	assoc_req = adapter->assoc_req;
	if (!test_bit(ASSOC_FLAG_SSID, &assoc_req->flags)) {
		memcpy(&assoc_req->ssid, adapter->CurBssParams.ssid.Ssid,
			adapter->CurBssParams.ssid.SsidLength);
	}

	if (!test_bit(ASSOC_FLAG_CHANNEL, &assoc_req->flags))
		assoc_req->channel = adapter->CurBssParams.channel;

	if (!test_bit(ASSOC_FLAG_MODE, &assoc_req->flags))
		assoc_req->mode = adapter->InfrastructureMode;

	if (!test_bit(ASSOC_FLAG_BSSID, &assoc_req->flags)) {
		memcpy(&assoc_req->bssid, adapter->CurBssParams.bssid,
			ETH_ALEN);
	}

	if (!test_bit(ASSOC_FLAG_WEP_KEYS, &assoc_req->flags)) {
		int i;
		for (i = 0; i < 4; i++) {
			memcpy(&assoc_req->wep_keys[i], &adapter->wep_keys[i],
				sizeof(struct WLAN_802_11_KEY));
		}
	}

	if (!test_bit(ASSOC_FLAG_WEP_TX_KEYIDX, &assoc_req->flags))
		assoc_req->wep_tx_keyidx = adapter->wep_tx_keyidx;

	if (!test_bit(ASSOC_FLAG_WPA_MCAST_KEY, &assoc_req->flags)) {
		memcpy(&assoc_req->wpa_mcast_key, &adapter->wpa_mcast_key,
			sizeof(struct WLAN_802_11_KEY));
	}

	if (!test_bit(ASSOC_FLAG_WPA_UCAST_KEY, &assoc_req->flags)) {
		memcpy(&assoc_req->wpa_unicast_key, &adapter->wpa_unicast_key,
			sizeof(struct WLAN_802_11_KEY));
	}

	if (!test_bit(ASSOC_FLAG_SECINFO, &assoc_req->flags)) {
		memcpy(&assoc_req->secinfo, &adapter->SecInfo,
			sizeof(struct wlan_802_11_security));
	}

	if (!test_bit(ASSOC_FLAG_WPA_IE, &assoc_req->flags)) {
		memcpy(&assoc_req->wpa_ie, &adapter->Wpa_ie,
			MAX_WPA_IE_LEN);
		assoc_req->wpa_ie_len = adapter->Wpa_ie_len;
	}

	return assoc_req;
}


