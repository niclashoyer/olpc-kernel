
#include <linux/netdevice.h>
#include <linux/ethtool.h>

#include "host.h"
#include "sbi.h"
#include "wlan_decl.h"
#include "wlan_defs.h"
#include "wlan_dev.h"
#include "wlan_join.h"
#include "wlan_wext.h"

static void libertas_ethtool_get_drvinfo(struct net_device *dev,
					 struct ethtool_drvinfo *info)
{
	wlan_private *priv = (wlan_private *) dev->priv;
	char fwver[32];

	libertas_get_fwversion(priv->adapter, fwver, sizeof(fwver) - 1);

	strcpy(info->driver, "libertas");
	strcpy(info->version, libertas_driver_version);
	strcpy(info->fw_version, fwver);

//	FIXME: report correct EEPROM len
//	info->eedump_len = 0;
}

struct ethtool_ops libertas_ethtool_ops = {
	get_drvinfo: libertas_ethtool_get_drvinfo,
};
 
