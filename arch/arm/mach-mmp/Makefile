#
# Makefile for Marvell's PXA168 processors line
#

obj-y				+= common.o clock-dt.o devices.o time.o irq.o

# SoC support
obj-$(CONFIG_CPU_PXA168)	+= pxa168.o
obj-$(CONFIG_CPU_PXA910)	+= pxa910.o
obj-$(CONFIG_CPU_MMP2)		+= mmp2.o sram.o clock-mmp.o

ifeq ($(CONFIG_PM),y)
obj-$(CONFIG_CPU_PXA910)	+= pm-pxa910.o
#obj-$(CONFIG_CPU_MMP2)		+= pm-mmp2.o
obj-$(CONFIG_CPU_MMP2)		+= pm-mmp3.o
endif

obj-$(CONFIG_SMP)		+= platsmp.o headsmp.o mmp3_coherent_fix.o
obj-$(CONFIG_HOTPLUG_CPU)	+= hotplug.o

# USB PHY support
obj-$(CONFIG_USB_SUPPORT)	+= u2o_phy.o

# board support
obj-$(CONFIG_MACH_ASPENITE)	+= aspenite.o
obj-$(CONFIG_MACH_ZYLONITE2)	+= aspenite.o
obj-$(CONFIG_MACH_AVENGERS_LITE)+= avengers_lite.o
obj-$(CONFIG_MACH_TAVOREVB)	+= tavorevb.o
obj-$(CONFIG_MACH_TTC_DKB)	+= ttc_dkb.o
obj-$(CONFIG_MACH_BROWNSTONE)	+= brownstone.o
obj-$(CONFIG_MACH_FLINT)	+= flint.o
obj-$(CONFIG_MACH_MARVELL_JASPER) += jasper.o
obj-$(CONFIG_MACH_MMP_DT)	+= mmp-dt.o
obj-$(CONFIG_MACH_MMP2_DT)	+= mmp2-dt.o mfp-dt.o
obj-$(CONFIG_MACH_TETON_BGA)	+= teton_bga.o
obj-$(CONFIG_MACH_OLPC_XO_1_75)	+= olpc-xo-1-75.o
obj-$(CONFIG_MACH_OLPC_XO_3)	+= olpc-xo-3.o
obj-$(CONFIG_OLPC)		+= olpc_ofw.o olpc_dt.o
