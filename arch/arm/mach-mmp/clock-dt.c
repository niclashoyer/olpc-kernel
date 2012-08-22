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
#include <linux/clk-provider.h>

/*
 * This file implements the Linux clock API, via the COMMON_CLK framework,
 * for Marvell PXA-derived silicon, using the device tree to populate the
 * list of clock providers.
 *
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

struct clk_mmp {
	struct clk_hw	hw;
	void __iomem	*clk_rst;	/* clock reset control register */
	uint32_t	enable_val;	/* value for clock enable */
	uint32_t	mask_val;	/* mask value for clock enable */
	unsigned long	rate;
	int		enabled;
};

#define to_clk_mmp(_hw)  container_of(_hw, struct clk_mmp, hw)

static DEFINE_SPINLOCK(clocks_lock);

int clk_mmp_enable(struct clk_hw *hw)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);
	unsigned long flags;
	uint32_t clk_rst;

	spin_lock_irqsave(&clocks_lock, flags);
	if (clk_mmp->enabled++ == 0) {
		clk_rst  =  __raw_readl(clk_mmp->clk_rst);
		clk_rst &= ~clk_mmp->mask_val;
		clk_rst |= clk_mmp->enable_val;
		__raw_writel(clk_rst, clk_mmp->clk_rst);
	}
	spin_unlock_irqrestore(&clocks_lock, flags);
	return 0;
}

void clk_mmp_disable(struct clk_hw *hw)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);
	unsigned long flags;
	uint32_t clk_rst;

	WARN_ON(clk_mmp->enabled == 0);

	spin_lock_irqsave(&clocks_lock, flags);
	if (--clk_mmp->enabled == 0) {
		clk_rst  =  __raw_readl(clk_mmp->clk_rst);
		clk_rst &= ~clk_mmp->mask_val;
		clk_rst &= ~clk_mmp->enable_val;
		__raw_writel(clk_rst, clk_mmp->clk_rst);
	}
	spin_unlock_irqrestore(&clocks_lock, flags);
}

int clk_mmp_is_enabled(struct clk_hw *hw)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);

	return !!clk_mmp->enabled;
}

unsigned long clk_mmp_recalc_rate(struct clk_hw *hw, unsigned long parent_rate)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);

	return clk_mmp->rate;
}
const struct clk_ops clk_mmp_ops = {
	.enable = clk_mmp_enable,
	.disable = clk_mmp_disable,
	.is_enabled = clk_mmp_is_enabled,
	.recalc_rate = clk_mmp_recalc_rate,
};


/*
 * Each dynamically-allocated instance of clk_array contains an
 * array of clk_mmp structures specifying the set of clock enable registers
 * within a clock controllers.  The MMP2, for example, has 2 clock
 * controllers - APMU and APBC - each of which will have a clk_array.
 * The array index is the second cell of the clock consumer's
 * clock specifier <phandle, index>.  Phandle is used to locate the
 * clk_array instance, while index selects a "struct clk" therein.
 */
struct clk_array {
	int		num_clocks;
	struct clk_mmp	clks[];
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

	return (clk_array->clks[clock_num]).hw.clk;
}

static __init void pxa_of_clk_setup(struct device_node *node)
{
        const __be32 *enable_regs;
	struct clk *clk;
	struct clk_mmp *clk_mmp;
	int rc;
	int len;
	int num_clocks;
	int clock_num;
	struct resource res;
	void __iomem *baseaddr;
	struct clk_array *clk_array;
	struct clk_init_data init;
	const char *clockname;

	if (of_address_to_resource(node, 0, &res) != 0) {
		pr_err("%s: problem with reg property\n", __func__);
		return;
	}

	baseaddr = ioremap(res.start, resource_size(&res));

	enable_regs = of_get_property(node, "clock-enable-registers", &len);
	if (!enable_regs || (len % (4 * sizeof(__be32)) != 0)) {
		pr_err("%s: problem with clock-enable-registers property\n", __func__);
		return;
	}
	num_clocks = len / (4 * sizeof(__be32));

	clk_array = kzalloc(sizeof(struct clk_array) + num_clocks * sizeof(struct clk_mmp), GFP_KERNEL);
	if (!clk_array) {
		pr_err("%s: kzalloc() failed\n", __func__);
		return;
	}
	clockname = of_get_property(node, "clock-output-names", NULL);
	init.ops = &clk_mmp_ops;
	init.flags = CLK_IS_ROOT;
	init.parent_names = NULL;
	init.num_parents = 0;
				  
	clk_array->num_clocks = num_clocks;
	for (clock_num = 0; clock_num < num_clocks; clock_num++) {
		clk_mmp = &(clk_array->clks[clock_num]);
		init.name = clockname;
		clockname += strlen(clockname) + 1;
		clk_mmp->hw.init = &init;
		clk_mmp->clk_rst = baseaddr + be32_to_cpup(enable_regs++);
		clk_mmp->mask_val = be32_to_cpup(enable_regs++);
		clk_mmp->enable_val = be32_to_cpup(enable_regs++);
		clk_mmp->rate = be32_to_cpup(enable_regs++);
		clk = clk_register(NULL, &clk_mmp->hw);
		if (IS_ERR(clk)) {
			pr_err("%s: clk_register() failed\n", __func__);
			return;
		}
		clk_prepare(clk);
	}

	rc = of_clk_add_provider(node, pxa_of_clk_get, clk_array);
	if (rc) {
		pr_err("%s: of_clk_add_provider() failed\n", __func__);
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
