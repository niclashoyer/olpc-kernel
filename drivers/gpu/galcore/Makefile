ifeq ($(CONFIG_GALCORE_MARVELL),y)
BASEDIR	    :=  marvell
ARCHDIR     :=  $(BASEDIR)/arch/unified/hal/kernel
HALDIR      :=  $(BASEDIR)/hal/kernel
OSDIR       :=  $(BASEDIR)/hal/os/linux/kernel

ccflags-y   :=  -Idrivers/gpu/galcore/$(BASEDIR)/hal/inc \
                -Idrivers/gpu/galcore/$(HALDIR) \
                -Idrivers/gpu/galcore/$(ARCHDIR) \
                -Idrivers/gpu/galcore/$(BASEDIR)/hal/user

galcore-y   :=  $(OSDIR)/gc_hal_kernel_debug.o \
                $(OSDIR)/gc_hal_kernel_device.o \
                $(OSDIR)/gc_hal_kernel_driver.o \
                $(OSDIR)/gc_hal_kernel_linux.o \
                $(OSDIR)/gc_hal_kernel_os.o \
                $(HALDIR)/gc_hal_kernel.o \
                $(HALDIR)/gc_hal_kernel_command.o \
                $(HALDIR)/gc_hal_kernel_heap.o \
                $(HALDIR)/gc_hal_kernel_mmu.o \
                $(HALDIR)/gc_hal_kernel_video_memory.o \
                $(ARCHDIR)/gc_hal_kernel_hardware.o

ifeq ($(CONFIG_GALCORE_USE_3D_VG),y)
galcore-y   +=  $(HALDIR)/gc_hal_kernel_event.o
else
galcore-y   +=  $(HALDIR)/gc_hal_kernel_interrupt.o \
                $(ARCHDIR)/gc_hal_kernel_hardware_command.o
endif
endif

ifeq ($(CONFIG_GALCORE_VIVANTE),y)
BASEDIR	    :=  vivante
ARCHDIR     :=  $(BASEDIR)/arch/XAQ2/hal/kernel
HALDIR      :=  $(BASEDIR)/hal/kernel
OSDIR       :=  $(BASEDIR)/hal/os/linux/kernel

ccflags-y   :=  -Idrivers/gpu/galcore/$(BASEDIR)/hal/inc \
                -Idrivers/gpu/galcore/$(OSDIR) \
                -Idrivers/gpu/galcore/$(HALDIR) \
                -Idrivers/gpu/galcore/$(HALDIR)/inc \
                -Idrivers/gpu/galcore/$(ARCHDIR)

galcore-y   :=  $(OSDIR)/gc_hal_kernel_device.o \
                $(OSDIR)/gc_hal_kernel_driver.o \
                $(OSDIR)/gc_hal_kernel_linux.o \
                $(OSDIR)/gc_hal_kernel_os.o \
                $(OSDIR)/gc_hal_kernel_math.o

ifeq ($(CONFIG_GALCORE_USE_3D_VG),y)
galcore-y   +=  $(HALDIR)/gc_hal_kernel.o \
                $(HALDIR)/gc_hal_kernel_command.o \
                $(HALDIR)/gc_hal_kernel_db.o \
                $(HALDIR)/gc_hal_kernel_debug.o \
                $(HALDIR)/gc_hal_kernel_event.o \
                $(HALDIR)/gc_hal_kernel_heap.o \
                $(HALDIR)/gc_hal_kernel_mmu.o \
                $(HALDIR)/gc_hal_kernel_video_memory.o \
                $(ARCHDIR)/gc_hal_kernel_context.o \
                $(ARCHDIR)/gc_hal_kernel_hardware.o

ifeq ($(CONFIG_GALCORE_ENABLE_VG),y)
galcore-y   +=  $(HALDIR)/gc_hal_kernel_vg.o \
                $(HALDIR)/gc_hal_kernel_command_vg.o \
                $(HALDIR)/gc_hal_kernel_interrupt_vg.o \
                $(HALDIR)/gc_hal_kernel_mmu_vg.o \
                $(HALDIR)/gc_hal_kernel_vg.o \
                $(ARCHDIR)/gc_hal_kernel_hardware_command_vg.o \
                $(ARCHDIR)/gc_hal_kernel_hardware_vg.o
endif
else
galcore-y   +=  $(HALDIR)/gc_hal_kernel.o \
                $(HALDIR)/gc_hal_kernel_command.o \
                $(HALDIR)/gc_hal_kernel_heap.o \
                $(HALDIR)/gc_hal_kernel_interrupt.o \
                $(HALDIR)/gc_hal_kernel_mm.o \
                $(HALDIR)/gc_hal_kernel_video_memory.o \
                $(OSDIR)/gc_hal_kernel_debug.o \
                $(ARCHDIR)/gc_hal_kernel_hardware.o \
                $(OSDIR)/gc_hal_kernel_hardware_command.o \
endif
endif
endif

ifeq ($(CONFIG_GALCORE_DEBUG),y)
ccflags-y += -DDBG=1 -DDEBUG -D_DEBUG
else
ccflags-y += -DDBG=0
endif

ifeq ($(CONFIG_GALCORE_NO_DMA_COHERENT),y)
ccflags-y += -DNO_DMA_COHERENT
endif

ifeq ($(CONFIG_GALCORE_USE_POWER_MANAGEMENT),y)
ccflags-y += -DgcdPOWER_MANAGEMENT=1
else
ccflags-y += -DgcdPOWER_MANAGEMENT=0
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
else
ccflags-y += -DNO_USER_DIRECT_ACCESS_FROM_KERNEL=0
endif

ifeq ($(CONFIG_GALCORE_FORCE_ALL_VIDEO_MEMORY_CACHED),y)
ccflags-y += -DgcdPAGED_MEMORY_CACHEABLE=1
else
ccflags-y += -DgcdPAGED_MEMORY_CACHEABLE=0
endif

ifeq ($(CONFIG_GALCORE_NONPAGED_MEMORY_CACHEABLE),y)
ccflags-y += -DgcdNONPAGED_MEMORY_CACHEABLE=1
else
ccflags-y += -DgcdNONPAGED_MEMORY_CACHEABLE=0
endif

ifeq ($(CONFIG_GALCORE_NONPAGED_MEMORY_BUFFERABLE),y)
ccflags-y += -DgcdNONPAGED_MEMORY_BUFFERABLE=1
else
ccflags-y += -DgcdNONPAGED_MEMORY_BUFFERABLE=0
endif


ifeq ($(CONFIG_GALCORE_CACHE_FUNCTION_UNIMPLEMENTED),y)
ccflags-y += -DgcdCACHE_FUNCTION_UNIMPLEMENTED=1
else
ccflags-y += -DgcdCACHE_FUNCTION_UNIMPLEMENTED=0
endif

ifeq ($(CONFIG_GALCORE_SUPPORT_SWAP_RECTANGLE),y)
ccflags-y += -DgcdSUPPORT_SWAP_RECTANGLE=1
else
ccflags-y += -DgcdSUPPORT_SWAP_RECTANGLE=0
endif

ifeq ($(CONFIG_GALCORE_ENABLE_VG),y)
ccflags-y += -DgcdENABLE_VG=1
else
ccflags-y += -DgcdENABLE_VG=0
endif

ifeq ($(CONFIG_SMP),y)
ccflags-y += -DgcdSMP=1
else
ccflags-y += -DgcdSMP=0
endif

ifeq ($(CONFIG_GALCORE_ENABLE_OUTER_CACHE_PATCH),y)
ccflags-y += -DgcdENABLE_OUTER_CACHE_PATCH=1
else
ccflags-y += -DgcdENABLE_OUTER_CACHE_PATCH=0
endif

obj-$(CONFIG_VIVANTE_GC_SUPPORT)        += galcore.o
