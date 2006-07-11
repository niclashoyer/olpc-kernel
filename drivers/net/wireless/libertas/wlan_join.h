/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil -*- */
/* vi: set expandtab shiftwidth=4 tabstop=4 textwidth=78: */

/** @file wlan_join.h
  *
  * @brief Interface for the wlan infrastructure and adhoc join routines
  *
  * Driver interface functions and type declarations for the join module
  *   implemented in wlan_join.c.  Process all start/join requests for
  *   both adhoc and infrastructure networks
  *
  * @sa wlan_join.c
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
Change Log:
    01/11/06: Initial revision. Match new scan code, relocate related functions

************************************************************/

#ifndef _WLAN_JOIN_H
#define _WLAN_JOIN_H

#include "wlan_defs.h"

//! Size of buffer allocated to store the association response from firmware
#define MRVDRV_ASSOC_RSP_BUF_SIZE 500

struct HostCmd_DS_COMMAND;
extern int libertas_cmd_80211_authenticate(wlan_private * priv,
					struct HostCmd_DS_COMMAND *cmd,
					void *pdata_buf);
extern int libertas_cmd_80211_ad_hoc_join(wlan_private * priv,
				       struct HostCmd_DS_COMMAND *cmd,
				       void *pdata_buf);
extern int libertas_cmd_80211_ad_hoc_stop(wlan_private * priv,
				       struct HostCmd_DS_COMMAND *cmd);
extern int libertas_cmd_80211_ad_hoc_start(wlan_private * priv,
					struct HostCmd_DS_COMMAND *cmd,
					void *pssid);
extern int libertas_cmd_80211_deauthenticate(wlan_private * priv,
					  struct HostCmd_DS_COMMAND *cmd);
extern int libertas_cmd_80211_associate(wlan_private * priv,
				     struct HostCmd_DS_COMMAND *cmd,
				     void *pdata_buf);

extern int libertas_ret_80211_authenticate(wlan_private * priv,
					struct HostCmd_DS_COMMAND *resp);
extern int libertas_ret_80211_ad_hoc_start(wlan_private * priv,
					struct HostCmd_DS_COMMAND *resp);
extern int libertas_ret_80211_ad_hoc_stop(wlan_private * priv,
				       struct HostCmd_DS_COMMAND *resp);
extern int libertas_ret_80211_disassociate(wlan_private * priv,
					struct HostCmd_DS_COMMAND *resp);
extern int libertas_ret_80211_associate(wlan_private * priv,
				     struct HostCmd_DS_COMMAND *resp);

extern int libertas_idle_on(wlan_private * priv);
extern int libertas_idle_off(wlan_private * priv);

extern int libertas_do_adhocstop_ioctl(wlan_private * priv);
extern int libertas_reassociation_thread(void *data);

struct WLAN_802_11_SSID;
struct bss_descriptor;

extern int libertas_start_adhoc_network(wlan_private * priv,
			     struct WLAN_802_11_SSID *AdhocSSID);
extern int libertas_join_adhoc_network(wlan_private * priv, struct bss_descriptor *pBSSDesc);
extern int libertas_stop_adhoc_network(wlan_private * priv);

extern int libertas_send_deauthentication(wlan_private * priv);
extern int libertas_send_deauth(wlan_private * priv);

extern int libertas_do_adhocstop_ioctl(wlan_private * priv);

#ifdef __KERNEL__
struct iw_request_info;
extern int libertas_set_wap(struct net_device *dev, struct iw_request_info *info,
			struct sockaddr *awrq, char *extra);
#endif

#endif
