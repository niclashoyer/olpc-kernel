/*
 * Copyright 2012 One Laptop Per Child
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/clk.h>
#include <linux/clkdev.h>
#include <linux/io.h>
#include <linux/clk-of.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/slab.h>
#include <mach/mfp.h>

/*
 * This file initializes the PXA MFP (MultiFunction Pin) driver
 * from the device tree.  The DT must contain a node with
 * compatible=mrvl,pxa-mfpr.  Its "reg" property is used to
 * determine the MFP device base address.  Its "mrvl,pin-map"
 * property describes the association between GPIO numbers
 * and offsets in the MFP register block.  That pin map contains
 * an array of "struct mfp_addr_map", except that the DT
 * property value is in the canonical OF endianness and must
 * be converted to native CPU endianness.
 */

static const struct of_device_id mfpr_ids[] __initconst = {
	{ .compatible = "mrvl,pxa-mfpr", .data = NULL },
	{}
};

void __init pxa_dt_mfp_init(void)
{
	struct device_node *node;
	void __iomem *baseaddr = NULL;
	int pinmap_len;
	const __be32 *of_pinmap;
	struct mfp_addr_map *map, *pm;

	/* Find the MFPR device node */
	node = of_find_matching_node(NULL, mfpr_ids);
	if (!node) {
		pr_err("Failed to find MFPR device node\n");
		goto err;
	}

	/* Get the virtual address of the MFPR device */
	baseaddr = of_iomap(node, 0);
	if (!baseaddr) {
		pr_err("%s: problem with reg property\n", __func__);
		goto err;
	}

	/* Get the pinmap property */
	of_pinmap = of_get_property(node, "mrvl,pin-map", &pinmap_len);
	if (!of_pinmap) {
		pr_err("%s: Missing mrvl,pin-map property\n", __func__);
		goto err;
	}

	if (!pinmap_len || (pinmap_len % (3 * sizeof(__be32))) != 0) {
		pr_err("%s: Bad length %d for mrvl,pin-map property\n", __func__, pinmap_len);
		goto err;
	}

	/* Convert the pinmap data to native endianness in a temporary buffer */
	map = kzalloc(pinmap_len, GFP_KERNEL);
	if (!map) {
		pr_err("%s: Can't allocate map\n", __func__);
		goto err;
	}
	
	pm = map;
	while (pinmap_len > 0) {
		pm->start = be32_to_cpup(of_pinmap++);
		pm->end = be32_to_cpup(of_pinmap++);
		pm->offset = be32_to_cpup(of_pinmap++);
		pinmap_len -= 3 * sizeof(__be32);
		pm++;
	}
	

	/* Initialize the MFP driver from the device tree info */
	mfp_init_base(baseaddr);
	mfp_init_addr(map);

	kfree(map);

	return;
err:
	if (baseaddr)
		iounmap(baseaddr);
	if (map)
		kfree(map);
	return;
}
postcore_initcall(pxa_dt_mfp_init);
