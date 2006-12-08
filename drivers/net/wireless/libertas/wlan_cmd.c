/** @file wlan_cmd.c
  *  
  * @brief This file contains the handling of command.
  * it prepares command and sends it to firmware when
  * it is ready.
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
    10/04/05: Add Doxygen format comments
    01/05/06: Add kernel 2.6.x support  
    01/11/06: Change compile flag BULVERDE_SDIO to SD to support
              Monahans/Zylonite
    01/11/06: Conditionalize new scan/join structures
    01/31/06: Add support to selectively enabe the FW Scan channel filter
    02/16/06: Clear scan in progress flag when scan command failed and dropped
    04/06/06: Add TSPEC, queue metrics, and MSDU expiry support
    04/18/06: Remove old Subscrive Event and add new Subscribe Event
	      implementation through generic hostcmd API
    06/27/06: Remove dft features.  Use fwt instead.
********************************************************/

#include <net/iw_handler.h>

#include "host.h"
#include "hostcmd.h"
#include "sbi.h"
#include "wlan_decl.h"
#include "wlan_defs.h"
#include "wlan_dev.h"
#include "wlan_join.h"
#include "wlan_wext.h"

static void CleanUpCmdCtrlNode(struct CmdCtrlNode *pTempNode);

static u16 Commands_Allowed_In_PS[] = {
	HostCmd_CMD_802_11_RSSI,
};

/** 
 *  @brief This function checks if the commans is allowed
 *  in PS mode not.
 *  
 *  @param Command the command ID
 *  @return 	   TRUE or FALSE
 */
static u8 Is_Command_Allowed_In_PS(u16 Command)
{
	int count = sizeof(Commands_Allowed_In_PS)
	    / sizeof(Commands_Allowed_In_PS[0]);
	int i;

	for (i = 0; i < count; i++) {
		if (Command == cpu_to_le16(Commands_Allowed_In_PS[i]))
			return 1;
	}

	return 0;
}

/** 
 *  @brief This function prepares command of get_hw_spec.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @param cmd	   A pointer to HostCmd_DS_COMMAND structure
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_hw_spec(wlan_private * priv, struct HostCmd_DS_COMMAND *cmd)
{
	struct HostCmd_DS_GET_HW_SPEC *hwspec = &cmd->params.hwspec;

	ENTER();

	cmd->Command = cpu_to_le16(HostCmd_CMD_GET_HW_SPEC);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_GET_HW_SPEC) + S_DS_GEN);
	memcpy(hwspec->PermanentAddr, priv->adapter->CurrentAddr, ETH_ALEN);

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of ps_mode.
 *  
 *  @param priv    	A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action 	the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_ps_mode(wlan_private * priv,
				   struct HostCmd_DS_COMMAND *cmd,
				   u16 cmd_action)
{
	struct HostCmd_DS_802_11_PS_MODE *psm = &cmd->params.psmode;
	u16 Action = cmd_action;
	wlan_adapter *Adapter = priv->adapter;

	ENTER();

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_PS_MODE);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_PS_MODE) +
			     S_DS_GEN);
	psm->Action = cpu_to_le16(cmd_action);
	psm->MultipleDtim = 0;
	switch (Action) {
	case HostCmd_SubCmd_Enter_PS:
		dprintk(1, "PS Command:" "SubCode- Enter PS\n");
		dprintk(1, "LocalListenInterval = %d\n",
		       Adapter->LocalListenInterval);

		psm->LocalListenInterval =
		    cpu_to_le16(Adapter->LocalListenInterval);
		psm->NullPktInterval =
		    cpu_to_le16(Adapter->NullPktInterval);
		psm->MultipleDtim =
		    cpu_to_le16(priv->adapter->MultipleDtim);
		break;

	case HostCmd_SubCmd_Exit_PS:
		dprintk(1, "PS Command:" "SubCode- Exit PS\n");
		break;

	case HostCmd_SubCmd_Sleep_Confirmed:
		dprintk(1, "PS Command: SubCode- sleep confirm\n");
		break;

	default:
		break;
	}

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of inactivity_timeout.
 *  
 *  @param priv    	A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   Action: GET SET
 *  @param pdata_buf 	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_inactivity_timeout(wlan_private * priv,
					      struct HostCmd_DS_COMMAND *cmd,
					      u16 cmd_action, void *pdata_buf)
{
	u16 *timeout = (u16 *) pdata_buf;

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_INACTIVITY_TIMEOUT);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_INACTIVITY_TIMEOUT)
			     + S_DS_GEN);

	cmd->params.inactivity_timeout.Action = cpu_to_le16(cmd_action);

	if (cmd_action)
		cmd->params.inactivity_timeout.Timeout =
		    cpu_to_le16(*timeout);
	else
		cmd->params.inactivity_timeout.Timeout = 0;

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of sleep_period.
 *  
 *  @param priv    		A pointer to wlan_private structure
 *  @param cmd	   		A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action 		the action: GET or SET
 *  @param pdata_buf		A pointer to data buffer
 *  @return 	   		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_sleep_period(wlan_private * priv,
					struct HostCmd_DS_COMMAND *cmd,
					u16 cmd_action, void *pdata_buf)
{
	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_SLEEP_PERIOD);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SLEEP_PERIOD) +
			     S_DS_GEN);
	memmove(&cmd->params.ps_sleeppd, pdata_buf,
		sizeof(struct HostCmd_DS_802_11_SLEEP_PERIOD));

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of sleep_params.
 *  
 *  @param priv    		A pointer to wlan_private structure
 *  @param cmd	   		A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action 		the action: GET or SET
 *  @return 	   		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_sleep_params(wlan_private * priv,
					struct HostCmd_DS_COMMAND *cmd,
					u16 cmd_action)
{
	wlan_adapter *Adapter = priv->adapter;
	struct HostCmd_DS_802_11_SLEEP_PARAMS *sp = &cmd->params.sleep_params;

	ENTER();

	cmd->Size =
	    cpu_to_le16((sizeof(struct HostCmd_DS_802_11_SLEEP_PARAMS)) +
			     S_DS_GEN);
	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_SLEEP_PARAMS);

	if (cmd_action == HostCmd_ACT_GEN_GET) {
		memset(&Adapter->sp, 0, sizeof(struct sleep_params));
		memset(sp, 0, sizeof(struct HostCmd_DS_802_11_SLEEP_PARAMS));
		sp->Action = cpu_to_le16(cmd_action);
	} else if (cmd_action == HostCmd_ACT_GEN_SET) {
		sp->Action = cpu_to_le16(cmd_action);
		sp->Error = cpu_to_le16(Adapter->sp.sp_error);
		sp->Offset = cpu_to_le16(Adapter->sp.sp_offset);
		sp->StableTime = cpu_to_le16(Adapter->sp.sp_stabletime);
		sp->CalControl = (u8) Adapter->sp.sp_calcontrol;
		sp->ExternalSleepClk = (u8) Adapter->sp.sp_extsleepclk;
		sp->Reserved = cpu_to_le16(Adapter->sp.sp_reserved);
	}

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of set_wep.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_oid   OID: ADD_WEP KEY or REMOVE_WEP KEY
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_set_wep(wlan_private * priv,
                                   struct HostCmd_DS_COMMAND *cmd,
                                   u32 cmd_act,
                                   void * pdata_buf)
{
	struct HostCmd_DS_802_11_SET_WEP *wep = &cmd->params.wep;
	wlan_adapter *Adapter = priv->adapter;
	int ret = WLAN_STATUS_SUCCESS;
	struct assoc_request * assoc_req = (struct assoc_request *) pdata_buf;

	ENTER();

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_SET_WEP);
	cmd->Size = cpu_to_le16((sizeof(struct HostCmd_DS_802_11_SET_WEP))
	                             + S_DS_GEN);

	if (cmd_act == HostCmd_ACT_ADD) {
		int i;

		if (!assoc_req) {
			dprintk(1, "Invalid association request!");
			ret = WLAN_STATUS_FAILURE;
			goto done;
		}

		wep->Action = cpu_to_le16(HostCmd_ACT_ADD);

		/* default tx key index */
		wep->KeyIndex = cpu_to_le16((u16)
				                 (assoc_req->wep_tx_keyidx &
				                 (u32)HostCmd_WEP_KEY_INDEX_MASK));

		dprintk(1, "Tx Key Index: %u\n", wep->KeyIndex);

		/* Copy key types and material to host command structure */
		for (i = 0; i < 4; i++) {
			struct WLAN_802_11_KEY * pKey = &assoc_req->wep_keys[i];

			switch (pKey->len) {
			case KEY_LEN_WEP_40:
				wep->KeyType[i] = HostCmd_TYPE_WEP_40_BIT;
				memmove(&wep->KeyMaterial[i], pKey->key,
				        pKey->len);
				break;
			case KEY_LEN_WEP_104:
				wep->KeyType[i] = HostCmd_TYPE_WEP_104_BIT;
				memmove(&wep->KeyMaterial[i], pKey->key,
				        pKey->len);
				break;
			case 0:
				break;
			default:
				dprintk(1, "Invalid WEP Key %d length of %d\n",
				       i, pKey->len);
				ret = WLAN_STATUS_FAILURE;
				goto done;
				break;
			}
		}
	} else if (cmd_act == HostCmd_ACT_REMOVE) {
		/* ACT_REMOVE clears _all_ WEP keys */
		wep->Action = cpu_to_le16(HostCmd_ACT_REMOVE);

		/* default tx key index */
		wep->KeyIndex = cpu_to_le16((u16)
				                 (Adapter->wep_tx_keyidx &
				                 (u32)HostCmd_WEP_KEY_INDEX_MASK));
	}

	ret = WLAN_STATUS_SUCCESS;

done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function prepares command of enable_rsn.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action 	the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_enable_rsn(wlan_private * priv,
				      struct HostCmd_DS_COMMAND *cmd,
				      u16 cmd_action)
{
	struct HostCmd_DS_802_11_ENABLE_RSN *pEnableRSN = &cmd->params.enbrsn;
	wlan_adapter *Adapter = priv->adapter;

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_ENABLE_RSN);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_ENABLE_RSN) +
			     S_DS_GEN);
	pEnableRSN->Action = cpu_to_le16(cmd_action);
	if (Adapter->SecInfo.WPAEnabled || Adapter->SecInfo.WPA2Enabled) {
		pEnableRSN->Enable = cpu_to_le16(HostCmd_ENABLE_RSN);
	} else {
		pEnableRSN->Enable = cpu_to_le16(HostCmd_DISABLE_RSN);
	}

	return WLAN_STATUS_SUCCESS;
}


static void set_one_wpa_key(struct MrvlIEtype_KeyParamSet * pKeyParamSet,
                            struct WLAN_802_11_KEY * pKey)
{
	pKeyParamSet->KeyTypeId = cpu_to_le16(pKey->type);

	if (pKey->flags & KEY_INFO_WPA_ENABLED) {
		pKeyParamSet->KeyInfo = cpu_to_le16(KEY_INFO_WPA_ENABLED);
	} else {
		pKeyParamSet->KeyInfo = cpu_to_le16(!KEY_INFO_WPA_ENABLED);
	}

	if (pKey->flags & KEY_INFO_WPA_UNICAST) {
		pKeyParamSet->KeyInfo |= cpu_to_le16(KEY_INFO_WPA_UNICAST);
	} else if (pKey->flags & KEY_INFO_WPA_MCAST) {
		pKeyParamSet->KeyInfo |= cpu_to_le16(KEY_INFO_WPA_MCAST);
	}

	pKeyParamSet->Type = cpu_to_le16(TLV_TYPE_KEY_MATERIAL);
	pKeyParamSet->KeyLen = cpu_to_le16(pKey->len);
	memcpy(pKeyParamSet->Key, pKey->key, pKey->len);
	pKeyParamSet->Length = cpu_to_le16(  sizeof(pKeyParamSet->KeyTypeId)
	                                        + sizeof(pKeyParamSet->KeyInfo)
	                                        + sizeof(pKeyParamSet->KeyLen)
	                                        + sizeof(pKeyParamSet->Key));
}

/** 
 *  @brief This function prepares command of key_material.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action 	the action: GET or SET
 *  @param cmd_oid	OID: ENABLE or DISABLE
 *  @param pdata_buf    A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_key_material(wlan_private * priv,
					struct HostCmd_DS_COMMAND *cmd,
					u16 cmd_action,
					u32 cmd_oid, void *pdata_buf)
{
	wlan_adapter *adapter = priv->adapter;
	struct HostCmd_DS_802_11_KEY_MATERIAL *pKeyMaterial =
	    &cmd->params.keymaterial;
	int ret = WLAN_STATUS_SUCCESS;
	int index = 0;

	ENTER();

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_KEY_MATERIAL);
	pKeyMaterial->Action = cpu_to_le16(cmd_action);

	if (cmd_action == HostCmd_ACT_GET) {
		cmd->Size = cpu_to_le16(  S_DS_GEN
		                             + sizeof (pKeyMaterial->Action));
		ret = WLAN_STATUS_SUCCESS;
		goto done;
	}

	memset(&pKeyMaterial->KeyParamSet, 0, sizeof(pKeyMaterial->KeyParamSet));

	if (adapter->wpa_unicast_key.len) {
		set_one_wpa_key(&pKeyMaterial->KeyParamSet[index],
		                &adapter->wpa_unicast_key);
		index++;
	}

	if (adapter->wpa_mcast_key.len) {
		set_one_wpa_key(&pKeyMaterial->KeyParamSet[index],
		                &adapter->wpa_mcast_key);
		index++;
	}

	cmd->Size = cpu_to_le16(  S_DS_GEN
	                             + sizeof (pKeyMaterial->Action)
	                             + index * sizeof(struct MrvlIEtype_KeyParamSet));

	ret = WLAN_STATUS_SUCCESS;

done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function prepares command of reset.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action 	the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_reset(wlan_private * priv,
				 struct HostCmd_DS_COMMAND *cmd, int cmd_action)
{
	struct HostCmd_DS_802_11_RESET *reset = &cmd->params.reset;

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_RESET);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_RESET) + S_DS_GEN);
	reset->Action = cpu_to_le16(cmd_action);

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of get_log.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_get_log(wlan_private * priv,
				   struct HostCmd_DS_COMMAND *cmd)
{
	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_GET_LOG);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_GET_LOG) +
			     S_DS_GEN);

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of get_stat.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_get_stat(wlan_private * priv,
				    struct HostCmd_DS_COMMAND *cmd)
{
	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_GET_STAT);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_GET_STAT) +
			     S_DS_GEN);

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of snmp_mib.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @param cmd_oid   	the OID of SNMP MIB
 *  @param pdata_buf	the pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_snmp_mib(wlan_private * priv,
				    struct HostCmd_DS_COMMAND *cmd,
				    int cmd_action,
				    int cmd_oid, void *pdata_buf)
{
	struct HostCmd_DS_802_11_SNMP_MIB *pSNMPMIB = &cmd->params.smib;
	wlan_adapter *Adapter = priv->adapter;
	u8 ucTemp;

	ENTER();

	dprintk(1, "SNMP_CMD: cmd_oid = 0x%x\n", cmd_oid);

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_SNMP_MIB);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SNMP_MIB) +
			     S_DS_GEN);

	switch (cmd_oid) {
	case OID_802_11_INFRASTRUCTURE_MODE:
	{
		enum WLAN_802_11_NETWORK_INFRASTRUCTURE mode = 
			(enum WLAN_802_11_NETWORK_INFRASTRUCTURE) pdata_buf;
		pSNMPMIB->QueryType = cpu_to_le16(HostCmd_ACT_GEN_SET);
		pSNMPMIB->OID = cpu_to_le16((u16) DesiredBssType_i);
		pSNMPMIB->BufSize = sizeof(u8);
		if (mode == Wlan802_11Infrastructure)
			ucTemp = SNMP_MIB_VALUE_INFRA;
		else
			ucTemp = SNMP_MIB_VALUE_ADHOC;

		memmove(pSNMPMIB->Value, &ucTemp, sizeof(u8));

		break;
	}

	case OID_802_11D_ENABLE:
		{
			u32 ulTemp;

			pSNMPMIB->OID = cpu_to_le16((u16) Dot11D_i);

			if (cmd_action == HostCmd_ACT_SET) {
				pSNMPMIB->QueryType = HostCmd_ACT_GEN_SET;
				pSNMPMIB->BufSize = sizeof(u16);
				ulTemp = *(u32 *) pdata_buf;
				*((unsigned short *)(pSNMPMIB->Value)) =
				    cpu_to_le16((u16) ulTemp);
			}
			break;
		}

	case OID_802_11_FRAGMENTATION_THRESHOLD:
		{
			u32 ulTemp;

			pSNMPMIB->OID = cpu_to_le16((u16) FragThresh_i);

			if (cmd_action == HostCmd_ACT_GET) {
				pSNMPMIB->QueryType =
				    cpu_to_le16(HostCmd_ACT_GEN_GET);
			} else if (cmd_action == HostCmd_ACT_SET) {
				pSNMPMIB->QueryType =
				    cpu_to_le16(HostCmd_ACT_GEN_SET);
				pSNMPMIB->BufSize =
				    cpu_to_le16(sizeof(u16));
				ulTemp = *((u32 *) pdata_buf);
				*((unsigned short *)(pSNMPMIB->Value)) =
				    cpu_to_le16((u16) ulTemp);

			}

			break;
		}

	case OID_802_11_RTS_THRESHOLD:
		{

			u32 ulTemp;
			pSNMPMIB->OID = le16_to_cpu((u16) RtsThresh_i);

			if (cmd_action == HostCmd_ACT_GET) {
				pSNMPMIB->QueryType =
				    cpu_to_le16(HostCmd_ACT_GEN_GET);
			} else if (cmd_action == HostCmd_ACT_SET) {
				pSNMPMIB->QueryType =
				    cpu_to_le16(HostCmd_ACT_GEN_SET);
				pSNMPMIB->BufSize =
				    cpu_to_le16(sizeof(u16));
				ulTemp = *((u32 *)
					   pdata_buf);
				*(unsigned short *)(pSNMPMIB->Value) =
				    cpu_to_le16((u16) ulTemp);

			}
			break;
		}
	case OID_802_11_TX_RETRYCOUNT:
		pSNMPMIB->OID = cpu_to_le16((u16) ShortRetryLim_i);

		if (cmd_action == HostCmd_ACT_GET) {
			pSNMPMIB->QueryType =
			    cpu_to_le16(HostCmd_ACT_GEN_GET);
		} else if (cmd_action == HostCmd_ACT_SET) {
			pSNMPMIB->QueryType =
			    cpu_to_le16(HostCmd_ACT_GEN_SET);
			pSNMPMIB->BufSize = cpu_to_le16(sizeof(u16));
			*((unsigned short *)(pSNMPMIB->Value)) =
			    cpu_to_le16((u16) Adapter->TxRetryCount);
		}

		break;
	default:
		break;
	}

	dprintk(1,
	       "SNMP_CMD: Command=0x%x, Size=0x%x, SeqNum=0x%x, Result=0x%x\n",
	       cmd->Command, cmd->Size, cmd->SeqNum, cmd->Result);

	dprintk(1,
	       "SNMP_CMD: Action=0x%x, OID=0x%x, OIDSize=0x%x, Value=0x%x\n",
	       pSNMPMIB->QueryType, pSNMPMIB->OID, pSNMPMIB->BufSize,
	       *(u16 *) pSNMPMIB->Value);

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of radio_control.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_radio_control(wlan_private * priv,
					 struct HostCmd_DS_COMMAND *cmd,
					 int cmd_action)
{
	wlan_adapter *Adapter = priv->adapter;
	struct HostCmd_DS_802_11_RADIO_CONTROL *pRadioControl =
	    &cmd->params.radio;

	ENTER();

	cmd->Size =
	    cpu_to_le16((sizeof(struct HostCmd_DS_802_11_RADIO_CONTROL)) +
			     S_DS_GEN);
	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_RADIO_CONTROL);

	pRadioControl->Action = cpu_to_le16(cmd_action);

	switch (Adapter->Preamble) {
	case HostCmd_TYPE_SHORT_PREAMBLE:
		pRadioControl->Control = cpu_to_le16(SET_SHORT_PREAMBLE);
		break;

	case HostCmd_TYPE_LONG_PREAMBLE:
		pRadioControl->Control = cpu_to_le16(SET_LONG_PREAMBLE);
		break;

	case HostCmd_TYPE_AUTO_PREAMBLE:
	default:
		pRadioControl->Control = cpu_to_le16(SET_AUTO_PREAMBLE);
		break;
	}

	if (Adapter->RadioOn)
		pRadioControl->Control |= cpu_to_le16(TURN_ON_RF);
	else
		pRadioControl->Control &= cpu_to_le16(~TURN_ON_RF);

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of rf_tx_power.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_rf_tx_power(wlan_private * priv,
				       struct HostCmd_DS_COMMAND *cmd,
				       u16 cmd_action, void *pdata_buf)
{

	struct HostCmd_DS_802_11_RF_TX_POWER *pRTP = &cmd->params.txp;

	ENTER();

	cmd->Size =
	    cpu_to_le16((sizeof(struct HostCmd_DS_802_11_RF_TX_POWER)) +
			     S_DS_GEN);
	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_RF_TX_POWER);
	pRTP->Action = cmd_action;

	dprintk(1, "RF_TX_POWER_CMD: Size:%d Cmd:0x%x Act:%d\n", cmd->Size,
	       cmd->Command, pRTP->Action);

	switch (cmd_action) {
	case HostCmd_ACT_TX_POWER_OPT_GET:
		pRTP->Action = cpu_to_le16(HostCmd_ACT_GEN_GET);
		pRTP->CurrentLevel = 0;
		break;

	case HostCmd_ACT_TX_POWER_OPT_SET_HIGH:
		pRTP->Action = cpu_to_le16(HostCmd_ACT_GEN_SET);
		pRTP->CurrentLevel =
		    cpu_to_le16(HostCmd_ACT_TX_POWER_INDEX_HIGH);
		break;

	case HostCmd_ACT_TX_POWER_OPT_SET_MID:
		pRTP->Action = cpu_to_le16(HostCmd_ACT_GEN_SET);
		pRTP->CurrentLevel =
		    cpu_to_le16(HostCmd_ACT_TX_POWER_INDEX_MID);
		break;

	case HostCmd_ACT_TX_POWER_OPT_SET_LOW:
		pRTP->Action = cpu_to_le16(HostCmd_ACT_GEN_SET);
		pRTP->CurrentLevel = cpu_to_le16(*((u16 *) pdata_buf));
		break;
	}
	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of rf_antenna.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_rf_antenna(wlan_private * priv,
				      struct HostCmd_DS_COMMAND *cmd,
				      u16 cmd_action, void *pdata_buf)
{
	struct HostCmd_DS_802_11_RF_ANTENNA *rant = &cmd->params.rant;

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_RF_ANTENNA);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_RF_ANTENNA) +
			     S_DS_GEN);

	rant->Action = cpu_to_le16(cmd_action);
	if ((cmd_action == HostCmd_ACT_SET_RX) ||
	    (cmd_action == HostCmd_ACT_SET_TX)) {
		rant->AntennaMode =
		    cpu_to_le16((u16) (*(u32 *) pdata_buf));
	}

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of rate_adapt_rateset.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_rate_adapt_rateset(wlan_private * priv,
					      struct HostCmd_DS_COMMAND *cmd,
					      u16 cmd_action)
{
	struct HostCmd_DS_802_11_RATE_ADAPT_RATESET
	*rateadapt = &cmd->params.rateset;
	wlan_adapter *Adapter = priv->adapter;

	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_RATE_ADAPT_RATESET)
			     + S_DS_GEN);
	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_RATE_ADAPT_RATESET);

	ENTER();

	rateadapt->Action = cmd_action;
	rateadapt->EnableHwAuto = Adapter->EnableHwAuto;
	rateadapt->Bitmap = Adapter->RateBitmap;

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of rate_adapt_rateset.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_data_rate(wlan_private * priv,
				     struct HostCmd_DS_COMMAND *cmd,
				     u16 cmd_action)
{
	struct HostCmd_DS_802_11_DATA_RATE *pDataRate = &cmd->params.drate;
	wlan_adapter *Adapter = priv->adapter;
	u16 Action = cmd_action;

	ENTER();

	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_DATA_RATE) +
			     S_DS_GEN);

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_DATA_RATE);

	memset(pDataRate, 0, sizeof(struct HostCmd_DS_802_11_DATA_RATE));

	pDataRate->Action = cpu_to_le16(cmd_action);

	if (Action == HostCmd_ACT_SET_TX_FIX_RATE) {
		pDataRate->DataRate[0] = libertas_data_rate_to_index(Adapter->DataRate);
		dprintk(1, "Setting FW for fixed rate 0x%02X\n",
		       Adapter->DataRate);
	} else if (Action == HostCmd_ACT_SET_TX_AUTO) {
		dprintk(1, "Setting FW for AUTO rate\n");
	}

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of mac_multicast_adr.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_mac_multicast_adr(wlan_private * priv,
				      struct HostCmd_DS_COMMAND *cmd,
				      u16 cmd_action)
{
	struct HostCmd_DS_MAC_MULTICAST_ADR *pMCastAdr = &cmd->params.madr;
	wlan_adapter *Adapter = priv->adapter;

	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_MAC_MULTICAST_ADR) +
			     S_DS_GEN);
	cmd->Command = cpu_to_le16(HostCmd_CMD_MAC_MULTICAST_ADR);

	pMCastAdr->Action = cpu_to_le16(cmd_action);
	pMCastAdr->NumOfAdrs =
	    cpu_to_le16((u16) Adapter->NumOfMulticastMACAddr);
	memcpy(pMCastAdr->MACList, Adapter->MulticastList,
	       Adapter->NumOfMulticastMACAddr * ETH_ALEN);

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of rf_channel.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_rf_channel(wlan_private * priv,
				      struct HostCmd_DS_COMMAND *cmd,
				      int option, void *pdata_buf)
{
	struct HostCmd_DS_802_11_RF_CHANNEL *rfchan = &cmd->params.rfchannel;

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_RF_CHANNEL);
	cmd->Size = cpu_to_le16(sizeof(struct HostCmd_DS_802_11_RF_CHANNEL)
				     + S_DS_GEN);

	if (option == HostCmd_OPT_802_11_RF_CHANNEL_SET) {
		rfchan->CurrentChannel = cpu_to_le16(*((u16 *) pdata_buf));
	}

	rfchan->Action = cpu_to_le16(option);

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of rssi.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_rssi(wlan_private * priv,
				struct HostCmd_DS_COMMAND *cmd)
{
	wlan_adapter *Adapter = priv->adapter;

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_RSSI);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_RSSI) + S_DS_GEN);
	cmd->params.rssi.N = priv->adapter->bcn_avg_factor;

	/* reset Beacon SNR/NF/RSSI values */
	Adapter->SNR[TYPE_BEACON][TYPE_NOAVG] = 0;
	Adapter->SNR[TYPE_BEACON][TYPE_AVG] = 0;
	Adapter->NF[TYPE_BEACON][TYPE_NOAVG] = 0;
	Adapter->NF[TYPE_BEACON][TYPE_AVG] = 0;
	Adapter->RSSI[TYPE_BEACON][TYPE_NOAVG] = 0;
	Adapter->RSSI[TYPE_BEACON][TYPE_AVG] = 0;

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of reg_access.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_reg_access(wlan_private * priv,
			       struct HostCmd_DS_COMMAND *CmdPtr,
			       u8 cmd_action, void *pdata_buf)
{
	struct wlan_offset_value *offval;

	ENTER();

	offval = (struct wlan_offset_value *)pdata_buf;

	switch (CmdPtr->Command) {
	case HostCmd_CMD_MAC_REG_ACCESS:
		{
			struct HostCmd_DS_MAC_REG_ACCESS *macreg;

			CmdPtr->Size =
			    cpu_to_le16(sizeof
					     (struct HostCmd_DS_MAC_REG_ACCESS)
					     + S_DS_GEN);
			macreg =
			    (struct HostCmd_DS_MAC_REG_ACCESS *)&CmdPtr->params.
			    macreg;

			macreg->Action = cpu_to_le16(cmd_action);
			macreg->Offset = cpu_to_le16((u16) offval->offset);
			macreg->Value = cpu_to_le32(offval->value);

			break;
		}

	case HostCmd_CMD_BBP_REG_ACCESS:
		{
			struct HostCmd_DS_BBP_REG_ACCESS *bbpreg;

			CmdPtr->Size =
			    cpu_to_le16(sizeof
					     (struct HostCmd_DS_BBP_REG_ACCESS)
					     + S_DS_GEN);
			bbpreg =
			    (struct HostCmd_DS_BBP_REG_ACCESS *)&CmdPtr->params.
			    bbpreg;

			bbpreg->Action = cpu_to_le16(cmd_action);
			bbpreg->Offset = cpu_to_le16((u16) offval->offset);
			bbpreg->Value = (u8) offval->value;

			break;
		}

	case HostCmd_CMD_RF_REG_ACCESS:
		{
			struct HostCmd_DS_RF_REG_ACCESS *rfreg;

			CmdPtr->Size =
			    cpu_to_le16(sizeof
					     (struct HostCmd_DS_RF_REG_ACCESS) +
					     S_DS_GEN);
			rfreg =
			    (struct HostCmd_DS_RF_REG_ACCESS *)&CmdPtr->params.
			    rfreg;

			rfreg->Action = cpu_to_le16(cmd_action);
			rfreg->Offset = cpu_to_le16((u16) offval->offset);
			rfreg->Value = (u8) offval->value;

			break;
		}

	default:
		break;
	}

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of mac_address.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_mac_address(wlan_private * priv,
				       struct HostCmd_DS_COMMAND *cmd,
				       u16 cmd_action)
{
	wlan_adapter *Adapter = priv->adapter;

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_MAC_ADDRESS);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_MAC_ADDRESS) +
			     S_DS_GEN);
	cmd->Result = 0;

	cmd->params.macadd.Action = cpu_to_le16(cmd_action);

	if (cmd_action == HostCmd_ACT_SET) {
		memcpy(cmd->params.macadd.MacAdd,
		       Adapter->CurrentAddr, ETH_ALEN);
		HEXDUMP("SET_CMD: MAC ADDRESS-", Adapter->CurrentAddr, 6);
	}

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of eeprom_access.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: GET or SET
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_802_11_eeprom_access(wlan_private * priv,
					 struct HostCmd_DS_COMMAND *cmd,
					 int cmd_action, void *pdata_buf)
{
	wlan_ioctl_regrdwr *ea = pdata_buf;

	ENTER();

	cmd->Command = cpu_to_le16(HostCmd_CMD_802_11_EEPROM_ACCESS);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_EEPROM_ACCESS) +
			     S_DS_GEN);
	cmd->Result = 0;

	cmd->params.rdeeprom.Action = cpu_to_le16(ea->Action);
	cmd->params.rdeeprom.Offset = cpu_to_le16(ea->Offset);
	cmd->params.rdeeprom.ByteCount = cpu_to_le16(ea->NOB);
	cmd->params.rdeeprom.Value = 0;

	return WLAN_STATUS_SUCCESS;
}

/**
 *  @brief This function prepares command of BT access.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: ADD, DEL, RESET, or LIST
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_bt_access(wlan_private * priv,
			       struct HostCmd_DS_COMMAND *cmd,
			       u16 cmd_action, void *pdata_buf)
{
	struct HostCmd_DS_BT_ACCESS *bt_access = &cmd->params.bt;
	dprintk(1, "BT CMD(%d)\n", cmd_action);

	cmd->Command = cpu_to_le16(HostCmd_CMD_BT_ACCESS);
	cmd->Size = cpu_to_le16(sizeof(struct HostCmd_DS_BT_ACCESS)
				     + S_DS_GEN);
	cmd->Result = 0;
	bt_access->action = cpu_to_le16(cmd_action);

	switch (cmd_action) {
	case HostCmd_ACT_BT_ACCESS_ADD:
		memcpy(bt_access->addr1, pdata_buf, 2 * ETH_ALEN);
		HEXDUMP("BT_ADD: blinded mac address-", bt_access->addr1, 6);
		break;
	case HostCmd_ACT_BT_ACCESS_DEL:
		memcpy(bt_access->addr1, pdata_buf, 1 * ETH_ALEN);
		HEXDUMP("BT_DEL: blinded mac address-", bt_access->addr1, 6);
		break;
	case HostCmd_ACT_BT_ACCESS_LIST:
		bt_access->id = cpu_to_le32(*(u32 *) pdata_buf);
		break;
	case HostCmd_ACT_BT_ACCESS_RESET:
		break;
	default:
		break;
	}
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of FWT access.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: ADD, DEL, LOOKUP, LIST, LIST_ROUTE, LIST_NEIGHBOR, or RESET
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_fwt_access(wlan_private * priv,
			       struct HostCmd_DS_COMMAND *cmd,
			       u16 cmd_action, void *pdata_buf)
{
	struct HostCmd_DS_FWT_ACCESS *fwt_access = &cmd->params.fwt;
	dprintk(1, "FWT CMD(%d)\n", cmd_action);

	cmd->Command = cpu_to_le16(HostCmd_CMD_FWT_ACCESS);
	cmd->Size = cpu_to_le16(sizeof(struct HostCmd_DS_FWT_ACCESS)
				     + S_DS_GEN);
	cmd->Result = 0;

	if (pdata_buf)
		memcpy(fwt_access, pdata_buf, sizeof(*fwt_access));
	else
		memset(fwt_access, 0, sizeof(*fwt_access));

	fwt_access->action = cpu_to_le16(cmd_action);

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function prepares command of MESH access.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd	   	A pointer to HostCmd_DS_COMMAND structure
 *  @param cmd_action   the action: TTL is the only currently supported command
 *  @param pdata_buf	A pointer to data buffer
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_mesh_access(wlan_private * priv,
				struct HostCmd_DS_COMMAND *cmd,
				u16 cmd_action, void *pdata_buf)
{
	struct HostCmd_DS_MESH_ACCESS *mesh_access = &cmd->params.mesh;
	dprintk(1, "FWT CMD(%d)\n", cmd_action);

	cmd->Command = cpu_to_le16(HostCmd_CMD_MESH_ACCESS);
	cmd->Size = cpu_to_le16(sizeof(struct HostCmd_DS_MESH_ACCESS)
				     + S_DS_GEN);
	cmd->Result = 0;

	if (pdata_buf)
		memcpy(mesh_access, pdata_buf, sizeof(*mesh_access));
	else
		memset(mesh_access, 0, sizeof(*mesh_access));

	mesh_access->action = cpu_to_le16(cmd_action);

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function queues the command to cmd list.
 *  
 *  @param Adapter	A pointer to wlan_adapter structure
 *  @param CmdNode   	A pointer to CmdCtrlNode structure
 *  @param addtail	specify if the cmd needs to be queued in the header or tail
 *  @return 	   	n/a
 */
void libertas_queue_cmd(wlan_adapter * Adapter, struct CmdCtrlNode *CmdNode, u8 addtail)
{
	ulong flags;
	struct HostCmd_DS_COMMAND *CmdPtr;

	ENTER();

	if (!CmdNode) {
		dprintk(1, "QUEUE_CMD: CmdNode is NULL\n");
		goto done;
	}

	CmdPtr = (struct HostCmd_DS_COMMAND *)CmdNode->BufVirtualAddr;
	if (!CmdPtr) {
		dprintk(1, "QUEUE_CMD: CmdPtr is NULL\n");
		goto done;
	}

	/* Exit_PS command needs to be queued in the header always. */
	if (CmdPtr->Command == HostCmd_CMD_802_11_PS_MODE) {
		struct HostCmd_DS_802_11_PS_MODE *psm = &CmdPtr->params.psmode;
		if (psm->Action == HostCmd_SubCmd_Exit_PS) {
			if (Adapter->PSState != PS_STATE_FULL_POWER)
				addtail = 0;
		}
	}

	spin_lock_irqsave(&Adapter->driver_lock, flags);

	if (addtail)
		list_add_tail((struct list_head *)CmdNode,
			      &Adapter->CmdPendingQ);
	else
		list_add((struct list_head *)CmdNode, &Adapter->CmdPendingQ);

	spin_unlock_irqrestore(&Adapter->driver_lock, flags);

	dprintk(1, "QUEUE_CMD: Inserted node=0x%x, cmd=0x%x in CmdPendingQ\n",
	       (u32) CmdNode,
	       ((struct HostCmd_DS_GEN *)CmdNode->BufVirtualAddr)->Command);

done:
	LEAVE();
	return;
}

/*
 * TODO: Fix the issue when DownloadCommandToStation is being called the
 * second time when the command timesout. All the CmdPtr->xxx are in little
 * endian and therefore all the comparissions will fail.
 * For now - we are not performing the endian conversion the second time - but
 * for PS and DEEP_SLEEP we need to worry
 */

/** 
 *  @brief This function downloads the command to firmware.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param CmdNode   	A pointer to CmdCtrlNode structure
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int DownloadCommandToStation(wlan_private * priv,
				    struct CmdCtrlNode *CmdNode)
{
	unsigned long flags;
	struct HostCmd_DS_COMMAND *CmdPtr;
	wlan_adapter *Adapter = priv->adapter;
	int ret = WLAN_STATUS_SUCCESS;
	u16 CmdSize;
	u16 Command;

	ENTER();

	if (!Adapter || !CmdNode) {
		dprintk(1, "DNLD_CMD: Adapter = %#x, CmdNode = %#x\n",
		       (int)Adapter, (int)CmdNode);
		if (CmdNode) {
			spin_lock_irqsave(&Adapter->driver_lock, flags);	
			__libertas_cleanup_and_insert_cmd(priv, CmdNode);
			spin_unlock_irqrestore(&Adapter->driver_lock, flags);
		}
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	CmdPtr = (struct HostCmd_DS_COMMAND *)CmdNode->BufVirtualAddr;


	spin_lock_irqsave(&Adapter->driver_lock, flags);
	if (!CmdPtr || !CmdPtr->Size) {
		dprintk(1, "DNLD_CMD: CmdPtr is Null or Cmd Size is Zero, "
		       "Not sending\n");
		__libertas_cleanup_and_insert_cmd(priv, CmdNode);
		spin_unlock_irqrestore(&Adapter->driver_lock, flags);
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	Adapter->CurCmd = CmdNode;
	Adapter->CurCmdRetCode = 0;
	spin_unlock_irqrestore(&Adapter->driver_lock, flags);
	dprintk(1, "DNLD_CMD:: Before download, Size of Cmd = %d\n",
	       CmdPtr->Size);

	CmdSize = CmdPtr->Size;

	Command = cpu_to_le16(CmdPtr->Command);

	CmdNode->CmdWaitQWoken = 0;
	CmdSize = cpu_to_le16(CmdSize);

	ret = libertas_sbi_host_to_card(priv, MVMS_CMD, (u8 *) CmdPtr, CmdSize);

	if (ret != 0) {
		dprintk(1, "DNLD_CMD: Host to Card Failed\n");
		spin_lock_irqsave(&Adapter->driver_lock, flags);
		__libertas_cleanup_and_insert_cmd(priv, Adapter->CurCmd);
		Adapter->CurCmd = NULL;
		spin_unlock_irqrestore(&Adapter->driver_lock, flags);
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	dprintk(1, "DNLD_CMD: Sent command 0x%x @ %lu\n", Command, jiffies);
	HEXDUMP("DNLD_CMD: Command", CmdNode->BufVirtualAddr, CmdSize);

	/* Setup the timer after transmit command */
	if (Command == HostCmd_CMD_802_11_SCAN
	    || Command == HostCmd_CMD_802_11_AUTHENTICATE
	    || Command == HostCmd_CMD_802_11_ASSOCIATE)
		mod_timer(&Adapter->command_timer, jiffies + (10*HZ));
	else
		mod_timer(&Adapter->command_timer, jiffies + (5*HZ));

	ret = WLAN_STATUS_SUCCESS;

      done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function prepares command of mac_control.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd		A pointer to HostCmd_DS_COMMAND structure
 *  @return 		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int wlan_cmd_mac_control(wlan_private * priv,
				struct HostCmd_DS_COMMAND *cmd)
{
	struct HostCmd_DS_MAC_CONTROL *mac = &cmd->params.macctrl;

	ENTER();

	cmd->Command = cpu_to_le16(HostCmd_CMD_MAC_CONTROL);
	cmd->Size =
	    cpu_to_le16(sizeof(struct HostCmd_DS_MAC_CONTROL) + S_DS_GEN);
	mac->Action = cpu_to_le16(priv->adapter->CurrentPacketFilter);

	dprintk(1, "wlan_cmd_mac_control(): Action=0x%X Size=%d\n",
	       mac->Action, cmd->Size);

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function inserts command node to CmdFreeQ
 *  after cleans it. Requires Adapter->driver_lock held.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param pTempCmd	A pointer to CmdCtrlNode structure
 *  @return 		n/a
 */
void __libertas_cleanup_and_insert_cmd(wlan_private * priv, struct CmdCtrlNode *pTempCmd)
{
	wlan_adapter *Adapter = priv->adapter;

	ENTER();

	if (!pTempCmd)
		goto done;

	CleanUpCmdCtrlNode(pTempCmd);
	list_add_tail((struct list_head *)pTempCmd, &Adapter->CmdFreeQ);

done:
	LEAVE();
}

void libertas_cleanup_and_insert_cmd(wlan_private * priv, struct CmdCtrlNode *pTempCmd)
{
	unsigned long flags;

	spin_lock_irqsave(&priv->adapter->driver_lock, flags);
	__libertas_cleanup_and_insert_cmd(priv, pTempCmd);
	spin_unlock_irqrestore(&priv->adapter->driver_lock, flags);
}

/** 
 *  @brief This function sets radio control.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @return 		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_set_radio_control(wlan_private * priv)
{
	int ret = WLAN_STATUS_SUCCESS;

	ENTER();

	ret = libertas_prepare_and_send_command(priv,
				    HostCmd_CMD_802_11_RADIO_CONTROL,
				    HostCmd_ACT_GEN_SET,
				    HostCmd_OPTION_WAITFORRSP, 0, NULL);

	dprintk(1, "RADIO_SET: on or off: 0x%X, Preamble = 0x%X\n",
	       priv->adapter->RadioOn, priv->adapter->Preamble);

	LEAVE();
	return ret;
}

/** 
 *  @brief This function sets packet filter.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @return 		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_set_mac_packet_filter(wlan_private * priv)
{
	int ret = WLAN_STATUS_SUCCESS;

	ENTER();

	dprintk(1, "libertas_set_mac_packet_filter Value = %x\n",
	       priv->adapter->CurrentPacketFilter);

	/* Send MAC control command to station */
	ret = libertas_prepare_and_send_command(priv,
				    HostCmd_CMD_MAC_CONTROL, 0, 0, 0, NULL);

	LEAVE();
	return ret;
}

/** 
 *  @brief This function prepare the command before send to firmware.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param cmd_no	command number
 *  @param cmd_action	command action: GET or SET
 *  @param wait_option	wait option: wait response or not
 *  @param cmd_oid	cmd oid: treated as sub command
 *  @param pdata_buf	A pointer to informaion buffer
 *  @return 		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_prepare_and_send_command(wlan_private * priv,
			  u16 cmd_no,
			  u16 cmd_action,
			  u16 wait_option, u32 cmd_oid, void *pdata_buf)
{
	int ret = WLAN_STATUS_SUCCESS;
	wlan_adapter *Adapter = priv->adapter;
	struct CmdCtrlNode *CmdNode;
	struct HostCmd_DS_COMMAND *CmdPtr;
	unsigned long flags;

	ENTER();

	if (!Adapter) {
		dprintk(1, "PREP_CMD: Adapter is Null\n");
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	if (Adapter->SurpriseRemoved) {
		dprintk(1, "PREP_CMD: Card is Removed\n");
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	CmdNode = libertas_get_free_cmd_ctrl_node(priv);

	if (CmdNode == NULL) {
		dprintk(1, "PREP_CMD: No free CmdNode\n");

		/* Wake up main thread to execute next command */
		wake_up_interruptible(&priv->MainThread.waitQ);
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	libertas_set_cmd_ctrl_node(priv, CmdNode, cmd_oid, wait_option, pdata_buf);

	CmdPtr = (struct HostCmd_DS_COMMAND *)CmdNode->BufVirtualAddr;

	dprintk(1, "PREP_CMD: Val of Cmd ptr =0x%x, command=0x%X\n",
	       (u32) CmdPtr, cmd_no);

	if (!CmdPtr) {
		dprintk(1, "PREP_CMD: BufVirtualAddr of CmdNode is NULL\n");
		libertas_cleanup_and_insert_cmd(priv, CmdNode);
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	/* Set sequence number, command and INT option */
	Adapter->SeqNum++;
	CmdPtr->SeqNum = cpu_to_le16(Adapter->SeqNum);

	CmdPtr->Command = cmd_no;
	CmdPtr->Result = 0;

	switch (cmd_no) {
	case HostCmd_CMD_GET_HW_SPEC:
		ret = wlan_cmd_hw_spec(priv, CmdPtr);
		break;
	case HostCmd_CMD_802_11_PS_MODE:
		ret = wlan_cmd_802_11_ps_mode(priv, CmdPtr, cmd_action);
		break;

	case HostCmd_CMD_802_11_SCAN:
		ret = libertas_cmd_80211_scan(priv, CmdPtr, pdata_buf);
		break;

	case HostCmd_CMD_MAC_CONTROL:
		ret = wlan_cmd_mac_control(priv, CmdPtr);
		break;

	case HostCmd_CMD_802_11_ASSOCIATE:
	case HostCmd_CMD_802_11_REASSOCIATE:
		ret = libertas_cmd_80211_associate(priv, CmdPtr, pdata_buf);
		break;

	case HostCmd_CMD_802_11_DEAUTHENTICATE:
		ret = libertas_cmd_80211_deauthenticate(priv, CmdPtr);
		break;

	case HostCmd_CMD_802_11_SET_WEP:
		ret = wlan_cmd_802_11_set_wep(priv, CmdPtr, cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_802_11_AD_HOC_START:
		ret = libertas_cmd_80211_ad_hoc_start(priv, CmdPtr, pdata_buf);
		break;
	case HostCmd_CMD_CODE_DNLD:
		break;

	case HostCmd_CMD_802_11_RESET:
		ret = wlan_cmd_802_11_reset(priv, CmdPtr, cmd_action);
		break;

	case HostCmd_CMD_802_11_GET_LOG:
		ret = wlan_cmd_802_11_get_log(priv, CmdPtr);
		break;

	case HostCmd_CMD_802_11_AUTHENTICATE:
		ret = libertas_cmd_80211_authenticate(priv, CmdPtr, pdata_buf);
		break;

	case HostCmd_CMD_802_11_GET_STAT:
		ret = wlan_cmd_802_11_get_stat(priv, CmdPtr);
		break;

	case HostCmd_CMD_802_11_SNMP_MIB:
		ret = wlan_cmd_802_11_snmp_mib(priv, CmdPtr,
					       cmd_action, cmd_oid, pdata_buf);
		break;

	case HostCmd_CMD_MAC_REG_ACCESS:
	case HostCmd_CMD_BBP_REG_ACCESS:
	case HostCmd_CMD_RF_REG_ACCESS:
		ret = wlan_cmd_reg_access(priv, CmdPtr, cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_802_11_RF_CHANNEL:
		ret = wlan_cmd_802_11_rf_channel(priv, CmdPtr,
						 cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_802_11_RF_TX_POWER:
		ret = wlan_cmd_802_11_rf_tx_power(priv, CmdPtr,
						  cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_802_11_RADIO_CONTROL:
		ret = wlan_cmd_802_11_radio_control(priv, CmdPtr, cmd_action);
		break;

	case HostCmd_CMD_802_11_RF_ANTENNA:
		ret = wlan_cmd_802_11_rf_antenna(priv, CmdPtr,
						 cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_802_11_DATA_RATE:
		ret = wlan_cmd_802_11_data_rate(priv, CmdPtr, cmd_action);
		break;
	case HostCmd_CMD_802_11_RATE_ADAPT_RATESET:
		ret = wlan_cmd_802_11_rate_adapt_rateset(priv,
							 CmdPtr, cmd_action);
		break;

	case HostCmd_CMD_MAC_MULTICAST_ADR:
		ret = wlan_cmd_mac_multicast_adr(priv, CmdPtr, cmd_action);
		break;

	case HostCmd_CMD_802_11_AD_HOC_JOIN:
		ret = libertas_cmd_80211_ad_hoc_join(priv, CmdPtr, pdata_buf);
		break;

	case HostCmd_CMD_802_11_RSSI:
		ret = wlan_cmd_802_11_rssi(priv, CmdPtr);
		break;

	case HostCmd_CMD_802_11_AD_HOC_STOP:
		ret = libertas_cmd_80211_ad_hoc_stop(priv, CmdPtr);
		break;

	case HostCmd_CMD_802_11_ENABLE_RSN:
		ret = wlan_cmd_802_11_enable_rsn(priv, CmdPtr, cmd_action);
		break;

	case HostCmd_CMD_802_11_KEY_MATERIAL:
		ret = wlan_cmd_802_11_key_material(priv, CmdPtr,
						   cmd_action, cmd_oid,
						   pdata_buf);
		break;

	case HostCmd_CMD_802_11_PAIRWISE_TSC:
		break;
	case HostCmd_CMD_802_11_GROUP_TSC:
		break;

	case HostCmd_CMD_802_11_MAC_ADDRESS:
		ret = wlan_cmd_802_11_mac_address(priv, CmdPtr, cmd_action);
		break;

	case HostCmd_CMD_802_11_EEPROM_ACCESS:
		ret = wlan_cmd_802_11_eeprom_access(priv, CmdPtr,
						    cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_802_11_SET_AFC:
	case HostCmd_CMD_802_11_GET_AFC:

		CmdPtr->Command = cpu_to_le16(cmd_no);
		CmdPtr->Size =
		    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_AFC) +
				     S_DS_GEN);

		memmove(&CmdPtr->params.afc,
			pdata_buf, sizeof(struct HostCmd_DS_802_11_AFC));

		ret = WLAN_STATUS_SUCCESS;
		goto done;

	case HostCmd_CMD_802_11D_DOMAIN_INFO:
		ret = libertas_cmd_802_11d_domain_info(priv, CmdPtr,
						   cmd_no, cmd_action);
		break;

	case HostCmd_CMD_802_11_SLEEP_PARAMS:
		ret = wlan_cmd_802_11_sleep_params(priv, CmdPtr, cmd_action);
		break;
	case HostCmd_CMD_802_11_INACTIVITY_TIMEOUT:
		ret = wlan_cmd_802_11_inactivity_timeout(priv, CmdPtr,
							 cmd_action, pdata_buf);
		libertas_set_cmd_ctrl_node(priv, CmdNode, 0, 0, pdata_buf);
		break;

	case HostCmd_CMD_802_11_TPC_CFG:
		CmdPtr->Command = cpu_to_le16(HostCmd_CMD_802_11_TPC_CFG);
		CmdPtr->Size =
		    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_TPC_CFG) +
				     S_DS_GEN);

		memmove(&CmdPtr->params.tpccfg,
			pdata_buf, sizeof(struct HostCmd_DS_802_11_TPC_CFG));

		ret = WLAN_STATUS_SUCCESS;
		break;
	case HostCmd_CMD_802_11_LED_GPIO_CTRL:
		{
			struct MrvlIEtypes_LedGpio *gpio =
			    (struct MrvlIEtypes_LedGpio*)
			    CmdPtr->params.ledgpio.data;

			memmove(&CmdPtr->params.ledgpio,
				pdata_buf,
				sizeof(struct HostCmd_DS_802_11_LED_CTRL));

			CmdPtr->Command =
			    cpu_to_le16(HostCmd_CMD_802_11_LED_GPIO_CTRL);

#define ACTION_NUMLED_TLVTYPE_LEN_FIELDS_LEN 8
			CmdPtr->Size =
			    cpu_to_le16(gpio->Header.Len + S_DS_GEN +
					     ACTION_NUMLED_TLVTYPE_LEN_FIELDS_LEN);
			gpio->Header.Len = cpu_to_le16(gpio->Header.Len);

			ret = WLAN_STATUS_SUCCESS;
			break;
		}
	case HostCmd_CMD_802_11_PWR_CFG:
		CmdPtr->Command = cpu_to_le16(HostCmd_CMD_802_11_PWR_CFG);
		CmdPtr->Size =
		    cpu_to_le16(sizeof(struct HostCmd_DS_802_11_PWR_CFG) +
				     S_DS_GEN);
		memmove(&CmdPtr->params.pwrcfg, pdata_buf,
			sizeof(struct HostCmd_DS_802_11_PWR_CFG));

		ret = WLAN_STATUS_SUCCESS;
		break;
	case HostCmd_CMD_802_11_SLEEP_PERIOD:
		ret = wlan_cmd_802_11_sleep_period(priv, CmdPtr,
						   cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_BT_ACCESS:
		ret = wlan_cmd_bt_access(priv, CmdPtr, cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_FWT_ACCESS:
		ret = wlan_cmd_fwt_access(priv, CmdPtr, cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_MESH_ACCESS:
		ret = wlan_cmd_mesh_access(priv, CmdPtr, cmd_action, pdata_buf);
		break;

	case HostCmd_CMD_GET_TSF:
		CmdPtr->Command = cpu_to_le16(HostCmd_CMD_GET_TSF);
		CmdPtr->Size =
		    cpu_to_le16(sizeof(struct HostCmd_DS_GET_TSF)
				     + S_DS_GEN);
		ret = WLAN_STATUS_SUCCESS;
		break;
	case HostCmd_CMD_802_11_TX_RATE_QUERY:
		CmdPtr->Command =
		    cpu_to_le16(HostCmd_CMD_802_11_TX_RATE_QUERY);
		CmdPtr->Size =
		    cpu_to_le16(sizeof(struct HostCmd_TX_RATE_QUERY) +
				     S_DS_GEN);
		Adapter->TxRate = 0;
		ret = WLAN_STATUS_SUCCESS;
		break;
	default:
		dprintk(1, "PREP_CMD: unknown command- %#x\n", cmd_no);
		ret = WLAN_STATUS_FAILURE;
		break;
	}

	/* return error, since the command preparation failed */
	if (ret != WLAN_STATUS_SUCCESS) {
		dprintk(1, "PREP_CMD: Command preparation failed\n");
		libertas_cleanup_and_insert_cmd(priv, CmdNode);
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	CmdNode->CmdWaitQWoken = 0;

	libertas_queue_cmd(Adapter, CmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	libertas_sbi_reenable_host_interrupt(priv, 0x00);

	if (wait_option & HostCmd_OPTION_WAITFORRSP) {
		dprintk(1, "PREP_CMD: Wait for CMD response\n");
		wait_event_interruptible(CmdNode->cmdwait_q,
					 CmdNode->CmdWaitQWoken);
	}

	spin_lock_irqsave(&Adapter->driver_lock, flags);
	if (Adapter->CurCmdRetCode) {
		dprintk(1, "PREP_CMD: Command failed with return code=%d\n",
		       Adapter->CurCmdRetCode);
		Adapter->CurCmdRetCode = 0;
		ret = WLAN_STATUS_FAILURE;
	}
	Adapter->is_cmd_pending = 1;
	spin_unlock_irqrestore(&Adapter->driver_lock, flags);

done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function allocates the command buffer and link
 *  it to command free queue.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @return 		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_allocate_cmd_buffer(wlan_private * priv)
{
	int ret = WLAN_STATUS_SUCCESS;
	u32 ulBufSize;
	u32 i;
	struct CmdCtrlNode *TempCmdArray;
	u8 *pTempVirtualAddr;
	wlan_adapter *Adapter = priv->adapter;

	ENTER();

	/* Allocate and initialize CmdCtrlNode */
	ulBufSize = sizeof(struct CmdCtrlNode) * MRVDRV_NUM_OF_CMD_BUFFER;

	if (!(TempCmdArray = kmalloc(ulBufSize, GFP_KERNEL))) {
		dprintk(1,
		       "ALLOC_CMD_BUF: Failed to allocate TempCmdArray\n");
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	Adapter->CmdArray = TempCmdArray;
	memset(Adapter->CmdArray, 0, ulBufSize);

	/* Allocate and initialize command buffers */
	ulBufSize = MRVDRV_SIZE_OF_CMD_BUFFER;
	for (i = 0; i < MRVDRV_NUM_OF_CMD_BUFFER; i++) {
		if (!(pTempVirtualAddr = kmalloc(ulBufSize, GFP_KERNEL))) {
			dprintk(1,
			       "ALLOC_CMD_BUF: pTempVirtualAddr: out of memory\n");
			ret = WLAN_STATUS_FAILURE;
			goto done;
		}

		memset(pTempVirtualAddr, 0, ulBufSize);

		/* Update command buffer virtual */
		TempCmdArray[i].BufVirtualAddr = pTempVirtualAddr;
	}

	for (i = 0; i < MRVDRV_NUM_OF_CMD_BUFFER; i++) {
		init_waitqueue_head(&TempCmdArray[i].cmdwait_q);
		libertas_cleanup_and_insert_cmd(priv, &TempCmdArray[i]);
	}

	ret = WLAN_STATUS_SUCCESS;
      done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function frees the command buffer.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @return 		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_free_cmd_buffer(wlan_private * priv)
{
	u32 ulBufSize;
	unsigned int i;
	struct CmdCtrlNode *TempCmdArray;
	wlan_adapter *Adapter = priv->adapter;

	ENTER();

	/* need to check if cmd array is allocated or not */
	if (Adapter->CmdArray == NULL) {
		dprintk(1, "FREE_CMD_BUF: CmdArray is Null\n");
		goto done;
	}

	TempCmdArray = Adapter->CmdArray;

	/* Release shared memory buffers */
	ulBufSize = MRVDRV_SIZE_OF_CMD_BUFFER;
	for (i = 0; i < MRVDRV_NUM_OF_CMD_BUFFER; i++) {
		if (TempCmdArray[i].BufVirtualAddr) {
			dprintk(1, "Free all the array\n");
			kfree(TempCmdArray[i].BufVirtualAddr);
			TempCmdArray[i].BufVirtualAddr = NULL;
		}
	}

	/* Release CmdCtrlNode */
	if (Adapter->CmdArray) {
		dprintk(1, "Free CmdArray\n");
		kfree(Adapter->CmdArray);
		Adapter->CmdArray = NULL;
	}

      done:
	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function gets a free command node if available in
 *  command free queue.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @return CmdCtrlNode A pointer to CmdCtrlNode structure or NULL
 */
struct CmdCtrlNode *libertas_get_free_cmd_ctrl_node(wlan_private * priv)
{
	struct CmdCtrlNode *TempNode;
	wlan_adapter *Adapter = priv->adapter;
	ulong flags;

	ENTER();

	if (!Adapter)
		return NULL;

	spin_lock_irqsave(&Adapter->driver_lock, flags);

	if (!list_empty(&Adapter->CmdFreeQ)) {
		TempNode = (struct CmdCtrlNode *)Adapter->CmdFreeQ.next;
		list_del((struct list_head *)TempNode);
	} else {
		dprintk(1, "GET_CMD_NODE: CmdCtrlNode is not available\n");
		TempNode = NULL;
	}

	spin_unlock_irqrestore(&Adapter->driver_lock, flags);

	if (TempNode) {
		dprintk(1, "GET_CMD_NODE: CmdCtrlNode available\n");
		dprintk(1, "GET_CMD_NODE: CmdCtrlNode Address = %p\n",
		       TempNode);
		CleanUpCmdCtrlNode(TempNode);
	}

	LEAVE();
	return TempNode;
}

/** 
 *  @brief This function cleans command node.
 *  
 *  @param pTempNode	A pointer to CmdCtrlNode structure
 *  @return 		n/a
 */
static void CleanUpCmdCtrlNode(struct CmdCtrlNode *pTempNode)
{
	ENTER();

	if (!pTempNode)
		return;
	pTempNode->CmdWaitQWoken = 1;
	wake_up_interruptible(&pTempNode->cmdwait_q);
	pTempNode->Status = 0;
	pTempNode->cmd_oid = (u32) 0;
	pTempNode->wait_option = 0;
	pTempNode->pdata_buf = NULL;

	if (pTempNode->BufVirtualAddr != NULL)
		memset(pTempNode->BufVirtualAddr, 0, MRVDRV_SIZE_OF_CMD_BUFFER);

	LEAVE();
	return;
}

/** 
 *  @brief This function initializes the command node.
 *  
 *  @param priv		A pointer to wlan_private structure
 *  @param pTempNode	A pointer to CmdCtrlNode structure
 *  @param cmd_oid	cmd oid: treated as sub command
 *  @param wait_option	wait option: wait response or not
 *  @param pdata_buf	A pointer to informaion buffer
 *  @return 		WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
void libertas_set_cmd_ctrl_node(wlan_private * priv,
		    struct CmdCtrlNode *pTempNode,
		    u32 cmd_oid, u16 wait_option, void *pdata_buf)
{
	ENTER();

	if (!pTempNode)
		return;

	pTempNode->cmd_oid = cmd_oid;
	pTempNode->wait_option = wait_option;
	pTempNode->pdata_buf = pdata_buf;

	LEAVE();
}

/** 
 *  @brief This function executes next command in command
 *  pending queue. It will put fimware back to PS mode
 *  if applicable.
 *  
 *  @param priv     A pointer to wlan_private structure
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_execute_next_command(wlan_private * priv)
{
	wlan_adapter *Adapter = priv->adapter;
	struct CmdCtrlNode *CmdNode = NULL;
	struct HostCmd_DS_COMMAND *CmdPtr;
	ulong flags;
	int ret = WLAN_STATUS_SUCCESS;

	ENTER();

	if (!Adapter) {
		printk(KERN_ALERT "EXEC_NEXT_CMD: Adapter is NULL\n");
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	spin_lock_irqsave(&Adapter->driver_lock, flags);

	if (Adapter->CurCmd) {
		printk(KERN_ALERT "EXEC_NEXT_CMD: there is command in processing!\n");
		spin_unlock_irqrestore(&Adapter->driver_lock, flags);
		ret = WLAN_STATUS_FAILURE;
		goto done;
	}

	if (!list_empty(&Adapter->CmdPendingQ)) {
		CmdNode = (struct CmdCtrlNode *)
		    Adapter->CmdPendingQ.next;
	}

	spin_unlock_irqrestore(&Adapter->driver_lock, flags);

	if (CmdNode) {
		dprintk(1,
		       "EXEC_NEXT_CMD: Got next command from CmdPendingQ\n");
		CmdPtr = (struct HostCmd_DS_COMMAND *)CmdNode->BufVirtualAddr;

		if (Is_Command_Allowed_In_PS(CmdPtr->Command)) {
			if ((Adapter->PSState == PS_STATE_SLEEP)
			    || (Adapter->PSState == PS_STATE_PRE_SLEEP)
			    ) {
				dprintk(1,
				       "EXEC_NEXT_CMD: Cannot send cmd 0x%x in PSState %d\n",
				       CmdPtr->Command, Adapter->PSState);
				ret = WLAN_STATUS_FAILURE;
				goto done;
			}
			dprintk(1, "EXEC_NEXT_CMD: OK to send command "
			       "0x%x in PSState %d\n",
			       CmdPtr->Command, Adapter->PSState);
		} else if (Adapter->PSState != PS_STATE_FULL_POWER) {
			/*
			 * 1. Non-PS command: 
			 * Queue it. set NeedToWakeup to TRUE if current state 
			 * is SLEEP, otherwise call libertas_ps_wakeup to send Exit_PS.
			 * 2. PS command but not Exit_PS: 
			 * Ignore it.
			 * 3. PS command Exit_PS:
			 * Set NeedToWakeup to TRUE if current state is SLEEP, 
			 * otherwise send this command down to firmware
			 * immediately.
			 */
			if (CmdPtr->Command !=
			    cpu_to_le16(HostCmd_CMD_802_11_PS_MODE)) {
				/*  Prepare to send Exit PS,
				 *  this non PS command will be sent later */
				if ((Adapter->PSState == PS_STATE_SLEEP)
				    || (Adapter->PSState == PS_STATE_PRE_SLEEP)
				    ) {
					/* w/ new scheme, it will not reach here.
					   since it is blocked in main_thread. */
					Adapter->NeedToWakeup = 1;
				} else
					libertas_ps_wakeup(priv, 0);

				ret = WLAN_STATUS_SUCCESS;
				goto done;
			} else {
				/*
				 * PS command. Ignore it if it is not Exit_PS. 
				 * otherwise send it down immediately.
				 */
				struct HostCmd_DS_802_11_PS_MODE *psm =
				    &CmdPtr->params.psmode;
				
				dprintk(1,
				       "EXEC_NEXT_CMD: PS cmd- Action=0x%x\n",
				       psm->Action);
				if (psm->Action !=
				    cpu_to_le16(HostCmd_SubCmd_Exit_PS)) {
					dprintk(1,	
					       "EXEC_NEXT_CMD: Ignore Enter PS cmd\n");
					list_del((struct list_head *)CmdNode);
					libertas_cleanup_and_insert_cmd(priv, CmdNode);

					ret = WLAN_STATUS_SUCCESS;
					goto done;
				}

				if ((Adapter->PSState == PS_STATE_SLEEP)
				    || (Adapter->PSState == PS_STATE_PRE_SLEEP)
				    ) {
					dprintk(1,
					       "EXEC_NEXT_CMD: Ignore ExitPS cmd in sleep\n");
					list_del((struct list_head *)CmdNode);
					libertas_cleanup_and_insert_cmd(priv, CmdNode);
					Adapter->NeedToWakeup = 1;

					ret = WLAN_STATUS_SUCCESS;
					goto done;
				}

				dprintk(1,
				       "EXEC_NEXT_CMD: Sending Exit_PS down...\n");
			}
		}
		list_del((struct list_head *)CmdNode);
		dprintk(1, "EXEC_NEXT_CMD: Sending 0x%04X Command\n",
		       CmdPtr->Command);
		DownloadCommandToStation(priv, CmdNode);
	} else {
		/*
		 * check if in power save mode, if yes, put the device back
		 * to PS mode
		 */
		if ((Adapter->PSMode != Wlan802_11PowerModeCAM) &&
		    (Adapter->PSState == PS_STATE_FULL_POWER) &&
		    (Adapter->MediaConnectStatus == WlanMediaStateConnected)) {
			if (Adapter->SecInfo.WPAEnabled
			    || Adapter->SecInfo.WPA2Enabled) {
				/* check for valid WPA group keys */
				if (Adapter->wpa_mcast_key.len
				    || Adapter->wpa_unicast_key.len) {
					dprintk(1,
					       "EXEC_NEXT_CMD: WPA enabled and GTK_SET"
					       " go back to PS_SLEEP");
					libertas_ps_sleep(priv, 0);
				}
			} else {
				dprintk(1,
				       "EXEC_NEXT_CMD: Command PendQ is empty,"
				       " go back to PS_SLEEP");
				libertas_ps_sleep(priv, 0);
			}
		}
	}

	ret = WLAN_STATUS_SUCCESS;
      done:
	LEAVE();
	return ret;
}

/** 
 *  @brief This function sends customized event to application.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @para str	   A pointer to event string
 *  @return 	   n/a
 */
void libertas_send_iwevcustom_event(wlan_private * priv, s8 * str)
{
	union iwreq_data iwrq;
	u8 buf[50];

	ENTER();

	memset(&iwrq, 0, sizeof(union iwreq_data));
	memset(buf, 0, sizeof(buf));

	snprintf(buf, sizeof(buf) - 1, "%s", str);

	iwrq.data.pointer = buf;
	iwrq.data.length = strlen(buf) + 1 + IW_EV_LCP_LEN;

	/* Send Event to upper layer */
	dprintk(1, "Event Indication string = %s\n",
	       (char *)iwrq.data.pointer);
	dprintk(1, "Event Indication String Length = %d\n", iwrq.data.length);

	dprintk(1, "Sending wireless event IWEVCUSTOM for %s\n", str);
	wireless_send_event(priv->wlan_dev.netdev, IWEVCUSTOM, &iwrq, buf);

	LEAVE();
	return;
}

/** 
 *  @brief This function sends sleep confirm command to firmware.
 *  
 *  @param priv    A pointer to wlan_private structure
 *  @param cmdptr  A pointer to the command
 *  @param size	   the size of command
 *  @return 	   WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int SendConfirmSleep(wlan_private * priv, u8 * CmdPtr, u16 size)
{
	unsigned long flags;
	wlan_adapter *Adapter = priv->adapter;
	int ret = WLAN_STATUS_SUCCESS;

	ENTER();

	dprintk(1, "SEND_SLEEPC_CMD: Before download, Size of cmd = %d\n",
	       size);

	HEXDUMP("SEND_SLEEPC_CMD: Sleep confirm Command", CmdPtr, size);

	ret = libertas_sbi_host_to_card(priv, MVMS_CMD, CmdPtr, size);
	priv->wlan_dev.dnld_sent = DNLD_RES_RECEIVED;

	spin_lock_irqsave(&Adapter->driver_lock, flags);
	if (Adapter->IntCounter || Adapter->CurrentTxSkb)
		dprintk(1, "SEND_SLEEPC_CMD: IntCounter=%d CurrentTxSkb=%p\n",
		       Adapter->IntCounter, Adapter->CurrentTxSkb);
	spin_unlock_irqrestore(&Adapter->driver_lock, flags);

	if (ret) {
		printk(KERN_ALERT
		       "SEND_SLEEPC_CMD: Host to Card Failed for Confirm Sleep\n");
	} else {
		spin_lock_irqsave(&Adapter->driver_lock, flags);
		if (!Adapter->IntCounter) {
			Adapter->PSState = PS_STATE_SLEEP;
		} else {
			dprintk(1, "SEND_SLEEPC_CMD: After sent,IntC=%d\n",
			       Adapter->IntCounter);
		}
		spin_unlock_irqrestore(&Adapter->driver_lock, flags);

		dprintk(1, "SEND_SLEEPC_CMD: Sent Confirm Sleep command\n");
		dprintk(1, "+");
	}

	LEAVE();
	return ret;
}

/** 
 *  @brief This function sends Enter_PS command to firmware.
 *  
 *  @param priv    	A pointer to wlan_private structure
 *  @param wait_option	wait response or not
 *  @return 	   	n/a 
 */
void libertas_ps_sleep(wlan_private * priv, int wait_option)
{

	ENTER();

	/* 
	 * PS is currently supported only in Infrastructure Mode 
	 * Remove this check if it is to be supported in IBSS mode also 
	 */

	libertas_prepare_and_send_command(priv, HostCmd_CMD_802_11_PS_MODE,
			      HostCmd_SubCmd_Enter_PS, wait_option, 0, NULL);

	LEAVE();
	return;
}

/** 
 *  @brief This function sends Eixt_PS command to firmware.
 *  
 *  @param priv    	A pointer to wlan_private structure
 *  @param wait_option	wait response or not
 *  @return 	   	n/a 
 */
void libertas_ps_wakeup(wlan_private * priv, int wait_option)
{
	enum WLAN_802_11_POWER_MODE LocalPSMode;

	ENTER();

	LocalPSMode = Wlan802_11PowerModeCAM;

	dprintk(1, "Exit_PS: LocalPSMode = %d\n", LocalPSMode);

	libertas_prepare_and_send_command(priv, HostCmd_CMD_802_11_PS_MODE,
			      HostCmd_SubCmd_Exit_PS,
			      wait_option, 0, &LocalPSMode);

	LEAVE();
	return;
}

/** 
 *  @brief This function checks condition and prepares to
 *  send sleep confirm command to firmware if ok.
 *  
 *  @param priv    	A pointer to wlan_private structure
 *  @param PSMode  	Power Saving mode
 *  @return 	   	n/a 
 */
void libertas_ps_confirm_sleep(wlan_private * priv, u16 PSMode)
{
	unsigned long flags =0;
	wlan_adapter *Adapter = priv->adapter;
	u8 allowed = 1;

	ENTER();

	if (priv->wlan_dev.dnld_sent) {
		allowed = 0;
		dprintk(1, "D");
	}

	spin_lock_irqsave(&Adapter->driver_lock, flags);
	if (Adapter->CurCmd) {
		allowed = 0;
		dprintk(1, "C");
	}
	if (Adapter->IntCounter > 0) {
		allowed = 0;
		dprintk(1, "I%d", Adapter->IntCounter);
	}
	spin_unlock_irqrestore(&Adapter->driver_lock, flags);

	if (allowed) {
		dprintk(1, "Sending libertas_ps_confirm_sleep\n");
		SendConfirmSleep(priv, (u8 *) & Adapter->libertas_ps_confirm_sleep,
				 sizeof(struct PS_CMD_ConfirmSleep));
	} else {
		dprintk(1, "Sleep Confirm has been delayed\n");
	}

	LEAVE();
}
