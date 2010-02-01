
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


bool olpc_rfkill_state;

static int olpc_rfkill_set_block(void *data, bool blocked)
{
	extern void mmc_stop_host(struct mmc_host *);
	extern void mmc_start_host(struct mmc_host *);
	struct sdhci_host *olpc_rfkill_host = (struct sdhci_host *)data;

	if (blocked && !olpc_rfkill_state)
		mmc_stop_host(olpc_rfkill_host->mmc);
	else if (!blocked && olpc_rfkill_state)
		mmc_start_host(olpc_rfkill_host->mmc);

	olpc_rfkill_state = blocked;

	return 0;
}

static const struct rfkill_ops olpc_rfkill_ops = {
	.set_block = olpc_rfkill_set_block,
};

static int olpc_rfkill_probe(struct platform_device *pdev)
{
	int ret;

	struct rfkill *olpc_rfkill = rfkill_alloc("OLPC", 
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
