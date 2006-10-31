/** @file if_usb.h
  * 
  * @brief This file contains definition for USB interface.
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
	10/11/05: Add Doxygen format comments
	
********************************************************/

#define CMD_TYPE_REQUEST                0xF00DFACE
#define CMD_TYPE_DATA                   0xBEADC0DE
#define CMD_TYPE_INDICATION             0xBEEFFACE

#define BULK_ENDPOINT_PRESENT		USB_ENDPOINT_DIR_MASK
#define BULK_ENDPOINT_MASK		USB_ENDPOINT_XFERTYPE_MASK
#define BULK_ENDPOINT_FOUND		USB_ENDPOINT_XFER_BULK
#define ENDPOINT_NUMBER_MASK		USB_ENDPOINT_NUMBER_MASK

#define BULK_OUT_PRESENT	0x00

#define IPFIELD_ALIGN_OFFSET	2

#define USB8388_VID_1	0x1286
#define USB8388_PID_1	0x2001
#define USB8388_VID_2	0x05a3
#define USB8388_PID_2	0x8388

#ifdef SUPPORT_BOOT_COMMAND
#define BOOT_CMD_FW_BY_USB     0x01
#define BOOT_CMD_FW_IN_EEPROM  0x02
#define BOOT_CMD_UPDATE_BOOT2  0x03
#define BOOT_CMD_UPDATE_FW     0x04
#define BOOT_CMD_MAGIC_NUMBER  0x4C56524D   /* M=>0x4D,R=>0x52,V=>0x56,L=>0x4C */

struct BootCMDStr
{
	u32 u32MagicNumber;
	u8  u8CMD_Tag;
	u8  au8Dumy[11];
};

#define BOOT_CMD_RESP_OK     0x0001
#define BOOT_CMD_RESP_FAIL   0x0000

struct BootCMDRespStr
{
	u32 u32MagicNumber;
	u8  u8CMD_Tag;
	u8  u8Result;
	u8  au8Dumy[2];
};
#endif /* SUPPORT_BOOT_COMMAND */

/** USB card description structure*/
struct usb_card_rec {
	struct net_device *eth_dev;
	struct usb_device *udev;
	struct urb *rx_urb, *tx_urb;
	u16 irq;
	u32 port;
	u8 flag;
	u16 host_int_mask;
	void *(*add) (struct usb_card_rec * card);
	int (*remove) (struct usb_card_rec * card);
	void (*user_isr) (int, void *, struct pt_regs *);
	void *priv;

	struct sk_buff *skb;
	int bulk_in_size;
	u8 bulk_in_endpointAddr;

	u8 *bulk_out_buffer;
	int bulk_out_size;
	u8 bulk_out_endpointAddr;

	u8 CRC_OK;
	u8 SendNextBlk;
	u8 IsFWDnld;
	u32 FWSeqNum;
	u32 LastSeqNum;
	u32 TotalBytes;
	u32 FwLastBlkSent;
	u8 FwDnldOver;
	u8 FWFinalBlk;

	u32 usb_event_cause;

	u8 tx_urb_pending;
	u8 rx_urb_pending;
	u8 rx_urb_recall;

#ifdef SUPPORT_BOOT_COMMAND
	u8			BootCMDACK;
	u8			BootCMDResp;
	const struct firmware	*usKernelFile;
#endif
};

typedef void *(*usb_notifier_fn_add) (struct usb_card_rec *);
typedef int (*usb_notifier_fn_remove) (struct usb_card_rec *);

/** FWHeader */
struct FWHeader {
	u32 DnldCmd;
	u32 BaseAddr;
	u32 DataLength;
	u32 CRC;
};

#define FW_MAX_DATA_BLK_SIZE	600
/** FWData */
struct FWData {
	struct FWHeader fwheader;
	u32 SeqNum;
	u8 data[FW_MAX_DATA_BLK_SIZE];
};

/** FWSyncHeader */
struct FWSyncHeader {
	u32 Cmd;
	u32 SeqNum;
};

#define REQ_TYPE	0	/* for compilation only */
#define REQ_CTRL	0	/* for compilation only */
#define TIME_OUT_VALUE	0	/* for compilation only */

#define FW_HAS_DATA_TO_RECV		0x00000001
#define FW_HAS_LAST_BLOCK		0x00000004

#define FW_DATA_XMIT_SIZE \
	sizeof(struct FWHeader) + fwdata->fwheader.DataLength + sizeof(u32)

#ifdef SUPPORT_BOOT_COMMAND
typedef struct StUpdateStorage {
	u8  u8DriverFunctionActive;
	u8  u8FileFormat;
	u8  *pu8Image;
	u32 u32Image_len;
} StUpdateStorage;

#define DRIVER_NORMAL                0x01
#define DRIVER_ONLY_UPDATE_STORAGE   0x02

#define UPDATE_STORAGE_NULL          0x00
#define UPDATE_STORAGE_BOOT2         0x03
#define UPDATE_STORAGE_FW            0x04

/** FileHeader */
typedef struct _FileHeader {
	u32	DnldCmd;
	u32	BaseAddr;
	u32	DataLength;
	u32	CRC;
} __attribute__ ((packed)) FileHeader, *pFileHeader;

#define FILE_MAX_DATA_BLK_SIZE	600

/** FileData */
typedef struct _FileData {
	FileHeader	fileheader;
	u32	SeqNum;
	u8	data[FILE_MAX_DATA_BLK_SIZE];
} __attribute__ ((packed)) FileData, pFileData;

/** FileSyncHeader */
typedef struct _FileSyncHeader {
	u32	Cmd;
	u32	SeqNum;
} __attribute__ ((packed)) FileSyncHeader;

#define FILE_DATA_XMIT_SIZE \
	sizeof(FileHeader) + sFileData.fileheader.DataLength + sizeof(u32)

#define FILE_HAS_DATA_TO_RECV	0x00000001
#define FILE_HAS_LAST_BLOCK  	0x00000004

int usb_tx_block(wlan_private *priv, u8 *payload, u16 nb);
void if_usb_free(struct usb_card_rec *cardp);

int us_prob(void);
int us_close(void);
int us_usb_tx_block(struct usb_card_rec *cardp, u16 nb);
int us_usb_submit_rx_urb(struct usb_card_rec *cardp);
int us_start(struct usb_card_rec *card);
int us_prog_storage(struct usb_card_rec *cardp);
int us_usb_issue_boot_command(struct usb_card_rec *cardp, int iValue);

void us_usb_write_bulk_callback(struct urb *urb, struct pt_regs *regs);
void us_usb_receive(struct urb *urb, struct pt_regs *regs);
void us_usb_disconnect(struct usb_interface *intf);

#ifdef UPDATE_BOOT2_BY_MFG
typedef struct {
	u16 	cmd;	/* message type */
	u16 	len;
	u16 	seq;
	u16 	result;
	u32 	MfgCmd;
} PkHeader_t;

typedef struct {
	PkHeader_t	header;
	u32 	action;
	u32 	Error; 
	u32 	signature;
	u32 	sector_erase;
	u32 	address;
	u32 	lenInByte;
	u8  	byte[0];
} spi_CmdEeprom_t;

typedef struct TagMCBW_Header {
	u32 	Signature;
	u16 	Tag;
	u16 	TotalLength;
	u16 	Function_Flag;
	u16 	CommandLength;
} MCBW_hdr, *pMCBW_hdr;

typedef struct TagMCSW_Header {
	u32 	Signature;
	u16 	Tag;
	u16 	DataResidue;
	u16 	Status;
	u16 	CommandLength;
} MCSW_hdr, *pMCSW_hdr;

typedef struct {
	MCBW_hdr       	stMCBW;
	spi_CmdEeprom_t	stMfg_Cmd;
} Send_Mfg_Data;

typedef struct {
	MCSW_hdr       	stMCSW;
	spi_CmdEeprom_t	stMfg_Cmd;
} Receive_Mfg_Data;

struct stMfgUpdateBoot2{
	u32 	u32Address;
	u32 	u32RemainLength;	
	u32 	u32SeqNum;
	Send_Mfg_Data	*pstSendData;
	u8  	*pu8Image;	
	u8  	u8TX_Call_Back;
	u8  	u8RX_Received;
	u8  	u8Mfg_Boot2_Update;
	u8  	u8Mfg_Error_Received;	
};

#define BOOT2_VERSION_OLD    	0x3102
#define UPDATE_STORAGE_BY_MFG	0x05
#define MFG_UPDATE_BOOT2_SIZE	0x140
#define MCBWSignature        	0x4D434257	/* "MCBW" Token */
#define MCSWSignature        	0x4D435357	/* "MCSW" Token */
#define FUNCTION_FLAG        	0x0008

#define Host_CMD_MFG_COMMAND 	0x1040
#define MFG_CMD_SPI_EEPROM   	(0x1000 + 0x0027)
#define MFG_RSP_SPI_EEPROM   	(0x1000 + 0x8000 + 0x0027)
#define HostCmd_ACT_GEN_SET  	0x0001
#define SIGNATURE_SPIEEPROM  	0xc5c01688

int us_mfg_Receive_check(u8 * u8Buffer);
int us_mfg_Update_Boot2(struct usb_card_rec *cardp);
#endif /* UPDATE_BOOT2_BY_MFG */

#endif /* SUPPORT_BOOT_COMMAND */
