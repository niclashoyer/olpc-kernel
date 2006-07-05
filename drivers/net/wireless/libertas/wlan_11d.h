/** @file wlan_11d.h
  * @brief This header file contains data structures and 
  * function declarations of 802.11d   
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
Change log:
	09/26/05: add Doxygen format comments 
 ************************************************************/

#ifndef _WLAN_11D_
#define _WLAN_11D_

#include "wlan_types.h"
#include "wlan_defs.h"

#define MAX_CHAN_NUM				255

#define UNIVERSAL_REGION_CODE			0xff

/** (Beaconsize(256)-5(IEId,len,contrystr(3))/3(FirstChan,NoOfChan,MaxPwr) 
 */
#define MRVDRV_MAX_SUBBAND_802_11D		83

#define COUNTRY_CODE_LEN			3
#define MAX_NO_OF_CHAN 				40

struct HostCmd_DS_COMMAND;

enum state_11d {
	DISABLE_11D,
	ENABLE_11D,
};

/** Data structure for Country IE*/
struct IEEEtypes_SubbandSet {
	u8 FirstChan;
	u8 NoOfChan;
	u8 MaxTxPwr;
} __attribute__ ((packed));

struct IEEEtypes_CountryInfoSet {
	u8 ElementId;
	u8 Len;
	u8 CountryCode[COUNTRY_CODE_LEN];
	struct IEEEtypes_SubbandSet Subband[1];
};

struct IEEEtypes_CountryInfoFullSet {
	u8 ElementId;
	u8 Len;
	u8 CountryCode[COUNTRY_CODE_LEN];
	struct IEEEtypes_SubbandSet Subband[MRVDRV_MAX_SUBBAND_802_11D];
} __attribute__ ((packed));

struct MrvlIEtypes_DomainParamSet {
	struct MrvlIEtypesHeader Header;
	u8 CountryCode[COUNTRY_CODE_LEN];
	struct IEEEtypes_SubbandSet Subband[1];
} __attribute__ ((packed));

/** Define data structure for HostCmd_CMD_802_11D_DOMAIN_INFO */
struct HostCmd_DS_802_11D_DOMAIN_INFO {
	u16 Action;
	struct MrvlIEtypes_DomainParamSet Domain;
} __attribute__ ((packed));

/** Define data structure for HostCmd_RET_802_11D_DOMAIN_INFO */
struct HostCmd_DS_802_11D_DOMAIN_INFO_RSP {
	u16 Action;
	struct MrvlIEtypes_DomainParamSet Domain;
} __attribute__ ((packed));

/** domain regulatory information */
struct wlan_802_11d_domain_reg {
	/** country Code*/
	u8 CountryCode[COUNTRY_CODE_LEN];
	/** No. of subband*/
	u8 NoOfSubband;
	struct IEEEtypes_SubbandSet Subband[MRVDRV_MAX_SUBBAND_802_11D];
};

struct chan_power_11d {
	u8 chan;
	u8 pwr;
} __attribute__ ((packed));

struct parsed_region_chan_11d {
	u8 band;
	u8 region;
	s8 CountryCode[COUNTRY_CODE_LEN];
	struct chan_power_11d chanPwr[MAX_NO_OF_CHAN];
	u8 NoOfChan;
} __attribute__ ((packed));

/** Data for state machine */
struct wlan_802_11d_state {
	/** True for Enabling  11D*/
	u8 Enable11D;
};

struct region_code_mapping {
	s8 region[COUNTRY_CODE_LEN];
	u8 code;
};

/* function prototypes*/
int wlan_generate_domain_info_11d(struct parsed_region_chan_11d
				  *parsed_region_chan,
				  struct wlan_802_11d_domain_reg * domaininfo);

int wlan_parse_domain_info_11d(struct IEEEtypes_CountryInfoFullSet* CountryInfo,
			       u8 band,
			       struct parsed_region_chan_11d 
				*parsed_region_chan);

u8 wlan_get_scan_type_11d(u8 chan,
			  struct parsed_region_chan_11d *parsed_region_chan);

u32 chan_2_freq(u8 chan, u8 band);

int wlan_set_domain_info_11d(wlan_private * priv);

enum state_11d wlan_get_state_11d(wlan_private * priv);

void wlan_init_11d(wlan_private * priv);

int wlan_enable_11d(wlan_private * priv, enum state_11d flag);

int wlan_set_universaltable(wlan_private * priv, u8 band);

struct region_channel;
void wlan_generate_parsed_region_chan_11d(struct region_channel *region,
					  struct parsed_region_chan_11d *
					  parsed_region_chan);

int wlan_cmd_802_11d_domain_info(wlan_private * priv,
				 struct HostCmd_DS_COMMAND *cmd, u16 cmdno,
				 u16 CmdOption);

struct iwreq;
int wlan_cmd_enable_11d(wlan_private * priv, struct iwreq *wrq);

int wlan_ret_802_11d_domain_info(wlan_private * priv,
				 struct HostCmd_DS_COMMAND *resp);

int wlan_parse_dnld_countryinfo_11d(wlan_private * priv);

int wlan_create_dnld_countryinfo_11d(wlan_private * priv);

#endif				/* _WLAN_11D_ */
