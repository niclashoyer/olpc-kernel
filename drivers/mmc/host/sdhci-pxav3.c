/*
 * Copyright (C) 2010 Marvell International Ltd.
 *		Zhangfei Gao <zhangfei.gao@marvell.com>
 *		Kevin Wang <dwang4@marvell.com>
 *		Mingwei Wang <mwwang@marvell.com>
 *		Philip Rakity <prakity@marvell.com>
 *		Mark Brown <markb@marvell.com>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */
#include <linux/err.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/mmc/card.h>
#include <linux/mmc/host.h>
#include <linux/platform_data/pxa_sdhci.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <mach/mfp.h>

#include "sdhci.h"
#include "sdhci-pltfm.h"

#define WLAN_1BIT_MODE_PIN 39
#define WLAN_FALLBACK_MODE_PIN 35

int use_wol_fallback;
EXPORT_SYMBOL(use_wol_fallback);
static int use_wol_fallback_setup(char *str)
{
	use_wol_fallback = 1;
	return 1;
}
__setup("use-wol-fallback", use_wol_fallback_setup);


#define SD_CLOCK_BURST_SIZE_SETUP		0x10A
#define SDCLK_SEL	0x100
#define SDCLK_DELAY_SHIFT	9
#define SDCLK_DELAY_MASK	0x1f

#define SD_CFG_FIFO_PARAM       0x100
#define SDCFG_GEN_PAD_CLK_ON	(1<<6)
#define SDCFG_GEN_PAD_CLK_CNT_MASK	0xFF
#define SDCFG_GEN_PAD_CLK_CNT_SHIFT	24

#define SD_SPI_MODE          0x108
#define SD_CE_ATA_1          0x10C

#define SD_CE_ATA_2          0x10E
#define SDCE_MISC_INT		(1<<2)
#define SDCE_MISC_INT_EN	(1<<1)

static void pxav3_set_private_registers(struct sdhci_host *host, u8 mask)
{
	struct platform_device *pdev = to_platform_device(mmc_dev(host->mmc));
	struct sdhci_pxa_platdata *pdata = pdev->dev.platform_data;

	if (mask == SDHCI_RESET_ALL) {
		/*
		 * tune timing of read data/command when crc error happen
		 * no performance impact
		 */
		if (pdata && 0 != pdata->clk_delay_cycles) {
			u16 tmp;

			tmp = readw(host->ioaddr + SD_CLOCK_BURST_SIZE_SETUP);
			tmp |= (pdata->clk_delay_cycles & SDCLK_DELAY_MASK)
				<< SDCLK_DELAY_SHIFT;
			tmp |= SDCLK_SEL;
			writew(tmp, host->ioaddr + SD_CLOCK_BURST_SIZE_SETUP);
		}
	}
}

#define MAX_WAIT_COUNT 5
static void pxav3_gen_init_74_clocks(struct sdhci_host *host, u8 power_mode)
{
	struct sdhci_pltfm_host *pltfm_host = sdhci_priv(host);
	struct sdhci_pxa *pxa = pltfm_host->priv;
	u16 tmp;
	int count;

	if (pxa->power_mode == MMC_POWER_UP
			&& power_mode == MMC_POWER_ON) {

		dev_dbg(mmc_dev(host->mmc),
				"%s: slot->power_mode = %d,"
				"ios->power_mode = %d\n",
				__func__,
				pxa->power_mode,
				power_mode);

		/* set we want notice of when 74 clocks are sent */
		tmp = readw(host->ioaddr + SD_CE_ATA_2);
		tmp |= SDCE_MISC_INT_EN;
		writew(tmp, host->ioaddr + SD_CE_ATA_2);

		/* start sending the 74 clocks */
		tmp = readw(host->ioaddr + SD_CFG_FIFO_PARAM);
		tmp |= SDCFG_GEN_PAD_CLK_ON;
		writew(tmp, host->ioaddr + SD_CFG_FIFO_PARAM);

		/* slowest speed is about 100KHz or 10usec per clock */
		udelay(740);
		count = 0;

		while (count++ < MAX_WAIT_COUNT) {
			if ((readw(host->ioaddr + SD_CE_ATA_2)
						& SDCE_MISC_INT) == 0)
				break;
			udelay(10);
		}

		if (count == MAX_WAIT_COUNT)
			dev_warn(mmc_dev(host->mmc), "74 clock interrupt not cleared\n");

		/* clear the interrupt bit if posted */
		tmp = readw(host->ioaddr + SD_CE_ATA_2);
		tmp |= SDCE_MISC_INT;
		writew(tmp, host->ioaddr + SD_CE_ATA_2);
	}
	pxa->power_mode = power_mode;
}

static int pxav3_set_uhs_signaling(struct sdhci_host *host, unsigned int uhs)
{
	u16 ctrl_2;

	/*
	 * Set V18_EN -- UHS modes do not work without this.
	 * does not change signaling voltage
	 */
	ctrl_2 = sdhci_readw(host, SDHCI_HOST_CONTROL2);

	/* Select Bus Speed Mode for host */
	ctrl_2 &= ~SDHCI_CTRL_UHS_MASK;
	switch (uhs) {
	case MMC_TIMING_UHS_SDR12:
		ctrl_2 |= SDHCI_CTRL_UHS_SDR12;
		break;
	case MMC_TIMING_UHS_SDR25:
		ctrl_2 |= SDHCI_CTRL_UHS_SDR25;
		break;
	case MMC_TIMING_UHS_SDR50:
		ctrl_2 |= SDHCI_CTRL_UHS_SDR50 | SDHCI_CTRL_VDD_180;
		break;
	case MMC_TIMING_UHS_SDR104:
		ctrl_2 |= SDHCI_CTRL_UHS_SDR104 | SDHCI_CTRL_VDD_180;
		break;
	case MMC_TIMING_UHS_DDR50:
		ctrl_2 |= SDHCI_CTRL_UHS_DDR50 | SDHCI_CTRL_VDD_180;
		break;
	}

	sdhci_writew(host, ctrl_2, SDHCI_HOST_CONTROL2);
	dev_dbg(mmc_dev(host->mmc),
		"%s uhs = %d, ctrl_2 = %04X\n",
		__func__, uhs, ctrl_2);

	return 0;
}

static struct sdhci_ops pxav3_sdhci_ops = {
	.platform_reset_exit = pxav3_set_private_registers,
	.set_uhs_signaling = pxav3_set_uhs_signaling,
	.platform_send_init_74_clocks = pxav3_gen_init_74_clocks,
};

#ifdef CONFIG_OF
static const struct of_device_id sdhci_pxav3_of_match[] = {
	{
		.compatible = "mrvl,pxav3-mmc",
	},
	{},
};
MODULE_DEVICE_TABLE(of, sdhci_pxav3_of_match);

static struct sdhci_pxa_platdata *pxav3_get_mmc_pdata(struct device *dev)
{
	struct sdhci_pxa_platdata *pdata;
	struct device_node *np = dev->of_node;
	enum of_gpio_flags gpio_flags;
	u32 bus_width;
	u32 clk_delay_cycles;

	pdata = devm_kzalloc(dev, sizeof(*pdata), GFP_KERNEL);
	if (!pdata)
		return NULL;

	if (of_find_property(np, "non-removable", NULL))
		pdata->flags |= PXA_FLAG_CARD_PERMANENT;

	of_property_read_u32(np, "bus-width", &bus_width);
	if (bus_width == 8)
		pdata->flags |= PXA_FLAG_SD_8_BIT_CAPABLE_SLOT;

	of_property_read_u32(np, "mrvl,clk-delay-cycles", &clk_delay_cycles);
	if (clk_delay_cycles > 0)
		pdata->clk_delay_cycles = clk_delay_cycles;

	if (of_find_property(np, "broken-cd", NULL))
		pdata->flags |= PXA_FLAG_BROKEN_CD;

	if (of_find_property(np, "wp-inverted", NULL))
		pdata->quirks |= SDHCI_QUIRK_INVERTED_WRITE_PROTECT;

	pdata->ext_cd_gpio = of_get_named_gpio(np, "cd-gpios", 0);
	pdata->power_gpio = of_get_named_gpio_flags(np, "power-gpios", 0, &gpio_flags);
	if (gpio_flags == OF_GPIO_ACTIVE_LOW)
		pdata->power_gpio_invert = true;

	pdata->reset_gpio = of_get_named_gpio_flags(np, "reset-gpios", 0, &gpio_flags);
	if (gpio_flags == OF_GPIO_ACTIVE_LOW)
		pdata->reset_gpio_invert = true;

	pdata->power_mfp = pdata->power_gpio;

	return pdata;
}
#else
static inline struct sdhci_pxa_platdata *pxav3_get_mmc_pdata(struct device *dev)
{
	return NULL;
}
#endif

static void sdhci_pxav3_toggle_reset_gpio(struct device *dev)
{
	struct sdhci_host *host = dev_get_drvdata(dev);
	struct sdhci_pxa_platdata *pdata = dev_get_platdata(dev);

	if (gpio_is_valid(pdata->reset_gpio)) {
		gpio_direction_output(pdata->reset_gpio,
				     !pdata->reset_gpio_invert);
		udelay(10);
		gpio_set_value(pdata->reset_gpio, pdata->reset_gpio_invert);
		msleep(5);
		pr_info("%s: done resetting wlan\n", mmc_hostname(host->mmc));
	}
}

static irqreturn_t sdhci_wakeup_irq(int irq, void *dev_id)
{
	pr_err("sdhci_wakeup_irq\n");
	return IRQ_HANDLED;
}

static int __devinit sdhci_pxav3_probe(struct platform_device *pdev)
{
	struct sdhci_pltfm_host *pltfm_host;
	struct sdhci_pxa_platdata *pdata = pdev->dev.platform_data;
	struct device *dev = &pdev->dev;
	struct sdhci_host *host = NULL;
	struct sdhci_pxa *pxa = NULL;
	const struct of_device_id *match;

	int ret;
	struct clk *clk;

	pxa = kzalloc(sizeof(struct sdhci_pxa), GFP_KERNEL);
	if (!pxa)
		return -ENOMEM;

	host = sdhci_pltfm_init(pdev, NULL);
	if (IS_ERR(host)) {
		kfree(pxa);
		return PTR_ERR(host);
	}
	pltfm_host = sdhci_priv(host);
	pltfm_host->priv = pxa;

	clk = clk_get(dev, "PXA-SDHCLK");
	if (IS_ERR(clk)) {
		dev_err(dev, "failed to get io clock\n");
		ret = PTR_ERR(clk);
		goto err_clk_get;
	}
	pltfm_host->clk = clk;
	clk_enable(clk);

	host->quirks = SDHCI_QUIRK_BROKEN_TIMEOUT_VAL
		| SDHCI_QUIRK_NO_ENDATTR_IN_NOPDESC
		| SDHCI_QUIRK_32BIT_ADMA_SIZE;

	/* turn on KEEP_POWER for wifi */
	host->mmc->pm_caps |= MMC_PM_KEEP_POWER;
	host->mmc->pm_caps |= MMC_PM_WAKE_SDIO_IRQ;

	/* enable 1/8V DDR capable */
	host->mmc->caps |= MMC_CAP_1_8V_DDR;

	match = of_match_device(of_match_ptr(sdhci_pxav3_of_match), &pdev->dev);
	if (match)
		pdata = pxav3_get_mmc_pdata(dev);

	if (pdata) {
		if (pdata->flags & PXA_FLAG_CARD_PERMANENT) {
			/* on-chip device */
			host->quirks |= SDHCI_QUIRK_BROKEN_CARD_DETECTION;
			host->mmc->caps |= MMC_CAP_NONREMOVABLE;
		}
		if (pdata->flags & PXA_FLAG_BROKEN_CD)
			host->quirks |= SDHCI_QUIRK_BROKEN_CARD_DETECTION;

		pr_info("%s: FIXME: setting broken card detection quirk, remove this hack once the 'broken-cd' DT property is in-place.\n", mmc_hostname(host->mmc));
		host->quirks |= SDHCI_QUIRK_BROKEN_CARD_DETECTION;

		/* If slot design supports 8 bit data, indicate this to MMC. */
		if (pdata->flags & PXA_FLAG_SD_8_BIT_CAPABLE_SLOT)
			host->mmc->caps |= MMC_CAP_8_BIT_DATA;

		if (gpio_is_valid(pdata->power_gpio)) {
			ret = gpio_request(pdata->power_gpio, "sdhci_power");
			if (ret) {
				dev_err(mmc_dev(host->mmc),
					"failed to allocate power gpio\n");
				goto err_power_req;
			}
			gpio_direction_output(pdata->power_gpio,
					      !pdata->power_gpio_invert);
		}

		if (gpio_is_valid(pdata->reset_gpio)) {
			ret = gpio_request(pdata->reset_gpio, "sdhci_reset");
			if (ret) {
				dev_err(mmc_dev(host->mmc),
					"failed to allocate reset gpio\n");
				goto err_reset_req;
			}
		}

		if (gpio_is_valid(pdata->ext_cd_gpio)) {
			ret = gpio_request(pdata->ext_cd_gpio, "sdhci_cd");
			if (ret) {
				dev_err(mmc_dev(host->mmc),
					"failed to allocate cd gpio\n");
				goto err_cd_req;
			}
			gpio_direction_input(pdata->ext_cd_gpio);
/*
			ret = request_irq(gpio_to_irq(pdata->ext_cd_gpio), carddetect_irq,
					 IRQF_TRIGGER_FALLING | IRQF_TRIGGER_RISING,
					 mmc_hostname(host->mmc), host);
*/
			if (ret) {
				dev_err(mmc_dev(host->mmc), "request irq error\n");
				goto err_cd_irq_req;
			}

		}

		if (pdata->quirks)
			host->quirks |= pdata->quirks;
		if (pdata->host_caps)
			host->mmc->caps |= pdata->host_caps;
		if (pdata->pm_caps)
			host->mmc->pm_caps |= pdata->pm_caps;

		if (pdata->power_mfp) {
			if (use_wol_fallback) {
				dev_dbg(mmc_dev(host->mmc), "%s using fallback wakeups\n", __func__);
				ret = request_irq(gpio_to_irq(WLAN_FALLBACK_MODE_PIN),
					 sdhci_wakeup_irq,
					 IRQF_SHARED|IRQF_TRIGGER_FALLING,
					 "sdhci_wakeup_irq", host);
			} else {
				dev_dbg(mmc_dev(host->mmc), "%s using sdhci int wol wakeups\n", __func__);
				ret = request_irq(gpio_to_irq(WLAN_1BIT_MODE_PIN),
					 sdhci_wakeup_irq,
					 IRQF_SHARED|IRQF_TRIGGER_FALLING|IRQF_TRIGGER_RISING,
					 "sdhci_wakeup_irq", host);
				disable_irq(gpio_to_irq(WLAN_1BIT_MODE_PIN));
			}
		}
	}

	host->ops = &pxav3_sdhci_ops;

	sdhci_get_of_property(pdev);

	ret = sdhci_add_host(host);
	if (ret) {
		dev_err(&pdev->dev, "failed to add host\n");
		goto err_add_host;
	}

	pdev->dev.platform_data = pdata;
	platform_set_drvdata(pdev, host);

	if (pdata->pm_caps & MMC_PM_KEEP_POWER) {
		device_init_wakeup(&pdev->dev, 1);
		host->mmc->pm_flags |= MMC_PM_WAKE_SDIO_IRQ;
	} else {
		device_init_wakeup(&pdev->dev, 0);
	}

	sdhci_pxav3_toggle_reset_gpio(dev);

	return 0;

err_add_host:
	clk_disable(clk);
	clk_put(clk);
	if (gpio_is_valid(pdata->ext_cd_gpio))
		free_irq(gpio_to_irq(pdata->ext_cd_gpio), host);
err_cd_irq_req:
	if (gpio_is_valid(pdata->ext_cd_gpio))
		gpio_free(pdata->ext_cd_gpio);
err_cd_req:
	if (gpio_is_valid(pdata->reset_gpio))
		gpio_free(pdata->reset_gpio);
err_reset_req:
	if (gpio_is_valid(pdata->power_gpio))
		gpio_free(pdata->power_gpio);
err_power_req:
err_clk_get:
	sdhci_pltfm_free(pdev);
	kfree(pxa);
	return ret;
}

static int __devexit sdhci_pxav3_remove(struct platform_device *pdev)
{
	struct sdhci_host *host = platform_get_drvdata(pdev);
	struct sdhci_pltfm_host *pltfm_host = sdhci_priv(host);
	struct sdhci_pxa *pxa = pltfm_host->priv;

	sdhci_remove_host(host, 1);

	clk_disable(pltfm_host->clk);
	clk_put(pltfm_host->clk);
	sdhci_pltfm_free(pdev);
	kfree(pxa);

	platform_set_drvdata(pdev, NULL);

	return 0;
}

#ifdef CONFIG_PM

static int sdhci_pxav3_suspend(struct device *dev)
{
        struct sdhci_host *host = dev_get_drvdata(dev);
	struct sdhci_pltfm_host *pxa = sdhci_priv(host);
	struct sdhci_pxa_platdata *pdata = dev_get_platdata(dev);
	int err = sdhci_suspend_host(host);
	unsigned long mfpr;
	int powered_suspend = false;

	if (pdata->power_mfp > 0) {
		// ideally the wlan power would be controlled just by
		// the gpio -- that's what it's for.  but gpio values
		// aren't available at their respective pins when the SoC
		// sleeps (!) -- we have to rely on the data output
		// capabilities of the pin mux, controlled by the MFPR
		// for that pin.  so when the SoC is awake wlan power is
		// controlled by the gpio, and when it's asleep, wlan power
		// is controlled by the MFPR for the pin.
		mfpr = mfp_read(pdata->power_mfp);
		if (mmc_card_keep_power(host->mmc)) {
			powered_suspend = true;
			pr_info("%s: keeping power over suspend\n",
				mmc_hostname(host->mmc));
			mfpr |= MFPR_SLEEP_DATA(1);
		} else {
			pr_info("%s: dropping power over suspend\n",
				mmc_hostname(host->mmc));
			mfpr &= ~MFPR_SLEEP_DATA(1);
		}
		mfp_write(pdata->power_mfp, mfpr);
	}

	/* set up for wakeups if we'll remain powered */
	if (powered_suspend && mmc_card_wake_sdio_irq(host->mmc)) {
		if (use_wol_fallback) {
			mfp_setedge(WLAN_FALLBACK_MODE_PIN, MFP_SETEDGE_FALLING);
		} else {
			/* configure wakeup edge on the pin, in
			 * gpio mode.  */
			mfpr = mfp_read(WLAN_1BIT_MODE_PIN);
			mfpr &= ~(MFPR_EDGE_MASK|0x7);
			mfpr |= MFPR_EDGE_FALL|MFPR_PULLUP_EN;
			mfp_write(WLAN_1BIT_MODE_PIN, mfpr);
			enable_irq(gpio_to_irq(WLAN_1BIT_MODE_PIN));
		}
	}

	/*
	 * Disabling the clock over a powered-suspend causes
	 * command timeouts after resume, don't know why yet.
	 */
	if (!err && !powered_suspend) {
	    	clk_disable(pxa->clk);
		if (gpio_is_valid(pdata->power_gpio)) // power down
			gpio_set_value(pdata->power_gpio, pdata->power_gpio_invert);
	}

	return err;
}

static int sdhci_pxav3_resume(struct device *dev)
{
        struct sdhci_host *host = dev_get_drvdata(dev);
	struct sdhci_pltfm_host *pxa = sdhci_priv(host);
        struct sdhci_pxa_platdata *pdata = dev_get_platdata(dev);
	int powered_suspend = false;

	if (pdata->power_mfp > 0 && mmc_card_keep_power(host->mmc))
		powered_suspend = true;

	if (powered_suspend && mmc_card_wake_sdio_irq(host->mmc)) {
		/* deconfigure wakeups */
		if (use_wol_fallback) {
			mfp_setedge(WLAN_FALLBACK_MODE_PIN, MFP_SETEDGE_NONE);
		} else {
			unsigned long mfpr;
			disable_irq(gpio_to_irq(WLAN_1BIT_MODE_PIN));
			mfpr = mfp_read(WLAN_1BIT_MODE_PIN);
			mfpr &= ~(MFPR_EDGE_MASK|MFPR_PULLUP_EN|0x7);
			mfpr |= MFPR_EDGE_CLEAR | 1; // alt. function 1
			mfp_write(WLAN_1BIT_MODE_PIN, mfpr);
		}
	}

	if (!powered_suspend) {
		/* power back up */
		clk_enable(pxa->clk);
		if (gpio_is_valid(pdata->power_gpio)) {
			gpio_set_value(pdata->power_gpio,
				!pdata->power_gpio_invert);
			/* Give some time for the card to come up. */
			msleep(1);

			/* Hit the wlan reset gpio */
			sdhci_pxav3_toggle_reset_gpio(dev);
		}
	}

	return sdhci_resume_host(host);
}
#else
#define sdhci_pxa_suspend	NULL
#define sdhci_pxa_resume	NULL
#endif

static const struct dev_pm_ops pxav3_pm_ops = {
	.suspend = sdhci_pxav3_suspend,
	.resume = sdhci_pxav3_resume,
};

static struct platform_driver sdhci_pxav3_driver = {
	.driver		= {
		.name	= "sdhci-pxav3",
#ifdef CONFIG_OF
		.of_match_table = sdhci_pxav3_of_match,
#endif
		.owner	= THIS_MODULE,
		.pm = &pxav3_pm_ops,
	},
	.probe		= sdhci_pxav3_probe,
	.remove		= __devexit_p(sdhci_pxav3_remove),
};

module_platform_driver(sdhci_pxav3_driver);

MODULE_DESCRIPTION("SDHCI driver for pxav3");
MODULE_AUTHOR("Marvell International Ltd.");
MODULE_LICENSE("GPL v2");

