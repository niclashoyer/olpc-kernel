/*
 *  linux/arch/arm/mach-mmp/include/mach/sram.h
 *
 *  SRAM Memory Management
 *
 *  Copyright (c) 2011 Marvell Semiconductors Inc.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as
 *  published by the Free Software Foundation.
 *
 */

#ifndef __ASM_ARCH_SRAM_H
#define __ASM_ARCH_SRAM_H

#include <linux/genalloc.h>

/* ARBITRARY:  SRAM allocations are multiples of this 2^N size */
#define AUDIO_SRAM_GRANULARITY  1024
#define VIDEO_SRAM_GRANULARITY  64
#define SRAM_GRANULARITY	512

enum sram_type {
	MMP_DMA_UNDEFINED = 0,
	MMP_ASRAM,
	MMP_ISRAM,
	MMP_VSRAM,
};

struct sram_platdata {
	char *pool_name;
	int granularity;
};

extern struct gen_pool *sram_get_gpool(char *pool_name);
extern void *sram_alloc(char *name, size_t len, dma_addr_t *dma);
extern void sram_free(char *name, void *addr, size_t len);

#endif /* __ASM_ARCH_SRAM_H */
