/*
 * Copyright © 2009       VIA Technology, Inc.
 *
 * This program is free software.  You can redistribute it and/or
 * modify it under the terms of version 2 of the GNU General Public
 * License as published by the Free Software Foundation.
 */

#include <linux/acpi.h>

/* Hardware setup on the XO 1.5:
 * 	DCONLOAD connects to
 *		VX855_GPO12 (not nCR_PWOFF)   (rev A)
 *		VX855_GPIO1 (not SMBCK2)      (rev B)
 * 	DCONBLANK connects to VX855_GPIO8 (not SSPICLK)  unused in driver
 *	DCONSTAT0 connects to VX855_GPI10 (not SSPISDI)
 *	DCONSTAT1 connects to VX855_GPI11 (not nSSPISS)
 *	DCONIRQ connects to VX855_nSMBALRT which maps to an SCI
 *	DCONSMBDATA connects to VX855 graphics CRTSPD
 *	DCONSMBCLK connects to VX855 graphics CRTSPCLK
 */

static struct dcon_platform_data dcon_pdata_xo_1_5;

static int dcon_init_xo_1_5(void)
{
	u_int8_t tmp;
	struct pci_dev *pdev = pci_get_device(PCI_VENDOR_ID_VIA,
					      PCI_DEVICE_ID_VIA_VX855,
					      NULL);
	if (!pdev) {
		printk(KERN_ERR "cannot find VX855 PCI ID\n");
		return 1;
	}


	/* We're sharing the IRQ with ACPI...is that OK? */
	// dcon_pdata_xo_1_5.irq = acpi_gbl_FADT.sci_interrupt;

	if (olpc_board_at_least(olpc_board(BOARD_XO_1_5_B1))) {
		pci_read_config_byte(pdev, 0x95, &tmp);
		tmp |= 0x0c;
		pci_write_config_byte(pdev, 0x95, tmp);
	} else {
		/* Set GPO12 to GPO mode, not nCR_PWOFF */
		pci_read_config_byte(pdev, 0x9b, &tmp);
		tmp |= 0x01;
		pci_write_config_byte(pdev, 0x9b, tmp);
	}

#if NEVER_USED_YET  // but it works, for now
	/* Set GPIO8 to GPIO mode, not SSPICLK */
	pci_read_config_byte(pdev, 0xe3, &tmp);
	tmp |= (1 << 2);
	pci_write_config_byte(pdev, 0xe3, tmp);

	/* Set GPI10/GPI11 to GPI mode, not SSPISDI/nSSPISS */
	pci_read_config_byte(pdev, 0xe4, &tmp);
	tmp |= (1 << 3);
	pci_write_config_byte(pdev, 0xe4, tmp);


	/* FIXME: how to configure the SMB alert IRQ */

#endif
	pci_dev_put(pdev);

	return 0;
}

static void set_i2c_line(int sda, int scl)
{
	unsigned char tmp;
	unsigned int port = 0x26;

	/* FIXME: This directly accesses the CRT GPIO controller !!! */
	outb(port, 0x3c4);
	tmp = inb(0x3c5);

	if (scl)
		tmp |= 0x20;
	else
		tmp &= ~0x20;

	if (sda)
		tmp |= 0x10;
	else
		tmp &= ~0x10;

	tmp |= 0x01;

	outb(port, 0x3c4);
	outb(tmp, 0x3c5);
}


static void dcon_wiggle_xo_1_5(void)
{
	int x;

	/*
	 * According to HiMax, when powering the DCON up we should hold
	 * SMB_DATA high for 8 SMB_CLK cycles.  This will force the DCON
	 * state machine to reset to a (sane) initial state.  Mitch Bradley
	 * did some testing and discovered that holding for 16 SMB_CLK cycles
	 * worked a lot more reliably, so that's what we do here.
 	 */
	set_i2c_line(1, 1);

	for (x = 0; x < 16; x++) {
		udelay(5);
		set_i2c_line(1, 0);
		udelay(5);
		set_i2c_line(1, 1);
	}
	udelay(5);
}

static void dcon_set_dconload_xo_1_5(int val)
{
	if (olpc_board_at_least(olpc_board(BOARD_XO_1_5_B1))) {
		gpio_set_value(VX855_GPIO(1), val);
	} else {
		gpio_set_value(VX855_GPO(12), val);
	}
}

static int dcon_read_status_xo_1_5(void) 
{
	int status = gpio_get_value(VX855_GPI(10));
	status |= gpio_get_value(VX855_GPI(11)) < 1; 

	return status;
}

static struct dcon_platform_data dcon_pdata_xo_1_5 = {
	.init = dcon_init_xo_1_5,
	.bus_stabilize_wiggle = dcon_wiggle_xo_1_5,
	.set_dconload = dcon_set_dconload_xo_1_5,
	.read_status = dcon_read_status_xo_1_5,
};
