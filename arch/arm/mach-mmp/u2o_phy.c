/*
 * Copyright (C) 2009-2010 Marvell International Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/io.h>
#include <linux/delay.h>

#define UTMI_CTRL			0x04
#define  UTMI_CTRL_USB_CLK_EN			(1 << 31)
#define  UTMI_CTRL_INPKT_DELAY_SOF_SHIFT	28
#define  UTMI_CTRL_RXBUF_PDWN			(1 << 24)
#define  UTMI_CTRL_PU_REF_SHIFT			20
#define  UTMI_CTRL_TXBUF_PDWN			(1 << 11)
#define  UTMI_CTRL_PLL_PWR_UP_SHIFT		1
#define  UTMI_CTRL_PWR_UP_SHIFT			0

#define UTMI_PLL			0x08
#define  UTMI_PLL_PLLCALI12_SHIFT		29
#define  UTMI_PLL_PLLCALI12_MASK		(3 << 29)
#define  UTMI_PLL_PLLVDD18_SHIFT		27
#define  UTMI_PLL_PLLVDD18_MASK			(3 << 27)
#define  UTMI_PLL_PLLVDD12_SHIFT		25
#define  UTMI_PLL_PLLVDD12_MASK			(3 << 25)
#define  UTMI_PLL_PLL_READY			0x00800000
#define  UTMI_PLL_VCOCAL_START			0x00200000
#define  UTMI_PLL_KVCO_SHIFT			15
#define  UTMI_PLL_KVCO_MASK			0x00031000
#define  UTMI_PLL_ICP_SHIFT			12
#define  UTMI_PLL_ICP_MASK			0x00007000
#define  UTMI_PLL_FBDIV_SHIFT			4
#define  UTMI_PLL_FBDIV_MASK			0x00000FF0
#define  UTMI_PLL_REFDIV_SHIFT			0
#define  UTMI_PLL_REFDIV_MASK			0x0000000F

#define UTMI_TX				0xc
#define  UTMI_TX_TXVDD12_SHIFT			22
#define  UTMI_TX_TXVDD12_MASK			(3 << 22)
#define  UTMI_TX_CK60_PHSEL_SHIFT		17
#define  UTMI_TX_CK60_PHSEL_MASK		(15 << 17)
#define  UTMI_TX_IMPCAL_VTH_SHIFT		14
#define  UTMI_TX_IMPCAL_VTH_MASK		(7 << 14)
#define  UTMI_TX_REG_RCAL_START			0x00001000

#define UTMI_RX				0x10
#define  UTMI_RX_SQ_LENGTH_SHIFT		15
#define  UTMI_RX_SQ_LENGTH_MASK			(3 << 15)
#define  UTMI_RX_SQ_THRESH_SHIFT		4
#define  UTMI_RX_SQ_THRESH_MASK			(15 << 4)


static unsigned u2o_get(u32 base, unsigned offset)
{
	return readl(base + offset);
}

static void u2o_set(u32 base, unsigned offset, unsigned value)
{
	volatile unsigned int reg;

	reg = readl(base + offset);
	reg |= value;
	writel(reg, base + offset);
	__raw_readl(base + offset);

}

static void u2o_clear(u32 base, unsigned offset, unsigned value)
{
	volatile unsigned int reg;

	reg = readl(base + offset);
	reg &= ~value;
	writel(reg, base + offset);
	__raw_readl(base + offset);
}

static void u2o_write(u32 base, unsigned offset, unsigned value)
{
	writel(value, base + offset);
	__raw_readl(base + offset);
}

int u2o_phy_init(u32 base)
{
	int count;

	printk(KERN_INFO "u2o_phy_init\n");

	/* Initialize the USB PHY power */
	u2o_set(base, UTMI_CTRL, (1 << UTMI_CTRL_INPKT_DELAY_SOF_SHIFT)
		| (1 << UTMI_CTRL_PU_REF_SHIFT));

	/* enable clock & transceiver */
	/* ACCR1 = ACCR1 | ACCR1_PU_OTG | ACCR1_PU_PLL | ACCR1_PU; */
	u2o_set(base, UTMI_CTRL, 1 << 27);
	u2o_set(base, UTMI_CTRL, 1 << UTMI_CTRL_PLL_PWR_UP_SHIFT);
	u2o_set(base, UTMI_CTRL, 1 << UTMI_CTRL_PWR_UP_SHIFT);
	
	/* UTMI_PLL settings */
	u2o_clear(base, UTMI_PLL, UTMI_PLL_PLLVDD18_MASK
		| UTMI_PLL_PLLVDD12_MASK | UTMI_PLL_PLLCALI12_MASK
		| UTMI_PLL_FBDIV_MASK | UTMI_PLL_REFDIV_MASK
		| UTMI_PLL_ICP_MASK | UTMI_PLL_KVCO_MASK);

	u2o_set(base, UTMI_PLL, 0xee<<UTMI_PLL_FBDIV_SHIFT
		| 0xb<<UTMI_PLL_REFDIV_SHIFT | 3<<UTMI_PLL_PLLVDD18_SHIFT
		| 3<<UTMI_PLL_PLLVDD12_SHIFT | 3<<UTMI_PLL_PLLCALI12_SHIFT
		| 2<<UTMI_PLL_ICP_SHIFT | 3<<UTMI_PLL_KVCO_SHIFT);

	/* UTMI_TX */
	u2o_clear(base, UTMI_TX, UTMI_TX_TXVDD12_MASK
		| UTMI_TX_CK60_PHSEL_MASK | UTMI_TX_IMPCAL_VTH_MASK);
	u2o_set(base, UTMI_TX, 3<<UTMI_TX_TXVDD12_SHIFT
		| 4<<UTMI_TX_CK60_PHSEL_SHIFT | 5<<UTMI_TX_IMPCAL_VTH_SHIFT);

	/* UTMI_RX */
	u2o_clear(base, UTMI_RX, UTMI_RX_SQ_THRESH_MASK
		| UTMI_RX_SQ_LENGTH_MASK);
	u2o_set(base, UTMI_RX, 0xa<<UTMI_RX_SQ_THRESH_SHIFT
		| 2<<UTMI_RX_SQ_LENGTH_SHIFT);

	/* calibrate */
	count = 10000;
	while(((u2o_get(base, UTMI_PLL) & UTMI_PLL_PLL_READY)==0) && count--);
	if (count <= 0) printk("%s %d: calibrate timeout, UTMI_PLL %x\n", 
		__func__, __LINE__, u2o_get(base, UTMI_PLL));

	/* toggle UTMI_PLL_VCOCAL_START bit of UTMI_PLL */
	udelay(200);
	u2o_set(base, UTMI_PLL, UTMI_PLL_VCOCAL_START);
	udelay(40);
	u2o_clear(base, UTMI_PLL, UTMI_PLL_VCOCAL_START);

	/* toggle UTMI_TX_REG_RCAL_START bit of UTMI_TX */
	udelay(200);
	u2o_set(base, UTMI_TX, UTMI_TX_REG_RCAL_START);
	udelay(40);
	u2o_clear(base, UTMI_TX, UTMI_TX_REG_RCAL_START);
	udelay(200);

	/* make sure phy is ready */
	count = 1000;
	while(((u2o_get(base, UTMI_PLL) & UTMI_PLL_PLL_READY)==0) && count--);
	if (count <= 0) printk("%s %d: calibrate timeout, UTMI_PLL %x\n",
		__func__, __LINE__, u2o_get(base, UTMI_PLL));

	return 0;
}

int u2o_phy_deinit(u32 base)
{
	u2o_clear(base, UTMI_CTRL, UTMI_CTRL_RXBUF_PDWN);
	u2o_clear(base, UTMI_CTRL, UTMI_CTRL_TXBUF_PDWN);
	u2o_clear(base, UTMI_CTRL, UTMI_CTRL_USB_CLK_EN);
	u2o_clear(base, UTMI_CTRL, 1 << UTMI_CTRL_PWR_UP_SHIFT);
	u2o_clear(base, UTMI_CTRL, 1 << UTMI_CTRL_PLL_PWR_UP_SHIFT);

	return 0;
}
