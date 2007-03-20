/* 
 * AMD Geode southbridge support code
 * Copyright (C) 2006, Advanced Micro Devices, Inc.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version
 * 2 of the License, or (at your option) any later version.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/ioport.h>
#include <asm/io.h>
#include <asm/msr.h>
#include <asm/geode.h>

static struct {
	char *name;
	u32 msr;
	int size;
	u32 base;
} lbars[] = {
	{ "geode-pms",   MSR_LBAR_PMS, LBAR_PMS_SIZE, 0 },
	{ "geode-acpi",  MSR_LBAR_ACPI, LBAR_ACPI_SIZE, 0 },
	{ "geode-gpio",  MSR_LBAR_GPIO, LBAR_GPIO_SIZE, 0 },
	{ "geode-mfgpt", MSR_LBAR_MFGPT, LBAR_MFGPT_SIZE, 0 }
};

static void __init init_lbars(void)
{
	u32 lo, hi;
	int i;

	for (i = 0; i < ARRAY_SIZE(lbars); i++) {
		rdmsr(lbars[i].msr, lo, hi);
		if (hi & 0x01) 
			lbars[i].base = lo & 0x0000ffff;

		if (lbars[i].base == 0)
			printk(KERN_ERR "geode:  Couldn't initialize '%s'\n", lbars[i].name);
	}
}

int geode_get_dev_base(unsigned int dev)
{
	BUG_ON(dev >= ARRAY_SIZE(lbars));
	return lbars[dev].base;
}
EXPORT_SYMBOL_GPL(geode_get_dev_base);

/* === GPIO API === */

void geode_gpio_set(unsigned int gpio, unsigned int reg)
{
	u32 base = geode_get_dev_base(GEODE_DEV_GPIO);

	if (!base)
		return;

	if (gpio < 16)
		outl(1 << gpio, base + reg);
	else
		outl(1 << (gpio - 16), base + 0x80 + reg);
}
EXPORT_SYMBOL_GPL(geode_gpio_set);

void geode_gpio_clear(unsigned int gpio, unsigned int reg)
{
	u32 base = geode_get_dev_base(GEODE_DEV_GPIO);

	if (!base)
		return;

	if (gpio < 16)
		outl(1 << (gpio + 16), base + reg);
	else
		outl(1 << gpio, base + 0x80 + reg);
}
EXPORT_SYMBOL_GPL(geode_gpio_clear);

int geode_gpio_isset(unsigned int gpio, unsigned int reg)
{
	u32 base = geode_get_dev_base(GEODE_DEV_GPIO);

	if (!base)
		return 0;

	if (gpio < 16)
		return (inl(base + reg) & (1 << gpio)) ? 1 : 0;
	else
		return (inl(base + 0x80 + reg) & (1 << (gpio - 16))) ? 1 : 0;
}
EXPORT_SYMBOL_GPL(geode_gpio_isset);

void geode_gpio_set_pme(unsigned int gpio, int pair)
{
	u32 base = geode_get_dev_base(GEODE_DEV_GPIO);
	u32 offset, shift, val;

	if (gpio >= 24)
		offset = GPIO_MAP_W;
	else if (gpio >= 16)
		offset = GPIO_MAP_Z;
	else if (gpio >= 8)
		offset = GPIO_MAP_Y;
	else
		offset = GPIO_MAP_X;

	shift = (gpio % 8) * 4;

	val = inl(base + offset);
	val |= ((pair & 7) << shift) | (1 << (shift + 3));
	outl(val, base + offset);
}

/* === MFGPT API === */

#define MFGPT_MAX_TIMERS 7

#define F_AVAIL    0x01
#define F_RESERVED 0x02

static int reserved_mask = 0x0;

static struct mfgpt_timer_t {
	int index;
	int flags;
	struct module *owner;
} mfgpt_timers[MFGPT_MAX_TIMERS];

void geode_mfgpt_toggle_event(int timer, int cmp, int event, int setup)
{
	u32 msr, mask, value, dummy;
	int shift = (cmp == MFGPT_CMP1) ? 0 : 8;

	switch(event) {
	case MFGPT_EVENT_RESET:
		msr = MFGPT_NR_MSR;
		mask = 1 << (timer + 24);
		break;

	case MFGPT_EVENT_NMI:
		msr = MFGPT_NR_MSR;
		mask = 1 << (timer + shift);
		break;

	case MFGPT_EVENT_IRQ:
		msr = MFGPT_IRQ_MSR;
		mask = 1 << (timer + shift);
		break;

	default:
		return;
	}

	rdmsr(msr, value, dummy);

	if (setup)
		value |= mask;
	else
		value &= ~mask;

	wrmsr(msr, value, dummy);
}
EXPORT_SYMBOL(geode_mfgpt_toggle_event);

void geode_mfgpt_set_irq(int timer, int cmp, int irq, int setup)
{
	u32 val, dummy;
	int offset;

	geode_mfgpt_toggle_event(timer, cmp, MFGPT_EVENT_IRQ, setup);

	rdmsr(0x51400022, val, dummy);

	offset = (timer % 4) * 4;

	val &= ~((0xF << offset) | (0xF << (offset + 16)));

	if (setup) {
		val |= (irq & 0x0F) << (offset);
		val |= (irq & 0x0F) << (offset + 16);
	}

	wrmsr(0x51400022, val, dummy);
}
EXPORT_SYMBOL(geode_mfgpt_set_irq);

int geode_mfgpt_alloc_timer(int timer, int domain, struct module *owner)
{
	int i;
	u32 base = geode_get_dev_base(GEODE_DEV_MFGPT);

	/* If they requested a specific timer, try to honor that */
	if (!base)
		return -ENODEV;

	if (timer != MFGPT_TIMER_ANY) {
		if (mfgpt_timers[timer].flags & F_AVAIL) {
			mfgpt_timers[timer].flags &= ~F_AVAIL;
			mfgpt_timers[timer].owner = owner;

			printk("geode-mfgpt:  Registered timer %d\n", timer);
			return timer;
		}
		else if (mfgpt_timers[timer].owner == owner)
			return timer;

		/* Request failed - somebody else owns it */
		return -1;
	}

	/* Try to find an available timer */

	for(i = 0; i < MFGPT_MAX_TIMERS; i++) {

		if ((mfgpt_timers[i].flags & F_AVAIL) &&
		    !(mfgpt_timers[i].flags & F_RESERVED)) {
			mfgpt_timers[i].flags &= ~F_AVAIL;
			mfgpt_timers[i].owner = owner;

			printk("geode-mfgpt:  Registered timer %d\n", i);
			return i;
		}

		if (i == 5 && domain == MFGPT_DOMAIN_WORKING)
			break;
	}

	/* No timers available - too bad */
	return -1;
}
EXPORT_SYMBOL(geode_mfgpt_alloc_timer);

static int mfgpt_setup_timer(int timer)
{
	u16 val = geode_mfgpt_read(timer, MFGPT_REG_SETUP);
	mfgpt_timers[timer].index = timer;

	if (reserved_mask & (1 << timer))
		mfgpt_timers[timer].flags |= F_RESERVED;

	if (!(val & MFGPT_SETUP_SETUP)) {
		mfgpt_timers[timer].flags = F_AVAIL;
		return 1;
	}

	return 0;
}

static void __init geode_mfgpt_init(void)
{
	int count = 0, i;

#ifdef CONFIG_OLPC
	/* 
	 * On the OLPC, we want to be able to use all the timers.  VSA
         * allocates them all, so we need to use an undocumented MSR to
         * clear them.  In the non VSA case, the timers are available, and
         * oddly, it appears that the MSR causes them to become unusable.
         * So - check to see if timer 1 is configured - if it is, assume
         * VSA has been here, and run the MSR.  Otherwise, just skip it.
         */
	{
		u64 val = 0xFF;	
		if (geode_mfgpt_read(1, MFGPT_REG_SETUP) & (1 << 12))	
			wrmsrl(0x5140002B, val);
	}
#endif

	for (i = 0; i < MFGPT_MAX_TIMERS; i++)
		count += mfgpt_setup_timer(i);

	printk(KERN_INFO "geode-mfgpt:  %d timers available.\n", count);
}

static int __init geode_southbridge_init(void)
{
	if (!is_geode())
		return -1;

	init_lbars();
	geode_mfgpt_init();
	return 0;
}

postcore_initcall(geode_southbridge_init);
