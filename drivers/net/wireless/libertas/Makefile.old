#
# File: Makefile
#
# (c) Copyright © 2003-2006, Marvell International Ltd. 
# All Rights Reserved
#
# This software file (the "File") is distributed by Marvell International 
# Ltd. under the terms of the GNU General Public License Version 2, June 1991 
# (the "License").  You may use, redistribute and/or modify this File in 
# accordance with the terms and conditions of the License, a copy of which 
# is available along with the File in the license.txt file or by writing to 
# the Free Software Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 
# 02111-1307 or on the worldwide web at http://www.gnu.org/licenses/gpl.txt.
#
# THE FILE IS DISTRIBUTED AS-IS, WITHOUT WARRANTY OF ANY KIND, AND THE 
# IMPLIED WARRANTIES OF MERCHANTABILITY OR FITNESS FOR A PARTICULAR PURPOSE 
# ARE EXPRESSLY DISCLAIMED.  The License provides additional details about 
# this warranty disclaimer.
#

#############################################################################
# Directories 
#############################################################################

# Directory of kernel source
KERNELVER := $(shell uname -r)
KERNELDIR = /lib/modules/$(KERNELVER)/build

# Directory of driver binary
BINDIR = ../bin_usb8388
INSTALLDIR = /lib/modules/$(KERNELVER)/kernel/drivers/usb


#############################################################################
# Configuration Options
#############################################################################

# Debug Option
# DEBUG LEVEL n/1/2/3/4:
# n: NO DEBUG
# 1: Only PRINTM(MSG,...)
# 2: PRINTM(MSG,...) and PRINTM(FATAL,...)
# 3: PRINTM(MSG,...), PRINTM(FATAL,...) and PRINTM(WARN,...)
# 4: PRINTM(MSG,...), PRINTM(FATAL,...), PRINTM(WARN,...) and PRINTM(INFO,...)
CONFIG_DEBUG=1

# Proc in /proc/net/wlan
CONFIG_PROC_DEBUG=y

# Linux Power Management
CONFIG_ENABLE_PM=n

# Re-association in driver
CONFIG_REASSOCIATION=y


#############################################################################
# Compiler Flags
#############################################################################

CFLAGS += -I$(PWD)/os/linux
CFLAGS += -I$(PWD)/wlan
CFLAGS += -I$(PWD)/if/if_usb 
CFLAGS += -I$(KERNELDIR)/include

CFLAGS += -DFPNUM='"14"'

ifeq ($(CONFIG_DEBUG),1)
	CFLAGS += -DDEBUG_LEVEL1
endif

ifeq ($(CONFIG_DEBUG),2)
	CFLAGS += -DDEBUG_LEVEL1
	CFLAGS += -DDEBUG_LEVEL2
	DBG=	-dbg
endif

ifeq ($(CONFIG_DEBUG),3)
	CFLAGS += -DDEBUG_LEVEL1
	CFLAGS += -DDEBUG_LEVEL2
	CFLAGS += -DDEBUG_LEVEL3
	DBG=	-dbg
endif

ifeq ($(CONFIG_DEBUG),4)
	CFLAGS += -DDEBUG_LEVEL1
	CFLAGS += -DDEBUG_LEVEL2
	CFLAGS += -DDEBUG_LEVEL3
	CFLAGS += -DDEBUG_LEVEL4
	DBG=	-dbg
endif

ifeq ($(CONFIG_PROC_DEBUG),y)
	CFLAGS += -DPROC_DEBUG
endif

ifeq ($(CONFIG_ENABLE_PM),y)
	CFLAGS += -DENABLE_PM
endif

ifeq ($(CONFIG_REASSOCIATION),y)
	CFLAGS += -DREASSOCIATION
endif


#############################################################################
# Make Targets
#############################################################################

# If KERNELRELEASE is defined, we've been invoked from the kernel build 
# system and can use it's language.

ifneq ($(KERNELRELEASE),)

WLANOBJS =	wlan/wlan_main.o wlan/wlan_fw.o wlan/wlan_wext.o \
		wlan/wlan_rx.o wlan/wlan_tx.o \
		wlan/wlan_cmd.o wlan/wlan_cmdresp.o \
		wlan/wlan_proc.o wlan/wlan_scan.o wlan/wlan_join.o \
		wlan/wlan_11d.o  

ifeq ($(CONFIG_PROC_DEBUG), y)
WLANOBJS += wlan/wlan_debug.o
endif

IFOBJS := if/if_usb/if_usb.o
obj-m := usb8xxx.o
usb8xxx-objs := $(WLANOBJS) $(IFOBJS)

# Otherwise we were called directly from the command line; invoke the kernel build system.
else

default:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) modules

endif

###############################################################

export		CFLAGS KERNELDIR 

.PHONY: app/wlanconfig wlan clean distclean

	@echo "Finished Making Marvell Wlan Linux Driver"


wlan app/wlanconfig:
	$(MAKE) -C $@

echo:
		@echo "===> Driver will be put to ../bin_usb8388 directory..."

build:		echo default

		@if [ ! -d $(BINDIR) ]; then \
			mkdir $(BINDIR); \
		fi 

		mv usb8xxx.ko $(BINDIR)/usb8388$(DBG).ko
		cp -f README $(BINDIR)
		$(MAKE) -C app/wlanconfig $@ INSTALLDIR=$(BINDIR)
		cp -r config $(BINDIR)

install: default
		cp -f usb8xxx.ko $(INSTALLDIR)/usb8388$(DBG).ko
		@echo $(INSTALLDIR)
		@echo "===> USB8388 driver installed"

clean:
		rm -f *.ko .*.ko.cmd
		-find . -name "*.o" -exec rm {} \;
		-find . -name ".*.o.cmd" -exec rm {} \;
		-find . -name "*.mod.c" -exec rm {} \;
		$(MAKE) -C app/wlanconfig $@

distclean:
		-find . -name "*.o" -exec rm {} \;
		-find . -name ".*.o.cmd" -exec rm {} \;
		-find . -name "*.orig" -exec rm {} \;
		-find . -name "*.swp" -exec rm {} \;
		-find . -name "*.*~" -exec rm {} \;
		-find . -name "*~" -exec rm {} \;
		-find . -name "*.d" -exec rm {} \;
		-find . -name "*.a" -exec rm {} \;
		-find . -name "tags" -exec rm {} \;
		-find . -name "*.mod.c" -exec rm {} \;
		-find . -name "*.ko" -exec rm {} \;
		-find . -name ".*.ko.cmd" -exec rm {} \;
		-find . -name ".*" -exec rm -rf 2> /dev/null \;
		-rm -rf .tmp_versions/
		$(MAKE) -C app/wlanconfig $@

newlogs:
		rm -f /var/log/message*
		sleep 1
		/etc/rc.d/init.d/syslog restart

rmtags:
		rm -f tags

tags:		rmtags
		ctags -R *.[ch] wlan/*.[ch] if/if_usb/*.[ch] os/linux/*.[ch] \
			$(KERNELDIR)/include/linux \
			$(KERNELDIR)/include/net $(KERNELDIR)/include/asm 

# End of file
