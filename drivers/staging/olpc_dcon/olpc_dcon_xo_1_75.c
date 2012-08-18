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
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/module.h>
#include <linux/delay.h>


#define OLPC_GPIO_DCON_STAT0	100
#define OLPC_GPIO_DCON_STAT1	101
#define OLPC_GPIO_DCON_IRQ	124
#define OLPC_GPIO_DCON_LOAD     142
#define GPIO_SMBCLK	161
#define GPIO_SMBDATA	110

#include "olpc_dcon.h"

/* TODO: is this generic enough to be moved into main driver? */
static void fetch_pdata_dt(struct dcon_priv *dcon)
{
#ifdef CONFIG_OF
	struct device_node *np = dcon->client->dev.of_node;
	struct device_node *i2c_parent;

	if (!np) {
		pr_err("No DT specified\n");
		return;
	}

	i2c_parent = of_get_parent(np);
	if (!i2c_parent) {
		pr_err("Invalid DT entries, falling back to hardcoded values\n");
		goto fallback;
	}

	dcon->gpio_stat0 = of_get_gpio(np, 0);
	dcon->gpio_stat1 = of_get_gpio(np, 1);
	dcon->gpio_load = of_get_gpio(np, 2);
	dcon->gpio_irq = of_get_gpio(np, 3);

	dcon->gpio_smbdata = of_get_gpio(i2c_parent, 0);
	dcon->gpio_smbclk = of_get_gpio(i2c_parent, 1);

	if (gpio_is_valid(dcon->gpio_irq) &&
			gpio_is_valid(dcon->gpio_load) &&
			gpio_is_valid(dcon->gpio_smbclk) &&
			gpio_is_valid(dcon->gpio_stat0) &&
			gpio_is_valid(dcon->gpio_stat1) &&
			gpio_is_valid(dcon->gpio_smbdata))
		return;

	pr_warn("Invalid GPIOs supplied by DT\n");
fallback:
	/* fallback to hardcoded values */
#endif
	dcon->gpio_stat0 = OLPC_GPIO_DCON_STAT0;
	dcon->gpio_stat1 = OLPC_GPIO_DCON_STAT1;
	dcon->gpio_irq = OLPC_GPIO_DCON_IRQ;
	dcon->gpio_load = OLPC_GPIO_DCON_LOAD;
	dcon->gpio_smbclk = GPIO_SMBCLK;
	dcon->gpio_smbdata = GPIO_SMBDATA;
}

static int dcon_init_xo_1_75(struct dcon_priv *dcon)
{
	fetch_pdata_dt(dcon);

	if (gpio_request(OLPC_GPIO_DCON_STAT0, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request STAT0 GPIO\n");
		return -EIO;
	}
	if (gpio_request(OLPC_GPIO_DCON_STAT1, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request STAT1 GPIO\n");
		goto err_gp_stat1;
	}
	if (gpio_request(dcon->gpio_irq, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request IRQ GPIO\n");
		goto err_gp_irq;
	}
	if (gpio_request(dcon->gpio_load, "OLPC-DCON")) {
		printk(KERN_ERR "olpc-dcon: failed to request LOAD GPIO\n");
		goto err_gp_load;
	}


	/*
	 * Determine the current state by reading the GPIO bit; earlier
	 * stages of the boot process have established the state.
	 */
	dcon->curr_src = gpio_get_value(dcon->gpio_load) ? DCON_SOURCE_CPU
		: DCON_SOURCE_DCON;
	dcon->pending_src = dcon->curr_src;

	/* Set the directions for the GPIO pins */
	gpio_direction_input(OLPC_GPIO_DCON_STAT0);
	gpio_direction_input(OLPC_GPIO_DCON_STAT1);
	gpio_direction_input(dcon->gpio_irq);
	gpio_direction_output(dcon->gpio_load,
			dcon->curr_src == DCON_SOURCE_CPU
			);

	/* Register the interrupt handler */
	if (request_irq(gpio_to_irq(dcon->gpio_irq), &dcon_interrupt,
		IRQF_TRIGGER_FALLING, "DCON", dcon)) {
		printk(KERN_ERR "olpc-dcon: failed to request DCON's irq\n");
		goto err_req_irq;
	}


	return 0;

err_req_irq:
	gpio_free(dcon->gpio_load);
err_gp_load:
	gpio_free(dcon->gpio_irq);
err_gp_irq:
	gpio_free(OLPC_GPIO_DCON_STAT1);
err_gp_stat1:
	gpio_free(OLPC_GPIO_DCON_STAT0);
	return -EIO;
}

static void dcon_wiggle_xo_1_75(struct dcon_priv *dcon)
{
	int x;

	/*
	 * According to HiMax, when powering the DCON up we should hold
	 * SMB_DATA high for 8 SMB_CLK cycles.  This will force the DCON
	 * state machine to reset to a (sane) initial state.  Mitch Bradley
	 * did some testing and discovered that holding for 16 SMB_CLK cycles
	 * worked a lot more reliably, so that's what we do here.
	 */
	gpio_set_value(dcon->gpio_smbdata, 1);	/* should be high the entire time */

	for (x = 0; x < 16; x++) {
		udelay(5);
		gpio_set_value(dcon->gpio_smbclk, 0);
		udelay(5);
		gpio_set_value(dcon->gpio_smbclk, 1);
	}
	udelay(5);
}

static void dcon_set_dconload_1_75(struct dcon_priv *dcon, int val)
{
	gpio_set_value(dcon->gpio_load, val);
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
	free_irq(gpio_to_irq(dcon->gpio_irq), dcon);
}

struct dcon_platform_data dcon_pdata_xo_1_75 = {
	.init = dcon_init_xo_1_75,
	.deinit = dcon_deinit_xo_1_75,
	.bus_stabilize_wiggle = dcon_wiggle_xo_1_75,
	.set_dconload = dcon_set_dconload_1_75,
	.read_status = dcon_read_status_xo_1_75,
};

MODULE_ALIAS("i2c:xo1.75-dcon");
