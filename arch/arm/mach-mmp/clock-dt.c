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
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/bootmem.h>

/*
 * This file implements the Linux clock API for Marvell PXA-derived silicon,
 * using the device tree to populate the list of clock providers.
 * In PXA silicon, clocks are controlled via the main power management unit
 * clock controller (APMU) and another clock controller in the ARM
 * Peripheral Bus unit (APBC).  There is a separate register for each
 * individual clock, with various enable and reset bits, and often with
 * bits to select one of several sources for the clock.
 *
 * The device tree must have nodes for the APMU (compatible=mrvl,pxa-apmu)
 * and the APBC (compatible=mrvl,pxa-apbc).  Each of those nodes must have
 * a standard "reg" property to declare the base address of the register
 * block and a "clock-enable-registers" property to define the individual
 * clock enable registers within that block.
 *
 * This file's init function searches for those nodes and uses them to
 * add clock providers for each entry in the clock-enable-registers
 * property.  "clock-enable-registers" is a cell array of 4-tuples
 * (offset, clr_mask, value, rate), one tuple for each clock output:
 *   offset   - The offset of the enable register within the device's space
 *   clr_mask - The register bits to clear when enabling or disabling
 *   value    - The register bits to set when enabling or clear when disabling
 *   rate     - The clock rate in Hz.
 * The index within the array corresponds to the clock specifier in the
 * clock consumer's "clocks" property - see
 * Documentation/devicetree/bindings/clock/clock-bindings.txt
 */

struct clk {
	void __iomem	*clk_rst;	/* clock reset control register */
	uint32_t	enable_val;	/* value for clock enable */
	uint32_t	mask_val;	/* mask value for clock enable */
	unsigned long	rate;
	int		enabled;
};

static DEFINE_SPINLOCK(clocks_lock);

int clk_enable(struct clk *clk)
{
	unsigned long flags;
	uint32_t clk_rst;

	spin_lock_irqsave(&clocks_lock, flags);
	if (clk->enabled++ == 0) {
		clk_rst  =  __raw_readl(clk->clk_rst);
		clk_rst &= ~clk->mask_val;
		clk_rst |= clk->enable_val;
		__raw_writel(clk_rst, clk->clk_rst);
	}
	spin_unlock_irqrestore(&clocks_lock, flags);
	return 0;
}
EXPORT_SYMBOL(clk_enable);

void clk_disable(struct clk *clk)
{
	unsigned long flags;
	uint32_t clk_rst;

	WARN_ON(clk->enabled == 0);

	spin_lock_irqsave(&clocks_lock, flags);
	if (--clk->enabled == 0) {
		clk_rst  =  __raw_readl(clk->clk_rst);
		clk_rst &= ~clk->mask_val;
		clk_rst &= ~clk->enable_val;
		__raw_writel(clk_rst, clk->clk_rst);
	}
	spin_unlock_irqrestore(&clocks_lock, flags);
}
EXPORT_SYMBOL(clk_disable);

unsigned long clk_get_rate(struct clk *clk)
{
	return clk->rate;
}
EXPORT_SYMBOL(clk_get_rate);

int clk_set_rate(struct clk *clk, unsigned long rate)
{
	return -EINVAL;
}
EXPORT_SYMBOL(clk_set_rate);

/*
 * Each dynamically-allocated instance of clk_array contains an
 * array of clk structures specifying the set of clock enable registers
 * within a clock controllers.  The MMP2, for example, has 2 clock
 * controllers - APMU and APBC - each of which will have a clk_array.
 * The array index is the second cell of the clock consumer's
 * clock specifier <phandle, index>.  Phandle is used to locate the
 * clk_array instance, while index selects a "struct clk" therein.
 */
struct clk_array {
	int		num_clocks;
	struct clk	clks[];
};

static struct clk *pxa_of_clk_get(struct of_phandle_args *clkspec,
				     void *data)
{
	struct clk_array *clk_array = data;
	int clock_num = clkspec->args[0];

	if (clock_num >= clk_array->num_clocks) {
		pr_err("%s: clock_num %d too large for num_clocks %d\n", __func__, clock_num, clk_array->num_clocks);
		return NULL;
	}

	return &(clk_array->clks[clock_num]);
}

static __init void pxa_of_clk_setup(struct device_node *node)
{
        const __be32 *enable_regs;
	struct clk *clk;
	int rc;
	int len;
	int num_clocks;
	int clock_num;
	struct resource res;
	void __iomem *baseaddr;
	struct clk_array *clk_array;

	if (of_address_to_resource(node, 0, &res) != 0) {
		pr_err("%s: problem with reg property\n", __func__);
		return;
	}
	baseaddr = (void __iomem *)res.start;

	enable_regs = of_get_property(node, "clock-enable-registers", &len);
	if (!enable_regs || (len % (4 * sizeof(__be32)) != 0)) {
		pr_err("%s: problem with clock-enable-registers property\n", __func__);
		return;
	}
	num_clocks = len / (4 * sizeof(__be32));

	clk_array = alloc_bootmem(sizeof(struct clk_array) + num_clocks * sizeof(struct clk));
	if (!clk_array) {
		pr_err("%s: could not allocate clk_array\n", __func__);
		return;
	}

	clk_array->num_clocks = num_clocks;
	for (clock_num = 0; clock_num < num_clocks; clock_num++) {
		clk = &(clk_array->clks[clock_num]);
		clk->clk_rst = baseaddr + be32_to_cpup(enable_regs++);
		clk->mask_val = be32_to_cpup(enable_regs++);
		clk->enable_val = be32_to_cpup(enable_regs++);
		clk->rate = be32_to_cpup(enable_regs++);
	}

	rc = of_clk_add_provider(node, pxa_of_clk_get, clk_array);
	if (rc) {
		pr_err("%s: of_clk_add_provider failed\n", __func__);
		return;
	}
	return;
}

static const __initconst struct of_device_id clk_match[] = {
	{ .compatible = "mrvl,pxa-apmu", .data = pxa_of_clk_setup, }, 
	{ .compatible = "mrvl,pxa-apbc", .data = pxa_of_clk_setup, },
	{}
};

void __init pxa_clocks_init(void)
{
	of_clk_init(clk_match);
}
EXPORT_SYMBOL(pxa_clocks_init);
