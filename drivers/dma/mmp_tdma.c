/*
 * Driver For Marvell Two-channel DMA Engine
 *
 * Copyright:	Marvell International Ltd.
 *		Leo Yan <leoy at marvell.com <http://lists.infradead.org/mailman/listinfo/linux-arm-kernel>>
 *
 * The code contained herein is licensed under the GNU General Public
 * License. You may obtain a copy of the GNU General Public License
 * Version 2 or later at the following locations:
 *
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/interrupt.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>
#include <linux/dmaengine.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/platform_data/mmp_dma.h>
#include <mach/regs-icu.h>
#include <mach/sram.h>

#include "dmaengine.h"

/*
 * Two-Channel DMA registers
 */
#define TDBCR		0x00	/* Byte Count */
#define TDSAR		0x10	/* Src Addr */
#define TDDAR		0x20	/* Dst Addr */
#define TDNDPR		0x30	/* Next Desc */
#define TDCR		0x40	/* Control */
#define TDCP		0x60	/* Priority*/
#define TDCDPR		0x70	/* Current Desc */
#define TDIMR		0x80	/* Int Mask */
#define TDISR		0xa0	/* Int Status */

/* Two-Channel DMA Control Register */
#define TDCR_SSZ_8_BITS		(0x0 << 22)	/* Sample Size */
#define TDCR_SSZ_12_BITS	(0x1 << 22)
#define TDCR_SSZ_16_BITS	(0x2 << 22)
#define TDCR_SSZ_20_BITS	(0x3 << 22)
#define TDCR_SSZ_24_BITS	(0x4 << 22)
#define TDCR_SSZ_32_BITS	(0x5 << 22)
#define TDCR_SSZ_SHIFT		(0x1 << 22)
#define TDCR_SSZ_MASK		(0x7 << 22)
#define TDCR_SSPMOD		(0x1 << 21)	/* SSP MOD */
#define TDCR_ABR		(0x1 << 20)	/* Channel Abort */
#define TDCR_CDE		(0x1 << 17)	/* Close Desc Enable */
#define TDCR_PACKMOD		(0x1 << 16)	/* Pack Mode (ADMA Only) */
#define TDCR_CHANACT		(0x1 << 14)	/* Channel Active */
#define TDCR_FETCHND		(0x1 << 13)	/* Fetch Next Desc */
#define TDCR_CHANEN		(0x1 << 12)	/* Channel Enable */
#define TDCR_INTMODE		(0x1 << 10)	/* Interrupt Mode */
#define TDCR_CHAINMOD		(0x1 << 9)	/* Chain Mode */
#define TDCR_BURSTSZ_MSK	(0x7 << 6)	/* Burst Size */
#define TDCR_BURSTSZ_4B		(0x0 << 6)
#define TDCR_BURSTSZ_8B		(0x1 << 6)
#define TDCR_BURSTSZ_16B	(0x3 << 6)
#define TDCR_BURSTSZ_32B	(0x6 << 6)
#define TDCR_BURSTSZ_64B	(0x7 << 6)
#define TDCR_BURSTSZ_SQU_32B	(0x7 << 6)
#define TDCR_BURSTSZ_128B	(0x5 << 6)
#define TDCR_DSTDIR_MSK		(0x3 << 4)	/* Dst Direction */
#define TDCR_DSTDIR_ADDR_HOLD	(0x2 << 4)	/* Dst Addr Hold */
#define TDCR_DSTDIR_ADDR_INC	(0x0 << 4)	/* Dst Addr Increment */
#define TDCR_SRCDIR_MSK		(0x3 << 2)	/* Src Direction */
#define TDCR_SRCDIR_ADDR_HOLD	(0x2 << 2)	/* Src Addr Hold */
#define TDCR_SRCDIR_ADDR_INC	(0x0 << 2)	/* Src Addr Increment */
#define TDCR_DSTDESCCONT	(0x1 << 1)
#define TDCR_SRCDESTCONT	(0x1 << 0)

/* Two-Channel DMA Int Mask Register */
#define TDIMR_COMP		(0x1 << 0)

/* Two-Channel DMA Int Status Register */
#define TDISR_COMP		(0x1 << 0)

/*
 * Two-Channel DMA Descriptor Struct
 * NOTE: desc's buf must be aligned to 16 bytes.
 */
struct mmp_tdma_desc {
	u32 byte_cnt;
	u32 src_addr;
	u32 dst_addr;
	u32 nxt_desc;
};

enum mmp_tdma_type {
	MMP_AUD_TDMA = 0,
	PXA910_SQU,
};

#define TDMA_ALIGNMENT		3
#define TDMA_MAX_XFER_BYTES    SZ_64K

struct mmp_tdma_chan {
	struct device			*dev;
	struct dma_chan			chan;
	struct dma_async_tx_descriptor	desc;
	struct tasklet_struct		tasklet;

	struct mmp_tdma_desc		*desc_arr;
	phys_addr_t			desc_arr_phys;
	int				desc_num;
	enum dma_transfer_direction	dir;
	dma_addr_t			dev_addr;
	u32				burst_sz;
	enum dma_status			status;

	int				idx;
	enum mmp_tdma_type		type;
	int				irq;
	unsigned long			reg_base;

	size_t				buf_len;
	size_t				period_len;
	size_t				pos;

	/* Power management */
	u32 resume_desc;
	bool needs_resume;
};

#define TDMA_CHANNEL_NUM 2
struct mmp_tdma_device {
	struct device			*dev;
	void __iomem			*base;
	struct dma_device		device;
	struct mmp_tdma_chan		*tdmac[TDMA_CHANNEL_NUM];
	int				irq;
};

#define to_mmp_tdma_chan(dchan) container_of(dchan, struct mmp_tdma_chan, chan)

static u32 tdma_readl(struct mmp_tdma_chan *tdmac, int offset)
{
	return readl(tdmac->reg_base + offset);
}

static void tdma_writel(struct mmp_tdma_chan *tdmac, u32 value, int offset)
{
	writel(value, tdmac->reg_base + offset);
}

static void mmp_tdma_chan_set_desc(struct mmp_tdma_chan *tdmac, dma_addr_t phys)
{
	tdma_writel(tdmac, phys, TDNDPR);
	tdma_writel(tdmac, tdma_readl(tdmac, TDCR) | TDCR_FETCHND, TDCR);
}

static void mmp_tdma_enable_chan(struct mmp_tdma_chan *tdmac)
{
	/* enable irq */
	tdma_writel(tdmac, TDIMR_COMP, TDIMR);
	/* enable dma chan */
	tdma_writel(tdmac, tdma_readl(tdmac, TDCR) | TDCR_CHANEN, TDCR);
	tdmac->status = DMA_IN_PROGRESS;
}

static void mmp_tdma_disable_chan(struct mmp_tdma_chan *tdmac)
{
	tdma_writel(tdmac, tdma_readl(tdmac, TDCR) & ~TDCR_CHANEN, TDCR);
	tdmac->status = DMA_SUCCESS;
}

static int mmp_tdma_config_chan(struct mmp_tdma_chan *tdmac)
{
	struct mmp_tdma_data *tdma_data = tdmac->chan.private;
	unsigned int tdcr;

	mmp_tdma_disable_chan(tdmac);

	if (tdmac->dir == DMA_MEM_TO_DEV)
		tdcr = TDCR_DSTDIR_ADDR_HOLD | TDCR_SRCDIR_ADDR_INC;
	else if (tdmac->dir == DMA_DEV_TO_MEM)
		tdcr = TDCR_SRCDIR_ADDR_HOLD | TDCR_DSTDIR_ADDR_INC;
	else if (tdmac->dir == DMA_MEM_TO_MEM)
		tdcr = TDCR_SRCDIR_ADDR_INC  | TDCR_DSTDIR_ADDR_INC;
	else
		tdcr = TDCR_SRCDIR_ADDR_HOLD | TDCR_DSTDIR_ADDR_HOLD;

	if (tdmac->type == MMP_AUD_TDMA) {
		switch (tdmac->burst_sz) {
		case 4:
			tdcr |= TDCR_BURSTSZ_4B;
			break;
		case 8:
			tdcr |= TDCR_BURSTSZ_8B;
			break;
		case 16:
			tdcr |= TDCR_BURSTSZ_16B;
			break;
		case 32:
			tdcr |= TDCR_BURSTSZ_32B;
			break;
		case 64:
			tdcr |= TDCR_BURSTSZ_64B;
			break;
		case 128:
			tdcr |= TDCR_BURSTSZ_128B;
			break;
		default:
			dev_err(tdmac->dev, "mmp_tdma: unknown burst size.\n");
			return -EINVAL;
		}

		if (tdma_data->pack_mod)
			tdcr |= TDCR_PACKMOD;

		switch (tdma_data->bus_size) {
		case 8:
			tdcr |= TDCR_SSZ_8_BITS;
			break;
		case 12:
			tdcr |= TDCR_SSZ_12_BITS;
			break;
		case 16:
			tdcr |= TDCR_SSZ_16_BITS;
			break;
		case 20:
			tdcr |= TDCR_SSZ_20_BITS;
			break;
		case 24:
			tdcr |= TDCR_SSZ_24_BITS;
			break;
		case 32:
			tdcr |= TDCR_SSZ_32_BITS;
			break;
		default:
			dev_err(tdmac->dev, "mmp_tdma: unknown bus size.\n");
			return -EINVAL;
		}
	} else if (tdmac->type == PXA910_SQU) {
		tdcr |= TDCR_BURSTSZ_SQU_32B;
		tdcr |= TDCR_SSPMOD;
	}

	tdma_writel(tdmac, tdcr, TDCR);
	return 0;
}

static void mmp_tdma_resume_chan(struct mmp_tdma_chan *tdmac)
{
	/* After a system suspend, we don't reprogram/resume the channel
	 * until now. If we were to do it at system resume time, the audio
	 * device would not yet be set up, and this hardware is not happy
	 * if the DMA channel is configured before the audio device is running.
	 */
	if (tdmac->needs_resume) {
		tdmac->needs_resume = false;
		mmp_tdma_config_chan(tdmac);
		mmp_tdma_chan_set_desc(tdmac, tdmac->resume_desc);
		mmp_tdma_enable_chan(tdmac);
	} else {
		tdma_writel(tdmac, tdma_readl(tdmac, TDCR) | TDCR_CHANEN, TDCR);
		tdmac->status = DMA_IN_PROGRESS;
	}
}

static void mmp_tdma_pause_chan(struct mmp_tdma_chan *tdmac)
{
	tdma_writel(tdmac, tdma_readl(tdmac, TDCR) & ~TDCR_CHANEN, TDCR);
	tdmac->status = DMA_PAUSED;
}

static int mmp_tdma_clear_chan_irq(struct mmp_tdma_chan *tdmac)
{
	u32 reg = tdma_readl(tdmac, TDISR);

	if (reg & TDISR_COMP) {
		/* clear irq */
		reg &= ~TDISR_COMP;
		tdma_writel(tdmac, reg, TDISR);

		return 1;
	}
	return 0;
}

static irqreturn_t mmp_tdma_chan_handler(int irq, void *dev_id)
{
	struct mmp_tdma_chan *tdmac = dev_id;

	if (mmp_tdma_clear_chan_irq(tdmac)) {
		if (tdmac->buf_len == 0) {
			pr_err("%s: IRQ with buf_len == 0\n", __func__);
		} else {
			tdmac->pos = (tdmac->pos + tdmac->period_len) % tdmac->buf_len;
			tasklet_schedule(&tdmac->tasklet);
		}
		return IRQ_HANDLED;
	} else
		return IRQ_NONE;
}

static irqreturn_t mmp_tdma_int_handler(int irq, void *dev_id)
{
	struct mmp_tdma_device *tdev = dev_id;
	int i, ret;
	int irq_num = 0;

	for (i = 0; i < TDMA_CHANNEL_NUM; i++) {
		struct mmp_tdma_chan *tdmac = tdev->tdmac[i];

		ret = mmp_tdma_chan_handler(irq, tdmac);
		if (ret == IRQ_HANDLED)
			irq_num++;
	}

	if (irq_num)
		return IRQ_HANDLED;
	else
		return IRQ_NONE;
}

static void dma_do_tasklet(unsigned long data)
{
	struct mmp_tdma_chan *tdmac = (struct mmp_tdma_chan *)data;

	if (tdmac->desc.callback)
		tdmac->desc.callback(tdmac->desc.callback_param);

}

static void mmp_tdma_free_descriptor(struct mmp_tdma_chan *tdmac)
{
	struct gen_pool *gpool;
	int size = tdmac->desc_num * sizeof(struct mmp_tdma_desc);

	gpool = sram_get_gpool("asram");
	if (tdmac->desc_arr)
		gen_pool_free(gpool, (unsigned long)tdmac->desc_arr,
				size);
	tdmac->desc_arr = NULL;

	return;
}

static dma_cookie_t mmp_tdma_tx_submit(struct dma_async_tx_descriptor *tx)
{
	struct mmp_tdma_chan *tdmac = to_mmp_tdma_chan(tx->chan);

	mmp_tdma_chan_set_desc(tdmac, tdmac->desc_arr_phys);

	return 0;
}

static int mmp_tdma_alloc_chan_resources(struct dma_chan *chan)
{
	struct mmp_tdma_chan *tdmac = to_mmp_tdma_chan(chan);
	int ret;

	dma_async_tx_descriptor_init(&tdmac->desc, chan);
	tdmac->desc.tx_submit = mmp_tdma_tx_submit;

	if (tdmac->irq) {
		ret = devm_request_irq(tdmac->dev, tdmac->irq,
			mmp_tdma_chan_handler, IRQF_DISABLED, "tdma", tdmac);
		if (ret)
			goto err_request_irq;
	}

	return 0;

err_request_irq:
	mmp_tdma_free_descriptor(tdmac);
	return ret;
}

static void mmp_tdma_free_chan_resources(struct dma_chan *chan)
{
	struct mmp_tdma_chan *tdmac = to_mmp_tdma_chan(chan);

	mmp_tdma_disable_chan(tdmac);

	if (tdmac->irq)
		devm_free_irq(tdmac->dev, tdmac->irq, tdmac);

	mmp_tdma_free_descriptor(tdmac);
	return;
}


static struct dma_async_tx_descriptor *mmp_tdma_prep_slave_sg(
		struct dma_chan *chan, struct scatterlist *sgl,
		unsigned int sg_len, enum dma_transfer_direction direction,
		unsigned long flags, void *context)
{
	/*
	 * This operation is not supported on the TDMA controller
	 *
	 * However, we need to provide the function pointer to allow the
	 * device_control() method to work.
	 */
	return NULL;
}

static int mmp_tdma_alloc_descriptor(struct mmp_tdma_chan *tdmac)
{
	struct gen_pool *gpool;
	int size = tdmac->desc_num * sizeof(struct mmp_tdma_desc);

	gpool = sram_get_gpool("asram");
	if (!gpool)
		return -ENOMEM;

	tdmac->desc_arr = (void *)gen_pool_alloc(gpool, size);
	if (!tdmac->desc_arr)
		return -ENOMEM;

	tdmac->desc_arr_phys = gen_pool_virt_to_phys(gpool,
			(unsigned long)tdmac->desc_arr);

	return 0;
}

static struct dma_async_tx_descriptor *mmp_tdma_prep_dma_cyclic(
		struct dma_chan *chan, dma_addr_t dma_addr, size_t buf_len,
		size_t period_len, enum dma_transfer_direction direction,
		void *context)
{
	struct mmp_tdma_chan *tdmac = to_mmp_tdma_chan(chan);
	int num_periods = buf_len / period_len;
	int i = 0, buf = 0;
	int ret;

	if (tdmac->status != DMA_SUCCESS)
		return NULL;

	if (period_len > TDMA_MAX_XFER_BYTES) {
		dev_err(tdmac->dev,
				"maximum period size exceeded: %d > %d\n",
				period_len, TDMA_MAX_XFER_BYTES);
		goto err_out;
	}

	tdmac->status = DMA_IN_PROGRESS;
	tdmac->desc_num = num_periods;
	ret = mmp_tdma_alloc_descriptor(tdmac);
	if (ret < 0)
		goto err_out;

	while (buf < buf_len) {
		struct mmp_tdma_desc *desc = &tdmac->desc_arr[i];

		if (i + 1 == num_periods)
			desc->nxt_desc = tdmac->desc_arr_phys;
		else
			desc->nxt_desc = tdmac->desc_arr_phys +
				sizeof(*desc) * (i + 1);

		if (direction == DMA_MEM_TO_DEV) {
			desc->src_addr = dma_addr;
			desc->dst_addr = tdmac->dev_addr;
		} else {
			desc->src_addr = tdmac->dev_addr;
			desc->dst_addr = dma_addr;
		}
		desc->byte_cnt = period_len;
		dma_addr += period_len;
		buf += period_len;
		i++;
	}

	tdmac->buf_len = buf_len;
	tdmac->period_len = period_len;
	tdmac->pos = 0;

	return &tdmac->desc;

err_out:
	tdmac->status = DMA_ERROR;
	return NULL;
}

static int mmp_tdma_control(struct dma_chan *chan, enum dma_ctrl_cmd cmd,
		unsigned long arg)
{
	struct mmp_tdma_chan *tdmac = to_mmp_tdma_chan(chan);
	struct dma_slave_config *dmaengine_cfg = (void *)arg;
	int ret = 0;

	switch (cmd) {
	case DMA_TERMINATE_ALL:
		mmp_tdma_disable_chan(tdmac);
		break;
	case DMA_PAUSE:
		mmp_tdma_pause_chan(tdmac);
		break;
	case DMA_RESUME:
		mmp_tdma_resume_chan(tdmac);
		break;
	case DMA_SLAVE_CONFIG:
		if (dmaengine_cfg->direction == DMA_DEV_TO_MEM) {
			tdmac->dev_addr = dmaengine_cfg->src_addr;
			tdmac->burst_sz = dmaengine_cfg->src_maxburst;
		} else {
			tdmac->dev_addr = dmaengine_cfg->dst_addr;
			tdmac->burst_sz = dmaengine_cfg->dst_maxburst;
		}
		tdmac->dir = dmaengine_cfg->direction;
		return mmp_tdma_config_chan(tdmac);
	default:
		ret = -ENOSYS;
	}

	return ret;
}

static enum dma_status mmp_tdma_tx_status(struct dma_chan *chan,
			dma_cookie_t cookie, struct dma_tx_state *txstate)
{
	struct mmp_tdma_chan *tdmac = to_mmp_tdma_chan(chan);

	dma_set_residue(txstate, tdmac->buf_len - tdmac->pos);

	return tdmac->status;
}

static void mmp_tdma_issue_pending(struct dma_chan *chan)
{
	struct mmp_tdma_chan *tdmac = to_mmp_tdma_chan(chan);

	mmp_tdma_enable_chan(tdmac);
}

static int __devexit mmp_tdma_remove(struct platform_device *pdev)
{
	struct mmp_tdma_device *tdev = platform_get_drvdata(pdev);

	dma_async_device_unregister(&tdev->device);
	return 0;
}

static int mmp_tdma_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct mmp_tdma_device *tdev = platform_get_drvdata(pdev);
	int i;

	for (i = 0; i < TDMA_CHANNEL_NUM; i++) {
		struct mmp_tdma_chan *tdmac = tdev->tdmac[i];
		int count = 0;

		/* We can only suspend channels that have already been paused */
		if (tdmac->status != DMA_PAUSED)
			continue;

		while (tdma_readl(tdmac, TDISR) & TDISR_COMP) {
			if (++count > 100000)
				break;
			tdma_writel(tdmac, 0, TDISR);
		}

		/* We'll resume from the same descriptor we were in the middle
		 * of transferring. That might mean a bit of repeated audio,
		 * I doubt anyone will notice. */
		tdmac->resume_desc = tdma_readl(tdmac, TDCDPR);
		tdmac->needs_resume = true;
	}
	return 0;
}

static int __devinit mmp_tdma_chan_init(struct mmp_tdma_device *tdev,
						int idx, int irq, int type)
{
	struct mmp_tdma_chan *tdmac;

	if (idx >= TDMA_CHANNEL_NUM) {
		dev_err(tdev->dev, "too many channels for device!\n");
		return -EINVAL;
	}

	/* alloc channel */
	tdmac = devm_kzalloc(tdev->dev, sizeof(*tdmac), GFP_KERNEL);
	if (!tdmac) {
		dev_err(tdev->dev, "no free memory for DMA channels!\n");
		return -ENOMEM;
	}
	/*
	 * irq is zero if a single shared IRQ is being used, otherwise it
	 * is a nonzero per-channel IRQ.
	 */
	tdmac->irq	   = irq;
	tdmac->dev	   = tdev->dev;
	tdmac->chan.device = &tdev->device;
	tdmac->idx	   = idx;
	tdmac->type	   = type;
	tdmac->reg_base	   = (unsigned long)tdev->base + idx * 4;
	tdmac->status = DMA_SUCCESS;
	tdev->tdmac[tdmac->idx] = tdmac;
	tasklet_init(&tdmac->tasklet, dma_do_tasklet, (unsigned long)tdmac);

	/* add the channel to tdma_chan list */
	list_add_tail(&tdmac->chan.device_node,
			&tdev->device.channels);

	return 0;
}

static int __devinit mmp_tdma_probe(struct platform_device *pdev)
{
	const struct platform_device_id *id;
	enum mmp_tdma_type type;
	struct mmp_tdma_device *tdev;
	struct resource *iores;
	int i, ret;
	int irq[TDMA_CHANNEL_NUM] = { 0, };
	int chan_num = TDMA_CHANNEL_NUM;
	struct device_node *np;

	np = pdev->dev.of_node;
	if (np) {
		type = MMP_AUD_TDMA;
		pdev->dev.coherent_dma_mask = DMA_BIT_MASK(64);
	} else {
		id = platform_get_device_id(pdev);
		type = id->driver_data;
	}

	/* always have couple channels */
	tdev = devm_kzalloc(&pdev->dev, sizeof(*tdev), GFP_KERNEL);
	if (!tdev)
		return -ENOMEM;

	tdev->dev = &pdev->dev;

	/*
	 * There are two general possibilities - one IRQ or two.
	 * If there is one IRQ, we will install a single handler
	 * that demultiplexes it.  If there are two, we will install
	 * per-channel handler.
	 *
	 * In the two-IRQ case, it can be specified either as a single
	 * IRQ resource of size two, or as two separate size-one IRQ resources.
	 * Platform data can use the size-two representation; device
	 * tree can only specify (some number of) size-one IRQ resoures.
	 *
	 * In the following loop we populate the irq[] array with 0,
	 * 1, or 2 entries according to the number of specified IRQs.
	 */
	for (i = 0; i < chan_num; i++) {
 		iores = platform_get_resource(pdev, IORESOURCE_IRQ, i);
		if (!iores)
			return -EINVAL;

		irq[i] = iores->start;

		/*
		 * This handles the case where there is a single size-two IRQ
		 * resource specifying two consecutive IRQs.
		 */
		if (i == 0 && resource_size(iores) == chan_num) {
			irq[1] = iores->start + 1;
			break;
		}
	}

	/*
	 * Having populated the irq[] array, we determine the number of
	 * specified IRQs and thus decide whether to use shared or
	 * per-channel interrupt handling.
	 */

	/* We need at least one IRQ */
	if (irq[0] <= 0)
		return -EINVAL;

	if (irq[1] <= 0) {
		/* One IRQ available so use shared IRQ */
		tdev->irq = irq[0];

		/* Set per-channel IRQs to NoIRQ so they will not be installed */
		irq[0] = irq[1] = 0;
	} else {
		/* Two IRQs available so use per-channel IRQs */
		/* Set shared IRQ to NoIRQ */
		tdev->irq = 0;
	}

	iores = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!iores)
		return -EINVAL;

	tdev->base = devm_request_and_ioremap(&pdev->dev, iores);
	if (!tdev->base)
		return -EADDRNOTAVAIL;

	if (tdev->irq) {
		ret = devm_request_irq(&pdev->dev, tdev->irq,
			mmp_tdma_int_handler, IRQF_DISABLED, "tdma", tdev);
		if (ret)
			return ret;
	}

	dma_cap_set(DMA_SLAVE, tdev->device.cap_mask);
	dma_cap_set(DMA_CYCLIC, tdev->device.cap_mask);

	INIT_LIST_HEAD(&tdev->device.channels);

	/* initialize channel parameters */
	for (i = 0; i < chan_num; i++) {
		ret = mmp_tdma_chan_init(tdev, i, irq[i], type);
		if (ret)
			return ret;
	}

	tdev->device.dev = &pdev->dev;
	tdev->device.device_alloc_chan_resources =
					mmp_tdma_alloc_chan_resources;
	tdev->device.device_free_chan_resources =
					mmp_tdma_free_chan_resources;
	tdev->device.device_prep_slave_sg = mmp_tdma_prep_slave_sg;
	tdev->device.device_prep_dma_cyclic = mmp_tdma_prep_dma_cyclic;
	tdev->device.device_tx_status = mmp_tdma_tx_status;
	tdev->device.device_issue_pending = mmp_tdma_issue_pending;
	tdev->device.device_control = mmp_tdma_control;
	tdev->device.copy_align = TDMA_ALIGNMENT;

	dma_set_mask(&pdev->dev, DMA_BIT_MASK(64));
	platform_set_drvdata(pdev, tdev);

	ret = dma_async_device_register(&tdev->device);
	if (ret) {
		dev_err(tdev->device.dev, "unable to register\n");
		return ret;
	}

	dev_info(tdev->device.dev, "initialized\n");
	return 0;
}

static const struct dev_pm_ops mmp_tdma_pm_ops = {
	.suspend_noirq = mmp_tdma_suspend,
};

static const struct platform_device_id mmp_tdma_id_table[] = {
	{ "mmp-adma",	MMP_AUD_TDMA },
	{ "pxa910-squ",	PXA910_SQU },
	{ },
};

static const struct of_device_id mmp_tdma_dt_ids[] = {
	{ .compatible = "marvell,mmp-audio-dma", },
	{ },
};
MODULE_DEVICE_TABLE(of, mmp_tdma_dt_ids);

static struct platform_driver mmp_tdma_driver = {
	.driver		= {
		.name	= "mmp-tdma",
		.owner  = THIS_MODULE,
		.pm     = &mmp_tdma_pm_ops,
                .of_match_table = mmp_tdma_dt_ids,
	},
	.id_table	= mmp_tdma_id_table,
	.probe		= mmp_tdma_probe,
	.remove		= __devexit_p(mmp_tdma_remove),
};

module_platform_driver(mmp_tdma_driver);

MODULE_DESCRIPTION("MMP Two-Channel DMA Driver");
MODULE_LICENSE("GPL");
