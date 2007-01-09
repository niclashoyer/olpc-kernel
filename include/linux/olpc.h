#ifndef _OLPC_H
#define _OLPC_H

/*
 * Support for OLPC EC access
 * Copyright (C) 2006, Advanced Micro Devices, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

/* See arch/i386/kernel/olpc.c for the implementation. */

int lock_ec(void);
void unlock_ec(void);

unsigned char read_ec_byte(unsigned short adr);
void write_ec_byte(unsigned char datum, unsigned short adr);

unsigned short read_ec_word(unsigned short adr);
int write_ec_command(unsigned char command);

#endif
