/*
 * arch/arm/mach-mmp/olpc-xo-1-75.c
 *
 * OLPC XO-1.75 board setup.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/gpio_keys.h>
#include <linux/input.h>
#include <linux/i2c-gpio.h>
#include <linux/dma-mapping.h>
#include <linux/clk.h>
#include <asm/mach-types.h>
#include <asm/mach/arch.h>
#include <mach/addr-map.h>
#include <mach/mfp-mmp2.h>
#include <mach/mmp2.h>
#include <mach/irqs.h>
#include <mach/olpc-xo-1-75.h>
#include <media/mmp-camera.h>
#include <video/pxa168fb.h>
#include <linux/platform_data/pxa_sdhci.h>
#include <mach/sram.h>
#include <linux/mmc/sdhci.h>
#include <linux/mmc/host.h>
#include <asm/olpc_ofw.h>
#include "common.h"
#ifdef CONFIG_PM
#include <linux/pm.h>
#endif

struct olpc_platform_t olpc_platform_info;
EXPORT_SYMBOL_GPL(olpc_platform_info);

int ttyS2 = 0;
static int __init ttyS2_setup(char *__unused)
{
	ttyS2 = 1;
	return 1;
}
__setup("ttyS2", ttyS2_setup);

int ttyS3 = 0;
static int __init ttyS3_setup(char *__unused)
{
	ttyS3 = 1;
	return 1;
}
__setup("ttyS3", ttyS3_setup);

/* WLAN POWER **********************************************************/
#define WLAN_EN_PWR 34
#define WLAN_1BIT_MODE_IRQ 39

/* SD/SDIO */
#ifdef CONFIG_PM
static unsigned long save_wol_mfpr;

int olpc_xo_1_75_wlan_suspend(struct platform_device *dev,
                                    pm_message_t state)
{
	struct sdhci_host *host = platform_get_drvdata(dev);

	unsigned long mfpr;

	// ideally the wlan power would be controlled just by
	// GPIO 34 -- that's what it's for.  but GPIO values
	// aren't available at their respective pins when the SoC
	// sleeps (!) -- we have to rely on the data output
	// capabilities of the pin mux, controlled by the MFPR
	// for that pin.  so when the SoC is awake wlan power is
	// controlled by GPIO34, and when it's asleep, wlan power
	// is controlled by the MFPR for pin 34.
	mfpr = mfp_read(WLAN_EN_PWR);
	if (mmc_card_keep_power(host->mmc))
		mfpr |= 0x100;
	else
		mfpr &= ~0x100;
	mfp_write(WLAN_EN_PWR, mfpr);

	// for wakeups to work, we need to reconfigure the interrupt
	// pin from the wireless slot as a wakeup pin.
	save_wol_mfpr = mfpr = mfp_read(WLAN_1BIT_MODE_IRQ);
	if (mmc_card_wake_sdio_irq(host->mmc))
	{
		mfpr &= ~(MFPR_EDGE_CLEAR|MFPR_EDGE_RISE);
		mfpr |= MFPR_EDGE_FALL;
		mfpr |= MFPR_PULLUP_EN;
		printk(KERN_INFO "setting up for WOL wakeups: %lx", mfpr);
	} else {
		mfpr |= MFPR_EDGE_CLEAR;
		printk(KERN_INFO "configuring for no WOL wakeups: %lx", mfpr);
	}
	mfp_write(WLAN_1BIT_MODE_IRQ, mfpr);

	return 0;
}

int olpc_xo_1_75_wlan_resume(struct platform_device *dev)
{
	mfp_write(WLAN_1BIT_MODE_IRQ, save_wol_mfpr);
	return 0;
}
#endif

static struct sdhci_pxa_platdata olpc_xo_1_75_ext_sd = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= 0,
	.host_caps	= 0,
	.pm_caps	= 0,
	.clk_delay_cycles = 31,
};

static struct sdhci_pxa_platdata olpc_xo_1_75_wlan = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= 0,
	.host_caps	= MMC_CAP_NONREMOVABLE,
	.pm_caps	= MMC_PM_KEEP_POWER | MMC_PM_WAKE_SDIO_IRQ,
#ifdef CONFIG_PM
	.suspend	= olpc_xo_1_75_wlan_suspend,
	.resume		= olpc_xo_1_75_wlan_resume,
#endif
};

static struct sdhci_pxa_platdata olpc_xo_1_75_int_usd = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= 0,
	.host_caps	= MMC_CAP_NONREMOVABLE | MMC_CAP_8_BIT_DATA,
	.pm_caps	= 0,
	.clk_delay_cycles = 31,
};

/* Video */
static struct fb_videomode video_modes[] = {
	/* OLPC DCON panel, 1200x900 */
	[0] = {
		.refresh	= 50,
		.xres		= 1200,
		.yres		= 900,
		.left_margin	= 24,
		.right_margin	= 26,
		.upper_margin	= 5,
		.lower_margin	= 4,
		.hsync_len	= 6,
		.vsync_len	= 3,
		.sync		= 0,
	},
};

static struct pxa168fb_mach_info olpc_dcon_panel = {
	.id		= "OLPC DCON panel",
	.num_modes	= ARRAY_SIZE(video_modes),
	.modes		= video_modes,
	.pix_fmt	= PIX_FMT_RGB565,
	.dumb_mode	= PIN_MODE_DUMB_18_GPIO,
	.panel_rbswap	= 1,
	.active		= 1,
};

static void __init olpc_xo_1_75_init(void)
{
	if (ttyS2)
	    mmp2_add_uart(3);  // ttyS2: normal console/debug

	if (ttyS3)
	    mmp2_add_uart(4);  // ttyS3

	gpio_request(35, "ext_sd power");
	gpio_direction_output(35, 1);
	pxa_register_device(&mmp2_device_sdh0, &olpc_xo_1_75_ext_sd, sizeof(olpc_xo_1_75_ext_sd));

	gpio_request(34, "wlan power");
	gpio_direction_output(34, 1);
	gpio_request(57, "wlan pwrdown");
	gpio_direction_output(57, 1);
	gpio_request(58, "wlan reset");
	gpio_direction_output(58, 1);

	/* adjust MFP pin config so WLAN_PD# and WLAN_RESET
	 * remain high during sleep.  OFW should probably do this. */
	mfp_write(57, (mfp_read(57) & ~0x0380) | 0x0100);
	mfp_write(58, (mfp_read(58) & ~0x0380) | 0x0100);

	/* Strobe the WLAN reset.  Spec requires >500us low. */
	gpio_set_value(58, 0);
	mdelay(1);
	gpio_set_value(58, 1);
	pxa_register_device(&mmp2_device_sdh1, &olpc_xo_1_75_wlan, sizeof(olpc_xo_1_75_wlan));

	gpio_request(33, "int_usd power");
	gpio_direction_output(33, 1);
	pxa_register_device(&mmp2_device_sdh2, &olpc_xo_1_75_int_usd, sizeof(olpc_xo_1_75_int_usd));

	pxa_register_device(&mmp2_device_fb, &olpc_dcon_panel, sizeof(olpc_dcon_panel));
}


MACHINE_START(OLPC_XO_1_75, "OLPC XO-1.75")
	.atag_offset	= 0x00000100,
	.init_machine	= olpc_xo_1_75_init,
	.map_io		= mmp_map_io,
	.init_irq	= mmp2_init_irq,
	.timer		= &mmp2_timer,
MACHINE_END
