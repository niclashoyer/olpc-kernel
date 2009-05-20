/*
 * VIA Chipset SPI Controller Driver for VX855/VX875
 *
 * Copyright (C) 2009 VIA Technologies, Inc.
 * Author: Harald Welte <HaraldWelte@viatech.com>
 * All rights reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston,
 * MA 02111-1307 USA
 *
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pci.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/uaccess.h>

#include <linux/spi/spi.h>

#include "vx855.h"

#define VIASPI_NAME	"vx855-spi"


/* Control Registers */
#define CTRL_REG_SPI0_CTRL	0x00
#define CTRL_REG_SPI1_CTRL	0x04
#define CTRL_REG_MISC_CTRL	0x08
#define CTRL_REG_IRQ_CTRL	0x09

#define VSPIC_MMIO_SIZE	0x1000

/* SPI Bus 0 */
#define VSPI0_REG_SPIS		0x00	/* SPI Status (16 bit) */
#define VSPI0_REG_SPIC		0x02	/* SPI Control (16 bit)*/
#define VSPI0_REG_SPIA		0x04	/* SPI Address (32 bit)*/
#define VSPI0_REG_SPID0		0x08	/* SPI Data 0 (64bit) */
#define VSPI0_REG_SPID1		0x10	/* SPI Data 1 (64bit) */
#define VSPI0_REG_BBAR		0x50	/* BIOS Base Address (32bit) */
#define VSPI0_REG_PREOP		0x54	/* Prefix Opcode (16bit) */
#define VSPI0_REG_OPTYOE	0x56	/* Opcode Type (16bit) */
#define VSPI0_REG_OPMENU	0x58	/* Opcode Menu (16bit) */
#define VSPI0_REG_PBR0		0x60	/* Protected BIOS Range[0] (32bit) */
#define VSPI0_REG_PBR1		0x64	/* Protected BIOS Range[1] (32bit) */
#define VSPI0_REG_PBR2		0x68	/* Protected BIOS Range[2] (32bit) */
#define VSPI0_REG_CLKDIV	0x6c	/* Clock divider (8bit) */
#define VSPI0_REG_MISC1		0x6d	/* Misc Control 1 (8bit) */
#define VSPI0_REG_MISC2		0x6e	/* Misc Control 2 (8bit) */
#define VSPI0_REG_IRQ		0x70	/* Interrupt Control (8bit) */
#define VSPI0_REG_CYCLE		0x71	/* Cycle Control (16bit) */
#define VSPI0_REG_IRQ_STAT	0x73	/* Interrupt Status (8bit) */
#define VSPI0_REG_DMA_R_BB	0x74	/* DMA Read Buffer Base (32bit) */
#define VSPI0_REG_DMA_W_BB	0x78	/* DMA Write Buffer Base (32bit) */
#define VSPI0_REG_DMA_R_BL	0x7c	/* DMA Read Buffer Length (16bit) */
#define VSPI0_REG_DMA_W_BL	0x7e	/* DMA Write Buffer Length (16bit) */
#define VSPI0_REG_DMA_R_PTR	0x80	/* DMA Read Pointer (32bit) */
#define VSPI0_REG_DMA_W_PTR	0x84	/* DMA Write Pointer (32bit) */

#define VSPI0_MMIO_SIZE		0x88

/* SPI Bus 1 */
#define VSPI1_REG_CLKDIV	0x00	/* Clock Divider (8bit) */
#define VSPI1_REG_MISC1		0x01	/* Misc Control 1 (8bit) */
#define VSPI1_REG_MISC2		0x02	/* Misc Control 2 (8bit) */
#define VSPI1_REG_IRQ		0x03	/* Interrupt Control (8bit) */
#define VSPI1_REG_CYCLE1	0x04	/* Cycle Control 1 (16bit) */
#define VSPI1_REG_CYCLE2	0x06	/* Cycle Control 1 (8bit) */
#define VSPI1_REG_IRQ_STAT	0x07	/* Interrupt Status (8bit) */
#define VSPI1_REG_DMA_R_BB	0x08	/* DMA Read Buffer Base (32bit) */
#define VSPI1_REG_DMA_W_BB	0x0c	/* DMA Write Buffer Base (32bit) */
#define VSPI1_REG_DMA_R_BL	0x10	/* DMA Read Buffer Length (16bit) */
#define VSPI1_REG_DMA_W_BL	0x12	/* DMA Write Buffer Length (16bit) */
#define VSPI1_REG_DMA_R_PTR	0x14	/* DMA Read Pointer (32bit) */
#define VSPI1_REG_DMA_W_PTR	0x18	/* DMA Write Pointer (32bit) */

#define VSPI1_MMIO_SIZE		0x1c

struct via_spi_port {
	u_int32_t mmio_base;
	u_int32_t mmio_len;
	void __iomem *regs;
	struct spi_master *master;
};

struct via_spi {
	struct vx855 *vx855;
	struct {
		u_int32_t mmio_base;
		void __iomem *regs;
		u_int8_t irq;
	} ctrl;
	struct via_spi_port port[2];
};

static int vx855_spi_setup(struct spi_device *spi)
{
	return -EINVAL;
}

static int vx855_spi_transfer(struct spi_device *spi,
			     struct spi_message *mesg)
{
	return -EIO;
}

static int __init via_spi_probe(struct platform_device *pdev)
{
	struct vx855_subdev_pdata *pdata = pdev->dev.platform_data;
	struct via_spi *vspi;
	struct spi_master *master;
	u_int32_t ctrlreg;
	int err;

	vspi = kzalloc(sizeof(*vspi), GFP_KERNEL);
	if (!vspi)
		return -ENOMEM;

	vspi->vx855 = pdata->vx855;
	platform_set_drvdata(pdev, vspi);

	/* First we determine the MMIO base of the control registers */
	pci_read_config_dword(vspi->vx855->pdev, 0xbc, &vspi->ctrl.mmio_base);

	vspi->ctrl.mmio_base >>= 4;	/* lowest 4 bit reserved */
	vspi->ctrl.mmio_base <<= 12;	/* only bits 31..12 present */

	if (!vspi->ctrl.mmio_base) {
		err = -ENODEV;
		goto out_free;
	}

	dev_info(&pdev->dev, "Found VIA Chipset SPI Controller at 0x%x\n",
		 vspi->ctrl.mmio_base);

	if (!request_region(vspi->ctrl.mmio_base, VSPIC_MMIO_SIZE,
			    VIASPI_NAME)) {
		dev_err(&pdev->dev, "Address 0x%x already in use\n",
			vspi->ctrl.mmio_base);
#if 0
		err = -EBUSY;
		goto out_free;
#endif
	}

	vspi->ctrl.regs = ioremap(vspi->ctrl.mmio_base, VSPIC_MMIO_SIZE);
	if (!vspi->ctrl.regs) {
		dev_err(&pdev->dev, "Cannot remap registers\n");
		err = -EIO;
		goto out_release_ctrl;
	}

	/* Now we can actually enable the two controllers */
	ctrlreg = readl(vspi->ctrl.regs + CTRL_REG_SPI0_CTRL);
	vspi->port[0].mmio_base = ctrlreg & 0xffffff00;
	dev_info(&pdev->dev, "SPI Bus 1 at 0x%x: %s\n",
		 vspi->port[0].mmio_base,
		 ctrlreg & 1 ? " Enabled" :  "Disabled");
	vspi->port[0].mmio_len = VSPI0_MMIO_SIZE;

	if (!request_region(vspi->port[0].mmio_base, VSPI0_MMIO_SIZE,
			    VIASPI_NAME)) {
		dev_err(&pdev->dev, "Address 0x%x already in use\n",
			vspi->port[0].mmio_base);
#if 0
		err = -EBUSY;
		goto out_unmap_ctrl;
#endif
	}

	vspi->port[0].regs = ioremap(vspi->port[0].mmio_base,
				     VSPI0_MMIO_SIZE);
	if (!vspi->port[0].regs) {
		err = -EIO;
		goto out_release_port0;
	}
	master = spi_alloc_master(&pdev->dev, 0);
	if (!master) {
		err = -ENOMEM;
		goto out_unmap_port0;
	}
	master->num_chipselect = 1;
	master->bus_num = 0;
	master->setup = vx855_spi_setup;
	master->transfer = vx855_spi_transfer;
	vspi->port[0].master = master;
	err = spi_register_master(master);
	if (err)
		goto out_free_master0;

	ctrlreg = readl(vspi->ctrl.regs + CTRL_REG_SPI1_CTRL);
	vspi->port[1].mmio_base = ctrlreg & 0xffffff00;
	dev_info(&pdev->dev, "SPI Bus 1 at 0x%x%s\n",
		 vspi->port[1].mmio_base,
		 ctrlreg & 1 ? " Enabled" :  "Disabled");
	vspi->port[1].mmio_len = VSPI1_MMIO_SIZE;

	if (!request_region(vspi->port[1].mmio_base, VSPI1_MMIO_SIZE,
			    VIASPI_NAME)) {
		dev_err(&pdev->dev, "Address 0x%x already in use\n",
			vspi->port[1].mmio_base);
#if 0
		err = -EBUSY;
		goto out_unmap_port0;
#endif
	}

	vspi->port[1].regs = ioremap(vspi->port[1].mmio_base,
				     VSPI1_MMIO_SIZE);
	if (!vspi->port[1].regs) {
		err = -EIO;
		goto out_release_port1;
	}

	master = spi_alloc_master(&pdev->dev, 0);
	if (!master) {
		err = -ENOMEM;
		goto out_unmap_port1;
	}
	master->num_chipselect = 1;
	master->bus_num = 1;
	master->setup = vx855_spi_setup;
	master->transfer = vx855_spi_transfer;
	vspi->port[1].master = master;
	err = spi_register_master(master);
	if (err)
		goto out_free_master1;

	return 0;

out_unreg_master1:
	spi_unregister_master(vspi->port[1].master);
out_free_master1:
	spi_master_put(vspi->port[1].master);
out_unmap_port1:
	iounmap(vspi->port[1].regs);
out_release_port1:
	release_region(vspi->port[1].mmio_base, VSPI1_MMIO_SIZE);
out_unreg_master0:
	spi_unregister_master(vspi->port[0].master);
out_free_master0:
	spi_master_put(vspi->port[0].master);
out_unmap_port0:
	iounmap(vspi->port[0].regs);
out_release_port0:
	release_region(vspi->port[0].mmio_base, VSPI0_MMIO_SIZE);
out_unmap_ctrl:
	iounmap(vspi->ctrl.regs);
out_release_ctrl:
	release_region(vspi->ctrl.mmio_base, VSPIC_MMIO_SIZE);
out_free:
	platform_set_drvdata(pdev, NULL);
	kfree(vspi);

	return err;
}

static int __exit via_spi_remove(struct platform_device *pdev)
{
	struct via_spi *vspi = platform_get_drvdata(pdev);

	spi_unregister_master(vspi->port[1].master);
	spi_master_put(vspi->port[1].master);
	iounmap(vspi->port[1].regs);
	release_region(vspi->port[1].mmio_base, VSPI1_MMIO_SIZE);

	spi_unregister_master(vspi->port[0].master);
	spi_master_put(vspi->port[0].master);
	iounmap(vspi->port[0].regs);
	release_region(vspi->port[0].mmio_base, VSPI0_MMIO_SIZE);

	iounmap(vspi->ctrl.regs);
	release_region(vspi->ctrl.mmio_base, VSPIC_MMIO_SIZE);
	platform_set_drvdata(pdev, NULL);
	kfree(vspi);

	return 0;
}

static struct platform_driver via_spi_driver = {
	.driver = {
		.name		= VIASPI_NAME,
	},
	.probe		= via_spi_probe,
	.remove		= via_spi_remove,
};

static int __init via_spi_init(void)
{
	return platform_driver_register(&via_spi_driver);
}

static void __exit via_spi_exit(void)
{
	platform_driver_unregister(&via_spi_driver);
}

module_init(via_spi_init);
module_exit(via_spi_exit);

MODULE_DESCRIPTION("Via VX855 Chipset SPI Driver");
MODULE_AUTHOR("Harald Welte <HaraldWelte@viatech.com>");
MODULE_LICENSE("GPL");
