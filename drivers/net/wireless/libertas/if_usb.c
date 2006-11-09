/** @file if_usb.c
  * @brief This file contains functions used in USB interface module.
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
	09/29/05: Add Doxygen format comments
	02/01/06: Correct the usage of compile flag HELPER_IMAGE
	02/13/06: Add a FW ready flag for interoperability issue
	02/22/06: Add support for new VID/PID
	03/02/06: Add receive exception handling, fix some memory leak issues
	03/03/06: Add FW download failure handling
	03/10/06: Fix the rmmod/insmod issue
	04/07/06: Add Linux kernel 2.6 support
	04/21/06: Add hotplug firmware loading

	06/28/06: Add Boot command and Boot2/FW update support
	
********************************************************/

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/netdevice.h>
#include <linux/usb.h>
#include <asm/io.h>

#include "host.h"
#include "sbi.h"
#include "wlan_decl.h"
#include "wlan_defs.h"
#include "wlan_dev.h"
#include "if_usb.h"

/* Context definition for Interrupt simulation */
#define TX_SUCCESS	1
#define RX_SUCCESS	2
#define TX_FAILURE	-1

#define MESSAGE_HEADER_LEN	4

static usb_notifier_fn_add wlan_card_add_cb = NULL;
static usb_notifier_fn_remove wlan_card_remove_cb = NULL;
static const char usbdriver_name[] = "usb8xxx";
static u8 usb_int_cause = 0;

/** struct This structure contains the device signature */
static struct usb_device_id if_usb_table[] = {
	/* Enter the device signature inside */
	{
		USB_DEVICE(USB8388_VID_1, USB8388_PID_1),
	},
	{
		USB_DEVICE(USB8388_VID_2, USB8388_PID_2),
	},
	{}	/* Terminating entry */
};

#ifdef SUPPORT_BOOT_COMMAND
struct BootCMDStr       sBootCMD;
extern struct StUpdateStorage UpdateStorage;
int if_usb_issue_boot_command(wlan_private *priv, int iValue);
#endif
static int if_prog_firmware(wlan_private * priv);
static void if_usb_receive(struct urb *urb, struct pt_regs *regs);
static void if_usb_receive_fwload(struct urb *urb, struct pt_regs *regs);
static int if_usb_probe(struct usb_interface *intf,
			const struct usb_device_id *id);
static void if_usb_disconnect(struct usb_interface *intf);
#ifdef CONFIG_PM
static int if_usb_suspend(struct usb_interface *intf, pm_message_t message);
static int if_usb_resume(struct usb_interface *intf);
#else
#define if_usb_suspend NULL
#define if_usb_resume NULL
#endif

static int __if_usb_submit_rx_urb(wlan_private * priv,
				  void (*callbackfn)
				  (struct urb *urb, struct pt_regs *regs));

/** if_usb_driver */
static struct usb_driver if_usb_driver = {
	/* driver name */
	.name = usbdriver_name,
	/* probe function name */
	.probe = if_usb_probe,
	/* disconnect function  name */
	.disconnect = if_usb_disconnect,
	/* device signature table */
	.id_table = if_usb_table,
	.suspend = if_usb_suspend,
	.resume = if_usb_resume,
};

MODULE_DEVICE_TABLE(usb, if_usb_table);

/** 
 *  @brief  Interrupt handler
 *  @param priv         pointer to wlan_private
 *  @param flag   	flag
 *  @param context  	context parameter
 *  @return 	   	N/A
 */
static void if_usb_interrupt(wlan_private * priv, u8 flags, int context)
{
	libertas_interrupt(priv->wlan_dev.netdev);
}

/** 
 *  @brief  call back function to handle the status of the URB
 *  @param urb 		pointer to urb structure
 *  @return 	   	N/A
 */
static void if_usb_write_bulk_callback(struct urb *urb, struct pt_regs *regs)
{
	wlan_private *priv = (wlan_private *) (urb->context);
	wlan_adapter *adapter = priv->adapter;
	struct net_device *dev = priv->wlan_dev.netdev;
	struct usb_card_rec *cardp = priv->wlan_dev.card;

	ENTER();

	/* handle the transmission complete validations */

	if (urb->status != 0) {
		/* print the failure status number for debug */
		PRINTM(FATAL, "URB in failure status\n");
#ifdef SUPPORT_BOOT_COMMAND
		if (cardp->BootCMDACK == 0) {
			cardp->BootCMDACK = 1;
			goto tx_exit;
		}
#endif

		} else {
		PRINTM(INFO, "URB status is successfull\n");
		PRINTM(INFO, "Actual length transmitted %d\n",
		       urb->actual_length);
		priv->wlan_dev.dnld_sent = DNLD_RES_RECEIVED;
		if ((adapter->MediaConnectStatus == WlanMediaStateConnected))
			netif_wake_queue(dev);
	}

#ifdef SUPPORT_BOOT_COMMAND
	if (cardp->BootCMDACK == 0) {
		cardp->BootCMDACK = 1;
		goto tx_exit;
	}
tx_exit:		
#endif

	LEAVE();
	return;
}

/** 
 *  @brief  free tx/rx urb, skb and rx buffer
 *  @param cardp	pointer usb_card_rec
 *  @return 	   	N/A
 */
void if_usb_free(struct usb_card_rec *cardp)
{
	ENTER();

	/* Unlink tx & rx urb */
	usb_kill_urb(cardp->tx_urb);
	usb_kill_urb(cardp->rx_urb);

	usb_free_urb(cardp->tx_urb);
	cardp->tx_urb = NULL;

	usb_free_urb(cardp->rx_urb);
	cardp->rx_urb = NULL;

	kfree(cardp->bulk_out_buffer);
	cardp->bulk_out_buffer = NULL;

	LEAVE();
	return;
}

/** 
 *  @brief sets the configuration values
 *  @param ifnum	interface number
 *  @param id		pointer to usb_device_id
 *  @return 	   	0 on success, error code on failure
 */
static int if_usb_probe(struct usb_interface *intf,
			const struct usb_device_id *id)
{
	struct usb_device *udev;
	struct usb_host_interface *iface_desc;
	struct usb_endpoint_descriptor *endpoint;
	wlan_private *pwlanpriv;
	struct usb_card_rec *usb_cardp;
	int i;

	ENTER();

	udev = interface_to_usbdev(intf);

	/* Check probe is for our device */
	for (i = 0; if_usb_table[i].idVendor; i++) {
		if (udev->descriptor.idVendor == if_usb_table[i].idVendor &&
		    udev->descriptor.idProduct == if_usb_table[i].idProduct) {
			PRINTM(INFO, "VID/PID = %X/%X, Boot2 version = %X\n",
			udev->descriptor.idVendor, udev->descriptor.idProduct,
			udev->descriptor.bcdDevice);
			break;
		}
	}

	if (!if_usb_table[i].idVendor) {
		PRINTM(INFO, "Discard the Probe request\n");
		PRINTM(INFO, "VID = 0x%X PID = 0x%X\n",
		       udev->descriptor.idVendor, udev->descriptor.idProduct);
		LEAVE();
		return -ENODEV;
	}

	usb_cardp = kzalloc(sizeof(struct usb_card_rec), GFP_KERNEL);
	if (!usb_cardp) {
		PRINTM(FATAL, "Out of memory allocating private data.\n");
		goto error;
	}

	usb_cardp->add = wlan_card_add_cb;
	usb_cardp->remove = wlan_card_remove_cb;
	usb_cardp->udev = udev;
	iface_desc = intf->cur_altsetting;

	PRINTM(INFO, "bcdUSB = 0x%X bDeviceClass = 0x%X"
	       " bDeviceSubClass = 0x%X, bDeviceProtocol = 0x%X\n",
	       udev->descriptor.bcdUSB,
	       udev->descriptor.bDeviceClass,
	       udev->descriptor.bDeviceSubClass,
	       udev->descriptor.bDeviceProtocol);

	for (i = 0; i < iface_desc->desc.bNumEndpoints; ++i) {
		endpoint = &iface_desc->endpoint[i].desc;
		if ((endpoint->bEndpointAddress & BULK_ENDPOINT_PRESENT)
		    && ((endpoint->bmAttributes & BULK_ENDPOINT_MASK) ==
			BULK_ENDPOINT_FOUND)) {
			/* we found a bulk in endpoint */
			PRINTM(INFO, "Bulk in size is %d\n",
			       endpoint->wMaxPacketSize);
			if (!
			    (usb_cardp->rx_urb =
			     usb_alloc_urb(0, GFP_KERNEL))) {
				PRINTM(INFO,
				       "Rx URB allocation failed\n");
				goto dealloc;
			}
			usb_cardp->rx_urb_recall = 0;

			usb_cardp->bulk_in_size =
			    endpoint->wMaxPacketSize;
			usb_cardp->bulk_in_endpointAddr =
			    (endpoint->
			     bEndpointAddress & ENDPOINT_NUMBER_MASK);
			PRINTM(INFO, "in_endpoint = %d\n",
			       endpoint->bEndpointAddress);
		}

		if (((endpoint->
		      bEndpointAddress & BULK_ENDPOINT_PRESENT) ==
		     BULK_OUT_PRESENT)
		    && ((endpoint->bmAttributes & BULK_ENDPOINT_MASK) ==
			BULK_ENDPOINT_FOUND)) {
			/* We found bulk out endpoint */
			if (!
			    (usb_cardp->tx_urb =
			     usb_alloc_urb(0, GFP_KERNEL))) {
				PRINTM(INFO,
				       "Tx URB allocation failed\n");
				goto dealloc;
			}

			usb_cardp->bulk_out_size =
			    endpoint->wMaxPacketSize;
			PRINTM(INFO, "Bulk out size is %d\n",
			       endpoint->wMaxPacketSize);
			usb_cardp->bulk_out_endpointAddr =
			    endpoint->bEndpointAddress;
			PRINTM(INFO, "out_endpoint = %d\n",
			       endpoint->bEndpointAddress);
			usb_cardp->bulk_out_buffer =
			    kmalloc(MRVDRV_ETH_TX_PACKET_BUFFER_SIZE,
				    GFP_DMA);

			if (!usb_cardp->bulk_out_buffer) {
				PRINTM(INFO,
				       "Could not allocate buffer\n");
				goto dealloc;
			}
		}
	}

#ifdef SUPPORT_BOOT_COMMAND
	if (UpdateStorage.u8DriverFunctionActive 
			== DRIVER_ONLY_UPDATE_STORAGE) {
		us_start(usb_cardp);
		goto register_usb;
	}
#endif 

	/* At this point wlan_add_card() will be called.  Don't worry
	 * about keeping pwlanpriv around since it will be set on our
	 * usb device data in -> add() -> libertas_sbi_register_dev().
	 */
	if (!(pwlanpriv = usb_cardp->add(usb_cardp))) {
		goto dealloc;
	}

#ifdef SUPPORT_BOOT_COMMAND
register_usb:
#endif
	usb_get_dev(udev);
	usb_set_intfdata(intf, usb_cardp);
	LEAVE();

	/* 
	 * return card structure, which can be got back in the 
	 * diconnect function as the ptr
	 * argument.
	 */
	return 0;

dealloc:
	if_usb_free(usb_cardp);

error:
	LEAVE();
	return (-ENOMEM);
}

/** 
 *  @brief free resource and cleanup
 *  @param udev		pointer to usb_device
 *  @param ptr		pointer to usb_cardp
 *  @return 	   	N/A
 */
static void if_usb_disconnect(struct usb_interface *intf)
{
	struct usb_card_rec *cardp = usb_get_intfdata(intf);
	wlan_private *priv = (wlan_private *) cardp->priv;
	wlan_adapter *Adapter = NULL;

	ENTER();

#ifdef SUPPORT_BOOT_COMMAND
	if (UpdateStorage.u8DriverFunctionActive != DRIVER_NORMAL) {
		us_usb_disconnect(intf);
		goto out;
	}
#endif

	/* priv will only be allocated during normal operation,
	 * but NOT doing a Boot2 firmware update.
	 */
	Adapter = priv->adapter;

	/* 
	 * Update Surprie removed to TRUE  
	 *  Free all the URB's allocated 
	 */
	if (!Adapter->SurpriseRemoved) {
		Adapter->SurpriseRemoved = 1;
	}

	/* Unlink and free urb */
	if_usb_free(cardp);

	/* card is removed and we can call wlan_remove_card */
	PRINTM(INFO, "call remove card\n");
	cardp->remove(cardp);

	usb_set_intfdata(intf, NULL);
	usb_put_dev(interface_to_usbdev(intf));

out:
	LEAVE();
	return;
}

/**  
 *  @brief This function transfer the data to the device.
 *  @param priv 	pointer to wlan_private
 *  @param payload	pointer to payload data
 *  @param nb		data length
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int usb_tx_block(wlan_private * priv, u8 * payload, u16 nb)
{
	/* pointer to card structure */
	struct usb_card_rec *cardp = priv->wlan_dev.card;
	int ret = WLAN_STATUS_FAILURE;

	ENTER();

	/* check if device is removed */
	if (priv->adapter->SurpriseRemoved) {
		PRINTM(INFO, "Device removed\n");
		goto tx_ret;
	}

	/* use USB API macro FILL_BULK_URB or API function 
	 * usb_fill_bulk_urb() used to set the 
	 * configuration information to send the bulk URB
	 */
	usb_fill_bulk_urb(cardp->tx_urb, cardp->udev,
			  usb_sndbulkpipe(cardp->udev,
					  cardp->bulk_out_endpointAddr),
			  payload, nb, if_usb_write_bulk_callback, priv);

	cardp->tx_urb->transfer_flags |= URB_ZERO_PACKET;

	if ((ret = usb_submit_urb(cardp->tx_urb, GFP_ATOMIC))) {
		/*  transfer failed */
		PRINTM(INFO, "usb_submit_urb Failed\n");

		ret = WLAN_STATUS_FAILURE;
	} else {
		PRINTM(INFO, "usb_submit_urb Success\n");
		ret = WLAN_STATUS_SUCCESS;
	}

tx_ret:
	LEAVE();
	return ret;
}

/* read callback private data */
struct read_cb_info {
	wlan_private *priv;
	struct sk_buff *skb;
};

/**  
 *  @brief This function submit the rx data to OS, used at firmware load time.
 *  @param priv		pointer to wlan_private structure
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static inline int if_usb_submit_rx_urb_fwload(wlan_private * priv)
{
	return __if_usb_submit_rx_urb(priv, &if_usb_receive_fwload);
}

/**  
 *  @brief This function submit the rx data to OS
 *  @param priv		pointer to wlan_private structure
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static inline int if_usb_submit_rx_urb(wlan_private * priv)
{
	return __if_usb_submit_rx_urb(priv, &if_usb_receive);
}


/**  
 *  @brief This function submit the rx data to OS
 *  @param priv		pointer to wlan_private structure
 *  @callbackfn		pointer to callback function to use
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
static int __if_usb_submit_rx_urb(wlan_private * priv,
				  void (*callbackfn)
				  (struct urb *urb, struct pt_regs *regs))
{
	struct usb_card_rec *cardp = priv->wlan_dev.card;
	struct sk_buff *skb;
	struct read_cb_info *rinfo;
	int ret = WLAN_STATUS_FAILURE;

	ENTER();

	if (!(rinfo = kmalloc(sizeof(struct read_cb_info), GFP_ATOMIC))) {
		PRINTM(FATAL, "No free read_callback_info\n");
		goto rx_ret;
	}

	if (!(skb = dev_alloc_skb(MRVDRV_ETH_RX_PACKET_BUFFER_SIZE))) {
		PRINTM(FATAL, "No free skb\n");
		kfree(rinfo);
		goto rx_ret;
	}

	rinfo->skb = skb;
	rinfo->priv = priv;

	/* Fill the receive configuration URB and initialise the Rx call back */
	usb_fill_bulk_urb(cardp->rx_urb, cardp->udev,
			  usb_rcvbulkpipe(cardp->udev,
					  cardp->bulk_in_endpointAddr),
			  skb->tail + IPFIELD_ALIGN_OFFSET,
			  MRVDRV_ETH_RX_PACKET_BUFFER_SIZE, callbackfn,
			  rinfo);

	cardp->rx_urb->transfer_flags |= URB_ZERO_PACKET;

	PRINTM(INFO, "Pointer for rx_urb %p\n", cardp->rx_urb);
	if ((ret = usb_submit_urb(cardp->rx_urb, GFP_ATOMIC))) {
		/* handle failure conditions */
		PRINTM(INFO, "Submit Rx URB failed\n");
		ret = WLAN_STATUS_FAILURE;
	} else {
		PRINTM(INFO, "Submit Rx URB Success\n");
		ret = WLAN_STATUS_SUCCESS;
	}

rx_ret:
	LEAVE();
	return ret;
}


static void if_usb_receive_fwload(struct urb *urb, struct pt_regs *regs)
{
	struct read_cb_info *rinfo = (struct read_cb_info *)urb->context;
	wlan_private *priv = rinfo->priv;
	struct sk_buff *skb = rinfo->skb;
	struct usb_card_rec *cardp = (struct usb_card_rec *)priv->wlan_dev.card;
	struct FWSyncHeader *SyncFWHeader;

	ENTER();

	kfree(rinfo);

	if (urb->status) {
		PRINTM(INFO, "URB Status is failed during fw load\n");
		kfree_skb(skb);
		return;
	}

	SyncFWHeader = kmalloc(sizeof(struct FWSyncHeader), GFP_ATOMIC);
	if (!SyncFWHeader) {
		PRINTM(INFO, "Failure to allocate SyncFWHeader\n");
		kfree_skb(skb);
		return;
	}
	
	memcpy(SyncFWHeader, skb->data + IPFIELD_ALIGN_OFFSET,
			sizeof(struct FWSyncHeader));

	if (!SyncFWHeader->Cmd) {
		PRINTM(INFO, "FW received Blk with correct CRC\n");
		PRINTM(INFO, "FW received Blk SeqNum = %d\n",
		       SyncFWHeader->SeqNum);
		cardp->CRC_OK = 1;
	} else {
		PRINTM(INFO, "FW received Blk with CRC error\n");
		cardp->CRC_OK = 0;
	}

	kfree_skb(skb);

	if (cardp->FWFinalBlk) {
		cardp->FwDnldOver = 1;
		goto exit;
	}

	if_prog_firmware(priv);

	if_usb_submit_rx_urb_fwload(priv);
exit:
	kfree(SyncFWHeader);

	return;

}

/**  
 *  @brief This function reads of the packet into the upload buff, 
 *  wake up the main thread and initialise the Rx callack.
 *  
 *  @param urb		pointer to struct urb
 *  @return 	   	N/A
 */
static void if_usb_receive(struct urb *urb, struct pt_regs *regs)
{
	struct read_cb_info *rinfo = (struct read_cb_info *)urb->context;
	wlan_private *priv = rinfo->priv;
	struct sk_buff *skb = rinfo->skb;
	struct usb_card_rec *cardp = (struct usb_card_rec *)priv->wlan_dev.card;

	int RecvLength = urb->actual_length;
	u8 *RecvBuff = NULL;
	u32 RecvType;
	u8 *cmdBuf;

#define MRVDRV_MIN_PKT_LEN	30

	ENTER();

	kfree(rinfo);

	if (RecvLength) {
		if (urb->status) {
			PRINTM(INFO, "URB Status is failed\n");
			kfree_skb(skb);
			goto setup_for_next;
		}

		RecvBuff = skb->data + IPFIELD_ALIGN_OFFSET;
		memcpy(&RecvType, RecvBuff, sizeof(u32));
		PRINTM(INFO, "Recv length = 0x%x\n", RecvLength);
		PRINTM(INFO, "Receive type = 0x%X\n", RecvType);
		RecvType = wlan_le32_to_cpu(RecvType);
		PRINTM(INFO, "Receive type after = 0x%X\n", RecvType);
	} else if (urb->status) {
		if (!cardp->rx_urb_recall) {
			PRINTM(INFO, "Card Is Removed\n");
			spin_lock(&priv->adapter->driver_lock);
			priv->adapter->SurpriseRemoved = 1;
			// Wake up main thread to handle card removal.
			if_usb_interrupt(priv, 0, 0);
			spin_unlock(&priv->adapter->driver_lock);
		}
		goto rx_exit;
	}


	switch (RecvType) {
	case CMD_TYPE_DATA:
		if (RecvLength > MRVDRV_ETH_RX_PACKET_BUFFER_SIZE +
		    MESSAGE_HEADER_LEN || RecvLength < MRVDRV_MIN_PKT_LEN) {
			PRINTM(INFO, "Packet length is Invalid\n");

			kfree_skb(skb);

			break;
		}

		skb_reserve(skb, IPFIELD_ALIGN_OFFSET);
		skb_put(skb, RecvLength);
		skb_pull(skb, MESSAGE_HEADER_LEN);
		libertas_process_rxed_packet(priv, skb);

		priv->wlan_dev.upld_len = (RecvLength - MESSAGE_HEADER_LEN);

		break;

	case CMD_TYPE_REQUEST:
		if (RecvLength > MRVDRV_SIZE_OF_CMD_BUFFER) {
			PRINTM(INFO, "The receive buffer is too large\n");
			kfree_skb(skb);

			break;
		}
		if (!in_interrupt())
			BUG();
		spin_lock(&priv->adapter->driver_lock);
		/* take care of CurCmd = NULL case by reading the 
		 * data to clear the interrupt */
		if (!priv->adapter->CurCmd) {
			cmdBuf = priv->wlan_dev.upld_buf;
			priv->adapter->HisRegCpy &= ~HIS_CmdUpLdRdy;
		} else {
			cmdBuf = priv->adapter->CurCmd->BufVirtualAddr;
		}

		usb_int_cause |= HIS_CmdUpLdRdy;
		priv->wlan_dev.upld_len = (RecvLength - MESSAGE_HEADER_LEN);
		memcpy(cmdBuf, RecvBuff + MESSAGE_HEADER_LEN,
		       priv->wlan_dev.upld_len);

		kfree_skb(skb);
		if_usb_interrupt(priv, HIS_CmdUpLdRdy, RX_SUCCESS);
		spin_unlock(&priv->adapter->driver_lock);

		PRINTM(INFO, "Wake up main thread to handle cmd response\n");
		break;

	case CMD_TYPE_INDICATION:
		/* Event cause handling */
		spin_lock(&priv->adapter->driver_lock);
		cardp->usb_event_cause = *(u32 *) (RecvBuff + MESSAGE_HEADER_LEN);

		PRINTM(INFO, "**EVENT** 0x%X\n", cardp->usb_event_cause);
		if (cardp->usb_event_cause & 0xffff0000) {
			libertas_send_tx_feedback(priv);
			break;
		}
		cardp->usb_event_cause = wlan_le32_to_cpu(cardp->usb_event_cause) << 3;
		usb_int_cause |= HIS_CardEvent;
		kfree_skb(skb);
		if_usb_interrupt(priv, HIS_CardEvent, RX_SUCCESS);
		spin_unlock(&priv->adapter->driver_lock);
		goto rx_exit;

	default:
		kfree_skb(skb);
		break;
	}

setup_for_next:
	if_usb_submit_rx_urb(priv);
rx_exit:
	LEAVE();
	return;
}

/** 
 *  @brief This function downloads data to FW  
 *  @param priv		pointer to wlan_private structure
 *  @param type		type of data
 *  @param buf		pointer to data buffer
 *  @param len		number of bytes
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_sbi_host_to_card(wlan_private * priv, u8 type, u8 * payload, u16 nb)
{
	int ret = WLAN_STATUS_FAILURE;
	u32 tmp;
	struct usb_card_rec *cardp = (struct usb_card_rec *)priv->wlan_dev.card;

	ENTER();

	PRINTM(INFO, "*** type = %u\n", type);
	PRINTM(INFO, "Size after = %d\n", nb);

	if (type == MVMS_CMD) {
		tmp = wlan_cpu_to_le32(CMD_TYPE_REQUEST);
		priv->wlan_dev.dnld_sent = DNLD_CMD_SENT;
		memcpy(cardp->bulk_out_buffer, (u8 *) & tmp,
		       MESSAGE_HEADER_LEN);

	} else {
		tmp = wlan_cpu_to_le32(CMD_TYPE_DATA);
		priv->wlan_dev.dnld_sent = DNLD_DATA_SENT;
		memcpy(cardp->bulk_out_buffer, (u8 *) & tmp,
		       MESSAGE_HEADER_LEN);
	}

	memcpy((cardp->bulk_out_buffer + MESSAGE_HEADER_LEN), payload, nb);

	ret =
	    usb_tx_block(priv, cardp->bulk_out_buffer, nb + MESSAGE_HEADER_LEN);

	return ret;
}

/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_reenable_host_interrupt(wlan_private * priv, u8 bits)
{
	return WLAN_STATUS_SUCCESS;
}

/* called with adapter->driver_lock held */
int libertas_sbi_get_int_status(wlan_private * priv, u8 * ireg)
{
	ENTER();

	*ireg = usb_int_cause;
	usb_int_cause = 0;

	PRINTM(INFO, "Int cause is 0x%X\n", *ireg);

	LEAVE();

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_read_event_cause(wlan_private * priv)
{
	struct usb_card_rec *cardp = priv->wlan_dev.card;
	priv->adapter->EventCause = cardp->usb_event_cause;
	/* Re-submit rx urb here to avoid event lost issue */
	if_usb_submit_rx_urb(priv);
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_get_cis_info(wlan_private * priv)
{
	return WLAN_STATUS_SUCCESS;
}

extern int machine_is_olpc;

static int reset_device(wlan_private *priv)
{
	int ret;

	ret = libertas_prepare_and_send_command(priv, HostCmd_CMD_802_11_RESET,
			   	    HostCmd_ACT_HALT, 0, 0, NULL);
#ifdef CONFIG_OLPC
	if (machine_is_olpc) {
		/* Frob the GPIO ED pin on the EC to reset the poxy thing too */

		/* Set DATA low */
		outb(0xfc, 0x381);
		outb(0x25, 0x382);
		outb(inb(0x383) & ~0x40, 0x383);

		/* Enable output */
		outb(0xfc, 0x381);
		outb(0x15, 0x382);
		outb(inb(0x383) | 0x40, 0x383); 
		
		printk(KERN_CRIT "Resetting OLPC wireless...\n");
		msleep(500);

		/* Disable output */
		outb(0xfc, 0x381);
		outb(0x15, 0x382);
		outb(inb(0x383) & ~0x40, 0x383); 

		msleep(5);
	}
#endif
	msleep_interruptible(10);

	return ret;
}

/** 
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_unregister_dev(wlan_private * priv)
{
	int ret = WLAN_STATUS_SUCCESS;

	/* Need to send a Reset command to device before USB resources freed
	 * and wlan_remove_card() called, then device can handle FW download
	 * again.
	 */
	if (priv)
		reset_device(priv);

	return ret;
}

/**  
 *  @brief This function registers driver.
 *  @param add		pointer to add_card callback function
 *  @param remove	pointer to remove card callback function
 *  @param arg		pointer to call back function parameter
 *  @return 	   	dummy success variable
 */
int *libertas_sbi_register(wlan_notifier_fn_add add, wlan_notifier_fn_remove remove,
		  void *arg)
{
	ENTER();

#ifdef SUPPORT_BOOT_COMMAND
	if (us_prob() == WLAN_STATUS_FAILURE) {
		return NULL;
	}
#endif

	wlan_card_add_cb = (usb_notifier_fn_add) add;
	wlan_card_remove_cb = (usb_notifier_fn_remove) remove;

	/* 
	 * API registers the Marvell USB driver
	 * to the USB system
	 */
	usb_register(&if_usb_driver);

	LEAVE();

	/* Return success to wlan layer */
	return (int *)0x1;
}

/**  
 *  @brief This function removes usb driver.
 *  @return 	   	N/A
 */
void libertas_sbi_unregister(void)
{
	ENTER();

#ifdef SUPPORT_BOOT_COMMAND
	us_close();

	if (UpdateStorage.u8DriverFunctionActive == DRIVER_ONLY_UPDATE_STORAGE) {
		/* API unregisters thedriver from USB subsystem */
		PRINTM(INFO, ">>> sbi_unregister:Driver Function = DRIVER_ONLY_UPDATE_STORAGE\n");
		goto usb_deregister_entry;
	}
#endif

	wlan_card_add_cb = NULL;
	wlan_card_remove_cb = NULL;

#ifdef SUPPORT_BOOT_COMMAND
usb_deregister_entry:
#endif

	/* API unregisters the driver from USB subsystem */
	usb_deregister(&if_usb_driver);

	LEAVE();
	return;
}

/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_probe_card(void *card_p)
{
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief  This function register usb device and initialize parameter
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS or WLAN_STATUS_FAILURE
 */
int libertas_sbi_register_dev(wlan_private * priv)
{

	struct usb_card_rec *cardp = (struct usb_card_rec *)priv->wlan_dev.card;
	ENTER();

	cardp->priv = priv;
	cardp->eth_dev = priv->wlan_dev.netdev;
	priv->hotplug_device = &(cardp->udev->dev);

	SET_NETDEV_DEV(cardp->eth_dev, &(cardp->udev->dev));

	PRINTM(INFO, "udev pointer is at %p\n", cardp->udev);

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief  stub function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_verify_fw_download(wlan_private * priv)
{
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief  This function download FW
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
static int if_prog_firmware(wlan_private * priv)
{
	struct usb_card_rec *cardp = priv->wlan_dev.card;
	struct FWData *fwdata;
	struct FWHeader *fwheader;
	u8 *firmware = priv->firmware->data;

	ENTER();

	fwdata = kmalloc(sizeof(struct FWData), GFP_ATOMIC);

	if (!fwdata)
		return WLAN_STATUS_FAILURE;

	fwheader = &fwdata->fwheader;

	if (!cardp->CRC_OK) {
		cardp->TotalBytes = cardp->FwLastBlkSent;
		cardp->FWSeqNum = cardp->LastSeqNum - 1;
	}

	PRINTM(INFO, "TotalBytes = %d\n", cardp->TotalBytes);

	memcpy(fwheader, &firmware[cardp->TotalBytes],
	       sizeof(struct FWHeader));

	cardp->FwLastBlkSent = cardp->TotalBytes;
	cardp->TotalBytes += sizeof(struct FWHeader);

	PRINTM(INFO, "Copy Data\n");
	memcpy(fwdata->data, &firmware[cardp->TotalBytes],
	       fwdata->fwheader.DataLength);

	PRINTM(INFO, "Data Length = %d\n", fwdata->fwheader.DataLength);

	cardp->FWSeqNum = cardp->FWSeqNum + 1;

	fwdata->SeqNum = cardp->FWSeqNum;
	cardp->LastSeqNum = fwdata->SeqNum;
	cardp->TotalBytes += fwdata->fwheader.DataLength;

	if (fwheader->DnldCmd == FW_HAS_DATA_TO_RECV) {
		PRINTM(INFO, "There is data to follow\n");
		PRINTM(INFO, "SeqNum = %d TotalBytes = %d\n", cardp->FWSeqNum,
		       cardp->TotalBytes);
		memcpy(cardp->bulk_out_buffer, fwheader, FW_DATA_XMIT_SIZE);
		usb_tx_block(priv, cardp->bulk_out_buffer, FW_DATA_XMIT_SIZE);

	} else if (fwdata->fwheader.DnldCmd == FW_HAS_LAST_BLOCK) {
		PRINTM(INFO, "Host has finished FW downloading\n");
		PRINTM(INFO, "Donwloading FW JUMP BLOCK\n");
		memcpy(cardp->bulk_out_buffer, fwheader, FW_DATA_XMIT_SIZE);
		usb_tx_block(priv, cardp->bulk_out_buffer, FW_DATA_XMIT_SIZE);
		cardp->FWFinalBlk = 1;
	}

	PRINTM(INFO, "The firmware download is done size is %d\n",
		cardp->TotalBytes);

	kfree(fwdata);

	LEAVE();

	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This function download fw
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_prog_firmware(wlan_private * priv)
{
	struct usb_card_rec *cardp = priv->wlan_dev.card;
	int i = 0;

	ENTER();

#ifdef SUPPORT_BOOT_COMMAND
	/* Issue Boot command = 1, Boot from Download-FW */
	if_usb_issue_boot_command(priv, BOOT_CMD_FW_BY_USB);
#endif

	if (if_usb_submit_rx_urb_fwload(priv) < 0) {
		PRINTM(INFO, "URB submission is failed\n");
		libertas_sbi_unregister();
		LEAVE();
		return WLAN_STATUS_FAILURE;
	}

restart:
	i = 0;
	priv->adapter->fw_ready = 0;

	cardp->TotalBytes = 0;
	cardp->FwLastBlkSent = 0;
	cardp->CRC_OK = 1;
	cardp->FwDnldOver = 0;
	cardp->FWSeqNum = -1;
	cardp->TotalBytes = 0;
	cardp->FWFinalBlk = 0;

	if_prog_firmware(priv);

	do {
		PRINTM(INFO, "Wlan sched timeout\n");
		i++;
		msleep_interruptible(100);
		if (priv->adapter->SurpriseRemoved || i >= 20)
			break;
	} while (!cardp->FwDnldOver);

	if (!cardp->FwDnldOver) {
		PRINTM(FATAL, "Failed to load fw, resetting device!\n");
		if (!usb_reset_device(cardp->udev)) {
			msleep(10);
			reset_device(priv);
			msleep(10);
			goto restart;
		}
		PRINTM(FATAL, "FW download failure, time = %d ms\n", i * 100);
		LEAVE();
		return WLAN_STATUS_FAILURE;
	}

	if_usb_submit_rx_urb(priv);

	/* Delay 200 ms to waiting for the FW ready */
	msleep_interruptible(200);

	priv->adapter->fw_ready = 1;

	LEAVE();
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_enable_host_int(wlan_private * priv)
{
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_disable_host_int(wlan_private * priv)
{
	return WLAN_STATUS_SUCCESS;
}

#ifdef ENABLE_PM
/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_suspend(wlan_private * priv)
{
	return WLAN_STATUS_SUCCESS;
}

/** 
 *  @brief This is a dummy function
 *  @param priv		pointer to wlan_private
 *  @return 	   	WLAN_STATUS_SUCCESS
 */
int libertas_sbi_resume(wlan_private * priv)
{
	return WLAN_STATUS_SUCCESS;
}
#endif

#ifdef CONFIG_PM
static int if_usb_suspend(struct usb_interface *intf, pm_message_t message)
{
	struct usb_card_rec *cardp = usb_get_intfdata(intf);
	wlan_private *priv = cardp->priv;

	ENTER();

	if (priv->adapter->PSState != PS_STATE_FULL_POWER)
		return -1;

	netif_device_detach(cardp->eth_dev);

	/* Unlink tx & rx urb */
	usb_kill_urb(cardp->tx_urb);
	usb_kill_urb(cardp->rx_urb);

	cardp->rx_urb_recall = 1;

	LEAVE();
	return 0;
}

static int if_usb_resume(struct usb_interface *intf)
{
	struct usb_card_rec *cardp = usb_get_intfdata(intf);

	ENTER();

	cardp->rx_urb_recall = 0;

	if_usb_submit_rx_urb(cardp->priv);

	netif_device_attach(cardp->eth_dev);

	LEAVE();
	return 0;
}
#endif
