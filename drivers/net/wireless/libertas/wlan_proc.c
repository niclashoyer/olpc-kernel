/** @file wlan_proc.c
  * @brief This file contains functions for proc fin proc file.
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
	
********************************************************/

#include <linux/proc_fs.h>
#include <linux/netdevice.h>

#include "wlan_decl.h"
#include "wlan_defs.h"
#include "wlan_dev.h"

static char *szStates[] = {
	"Connected",
	"Disconnected"
};

/** 
 *  @brief proc read function
 *
 *  @param page	   pointer to buffer
 *  @param start   read data starting position
 *  @param offset  offset
 *  @param count   counter 
 *  @param eof     end of file flag
 *  @param data    data to output
 *  @return 	   number of output data
 */
static int wlan_proc_read(char *page, char **start, off_t offset,
			  int count, int *eof, void *data)
{
#ifdef CONFIG_PROC_FS
	char *p = page;
	struct net_device *netdev = data;
	char fmt[64];
	wlan_private *priv = netdev->priv;
#endif

	if (offset != 0) {
		*eof = 1;
		goto exit;
	}

	libertas_get_version(priv->adapter, fmt, sizeof(fmt) - 1);

	p += sprintf(p, "libertas_driver_version = %s", fmt);
	p += sprintf(p, "State=\"%s\"\n",
		     szStates[priv->adapter->MediaConnectStatus]);

	p += sprintf(p, "region_code = \"%02x\"\n",
		     (u32) priv->adapter->RegionCode);

exit:
	return (p - page);
}

/** 
 *  @brief create wlan proc file
 *
 *  @param priv	   pointer wlan_private
 *  @param dev     pointer net_device
 *  @return 	   N/A
 */
void libertas_proc_entry(wlan_private * priv, struct net_device *dev)
{

#ifdef	CONFIG_PROC_FS
	PRINTM(INFO, "Creating Proc Interface\n");

	if (!priv->proc_entry) {
		priv->proc_entry = proc_mkdir("wlan", proc_net);

		if (priv->proc_entry) {
			priv->proc_dev = create_proc_read_entry
			    ("info", 0, priv->proc_entry, wlan_proc_read, dev);
		}
	}
#endif
}

/** 
 *  @brief remove proc file
 *
 *  @param priv	   pointer wlan_private
 *  @return 	   N/A
 */
void libertas_proc_remove(wlan_private * priv)
{
#ifdef CONFIG_PROC_FS
	if (priv->proc_entry)
		remove_proc_entry("info", priv->proc_entry);
	remove_proc_entry("wlan", proc_net);
#endif
}
