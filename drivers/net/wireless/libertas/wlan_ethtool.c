
#include <linux/netdevice.h>
#include <linux/ethtool.h>
#include <linux/delay.h>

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

#define LIBERTAS_EEPROM_LEN 16384


static int libertas_ethtool_get_eeprom_len(struct net_device *dev)
{
	return LIBERTAS_EEPROM_LEN;
}

static int libertas_ethtool_get_eeprom(struct net_device *dev,
                                  struct ethtool_eeprom *eeprom, u8 * bytes)
{
	wlan_private *priv = (wlan_private *) dev->priv;
	wlan_adapter *Adapter = priv->adapter;
	wlan_ioctl_regrdwr regctrl;
	char *ptr;
	int ret;

	regctrl.Action = 0;
	regctrl.Offset = eeprom->offset;
	regctrl.NOB = eeprom->len;

	if (eeprom->offset + eeprom->len > LIBERTAS_EEPROM_LEN)
		return -EINVAL;

//      mutex_lock(&priv->mutex);

	Adapter->pRdeeprom =
		    (char *)kmalloc(eeprom->len+sizeof(regctrl), GFP_KERNEL);
	if (!Adapter->pRdeeprom)
		return -ENOMEM;
	memcpy(Adapter->pRdeeprom, &regctrl, sizeof(regctrl));

	/* +14 is for Action, Offset, and NOB in
	 * response */
	PRINTM(INFO, "Action:%d Offset: %x NOB: %02x\n",
	       regctrl.Action, regctrl.Offset, regctrl.NOB);

	ret = libertas_prepare_and_send_command(priv,
				    HostCmd_CMD_802_11_EEPROM_ACCESS,
				    regctrl.Action,
				    HostCmd_OPTION_WAITFORRSP, 0,
				    &regctrl);

	if (ret) {
		if (Adapter->pRdeeprom)
			kfree(Adapter->pRdeeprom);
		LEAVE();
			return ret;
	}

	mdelay(10);

	ptr = (char *)Adapter->pRdeeprom;

	/* skip the command header, but include the "Value" u32 variable */
	ptr = ptr + sizeof(wlan_ioctl_regrdwr) - 4;

	/*
	 * Return the result back to the user
	 */
	memcpy(bytes, ptr, eeprom->len);

	if (Adapter->pRdeeprom)
		kfree(Adapter->pRdeeprom);
//	mutex_unlock(&priv->mutex);

        return 0;
}


struct ethtool_ops libertas_ethtool_ops = {
	.get_drvinfo = libertas_ethtool_get_drvinfo,
	.get_eeprom =  libertas_ethtool_get_eeprom,
	.get_eeprom_len = libertas_ethtool_get_eeprom_len,
};
 
