# EXTRA_CFLAGS += -Wpacked

usb8xxx-objs := wlan_main.o wlan_fw.o wlan_wext.o \
		wlan_rx.o wlan_tx.o \
		wlan_cmd.o wlan_cmdresp.o \
		wlan_proc.o wlan_scan.o wlan_join.o \
		wlan_11d.o wlan_ioctl.o

ifeq ($(CONFIG_LIBERTAS_USB_DEBUG), y)
usb8xxx-objs += wlan_debug.o
EXTRA_CFLAGS = -DDEBUG_LEVEL4
endif

usb8xxx-objs += if_usb.o

obj-$(CONFIG_LIBERTAS_USB) += usb8xxx.o

