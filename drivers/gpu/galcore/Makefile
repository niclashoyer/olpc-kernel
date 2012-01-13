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

ifeq ($(CONFIG_GALCORE_DEBUG),y)
ccflags-y += -DDBG=1 -DDEBUG=1 -D_DEBUG=1
else
ccflags-y += -DDBG=0
endif

ifeq ($(CONFIG_GALCORE_NO_DMA_COHERENT),y)
ccflags-y += -DNO_DMA_COHERENT=1
endif

ifeq ($(CONFIG_GALCORE_ENABLE_ARM_L2_CACHE),y)
ccflags-y += -DENABLE_ARM_L2_CACHE=1
else
ccflags-y += -DENABLE_ARM_L2_CACHE=0
endif

ifeq ($(CONFIG_GALCORE_PLATFORM_GPU),y)
ccflags-y += -DUSE_PLATFORM_DRIVER=1
else
ccflags-y += -DUSE_PLATFORM_DRIVER=0
endif

ifeq ($(CONFIG_GALCORE_USE_PROFILER),y)
ccflags-y += -DVIVANTE_PROFILER=1
else
ccflags-y += -DVIVANTE_PROFILER=0
endif

ifeq ($(CONFIG_GALCORE_ENABLE_GPU_CLOCK_BY_DRIVER),y)
ccflags-y += -DENABLE_GPU_CLOCK_BY_DRIVER=1
else
ccflags-y += -DENABLE_GPU_CLOCK_BY_DRIVER=0
endif

ifeq ($(CONFIG_GALCORE_USE_NEW_LINUX_SIGNAL),y)
ccflags-y += -DUSE_NEW_LINUX_SIGNAL=1
else
ccflags-y += -DUSE_NEW_LINUX_SIGNAL=0
endif

ifeq ($(CONFIG_GALCORE_NO_USER_DIRECT_ACCESS_FROM_KERNEL),y)
ccflags-y += -DNO_USER_DIRECT_ACCESS_FROM_KERNEL=1
endif

obj-$(CONFIG_VIVANTE_GC_SUPPORT)        += galcore.o
endif
