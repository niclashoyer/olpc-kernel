
#include <linux/module.h>
#include <linux/dcache.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <net/iw_handler.h>
#include "wlan_dev.h"
#include "wlan_decl.h"
#include "host.h"

static struct dentry *libertas_dir = NULL;
static const int big_buffer_len = 4096;
static char big_buffer[4096];
static DECLARE_MUTEX(big_buffer_sem);

static char *szStates[] = {
	"Connected",
	"Disconnected"
};

void libertas_debug_init(wlan_private * priv, struct net_device *dev);

static int open_file_generic(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static ssize_t write_file_dummy(struct file *file, const char __user *buf,
                                size_t count, loff_t *ppos)
{
        return -EINVAL;
}

static ssize_t libertas_dev_info(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	size_t pos = 0;
	const size_t len = big_buffer_len;
	char *buf = big_buffer;
	ssize_t res;

	down(&big_buffer_sem);

	pos += snprintf(buf+pos, len-pos, "state = %s\n",
				szStates[priv->adapter->MediaConnectStatus]);
	pos += snprintf(buf+pos, len-pos, "region_code = %02x\n",
				(u32) priv->adapter->RegionCode);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);

	up(&big_buffer_sem);

	return res;
}


static ssize_t libertas_getscantable(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	size_t pos = 0;
	const size_t len = big_buffer_len;
	char *buf = big_buffer;
	int numScansDone = 0, res;

	down(&big_buffer_sem);

	pos += snprintf(buf+pos, len-pos,
			"---------------------------------------");
	pos += snprintf(buf+pos, len-pos,
			"---------------------------------------\n");
	pos += snprintf(buf+pos, len-pos,
		"# | ch  | ss  |       bssid       |   cap    |    TSF   | Qual | SSID \n");
	pos += snprintf(buf+pos, len-pos,
		"---------------------------------------");
	pos += snprintf(buf+pos, len-pos,
		"---------------------------------------\n");

	while (numScansDone < priv->adapter->NumInScanTable) {
		struct bss_descriptor *pbssinfo;
		u16 cap;

		pbssinfo = &priv->adapter->ScanTable[numScansDone];
		memcpy(&cap, &pbssinfo->Cap, sizeof(cap));
		pos += snprintf(buf+pos, len-pos, 
			"%02u| %03d | %03ld | %02x:%02x:%02x:%02x:%02x:%02x |",
			numScansDone, pbssinfo->Channel, pbssinfo->Rssi, 
			pbssinfo->MacAddress[0], pbssinfo->MacAddress[1],
			pbssinfo->MacAddress[2], pbssinfo->MacAddress[3],
			pbssinfo->MacAddress[4], pbssinfo->MacAddress[5]);
		pos += snprintf(buf+pos, len-pos, " %04x-", cap);
		pos += snprintf(buf+pos, len-pos, "%c%c%c |",
				pbssinfo->Cap.Ibss ? 'A' : 'I',
				pbssinfo->Cap.Privacy ? 'P' : ' ',
				pbssinfo->Cap.SpectrumMgmt ? 'S' : ' ');
		pos += snprintf(buf+pos, len-pos, " %08llx |", pbssinfo->networkTSF);
		pos += snprintf(buf+pos, len-pos, " %d |", 
			SCAN_RSSI(priv->adapter->ScanTable[numScansDone].Rssi));

		pos += snprintf(buf+pos, len-pos, " %s\n", pbssinfo->Ssid.Ssid);

		numScansDone++;
	}

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);

	up(&big_buffer_sem);

	return res;
}

static ssize_t libertas_sleepparams_write(struct file *file,
				const char __user *user_buf, size_t count,
				loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t buf_size, res;
	int p1, p2, p3, p4, p5, p6;
	struct sleep_params sp;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, user_buf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%d %d %d %d %d %d", &p1, &p2, &p3, &p4, &p5, &p6);
	if (res != 6) {
		res = -EFAULT;
		goto out_unlock;
	}
	sp.sp_error = p1;
	sp.sp_offset = p2;
	sp.sp_stabletime = p3;
	sp.sp_calcontrol = p4;
	sp.sp_extsleepclk = p5;
	sp.sp_reserved = p6;

	memcpy(&priv->adapter->sp, &sp, sizeof(struct sleep_params));

        res = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_802_11_SLEEP_PARAMS,
				HostCmd_ACT_GEN_SET,
				HostCmd_OPTION_WAITFORRSP, 0, NULL);

	if (!res)
		res = count;
	else 
		res = -EINVAL;

out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_sleepparams_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	char *buf = big_buffer;
	ssize_t res;
	size_t pos = 0;
	ssize_t len = big_buffer_len;

	down(&big_buffer_sem);

        res = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_802_11_SLEEP_PARAMS,
				HostCmd_ACT_GEN_GET,
				HostCmd_OPTION_WAITFORRSP, 0, NULL);
	if (res) {
		res = -EFAULT;
		goto out_unlock;
	}

	pos += snprintf(buf, len, "%d %d %d %d %d %d\n", adapter->sp.sp_error,
			adapter->sp.sp_offset, adapter->sp.sp_stabletime,
			adapter->sp.sp_calcontrol, adapter->sp.sp_extsleepclk,
			adapter->sp.sp_reserved);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);

out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_extscan(struct file *file, const char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	struct WLAN_802_11_SSID extscan_ssid;
	union iwreq_data wrqu;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}

	memcpy(&extscan_ssid.Ssid, buf, strlen(buf)-1);
	extscan_ssid.SsidLength = strlen(buf)-1;

	libertas_send_specific_SSID_scan(priv, &extscan_ssid, 1);

	memset(&wrqu, 0, sizeof(union iwreq_data));
	wireless_send_event(priv->wlan_dev.netdev, SIOCGIWSCAN, &wrqu, NULL);

out_unlock:
	up(&big_buffer_sem);

	return count;
}

int libertas_parse_chan(char *buf, size_t count,
			struct wlan_ioctl_user_scan_cfg *scan_cfg, int dur)
{
	char *start, *end, *hold, *str;
	int i = 0;

	start = strstr(buf, "chan=");
	if (!start)
		return -EINVAL;
	start += 5;
	end = strstr(start, " ");
	if (!end)
		end = buf + count;
	hold = kzalloc((end - start)+1, GFP_KERNEL);
	if (!hold)
		return -ENOMEM;
	strncpy(hold, start, end - start);
	hold[(end-start)+1] = '\0';
	while(hold && (str = strsep(&hold, ","))) {
		int chan;
		char band, passive = 0;
		sscanf(str, "%d%c%c", &chan, &band, &passive);
		scan_cfg->chanList[i].chanNumber = chan;
		scan_cfg->chanList[i].scanType = passive ? 1 : 0;
		if (band == 'b' || band == 'g')
			scan_cfg->chanList[i].radioType = 0;
		else if (band == 'a')
			scan_cfg->chanList[i].radioType = 1;

		scan_cfg->chanList[i].scanTime = dur;
		i++;
	}

	kfree(hold);
	return i;
}

static void libertas_parse_bssid(char *buf, size_t count,
                        struct wlan_ioctl_user_scan_cfg *scan_cfg)
{
	char *hold;
	unsigned int mac[ETH_ALEN];
	int i;
	
	hold = strstr(buf, "bssid=");
	if (!hold)
		return;
	hold += 6;
	sscanf(hold, "%2x:%2x:%2x:%2x:%2x:%2x", mac, mac+1, mac+2, mac+3, 
			mac+4, mac+5);
	for(i=0;i<ETH_ALEN;i++)
		scan_cfg->specificBSSID[i] = mac[i];
}

static void libertas_parse_ssid(char *buf, size_t count,
                        struct wlan_ioctl_user_scan_cfg *scan_cfg)
{
	char *hold, *end;
	ssize_t size;

	hold = strstr(buf, "ssid=");
	if (!hold)
		return;
	hold += 5;
	end = strstr(hold, " ");
	if (!end)
		end = buf + count - 1;

	size = min(IW_ESSID_MAX_SIZE, end - hold);
	strncpy(scan_cfg->specificSSID, hold, size);

	return;
}	

static void libertas_parse_keep(char *buf, size_t count,
                        struct wlan_ioctl_user_scan_cfg *scan_cfg)
{
	char *hold;
	int val;

	hold = strstr(buf, "keep=");
	if (!hold)
		return;
	hold += 5;
	sscanf(hold, "%d", &val);

	if (val != 0)
		val = 1;

	scan_cfg->keepPreviousScan = val;
	return;
}

static int libertas_parse_dur(char *buf, size_t count,
                        struct wlan_ioctl_user_scan_cfg *scan_cfg)
{
	char *hold;
	int val;

	hold = strstr(buf, "dur=");
	if (!hold)
		return 0;
	hold += 4;
	sscanf(hold, "%d", &val);

	return val;
}

static void libertas_parse_probes(char *buf, size_t count,
                        struct wlan_ioctl_user_scan_cfg *scan_cfg)
{
	char *hold;
	int val;

	hold = strstr(buf, "probes=");
	if (!hold)
		return;
	hold += 7;
	sscanf(hold, "%d", &val);

	scan_cfg->numProbes = val;

	return;
}

static void libertas_parse_type(char *buf, size_t count,
                        struct wlan_ioctl_user_scan_cfg *scan_cfg)
{
	char *hold;
	int val;

	hold = strstr(buf, "type=");
	if (!hold)
		return;
	hold += 5;
	sscanf(hold, "%d", &val);

	/* type=1,2 or 3 */
	if (val < 1 || val > 3)
		return;

	scan_cfg->bssType = val;
	
	return;
}

static ssize_t libertas_setuserscan(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	struct wlan_ioctl_user_scan_cfg *scan_cfg;
	union iwreq_data wrqu;
	int dur;

	scan_cfg = kzalloc(sizeof(struct wlan_ioctl_user_scan_cfg), GFP_KERNEL);
	if (!scan_cfg)
		return -ENOMEM;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}

	scan_cfg->bssType = WLAN_SCAN_BSS_TYPE_ANY;

	dur = libertas_parse_dur(buf, count, scan_cfg);
	libertas_parse_chan(buf, count, scan_cfg, dur);
	libertas_parse_bssid(buf, count, scan_cfg);
	libertas_parse_ssid(buf, count, scan_cfg);
	libertas_parse_keep(buf, count, scan_cfg);
	libertas_parse_probes(buf, count, scan_cfg);
	libertas_parse_type(buf, count, scan_cfg);

	wlan_scan_networks(priv, scan_cfg, 1);
	wait_event_interruptible(priv->adapter->cmd_pending, 
			   	 !priv->adapter->nr_cmd_pending);

	memset(&wrqu, 0x00, sizeof(union iwreq_data));
	wireless_send_event(priv->wlan_dev.netdev, SIOCGIWSCAN, &wrqu, NULL);

out_unlock:
	up(&big_buffer_sem);
	kfree(scan_cfg);
	return count;
}

int libertas_event_initcmd(wlan_private *priv, void **response_buf,
			struct CmdCtrlNode **cmdnode,
			struct HostCmd_DS_COMMAND **cmd)
{
	u16 wait_option = HostCmd_OPTION_WAITFORRSP;

	if (!(*cmdnode = libertas_get_free_cmd_ctrl_node(priv))) {
		dprintk(1, "Failed libertas_get_free_cmd_ctrl_node\n");
		return -ENOMEM;
	}
	if (!(*response_buf = kmalloc(3000, GFP_KERNEL))) {
		dprintk(1, "Failed to allocate response buffer!\n");
		return -ENOMEM;
	}
	libertas_set_cmd_ctrl_node(priv, *cmdnode, 0, wait_option, NULL);
	init_waitqueue_head(&(*cmdnode)->cmdwait_q);
	(*cmdnode)->pdata_buf = *response_buf;
	(*cmdnode)->CmdFlags |= CMD_F_HOSTCMD;
	(*cmdnode)->CmdWaitQWoken = 0;
	*cmd = (struct HostCmd_DS_COMMAND *)(*cmdnode)->BufVirtualAddr;
	(*cmd)->Command = HostCmd_CMD_802_11_SUBSCRIBE_EVENT;
	(*cmd)->SeqNum = ++priv->adapter->SeqNum;
	(*cmd)->Result = 0;
	return 0;
}

static ssize_t libertas_lowrssi_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	void *response_buf;
	int res, cmd_len;
	ssize_t pos = 0;

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		return res;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_GET;
	pCmdPtr->Size =
	cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) + S_DS_GEN);
	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;
	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	down(&big_buffer_sem);

	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	event = (struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *)(response_buf + S_DS_GEN);
	while (cmd_len < pCmdPtr->Size) {
		struct MrvlIEtypesHeader *header = (struct MrvlIEtypesHeader *)(response_buf + cmd_len);
		switch(header->Type) {
		struct MrvlIEtypes_RssiThreshold  *LowRssi;
		case TLV_TYPE_RSSI_LOW:
		LowRssi = (struct MrvlIEtypes_RssiThreshold *)(response_buf + cmd_len);
		pos += snprintf(buf+pos, len-pos, "%d %d %d\n",
				LowRssi->RSSIValue,
				LowRssi->RSSIFreq,
				(event->Events & 0x0001)?1:0);
		default:
			cmd_len += sizeof(struct MrvlIEtypes_SnrThreshold);
			break;
		}
	}

	kfree(response_buf);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);
	return res;
}

u16 libertas_get_events_bitmap(wlan_private *priv)
{
	wlan_adapter *adapter = priv->adapter;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	void *response_buf;
	int res;
	u16 event_bitmap;

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		return res;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_GET;
	pCmdPtr->Size =
	cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) + S_DS_GEN);
	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	event = (struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *)(response_buf + S_DS_GEN);
	event_bitmap = event->Events;
	kfree(response_buf);
	return event_bitmap;
}

static ssize_t libertas_lowrssi_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	int value, freq, subscribed, cmd_len;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	struct MrvlIEtypes_RssiThreshold *rssi_threshold;
	void *response_buf;
	u16 event_bitmap;
	u8 *ptr;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%d %d %d", &value, &freq, &subscribed);
	if (res != 3) {
		res = -EFAULT;
		goto out_unlock;
	}

	event_bitmap = libertas_get_events_bitmap(priv);

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		goto out_unlock;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_SET;
	pCmdPtr->Size = cpu_to_le16(S_DS_GEN +
		sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) +
		sizeof(struct MrvlIEtypes_RssiThreshold));

	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	ptr = (u8*) pCmdPtr+cmd_len;
	rssi_threshold = (struct MrvlIEtypes_RssiThreshold *)(ptr);
	rssi_threshold->Header.Type = cpu_to_le16(0x0104);
	rssi_threshold->Header.Len = 2;
	rssi_threshold->RSSIValue = cpu_to_le16(value);
	rssi_threshold->RSSIFreq = cpu_to_le16(freq);
	event_bitmap |= subscribed ? 0x0001 : 0x0;
	event->Events = event_bitmap;

	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_lowsnr_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	void *response_buf;
	int res, cmd_len;
	ssize_t pos = 0;

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		return res;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_GET;
	pCmdPtr->Size =
	cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) + S_DS_GEN);
	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	down(&big_buffer_sem);

	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	event = (struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *)(response_buf + S_DS_GEN);
	while (cmd_len < pCmdPtr->Size) {
		struct MrvlIEtypesHeader *header = (struct MrvlIEtypesHeader *)(response_buf + cmd_len);
		switch(header->Type) {
		struct MrvlIEtypes_SnrThreshold *LowSnr;
		case TLV_TYPE_SNR_LOW:
		LowSnr = (struct MrvlIEtypes_SnrThreshold *)(response_buf + cmd_len);
		pos += snprintf(buf+pos, len-pos, "%d %d %d\n",
				LowSnr->SNRValue,
				LowSnr->SNRFreq,
				(event->Events & 0x0002)?1:0);
		default:
			cmd_len += sizeof(struct MrvlIEtypes_SnrThreshold);
			break;
		}
	}

	kfree(response_buf);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_lowsnr_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	int value, freq, subscribed, cmd_len;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	struct MrvlIEtypes_SnrThreshold *snr_threshold;
	void *response_buf;
	u16 event_bitmap;
	u8 *ptr;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%d %d %d", &value, &freq, &subscribed);
	if (res != 3) {
		res = -EFAULT;
		goto out_unlock;
	}

	event_bitmap = libertas_get_events_bitmap(priv);

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		goto out_unlock;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_SET;
	pCmdPtr->Size = cpu_to_le16(S_DS_GEN +
		sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) +
		sizeof(struct MrvlIEtypes_SnrThreshold));
	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	ptr = (u8*) pCmdPtr+cmd_len;
	snr_threshold = (struct MrvlIEtypes_SnrThreshold *)(ptr);
	snr_threshold->Header.Type = cpu_to_le16(TLV_TYPE_SNR_LOW);
	snr_threshold->Header.Len = 2;
	snr_threshold->SNRValue = cpu_to_le16(value);
	snr_threshold->SNRFreq = cpu_to_le16(freq);
	event_bitmap |= subscribed ? 0x0002 : 0x0;
	event->Events = event_bitmap;

	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	res = count;

out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_failcount_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	void *response_buf;
	int res, cmd_len;
	ssize_t pos = 0;

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		return res;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_GET;
	pCmdPtr->Size =
	cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) + S_DS_GEN);
	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	down(&big_buffer_sem);

	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	event = (struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *)(response_buf + S_DS_GEN);
	while (cmd_len < pCmdPtr->Size) {
		struct MrvlIEtypesHeader *header = (struct MrvlIEtypesHeader *)(response_buf + cmd_len);
		switch(header->Type) {
		struct MrvlIEtypes_FailureCount *failcount;
		case TLV_TYPE_FAILCOUNT:
		failcount = (struct MrvlIEtypes_FailureCount *)(response_buf + cmd_len);
		pos += snprintf(buf+pos, len-pos, "%d %d %d\n",
				failcount->FailValue,
				failcount->FailFreq,
				(event->Events & 0x0004)?1:0);
		default:
			cmd_len += sizeof(struct MrvlIEtypes_FailureCount);
			break;
		}
	}

	kfree(response_buf);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_failcount_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	int value, freq, subscribed, cmd_len;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	struct MrvlIEtypes_FailureCount *failcount;
	void *response_buf;
	u16 event_bitmap;
	u8 *ptr;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%d %d %d", &value, &freq, &subscribed);
	if (res != 3) {
		res = -EFAULT;
		goto out_unlock;
	}

	event_bitmap = libertas_get_events_bitmap(priv);

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		goto out_unlock;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_SET;
	pCmdPtr->Size = cpu_to_le16(S_DS_GEN +
		sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) +
		sizeof(struct MrvlIEtypes_FailureCount));
	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	ptr = (u8*) pCmdPtr+cmd_len;
	failcount = (struct MrvlIEtypes_FailureCount *)(ptr);
	failcount->Header.Type = cpu_to_le16(TLV_TYPE_FAILCOUNT);
	failcount->Header.Len = 2;
	failcount->FailValue = cpu_to_le16(value);
	failcount->FailFreq = cpu_to_le16(freq);
	event_bitmap |= subscribed ? 0x0004 : 0x0;
	event->Events = event_bitmap;

	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_bcnmiss_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	void *response_buf;
	int res, cmd_len;
	ssize_t pos = 0;

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		return res;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_GET;
	pCmdPtr->Size =
	cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) + S_DS_GEN);
	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	down(&big_buffer_sem);

	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	event = (struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *)(response_buf + S_DS_GEN);
	while (cmd_len < pCmdPtr->Size) {
		struct MrvlIEtypesHeader *header = (struct MrvlIEtypesHeader *)(response_buf + cmd_len);
		switch(header->Type) {
		struct MrvlIEtypes_BeaconsMissed *bcnmiss;
		case TLV_TYPE_BCNMISS:
		bcnmiss = (struct MrvlIEtypes_BeaconsMissed *)(response_buf + cmd_len);
		pos += snprintf(buf+pos, len-pos, "%d N/A %d\n",
				bcnmiss->BeaconMissed,
				(event->Events & 0x0008)?1:0);
		default:
			cmd_len += sizeof(struct MrvlIEtypes_BeaconsMissed);
			break;
		}
	}

	kfree(response_buf);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_bcnmiss_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	int value, freq, subscribed, cmd_len;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	struct MrvlIEtypes_BeaconsMissed *bcnmiss;
	void *response_buf;
	u16 event_bitmap;
	u8 *ptr;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%d %d %d", &value, &freq, &subscribed);
	if (res != 3) {
		res = -EFAULT;
		goto out_unlock;
	}

	event_bitmap = libertas_get_events_bitmap(priv);

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		goto out_unlock;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_SET;
	pCmdPtr->Size = cpu_to_le16(S_DS_GEN +
		sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) +
		sizeof(struct MrvlIEtypes_BeaconsMissed));
	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	ptr = (u8*) pCmdPtr+cmd_len;
	bcnmiss = (struct MrvlIEtypes_BeaconsMissed *)(ptr);
	bcnmiss->Header.Type = cpu_to_le16(TLV_TYPE_BCNMISS);
	bcnmiss->Header.Len = 2;
	bcnmiss->BeaconMissed = cpu_to_le16(value);
	event_bitmap |= subscribed ? 0x0008 : 0x0;
	event->Events = event_bitmap;

	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_highrssi_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	void *response_buf;
	int res, cmd_len;
	ssize_t pos = 0;

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		return res;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_GET;
	pCmdPtr->Size =
	cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) + S_DS_GEN);
	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	down(&big_buffer_sem);

	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	event = (struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *)(response_buf + S_DS_GEN);
	while (cmd_len < pCmdPtr->Size) {
		struct MrvlIEtypesHeader *header = (struct MrvlIEtypesHeader *)(response_buf + cmd_len);
		switch(header->Type) {
		struct MrvlIEtypes_RssiThreshold  *HighRssi;
		case TLV_TYPE_RSSI_HIGH:
		HighRssi = (struct MrvlIEtypes_RssiThreshold *)(response_buf + cmd_len);
		pos += snprintf(buf+pos, len-pos, "%d %d %d\n",
				HighRssi->RSSIValue,
				HighRssi->RSSIFreq,
				(event->Events & 0x0010)?1:0);
		default:
			cmd_len += sizeof(struct MrvlIEtypes_SnrThreshold);
			break;
		}
	}

	kfree(response_buf);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_highrssi_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	int value, freq, subscribed, cmd_len;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	struct MrvlIEtypes_RssiThreshold *rssi_threshold;
	void *response_buf;
	u16 event_bitmap;
	u8 *ptr;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%d %d %d", &value, &freq, &subscribed);
	if (res != 3) {
		res = -EFAULT;
		goto out_unlock;
	}

	event_bitmap = libertas_get_events_bitmap(priv);

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		goto out_unlock;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_SET;
	pCmdPtr->Size = cpu_to_le16(S_DS_GEN +
		sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) +
		sizeof(struct MrvlIEtypes_RssiThreshold));
	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	ptr = (u8*) pCmdPtr+cmd_len;
	rssi_threshold = (struct MrvlIEtypes_RssiThreshold *)(ptr);
	rssi_threshold->Header.Type = cpu_to_le16(TLV_TYPE_RSSI_HIGH);
	rssi_threshold->Header.Len = 2;
	rssi_threshold->RSSIValue = cpu_to_le16(value);
	rssi_threshold->RSSIFreq = cpu_to_le16(freq);
	event_bitmap |= subscribed ? 0x0010 : 0x0;
	event->Events = event_bitmap;

	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_highsnr_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	void *response_buf;
	int res, cmd_len;
	ssize_t pos = 0;

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		return res;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_GET;
	pCmdPtr->Size =
	cpu_to_le16(sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) + S_DS_GEN);
	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	down(&big_buffer_sem);

	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	event = (struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *)(response_buf + S_DS_GEN);
	while (cmd_len < pCmdPtr->Size) {
		struct MrvlIEtypesHeader *header = (struct MrvlIEtypesHeader *)(response_buf + cmd_len);
		switch(header->Type) {
		struct MrvlIEtypes_SnrThreshold *HighSnr;
		case TLV_TYPE_SNR_HIGH:
		HighSnr = (struct MrvlIEtypes_SnrThreshold *)(response_buf + cmd_len);
		pos += snprintf(buf+pos, len-pos, "%d %d %d\n",
				HighSnr->SNRValue,
				HighSnr->SNRFreq,
				(event->Events & 0x0020)?1:0);
		default:
			cmd_len += sizeof(struct MrvlIEtypes_SnrThreshold);
			break;
		}
	}

	kfree(response_buf);

	res = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_highsnr_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	int value, freq, subscribed, cmd_len;
	struct CmdCtrlNode *pCmdNode;
	struct HostCmd_DS_COMMAND *pCmdPtr;
	struct HostCmd_DS_802_11_SUBSCRIBE_EVENT *event;
	struct MrvlIEtypes_SnrThreshold *snr_threshold;
	void *response_buf;
	u16 event_bitmap;
	u8 *ptr;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%d %d %d", &value, &freq, &subscribed);
	if (res != 3) {
		res = -EFAULT;
		goto out_unlock;
	}

	event_bitmap = libertas_get_events_bitmap(priv);

	res = libertas_event_initcmd(priv, &response_buf, &pCmdNode, &pCmdPtr);
	if (res < 0)
		goto out_unlock;

	event = &pCmdPtr->params.subscribe_event;
	event->Action = HostCmd_ACT_SET;
	pCmdPtr->Size = cpu_to_le16(S_DS_GEN +
		sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT) +
		sizeof(struct MrvlIEtypes_SnrThreshold));
	cmd_len = S_DS_GEN + sizeof(struct HostCmd_DS_802_11_SUBSCRIBE_EVENT);
	ptr = (u8*) pCmdPtr+cmd_len;
	snr_threshold = (struct MrvlIEtypes_SnrThreshold *)(ptr);
	snr_threshold->Header.Type = cpu_to_le16(TLV_TYPE_SNR_HIGH);
	snr_threshold->Header.Len = 2;
	snr_threshold->SNRValue = cpu_to_le16(value);
	snr_threshold->SNRFreq = cpu_to_le16(freq);
	event_bitmap |= subscribed ? 0x0020 : 0x0;
	event->Events = event_bitmap;

	libertas_queue_cmd(adapter, pCmdNode, 1);
	wake_up_interruptible(&priv->MainThread.waitQ);

	/* Sleep until response is generated by FW */
	wait_event_interruptible(pCmdNode->cmdwait_q,
				pCmdNode->CmdWaitQWoken);

	pCmdPtr = (struct HostCmd_DS_COMMAND *)response_buf;

	if (pCmdPtr->Result) {
		printk(KERN_ERR "%s: fail, result=%d\n", __FUNCTION__,
			pCmdPtr->Result);
		kfree(response_buf);
		return 0;
	}

	if (pCmdPtr->Command != HostCmd_RET_802_11_SUBSCRIBE_EVENT) {
		printk(KERN_ERR "Command response incorrect!\n");
		kfree(response_buf);
		return 0;
	}

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_rdmac_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct wlan_offset_value offval;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	ssize_t pos = 0;
	int ret;

	down(&big_buffer_sem);
	offval.offset = priv->mac_offset;
	offval.value = 0;

	ret = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_MAC_REG_ACCESS, 0,
				HostCmd_OPTION_WAITFORRSP, 0, &offval);
	mdelay(10);
	pos += snprintf(buf+pos, len-pos, "MAC[0x%x] = 0x%08x\n",
				priv->mac_offset, adapter->OffsetValue.value);

	ret = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);

	return ret;
}

static ssize_t libertas_rdmac_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	priv->mac_offset = simple_strtoul((char *)buf, NULL, 16);
	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_wrmac_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{

	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	u32 offset, value;
	struct wlan_offset_value offval;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%x %x", &offset, &value);
	if (res != 2) {
		res = -EFAULT;
		goto out_unlock;
	}

	offval.offset = offset;
	offval.value = value;
	res = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_MAC_REG_ACCESS, 1,
				HostCmd_OPTION_WAITFORRSP, 0, &offval);
	mdelay(10);

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_rdbbp_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct wlan_offset_value offval;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	ssize_t pos = 0;
	int ret;

	down(&big_buffer_sem);
	offval.offset = priv->bbp_offset;
	offval.value = 0;

	ret = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_BBP_REG_ACCESS, 0,
				HostCmd_OPTION_WAITFORRSP, 0, &offval);
	mdelay(10);
	pos += snprintf(buf+pos, len-pos, "BBP[0x%x] = 0x%08x\n",
				priv->bbp_offset, adapter->OffsetValue.value);

	ret = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);

	return ret;
}

static ssize_t libertas_rdbbp_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	priv->bbp_offset = simple_strtoul((char *)buf, NULL, 16);
	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_wrbbp_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{

	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	u32 offset, value;
	struct wlan_offset_value offval;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%x %x", &offset, &value);
	if (res != 2) {
		res = -EFAULT;
		goto out_unlock;
	}

	offval.offset = offset;
	offval.value = value;
	res = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_BBP_REG_ACCESS, 1,
				HostCmd_OPTION_WAITFORRSP, 0, &offval);
	mdelay(10);

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_rdrf_read(struct file *file, char __user *userbuf,
				  size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	wlan_adapter *adapter = priv->adapter;
	struct wlan_offset_value offval;
	char *buf = big_buffer;
	ssize_t len = big_buffer_len;
	ssize_t pos = 0;
	int ret;

	down(&big_buffer_sem);
	offval.offset = priv->rf_offset;
	offval.value = 0;

	ret = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_RF_REG_ACCESS, 0,
				HostCmd_OPTION_WAITFORRSP, 0, &offval);
	mdelay(10);
	pos += snprintf(buf+pos, len-pos, "RF[0x%x] = 0x%08x\n",
				priv->rf_offset, adapter->OffsetValue.value);

	ret = simple_read_from_buffer(userbuf, count, ppos, buf, pos);
	up(&big_buffer_sem);

	return ret;
}

static ssize_t libertas_rdrf_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	priv->rf_offset = simple_strtoul((char *)buf, NULL, 16);
	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static ssize_t libertas_wrrf_write(struct file *file, 
				    const char __user *userbuf,
				    size_t count, loff_t *ppos)
{

	wlan_private *priv = file->private_data;
	char *buf = big_buffer;
	ssize_t res, buf_size;
	u32 offset, value;
	struct wlan_offset_value offval;

	down(&big_buffer_sem);
	buf_size = min(count, sizeof(big_buffer) - 1);
	if (copy_from_user(buf, userbuf, buf_size)) {
		res = -EFAULT;
		goto out_unlock;
	}
	res = sscanf(buf, "%x %x", &offset, &value);
	if (res != 2) {
		res = -EFAULT;
		goto out_unlock;
	}

	offval.offset = offset;
	offval.value = value;
	res = libertas_prepare_and_send_command(priv,
				HostCmd_CMD_RF_REG_ACCESS, 1,
				HostCmd_OPTION_WAITFORRSP, 0, &offval);
	mdelay(10);

	res = count;
out_unlock:
	up(&big_buffer_sem);
	return res;
}

static struct file_operations libertas_devinfo_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = write_file_dummy,
	.read = libertas_dev_info,
};

static struct file_operations libertas_getscantable_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = write_file_dummy,
	.read = libertas_getscantable,
};

static struct file_operations libertas_sleepparams_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = libertas_sleepparams_write,
	.read = libertas_sleepparams_read,
};

static struct file_operations libertas_extscan_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = libertas_extscan,
};

static struct file_operations libertas_setuserscan_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = libertas_setuserscan,
};

static struct file_operations libertas_lowrssi_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_lowrssi_read,
	.write = libertas_lowrssi_write,
};

static struct file_operations libertas_lowsnr_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_lowsnr_read,
	.write = libertas_lowsnr_write,
};

static struct file_operations libertas_failcount_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_failcount_read,
	.write = libertas_failcount_write,
};

static struct file_operations libertas_bcnmiss_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_bcnmiss_read,
	.write = libertas_bcnmiss_write,
};

static struct file_operations libertas_highrssi_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_highrssi_read,
	.write = libertas_highrssi_write,
};

static struct file_operations libertas_highsnr_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_highsnr_read,
	.write = libertas_highsnr_write,
};

static struct file_operations libertas_rdmac_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_rdmac_read,
	.write = libertas_rdmac_write,
};

static struct file_operations libertas_wrmac_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = libertas_wrmac_write,
};

static struct file_operations libertas_rdbbp_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_rdbbp_read,
	.write = libertas_rdbbp_write,
};

static struct file_operations libertas_wrbbp_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = libertas_wrbbp_write,
};

static struct file_operations libertas_rdrf_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.read = libertas_rdrf_read,
	.write = libertas_rdrf_write,
};

static struct file_operations libertas_wrrf_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = libertas_wrrf_write,
};




void libertas_debugfs_init(void)
{
	if (!libertas_dir)
		libertas_dir = debugfs_create_dir("libertas_wireless", NULL);

	return;
}

void libertas_debugfs_remove(void)
{
	if (libertas_dir)
		 debugfs_remove(libertas_dir);
	return;
}

void libertas_debugfs_init_one(wlan_private *priv, struct net_device *dev)
{
	if (!libertas_dir)
		goto exit;

	priv->debugfs_dir = debugfs_create_dir(dev->name, libertas_dir);
	if (!priv->debugfs_dir)
		goto exit;

	priv->debugfs_devinfo = debugfs_create_file("info", 0444,
						    priv->debugfs_dir,
						    priv,
						    &libertas_devinfo_fops);

	if (!priv->debugfs_devinfo)
		goto exit;

	priv->debugfs_getscantable = debugfs_create_file("getscantable", 0444,
						    priv->debugfs_dir,
						    priv,
						    &libertas_getscantable_fops);

	priv->debugfs_sleepparams = debugfs_create_file("sleepparams", 0644,
						    priv->debugfs_dir,
						    priv,
						    &libertas_sleepparams_fops);

	priv->debugfs_extscan = debugfs_create_file("extscan", 0600,
						    priv->debugfs_dir,
						    priv,
						    &libertas_extscan_fops);

	priv->debugfs_setuserscan = debugfs_create_file("setuserscan", 0600,
						    priv->debugfs_dir,
						    priv,
						    &libertas_setuserscan_fops);

	priv->events_dir = debugfs_create_dir("subscribed_events", priv->debugfs_dir);
	if (!priv->events_dir)
		goto exit;

	priv->low_rssi = debugfs_create_file("low_rssi", 0644,
					    priv->events_dir,
					    priv,
					    &libertas_lowrssi_fops);

	priv->low_snr = debugfs_create_file("low_snr", 0644,
					    priv->events_dir,
					    priv,
					    &libertas_lowsnr_fops);

	priv->failure_count = debugfs_create_file("failure_count", 0644,
					    priv->events_dir,
					    priv,
					    &libertas_failcount_fops);

	priv->beacon_missed = debugfs_create_file("beacon_missed", 0644,
					    priv->events_dir,
					    priv,
					    &libertas_bcnmiss_fops);

	priv->high_rssi = debugfs_create_file("high_rssi", 0644,
					    priv->events_dir,
					    priv,
					    &libertas_highrssi_fops);

	priv->high_snr = debugfs_create_file("high_snr", 0644,
					    priv->events_dir,
					    priv,
					    &libertas_highsnr_fops);

	priv->regs_dir = debugfs_create_dir("registers", priv->debugfs_dir);
	if (!priv->regs_dir)
		goto exit;
	priv->rdmac = debugfs_create_file("rdmac", 0644,
					    priv->regs_dir,
					    priv,
					    &libertas_rdmac_fops);
	priv->wrmac = debugfs_create_file("wrmac", 0600,
					    priv->regs_dir,
					    priv,
					    &libertas_wrmac_fops);

	priv->rdbbp = debugfs_create_file("rdbbp", 0644,
					    priv->regs_dir,
					    priv,
					    &libertas_rdbbp_fops);
	priv->wrbbp = debugfs_create_file("wrbbp", 0600,
					    priv->regs_dir,
					    priv,
					    &libertas_wrbbp_fops);
	priv->rdrf = debugfs_create_file("rdrf", 0644,
					    priv->regs_dir,
					    priv,
					    &libertas_rdrf_fops);
	priv->wrrf = debugfs_create_file("wrrf", 0600,
					    priv->regs_dir,
					    priv,
					    &libertas_wrrf_fops);
#ifdef PROC_DEBUG
	libertas_debug_init(priv, dev);
#endif
exit:
	return;
}

void libertas_debugfs_remove_one(wlan_private *priv)
{
	debugfs_remove(priv->rdmac);
	debugfs_remove(priv->wrmac);
	debugfs_remove(priv->rdbbp);
	debugfs_remove(priv->wrbbp);
	debugfs_remove(priv->rdrf);
	debugfs_remove(priv->wrrf);
	debugfs_remove(priv->regs_dir);

	debugfs_remove(priv->low_rssi);
	debugfs_remove(priv->low_snr);
	debugfs_remove(priv->failure_count);
	debugfs_remove(priv->beacon_missed);
	debugfs_remove(priv->high_rssi);
	debugfs_remove(priv->high_snr);
	debugfs_remove(priv->events_dir);
#ifdef PROC_DEBUG
	debugfs_remove(priv->debugfs_debug);
#endif
	debugfs_remove(priv->debugfs_devinfo);
	debugfs_remove(priv->debugfs_getscantable);
	debugfs_remove(priv->debugfs_sleepparams);
	debugfs_remove(priv->debugfs_extscan);
	debugfs_remove(priv->debugfs_setuserscan);
	debugfs_remove(priv->debugfs_dir);
}

/* debug entry */

#define item_size(n) (sizeof ((wlan_adapter *)0)->n)
#define item_addr(n) ((u32) &((wlan_adapter *)0)->n)

struct debug_data {
	char name[32];
	u32 size;
	u32 addr;
};

/* To debug any member of wlan_adapter, simply add one line here.
 */
static struct debug_data items[] = {
	{"IntCounter", item_size(IntCounter), item_addr(IntCounter)},
	{"PSMode", item_size(PSMode), item_addr(PSMode)},
	{"PSState", item_size(PSState), item_addr(PSState)},
};

static int num_of_items = sizeof(items) / sizeof(items[0]);

/** 
 *  @brief convert string to number
 *
 *  @param s   	   pointer to numbered string
 *  @return 	   converted number from string s
 */
static int string_to_number(char *s)
{
	int r = 0;
	int base = 0;

	if ((strncmp(s, "0x", 2) == 0) || (strncmp(s, "0X", 2) == 0))
		base = 16;
	else
		base = 10;

	if (base == 16)
		s += 2;

	for (s = s; *s != 0; s++) {
		if ((*s >= 48) && (*s <= 57))
			r = (r * base) + (*s - 48);
		else if ((*s >= 65) && (*s <= 70))
			r = (r * base) + (*s - 55);
		else if ((*s >= 97) && (*s <= 102))
			r = (r * base) + (*s - 87);
		else
			break;
	}

	return r;
}

/** 
 *  @brief proc read function
 *
 *  @param page	   pointer to buffer
 *  @param s       read data starting position
 *  @param off     offset
 *  @param cnt     counter 
 *  @param eof     end of file flag
 *  @param data    data to output
 *  @return 	   number of output data
 */
static ssize_t wlan_debugfs_read(struct file *file, char __user *userbuf, 
			size_t count, loff_t *ppos)
{
	int val = 0;
	size_t pos = 0;
	ssize_t res;
	char *p;
	int i;
	struct debug_data *d;

	down(&big_buffer_sem);

	p = big_buffer;

	d = (struct debug_data *)file->private_data;

	for (i = 0; i < num_of_items; i++) {
		if (d[i].size == 1)
			val = *((u8 *) d[i].addr);
		else if (d[i].size == 2)
			val = *((u16 *) d[i].addr);
		else if (d[i].size == 4)
			val = *((u32 *) d[i].addr);

		pos += sprintf(p + pos, "%s=%d\n", d[i].name, val);
	}

	res = simple_read_from_buffer(userbuf, count, ppos, p, pos);

	up(&big_buffer_sem);

	return res;
}

/** 
 *  @brief proc write function
 *
 *  @param f	   file pointer
 *  @param buf     pointer to data buffer
 *  @param cnt     data number to write
 *  @param data    data to write
 *  @return 	   number of data
 */
static int wlan_debugfs_write(struct file *f, const char __user *buf,
			    size_t cnt, loff_t *ppos)
{
	int r, i;
	char *pdata;
	char *p;
	char *p0;
	char *p1;
	char *p2;
	struct debug_data *d = (struct debug_data *)f->private_data;

	pdata = (char *)kmalloc(cnt, GFP_KERNEL);
	if (pdata == NULL)
		return 0;

	if (copy_from_user(pdata, buf, cnt)) {
		dprintk(1, "Copy from user failed\n");
		kfree(pdata);
		return 0;
	}

	p0 = pdata;
	for (i = 0; i < num_of_items; i++) {
		do {
			p = strstr(p0, d[i].name);
			if (p == NULL)
				break;
			p1 = strchr(p, '\n');
			if (p1 == NULL)
				break;
			p0 = p1++;
			p2 = strchr(p, '=');
			if (!p2)
				break;
			p2++;
			r = string_to_number(p2);
			if (d[i].size == 1)
				*((u8 *) d[i].addr) = (u8) r;
			else if (d[i].size == 2)
				*((u16 *) d[i].addr) = (u16) r;
			else if (d[i].size == 4)
				*((u32 *) d[i].addr) = (u32) r;
			break;
		} while (1);
	}
	kfree(pdata);

	return cnt;
}

static struct file_operations libertas_debug_fops = { 
	.owner = THIS_MODULE,
	.open = open_file_generic,
	.write = wlan_debugfs_write,
	.read = wlan_debugfs_read,
};

/** 
 *  @brief create debug proc file
 *
 *  @param priv	   pointer wlan_private
 *  @param dev     pointer net_device
 *  @return 	   N/A
 */
void libertas_debug_init(wlan_private * priv, struct net_device *dev)
{
	int i;

	if (!priv->debugfs_dir)
		return;

	for (i = 0; i < num_of_items; i++) 
		items[i].addr += (u32) priv->adapter;

	priv->debugfs_debug = debugfs_create_file("debug", 0644,
						  priv->debugfs_dir, &items[0],
						  &libertas_debug_fops);
}

/** 
 *  @brief remove proc file
 *
 *  @param priv	   pointer wlan_private
 *  @return 	   N/A
 */
void libertas_debug_remove(wlan_private * priv)
{
	debugfs_remove(priv->debugfs_debug);
}
