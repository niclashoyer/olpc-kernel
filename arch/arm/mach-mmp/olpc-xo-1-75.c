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
	pxa_register_device(&mmp2_device_fb, &olpc_dcon_panel, sizeof(olpc_dcon_panel));
}


MACHINE_START(OLPC_XO_1_75, "OLPC XO-1.75")
	.atag_offset	= 0x00000100,
	.init_machine	= olpc_xo_1_75_init,
	.map_io		= mmp_map_io,
	.init_irq	= mmp2_init_irq,
	.timer		= &mmp2_timer,
MACHINE_END
