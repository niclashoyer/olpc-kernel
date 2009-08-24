/*
 * Linux GPIOlib driver for the VIA VX855 integrated southbridge GPIO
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
#include <linux/gpio.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/pci.h>
#include <linux/io.h>

#include "vx855.h"

/* offset into pci config space indicating the 16bit register containing
 * the power management IO space base */
#define VX855_CFG_PMIO_OFFSET	0x88

/* ACPI I/O Space registers */
#define VX855_PMIO_ACPI		0x00
#define VX855_PMIO_ACPI_LEN	0x0b
/* Processor Power Management */
#define VX855_PMIO_PPM		0x10
#define VX855_PMIO_PPM_LEN	0x08
/* General Purpose Power Management */
#define VX855_PMIO_GPPM		0x20
#define VX855_PMIO_GPPM_LEN	0x33

#define VX855_PMIO_R_GPI	0x48
#define VX855_PMIO_R_GPO	0x4c

/* The VX855 south bridge has the following GPIO pins:
 *	GPI 0...13	General Purpose Input
 *	GPO 0...12	General Purpose Output
 *	GPIO 0...14	General Purpose I/O (Open-Drain)
 */

#define NR_VX855_GPI	14
#define NR_VX855_GPO	13
#define NR_VX855_GPIO	15

#define NR_VX855_GPInO	(NR_VX855_GPI + NR_VX855_GPO)
#define NR_VX855_GP	(NR_VX855_GPI + NR_VX855_GPO + NR_VX855_GPIO)

struct vx855_gpio {
	struct gpio_chip gpio;
	spinlock_t lock;
	u_int32_t io_base;
	struct vx855 *vx855;
};

/* resolve a GPIx into the corresponding bit position */
static inline u_int32_t gpi_i_bit(int i)
{
	if (i < 10)
		return (1 << i);
	else
		return (1 << (i + 14));
}

static inline u_int32_t gpo_o_bit(int i)
{
	if (i < 11)
		return (1 << i);
	else
		return (1 << (i + 14));
}

static inline u_int32_t gpio_i_bit(int i)
{
	if (i < 14)
		return (1 << (i + 10));
	else
		return (1 << (i + 14));
}

static inline u_int32_t read_pmio_reg(struct vx855_gpio *vg, u_int32_t reg)
{
	return inl(vg->io_base + (reg - VX855_PMIO_GPPM));
}

static inline void write_pmio_reg(struct vx855_gpio *vg, u_int32_t reg,
				  u_int32_t val)
{
	outl(val, vg->io_base + (reg - VX855_PMIO_GPPM));
}

static inline u_int32_t gpio_o_bit(int i)
{
	if (i < 14)
		return (1 << (i + 11));
	else
		return (1 << (i + 13));
}

/* Mapping betwee numeric GPIO ID and the actual GPIO hardware numbering:
 * 0..13	GPI 0..13
 * 14..26	GPO 0..12
 * 27..41	GPIO 0..14
 */

static int vx855gpio_direction_input(struct gpio_chip *gpio,
				     unsigned int nr)
{
	struct vx855_gpio *vg = container_of(gpio, struct vx855_gpio, gpio);
	unsigned long flags;
	u_int32_t reg_out;

	/* Real GPI bits are always in input direction */
	if (nr < NR_VX855_GPI)
		return 0;

	/* Real GPO bits cannot be put in output direction */
	if (nr < NR_VX855_GPInO)
		return -EINVAL;

	/* Open Drain GPIO have to be set to one */
	spin_lock_irqsave(&vg->lock, flags);
	reg_out = read_pmio_reg(vg, VX855_PMIO_R_GPO);
	reg_out |= gpio_o_bit(nr - NR_VX855_GPInO);
	write_pmio_reg(vg, VX855_PMIO_R_GPO, reg_out);
	spin_unlock_irqrestore(&vg->lock, flags);

	return 0;
}

static int vx855gpio_get(struct gpio_chip *gpio, unsigned int nr)
{
	struct vx855_gpio *vg = container_of(gpio, struct vx855_gpio, gpio);
	unsigned long flags;
	u_int32_t reg_in;
	int ret = 0;

	spin_lock_irqsave(&vg->lock, flags);
	if (nr < NR_VX855_GPI) {
		reg_in = read_pmio_reg(vg, VX855_PMIO_R_GPI);
		if (reg_in & gpi_i_bit(nr))
			ret = 1;
	} else if (nr < NR_VX855_GPInO) {
		/* GPO don't have an input bit, we need to read it
		 * back from the output register */
		reg_in = read_pmio_reg(vg, VX855_PMIO_R_GPO);
		if (reg_in & gpo_o_bit(nr - NR_VX855_GPI))
			ret = 1;
	} else {
		reg_in = read_pmio_reg(vg, VX855_PMIO_R_GPI);
		if (reg_in & gpio_i_bit(nr - NR_VX855_GPInO))
			ret = 1;
	}
	spin_unlock_irqrestore(&vg->lock, flags);

	return ret;
}

static void vx855gpio_set(struct gpio_chip *gpio, unsigned int nr,
			  int val)
{
	struct vx855_gpio *vg = container_of(gpio, struct vx855_gpio, gpio);
	unsigned long flags;
	u_int32_t reg_out;

	/* True GPI cannot be switched to output mode */
	if (nr < NR_VX855_GPI)
		return;

	spin_lock_irqsave(&vg->lock, flags);
	reg_out = read_pmio_reg(vg, VX855_PMIO_R_GPO);
	if (nr < NR_VX855_GPInO) {
		if (val)
			reg_out |= gpo_o_bit(nr - NR_VX855_GPI);
		else
			reg_out &= ~gpo_o_bit(nr - NR_VX855_GPI);
	} else {
		if (val)
			reg_out |= gpio_o_bit(nr - NR_VX855_GPInO);
		else
			reg_out &= ~gpio_o_bit(nr - NR_VX855_GPInO);
	}
	write_pmio_reg(vg, VX855_PMIO_R_GPO, reg_out);
	spin_unlock_irqrestore(&vg->lock, flags);
}

static int vx855gpio_direction_output(struct gpio_chip *gpio,
				      unsigned int nr, int val)
{
	/* True GPI cannot be switched to output mode */
	if (nr < NR_VX855_GPI)
		return -EINVAL;

	/* True GPO don't need to be switched to output mode,
	 * and GPIO are open-drain, i.e. also need no switching,
	 * so all we do is set the level */
	vx855gpio_set(gpio, nr, val);
	
	return 0;
}

static char *vx855gpio_names[NR_VX855_GP] = {
	"VX855_GPI0", "VX855_GPI1", "VX855_GPI2", "VX855_GPI3", "VX855_GPI4",
	"VX855_GPI5", "VX855_GPI6", "VX855_GPI7", "VX855_GPI8", "VX855_GPI9",
	"VX855_GPI10", "VX855_GPI11", "VX855_GPI12", "VX855_GPI13",
	"VX855_GPO0", "VX855_GPO1", "VX855_GPO2", "VX855_GPO3", "VX855_GPO4",
	"VX855_GPO5", "VX855_GPO6", "VX855_GPO7", "VX855_GPO8", "VX855_GPO9",
	"VX855_GPO10", "VX855_GPO11", "VX855_GPO12",
	"VX855_GPIO0", "VX855_GPIO1", "VX855_GPIO2", "VX855_GPIO3",
	"VX855_GPIO4", "VX855_GPIO5", "VX855_GPIO6", "VX855_GPIO7",
	"VX855_GPIO8", "VX855_GPIO9", "VX855_GPIO10", "VX855_GPIO11",
	"VX855_GPIO12", "VX855_GPIO13", "VX855_GPIO14"
};

static void vx855gpio_gpio_setup(struct vx855_gpio *vg)
{
	struct gpio_chip *c = &vg->gpio;

	c->label = "VX855 South Bridge";
	c->owner = THIS_MODULE;
	c->direction_input = vx855gpio_direction_input;
	c->direction_output = vx855gpio_direction_output;
	c->get = vx855gpio_get;
	c->set = vx855gpio_set;
	c->dbg_show = NULL;
	c->base = 0;
	c->ngpio = NR_VX855_GP;
	c->can_sleep = 0;
	c->names = vx855gpio_names;
}

static __devinit int vx855gpio_probe(struct platform_device *pdev)
{
	struct vx855_gpio *vg;
	struct vx855_subdev_pdata *pdata = pdev->dev.platform_data;
	u_int16_t io_offset;
	int ret;

	vg = kzalloc(sizeof(*vg), GFP_KERNEL);
	if (!vg)
		return -ENOMEM;

	vg->vx855 = pdata->vx855;
	platform_set_drvdata(pdev, vg);

	ret = pci_read_config_word(vg->vx855->pdev,
				   VX855_CFG_PMIO_OFFSET, &io_offset);
	if (ret) {
		ret = -EIO;
		goto out_free;
	}

	if (!io_offset) {
		dev_warn(&pdev->dev, "BIOS did not assign PMIO base offset?!?\n");
		ret = -ENODEV;
		goto out_free;
	}

	/* mask out the lowest seven bits, as they are always zero */
	io_offset &= 0xff80;
	io_offset += VX855_PMIO_GPPM;

	dev_info(&pdev->dev, "found VX855 PMIO at base 0x%x\n", io_offset);

	vg->io_base = io_offset;
	spin_lock_init(&vg->lock);

	/* Typically the ACPI code will already have requested this
	 * region, so we have to skip requesting it.  If you run a
	 * system without ACPI, you should enable VX855GPIO_REQUEST_REGION */
#ifdef VX855GPIO_REQUEST_REGION
	if (!request_region(io_offset, VX855_PMIO_GPPM_LEN,
			    "vx855-gpio")) {
		dev_err(&pdev->dev, "I/O resource busy\n");
		ret = -EBUSY;
		goto out_free;
	}
#endif
	vx855gpio_gpio_setup(vg);

	ret = gpiochip_add(&vg->gpio);
	if (ret) {
		dev_err(&pdev->dev, "failed to register GPIOs\n");
		goto out_release;
	}

	return 0;

out_release:
#ifdef VX855GPIO_REQUEST_REGION
	release_region(io_offset, VX855_PMIO_GPPM_LEN);
#endif
out_free:
	platform_set_drvdata(pdev, NULL);
	kfree(vg);
	return ret;
}

static int __devexit vx855gpio_remove(struct platform_device *pdev)
{
	struct vx855_gpio *vg = platform_get_drvdata(pdev);

	gpiochip_remove(&vg->gpio);
#ifdef VX855GPIO_REQUEST_REGION
	release_region(vg->mmio_phys, VX855_PMIO_GPPM_LEN);
#endif
	platform_set_drvdata(pdev, NULL);
	kfree(vg);

	return 0;
}

static struct platform_driver vx855gpio_driver = {
	.driver = {
		.name		= "vx855-gpio",
	},
	.probe		= vx855gpio_probe,
	.remove		= vx855gpio_remove,
};

static int vx855gpio_init(void)
{
	return platform_driver_register(&vx855gpio_driver);
}
module_init(vx855gpio_init);

static void vx855gpio_exit(void)
{
	platform_driver_unregister(&vx855gpio_driver);
}
module_exit(vx855gpio_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Harald Welte <HaraldWelte@viatech.com>");
MODULE_DESCRIPTION("GPIO driver for the VIA VX855 chipset");
