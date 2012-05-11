#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <asm/page.h>
#include <asm/setup.h>
#include <asm/io.h>
#include <asm/pgtable.h>
#include <asm/mach/map.h>
#include <asm/olpc_ofw.h>
#include <asm/memory.h>

static struct map_desc olpc_ofw_map[] __initdata = {
	{
		.type		= MT_MEMORY,
	},
	{
		.type		= MT_MEMORY,
	},
};

/* address of OFW callback interface; will be NULL if OFW isn't found */
static int (*olpc_ofw_cif)(int *);

static DEFINE_SPINLOCK(ofw_lock);

#define MAXARGS 10

void __init setup_olpc_ofw_mapping(void)
{
	u32 *cif;

	if (!olpc_ofw_cif)
		return;

	iotable_init(olpc_ofw_map, ARRAY_SIZE(olpc_ofw_map));

	/* verify page table setup worked; *cif should point somewhere sane */
	cif = (u32*)olpc_ofw_cif;
	if (*cif == 0x0 || *cif > 0xffff0000) {
		pr_err("OFW page tables are invalid (*cif=%x) - disabling.\n",
				*cif);
		olpc_ofw_cif = NULL;
	}
}

int __olpc_ofw(const char *name, int nr_args, const void **args, int nr_res,
		void **res)
{
	int ofw_args[MAXARGS + 3];
	unsigned long flags;
	int ret, i, *p;

	BUG_ON(nr_args + nr_res > MAXARGS);

	if (!olpc_ofw_cif)
		return -EIO;

	ofw_args[0] = (int)name;
	ofw_args[1] = nr_args;
	ofw_args[2] = nr_res;

	p = &ofw_args[3];
	for (i = 0; i < nr_args; i++, p++)
		*p = (int)args[i];

	/* call into ofw */
	spin_lock_irqsave(&ofw_lock, flags);
	ret = olpc_ofw_cif(ofw_args);
	spin_unlock_irqrestore(&ofw_lock, flags);

	if (!ret) {
		for (i = 0; i < nr_res; i++, p++)
			*((int *)res[i]) = *p;
	}

	return ret;
}
EXPORT_SYMBOL_GPL(__olpc_ofw);

bool olpc_ofw_present(void)
{
	return olpc_ofw_cif != NULL;
}
EXPORT_SYMBOL_GPL(olpc_ofw_present);

static int __init parse_tag_olpc_ofw(const struct tag *tag)
{
	int i;

	olpc_ofw_cif = (int (*)(int *))tag->u.olpc_ofw.cif_handler;

	olpc_ofw_map[0].virtual = tag->u.olpc_ofw.ofw_va;
	olpc_ofw_map[0].pfn = tag->u.olpc_ofw.ofw_pfn;
	olpc_ofw_map[0].length = tag->u.olpc_ofw.ofw_length;

	olpc_ofw_map[1].virtual = tag->u.olpc_ofw.fb_va;
	olpc_ofw_map[1].pfn = tag->u.olpc_ofw.fb_pfn;
	olpc_ofw_map[1].length = tag->u.olpc_ofw.fb_length;

	if (olpc_ofw_map[0].virtual < VMALLOC_END) {
		pr_err("Invalid start address for OFW (%lx), disabling.\n",
				olpc_ofw_map[0].virtual);
		olpc_ofw_cif = NULL;
		return -EIO;
	}

	pr_info("OFW detected in memory, cif @ 0x%p:\n", olpc_ofw_cif);
	for (i = 0; i < ARRAY_SIZE(olpc_ofw_map); i++) {
		struct map_desc *desc = &olpc_ofw_map[i];
		pr_info("  0x%lx - 0x%lx (%luMB)\n", desc->virtual,
				desc->virtual + desc->length - 1,
				desc->length >> 20);
	}

	return 0;
}

__tagtable(ATAG_OLPC_OFW, parse_tag_olpc_ofw);
