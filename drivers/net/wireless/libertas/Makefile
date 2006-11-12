# EXTRA_CFLAGS += -Wpacked

usb8xxx-objs := wlan_main.o wlan_fw.o wlan_wext.o \
		wlan_rx.o wlan_tx.o wlan_cmd.o 	  \
		wlan_cmdresp.o wlan_scan.o	  \
		wlan_join.o wlan_11d.o 		  \
		wlan_ioctl.o wlan_debugfs.o	  \
		wlan_ethtool.o wlan_assoc.o

EXTRA_CFLAGS += -DDEBUG_LEVEL2
ifeq ($(CONFIG_LIBERTAS_USB_DEBUG), y)
EXTRA_CFLAGS += -DDEBUG_LEVEL4 -DPROC_DEBUG
endif


# This is needed to support the newer boot2 bootloader (v >= 3104)
EXTRA_CFLAGS += -DSUPPORT_BOOT_COMMAND -DUPDATE_BOOT2_BY_MFG
usb8xxx-objs += if_bootcmd.o
usb8xxx-objs += if_usb.o 

obj-$(CONFIG_LIBERTAS_USB) += usb8xxx.o

