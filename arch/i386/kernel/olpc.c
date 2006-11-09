/* Support for the OLPC DCON
 * Copyright (C) 2006, Advanced Micro Devices, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/autoconf.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/mc146818rtc.h>


static void olpc_power_off(void)
{
	printk(KERN_INFO "OLPC power off sequence...\n");
	outb(0xff, 0x381);
	outb(0x14, 0x382);
	outb(0x01, 0x383);
	outb(0xff, 0x381);
	outb(0x14, 0x382);
	outb(0x00, 0x383);
}



int olpc_dcon_present = -1;
module_param(olpc_dcon_present, int, 0444);

/* REV_A CMOS map:
 * bit 440;  DCON present bit
 */

#define OLPC_CMOS_DCON_OFFSET (440 / 8)
#define OLPC_CMOS_DCON_MASK   0x01

static int __init olpc_init(void)
{
	unsigned char val;
	unsigned char *romsig;

	romsig = ioremap(0xffffffc0, 16);
	if (!romsig) {
		printk(KERN_INFO "Failed to map BIOS. Assuming not OLPC\n");
		return 0;
	}
	if (strncmp(romsig, "CL1   Q", 7)) {
		printk("Board signature doesn't match. Assuming not OLPC\n");
		goto unmap;
	}
	if (strncmp(romsig+6, romsig+13, 3)) {
		printk("OLPC BIOS signature looks invalid. Assuming not OLPC\n");
		goto unmap;
	}
	printk("OLPC board with OpenFirmware: %.16s\n", romsig);

	pm_power_off = olpc_power_off;

	/* Read the DCON present bit in the CMOS and set the flag accordingly */
	val = CMOS_READ(OLPC_CMOS_DCON_OFFSET);
	if (olpc_dcon_present == -1)
		olpc_dcon_present = (val & OLPC_CMOS_DCON_MASK);

	printk(KERN_INFO "CMOS DCON_PRESENT: %d\n", olpc_dcon_present);

 unmap:
	iounmap(romsig);

	return 0;
}

subsys_initcall(olpc_init);
EXPORT_SYMBOL_GPL(olpc_dcon_present);
