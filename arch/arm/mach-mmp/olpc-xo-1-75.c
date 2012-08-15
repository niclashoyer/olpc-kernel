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
#include <linux/olpc-ec-1-75.h>
#include <linux/dma-mapping.h>
#include <linux/dma-contiguous.h>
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
#include "common.h"
#include <mach/soc_vmeta.h>
#ifdef CONFIG_PM
#include <linux/pm.h>
#endif
#ifdef CONFIG_ANDROID_PMEM
#include <plat/pmem.h>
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

/* Graphics Memory **********************************************************/
#define XO_1_75_GRAPHICS_MEM_SIZE SZ_64M
#define XO_1_75_VMETA_MEM_SIZE SZ_32M + SZ_16M + SZ_8M
#define XO_1_75_COHERENT_MEM_SIZE XO_1_75_GRAPHICS_MEM_SIZE + XO_1_75_VMETA_MEM_SIZE /* + SZ_8M */

/* EC command handling ******************************************************/
// NOTE! this is shared with xo-3 currently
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

static struct platform_device olpc_xo_1_75_ols = {
	.name		= "olpc-ols",
};

static struct platform_device olpc_xo_1_75_battery = {
	.name		= "olpc-battery",
};

/*
 * Accelerometer
 */
static struct i2c_board_info olpc_xo_1_75_B_twsi6_info[] = {
	[0] = {
		.type	= "lis3lv02d",
		.addr 	= 0x1d,
	},
};
static struct i2c_board_info olpc_xo_1_75_C_twsi6_info[] = {
	[0] = {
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
 * Lid and ebook switches
 */
struct olpc_switch_1_75_platform_data {
	int	gpio_ebook;
	int	gpio_lid;
};

static struct olpc_switch_1_75_platform_data olpc_xo_1_75_switch_platform_data = {
	.gpio_ebook	= 128,
	.gpio_lid	= 129,
};

static struct platform_device olpc_xo_1_75_switch = {
	.name		= "olpc-switch",
	.id		= 0,
	.dev		= {
		.platform_data	= &olpc_xo_1_75_switch_platform_data,
	},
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
	// .sensor_camera_powerdown = 144  // unimp, for 2nd source camera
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
	    	printk("setting up for WOL wakeups: %lx", mfpr);
	} else {
		mfpr |= MFPR_EDGE_CLEAR;
	    	printk("configuring for no WOL wakeups: %lx", mfpr);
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
	.caps		= MMC_CAP_CLOCK_GATE,
	.pm_caps	= 0,
	.clk_delay_cycles = 31,
};

static struct sdhci_pxa_platdata olpc_xo_1_75_wlan = {
	.max_speed	= 50000000,
	.quirks		= SDHCI_QUIRK_BROKEN_CARD_DETECTION,
	.flags		= PXA_FLAG_DISABLE_CLOCK_GATING,
	.caps		= MMC_CAP_NONREMOVABLE,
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

static struct i2c_board_info olpc_xo_1_75_twsi4_info_raydium[] = {
	[0] = {
		.type   = "raydium_ts",
		.addr   = 0x30,
		.flags  = I2C_CLIENT_WAKE,
		.irq    = gpio_to_irq(99),
	},
};

struct olpc_zforce_platform_data {
	int	gpio_reset;
	int	gpio_test;
	int	gpio_host_disable;
};

static struct olpc_zforce_platform_data olpc_zforce_platform_data = {
	.gpio_reset		= 152,
	.gpio_test		= 98,
	.gpio_host_disable	= 14,
};

static struct i2c_board_info olpc_xo_1_75_twsi4_info_zforce[] = {
	[0] = {
		.type   = "zforce",
		.addr   = 0x50,
		.flags  = I2C_CLIENT_WAKE,
		.irq    = gpio_to_irq(99),
		.platform_data = &olpc_zforce_platform_data,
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
	ec_cmd[0] = CMD_POWER_OFF;

	olpc_xo_1_75_ec_cmd(ec_cmd, NULL, 0);
}

void olpc_xo_1_75_restart(char mode, const char *cmd)
{
	u8 ec_cmd[8] = {0};
	ec_cmd[0] = CMD_POWER_CYCLE;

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
                .end    = MMP2_GPU_PHYS_BASE + 0x1000 - 1,
                .flags  = IORESOURCE_MEM,
        },
        {
                .name   = "gpu_mem",
                .start  = 0,
                .end    = 0 + XO_1_75_GRAPHICS_MEM_SIZE - 1,
                .flags  = IORESOURCE_MEM,
        },
};

static struct platform_device mmp2_gpu = {
        .name           = "galcore",
        .id             = 0,
        .num_resources  = ARRAY_SIZE(mmp2_gpu_resources),
        .resource       = mmp2_gpu_resources,
        .dev            = {
                .dma_mask               = &mmp2_gpu.dev.coherent_dma_mask,
                .coherent_dma_mask      = DMA_BIT_MASK(32),
        }
};

static void __init olpc_xo_1_75_reserve(void)
{
	platform_set_coherent_pool_size(XO_1_75_COHERENT_MEM_SIZE);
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

	if (olpc_board_at_least(olpc_board(0xb1))) {

		/* B1 and above models have a DCON */
		olpc_platform_info.flags |= OLPC_F_DCON;

		/* but not all have the RAM to store the frozen screen */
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
}
extern struct olpc_platform_t olpc_platform_info;

struct epitaph {
	u32	magic_1;
	u32	magic_2;
	u32	myself;
	u32	log_buf_len;
	u32	log_buf;
	u32	log_end;
};

static struct epitaph epitaph __attribute__((aligned(4096))) = {
	.magic_1 = 0x2163666f,
	.magic_2 = 0x72746821
};

#ifdef CONFIG_ANDROID_PMEM
static unsigned long pmem_size_cmdline = -1;
static int __init early_pmem(char *p)
{
	pr_debug("%s(%s)\n", __func__, p);
	pmem_size_cmdline=memparse(p , &p);
	return 0;
}
early_param("pmem_size", early_pmem);
#endif

static void __init olpc_xo_1_75_init(void)
{
	u32 twsi6_lcr;
#ifdef CONFIG_ANDROID_PMEM
	unsigned long pmem_size = SZ_32M;
#endif
	log_buf_olpc_setup(&epitaph.log_buf_len,
			   &epitaph.log_buf,
			   &epitaph.log_end);
	epitaph.myself = (u32) &epitaph;

	pm_power_off = olpc_xo_1_75_poweroff;
	arm_pm_restart = olpc_xo_1_75_restart;

	/* serial ports */
	/* don't bother creating /dev/ttyS0 -- it only appears on
	 * an unpopulated (and difficult to install) ribbon cable connector.
	 *  mmp2_add_uart(1);  // ttyS0: on the 20-pin jtag/debug connector
	 */
	if (ttyS2)
	    mmp2_add_uart(3);  // ttyS2: normal console/debug
	/*
	 * configure ttyS3, it might be useful under linux.  this is
	 * okay even if cforth is asked to keep control of the port,
	 * since usually the two uses can coexist -- if cforth owns
	 * the port, it gets all input, while output from both linux
	 * and cforth is comingled.  linux does, however, change the
	 * baudrate when booting, so if you need cforth and for some
	 * reason can't arrange to set the linux baud rate back to
	 * 115200 soon enough after booting, then don't use "ttyS3"
	 * kernel parameter.
	 */
	if (ttyS3)
	    mmp2_add_uart(4);  // ttyS3

	/* other on-chip devices */
	if (!olpc_board_at_least(olpc_board(0x3a1)))
	    mmp2_add_twsi(4, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi4_info_raydium));
	else
	    mmp2_add_twsi(4, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi4_info_zforce));
	mmp2_add_twsi(2, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi2_info));
	mmp2_add_twsi(1, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_twsi1_info));

	if (!olpc_board_at_least(olpc_board(0x1c1)))
	{
		/* The accelerometer on most A and B boards needs to run at
		 * 25kHz, due to lack of i2c pullups.  Write 0x1ff to the
		 * LCR for TWSI 6.  It's also (on most boards) an
		 * older chip, with a different address.
		 */
		u32 __iomem *tmp;
		tmp = ioremap (0xd4034028, 1);
		twsi6_lcr = readl(tmp);
		writel(twsi6_lcr | 0x1ff, tmp);
		iounmap (tmp);
		mmp2_add_twsi(6, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_B_twsi6_info));
	} else {
		mmp2_add_twsi(6, NULL, ARRAY_AND_SIZE(olpc_xo_1_75_C_twsi6_info));
	}

	platform_device_register(&olpc_xo_1_75_ec);

	platform_device_register(&olpc_xo_1_75_ehci);
	platform_device_register(&olpc_xo_1_75_cam_i2c);
	platform_device_register(&olpc_xo_1_75_dcon_i2c);
	platform_device_register(&olpc_xo_1_75_camera);
	platform_device_register(&olpc_xo_1_75_keyboard);
	platform_device_register(&olpc_xo_1_75_switch);

	pxa_register_device(&mmp2_device_fb, &olpc_dcon_panel, sizeof(olpc_dcon_panel));

	platform_device_register(&mmp2_gpu);
	platform_device_register(&mmp2_device_rtc);
	platform_device_register(&olpc_xo_1_75_leds_device);
	platform_device_register(&olpc_xo_1_75_ols);
	platform_device_register(&olpc_xo_1_75_battery);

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

	pxa_register_device(&mmp2_device_i2s0, NULL, 0);
	pxa_register_device(&mmp2_device_pcmaudio0, NULL, 0);

	pxa_register_device(&mmp2_device_vsram, &olpc_vsram_platdata, sizeof(olpc_vsram_platdata));
	pxa_register_device(&mmp2_device_vmeta, NULL, 0);

#ifdef CONFIG_ANDROID_PMEM
	if (pmem_size_cmdline != -1)
		pmem_size = pmem_size_cmdline;

	if (pmem_size > 0)
	       pxa_add_pmem("pmem_adsp", pmem_size, 0, 0, 0);
#endif
}

static const char *olpc_1_75_dt_compat[] __initdata = {
	"olpc,xo-1.75",
	NULL
};

MACHINE_START(OLPC_XO_1_75, "OLPC XO-1.75")
	/* Maintainer: Lennert Buytenhek <buytenh@wantstofly.org> */
	.boot_params	= 0x00000100,
	.init_machine	= olpc_xo_1_75_init,
	.map_io		= mmp_map_io,
	.init_irq	= mmp2_init_irq,
	.timer		= &mmp2_timer,
	.init_early	= olpc_init_early,
	.reserve	= olpc_xo_1_75_reserve,
	.dt_compat	= olpc_1_75_dt_compat,
MACHINE_END
