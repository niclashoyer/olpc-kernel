
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/string.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/kthread.h>
#include <linux/freezer.h>
#include <linux/delay.h>
#include <linux/gpio.h>

#include <linux/nvram.h>
#include <linux/proc_fs.h>
#include <linux/sysfs.h>
#include <linux/backlight.h>
#include <linux/fb.h>
#include <linux/platform_device.h>
#include <linux/hwmon.h>
#include <linux/hwmon-sysfs.h>
#include <linux/input.h>
#include <linux/leds.h>
#include <linux/rfkill.h>
#include <asm/uaccess.h>

#include <asm/olpc.h>

#include <linux/dmi.h>
#include <linux/jiffies.h>
#include <linux/workqueue.h>
#include <linux/mmc/card.h>
#include <linux/mmc/host.h>
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/sdio_ids.h>

#include "../../mmc/host/sdhci.h"

static struct rfkill *olpc_rfkill;

#ifdef CONFIG_OLPC_XO_1

void olpc_rfkill_block_xo_1(bool blocked)
{
	rfkill_set_sw_state(olpc_rfkill, blocked);
}
EXPORT_SYMBOL(olpc_rfkill_block_xo_1);

void olpc_rfkill_device_add_xo_1(void)
{
	struct platform_device *pdev =
		platform_device_alloc("olpc-rfkill", 0);

	platform_device_add(pdev);
}
EXPORT_SYMBOL(olpc_rfkill_device_add_xo_1);


static int olpc_rfkill_set_block(void *data, bool blocked)
{
	if (blocked && olpc_ec_wlan_enabled())
		olpc_ec_disable_wlan();
	else if (!blocked && !olpc_ec_wlan_enabled())
		olpc_ec_enable_wlan();

	return 0;
}

#else
#ifdef CONFIG_OLPC_XO_1_5

bool olpc_rfkill_state;

static bool olpc_rfkill_pending_state;
static struct mmc_host *rfkill_mmc_host;

static void xo15_set_block_worker(struct work_struct *work)
{
	extern void mmc_stop_host(struct mmc_host *);
	extern void mmc_start_host(struct mmc_host *);

	if (olpc_rfkill_pending_state == olpc_rfkill_state)
		return; /* nothing to do */

	if (olpc_rfkill_pending_state)
		mmc_stop_host(rfkill_mmc_host);
	else if (!olpc_rfkill_pending_state)
		mmc_start_host(rfkill_mmc_host);

	olpc_rfkill_state = olpc_rfkill_pending_state;
}
static DECLARE_WORK(xo15_set_block_work, xo15_set_block_worker);

static int olpc_rfkill_set_block(void *data, bool blocked)
{
	struct sdhci_host *host = data;

	if (work_pending(&xo15_set_block_work))
		return -EAGAIN;

	rfkill_mmc_host = host->mmc;
	olpc_rfkill_pending_state = blocked;
	schedule_work(&xo15_set_block_work);

	return 0;
}

#endif
#endif

static const struct rfkill_ops olpc_rfkill_ops = {
	.set_block = olpc_rfkill_set_block,
};

static int olpc_rfkill_probe(struct platform_device *pdev)
{
	int ret;

	olpc_rfkill = rfkill_alloc("OLPC",
			   &pdev->dev, 
			   RFKILL_TYPE_WLAN,
			   &olpc_rfkill_ops,
			   pdev->dev.platform_data);	

	if (!olpc_rfkill)
		return -ENOMEM;

	if((ret = rfkill_register(olpc_rfkill))) {
		rfkill_destroy(olpc_rfkill);
		return ret;
	}

	platform_set_drvdata(pdev, olpc_rfkill);

	return 0;
}

static int olpc_rfkill_remove(struct platform_device *pdev)
{
	struct rfkill *olpc_rfkill = platform_get_drvdata(pdev);

#ifdef CONFIG_OLPC_XO_1_5
	cancel_work_sync(&xo15_set_block_work);
#endif

	rfkill_unregister(olpc_rfkill);
	rfkill_destroy(olpc_rfkill);

	return 0;
}

struct platform_driver olpc_rfkill_driver = {
	.driver = {
		.name	= "olpc-rfkill",
		.owner	= THIS_MODULE,
	},		
	.probe		= olpc_rfkill_probe,
	.remove		= olpc_rfkill_remove,
};

static int __init olpc_rfkill_init(void)
{
	return platform_driver_register(&olpc_rfkill_driver);
}

static void olpc_rfkill_exit(void)
{
}

MODULE_AUTHOR("Deepak Saxena <dsaxena@laptop.org>");
MODULE_LICENSE("GPL");

module_init(olpc_rfkill_init);
module_exit(olpc_rfkill_exit);
