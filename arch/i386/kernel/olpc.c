/* Support for the OLPC DCON and OLPC EC access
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

/*********************************************************************
 *		EC locking and access
 *********************************************************************/

int lock_ec(void)
{
	unsigned long timeo = jiffies + HZ / 20;

	while (1) {
		unsigned char lock = inb(0x6c) & 0x80;
		if (!lock)
			return 0;
		if (time_after(jiffies, timeo)) {
			printk(KERN_ERR "Failed to lock EC\n");
			return 1;
		}
		yield();
	}
}
EXPORT_SYMBOL_GPL(lock_ec);

void unlock_ec(void)
{
	outb(0xff, 0x6c);
}
EXPORT_SYMBOL_GPL(unlock_ec);

/* wait for either input or output buffer full, io is 1 for input, 
0 for output */
static int wait_bf(int io)
{
	unsigned long timeo = jiffies + HZ / 20;

	while (1) {
		unsigned char bf = inb(0x6c);
		if ((io == 1) && (!(bf & 0x02))) /* EC consumed */
			return 0;
		else if ((io == 0) && (bf & 0x01)) /* EC responded */
			return 0;

		if (time_after(jiffies, timeo)) {
			printk(KERN_ERR "Failed to lock EC\n");
			return 1;
		}
		yield();
	}
}

unsigned char read_ec_byte(unsigned short adr)
{
	outb(adr >> 8, 0x381);
	outb(adr, 0x382);
	return inb(0x383);
}
EXPORT_SYMBOL_GPL(read_ec_byte);

void write_ec_byte(unsigned char datum, unsigned short adr)
{
	outb(adr >> 8, 0x381);
	outb(adr, 0x382);
	outb(datum, 0x383);
}
EXPORT_SYMBOL_GPL(write_ec_byte);

unsigned short read_ec_word(unsigned short adr)
{
	return (read_ec_byte(adr) << 8) | read_ec_byte(adr + 1);
}
EXPORT_SYMBOL_GPL(read_ec_word);

int write_ec_command(unsigned char command)
{
	unsigned char ec_resp;

	if (lock_ec())
		return -EIO;

	outb(command, 0x6c);

	/* wait for IBF */
	if (wait_bf(1)) {
		unlock_ec();
		return -EIO;
	}
	
	/* wait for OBF */
	if (wait_bf(0)) {
		unlock_ec();
		return -EIO;
	}
	
	ec_resp = inb(0x68);
	if (ec_resp) {
		printk(KERN_ERR "EC failure: %x\n", ec_resp);
		unlock_ec();
		return -EIO;
	}

	unlock_ec();

	return 0;
}
EXPORT_SYMBOL_GPL(write_ec_command);

/*********************************************************************
 *		DCON stuff
 *********************************************************************/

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


int machine_is_olpc;
EXPORT_SYMBOL_GPL(machine_is_olpc);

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
	if (!romsig)
		return 0;

	if (strncmp(romsig, "CL1   Q", 7))
		goto unmap;
	if (strncmp(romsig+6, romsig+13, 3)) {
		printk(KERN_INFO "OLPC BIOS signature looks invalid. Assuming not OLPC\n");
		goto unmap;
	}
	printk(KERN_INFO "OLPC board with OpenFirmware: %.16s\n", romsig);

	machine_is_olpc = 1;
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
