#ifndef __LINUX_USB_GADGET_PXA_COMMON_H
#define __LINUX_USB_GADGET_PXA_COMMON_H

enum ep0_state {
	EP0_IDLE,
	EP0_IN_DATA_PHASE,
	EP0_OUT_DATA_PHASE,
	EP0_STALL,
	EP0_IN_FAKE,
	EP0_NO_ACTION
};


enum usb_phy_type {
        USB_PHY_TYPE_UNKNOWN = 0,
        USB_PHY_TYPE_OTG,
        USB_PHY_TYPE_HSIC,
        USB_PHY_TYPE_ULPI,
};

enum usb_port_speed {
        USB_PORT_SPEED_FULL = 0,        /* full speed: 0x0 */
        USB_PORT_SPEED_LOW,                     /* low speed: 0x1 */
        USB_PORT_SPEED_HIGH,            /* high speed: 0x2 */
        USB_PORT_SPEED_UNKNOWN,         /* unknown speed: 0x3 */
};

#define DMSG(stuff...)  pr_debug("udc: " stuff)

#endif /* __LINUX_USB_GADGET_PXA_COMMON_H */
