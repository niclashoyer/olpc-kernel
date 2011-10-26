/*
 * Driver for the OLPC XO-1.75 Embedded Controller.
 *
 * Copyright (C) 2010 One Laptop Per Child Foundation.
 *
 * Licensed under the GPL v2 or later.
 */

#ifndef __OLPC_EC_1_75_H
#define __OLPC_EC_1_75_H

#define OLPC_EC_1_75_CMD_POWER_CYCLE	0x4b
#define OLPC_EC_1_75_CMD_POWER_OFF	0x4c

struct olpc_ec_1_75_platform_data {
	int	gpio_ack;
	int	gpio_cmd;
	int	gpio_ecirq;
};


#endif
