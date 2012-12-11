/*
 *  linux/arch/arm/mach-mmp/sram.c
 *
 *  based on mach-davinci/sram.c - DaVinci simple SRAM allocator
 *
 *  Copyright (c) 2011 Marvell Semiconductors Inc.
 *  All Rights Reserved
 *
 *  Add for mmp sram support - Leo Yan <leoy@marvell.com>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as
 *  published by the Free Software Foundation.
 *
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/genalloc.h>

#include <mach/sram.h>
#include <asm/mach/map.h>

struct sram_bank_info {
	char *pool_name;
	struct gen_pool *gpool;
	int granularity;

	phys_addr_t sram_phys;
	void __iomem *sram_virt;
	u32 sram_size;

	struct list_head node;
};

static DEFINE_MUTEX(sram_lock);
static LIST_HEAD(sram_bank_list);

struct gen_pool *sram_get_gpool(char *pool_name)
{
	struct sram_bank_info *info = NULL;

	if (!pool_name)
		return NULL;

	mutex_lock(&sram_lock);

	list_for_each_entry(info, &sram_bank_list, node)
		if (!strcmp(pool_name, info->pool_name))
			break;

	mutex_unlock(&sram_lock);

	if (&info->node == &sram_bank_list)
		return NULL;

	return info->gpool;
}

static struct sram_bank_info *sram_get_avail(char *pool_name)
{
	struct sram_bank_info *info = NULL;

	if (!pool_name)
		return NULL;

	mutex_lock(&sram_lock);

	list_for_each_entry(info, &sram_bank_list, node)
		if (!strcmp(pool_name, info->pool_name))
			break;

	mutex_unlock(&sram_lock);

	if (&info->node == &sram_bank_list)
		return NULL;

	return info;
}

void *sram_alloc(char *pool_name, size_t len, dma_addr_t * dma)
{
	unsigned long vaddr;
	struct sram_bank_info *info;
	dma_addr_t dma_base;

	info = sram_get_avail(pool_name);
	if (info == NULL) {
		pr_err("failed to alloc sram for %s\n", pool_name);
		return NULL;
	}

	dma_base = (dma_addr_t) info->sram_phys;

	if (dma)
		*dma = 0;
	if (!info->gpool || (dma && !dma_base))
		return NULL;

	vaddr = gen_pool_alloc(info->gpool, len);
	if (!vaddr)
		return NULL;

	if (dma)
		*dma = dma_base + (vaddr -
				(unsigned long)info->sram_virt);
	return (void *)vaddr;
}
EXPORT_SYMBOL(sram_alloc);

void sram_free(char *pool_name, void *addr, size_t len)
{
	struct sram_bank_info *info;

	info = sram_get_avail(pool_name);
	if (info == NULL) {
		pr_err("failed to free sram\n");
		return;
	}

	gen_pool_free(info->gpool, (unsigned long)addr, len);
}
EXPORT_SYMBOL(sram_free);

static int __devinit sram_probe(struct platform_device *pdev)
{
	struct sram_platdata *pdata = pdev->dev.platform_data;
	struct sram_bank_info *info;
	struct resource *res;
	int ret = 0;

	pr_info("SRAM: enter\n");
	if (!pdata || !pdata->pool_name)
		return -ENODEV;

	pr_info("SRAM: first check\n");
	info = kzalloc(sizeof(*info), GFP_KERNEL);
	if (!info)
		return -ENOMEM;

	pr_info("SRAM: next check\n");
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (res == NULL) {
		dev_err(&pdev->dev, "no memory resource defined\n");
		ret = -ENODEV;
		goto out;
	}

	if (!resource_size(res))
		return 0;

	pr_info("SRAM: created resource\n");
	info->sram_phys   = (phys_addr_t)res->start;
	info->sram_size   = resource_size(res);
	/*info->sram_virt   = __arm_ioremap(info->sram_phys, info->sram_size,
					  MT_MEMORY_NONCACHED);
	*/
	info->sram_virt   = ioremap(info->sram_phys, info->sram_size);
	if (!info->sram_virt) {
		dev_err(&pdev->dev, "create pool failed failed to remap memory\n");
		ret = -ENOMEM;
		goto create_pool_err;
	}
	info->pool_name	  = kstrdup(pdata->pool_name, GFP_KERNEL);
	info->granularity = pdata->granularity;
	pr_info("SRAM: created basic info\n");

	info->gpool = gen_pool_create(ilog2(info->granularity), -1);
	if (!info->gpool) {
		dev_err(&pdev->dev, "create pool failed\n");
		ret = -ENOMEM;
		goto create_pool_err;
	}
	pr_info("SRAM: created gpool\n");

	ret = gen_pool_add_virt(info->gpool, (unsigned long)info->sram_virt,
				info->sram_phys, info->sram_size, -1);
	if (ret < 0) {
		dev_err(&pdev->dev, "add new chunk failed\n");
		ret = -ENOMEM;
		goto add_chunk_err;
	}
	pr_info("SRAM: added virt\n");

	mutex_lock(&sram_lock);
	list_add(&info->node, &sram_bank_list);
	mutex_unlock(&sram_lock);

	platform_set_drvdata(pdev, info);

	pr_info("SRAM: we are good\n");
	dev_info(&pdev->dev, "initialized\n");
	return 0;

add_chunk_err:
	gen_pool_destroy(info->gpool);
create_pool_err:
	iounmap(info->sram_virt);
	kfree(info->pool_name);
out:
	kfree(info);
	return ret;
}

static int __devexit sram_remove(struct platform_device *pdev)
{
	struct sram_bank_info *info;

	info = platform_get_drvdata(pdev);
	if (info == NULL)
		return -ENODEV;

	mutex_lock(&sram_lock);
	list_del(&info->node);
	mutex_unlock(&sram_lock);

	gen_pool_destroy(info->gpool);
	iounmap(info->sram_virt);
	kfree(info->pool_name);
	kfree(info);
	return 0;
}

static const struct platform_device_id sram_id_table[] = {
	{ "asram", MMP_ASRAM },
	{ "isram", MMP_ISRAM },
	{ "vsram", MMP_VSRAM },
	{ }
};

static struct platform_driver sram_driver = {
	.probe		= sram_probe,
	.remove		= sram_remove,
	.driver		= {
		.name	= "mmp-sram",
	},
	.id_table	= sram_id_table,
};

static int __init sram_init(void)
{
	return platform_driver_register(&sram_driver);
}

static void __exit sram_exit(void)
{
	platform_driver_unregister(&sram_driver);
}

module_init(sram_init);
module_exit(sram_exit);
MODULE_LICENSE("GPL");
