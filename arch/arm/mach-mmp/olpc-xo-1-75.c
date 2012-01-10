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
#include <linux/input/eeti_ts.h>
#include <linux/io.h>
#include <linux/gpio.h>
#include <linux/gpio_keys.h>
#include <linux/suspend.h>
#include <linux/input.h>
#include <linux/i2c-gpio.h>
#include <linux/olpc-ec-1-75.h>
#include <linux/dma-mapping.h>
#include <linux/memblock.h>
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
#include <plat/sdhci.h>
#include <mach/sram.h>
#include <linux/mmc/sdhci.h>
#include <linux/mmc/host.h>
#include <asm/olpc_ofw.h>
#include <linux/i2c/lsm303dlh.h>
#include "common.h"

struct olpc_platform_t olpc_platform_info;
EXPORT_SYMBOL_GPL(olpc_platform_info);

int nottyS3 = 0;
static int __init nottyS3_setup(char *__unused)
{
	nottyS3 = 1;
	return 1;
}
__setup("nottyS3", nottyS3_setup);

/* Graphics Memory **********************************************************/
static phys_addr_t xo_1_75_graphics_base __initdata;
#define XO_1_75_GRAPHICS_MEM_SIZE SZ_64M

/* EC command handling ******************************************************/
static DEFINE_MUTEX(ec_cmd_ptr_mutex);
static int (*ec_cmd_ptr)(void *cookie, u8 *cmd, u8 *resp, int resp_len);
static void *ec_cmd_cookie;

void olpc_xo_1_75_ec_cmd_handler_set(int (*fn)(void *cookie, u8 *cmd,
					       u8 *resp, int resp_len),
				     void *cookie)
{
	mutex_lock(&ec_cmd_ptr_mutex);
	ec_cmd_ptr = fn;
	ec_cmd_cookie = cookie;
	mutex_unlock(&ec_cmd_ptr_mutex);
}

void olpc_xo_1_75_ec_cmd_handler_clear(void)
{
	mutex_lock(&ec_cmd_ptr_mutex);
	ec_cmd_ptr = NULL;
	ec_cmd_cookie = NULL;
	mutex_unlock(&ec_cmd_ptr_mutex);
}

int olpc_xo_1_75_ec_cmd(u8 *cmd, u8 *resp, int resp_len)
{
	int ret;

	mutex_lock(&ec_cmd_ptr_mutex);

	ret = -EOPNOTSUPP;
	if (ec_cmd_ptr != NULL)
		ret = ec_cmd_ptr(ec_cmd_cookie, cmd, resp, resp_len);

	mutex_unlock(&ec_cmd_ptr_mutex);

	return ret;
}

int olpc_ec_cmd(unsigned char cmd, unsigned char *inbuf, size_t inlen,
		unsigned char *outbuf, size_t outlen)
{
	int ret;

	u8 ec_cmd[8] = {0};

	ec_cmd[0] = cmd;
	ec_cmd[1] = inlen;
	memcpy(&ec_cmd[3], inbuf, inlen);

	ret = olpc_xo_1_75_ec_cmd(ec_cmd, outbuf, outlen);

#undef EC_CMD_DEBUG
#ifdef EC_CMD_DEBUG
	{
	    int i;
	    printk("olpc_ec_cmd:  cmd 0x%x (args 0x%x, 0x%x, 0x%x, 0x%x) returns ret %d\n",
		cmd, ec_cmd[1], ec_cmd[2], ec_cmd[3], ec_cmd[4], ret);
	    for (i = 0; i < outlen; i++) {
		printk("0x%x\n", outbuf[i]);
	    }
	}
#endif

	return ret;
}


/* platform devices *********************************************************/

static struct resource olpc_xo_1_75_ec_resources[] = {
	{
		.start	= APB_PHYS_BASE + 0x037000,
		.end	= APB_PHYS_BASE + 0x037fff,
		.flags	= IORESOURCE_MEM,
	}, {
		.start	= IRQ_MMP2_SSP3,
		.end	= IRQ_MMP2_SSP3,
		.flags	= IORESOURCE_IRQ,
	},
};

static struct olpc_ec_1_75_platform_data olpc_xo_1_75_ec_platform_data = {
	.gpio_ack	= 125,
	.gpio_cmd	= 155,
	.gpio_ecirq	= 154,
};

static struct platform_device olpc_xo_1_75_ec = {
	.name		= "olpc-ec-1.75",
	.id		= 0,
	.num_resources	= ARRAY_SIZE(olpc_xo_1_75_ec_resources),
	.resource	= olpc_xo_1_75_ec_resources,
	.dev		= {
		.platform_data	= &olpc_xo_1_75_ec_platform_data,
	},
};

static struct resource olpc_xo_1_75_ehci_resources[] = {
	{
		.start	= AXI_PHYS_BASE + 0x08000,
		.end	= AXI_PHYS_BASE + 0x08fff,
		.flags	= IORESOURCE_MEM,
		.name	= "u2o",
	}, {
		.start  = IRQ_MMP2_USB_OTG,
		.end    = IRQ_MMP2_USB_OTG,
		.flags  = IORESOURCE_IRQ,
	},
};

static struct platform_device olpc_xo_1_75_ehci = {
	.name		= "pxau2o-ehci",
	.id		= 0,
	.num_resources	= ARRAY_SIZE(olpc_xo_1_75_ehci_resources),
	.resource	= olpc_xo_1_75_ehci_resources,
	.dev		= {
		.dma_mask		= &olpc_xo_1_75_ehci.dev.coherent_dma_mask,
		.coherent_dma_mask	= DMA_BIT_MASK(32),
	},
};

static struct sram_platdata olpc_vsram_platdata = {
	.pool_name = "vsram",
	.granularity = SRAM_GRANULARITY,
};

/*
 * LEDS
 */

static struct gpio_led olpc_xo_1_75_leds[] = {
        {
                .name                   = "storage",
                .active_low             = 0,
                .gpio                   = 10,
		.default_trigger	= "mmc-block",
        },
};

static struct gpio_led_platform_data olpc_xo_1_75_led_data = {
        .num_leds = ARRAY_SIZE(olpc_xo_1_75_leds),
        .leds = olpc_xo_1_75_leds,
};

static struct platform_device olpc_xo_1_75_leds_device = {
        .name                   = "leds-gpio",
        .id                     = -1,
        .dev.platform_data      = &olpc_xo_1_75_led_data,
};

/*
 * Accelerometer
 */
static struct i2c_board_info olpc_xo_1_75_twsi6_info[] = {
	[0] = {
		.type	= "lis3lv02d",
		.addr 	= 0x1d,
	},
	[1] = {
		.type	= "lis3lv02d",
		.addr 	= 0x19,
	},

};

/*
 * Keyboard and Touchpad
 */
static struct resource olpc_xo_1_75_kbd_resources[] = {
	{
		.start	= 0xd4290040,
		.end	= 0xd42900D0 - 1,
		.flags	= IORESOURCE_MEM,
		.name	= "olpc-kbd"
	},
	{
		.start	= IRQ_MMP2_WTM,
		.end	= IRQ_MMP2_WTM,
		.flags	= IORESOURCE_IRQ,
	}
};

static struct platform_device olpc_xo_1_75_keyboard = {
	.name 	= "olpc-kbd",
	.id = 0,
	.num_resources = ARRAY_SIZE(olpc_xo_1_75_kbd_resources),
	.resource = olpc_xo_1_75_kbd_resources,
};


/*
 * The camera.
 *
 * Should anybody ever be interested, there is a second camera controller
 * at 0xd420a800, IRQ 30 (decimal).
 */
static struct resource olpc_xo_1_75_camera_resources[] = {
	{
		.start	= 0xd420a000,	/* CCIC iomem */
		.end	= 0xd420a800 - 1,
		.flags	= IORESOURCE_MEM,
		.name	= "mmp-camera"
	},
	{
		.start	= 0xd4282800,	/* Power/clock iomem */
		.end	= 0xd4282800 + PAGE_SIZE - 1,
		.flags	= IORESOURCE_MEM,
		.name	= "mmp-camera-pwr"
	},
	{
		.start	= 42,
		.end	= 42,
		.flags	= IORESOURCE_IRQ,
	}
};

/*
 * The camera communicates with the sensor using the i2c-over-gpio
 * module.  Here's how we tell that module where its lines are.
 */
static struct i2c_gpio_platform_data olpc_xo_1_75_cam_i2c_data = {
	.sda_pin	= 109,
	.scl_pin	= 108,
	.timeout	=  HZ,
};

static struct platform_device olpc_xo_1_75_cam_i2c = {
	.name		= "i2c-gpio",
	.id		= 7,
	.dev = {
		.platform_data = &olpc_xo_1_75_cam_i2c_data
	}
};

static struct mmp_camera_platform_data olpc_xo_1_75_camera_data = {
	.sensor_power_gpio	= 150,
	.sensor_reset_gpio	= 102,
	.i2c_device		= &olpc_xo_1_75_cam_i2c
};

static struct platform_device olpc_xo_1_75_camera = {
	.name		= "mmp-camera",
	.id		= 0,
	.num_resources	= ARRAY_SIZE(olpc_xo_1_75_camera_resources),
	.resource	= olpc_xo_1_75_camera_resources,
	.dev		= {
		.dma_mask	= &olpc_xo_1_75_ehci.dev.coherent_dma_mask,
		.coherent_dma_mask	= DMA_BIT_MASK(32),
		.platform_data	= &olpc_xo_1_75_camera_data
	}
};

/*
 * We communicate with the dcon using the i2c-over-gpio
 * module.  Here's how we tell that module where its lines are.
 */
static struct i2c_gpio_platform_data olpc_xo_1_75_dcon_i2c_data = {
	.sda_pin	= 110,
	.scl_pin	= 161,
	.timeout	=  HZ,
};

static struct platform_device olpc_xo_1_75_dcon_i2c = {
	.name		= "i2c-gpio",
	.id		= 6,
	.dev = {
		.platform_data = &olpc_xo_1_75_dcon_i2c_data
	}
};

/*
 * Compass
 */
static struct i2c_gpio_platform_data olpc_xo_1_75_compass_i2c_data = {
	.sda_pin	= 5,
	.scl_pin	= 4,
	.udelay		= HZ,
};

static struct platform_device olpc_xo_1_75_compass_i2c = {
	.name		= "i2c-gpio",
	.id 		= 2,
	.dev 		= {
		.platform_data = &olpc_xo_1_75_compass_i2c_data,
	}
};

struct lsm303dlh_mag_platform_data lsm303dlc_mag_plt_dat = {
	.poll_interval 	= 100,
	.min_interval 	= 10,
	.h_range 	= LSM303DLH_H_4_0G,
	.axis_map_x 	= 0,
	.axis_map_y 	= 1,
	.axis_map_z 	= 2,
	.negate_x 	= 0,
	.negate_y 	= 0,
	.negate_z 	= 0,
};

static struct i2c_board_info olpc_xo_1_75_compass_info[] = {
	[0] 	= {
		.type	= "lsm303dlh_mag",
		.addr 	= 0x1e,
		.platform_data = &lsm303dlc_mag_plt_dat,
	},
};

/* SD/SDIO */
static struct sdhci_pxa_platdata olpc_xo_1_75_ext_sd = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= 0,
	.caps		= MMC_CAP_CLOCK_GATE,
	.pm_caps	= 0,
	.clk_delay_cycles = 31,
};

static struct sdhci_pxa_platdata olpc_xo_1_75_wlan = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= PXA_FLAG_DISABLE_CLOCK_GATING,
	.caps		= MMC_CAP_NONREMOVABLE,
	.pm_caps	= MMC_PM_KEEP_POWER | MMC_PM_WAKE_SDIO_IRQ | MMC_PM_SKIP_RESUME_PROBE,
};

static struct sdhci_pxa_platdata olpc_xo_1_75_int_usd = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= 0,
	.caps		= MMC_CAP_NONREMOVABLE | MMC_CAP_8_BIT_DATA | MMC_CAP_CLOCK_GATE,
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

static struct eeti_ts_platform_data eeti_ts_pdata = {
        .irq_active_high = 1,
};

static struct i2c_board_info olpc_xo_1_75_twsi4_info[] = {
	[0] = {
		.type   = "raydium_ts",
		.addr   = 0x30,
		.irq    = gpio_to_irq(99),
		.platform_data = &eeti_ts_pdata,
	},
};

static struct i2c_board_info olpc_xo_1_75_twsi2_info[] = {
	[0] = {
		.type	= "rtc_idt1338",
		.addr 	= 0x68,
	},
};

static struct i2c_board_info olpc_xo_1_75_twsi1_info[] = {
	[0] = {
		.type	= "alc5631",
		.addr	= 0x1a,
	},
};

void olpc_xo_1_75_poweroff(void)
{
	u8 ec_cmd[8] = {0};
	ec_cmd[0] = OLPC_EC_1_75_CMD_POWER_OFF;

	olpc_xo_1_75_ec_cmd(ec_cmd, NULL, 0);
}

void olpc_xo_1_75_restart(char mode, const char *cmd)
{
	u8 ec_cmd[8] = {0};
	ec_cmd[0] = OLPC_EC_1_75_CMD_POWER_CYCLE;

	olpc_xo_1_75_ec_cmd(ec_cmd, NULL, 0);
}

/*****************************************************************************
 * GPU
 ****************************************************************************/
static struct resource mmp2_gpu_resources[] = {
        {
                .name   = "gpu_irq",
                .start  = IRQ_MMP2_GPU,
                .end    = IRQ_MMP2_GPU,
                .flags  = IORESOURCE_IRQ,
        },
        {
                .name   = "gpu_base",
                .start  = MMP2_GPU_PHYS_BASE,
                .end    = MMP2_GPU_PHYS_BASE + 0x40000 - 1,
                .flags  = IORESOURCE_MEM,
        },
        {
                .name   = "gpu_mem",
                .start  = 0,
                .end    = 0,
                .flags  = IORESOURCE_MEM,
        },
};

static struct platform_device mmp2_gpu = {
        .name           = "galcore",
        .id             = 0,
        .num_resources  = ARRAY_SIZE(mmp2_gpu_resources),
        .resource       = mmp2_gpu_resources,
};

void __init mmp2_gpu_init(void)
{
#ifdef CONFIG_MMP2_GPU
        mmp2_gpu_resources[2].start = xo_1_75_graphics_base;
        mmp2_gpu_resources[2].end = xo_1_75_graphics_base + XO_1_75_GRAPHICS_MEM_SIZE - 1;

        platform_device_register(&mmp2_gpu);
#endif
}

static void __init olpc_xo_1_75_reserve(void)
{
    xo_1_75_graphics_base = memblock_alloc(XO_1_75_GRAPHICS_MEM_SIZE,
                                           XO_1_75_GRAPHICS_MEM_SIZE);
    memblock_free(xo_1_75_graphics_base, XO_1_75_GRAPHICS_MEM_SIZE);
    memblock_remove(xo_1_75_graphics_base, XO_1_75_GRAPHICS_MEM_SIZE);
    pr_info("Reserved memory (%d bytes at 0x%08lx)\n",
                   XO_1_75_GRAPHICS_MEM_SIZE, (unsigned long) xo_1_75_graphics_base);
}

/*
 * TODO: platform_detect() and friends are probably the same here as in
 * arch/x86/platform/olpc/olpc.c.  Share code if possible.
 */

static bool __init check_ofw_architecture(struct device_node *root)
{
	const char *olpc_arch;
	int propsize;

	olpc_arch = of_get_property(root, "architecture", &propsize);

	if (propsize != 5 || strncmp("OLPC", olpc_arch, 5) != 0)
	{
	    printk(KERN_WARNING 
		"Firmware 'architecture' property incorrect, expecting 'OLPC'\n");
	    return 0;
	}

	return 1;
}

static u32 __init get_of_int(struct device_node *root, char *name)
{
	int propsize;
	const __be32 *rev;

	rev = of_get_property(root, name, &propsize);
	if (propsize != 4)
		return 0;

	return be32_to_cpu(*rev);
}

static bool __init platform_detect(void)
{
	struct device_node *root = of_find_node_by_path("/");
	bool success;

	if (!root)
		return false;

	/* TODO:  this platform_detect() has a lot in common with that
	 * in arch/x86/platform/olpc/olpc.c.  they should share
	 */

	/* integer properties from the device tree are big endian, and
	 * have length 4.  string properties are null terminated, have
	 * no newline, and the length includes the null.
	 */
	success = check_ofw_architecture(root);
	if (success) {
		olpc_platform_info.boardrev = get_of_int(root, "board-revision-int");
		olpc_platform_info.ecver = get_of_int(root, "ec-version"); 
		olpc_platform_info.flags |= OLPC_F_PRESENT;

		printk(KERN_INFO "OLPC board revision %s%X (EC api %x)\n",
			((olpc_platform_info.boardrev & 0xf) < 8) ? "pre" : "",
			olpc_platform_info.boardrev >> 4,
			olpc_platform_info.ecver);
	} else {
		printk(KERN_WARNING "Board revision unknown!\n");
	}

	if (olpc_platform_info.boardrev) {
		/* all 1.75 machines have a DCON, but not all have the
		 * RAM to store the frozen screen.  */
		switch (olpc_platform_info.boardrev >> 4) {
		case 0x1a1: case 0x1a2: case 0x1a3: case 0x1b2: case 0x1b3:
			olpc_platform_info.flags |= OLPC_F_NO_DCON_RAM;
		}
	}

	of_node_put(root);

	return success;
}

static void __init olpc_init_early(void)
{
	setup_olpc_ofw_mapping();
	olpc_dt_build_devicetree();

	platform_detect();

	/* assume B1 and above models always have a DCON */
	if (olpc_board_at_least(olpc_board(0xb1)))
		olpc_platform_info.flags |= OLPC_F_DCON;
}
extern struct olpc_platform_t olpc_platform_info;


bool olpc_xo_1_75_is_suspending;

static int olpc_xo_1_75_pm_notify(struct notifier_block *nb, unsigned long ev,
		void *d)
{
	switch (ev) {
	case PM_SUSPEND_PREPARE:
		pr_info("Suspend notifier received; enabling logging.\n");
		olpc_xo_1_75_is_suspending = true;
		break;

	case PM_POST_SUSPEND:
		pr_info("Resume notifier received; disabling logging.\n");
		olpc_xo_1_75_is_suspending = false;
		break;
	}

	return NOTIFY_DONE;
}

static struct notifier_block notify_block = {
	.notifier_call = olpc_xo_1_75_pm_notify,
}; 

static void __init olpc_xo_1_75_init(void)
{
	u32 twsi6_lcr;
#ifdef CONFIG_MMP2_FIQ_DEBUGGER
	struct clk *debug_clk;
#endif

	pm_power_off = olpc_xo_1_75_poweroff;
	arm_pm_restart = olpc_xo_1_75_restart;
	if (register_pm_notifier(&notify_block))
		pr_err("%s: register_pm_notifier failed!\n", __func__);

	/* serial ports */
	/* don't bother creating /dev/ttyS0 -- it only appears on
	 * an unpopulated (and difficult to install) ribbon cable connector.
	 *  mmp2_add_uart(1);  // ttyS0: on the 20-pin jtag/debug connector
	 */

#ifdef CONFIG_MMP2_FIQ_DEBUGGER
	debug_clk = clk_get_sys("pxa2xx-uart.2", NULL);
	if (mmp2_fiq_debug_init(0xd4018000, debug_clk, IRQ_MMP2_UART3,
				 IRQ_MMP2_IPC, -1)) {
		clk_put(debug_clk);
		mmp2_add_uart(3);  // ttyS2: normal console/debug
	}
#else
	mmp2_add_uart(3);  // ttyS2: normal console/debug
#endif

	/*	
	 * configure ttyS3 by default, since it might be useful under
	 * linux.  this is okay even if cforth is asked to keep control of
	 * the port, since usually the two uses can coexist -- if cforth
	 * owns the port, it gets all input, while output from both linux
	 * and cforth is comingled.  linux does, however, change the
	 * baudrate when booting, so if you need cforth and for some reason
	 * can't arrange to set the linux baud rate back to 115200 soon
	 * enough after booting, then you can use the "nottyS3" kernel
	 * parameter.
	 */
	if (!nottyS3)
	    mmp2_add_uart(4);  // ttyS3

	/* other on-chip devices */
	mmp2_add_twsi(4, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi4_info));
	mmp2_add_twsi(2, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi2_info));
	mmp2_add_twsi(1, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi1_info));
	mmp2_add_twsi(6, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi6_info));
	platform_device_register(&olpc_xo_1_75_ec);

	platform_device_register(&olpc_xo_1_75_ehci);
	platform_device_register(&olpc_xo_1_75_cam_i2c);
	platform_device_register(&olpc_xo_1_75_dcon_i2c);
	platform_device_register(&olpc_xo_1_75_camera);
	platform_device_register(&olpc_xo_1_75_keyboard);
	platform_device_register(&olpc_xo_1_75_compass_i2c);
	i2c_register_board_info(2, olpc_xo_1_75_compass_info,
				ARRAY_SIZE(olpc_xo_1_75_compass_info));

	pxa_register_device(&mmp2_device_fb, &olpc_dcon_panel, sizeof(olpc_dcon_panel));

	mmp2_gpu_init();

	platform_device_register(&mmp2_device_rtc);
	platform_device_register(&olpc_xo_1_75_leds_device);

	gpio_request(35, "ext_sd power");
	gpio_direction_output(35, 1);
	pxa_register_device(&mmp2_device_sdh0, &olpc_xo_1_75_ext_sd, sizeof(olpc_xo_1_75_ext_sd));

	gpio_request(34, "wlan power");
	gpio_direction_output(34, 1);
	gpio_request(57, "wlan pwrdown");
	gpio_direction_output(57, 1);
	gpio_request(58, "wlan reset");
	gpio_direction_output(58, 1);

	/* Strobe the WLAN reset.  Spec requires >500us low. */
	gpio_set_value(58, 0);
	mdelay(1);
	gpio_set_value(58, 1);
	pxa_register_device(&mmp2_device_sdh1, &olpc_xo_1_75_wlan, sizeof(olpc_xo_1_75_wlan));

	gpio_request(33, "int_usd power");
	gpio_direction_output(33, 1);
	pxa_register_device(&mmp2_device_sdh2, &olpc_xo_1_75_int_usd, sizeof(olpc_xo_1_75_int_usd));

	pxa_register_device(&mmp2_device_i2s0, NULL, 0);
	pxa_register_device(&mmp2_device_pcmaudio0, NULL, 0);

	pxa_register_device(&mmp2_device_vsram, &olpc_vsram_platdata, sizeof(olpc_vsram_platdata));

	/* Added this for running the accelerometer at 25kHz in A and B
	   version boards. Write 0x1ff to the LCR for TWSI 6 */
	if (!olpc_board_at_least(olpc_board(0x1c1)))
	{
		u32 __iomem *tmp;
		tmp = ioremap (0xd4034028, 1);
		twsi6_lcr = readl(tmp);
		writel(twsi6_lcr | 0x1ff, tmp);
		iounmap (tmp);
	}
}

MACHINE_START(OLPC_XO_1_75, "OLPC XO-1.75")
	/* Maintainer: Lennert Buytenhek <buytenh@wantstofly.org> */
	.boot_params	= 0x00000100,
	.init_machine	= olpc_xo_1_75_init,
	.map_io		= mmp_map_io,
	.init_irq	= mmp2_init_irq,
	.timer		= &mmp2_timer,
	.init_early	= olpc_init_early,
    .reserve    = olpc_xo_1_75_reserve,
MACHINE_END
