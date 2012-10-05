/*
 * sound/soc/mmp/mmp2-pcm.c
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */

#include <linux/module.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>
#include <linux/pm.h>
#include <linux/delay.h>
#include <sound/soc.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <mach/addr-map.h>

/*
 * - The audio interface SSPA (Synchronous Serial Port for Audio) has a FIFO,
 *   and data must be placed into that FIFO to be reproduced as audio, or
 *   be recovered from that FIFO as incoming capture data.
 *
 * - Special audio SRAM exists at physical address 0xe0000000, which can
 *   be accessed by the CPU with normal memory access instructions.
 *
 * - In order to write to the FIFO, data must first be placed in audio SRAM,
 *   and then the special ADMA (audio DMA) unit must be invoked to copy that
 *   data to the FIFO. Reads are similar: once data is in the FIFO, the ADMA
 *   unit must be instructed to copy that data to audio SRAM. Note that this
 *   ADMA unit is *not* dealing with main memory, therefore the usual Linux
 *   DMA API cannot be used.
 *
 * - The ADMA (audio DMA) units in the MMP2 are very similar to the MDMA
 *   (memory DMA) unit, and seem to have been created by modifying the
 *   MDMA unit to hardwire it into a corresponding SSPA unit.
 *
 * - Contrary to what the documentation suggests in a number of places,
 *   all ADMA descriptors have to be in audio SRAM -- descriptor fetches
 *   are always done from offset {desc_addr[13:4],4'b0000} in audio SRAM,
 *   and the upper 18 bits of descriptor addresses are ignored.
 *
 * - On channel 0, which is the playback channel, all DMA source
 *   addresses are interpreted as being in audio SRAM, and all DMA
 *   destination addresses are ignored entirely, as channel 0 is
 *   hardwired to feed into the corresponding SSPA unit's TX FIFO).
 *   Consequently, whether destination address increment or
 *   destination address hold mode is chosen makes no difference at all.
 *
 * - Similarly, for the capture channel (channel 1), all DMA source
 *   addresses are ignored (except that the source addresses do need
 *   to be 4-byte aligned), as the channel is hardwired to get its data
 *   from the corresponding SSPA unit's RX FIFO, and all DMA destination
 *   addresses are interpreted as being in audio SRAM.
 *
 * - Just to make the above crystal clear: the ADMA units *cannot* access
 *   main memory. Their sole purpose is to move data between the audio FIFO and
 *   the audio SRAM.
 *
 * - In order to access the audio SRAM, this driver uses standard memory
 *   access - effectively memcpy(). This is suboptimal. It is possible that
 *   the normal MDMA units can be used to copy data between main memory and
 *   the audio SRAM. This has not been tested, but if it works, this would
 *   be a sensible improvement to the driver - effectively allowing audio
 *   data to flow all the way from main memory to audio SRAM to the FIFO
 *   without requiring the CPU to copy data.
 *
 * - Many thanks to Mitch Bradley for painfully arriving at the above
 *   realisations while developing the OFW driver, and also for explaining
 *   them to us.
 */

#define CH0_SRC_ADDR_OFF		0x0010
#define CH1_DEST_ADDR_OFF		0x0024
#define CH0_NEXT_DESC_PTR_OFF		0x0030
#define CH1_NEXT_DESC_PTR_OFF		0x0034
#define CH0_CTRL_OFF			0x0040
#define CH1_CTRL_OFF			0x0044
#define  CTRL_SSZ_8BIT			 0x00000000
#define  CTRL_SSZ_12BIT			 0x00400000
#define  CTRL_SSZ_16BIT			 0x00800000
#define  CTRL_SSZ_20BIT			 0x00c00000
#define  CTRL_SSZ_24BIT			 0x01000000
#define  CTRL_SSZ_32BIT			 0x01400000
#define  CTRL_ABORT			 0x00100000
#define  CTRL_PACKMOD			 0x00010000
#define  CTRL_CHANACT			 0x00004000
#define  CTRL_FETCH_NEXT_DESC		 0x00002000
#define  CTRL_CHANEN			 0x00001000
#define  CTRL_DST_HOLD			 0x00000020
#define  CTRL_SRC_HOLD			 0x00000008
#define CH0_INT_MASK_OFF		0x0080
#define CH1_INT_MASK_OFF		0x0084
#define CH0_INT_STATUS_OFF		0x00a0
#define CH1_INT_STATUS_OFF		0x00a4

/*
 * Hackery to work around some extreme IRQ weirdness.  In short: sometimes
 * the second DMA controller decides to start interrupting without any
 * real provocation.  It happens predictably at suspend time, but can
 * come about at other times as well.  Note that this happens even though
 * IRQs from that device are masked.  The "solution" is to read the
 * status register once on spurious interrupts to make it shut up.  That
 * requires device 0 to reach into device 1's registers, since device 1
 * is not active or even existing in the system.
 */

#ifndef CONFIG_SND_MMP3_SOC
#define OLPC_IRQ_HACK
#endif

struct mmp2_pcm_priv {
	int	id;
	int	irq;
	size_t	period;
	void	*regs;
#ifdef OLPC_IRQ_HACK
	void	*d1regs;
#endif
};

struct mmp2_adma_desc {
	u32	byte_count;
	u32	src_addr;
	u32	dst_addr;
	u32	next_desc;
};

/*
 * The audio DMA area is 32K; it is divided equally between the two
 * possible audio devices.  Each device then splits it further into
 * playback and capture buffers, leading to 8K for each.
 *
 * 256 bytes for descriptors allows 16 periods, which is plenty.
 *
 * ...except that on the XO 1.75 we know that the second device will
 * never exist, so we dedicate the full ADMA area to device 0.
 */
#ifdef CONFIG_SND_MMP3_SOC
#define AUDIO_SRAM_BASE			0xd1030000
#define SUBSTREAM_SRAM_BYTES	32768
#define SUBSTREAM_DESC_BYTES	512
#define SUBSTREAM_AUDIO_BYTES	(SUBSTREAM_SRAM_BYTES - SUBSTREAM_DESC_BYTES)

#else
#define AUDIO_SRAM_BASE			0xe0000000
#ifdef CONFIG_MMP2_AUDIO_SINGLE_DEV
#define SUBSTREAM_SRAM_BYTES	16384
#define SUBSTREAM_DESC_BYTES	512
#else
#define SUBSTREAM_SRAM_BYTES	8192
#define SUBSTREAM_DESC_BYTES	256
#endif
#define SUBSTREAM_AUDIO_BYTES	(SUBSTREAM_SRAM_BYTES - SUBSTREAM_DESC_BYTES)
#endif

static const struct snd_pcm_hardware mmp2_pcm_hardware = {
	.info			= SNDRV_PCM_INFO_MMAP |
				  SNDRV_PCM_INFO_MMAP_VALID |
				  SNDRV_PCM_INFO_INTERLEAVED |
				  SNDRV_PCM_INFO_PAUSE,

	.formats		= SNDRV_PCM_FMTBIT_S8 |
				  SNDRV_PCM_FMTBIT_S16_LE |
				  SNDRV_PCM_FMTBIT_S20_3LE |
				  SNDRV_PCM_FMTBIT_S24_LE |
				  SNDRV_PCM_FMTBIT_S32_LE,

	.rates			= SNDRV_PCM_RATE_8000_192000,
	.rate_min		= SNDRV_PCM_RATE_8000,
	.rate_max		= SNDRV_PCM_RATE_192000,

	.channels_min		= 1,
	.channels_max		= 2,

	.buffer_bytes_max	= SUBSTREAM_AUDIO_BYTES,
	.period_bytes_min	= 4,
	.period_bytes_max	= 4096,
	.periods_min		= 1,
	.periods_max		= SUBSTREAM_DESC_BYTES /
					sizeof(struct mmp2_adma_desc),
};

static struct mmp2_pcm_priv *
get_mmp2_pcm_priv(struct snd_pcm_substream *substream)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;

	return dev_get_drvdata(rtd->platform->dev);
}

static irqreturn_t mmp2_pcm_dma_irq(int irq, void *dev_id)
{
	struct snd_pcm_substream *substream = dev_id;
	struct mmp2_pcm_priv *priv = get_mmp2_pcm_priv(substream);
	void *reg;
#ifdef OLPC_IRQ_HACK
	u32 irq0, irq1;
#endif
	printk (".........mmp2_pcm_DMA_IRQ\n");
	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		reg = priv->regs + CH0_INT_STATUS_OFF;
	else
		reg = priv->regs + CH1_INT_STATUS_OFF;

	if (__raw_readl(reg) & 1) {
		__raw_writel(0, reg);
		snd_pcm_period_elapsed(substream);
		return IRQ_HANDLED;
	}
#ifdef OLPC_IRQ_HACK
	/*
	 * If we got interrupted for an unknown reason, take a quick
	 * peak at what the other audio device is saying.  Simply reading
	 * the registers will be enough to shut it up.  What we'll see
	 * in the log is that this device is signaling an interrupt, even
	 * though IRQs are masked.  Such fun.
	 */
	irq0 = __raw_readl(priv->d1regs + CH0_INT_STATUS_OFF);
	irq1 = __raw_readl(priv->d1regs + CH1_INT_STATUS_OFF);
	if ((irq0 & 0x01) || (irq1 & 0x01)) {
		printk(KERN_ERR "mmp2 spurious d2 int pb %x/%x ca %x/%x\n",
			irq0, __raw_readl(priv->d1regs + CH0_INT_MASK_OFF),
			irq1, __raw_readl(priv->d1regs + CH1_INT_MASK_OFF));
		__raw_writel(0, priv->d1regs + CH0_INT_STATUS_OFF);
		__raw_writel(0, priv->d1regs + CH1_INT_STATUS_OFF);
		return IRQ_HANDLED;
	}
#endif
	return IRQ_NONE;
}

static int mmp2_pcm_open(struct snd_pcm_substream *substream)
{
	struct mmp2_pcm_priv *priv = get_mmp2_pcm_priv(substream);
	int ret;
	
	snd_soc_set_runtime_hwparams(substream, &mmp2_pcm_hardware);
	printk ("mmp2_pcm_open: about to request interrupt\n");
	ret = request_irq(priv->irq, mmp2_pcm_dma_irq,
			  IRQF_SHARED, "mmp2-pcm-audio", substream);
	if (ret < 0){
	  printk ("mmp2_pcm_open: error = %d\n", ret);
		return ret;
	}
	printk ("mmp2_pcm_open: exit without error\n");
	return 0;
}

/*
 * Wait until the device is demonstrably not running the DMA engine or
 * asserting an interrupt.
 */
static void mmp2_pcm_wait_idle(void *regs, int channel)
{
	int off = channel ? CH1_CTRL_OFF : CH0_CTRL_OFF;
	int count = 0;
	printk ("mmp2_pcm_wait_idle\n");
	/*
	 * In practice we don't seem to loop here; these bits clear
	 * almost immediately.
	 */
	while (__raw_readl(regs + off) & (CTRL_CHANACT|CTRL_ABORT)) {
		if (++count > 100000) {
			printk(KERN_ERR "Timeout: mmp2 pcm DMA abort\n");
			return;
		}
		udelay(10);
	}
	/*
	 * Sometimes we do find an unwanted IRQ pending.
	 */
	off = channel ? CH1_INT_STATUS_OFF : CH0_INT_STATUS_OFF;
	while (__raw_readl(regs + off) & 0x01) {
		if (++count > 100000) {
			printk(KERN_ERR "Timeout: mmp2 pcm IRQ clear\n");
			return;
		}
		__raw_writel(0, regs + off);
	}
}

/*
 * Reset the device to a quiescent state.
 */
static void mmp2_pcm_reset(void *regs, int channel)
{
	int ctrl;

	/*
	 * Disable both channels and mask interrupts.
	 */
	if (channel == SNDRV_PCM_STREAM_PLAYBACK) {
		ctrl = __raw_readl(regs + CH0_CTRL_OFF);
		ctrl = (ctrl & ~CTRL_CHANEN) | CTRL_ABORT;
		__raw_writel(ctrl, regs + CH0_CTRL_OFF);
		__raw_writel(0, regs + CH0_INT_MASK_OFF);
		__raw_readl(regs + CH0_INT_STATUS_OFF);
		__raw_writel(0, regs + CH0_INT_STATUS_OFF);
		mmp2_pcm_wait_idle(regs, 0);
	}
	else {
		ctrl = __raw_readl(regs + CH1_CTRL_OFF);
		ctrl = (ctrl & ~CTRL_CHANEN) | CTRL_ABORT;
		__raw_writel(ctrl, regs + CH1_CTRL_OFF);
		__raw_writel(0, regs + CH1_INT_MASK_OFF);
		__raw_readl(regs + CH1_INT_STATUS_OFF);
		__raw_writel(0, regs + CH1_INT_STATUS_OFF);
		mmp2_pcm_wait_idle(regs, 1);
	}
}

static int mmp2_pcm_close(struct snd_pcm_substream *substream)
{
	struct mmp2_pcm_priv *priv = get_mmp2_pcm_priv(substream);

	mmp2_pcm_reset(priv->regs, substream->stream);
	printk ("mmp2_pcm close\n");
	free_irq(priv->irq, substream);

	return 0;
}

/*
 * Organize the DMA descriptors according to the period that ALSA
 * has selected for us.
 */
static void mmp2_pcm_setup_dma(struct snd_pcm_substream *substream,
		size_t period)
{
	struct snd_dma_buffer *buf = &substream->dma_buffer;
	size_t totsize = substream->runtime->dma_bytes;
	struct mmp2_adma_desc *dma_desc;
	dma_addr_t dma_buff_phys, next_desc_phys;

	dma_desc = (void *)buf->area + SUBSTREAM_AUDIO_BYTES;
	next_desc_phys = buf->addr + SUBSTREAM_AUDIO_BYTES;
	dma_buff_phys = buf->addr;
	do {
		next_desc_phys += sizeof(struct mmp2_adma_desc);

		if (period > totsize)
			period = totsize;

		dma_desc->byte_count = period;
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			dma_desc->src_addr = dma_buff_phys;
			dma_desc->dst_addr = 0xfffffffc;
		} else {
			dma_desc->src_addr = 0xfffffffc;
			dma_desc->dst_addr = dma_buff_phys;
		}
		dma_desc->next_desc = next_desc_phys;
		dma_desc++;
		dma_buff_phys += period;
	} while (totsize -= period);
	dma_desc[-1].next_desc = buf->addr + SUBSTREAM_AUDIO_BYTES;
}


static int mmp2_pcm_hw_params(struct snd_pcm_substream *substream,
			      struct snd_pcm_hw_params *params)
{
	struct mmp2_pcm_priv *priv = get_mmp2_pcm_priv(substream);

	priv->period = params_period_bytes(params);
	snd_pcm_set_runtime_buffer(substream, &substream->dma_buffer);
	substream->runtime->dma_bytes = params_buffer_bytes(params);

	return 0;
}

static int mmp2_pcm_hw_free(struct snd_pcm_substream *substream)
{
	snd_pcm_set_runtime_buffer(substream, NULL);

	return 0;
}

static int mmp2_pcm_trigger(struct snd_pcm_substream *substream, int cmd)
{
	u32 ctrl;
	struct mmp2_pcm_priv *priv = get_mmp2_pcm_priv(substream);
	void *regs = priv->regs;
	struct snd_dma_buffer *buf = &substream->dma_buffer;
	u32 desc_addr;

	switch (substream->runtime->format) {
	case SNDRV_PCM_FORMAT_S8:
		ctrl = CTRL_SSZ_8BIT;
		break;
	case SNDRV_PCM_FORMAT_S16_LE:
		ctrl = CTRL_SSZ_16BIT;
		break;
	case SNDRV_PCM_FORMAT_S20_3LE:
		ctrl = CTRL_SSZ_20BIT;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		ctrl = CTRL_SSZ_24BIT;
		break;
	case SNDRV_PCM_FORMAT_S32_LE:
		ctrl = CTRL_SSZ_32BIT;
		break;
	default:
		return -EINVAL;
	}

	ctrl |= CTRL_PACKMOD;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		ctrl |= CTRL_DST_HOLD;
	else
		ctrl |= CTRL_SRC_HOLD;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_STOP:
		ctrl |= CTRL_ABORT;
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			__raw_writel(ctrl, regs + CH0_CTRL_OFF);
			__raw_writel(0, regs + CH0_INT_MASK_OFF);
			mmp2_pcm_wait_idle(regs, 0);
		} else {
			__raw_writel(ctrl, regs + CH1_CTRL_OFF);
			__raw_writel(0, regs + CH1_INT_MASK_OFF);
			mmp2_pcm_wait_idle(regs, 1);
		}
		break;

	case SNDRV_PCM_TRIGGER_START:

	  printk ("mmp2_pcm_trigger start: irq mask is %08x\n",
		  __raw_readl(0xfe2820c0));
		desc_addr = buf->addr + SUBSTREAM_AUDIO_BYTES;
		ctrl |= CTRL_FETCH_NEXT_DESC | CTRL_CHANEN;
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			__raw_writel(desc_addr, regs + CH0_NEXT_DESC_PTR_OFF);
			__raw_writel(1, regs + CH0_INT_MASK_OFF);
			__raw_writel(ctrl, regs + CH0_CTRL_OFF);
		} else {
			__raw_writel(desc_addr, regs + CH1_NEXT_DESC_PTR_OFF);
			__raw_writel(1, regs + CH1_INT_MASK_OFF);
			__raw_writel(ctrl, regs + CH1_CTRL_OFF);
		}
		break;

	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
			__raw_writel(ctrl, regs + CH0_CTRL_OFF);
		else
			__raw_writel(ctrl, regs + CH1_CTRL_OFF);
		break;

	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		ctrl |= CTRL_CHANEN;
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
			__raw_writel(ctrl, regs + CH0_CTRL_OFF);
		else
			__raw_writel(ctrl, regs + CH1_CTRL_OFF);
		break;

	default:
		return -EINVAL;
	}

	return 0;
}

static snd_pcm_uframes_t mmp2_pcm_pointer(struct snd_pcm_substream *substream)
{
	struct mmp2_pcm_priv *priv = get_mmp2_pcm_priv(substream);
	struct snd_dma_buffer *buf = &substream->dma_buffer;
	struct snd_pcm_runtime *runtime = substream->runtime;
	void *addr;
	int offset;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		addr = priv->regs + CH0_SRC_ADDR_OFF;
	else
		addr = priv->regs + CH1_DEST_ADDR_OFF;

	offset = __raw_readl(addr) - buf->addr;
	if (offset == SUBSTREAM_AUDIO_BYTES)
		offset = 0;

	return bytes_to_frames(runtime, offset);
}

/*
 * Use the prepare callback to set up the DMA registers.  The key
 * subtle point is that prepare() will be called after a resume, while
 * almost nothing else will.  Suspending the system wipes the ADMA area,
 * so we need to reinitialize things afterward.
 */
static int mmp2_pcm_prepare(struct snd_pcm_substream *substream)
{
	struct mmp2_pcm_priv *priv = get_mmp2_pcm_priv(substream);

	mmp2_pcm_setup_dma(substream, priv->period);
	return 0;
}

static int mmp2_pcm_mmap(struct snd_pcm_substream *substream,
			 struct vm_area_struct *vma)
{
	return remap_pfn_range(vma, vma->vm_start,
			       substream->dma_buffer.addr >> PAGE_SHIFT,
			       vma->vm_end - vma->vm_start, vma->vm_page_prot);
}

static struct snd_pcm_ops mmp2_pcm_ops = {
	.open		= mmp2_pcm_open,
	.close		= mmp2_pcm_close,
	.ioctl		= snd_pcm_lib_ioctl,
	.hw_params	= mmp2_pcm_hw_params,
	.prepare	= mmp2_pcm_prepare,
	.hw_free	= mmp2_pcm_hw_free,
	.trigger	= mmp2_pcm_trigger,
	.pointer	= mmp2_pcm_pointer,
	.mmap		= mmp2_pcm_mmap,
};

static u64 mmp2_pcm_dmamask = DMA_BIT_MASK(32);

static int
mmp2_pcm_preallocate_dma_buffer(struct snd_pcm *pcm, int id, int stream)
{
	struct snd_pcm_substream *substream = pcm->streams[stream].substream;
	struct snd_dma_buffer *buf = &substream->dma_buffer;
	u32 addr;

	addr = AUDIO_SRAM_BASE + (2 * id * SUBSTREAM_SRAM_BYTES);
	if (stream == SNDRV_PCM_STREAM_CAPTURE)
		addr += SUBSTREAM_SRAM_BYTES;

	buf->dev.type = SNDRV_DMA_TYPE_DEV;
	buf->dev.dev = pcm->card->dev;
	buf->area = ioremap(addr, SUBSTREAM_SRAM_BYTES);
	buf->addr = addr;
	buf->bytes = SUBSTREAM_AUDIO_BYTES;
	buf->private_data = NULL;

	return 0;
}

static int mmp2_pcm_new(struct snd_soc_pcm_runtime *rtd)
{
	struct mmp2_pcm_priv *priv = dev_get_drvdata(rtd->platform->dev);
	struct snd_soc_card *card = rtd->card;
	struct snd_soc_dai *dai = rtd->codec_dai;
	struct snd_pcm *pcm = rtd->pcm;
	int ret = 0;

	if (!card->dev->dma_mask)
		card->dev->dma_mask = &mmp2_pcm_dmamask;
	if (!card->dev->coherent_dma_mask)
		card->dev->coherent_dma_mask = DMA_BIT_MASK(64);

	if (dai->driver->playback.channels_min) {
		ret = mmp2_pcm_preallocate_dma_buffer(pcm, priv->id,
			SNDRV_PCM_STREAM_PLAYBACK);
		if (ret)
			goto out;
	}

	if (dai->driver->capture.channels_min) {
		ret = mmp2_pcm_preallocate_dma_buffer(pcm, priv->id,
			SNDRV_PCM_STREAM_CAPTURE);
		if (ret)
			goto out;
	}

out:
	return ret;
}

static void mmp2_pcm_free(struct snd_pcm *pcm)
{
	int stream;

	for (stream = 0; stream < 2; stream++) {
		struct snd_pcm_substream *substream;
		struct snd_dma_buffer *buf;

		substream = pcm->streams[stream].substream;
		if (substream == NULL)
			continue;

		buf = &substream->dma_buffer;
		if (buf->area == NULL)
			continue;

		iounmap(buf->area);
		buf->area = NULL;
	}
}

static struct snd_soc_platform_driver mmp2_pcm_driver = {
	.ops		= &mmp2_pcm_ops,
	.pcm_new	= mmp2_pcm_new,
	.pcm_free	= mmp2_pcm_free,
};

static int __devinit
mmp2_pcm_driver_platform_probe(struct platform_device *pdev)
{
	struct resource *res_mem;
	struct resource *res_irq;
	void *regs;
	struct mmp2_pcm_priv *priv;
	int ret; 

	res_mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (res_mem == NULL)
		return -EINVAL;
	res_irq = platform_get_resource(pdev, IORESOURCE_IRQ, 0);
	if (res_irq == NULL)
		return -EINVAL;
	regs = ioremap(res_mem->start, resource_size(res_mem));
	if (regs == NULL)
		return -EINVAL;
	mmp2_pcm_reset(regs, 0);
	mmp2_pcm_reset(regs, 1);

	priv = kzalloc(sizeof(*priv), GFP_KERNEL);
	if (priv == NULL) {
		iounmap(regs);
		return -ENOMEM;
	}

	priv->id = pdev->id;
	priv->irq = res_irq->start;
	priv->regs = regs;

	dev_set_drvdata(&pdev->dev, priv);

#ifdef OLPC_IRQ_HACK
	if (priv->id == 0)
		priv->d1regs = ioremap(0xd42a0900, 0x100);
#endif
	ret = snd_soc_register_platform(&pdev->dev, &mmp2_pcm_driver);

	return ret;
}

static int __devexit
mmp2_pcm_driver_platform_remove(struct platform_device *pdev)
{
	struct mmp2_pcm_priv *priv = dev_get_drvdata(&pdev->dev);

	iounmap(priv->regs);
	kfree(priv);

	snd_soc_unregister_platform(&pdev->dev);

	return 0;
}

#ifdef CONFIG_PM
/*
 * All we really do for platform-level suspend and resume is to stomp
 * on the device to ensure it won't start interrupting at inopportune
 * times.
 */
static int mmp2_pcm_platform_suspend(struct platform_device *pdev,
	pm_message_t state)
{
	struct mmp2_pcm_priv *priv = dev_get_drvdata(&pdev->dev);

	mmp2_pcm_reset(priv->regs, 0);
	mmp2_pcm_reset(priv->regs, 1);
#ifdef OLPC_IRQ_HACK
	mmp2_pcm_reset(priv->d1regs, 0);
	mmp2_pcm_reset(priv->d1regs, 1);
#endif
	return 0;
}

static int mmp2_pcm_platform_resume(struct platform_device *pdev)
{
#ifdef OLPC_IRQ_HACK
	struct mmp2_pcm_priv *priv = dev_get_drvdata(&pdev->dev);

	mmp2_pcm_reset(priv->d1regs, 0);
	mmp2_pcm_reset(priv->d1regs, 1);
#endif
	return 0;
}
#endif

static struct platform_driver mmp2_pcm_audio_driver = {
	.driver = {
		.name	= "mmp2-pcm-audio",
		.owner	= THIS_MODULE,
	},
	.probe		= mmp2_pcm_driver_platform_probe,
	.remove		= __devexit_p(mmp2_pcm_driver_platform_remove),
#ifdef CONFIG_PM
	.suspend	= mmp2_pcm_platform_suspend,
	.resume		= mmp2_pcm_platform_resume,
#endif
};

module_platform_driver(mmp2_pcm_audio_driver);

MODULE_AUTHOR("Lennert Buytenhek <buytenh@wantstofly.org>");
MODULE_DESCRIPTION("Marvell MMP2 PCM DMA module");
MODULE_LICENSE("GPL");
