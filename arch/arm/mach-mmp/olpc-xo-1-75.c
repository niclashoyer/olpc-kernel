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
#include <linux/module.h>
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
#include <linux/platform_data/pxa_sdhci.h>
#include <mach/sram.h>
#include <linux/mmc/sdhci.h>
#include <linux/mmc/host.h>
#include <asm/olpc_ofw.h>
#include <linux/of_device.h>
#include <linux/of.h>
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

void olpc_xo_1_75_poweroff(void)
{
	u8 ec_cmd[8] = {0};
	ec_cmd[0] = CMD_POWER_OFF;

	olpc_xo_1_75_ec_cmd(ec_cmd, NULL, 0);
	ssleep(2);
}

void olpc_xo_1_75_restart(char mode, const char *cmd)
{
	u8 ec_cmd[8] = {0};
	ec_cmd[0] = CMD_POWER_CYCLE;

	olpc_xo_1_75_ec_cmd(ec_cmd, NULL, 0);
	ssleep(2);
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

bool __init olpc_platform_detect(void)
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

		olpc_platform_info.flags |= OLPC_F_DCON;
	} else {
		printk(KERN_WARNING "Board revision unknown!\n");
	}

	of_node_put(root);

	return success;
}

static void __init olpc_init_early(void)
{
	setup_olpc_ofw_mapping();
	olpc_dt_build_devicetree();

	olpc_platform_detect();

}
extern struct olpc_platform_t olpc_platform_info;

#ifndef CONFIG_OF
#define XENO_NR_IRQS (MMP_NR_IRQS + 48)
MACHINE_START(OLPC_XO_1_75, "OLPC XO-1.75")
	.atag_offset	= 0x00000100,
	.nr_irqs	= XENO_NR_IRQS,
	.map_io		= mmp_map_io,
	.init_irq	= mmp2_init_irq,
	.timer		= &mmp2_timer,
	.init_early	= olpc_init_early,
MACHINE_END
#endif
