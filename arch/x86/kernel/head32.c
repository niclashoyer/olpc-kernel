/*
 *  linux/arch/i386/kernel/head32.c -- prepare to run common code
 *
 *  Copyright (C) 2000 Andrea Arcangeli <andrea@suse.de> SuSE
 *  Copyright (C) 2007 Eric Biederman <ebiederm@xmission.com>
 */

#include <linux/init.h>
#include <linux/start_kernel.h>

#include <asm/setup.h>
#include <asm/sections.h>
#include <asm/e820.h>
#include <asm/bios_ebda.h>
#include <asm/trampoline.h>

/* Added some really early boot debugging in order to diagnose
 * http://dev.laptop.org/ticket/9100 on XO-1 */
static void log_serial(char c)
{
#ifdef CONFIG_OLPC_XO_1
	while ((inb(0x3fd) & 0x20) == 0)
		;
	outb(c, 0x3f8);
	while ((inb(0x3fd) & 0x40) == 0)
		;
#endif
}

void __init i386_start_kernel(void)
{
log_serial('a');
	reserve_trampoline_memory();
log_serial('b');

	reserve_early(__pa_symbol(&_text), __pa_symbol(&__bss_stop), "TEXT DATA BSS");
log_serial('c');

#ifdef CONFIG_BLK_DEV_INITRD
	/* Reserve INITRD */
	if (boot_params.hdr.type_of_loader && boot_params.hdr.ramdisk_image) {
		u64 ramdisk_image = boot_params.hdr.ramdisk_image;
		u64 ramdisk_size  = boot_params.hdr.ramdisk_size;
		u64 ramdisk_end   = ramdisk_image + ramdisk_size;
		reserve_early(ramdisk_image, ramdisk_end, "RAMDISK");
	}
#endif
log_serial('d');
	reserve_ebda_region();
log_serial('e');

	/*
	 * At this point everything still needed from the boot loader
	 * or BIOS or kernel text should be early reserved or marked not
	 * RAM in e820. All other memory is free game.
	 */

	start_kernel();
}
