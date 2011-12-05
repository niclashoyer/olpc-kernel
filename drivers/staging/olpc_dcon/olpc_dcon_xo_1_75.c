/*
 * DCON support for XO-1.75
 *
 * Based on olpc_dcon_xo_1.c, which is:
 *  Copyright © 2006-2007  Red Hat, Inc.
 *  Copyright © 2006-2007  Advanced Micro Devices, Inc.
 *  Copyright © 2009       VIA Technology, Inc.
 *  Copyright (c) 2010  Andres Salomon <dilinger@queued.net>
 *
 * This program is free software.  You can redistribute it and/or
 * modify it under the terms of version 2 of the GNU General Public
 * License as published by the Free Software Foundation.
 */
#include <linux/cs5535.h>
#include <linux/gpio.h>
#include <linux/delay.h>


// #ifdef CONFIG_MACH_OLPC_XO_1_75
// #warning FIXME -- dcon gpio lines will change for xo-3
// #endif
#define OLPC_GPIO_DCON_STAT0	100
#define OLPC_GPIO_DCON_STAT1	101
#define OLPC_GPIO_DCON_IRQ	124
#define OLPC_GPIO_DCON_LOAD     142

#include "olpc_dcon.h"

static int dcon_init_xo_1_75(struct dcon_priv *dcon)
{

	if (gpio_request(OLPC_GPIO_DCON_STAT0, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request STAT0 GPIO\n");
		return -EIO;
	}
	if (gpio_request(OLPC_GPIO_DCON_STAT1, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request STAT1 GPIO\n");
		goto err_gp_stat1;
	}
	if (gpio_request(OLPC_GPIO_DCON_IRQ, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request IRQ GPIO\n");
		goto err_gp_irq;
	}
	if (gpio_request(OLPC_GPIO_DCON_LOAD, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request LOAD GPIO\n");
		goto err_gp_load;
	}


	/*
	 * Determine the current state by reading the GPIO bit; earlier
	 * stages of the boot process have established the state.
	 */
	dcon->curr_src = gpio_get_value(OLPC_GPIO_DCON_LOAD)
		? DCON_SOURCE_CPU
		: DCON_SOURCE_DCON;
	dcon->pending_src = dcon->curr_src;

	/* Set the directions for the GPIO pins */
	gpio_direction_input(OLPC_GPIO_DCON_STAT0);
	gpio_direction_input(OLPC_GPIO_DCON_STAT1);
	gpio_direction_input(OLPC_GPIO_DCON_IRQ);
	gpio_direction_output(OLPC_GPIO_DCON_LOAD,
			dcon->curr_src == DCON_SOURCE_CPU
			);

	/* Register the interrupt handler */
	if (request_irq(gpio_to_irq(OLPC_GPIO_DCON_IRQ), &dcon_interrupt,
		IRQF_TRIGGER_FALLING, "DCON", dcon)) {
		printk(KERN_ERR "olpc-dcon: failed to request DCON's irq\n");
		goto err_req_irq;
	}


	return 0;

err_req_irq:
	gpio_free(OLPC_GPIO_DCON_LOAD);
err_gp_load:
	gpio_free(OLPC_GPIO_DCON_IRQ);
err_gp_irq:
	gpio_free(OLPC_GPIO_DCON_STAT1);
err_gp_stat1:
	gpio_free(OLPC_GPIO_DCON_STAT0);
	return -EIO;
}

/* it would be nice if we could fetch these from olpc_xo_1_75_dcon_i2c_data... */
#define GPIO_SMBCLK	161
#define GPIO_SMBDATA	110

static void dcon_wiggle_xo_1_75(void)
{
	int x;

	/*
	 * According to HiMax, when powering the DCON up we should hold
	 * SMB_DATA high for 8 SMB_CLK cycles.  This will force the DCON
	 * state machine to reset to a (sane) initial state.  Mitch Bradley
	 * did some testing and discovered that holding for 16 SMB_CLK cycles
	 * worked a lot more reliably, so that's what we do here.
	 */
	gpio_set_value(GPIO_SMBDATA, 1);	/* should be high the entire time */

	for (x = 0; x < 16; x++) {
		udelay(5);
		gpio_set_value(GPIO_SMBCLK, 0);
		udelay(5);
		gpio_set_value(GPIO_SMBCLK, 1);
	}
	udelay(5);
}

static void dcon_set_dconload_1_75(int val)
{
	gpio_set_value(OLPC_GPIO_DCON_LOAD, val);
}

static u8 dcon_read_status_xo_1_75(void)
{
	u8 status;

	status = !!gpio_get_value(OLPC_GPIO_DCON_STAT0);
	status |= !!gpio_get_value(OLPC_GPIO_DCON_STAT1) << 1;

	return status;
}

void dcon_deinit_xo_1_75(struct dcon_priv *dcon)
{
	free_irq(gpio_to_irq(OLPC_GPIO_DCON_IRQ), dcon);
}

struct dcon_platform_data dcon_pdata_xo_1_75 = {
	.init = dcon_init_xo_1_75,
	.deinit = dcon_deinit_xo_1_75,
	.bus_stabilize_wiggle = dcon_wiggle_xo_1_75,
	.set_dconload = dcon_set_dconload_1_75,
	.read_status = dcon_read_status_xo_1_75,
};
