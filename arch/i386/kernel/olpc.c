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

int olpc_dcon_present;

/* REV_A CMOS map:
 * bit 440;  DCON present bit
 */

#define OLPC_CMOS_DCON_OFFSET (440 / 8)
#define OLPC_CMOS_DCON_MASK   0x01

static int __init olpc_init(void) {

  unsigned char val;

  /* Read the DCON present bit in the CMOS and set the flag accordingly */

  val = CMOS_READ(OLPC_CMOS_DCON_OFFSET);
  olpc_dcon_present = (val & OLPC_CMOS_DCON_MASK);

  return 0;
}

subsys_initcall(olpc_init);
EXPORT_SYMBOL(olpc_dcon_present);

