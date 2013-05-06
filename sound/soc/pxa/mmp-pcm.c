/*
 * linux/sound/soc/pxa/mmp-pcm.c
 *
 * Copyright (C) 2011 Marvell International Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 */
#include <linux/module.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/dma-mapping.h>
#include <linux/dmaengine.h>
#include <linux/platform_data/mmp_dma.h>
#include <linux/platform_data/mmp_audio.h>
#include <sound/pxa2xx-lib.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <mach/sram.h>
#include <sound/dmaengine_pcm.h>
#include <linux/of.h>

struct mmp_dma_data {
	int ssp_id;
	struct resource *dma_res;
	struct mmp_tdma_data tdma_data;
	struct device_node *of_node;
	int chan_id;
};

#define MMP_PCM_INFO (SNDRV_PCM_INFO_MMAP |	\
		SNDRV_PCM_INFO_MMAP_VALID |	\
		SNDRV_PCM_INFO_INTERLEAVED |	\
		SNDRV_PCM_INFO_PAUSE |		\
		SNDRV_PCM_INFO_RESUME)

#define MMP_PCM_FORMATS (SNDRV_PCM_FMTBIT_S16_LE | \
			 SNDRV_PCM_FMTBIT_S24_LE | \
			 SNDRV_PCM_FMTBIT_S32_LE)

static struct snd_pcm_hardware mmp_pcm_hardware[] = {
	{
		.info			= MMP_PCM_INFO,
		.formats		= MMP_PCM_FORMATS,
		.period_bytes_min	= 1024,
		.period_bytes_max	= 2048,
		.periods_min		= 2,
		.periods_max		= 32,
		.buffer_bytes_max	= 4096,
		.fifo_size		= 32,
	},
	{
		.info			= MMP_PCM_INFO,
		.formats		= MMP_PCM_FORMATS,
		.period_bytes_min	= 1024,
		.period_bytes_max	= 2048,
		.periods_min		= 2,
		.periods_max		= 32,
		.buffer_bytes_max	= 4096,
		.fifo_size		= 32,
	},
};

static int mmp_pcm_hw_params(struct snd_pcm_substream *substream,
			      struct snd_pcm_hw_params *params)
{
	struct mmp_dma_data *dma_data = snd_dmaengine_pcm_get_data(substream);
	struct dma_chan *chan = snd_dmaengine_pcm_get_chan(substream);
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct pxa2xx_pcm_dma_params *dma_params;
	int ret;
	struct dma_slave_config slave_config;

	dma_params = snd_soc_dai_get_dma_data(rtd->cpu_dai, substream);
	if (!dma_params)
		return 0;

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S8:
		dma_data->tdma_data.bus_size = 8;
		break;
	case SNDRV_PCM_FORMAT_S16_LE:
		dma_data->tdma_data.bus_size = 16;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		dma_data->tdma_data.bus_size = 24;
		break;
	case SNDRV_PCM_FORMAT_S32_LE:
		dma_data->tdma_data.bus_size = 32;
		break;
	default:
		return -EINVAL;
	}
	dma_data->tdma_data.pack_mod = true;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		slave_config.direction    = DMA_TO_DEVICE;
		slave_config.dst_addr     = dma_params->dev_addr;
		slave_config.dst_maxburst = 4;
	} else {
		slave_config.direction	  = DMA_FROM_DEVICE;
		slave_config.src_addr	  = dma_params->dev_addr;
		slave_config.src_maxburst = 4;
	}

	ret = dmaengine_slave_config(chan, &slave_config);
	if (ret)
		return ret;

	snd_pcm_set_runtime_buffer(substream, &substream->dma_buffer);

	return 0;
}

static bool filter(struct dma_chan *chan, void *param)
{
	struct mmp_dma_data *dma_data = param;
	struct device *dev = chan->device->dev;
	bool found = false;

	if (dma_data->dma_res) {
		char *devname;
		devname = kasprintf(GFP_KERNEL, "%s.%d", dma_data->dma_res->name,
				    dma_data->ssp_id);
		if ((strcmp(dev_name(dev), devname) == 0) &&
		    (chan->chan_id == dma_data->dma_res->start)) {
			found = true;
		}
		kfree(devname);
	} else {
		if ((dma_data->of_node == dev->of_node) &&
		    (chan->chan_id == dma_data->chan_id)){
			found = true;
		}
	}
	if (found)
		chan->private = &dma_data->tdma_data;

	return found;
}

static int mmp_pcm_open(struct snd_pcm_substream *substream)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct mmp_dma_data *dma_data;
	struct platform_device *pdev = to_platform_device(rtd->platform->dev);
#ifdef USE_PDATA
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;
	struct resource *r;
#endif
	int ret = 0;

	snd_soc_set_runtime_hwparams(substream,
				&mmp_pcm_hardware[substream->stream]);

	dma_data = devm_kzalloc(&pdev->dev,
			sizeof(struct mmp_dma_data), GFP_KERNEL);
	if (dma_data == NULL)
		return -ENOMEM;
 
#ifdef USE_PDATA
	r = platform_get_resource(pdev, IORESOURCE_DMA, substream->stream);
	if (!r) {
		ret = -EBUSY;
		goto out;
	}

	dma_data->ssp_id = cpu_dai->id;
	dma_data->dma_res = r;
#else
	dma_data->of_node = platform_get_drvdata(pdev);
	/* In mmp_tdma, channel 0 is playback, channel 1 is capture, */
	/* (coincidentally?) the same numbering as the SNDRV_PCM_STREAM_.. enum */
	dma_data->chan_id = substream->stream == SNDRV_PCM_STREAM_PLAYBACK ? 0 : 1;
#endif
	ret = snd_dmaengine_pcm_open(substream, filter, dma_data);
	if (ret)
		goto out;

	snd_dmaengine_pcm_set_data(substream, dma_data);

out:
	if (ret)
		devm_kfree(&pdev->dev, dma_data);
	return ret;
}

static int mmp_pcm_close(struct snd_pcm_substream *substream)
{
	snd_dmaengine_pcm_close(substream);
	return 0;
}

static int mmp_pcm_mmap(struct snd_pcm_substream *substream,
			 struct vm_area_struct *vma)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	unsigned long off = vma->vm_pgoff;

	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	return remap_pfn_range(vma, vma->vm_start,
		__phys_to_pfn(runtime->dma_addr) + off,
		vma->vm_end - vma->vm_start, vma->vm_page_prot);
}

struct snd_pcm_ops mmp_pcm_ops = {
	.open		= mmp_pcm_open,
	.close		= mmp_pcm_close,
	.ioctl		= snd_pcm_lib_ioctl,
	.hw_params	= mmp_pcm_hw_params,
	.trigger	= snd_dmaengine_pcm_trigger,
	.pointer	= snd_dmaengine_pcm_pointer,
	.mmap		= mmp_pcm_mmap,
};

static void mmp_pcm_free_dma_buffers(struct snd_pcm *pcm)
{
	struct snd_pcm_substream *substream;
	struct snd_dma_buffer *buf;
	int stream;
	struct gen_pool *gpool;

	gpool = sram_get_gpool("asram");
	if (!gpool)
		return;

	for (stream = 0; stream < 2; stream++) {
		size_t size = mmp_pcm_hardware[stream].buffer_bytes_max;

		substream = pcm->streams[stream].substream;
		if (!substream)
			continue;

		buf = &substream->dma_buffer;
		if (!buf->area)
			continue;
		gen_pool_free(gpool, (unsigned long)buf->area, size);
		buf->area = NULL;
	}

	return;
}

static int mmp_pcm_preallocate_dma_buffer(struct snd_pcm_substream *substream,
								int stream)
{
	struct snd_dma_buffer *buf = &substream->dma_buffer;
	size_t size = mmp_pcm_hardware[stream].buffer_bytes_max;
	struct gen_pool *gpool;

	buf->dev.type = SNDRV_DMA_TYPE_DEV;
	buf->dev.dev = substream->pcm->card->dev;
	buf->private_data = NULL;

	gpool = sram_get_gpool("asram");
	if (!gpool)
		return -ENOMEM;

	buf->area = (unsigned char *)gen_pool_alloc(gpool, size);
	if (!buf->area)
		return -ENOMEM;
	buf->addr = gen_pool_virt_to_phys(gpool, (unsigned long)buf->area);
	buf->bytes = size;
	return 0;
}

int mmp_pcm_new(struct snd_soc_pcm_runtime *rtd)
{
	struct snd_pcm_substream *substream;
	struct snd_pcm *pcm = rtd->pcm;
	int ret = 0, stream;

	for (stream = 0; stream < 2; stream++) {
		substream = pcm->streams[stream].substream;

		ret = mmp_pcm_preallocate_dma_buffer(substream,	stream);
		if (ret)
			goto err;
	}

	return 0;

err:
	mmp_pcm_free_dma_buffers(pcm);
	return ret;
}

struct snd_soc_platform_driver mmp_soc_platform = {
	.ops		= &mmp_pcm_ops,
	.pcm_new	= mmp_pcm_new,
	.pcm_free	= mmp_pcm_free_dma_buffers,
};

static __devinit int mmp_pcm_probe(struct platform_device *pdev)
{
	struct mmp_audio_platdata *pdata = pdev->dev.platform_data;
	struct device_node *np = pdev->dev.of_node;
	int pbbuf, pbper, capbuf, capper;

	pr_err("mmp_pcm_probe\n");
	/* FIXME: temporarily hacked buffer sizes to 32kb for XO-4.
	 * This should be fixed in the firmware (#12400) and later reverted, as it
	 * is too big for XO-1.75 and perhaps other platforms too. */
	pbbuf = 32 * 1024;
	pbper = 2048;
	capbuf = 32 * 1024;
	capper = 2048;
	if (np) {
		int proplen = 0;
		const __be32 *propval;
		struct device_node *of_node;

		of_node = of_parse_phandle(np, "adma-node", 0);
		if (!of_node) {
			printk(KERN_ERR "%s: missing adma-node property\n", __func__);
			return -ENODEV;
		}
		platform_set_drvdata(pdev, of_node);
		of_node_put(of_node);

		propval = of_get_property(np, "marvell,buffer-sizes", &proplen);
		if ((!!propval) && (proplen == 4 * sizeof(__be32))) {
			pbbuf = be32_to_cpup(propval++);
			pbper = be32_to_cpup(propval++);
			capbuf = be32_to_cpup(propval++);
			capper = be32_to_cpup(propval++);
		}
	} else if (pdata) {
		pbbuf = pdata->buffer_max_playback;
		pbper = pdata->period_max_playback;
		capbuf = pdata->buffer_max_capture;
		capper = pdata->period_max_capture;
        }

	/* We have determined experimentally that sound recording is bad when
	 * the first DMA period does not transfer data to an ASRAM address on
	 * an 8kb boundary.
	 * As genpool (the ASRAM manager) does not allow us to request specific
	 * alignments, just reduce the buffer sizes so that they neatly sit
	 * on 8kb boundaries, having the side effect that ASRAM pool
	 * allocations are 8kb aligned. */
	pbbuf &= ~0x1ffff
	capbuf &= ~0x1fff;

	mmp_pcm_hardware[SNDRV_PCM_STREAM_PLAYBACK].buffer_bytes_max = pbbuf;
	mmp_pcm_hardware[SNDRV_PCM_STREAM_PLAYBACK].period_bytes_max = pbper;
	mmp_pcm_hardware[SNDRV_PCM_STREAM_CAPTURE].buffer_bytes_max = capbuf;
	mmp_pcm_hardware[SNDRV_PCM_STREAM_CAPTURE].period_bytes_max = capper;

	return snd_soc_register_platform(&pdev->dev, &mmp_soc_platform);
}

static int __devexit mmp_pcm_remove(struct platform_device *pdev)
{
	snd_soc_unregister_platform(&pdev->dev);
	return 0;
}

static const struct of_device_id mmp_pcm_dt_ids[] = {
	{ .compatible = "marvell,mmp-pcm-audio", },
	{ },
};
MODULE_DEVICE_TABLE(of, mmp_pcm_ids);

static struct platform_driver mmp_pcm_driver = {
	.driver = {
		.name = "mmp-pcm-audio",
		.owner = THIS_MODULE,
                .of_match_table = mmp_pcm_dt_ids,
	},

	.probe = mmp_pcm_probe,
	.remove = __devexit_p(mmp_pcm_remove),
};

module_platform_driver(mmp_pcm_driver);

MODULE_AUTHOR("Leo Yan <leoy at marvell.com <http://lists.infradead.org/mailman/listinfo/linux-arm-kernel>>");
MODULE_DESCRIPTION("MMP Soc Audio DMA module");
MODULE_LICENSE("GPL");
