/*
 *  linux/arch/arm/mach-mmp/irq.c
 *
 *  Generic IRQ handling, GPIO IRQ demultiplexing, etc.
 *  Copyright (C) 2008 - 2012 Marvell Technology Group Ltd.
 *
 *  Author:	Bin Yang <bin.yang@marvell.com>
 *              Haojian Zhuang <haojian.zhuang@gmail.com>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as
 *  published by the Free Software Foundation.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>

#include <mach/irqs.h>
#include <mach/pm-mmp3.h>
#include <asm/mach/irq.h>
#include <asm/irq.h>
#include <asm/exception.h>
#include <mach/regs-icu.h>
#include <plat/mfp.h>
#ifdef CONFIG_CPU_MMP2
#include <mach/pm-mmp2.h>
#endif
#ifdef CONFIG_CPU_PXA910
#include <mach/pm-pxa910.h>
#endif

#include <asm/hardware/gic.h>

#include "common.h"

#define MAX_ICU_NR		16

struct icu_chip_data {
	int			nr_irqs;
	unsigned int		virq_base;
	unsigned int		cascade_irq;
	void __iomem		*reg_status;
	void __iomem		*reg_mask;
	unsigned int		conf_enable;
	unsigned int		conf_disable;
	unsigned int		conf_mask;
	unsigned int		conf2_mask;
	unsigned int		clr_mfp_irq_base;
	unsigned int		clr_mfp_hwirq;
	struct irq_domain	*domain;
};

struct mmp_intc_conf {
	unsigned int	conf_enable;
	unsigned int	conf_disable;
	unsigned int	conf_mask;
	unsigned int	conf2_mask;
};

void __iomem *mmp_icu_base;
void __iomem *mmp_icu2_base;
static struct icu_chip_data icu_data[MAX_ICU_NR];
static int max_icu_nr;

extern void mmp2_clear_pmic_int(void);

static void icu_mask_ack_irq(struct irq_data *d)
{
	struct irq_domain *domain = d->domain;
	struct icu_chip_data *data = (struct icu_chip_data *)domain->host_data;
	int hwirq;
	u32 r;

	hwirq = d->irq - data->virq_base;
	if (data == &icu_data[0]) {
		r = readl_relaxed(mmp_icu_base + (hwirq << 2));
		r &= ~data->conf_mask;
		r |= data->conf_disable;
		writel_relaxed(r, mmp_icu_base + (hwirq << 2));
	} else {
#ifdef CONFIG_CPU_MMP2
		if ((data->virq_base == data->clr_mfp_irq_base)
			&& (hwirq == data->clr_mfp_hwirq))
			mmp2_clear_pmic_int();
#endif
		r = readl_relaxed(data->reg_mask) | (1 << hwirq);
		writel_relaxed(r, data->reg_mask);
	}
}

static void __icu_mask_irq(int hwirq, struct icu_chip_data *data)
{
	u32 r;

	if (data == &icu_data[0]) {
		//pr_info("\n%s at %d and mask %#x and disable %#x\n", __FUNCTION__, __LINE__, data->conf_mask, data->conf_disable);
		/* Base IRQs */
		r = readl_relaxed(mmp_icu_base + (hwirq << 2));
		r &= ~data->conf_mask;
		r |= data->conf_disable;
		//pr_info("\n%s at %d and r is %#x and address %#x hwirq %d\n", __FUNCTION__, __LINE__, r, mmp_icu_base + (hwirq << 2), hwirq);
		writel_relaxed(r, mmp_icu_base + (hwirq << 2));

		if (data->conf2_mask) {
			/*
			 * ICU1 (above) only controls PJ4 MP1; if using SMP,
			 * we need to also mask the MP2 and MM cores via ICU2.
			 */
			//pr_info("\n%s at %d and r is %#x and address %#x hwirq %d and conf2 mask %#x\n", __FUNCTION__, __LINE__, r, mmp_icu2_base + (hwirq << 2), hwirq, data->conf2_mask);
			r = readl_relaxed(mmp_icu2_base + (hwirq << 2));
			r &= ~data->conf2_mask;
			writel_relaxed(r, mmp_icu2_base + (hwirq << 2));
		}
	} else {
		//pr_info("\n%s at %d and data->reg_mask %#x and hwirq %d\n", __FUNCTION__, __LINE__, data->reg_mask, hwirq);
		/* Mux IRQs */
		r = readl_relaxed(data->reg_mask) | (1 << hwirq);
		writel_relaxed(r, data->reg_mask);
	}
}

static void icu_mask_irq(struct irq_data *d)
{
	struct irq_domain *domain = d->domain;
	struct icu_chip_data *data = (struct icu_chip_data *)domain->host_data;
	int hwirq = d->irq - data->virq_base;
	//pr_info("\n%s at %d------------------ IRQ %d and VIRQ %d\n", __FUNCTION__, __LINE__, d->irq, data->virq_base);
	__icu_mask_irq(hwirq, data);
}

static void __icu_unmask_irq(int hwirq, struct icu_chip_data *data)
{
	u32 r;

	if (data == &icu_data[0]) {
		//pr_info("\n%s at %d\n", __FUNCTION__, __LINE__);
		/* Base IRQs */
		r = readl_relaxed(mmp_icu_base + (hwirq << 2));
		r &= ~data->conf_mask;
		r |= data->conf_enable;
		writel_relaxed(r, mmp_icu_base + (hwirq << 2));
	} else {
		//pr_info("\n%s at %d and data->reg_mask %#x and hwirq %d\n", __FUNCTION__, __LINE__, data->reg_mask, hwirq);
		/* Muxed IRQs */
		r = readl_relaxed(data->reg_mask) & ~(1 << hwirq);
		writel_relaxed(r, data->reg_mask);
	}
}

static void icu_unmask_irq(struct irq_data *d)
{
	struct irq_domain *domain = d->domain;
	struct icu_chip_data *data = (struct icu_chip_data *)domain->host_data;
	int hwirq = d->irq - data->virq_base;

	//pr_info("\n%s at %d IRQ %d and VIRQ %d\n", __FUNCTION__, __LINE__, d->irq, data->virq_base);
	__icu_unmask_irq(hwirq, data);
}

static struct irq_chip icu_irq_chip = {
	.name		= "ICU",
	.irq_mask	= icu_mask_irq,
	.irq_mask_ack	= icu_mask_ack_irq,
	.irq_unmask	= icu_unmask_irq,
};

static void icu_mux_irq_demux(unsigned int irq, struct irq_desc *desc)
{
	struct irq_chip *chip = irq_get_chip(irq);
	struct irq_domain *domain;
	struct icu_chip_data *data;
	int i;
	unsigned long mask, status, n;

//pr_info("%s: enter\n", __func__);
	chained_irq_enter(chip, desc);

	for (i = 1; i < max_icu_nr; i++) {
		if (irq == icu_data[i].cascade_irq) {
			domain = icu_data[i].domain;
			data = (struct icu_chip_data *)domain->host_data;
			break;
		}
	}
//pr_info("%s: cascade irq %d == icu_data[%d]\n", __func__, irq, i);
	if (i >= max_icu_nr) {
		pr_err("Spurious irq %d in MMP INTC\n", irq);
		goto out;
	}
	mask = readl_relaxed(data->reg_mask);
	while (1) {
		status = readl_relaxed(data->reg_status) & ~mask;
		if (status == 0)
			break;
		n = find_first_bit(&status, BITS_PER_LONG);
		while (n < BITS_PER_LONG) {
//pr_info("%s: found bit %d set; virq %d\n", __func__, n, icu_data[i].virq_base + n);
			generic_handle_irq(icu_data[i].virq_base + n);
			n = find_next_bit(&status, BITS_PER_LONG, n + 1);
		}
	}
out:
	chained_irq_exit(chip, desc);
}

static int mmp_irq_domain_map(struct irq_domain *d, unsigned int irq,
			      irq_hw_number_t hw)
{
	irq_set_chip_and_handler(irq, &icu_irq_chip, handle_level_irq);
	set_irq_flags(irq, IRQF_VALID);
	return 0;
}

static int gic_irq_domain_map(struct irq_domain *d, unsigned int irq,
		irq_hw_number_t hw)
{
//pr_err("%s: ICU irq=%d\n", __func__, irq);
	irq_set_chip_and_handler(irq, &icu_irq_chip, handle_level_irq);
	set_irq_flags(irq, IRQF_VALID | IRQF_PROBE);
	return 0;
}

static int mmp_irq_domain_xlate(struct irq_domain *d, struct device_node *node,
				const u32 *intspec, unsigned int intsize,
				unsigned long *out_hwirq,
				unsigned int *out_type)
{
	*out_hwirq = intspec[0];
	return 0;
}

const struct irq_domain_ops mmp_irq_domain_ops = {
	.map		= mmp_irq_domain_map,
	.xlate		= mmp_irq_domain_xlate,
};

static struct mmp_intc_conf mmp_conf = {
	.conf_enable	= 0x51,
	.conf_disable	= 0x0,
	.conf_mask	= 0x7f,
};

static struct mmp_intc_conf mmp2_conf = {
	.conf_enable	= 0x20,
	.conf_disable	= 0x0,
	.conf_mask	= 0x60,
};

static struct mmp_intc_conf mmp3_conf = {
	.conf_enable	= 0x20,
	.conf_disable	= 0x0,
	.conf_mask	= 0x60,
	.conf2_mask	= 0xf0,
};

/* MMP (ARMv5) */
void __init icu_init_irq(void)
{
	int irq;

	max_icu_nr = 1;
	mmp_icu_base = ioremap(0xd4282000, 0x1000);
	icu_data[0].conf_enable = mmp_conf.conf_enable;
	icu_data[0].conf_disable = mmp_conf.conf_disable;
	icu_data[0].conf_mask = mmp_conf.conf_mask;
	icu_data[0].nr_irqs = 64;
	icu_data[0].virq_base = 0;
	icu_data[0].domain = irq_domain_add_legacy(NULL, 64, 0, 0,
						   &irq_domain_simple_ops,
						   &icu_data[0]);
	for (irq = 0; irq < 64; irq++) {
		icu_mask_irq(irq_get_irq_data(irq));
		irq_set_chip_and_handler(irq, &icu_irq_chip, handle_level_irq);
		set_irq_flags(irq, IRQF_VALID);
	}
	irq_set_default_host(icu_data[0].domain);
#ifdef CONFIG_CPU_PXA910
	icu_irq_chip.irq_set_wake = pxa910_set_wake;
#endif
}

/* MMP2 (ARMv7) */
#ifndef CONFIG_OF
void __init mmp2_init_icu(void)
{
	int irq;

	max_icu_nr = 32;
	mmp_icu_base = ioremap(0xd4282000, 0x1000);
	icu_data[0].conf_enable = mmp2_conf.conf_enable;
	icu_data[0].conf_disable = mmp2_conf.conf_disable;
	icu_data[0].conf_mask = mmp2_conf.conf_mask;
	icu_data[0].nr_irqs = 64;
	icu_data[0].virq_base = 0;
	icu_data[0].domain = irq_domain_add_legacy(NULL, 64, 0, 0,
						   &irq_domain_simple_ops,
						   &icu_data[0]);
	icu_data[1].reg_status = mmp_icu_base + 0x150;
	icu_data[1].reg_mask = mmp_icu_base + 0x168;
	icu_data[1].clr_mfp_irq_base = IRQ_MMP2_PMIC_BASE;
	icu_data[1].clr_mfp_hwirq = IRQ_MMP2_PMIC - IRQ_MMP2_PMIC_BASE;
	icu_data[1].nr_irqs = 2;
	icu_data[1].cascade_irq = 4;
	icu_data[1].virq_base = IRQ_MMP2_PMIC_BASE;
	icu_data[1].domain = irq_domain_add_legacy(NULL, icu_data[1].nr_irqs,
						   icu_data[1].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[1]);
	icu_data[2].reg_status = mmp_icu_base + 0x154;
	icu_data[2].reg_mask = mmp_icu_base + 0x16c;
	icu_data[2].nr_irqs = 2;
	icu_data[2].cascade_irq = 5;
	icu_data[2].virq_base = IRQ_MMP2_RTC_BASE;
	icu_data[2].domain = irq_domain_add_legacy(NULL, icu_data[2].nr_irqs,
						   icu_data[2].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[2]);
	icu_data[3].reg_status = mmp_icu_base + 0x180;
	icu_data[3].reg_mask = mmp_icu_base + 0x17c;
	icu_data[3].nr_irqs = 3;
	icu_data[3].cascade_irq = 9;
	icu_data[3].virq_base = IRQ_MMP2_KEYPAD_BASE;
	icu_data[3].domain = irq_domain_add_legacy(NULL, icu_data[3].nr_irqs,
						   icu_data[3].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[3]);
	icu_data[4].reg_status = mmp_icu_base + 0x158;
	icu_data[4].reg_mask = mmp_icu_base + 0x170;
	icu_data[4].nr_irqs = 5;
	icu_data[4].cascade_irq = 17;
	icu_data[4].virq_base = IRQ_MMP2_TWSI_BASE;
	icu_data[4].domain = irq_domain_add_legacy(NULL, icu_data[4].nr_irqs,
						   icu_data[4].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[4]);
	icu_data[5].reg_status = mmp_icu_base + 0x15c;
	icu_data[5].reg_mask = mmp_icu_base + 0x174;
	icu_data[5].nr_irqs = 15;
	icu_data[5].cascade_irq = 35;
	icu_data[5].virq_base = IRQ_MMP2_MISC_BASE;
	icu_data[5].domain = irq_domain_add_legacy(NULL, icu_data[5].nr_irqs,
						   icu_data[5].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[5]);
	icu_data[6].reg_status = mmp_icu_base + 0x160;
	icu_data[6].reg_mask = mmp_icu_base + 0x178;
	icu_data[6].nr_irqs = 2;
	icu_data[6].cascade_irq = 51;
	icu_data[6].virq_base = IRQ_MMP2_MIPI_HSI1_BASE;
	icu_data[6].domain = irq_domain_add_legacy(NULL, icu_data[6].nr_irqs,
						   icu_data[6].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[6]);
	icu_data[7].reg_status = mmp_icu_base + 0x188;
	icu_data[7].reg_mask = mmp_icu_base + 0x184;
	icu_data[7].nr_irqs = 2;
	icu_data[7].cascade_irq = 55;
	icu_data[7].virq_base = IRQ_MMP2_MIPI_HSI0_BASE;
	icu_data[7].domain = irq_domain_add_legacy(NULL, icu_data[7].nr_irqs,
						   icu_data[7].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[7]);
	icu_data[8].reg_status = mmp_icu_base + 0x128;
	icu_data[8].reg_mask = mmp_icu_base + 0x11C;
	icu_data[8].nr_irqs = 32;
	icu_data[8].cascade_irq = IRQ_MMP2_DMA_RIQ;
	icu_data[8].virq_base = IRQ_DMA_START;
	icu_data[8].domain = irq_domain_add_legacy(NULL, icu_data[8].nr_irqs,
						   icu_data[8].virq_base, 0,
						   &irq_domain_simple_ops,
						   &icu_data[8]);
	printk("IRQ_MMP2_MUX_END=%d\n", IRQ_MMP2_MUX_END);
	for (irq = 0; irq < IRQ_MMP2_MUX_END; irq++) {
		icu_mask_irq(irq_get_irq_data(irq));
		switch (irq) {
		case IRQ_MMP2_PMIC_MUX:
		case IRQ_MMP2_RTC_MUX:
		case IRQ_MMP2_KEYPAD_MUX:
		case IRQ_MMP2_TWSI_MUX:
		case IRQ_MMP2_MISC_MUX:
		case IRQ_MMP2_MIPI_HSI1_MUX:
		case IRQ_MMP2_MIPI_HSI0_MUX:
		case IRQ_MMP2_DMA_RIQ:
			irq_set_chip(irq, &icu_irq_chip);
			irq_set_chained_handler(irq, icu_mux_irq_demux);
			break;
		default:
			irq_set_chip_and_handler(irq, &icu_irq_chip,
						 handle_level_irq);
			break;
		}
		set_irq_flags(irq, IRQF_VALID);
	}
	irq_set_default_host(icu_data[0].domain);
#ifdef CONFIG_CPU_MMP2
	icu_irq_chip.irq_set_wake = mmp2_set_wake;
#endif
}
#endif

#ifdef CONFIG_OF

#ifdef CONFIG_ARM_GIC
static const struct irq_domain_ops gic_irq_domain_ops = {
	.map		= gic_irq_domain_map,
	.xlate		= mmp_irq_domain_xlate,
};

static const struct of_device_id mmp_gic_match[] __initconst = {
	{ .compatible = "arm,arm11mp-gic", },
	{}
};

static const struct of_device_id mmp_gic_mux_match[] __initconst = {
	{ .compatible = "mrvl,mmp3-mux-intc", },
	{}
};
extern void printascii(char *);

static void pmic_irq_ack(struct irq_data *d)
{
	unsigned long data;
	if (d->irq == IRQ_MMP2_PMIC) {
		data = mfp_read(MFP_PIN_PMIC_INT);
		mfp_write(MFP_PIN_PMIC_INT, data | MFPR_EDGE_CLEAR);
		mfp_write(MFP_PIN_PMIC_INT, data & (~MFPR_EDGE_CLEAR));
	}
}

static void pmic_set_ack(int mux_irq)
{
	struct irq_chip *chip;

	chip = irq_get_chip(mux_irq);
	chip->irq_ack = pmic_irq_ack;
}

static int __init mmp_dt_gic_init(void)
{
	struct device_node *node;
	int err, val;

	node = of_find_matching_node(NULL, mmp_gic_match);
	if (!node)
		return -ENODEV;

	err = gic_of_init(node, NULL);
	if (err)
		return err;
#ifdef CONFIG_MULTI_IRQ_HANDLER
	handle_arch_irq = gic_handle_irq;
#endif
	/*
	 * Disable the global IRQs of ICU for MP1, MP2, MM.  Ignore
	 * IRQ0, as it goes to the SP.
	 */

	/* PJ4-MP1 */
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ1_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ2_MSK);
	/* PJ4-MP2 */
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ3_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ4_MSK);
	/* PJ4-MM */
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ5_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ6_MSK);

   /*
	* It is required to unmask ICU1_INT_35_MASK_NPMUIRQ_[0-2], 24-2
	* bit to enable IRQ_MMP3_PMU_CPU[0-2] (via sysint[86-88])
	*/
   val = __raw_readl(MMP2_ICU_INT35_MASK);
   val &= ~((1<<24) | (1<<23) | (1<<22));
   __raw_writel(val, MMP2_ICU_INT35_MASK);

	gic_arch_extn.irq_set_wake = mmp2_set_wake;

	/*
	 * Note: IRQ_MMP3_PMIC requires the PMIC MFPR register
	 * to be written to clear the interrupt.
	 */
	pmic_set_ack(IRQ_MMP2_PMIC);
	return 0;
}

#else

static const struct irq_domain_ops gic_irq_domain_ops = {};
static int mmp_dt_gic_init(void) { return -ENODEV; }
static const struct of_device_id mmp_gic_mux_match[] __initconst = {
	{}
};

#endif /* CONFIG_ARM_GIC */

static const struct of_device_id intc_ids[] __initconst = {
	{ .compatible = "mrvl,mmp-intc", .data = &mmp_conf },
	{ .compatible = "mrvl,mmp2-intc", .data = &mmp2_conf },
	{ .compatible = "mrvl,mmp3-intc", .data = &mmp3_conf },
	{}
};

static const struct of_device_id mmp_mux_irq_match[] __initconst = {
	{ .compatible = "mrvl,mmp2-mux-intc" },
	{}
};

int __init mmp2_mux_init(struct device_node *parent, bool gic_disabled)
{
	struct device_node *node;
	const struct of_device_id *of_id, *matches;
	const struct irq_domain_ops *d_ops;
	const __be32    *addrp;
	u64		size;
	unsigned int	flags;
	int i, irq_base, ret, irq;
	u32 nr_irqs, mfp_irq;

	if (gic_disabled) {
		d_ops = &mmp_irq_domain_ops;
		matches = mmp_mux_irq_match;
	} else {
		d_ops = &gic_irq_domain_ops;
		matches = mmp_gic_mux_match;
	}

	node = parent;
	max_icu_nr = 1;
	for (i = 1; i < MAX_ICU_NR; i++) {
		node = of_find_matching_node(node, matches);
		if (!node)
			break;
		of_id = of_match_node(matches, node);
		ret = of_property_read_u32(node, "mrvl,intc-nr-irqs",
					   &nr_irqs);
		if (ret) {
			pr_err("Not found mrvl,intc-nr-irqs property\n");
			ret = -EINVAL;
			goto err;
		}
		addrp = of_get_address(node, 0, &size, &flags);
		if (addrp == NULL) {
			pr_err("Not found reg property\n");
			ret = -EINVAL;
			goto err;
		}
		icu_data[i].reg_status = mmp_icu_base + of_read_ulong(addrp, 1);
		addrp = of_get_address(node, 1, &size, &flags);
		if (addrp == NULL) {
			pr_err("Not found reg property\n");
			ret = -EINVAL;
			goto err;
		}
		icu_data[i].reg_mask = mmp_icu_base + of_read_ulong(addrp, 1);
		icu_data[i].cascade_irq = irq_of_parse_and_map(node, 0);
		if (!icu_data[i].cascade_irq) {
			ret = -EINVAL;
			goto err;
		}

		irq_base = irq_alloc_descs(-1, 0, nr_irqs, 0);

		if (irq_base < 0) {
			pr_err("Failed to allocate IRQ numbers for mux intc\n");
			ret = irq_base;
			goto err;
		}
		if (!of_property_read_u32(node, "mrvl,clr-mfp-irq",
					  &mfp_irq)) {
			icu_data[i].clr_mfp_irq_base = irq_base;
			icu_data[i].clr_mfp_hwirq = mfp_irq;
		}
		irq_set_chained_handler(icu_data[i].cascade_irq,
					icu_mux_irq_demux);
		icu_data[i].nr_irqs = nr_irqs;
		icu_data[i].virq_base = irq_base;
		icu_data[i].domain = irq_domain_add_legacy(node, nr_irqs,
							   irq_base, 0, d_ops,
							   &icu_data[i]);
		for (irq = irq_base; irq < irq_base + nr_irqs; irq++)
			icu_mask_irq(irq_get_irq_data(irq));

		/* Manually unmask cascaded irq if we're not using the ICU */
		if (!gic_disabled)
			__icu_unmask_irq(icu_data[i].cascade_irq, &icu_data[0]);
		/* XXX: ^ necessary if the GIC is handling these IRQs? */
	}
	max_icu_nr = i;
	return 0;
err:
	of_node_put(node);
	max_icu_nr = i;
	return ret;
}

void __init mmp_dt_irq_init(void)
{
	struct device_node *node;
	const struct of_device_id *of_id;
	struct mmp_intc_conf *conf;
	int nr_irqs, irq_base, ret, irq, gic_disabled = 0;

	/* Try enabling the GIC first before touching any of the ICU stuff */
	gic_disabled = mmp_dt_gic_init();

	/* Deal with the ICU hardware */
	node = of_find_matching_node(NULL, intc_ids);

	if (!node) {
		pr_err("Failed to find interrupt controller in arch-mmp\n");
		return;
	}

	of_id = of_match_node(intc_ids, node);
	conf = of_id->data;

	ret = of_property_read_u32(node, "mrvl,intc-nr-irqs", &nr_irqs);

	if (ret) {
		pr_err("Not found mrvl,intc-nr-irqs property\n");
		return;
	}

	mmp_icu_base = of_iomap(node, 0);

	if (!mmp_icu_base) {
		pr_err("Failed to get interrupt controller register\n");
		return;
	}

	if (conf == &mmp3_conf) {
		mmp_icu2_base = of_iomap(node, 1);
		if (!mmp_icu2_base) {
			pr_err("Failed to get interrupt controller register #2\n");
			iounmap(mmp_icu_base);
			return;
		}
	}

	if (gic_disabled) {
		irq_base = irq_alloc_descs(-1, 0, nr_irqs - NR_IRQS_LEGACY, 0);
		if (irq_base < 0) {
			pr_err("Failed to allocate IRQ numbers\n");
			goto err;
		} else if (irq_base != NR_IRQS_LEGACY) {
			pr_err("ICU's irqbase should be started from 0\n");
			goto err;
		}
	}

	icu_data[0].conf_enable = conf->conf_enable;
	icu_data[0].conf_disable = conf->conf_disable;
	icu_data[0].conf_mask = conf->conf_mask;
	icu_data[0].conf2_mask = conf->conf2_mask;
	icu_data[0].nr_irqs = nr_irqs;
	icu_data[0].virq_base = 0;
	if (gic_disabled) {
		icu_data[0].domain = irq_domain_add_legacy(node, nr_irqs, 0, 0,
						   &mmp_irq_domain_ops,
						   &icu_data[0]);
		irq_set_default_host(icu_data[0].domain);
		for (irq = 0; irq < nr_irqs; irq++)
			icu_mask_irq(irq_get_irq_data(irq));
	} else {
		for (irq = 0; irq < nr_irqs; irq++)
			__icu_mask_irq(irq, &icu_data[0]);
	}

	mmp2_mux_init(node, gic_disabled);

#ifdef CONFIG_CPU_MMP2
	icu_irq_chip.irq_set_wake = mmp2_set_wake;
#elif defined(CONFIG_CPU_PXA910)
	icu_irq_chip.irq_set_wake = pxa910_set_wake;
#endif
	return;
err:
	if (conf == &mmp3_conf)
		iounmap(mmp_icu2_base);
	iounmap(mmp_icu_base);
}

#define INT_PENDING (1<<6)
#define SEL_INT_NUM_MASK (0x3f)

asmlinkage void __exception_irq_entry icu_handle_irq(struct pt_regs *regs)
{
	unsigned int stat;

#if 0
        .macro  get_irqnr_preamble, base, tmp

	// unused; this checks CPUID to determine if we're running MMP1 or
	// MMP2.  If MMP2, poke at PJ4's IRQ_SEL.  TODO: PJ1 support
        mrc     p15, 0, \tmp, c0, c0, 0         @ CPUID
        and     \tmp, \tmp, #0xff00
        cmp     \tmp, #0x5800

	// load D428.2000 + 0x104 into base (ICU_IRQ1_SEL_INT_NUM)
	ldr     \base, =mmp_icu_base
	ldr     \base, [\base, #0]
	addne   \base, \base, #0x10c            @ PJ1 AP INT SEL register
	addeq   \base, \base, #0x104            @ PJ4 IRQ SEL register

	.macro  get_irqnr_and_base, irqnr, irqstat, base, tmp

	// tmp = readl(base)
	ldr     \tmp, [\base, #0]
#endif
	stat = __raw_readl(mmp_icu_base + 0x104); /* ICU_IRQ1_SEL_INT_NUM */

#if 0
	// irqnr = tmp & SEL_INT_NUM_MASK
	and     \irqnr, \tmp, #0x3f
	// if (tmp & INT_PENDING)
	tst     \tmp, #(1 << 6)
#endif
	if (stat & INT_PENDING) {
		stat &= SEL_INT_NUM_MASK;
		handle_IRQ(stat, regs);
	}
}
#endif
