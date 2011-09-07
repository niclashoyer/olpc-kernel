#
# Makefile for the galcore device driver.

ccflags-y   :=  -Idrivers/gpu/galcore/hal/inc \
		-Idrivers/gpu/galcore/hal/kernel \
		-Idrivers/gpu/galcore/arch/unified/hal/kernel/ \
		-Idrivers/gpu/galcore/hal/user

galcore-y   :=	hal/os/linux/kernel/gc_hal_kernel_debug.o \
		hal/os/linux/kernel/gc_hal_kernel_device.o \
		hal/os/linux/kernel/gc_hal_kernel_driver.o \
		hal/os/linux/kernel/gc_hal_kernel_linux.o \
		hal/os/linux/kernel/gc_hal_kernel_os.o \
		hal/kernel/gc_hal_kernel.o \
		hal/kernel/gc_hal_kernel_command.o \
		hal/kernel/gc_hal_kernel_heap.o \
		hal/kernel/gc_hal_kernel_mmu.o \
		hal/kernel/gc_hal_kernel_video_memory.o \
		arch/unified/hal/kernel/gc_hal_kernel_hardware.o 

#ifeq ($(CONFIG_GALCORE_USE_3D_VG), 1)
galcore-y   +=	hal/kernel/gc_hal_kernel_event.o
#else
galcore-y   +=	hal/kernel/gc_hal_kernel_interrupt.o \
		arch/unified/hal/kernel/gc_hal_kernel_hardware_command.o 
#endif

obj-$(CONFIG_GALCORE)	+= galcore.o
