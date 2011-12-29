/*
 * arch/arm/mach-mmp/olpc-xo-3.c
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
#include <linux/olpc-ec-1-75.h>  // still good for xo-3    fixme
#include <linux/dma-mapping.h>
#include <linux/memblock.h>
#include <linux/clk.h>
#include <asm/mach-types.h>
#include <asm/mach/arch.h>
#include <mach/addr-map.h>
#include <mach/mfp-mmp2.h>
#include <mach/mmp2.h>
#include <mach/irqs.h>
#include <mach/olpc-xo-1-75.h>  // still good for xo-3    fixme
#include <media/mmp-camera.h>
#include <video/pxa168fb.h>
#include <plat/sdhci.h>
#include <mach/sram.h>
#include <linux/mmc/sdhci.h>
#include <linux/mmc/host.h>
#include <asm/olpc_ofw.h>
#include <linux/i2c/lsm303dlh.h>
#include <plat/pxa_u2o.h>
#include <mach/regs-mpmu.h>
#include <linux/pwm_backlight.h>
#include <video/platform_lcd.h>
#ifdef LATER_USE_PWM
#include "linux/pwm_backlight.h"
#endif
#include "common.h"


static int nottyS3 = 0;
static int __init nottyS3_setup(char *__unused)
{
	nottyS3 = 1;
	return 1;
}
__setup("nottyS3", nottyS3_setup);

/* Graphics Memory **********************************************************/
static phys_addr_t xo_3_graphics_base __initdata;
#define XO_3_GRAPHICS_MEM_SIZE SZ_64M

/* platform devices *********************************************************/

static struct resource olpc_xo_3_ec_resources[] = {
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

static struct olpc_ec_1_75_platform_data olpc_xo_3_ec_platform_data = {
	.gpio_ack	= 125,
	.gpio_cmd	= 155,
	.gpio_ecirq	= 154,
};

static struct platform_device olpc_xo_3_ec = {
	.name		= "olpc-ec-1.75",  // FIXME -- rename
	.id		= 0,
	.num_resources	= ARRAY_SIZE(olpc_xo_3_ec_resources),
	.resource	= olpc_xo_3_ec_resources,
	.dev		= {
		.platform_data	= &olpc_xo_3_ec_platform_data,
	},
};

static struct resource olpc_xo_3_ehci_resources[] = {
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

static struct platform_device olpc_xo_3_ehci = {
	.name		= "pxau2o-ehci",
	.id		= 0,
	.num_resources	= ARRAY_SIZE(olpc_xo_3_ehci_resources),
	.resource	= olpc_xo_3_ehci_resources,
	.dev		= {
		.dma_mask		= &olpc_xo_3_ehci.dev.coherent_dma_mask,
		.coherent_dma_mask	= DMA_BIT_MASK(32),
	},
};

#ifdef CONFIG_USB_EHCI_PXA_U2H

/**********************************************************************/

static struct resource xo_3_ehci_sph3_resources[] = {
	/* reg base */
	[0] = {
		.start  = PXA688_SPH3_REGBASE,
		.end    = PXA688_SPH3_REGBASE + USB_REG_RANGE,
		.flags  = IORESOURCE_MEM,
		.name   = "u2h",
	},
	/* phybase */
	[1] = {
		.start  = PXA688_FSIC_PHYBASE,
		.end    = PXA688_FSIC_PHYBASE + USB_PHY_RANGE,
		.flags  = IORESOURCE_MEM,
		.name   = "u2hphy",
	},
	[2] = {
		.start  = IRQ_MMP2_USB_FS,
		.end    = IRQ_MMP2_USB_FS,
		.flags  = IORESOURCE_IRQ,
	},
};

static struct platform_device xo_3_ehci_sph3_device = {
	.name		= "pxau2h-ehci",
	.id		= -1,
	.dev		= {
		.dma_mask = &xo_3_ehci_sph3_device.dev.coherent_dma_mask,
		.coherent_dma_mask	= DMA_BIT_MASK(32),
	},

	.num_resources	= ARRAY_SIZE(xo_3_ehci_sph3_resources),
	.resource	= xo_3_ehci_sph3_resources,
};

static int mmp2_ulpi_init(unsigned int base, unsigned int phy)
{
	u32 val;

	/* select ULPI interface in USB FSIC */
	printk(" select ULPI interface in USB FSIC\n");
	val = __raw_readl(phy + FSIC_MISC);
	val |= 1<<27;
	__raw_writel(val, phy + FSIC_MISC);

	printk("%s FSIC_MISC 0x%x FSIC_CTRL 0x%x\n",
		__func__, __raw_readl(phy + FSIC_MISC),
		__raw_readl(phy + FSIC_CTRL));

	return 0;
}


static int xo_3_ulpi_reset(void)
{
	int ulpi_rst = 146;

	if (gpio_request(ulpi_rst, "ulpi_reset")) {
		printk(KERN_ERR "Request GPIO failed,"
				"gpio: %d\n", ulpi_rst);
		return -EIO;
	}

	gpio_direction_output(ulpi_rst, 0);    /* reset */
	mdelay(5);
	gpio_direction_output(ulpi_rst, 1);    /* out of reset */
	// gpio_free(ulpi_rst);
	gpio_export(ulpi_rst, 0);

	return 0;
}

static int xo_3_ulpi_phy_init(void)
{
	int ulpi_pwron = 127;

	if (gpio_request(ulpi_pwron, "ulpi power on")) {
		printk(KERN_ERR "Request GPIO failed,"
				"gpio: %d\n", ulpi_pwron);
		return -EIO;
	}
	gpio_direction_output(ulpi_pwron, 0);    /* enable */
	// gpio_free(ulpi_pwron);
	gpio_export(ulpi_pwron, 0);

	return 0;
}

static int xo_3_fsic_enable(unsigned int base, unsigned phy)
{
	xo_3_ulpi_phy_init();

	/* pull PHY out of reset */
	xo_3_ulpi_reset();

	return 0;
}

static int xo_3_ulpi_init(unsigned int base, unsigned phy)
{
	mmp2_ulpi_init(base, phy);

	xo_3_ulpi_reset();

	return 0;
}

static struct pxa_usb_plat_info xo_3_fsic_info = {
	.phy_init	= xo_3_fsic_enable,
	.plat_init	= xo_3_ulpi_init,
	.clk_name	= "FSICCLK",
};

static void xo_3_ehci_u2h_fsic_init(void)
{
	struct platform_device *pdev = &xo_3_ehci_sph3_device;
	int ret;

	ret = platform_device_add_data(pdev, &xo_3_fsic_info,
			sizeof(struct pxa_usb_plat_info));
	if (ret) {
		printk("platform_device_add_data fail: %d\n", ret);
		return;
	}

	printk("registering &xo_3_ehci_sph3_device\n");
	platform_device_register(&xo_3_ehci_sph3_device);
}

#else
static void xo_3_ehci_u2h_fsic_init(void) {}
#endif	/* CONFIG_USB_EHCI_PXA_U2H */

static struct sram_platdata olpc_vsram_platdata = {
	.pool_name = "vsram",
	.granularity = SRAM_GRANULARITY,
};

/*
 * Accelerometer
 */
static struct i2c_board_info olpc_xo_3_twsi6_info[] = {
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
 * The camera.
 *
 * Should anybody ever be interested, there is a second camera controller
 * at 0xd420a800, IRQ 30 (decimal).
 */
static struct resource olpc_xo_3_camera_resources[] = {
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
static struct i2c_gpio_platform_data olpc_xo_3_cam_i2c_data = {
	.sda_pin	= 5,
	.scl_pin	= 4,
	.timeout	=  HZ,
};

static struct platform_device olpc_xo_3_cam_i2c = {
	.name		= "i2c-gpio",
	.id		= 7,
	.dev = {
		.platform_data = &olpc_xo_3_cam_i2c_data
	}
};

static struct mmp_camera_platform_data olpc_xo_3_camera_data = {
	// .sensor_camera_powerdown = 9  // unimp, for 2nd source camera
	.sensor_power_gpio	= 150,
	.sensor_reset_gpio	= 10,
	.i2c_device		= &olpc_xo_3_cam_i2c
};

static struct platform_device olpc_xo_3_camera = {
	.name		= "mmp-camera",
	.id		= 0,
	.num_resources	= ARRAY_SIZE(olpc_xo_3_camera_resources),
	.resource	= olpc_xo_3_camera_resources,
	.dev		= {
		.dma_mask	= &olpc_xo_3_ehci.dev.coherent_dma_mask,
		.coherent_dma_mask	= DMA_BIT_MASK(32),
		.platform_data	= &olpc_xo_3_camera_data
	}
};

#ifdef LATER
/*
 * We communicate with the dcon using the i2c-over-gpio
 * module.  Here's how we tell that module where its lines are.
 */
static struct i2c_gpio_platform_data olpc_xo_3_dcon_i2c_data = {
	.sda_pin	= ???,
	.scl_pin	= ???,
	.timeout	=  HZ,
};

static struct platform_device olpc_xo_3_dcon_i2c = {
	.name		= "i2c-gpio",
	.id		= 6,
	.dev = {
		.platform_data = &olpc_xo_3_dcon_i2c_data
	}
};
#endif

#ifdef HAVE_EXT_SD
/* SD/SDIO */
static struct sdhci_pxa_platdata olpc_xo_3_ext_sd = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= 0,
	.caps		= 0,
	.pm_caps	= 0,
	.clk_delay_cycles = 31,
};
#endif

static struct sdhci_pxa_platdata olpc_xo_3_wlan = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= PXA_FLAG_DISABLE_CLOCK_GATING,
	.caps		= MMC_CAP_NONREMOVABLE,
	.pm_caps	= MMC_PM_KEEP_POWER | MMC_PM_WAKE_SDIO_IRQ,
	.clk_delay_cycles = 31,
};

static struct sdhci_pxa_platdata olpc_xo_3_int_usd = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= 0,
	.caps		= MMC_CAP_NONREMOVABLE | MMC_CAP_8_BIT_DATA,
	.pm_caps	= 0,
	.clk_delay_cycles = 31,
};

#ifdef PREVIOUS_DCON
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

#else

/* Video */
static struct fb_videomode video_modes[] = {
	/* OLPC XO-3 A1 panel, 1024x768 */
	[0] = {
		.refresh	= 60,
		.xres		= 1024,
		.yres		= 768,
		.left_margin	= 24,
		.right_margin	= 288,
		.upper_margin	= 5,
		.lower_margin	= 30,
		.hsync_len	= 8,
		.vsync_len	= 3,
		.sync		= 0,
	},
};

static struct pxa168fb_mach_info olpc_panel = {
	.id		= "OLPC panel",
	.num_modes	= ARRAY_SIZE(video_modes),
	.modes		= video_modes,
	.pix_fmt	= PIX_FMT_RGB565,
	.dumb_mode	= PIN_MODE_DUMB_18_GPIO,
	.panel_rbswap	= 1,
	.active		= 1,
};
#endif


/* LCD Panel */
/* if this code lasts longer than the A-level boards, it should
 * move elsewhere.  and grow some more error checking.
 */

// early boards used one pin, but the pullup made the screen flash
// at boot.  the new pin is pulled down at boot.  we assert both.
#define LCDVCC_EN     33
#define LCDVCC_EN_old 138
#define LCD_RST_      130
#define STBYB_        135
#define EN_LCD_PWR    129
static struct gpio lcd_gpios[] = {
	{ LCDVCC_EN,	GPIOF_OUT_INIT_LOW, "lcdvcc_en" },
	{ LCDVCC_EN_old,GPIOF_OUT_INIT_LOW, "lcdvcc_en_old" },
	{ LCD_RST_,	GPIOF_OUT_INIT_LOW, "lcd_reset#" },
	{ STBYB_,	GPIOF_OUT_INIT_LOW, "stbyb#" },
	// do this one manually, so we can read current value first:
	// { EN_LCD_PWR,	GPIOF_OUT_INIT_LOW,  "ec_lcd_pwr" },
};


static void xo_3_lcd_configure_io(int turn_on)
{
	static int configure_done;
	static int have_en_lcd_pwr;

	if (!have_en_lcd_pwr) {
		gpio_request(EN_LCD_PWR, "en_lcd_pwr#");
		have_en_lcd_pwr = 1;
	}

	if (turn_on && gpio_get_value(EN_LCD_PWR)) {     // LCD already on ?
		printk(KERN_DEBUG "xo_3_lcd_configure_io: LCD already on\n");
		return;
	}

	if (!configure_done) {
	        printk(KERN_DEBUG "xo_3_lcd_configure_io -- configuring\n");
		gpio_direction_output(EN_LCD_PWR, 0);
		gpio_request_array(ARRAY_AND_SIZE(lcd_gpios));
		configure_done = 1;
	}
}

static void xo_3_lcd_on(void)
{
	/* start the sequence */
	gpio_set_value(LCDVCC_EN, 1);
	gpio_set_value(LCDVCC_EN_old, 1);
	gpio_set_value(STBYB_, 1);
	udelay(500);
	gpio_set_value(LCD_RST_, 1);
	gpio_set_value(EN_LCD_PWR, 1);
	msleep(50);
	gpio_set_value(LCD_RST_, 0);
	udelay(50);
	gpio_set_value(LCD_RST_, 1);
	msleep(120);  // leave time before backlight, per datasheet
}

static void xo_3_lcd_off(void)
{
	gpio_set_value(STBYB_, 0);
	msleep(100);
	gpio_set_value(EN_LCD_PWR, 0);
	msleep(50);
	gpio_set_value(LCD_RST_, 0);
	gpio_set_value(LCDVCC_EN, 0);
	gpio_set_value(LCDVCC_EN_old, 0);
}

static void xo_3_lcd_set_power(struct plat_lcd_data *pd, unsigned int power)
{
	printk(KERN_DEBUG "xo_3_lcd_set_power:  setting power %d\n", power);
	xo_3_lcd_configure_io(power);
	if (power)
		xo_3_lcd_on();
	else
		xo_3_lcd_off();
}

static struct plat_lcd_data lcd_data = {
	.set_power = xo_3_lcd_set_power,
};

static struct platform_device xo_3_lcd = {
	.name = "platform-lcd",
	.id   = -1,
	.dev  = {
		.platform_data = &lcd_data,
		// .parent        = &mmp2_device_fb.dev,
	},
};

/*
 * Backlight
 */
#ifdef LATER_USE_PWM

/* this code currently requires other changes to kernel PWM
 * infrastructure from Marvell.  in particular, there's a quirk
 * -- PWM1 must be enabled and reset before PWM will work.
 */
static struct resource mmp2_resource_pwm2[] = {
	[0] = {
		.start	= 0xd401a400,
		.end	= 0xd401a40f,
		.flags	= IORESOURCE_MEM,
	},
};

static struct platform_device mmp2_device_pwm2 = {
	.name		= "mmp2-pwm",
	.id		= 1,
	.resource	= mmp2_resource_pwm2,
	.num_resources	= ARRAY_SIZE(mmp2_resource_pwm2),
};


static struct platform_pwm_backlight_data xo_3_pwm_backlight_data = {
	.pwm_id         = 1,
	.max_brightness = 16,
	.dft_brightness = 16,
	.pwm_period_ns  = 30923,
};

static struct platform_device xo_3_backlight = {
	.name = "pwm-backlight",
	.id   = -1,
	.dev  = {
		.parent        = &mmp2_device_pwm2.dev,
		.platform_data = &xo_3_pwm_backlight_data,
	},
};

static void xo_3_backlight_init(void)
{
    platform_device_register(&mmp2_device_pwm2);
}

#else


/*
 * shortcut to working PWM brightness control:  this depends on
 * OFW having initialized the PWM2 controller correctly.  it's
 * not clear whether future board revs will use this form of
 * backlight control, so i'd rather not bring in all the changes
 * necessary to support "real" setup until we know.
 */
#define PWM2_DUTY_CYCLE 0xd401a404
static u32 __iomem *xo_3_duty_cycle;

static void xo_3_bl_set_intensity(int intensity)
{
	printk(KERN_DEBUG "xo_3_lcd_set_power:  intensity %d\n", intensity);

	writel(0x11 * intensity, xo_3_duty_cycle);
}

static struct generic_bl_info xo_3_bl_info = {
	.name			= "xo-3-bl",
	.max_intensity		= 15,
	.default_intensity	= 15,
	.set_bl_intensity	= xo_3_bl_set_intensity,
};

static struct platform_device xo_3_backlight = {
	.name			= "generic-bl",
	.id			= 1,
	.dev = {
		.platform_data	= &xo_3_bl_info,
	},
};

static void xo_3_backlight_init(void)
{
	 xo_3_duty_cycle = ioremap(PWM2_DUTY_CYCLE , 1);
}

#endif  // LATER_USE_PWM


static struct i2c_board_info olpc_xo_3_twsi4_info[] = {
	[0] = {
		.type   = "exc7200_ts",
		.addr   = 0x04,
		.flags  = I2C_CLIENT_WAKE,
		.irq    = gpio_to_irq(99),
	},
};

static struct i2c_board_info olpc_xo_3_twsi2_info[] = {
	[0] = {
		.type	= "rtc_idt1338",
		.addr 	= 0x68,
	},
};

static struct i2c_board_info olpc_xo_3_twsi1_info[] = {
	[0] = {
		.type	= "alc5631",
		.addr	= 0x1a,
	},
};

// FIXME -- should be in a common file.
extern void olpc_xo_1_75_poweroff(void);
extern void olpc_xo_1_75_restart(char mode, const char *cmd);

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

static void __init mmp2_gpu_init(void)
{
#ifdef CONFIG_MMP2_GPU
        mmp2_gpu_resources[2].start = xo_3_graphics_base;
        mmp2_gpu_resources[2].end = xo_3_graphics_base + XO_3_GRAPHICS_MEM_SIZE - 1;

        platform_device_register(&mmp2_gpu);
#endif
}

static void __init olpc_xo_3_reserve(void)
{
    xo_3_graphics_base = memblock_alloc(XO_3_GRAPHICS_MEM_SIZE,
                                           XO_3_GRAPHICS_MEM_SIZE);
    memblock_free(xo_3_graphics_base, XO_3_GRAPHICS_MEM_SIZE);
    memblock_remove(xo_3_graphics_base, XO_3_GRAPHICS_MEM_SIZE);
    pr_info("Reserved memory (%d bytes at 0x%08lx)\n",
                   XO_3_GRAPHICS_MEM_SIZE, (unsigned long) xo_3_graphics_base);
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

	if (!root) {
		printk(KERN_WARNING "No device tree root found\n");
		return false;
	}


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

#ifdef LATER   // FIXME
	if (olpc_board_at_least(olpc_board(???))) {
		olpc_platform_info.flags |= OLPC_F_DCON;

		/* not all have * RAM to store the frozen screen.  */
		switch (olpc_platform_info.boardrev >> 4) {
		case 0x1a1: case 0x1a2: case 0x1a3: case 0x1b2: case 0x1b3:
			olpc_platform_info.flags |= OLPC_F_NO_DCON_RAM;
		}
	}
#endif

	of_node_put(root);

	return success;
}

static void __init olpc_init_early(void)
{
	setup_olpc_ofw_mapping();
	olpc_dt_build_devicetree();

	platform_detect();

}
extern struct olpc_platform_t olpc_platform_info;

static void __init olpc_xo_3_init(void)
{
	u32 twsi6_lcr;

	pm_power_off = olpc_xo_1_75_poweroff;
	arm_pm_restart = olpc_xo_1_75_restart;

	/* serial ports */
	/* don't bother creating /dev/ttyS0 -- it only appears on
	 * an unpopulated (and difficult to install) ribbon cable connector.
	 *  mmp2_add_uart(1);  // ttyS0: on the 20-pin jtag/debug connector
	 */
	mmp2_add_uart(3);  // ttyS2: normal console/debug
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
	mmp2_add_twsi(4, NULL, ARRAY_AND_SIZE(olpc_xo_3_twsi4_info));
	mmp2_add_twsi(2, NULL, ARRAY_AND_SIZE(olpc_xo_3_twsi2_info));
	mmp2_add_twsi(1, NULL, ARRAY_AND_SIZE(olpc_xo_3_twsi1_info));
	mmp2_add_twsi(6, NULL, ARRAY_AND_SIZE(olpc_xo_3_twsi6_info));

	platform_device_register(&olpc_xo_3_ec);

	platform_device_register(&olpc_xo_3_ehci);
	xo_3_ehci_u2h_fsic_init();

	platform_device_register(&olpc_xo_3_cam_i2c);
#ifdef LATER
	platform_device_register(&olpc_xo_3_dcon_i2c);
#endif
	platform_device_register(&xo_3_lcd);

	xo_3_backlight_init();
	platform_device_register(&xo_3_backlight);

	platform_device_register(&olpc_xo_3_camera);

	pxa_register_device(&mmp2_device_fb, &olpc_panel, sizeof(olpc_panel));

	mmp2_gpu_init();

	platform_device_register(&mmp2_device_rtc);

#ifdef HAVE_EXT_SD
	gpio_request(35, "ext_sd power");
	gpio_direction_output(35, 1);
	pxa_register_device(&mmp2_device_sdh0, &olpc_xo_3_ext_sd, sizeof(olpc_xo_3_ext_sd));
#endif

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
	pxa_register_device(&mmp2_device_sdh1, &olpc_xo_3_wlan, sizeof(olpc_xo_3_wlan));

	gpio_request(33, "int_usd power");
	gpio_direction_output(33, 1);
	pxa_register_device(&mmp2_device_sdh2, &olpc_xo_3_int_usd, sizeof(olpc_xo_3_int_usd));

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

MACHINE_START(OLPC_XO_3, "OLPC XO-3")
	.boot_params	= 0x00000100,
	.init_machine	= olpc_xo_3_init,
	.map_io		= mmp_map_io,
	.init_irq	= mmp2_init_irq,
	.timer		= &mmp2_timer,
	.init_early	= olpc_init_early,
    .reserve    = olpc_xo_3_reserve,
MACHINE_END
