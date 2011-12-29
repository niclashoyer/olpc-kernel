ifeq ($(CONFIG_GALCORE_MARVELL),y)
ccflags-y   :=  -Idrivers/gpu/galcore/marvell/hal/inc \
                -Idrivers/gpu/galcore/marvell/hal/kernel \
                -Idrivers/gpu/galcore/marvell/arch/unified/hal/kernel \
                -Idrivers/gpu/galcore/marvell/hal/user

galcore-y   :=  marvell/hal/os/linux/kernel/gc_hal_kernel_debug.o \
                marvell/hal/os/linux/kernel/gc_hal_kernel_device.o \
                marvell/hal/os/linux/kernel/gc_hal_kernel_driver.o \
                marvell/hal/os/linux/kernel/gc_hal_kernel_linux.o \
                marvell/hal/os/linux/kernel/gc_hal_kernel_os.o \
                marvell/hal/kernel/gc_hal_kernel.o \
                marvell/hal/kernel/gc_hal_kernel_command.o \
                marvell/hal/kernel/gc_hal_kernel_heap.o \
                marvell/hal/kernel/gc_hal_kernel_mmu.o \
                marvell/hal/kernel/gc_hal_kernel_video_memory.o \
                marvell/arch/unified/hal/kernel/gc_hal_kernel_hardware.o

ifeq ($(CONFIG_GALCORE_USE_3D_VG),y)
galcore-y   +=  marvell/hal/kernel/gc_hal_kernel_event.o
else
galcore-y   +=  marvell/hal/kernel/gc_hal_kernel_interrupt.o \
                marvell/arch/unified/marvell/hal/kernel/gc_hal_kernel_hardware_command.o
endif

obj-$(CONFIG_VIVANTE_GC_SUPPORT)        += galcore.o
endif
