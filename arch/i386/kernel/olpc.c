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

#include <asm/olpc.h>
#include <asm/ofw.h>

/* This is our new multi-purpose structure used to contain the
 * information about the platform that we detect
 */

struct olpc_platform_t olpc_platform_info;
EXPORT_SYMBOL_GPL(olpc_platform_info);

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

/* This code actually issues the command - and returns what the EC returns */

static
int do_ec_command(unsigned char command)
{
	unsigned char resp = -EIO;

	if (lock_ec())
		return -EIO;

	outb(command, 0x6c);

	/* wait for IBF */
	if (wait_bf(1))
		goto err;

	/* wait for OBF */
	if (wait_bf(0))
		goto err;

	resp = inb(0x68);

err:
	unlock_ec();
	return resp;
}

/* This function writes a command, but expects a zero response on success */

int write_ec_command(unsigned char command)
{
	int resp = do_ec_command(command);

	if (resp > 0) {
		printk(KERN_ERR "EC failure %x\n", resp);
		return -EIO;
	}

	return resp;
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

static void __init
ec_detect(void)
{
	olpc_platform_info.ecver = do_ec_command(0x08);
}

/* Check to see if this version of the OLPC board has VSA built
 * in, and set a flag
 */

static void __init vsa_detect(void)
{
	u16 rev;

	outw(0xFC53, 0xAC1C);
	outw(0x0003, 0xAC1C);

	rev = inw(0xAC1E);

	if (rev == 0x4132)
		olpc_platform_info.flags |= OLPC_F_VSA;
}

/* Map OFW revisions to what OLPC_REV_* */
static const char __initdata *olpc_boardrev_str[] = {
	"A1",
	"B1",
	"B2",
	"B3",
};

static void __init platform_detect(char *revision, size_t len)
{
	size_t propsize;
	int i;

	BUG_ON(ARRAY_SIZE(olpc_boardrev_str) != OLPC_REV_UNKNOWN);

	if (ofw("getprop", 4, 1, NULL, "model", revision, sizeof(revision), &propsize)) {
		printk(KERN_ERR "ofw: getprop call failed!\n");
		goto failed;
	}
	if (len < propsize) {
		printk(KERN_ERR "ofw: revision string is too long!\n");
		goto failed;
	}

	for (i=0; i < ARRAY_SIZE(olpc_boardrev_str); i++) {
		if (strcmp(revision, olpc_boardrev_str[i]) == 0) {
			olpc_platform_info.boardrev = i;
			return;
		}
	}

failed:
	strncpy(revision, "Unknown", len);
	olpc_platform_info.boardrev = OLPC_REV_UNKNOWN;
}

static int olpc_dcon_present = -1;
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
	char revision[10];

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

	olpc_platform_info.flags |= OLPC_F_PRESENT;

	pm_power_off = olpc_power_off;

	/* Get the platform revision */
	platform_detect(revision, sizeof(revision));

	/* If olpc_dcon_present isn't set by the command line, then
	 * "detect" it
	 */

	if (olpc_dcon_present == -1) {
		/* B1 and greater always has a DCON */

		if (olpc_platform_info.boardrev >= OLPC_REV_B1 &&
			olpc_platform_info.boardrev != OLPC_REV_UNKNOWN)
			olpc_dcon_present = 1;
	}

	if (olpc_dcon_present)
		olpc_platform_info.flags |= OLPC_F_DCON;

	/* Get the EC revision */
	ec_detect();

	/* Check to see if the VSA exists */
	vsa_detect();

	printk(KERN_INFO "OLPC board revision: %s (EC=%x)\n", revision,
			olpc_platform_info.ecver);

 unmap:
	iounmap(romsig);

	return 0;
}

postcore_initcall(olpc_init);
