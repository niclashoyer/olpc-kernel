/*
 *  linux/arch/arm/plat-pxa/generic.c
 *
 *  Code to PXA processor lines
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifdef CONFIG_ANDROID_PMEM

#include <linux/platform_device.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include <linux/bootmem.h>
#include <asm/page.h>

#include <plat/pmem.h>

#include <linux/android_pmem.h>

void __init pxa_add_pmem(char *name, size_t size,
			 int no_allocator, 
			 int cached, int buffered)
{
	struct platform_device *android_pmem_device;
	struct android_pmem_platform_data *android_pmem_pdata;
	static int id;
	void *addr;

	android_pmem_device = kzalloc(sizeof(struct platform_device), GFP_KERNEL);
	if(android_pmem_device == NULL)
		return ;

	android_pmem_pdata = kzalloc(sizeof(struct android_pmem_platform_data), GFP_KERNEL);
	if(android_pmem_pdata == NULL) {
		kfree(android_pmem_device);
		return ;
	}

#if 0
	/* moved to pmem code as a hack to avoid creating this allocation even
	/* when vmeta is never used. */
	android_pmem_device->dev.coherent_dma_mask = DMA_BIT_MASK(32);

        addr = dma_alloc_coherent(&android_pmem_device->dev,
                                  size,
                                  &android_pmem_pdata->start,
                                  GFP_ATOMIC);

	if (addr == NULL) {
		pr_info("PMEM: pxa_add_pmem failed to allocate memory\n");
		return;
	} else {
		pr_info("PMEM: Allocated %ld bytes at 0x%08lx\n", size, addr);
	}
#else
	android_pmem_pdata->start = 0;
#endif

	android_pmem_pdata->no_allocator = no_allocator;
	android_pmem_pdata->size = size;
	android_pmem_pdata->name = name;
	android_pmem_pdata->cached = cached;
	android_pmem_pdata->buffered = buffered;

	android_pmem_device->name = "android_pmem";
	android_pmem_device->id = id++;
	android_pmem_device->dev.platform_data = android_pmem_pdata;

	platform_device_register(android_pmem_device);
}
#endif
