/*
 * Copyright (c) 2000-2002 by Dima Epshtein
 * Copyright (C) 2009-2010 Marvell International Ltd.
 * 
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

/* #define DRIVER_AUTHOR "Dima Epshtein" */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/gpio.h>
#include <linux/platform_device.h>
#include <plat/pxa_u2o.h>
#include <linux/clk.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/of_gpio.h>

#ifdef NEEDED_ANYMORE
#define U2xUSBCMD		0x140

#define U2xUSBSTS		0x144

#define U2xPORTSC		0x184

#define U2xOTGSC		0x1A4
#define  U2xOTGSC_IDPU		 0x00000020

#define U2xUSBMODE		0x1A8
#define  U2xUSBMODE_CM_MASK	 (3 << 0)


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
#endif

static void pxa9xx_u2o_host_enable(struct ehci_hcd *ehci)
{
	unsigned base;

	base = (unsigned)(&ehci->regs->command) & 0xfffff000;

	/* Turn off IDPU bit of U2xOTGSC - we are not in OTG mode */
	u2o_set(base, U2xOTGSC, U2xOTGSC_IDPU);

	/* Set hardware to Host Mode */
	u2o_set(base, U2xUSBMODE, U2xUSBMODE_CM_MASK);

	pr_debug("%s: PORTSC 0x%x USBMODE 0x%x USBSTS 0x%x USBCMD 0x%x\n",
		__func__, u2o_get(base, U2xPORTSC), u2o_get(base, U2xUSBMODE),
		u2o_get(base, U2xUSBSTS), u2o_get(base, U2xUSBCMD));
}

static int pxa9xx_ehci_setup(struct usb_hcd *hcd)
{
	struct ehci_hcd	*ehci = hcd_to_ehci(hcd);
	int		retval;

	pxa9xx_u2o_host_enable(ehci);

	retval = ehci_halt(ehci);
	if (retval) {
		printk("ehci_halt failed %d\n", retval);
		return retval;
	}

	/*
	 * data structure init
	 */
	retval = ehci_init(hcd);
	if (retval) {
		printk("ehci_init failed %d\n", retval);
		return retval;
	}

	hcd->has_tt = 1;
	ehci->sbrn = 0x20;

	retval = ehci_reset(ehci);
	if (retval) {
		printk("ehci_reset failed %d\n", retval);
		return retval;
	}

	return retval;
}

static irqreturn_t pxa9xx_ehci_irq (struct usb_hcd *hcd)
{
	return ehci_irq(hcd);
}

struct pxa9xxx_ehci_hcd {
	struct ehci_hcd ehci_hcd;
	u8 port_speed;
	int hub_reset_gpio;
};

static const struct hc_driver pxa_u2o_ehci_hc_driver = {
	.description = hcd_name,
	.product_desc = "pxa9xx ehci",
	.hcd_priv_size = sizeof(struct pxa9xxx_ehci_hcd),

	/*
	 * generic hardware linkage
	 */
	.irq = pxa9xx_ehci_irq,
	.flags = HCD_MEMORY | HCD_USB2,

	/*
	 * basic lifecycle operations
	 */
	.reset = pxa9xx_ehci_setup,
	.start = ehci_run,
	.stop = ehci_stop,
	.shutdown = ehci_shutdown,

	/*
	 * managing i/o requests and associated device resources
	 */
	.urb_enqueue = ehci_urb_enqueue,
	.urb_dequeue = ehci_urb_dequeue,
	.endpoint_disable = ehci_endpoint_disable,

	/*
	 * scheduling support
	 */
	.get_frame_number = ehci_get_frame,

	/*
	 * root hub support
	 */
	.hub_status_data = ehci_hub_status_data,
	.hub_control = ehci_hub_control,
	.bus_suspend = ehci_bus_suspend,
	.bus_resume = ehci_bus_resume,

	.clear_tt_buffer_complete = ehci_clear_tt_buffer_complete,
};

static u64 pxa9xx_ehci_dma_mask = DMA_BIT_MASK(32);

static int pxa9xx_ehci_probe(struct platform_device *pdev)
{
	struct device 		*dev = &pdev->dev;
	struct device_node	*np = dev->of_node;
	struct usb_hcd		*hcd;
	struct ehci_hcd		*ehci;
	struct pxa9xxx_ehci_hcd *pxa_ehci;
	int 			irq, retval;
	void __iomem 		*regbase;
	struct resource		*res;
	struct clk 		*clk;

	if (usb_disabled())
		return -ENODEV;

        /* Right now device-tree probed devices don't get dma_mask set.
         * Since shared usb code relies on it, set it here for now.
         * Once we have dma capability bindings this can go away.
         */
	if (!pdev->dev.dma_mask)
		pdev->dev.dma_mask = &pxa9xx_ehci_dma_mask;

	hcd = usb_create_hcd(&pxa_u2o_ehci_hc_driver, dev, "pxa9xx ehci");
	if (!hcd) {
		printk(KERN_ERR "pxa9xx ehci: create_hcd failed\n");
		return -ENOMEM;
	}

	ehci = hcd_to_ehci(hcd);
	pxa_ehci = container_of(ehci, struct pxa9xxx_ehci_hcd, ehci_hcd);

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "u2o");
	if (!res) {
		printk(KERN_ERR "Cannot get u2o IORESOURCE_MEM\n");
		return -ENOMEM;
	}

	regbase = ioremap_nocache(res->start, res->end - res->start + 1);
	if (!regbase) {
		printk(KERN_ERR "Cannot get regbase 0x%p\n", regbase);
		return -ENOMEM;
	}

	irq = platform_get_irq(pdev, 0);
	if (!irq) {
		printk(KERN_ERR "Cannot get irq %x\n", irq);
		retval = -ENODEV;
		goto err1;
	}

	pxa_ehci->hub_reset_gpio = of_get_named_gpio(np, "usb-hub-reset-gpios", 0);

	hcd->rsrc_start = res->start;
	hcd->rsrc_len = 0x1ff;
	hcd->regs = (void __iomem*)(((unsigned)regbase | 0x100));
	hcd->irq = (unsigned int)irq;

	if (!hcd->regs) {
		pr_debug("ioremap failed");
		retval = -ENOMEM;
		goto err2;
	}

	hcd->self.controller = dev;
	hcd->self.bus_name = kobject_name(&dev->kobj);
	hcd->product_desc ="pxa9xx ehci";

//	clk_enable(clk_get(NULL, "USBCLK"));

	/*
	 * registers start at offset
	 */
	ehci->caps = hcd->regs;
	ehci->regs = hcd->regs +
		HC_LENGTH(ehci, ehci_readl(ehci, &ehci->caps->hc_capbase));

	/*
	 * cache this readonly data; minimize chip reads
	 */
	ehci->hcs_params = ehci_readl(ehci, &ehci->caps->hcs_params);

	/* xcvr_init(); */
	retval = usb_add_hcd(hcd, hcd->irq, IRQF_DISABLED | IRQF_SHARED);
	if (retval < 0) {
		printk(KERN_ERR "pxa9xx_ehci: usb_add_hcd failed.\n");
		goto err2;
	}

	platform_set_drvdata(pdev, ehci);
//	clk_disable(clk_get(NULL, "USBCLK"));

	/* usb power toggle gpio */
	if (pxa_ehci->hub_reset_gpio >= 0) {
		gpio_request(pxa_ehci->hub_reset_gpio, "pxau2o-ehci");
		gpio_direction_output(pxa_ehci->hub_reset_gpio, 1);
	}

 	clk = clk_get(dev, "USBPHYCLK");
	if (IS_ERR(clk))
		printk(KERN_ERR "pxa9xx_ehci: can't find USBPHYCLK\n");
	else
 		clk_enable(clk);

	return 0;

err2:
	release_mem_region(hcd->rsrc_start, hcd->rsrc_len);
err1:
	usb_put_hcd(hcd);
	printk(KERN_ERR "pxa9xx ehci: init error, %d\n", retval);
	return retval;	
}

static int pxa9xx_ehci_remove(struct platform_device *pdev)
{
	struct device 		*dev = &pdev->dev;
	struct ehci_hcd		*ehci = platform_get_drvdata(pdev);
	struct pxa9xxx_ehci_hcd *pxa_ehci = container_of(ehci, struct pxa9xxx_ehci_hcd, ehci_hcd);
	struct usb_hcd		*hcd = ehci_to_hcd(ehci);
	struct clk *clk;

	if (HC_IS_RUNNING(hcd->state))
		hcd->state = HC_STATE_QUIESCING;

	if (pxa_ehci->hub_reset_gpio >= 0)
		gpio_free(pxa_ehci->hub_reset_gpio );

 	clk = clk_get(dev, "USBPHYCLK");
	if (!IS_ERR(clk))
 		clk_disable(clk);

	usb_disconnect(&hcd->self.root_hub);
	hcd->driver->stop (hcd);
	
	usb_remove_hcd(hcd);
	iounmap(hcd->regs);
	release_mem_region(hcd->rsrc_start, hcd->rsrc_len);
	usb_put_hcd(hcd);
	return 0;
}

static void pxa9xx_ehci_shutdown(struct platform_device *pdev)
{
	struct ehci_hcd *ehci = platform_get_drvdata(pdev);
	struct usb_hcd *hcd = ehci_to_hcd(ehci);

	if (hcd->driver->shutdown)
		hcd->driver->shutdown(hcd);
}

static int pxa9xx_driver_suspend(struct platform_device *pdev,
		pm_message_t message)
{
	struct ehci_hcd *ehci = platform_get_drvdata(pdev);
	struct pxa9xxx_ehci_hcd *pxa_ehci = container_of(ehci, struct pxa9xxx_ehci_hcd, ehci_hcd);
	struct device *dev = &pdev->dev;
	struct usb_hcd *hcd = ehci_to_hcd(ehci);
	struct ehci_regs __iomem *hc_reg = ehci->regs;
	struct clk *clk;
	unsigned long flags;

	/* TODO: core platform code should pass up callback hooks for
	 * things like resetting power (via gpio) */

	spin_lock_irqsave(&ehci->lock, flags);
	pxa_ehci->port_speed = (ehci_readl(ehci, &hc_reg->port_status[0]) >> 26) & 0x3;
	ehci_halt(ehci);
	clear_bit(HCD_FLAG_HW_ACCESSIBLE, &hcd->flags);
	spin_unlock_irqrestore(&ehci->lock, flags);

 	clk = clk_get(dev, "USBPHYCLK");
	if (!IS_ERR(clk))
 		clk_disable(clk);

	if (pxa_ehci->hub_reset_gpio >= 0)
		gpio_set_value(pxa_ehci->hub_reset_gpio , 0);

	/*
	 * Graphics Clock depends upon this; allow lower level platform
	 * code to handle clocks.
	 * clk_disable(clk_get(NULL, "USBCLK"));
	 */

	return 0;
}

static int pxa9xx_driver_resume(struct platform_device *pdev)
{
	struct ehci_hcd *ehci = platform_get_drvdata(pdev);
	struct pxa9xxx_ehci_hcd *pxa_ehci = container_of(ehci, struct pxa9xxx_ehci_hcd, ehci_hcd);
	struct device *dev = &pdev->dev;
	struct usb_hcd *hcd = ehci_to_hcd(ehci);
	struct ehci_regs __iomem *hc_reg = ehci->regs;
	struct clk *clk;
	u32 val;

	/*
	 * Clock will have been enabled already by the time we get here.
	 * clk_enable(clk_get(NULL, "USBCLK"));
	 */

	/* toggle usb power */
	if (pxa_ehci->hub_reset_gpio >= 0) {
		gpio_set_value(pxa_ehci->hub_reset_gpio , 0);
		msleep(10);
		gpio_set_value(pxa_ehci->hub_reset_gpio , 1);
	}

	/* handle phy init */
 	clk = clk_get(dev, "USBPHYCLK");
	if (!IS_ERR(clk))
 		clk_enable(clk);

	set_bit(HCD_FLAG_HW_ACCESSIBLE, &hcd->flags);
	pxa9xx_u2o_host_enable(ehci);

	/* XXX: Enable host mode? */
	// tdi_reset(ehci);

	/* Enable USB Port Power */
	val = ehci_readl(ehci, &hc_reg->port_status[0]);
	val |= PORT_POWER;
	ehci_writel(ehci, val, &hc_reg->port_status[0]);
	udelay(20);

	/*
	 * Full speed (0) = 6<<16
	 * Low speed (1) = 7<<16
	 * High speed (2) = 5<<16
	 */
	if (pxa_ehci->port_speed >= 0x3)
		return 0;	/* invalid/unknown value */
	else if (pxa_ehci->port_speed == 0x2)
		pxa_ehci->port_speed = 5;
	else
		pxa_ehci->port_speed += 6;

	/* Force USB controller to port_speed before suspend */
	if (!ehci_readl(ehci, &hc_reg->async_next)) {
		val = ehci_readl(ehci, &hc_reg->port_status[0]);
		val &= ~(0xf << 16);
		val |= pxa_ehci->port_speed << 16;
		ehci_writel(ehci, val, &hc_reg->port_status[0]);
		udelay(20);
		/* Disable Test Mode */
		val = ehci_readl(ehci, &hc_reg->port_status[0]);
		val &= ~(0xf << 16);
		ehci_writel(ehci, val, &hc_reg->port_status[0]);
		udelay(20);
	}

	/* Wait for PORT_CONNECT assert */
	if (handshake(ehci, &hc_reg->port_status[0],
			PORT_CONNECT, PORT_CONNECT, 5000)) {
		pr_err("%s:waiting for PORT_CONNECT timeout!\n", __func__);
		return 0;
	}
	/* Wait for PORT_PE assert */
	if (handshake(ehci, &hc_reg->port_status[0],
			PORT_PE, PORT_PE, 5000)) {
		pr_err("%s:waiting for PORT_PE timeout!\n", __func__);
		return 0;
	}

	/* Port change detect */
	val = ehci_readl(ehci, &hc_reg->status);
	val |= STS_PCD;
	ehci_writel(ehci, val, &hc_reg->status);

	/* Place USB Controller in Suspend Mode,
	 * will resume later */
	val = ehci_readl(ehci, &hc_reg->port_status[0]);
	if ((val & PORT_POWER) && (val & PORT_PE)) {
		val |= PORT_SUSPEND;
		ehci_writel(ehci, val, &hc_reg->port_status[0]);
		/* Wait for PORT_SUSPEND assert */
		if (handshake(ehci, &hc_reg->port_status[0],
				PORT_SUSPEND, PORT_SUSPEND, 5000)) {
			pr_err("%s:waiting for PORT_SUSPEND timeout!\n",
					__func__);
			return 0;
		}
	}

	//tegra_ehci_restart(hcd);
	return 0;
}

MODULE_ALIAS("pxau2o-ehci");

static struct of_device_id ehci_mv_dt_id_table[] = {
	{ .compatible = "marvell,pxau2o-ehci", },
	{ .name = "pxau2o-ehci", },
	{}
};
MODULE_DEVICE_TABLE(of, ehci_mv_dt_id_table);

static struct platform_driver pxa_u2o_ehci_driver = {
	.probe = pxa9xx_ehci_probe,
	.remove = pxa9xx_ehci_remove,
	.shutdown = pxa9xx_ehci_shutdown,
	.suspend = pxa9xx_driver_suspend,
	.resume = pxa9xx_driver_resume,
	.driver = {
		.name = "pxau2o-ehci",
		.of_match_table = ehci_mv_dt_id_table,
		.bus = &platform_bus_type
	}
};
