/*
 * linux/sound/soc/pxa/mmp-sspa.c
 * Base on pxa2xx-ssp.c
 *
 * Copyright (C) 2011 Marvell International Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */
#include <linux/init.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/slab.h>
#include <linux/pxa2xx_ssp.h>
#include <linux/io.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/initval.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/pxa2xx-lib.h>
#include "mmp-sspa.h"
#include "../../../arch/arm/mach-mmp/common.h"
#include "../../../arch/arm/mach-mmp/clock.h"

#include <mach/regs-audio.h>
#include <mach/regs-apmu.h>

/*
 * SSPA audio private data
 */
struct sspa_priv {
	struct ssp_device *sspa;
	struct pxa2xx_pcm_dma_params *dma_params;
	int dai_fmt;
	int running_cnt;
};

#define MMP_VCXO_VAL	26000000

/* XXX This needs to be in sspa_priv because there are two SSPAs */
static unsigned long aclk_rate = AUDIO_CLOCK_RATE_PRE_INIT;

/* audio pll -> audio clk */
static struct aclk_set ac_set_135mhz[] = {
/*   aclk    pdiv    o_m    o_p  *
 * --------- -----  -----  ----- */
{ 135475200,   1,     0,     0 },
{  33868800,   4,     0,     0 },
{  22579200,   6,     1,     1 },
{  16934400,   8,     1,     0 },
{  11289600,  12,     2,     1 },
{   8467200,  16,     2,     0 },
{   5644800,  24,     4,     1 },
};

static struct aclk_set ac_set_147mhz[] = {
/*   aclk    pdiv    o_m    o_p  *
 * --------- -----  -----  ----- */
{ 147456000,   1,     0,     0 },
{  36864000,   4,     0,     0 },
{  24576000,   6,     1,     1 },
{  18432000,   8,     1,     0 },
{  16384000,   9,     1,     2 },
{  12288000,  12,     2,     1 },
{   9216000,  16,     2,     0 },
{   8192000,  18,     2,     2 },
{   6144000,  24,     4,     1 },
{   4096000,  36,     4,     2 },
{   3072000,  48,     6,     1 },
{   2048000,  72,     6,     2 },
};

/* vcxo -> audio pll */
static struct apll_set ap_set[] = {
/*   vcxo    mclk  fbc    fra       aclk_set                    *
 * --------  ----  ----  -------  ----------------------------- */
{ 26000000,   0,    0,   0x8a18,  ARRAY_AND_SIZE(ac_set_135mhz) },
{ 26000000,   0,    1,   0x0da1,  ARRAY_AND_SIZE(ac_set_147mhz) },
{ 38400000,   1,    2,   0x8208,  ARRAY_AND_SIZE(ac_set_135mhz) },
{ 38400000,   1,    3,   0xaaab,  ARRAY_AND_SIZE(ac_set_147mhz) },
};


static void mmp_sspa_write_reg(struct ssp_device *sspa, u32 reg, u32 val)
{
	printk ("SSPA: %08x -> %02x\n", val, reg);

	__raw_writel(val, sspa->mmio_base + reg);
}

static u32 mmp_sspa_read_reg(struct ssp_device *sspa, u32 reg)
{
	u32 ret;
	ret =  __raw_readl(sspa->mmio_base + reg);
	return ret;

}

static void mmp_sspa_tx_enable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;

	sspa_sp = mmp_sspa_read_reg(sspa, SSPA_TXSP);
	sspa_sp |= SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	// pr_err("FORCING TX setup\n");
	// mmp_sspa_write_reg(sspa, SSPA_RXSP, 0x80f101f0); // RX off, not master
	// sspa_sp = 0x80f501f1;
	mmp_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
}

static void mmp_sspa_tx_disable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;

	sspa_sp = mmp_sspa_read_reg(sspa, SSPA_TXSP);
	sspa_sp &= ~SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	mmp_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
}

static void mmp_sspa_rx_enable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;

	sspa_sp = mmp_sspa_read_reg(sspa, SSPA_RXSP);
	sspa_sp |= SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	mmp_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);
}

static void mmp_sspa_rx_disable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;

	sspa_sp = mmp_sspa_read_reg(sspa, SSPA_RXSP);
	sspa_sp &= ~SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	mmp_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);
}

static int mmp_sspa_runtime_resume(struct device *dev)
{
	struct ssp_device *sspa = dev_get_drvdata(dev);
	return clk_prepare_enable(sspa->clk);
}

static int mmp_sspa_runtime_suspend(struct device *dev)
{
	struct ssp_device *sspa = dev_get_drvdata(dev);
	clk_disable_unprepare(sspa->clk);
	return 0;
}

static const struct dev_pm_ops mmp_sspa_pm __devinitconst = {
	SET_RUNTIME_PM_OPS(mmp_sspa_runtime_suspend, mmp_sspa_runtime_resume, NULL)
};

static void mmp_sspa_enable_clock(struct snd_pcm_substream *substream,
	struct snd_soc_dai *dai)
{
}

static int mmp_sspa_startup(struct snd_pcm_substream *substream,
	struct snd_soc_dai *dai)
{
	struct sspa_priv *sspa_priv = snd_soc_dai_get_drvdata(dai);
	struct ssp_device *sspa = sspa_priv->sspa;
	unsigned int val;

	//	val = __raw_readl(AUD_CTL);
	val = mmp_sspa_read_reg(sspa, SSPA_AUD_CTRL0);

	// __raw_writel(val | AUD_CTL_SYSCLK_ENA, AUD_CTL);
	mmp_sspa_write_reg(sspa, SSPA_AUD_CTRL0, val | AUD_CTL_SYSCLK_ENA);

	//	val = __raw_readl(AUD_CTL);
	val = mmp_sspa_read_reg(sspa, SSPA_AUD_CTRL0);

//	if (sspa->phys_base == 0xd42a0c00)
	  //__raw_writel(val | AUD_CTL_S1_ENA, AUD_CTL);
	  mmp_sspa_write_reg(sspa, SSPA_AUD_CTRL0, val | AUD_CTL_S1_ENA);
//	else
	  //		__raw_writel(val | AUD_CTL_S2_ENA, AUD_CTL);
//	  mmp_sspa_write_reg(sspa, SSPA_AUD_CTRL0, val | AUD_CTL_S2_ENA);

	return 0;
}

static void mmp_sspa_shutdown(struct snd_pcm_substream *substream,
	struct snd_soc_dai *dai)
{
	struct sspa_priv *sspa_priv = snd_soc_dai_get_drvdata(dai);
	struct ssp_device *sspa = sspa_priv->sspa;
	unsigned int val;

	//	val = __raw_readl(AUD_CTL);
	val = mmp_sspa_read_reg(sspa, SSPA_AUD_CTRL0);
//	if (sspa->phys_base == 0xd42a0c00)
	  //__raw_writel(val & ~AUD_CTL_S1_ENA, AUD_CTL);
	  mmp_sspa_write_reg(sspa, SSPA_AUD_CTRL0, val & ~AUD_CTL_S1_ENA);
//	else
	  //__raw_writel(val & ~AUD_CTL_S2_ENA, AUD_CTL);
//	  mmp_sspa_write_reg(sspa, SSPA_AUD_CTRL0, val & ~AUD_CTL_S2_ENA);

	val = mmp_sspa_read_reg(sspa, SSPA_AUD_CTRL0);
	mmp_sspa_write_reg(sspa, SSPA_AUD_CTRL0, val & ~AUD_CTL_SYSCLK_ENA);

	return;
}
static int audio_clk_setrate(struct ssp_device *sspa, unsigned long rate)
{
	int i, j;
	struct apll_set *ap_s;
	struct aclk_set *ac_s;
	unsigned long val;

	pr_debug("%s: rate %ld\n", __func__, rate);

	for (i = 0; i < ARRAY_SIZE(ap_set); i++) {

		/* find audio pll setting */
		ap_s = &ap_set[i];
		if (ap_s->vcxo != MMP_VCXO_VAL)
			continue;

		/* find audio clk setting */
		for (j = 0; j < ap_s->ac_num; j++) {
			ac_s = &ap_s->ac_set[j];
			if (ac_s->aclk == rate)
				goto found;
		}
	}

	printk(KERN_ERR "%s: no correct setting for audio clk\n", __func__);

	/* not found setting for the rate */
	return -EINVAL;

found:
	val = AUD_PLL_CTL1_CLK_SEL_AUDIO_PLL |
	      AUD_PLL_CTL1_PLL_LOCK |
	      AUD_PLL_CTL1_DIV_OCLK_PATTERN(ac_s->oclk_pattern);
	mmp_sspa_write_reg(sspa, SSPA_AUD_PLL_CTL1, val);

	val = AUD_PLL_CTL0_DIV_OCLK_MODULO(ac_s->oclk_modulo) |
	      AUD_PLL_CTL0_FRACT(ap_s->fract) |
	      AUD_PLL_CTL0_ENA_DITHER |
	      AUD_PLL_CTL0_DIV_FBCCLK(ap_s->fbcclk) |
	      AUD_PLL_CTL0_DIV_MCLK(ap_s->mclk) |
	      AUD_PLL_CTL0_PU;

/* HACK HACK FIXME - incorporate new code for MMP3 PLL setting */
	val |= 0x80000004;  /* Additional DIV_MCLK bits */

	mmp_sspa_write_reg(sspa, SSPA_AUD_PLL_CTL0, val);

	aclk_rate = rate;
	return 0;
}
/*
 * Set the SSP ports SYSCLK.
 */
static int mmp_sspa_set_dai_sysclk(struct snd_soc_dai *cpu_dai,
				    int clk_id, unsigned int freq, int dir)
{
	struct sspa_priv *sspa_priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = sspa_priv->sspa;
	int ret = 0;

	switch (clk_id) {
	case MMP_SSPA_CLK_AUDIO:
		ret = audio_clk_setrate(sspa, freq);
		if (ret)
			return ret;
		break;
	case MMP_SSPA_CLK_PLL:
	case MMP_SSPA_CLK_VCXO:
		/* not support yet */
		return -EINVAL;
	default:
		return -EINVAL;
	}

	return 0;
}
static int sysclk_setrate(struct ssp_device *sspa, unsigned long rate)
{
	int val, div;

	/* aclk not init yet */
	if (aclk_rate < 0)
		return 0;

	div = aclk_rate;
	do_div(div, rate);

	val = mmp_sspa_read_reg(sspa, SSPA_AUD_CTL);

	val &= ~AUD_CTL_SYSCLK_DIV_MASK;
	val |= AUD_CTL_SYSCLK_DIV(div);

	mmp_sspa_write_reg(sspa, SSPA_AUD_CTL, val);

	return 0;
}
static int sspa1_clk_setrate(struct ssp_device *sspa, unsigned long rate)
{
	int val, div;

	/* aclk not init yet */
	if (aclk_rate < 0)
		return 0;

	div = aclk_rate;
	do_div(div, rate);

	val = mmp_sspa_read_reg(sspa, SSPA_AUD_CTL);
	val &= ~AUD_CTL_S1_CLK_DIV_MASK;
	val |= AUD_CTL_S1_CLK_DIV(div);

	mmp_sspa_write_reg(sspa, SSPA_AUD_CTL, val);

	return 0;
}

#ifdef NOTDEF
/* XXX this isn't going to work right as-is because the SSPA2 clock regs are in SSPA1 */
static int sspa2_clk_setrate(struct ssp_device *sspa, unsigned long rate)
{
	int val, div;

	/* aclk not init yet */
	if (aclk_rate < 0)
		return 0;

	div = aclk_rate;
	do_div(div, rate);

	val = mmp_sspa_read_reg(sspa, SSPA_AUD_CTL);
	val &= ~AUD_CTL_S2_CLK_DIV_MASK;
	val |= AUD_CTL_S2_CLK_DIV(div);
	mmp_sspa_write_reg(sspa, SSPA_AUD_CTL, val);
	return 0;
}
#endif

static int mmp_sspa_set_dai_pll(struct snd_soc_dai *cpu_dai, int pll_id,
				 int source, unsigned int freq_in,
				 unsigned int freq_out)
{
	struct sspa_priv *sspa_priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = sspa_priv->sspa;
	int ret = 0;

	switch (pll_id) {
	case MMP_SYSCLK:
		sysclk_setrate(sspa, freq_out);
		if (ret)
			return ret;
		break;
	case MMP_SSPA_CLK:
//		if (sspa->phys_base == 0xd42a0c00)
		sspa1_clk_setrate(sspa, freq_out);
//		else
//			sspa2_clk_setrate(sspa, freq_out);
		if (ret)
			return ret;
		break;

	default:
		return -ENODEV;
	}

	return 0;
}

/*
 * Set up the sspa dai format. The sspa port must be inactive
 * before calling this function as the physical
 * interface format is changed.
 */
static int mmp_sspa_set_dai_fmt(struct snd_soc_dai *cpu_dai,
				 unsigned int fmt)
{
	struct sspa_priv *sspa_priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = sspa_priv->sspa;
	u32 sspa_sp, sspa_ctrl;

	/* check if we need to change anything at all */
	if (sspa_priv->dai_fmt == fmt)
		return 0;

	/* we can only change the settings if the port is not in use */
	if ((mmp_sspa_read_reg(sspa, SSPA_TXSP) & SSPA_SP_S_EN) ||
	    (mmp_sspa_read_reg(sspa, SSPA_RXSP) & SSPA_SP_S_EN)) {
		dev_err(&sspa->pdev->dev,
			"can't change hardware dai format: stream is in use\n");
		return -EINVAL;
	}

	/* reset port settings */
	sspa_sp   = SSPA_SP_WEN | SSPA_SP_S_RST | SSPA_SP_FFLUSH;
	sspa_ctrl = 0;

	switch (fmt & SND_SOC_DAIFMT_MASTER_MASK) {
	case SND_SOC_DAIFMT_CBS_CFS:
		sspa_sp |= SSPA_SP_MSL;
		break;
	case SND_SOC_DAIFMT_CBM_CFM:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		sspa_sp |= SSPA_SP_FSP;
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		sspa_sp |= SSPA_TXSP_FPER(63);
		sspa_sp |= SSPA_SP_FWID(31);
		sspa_ctrl |= SSPA_CTL_XDATDLY(1);
		break;
	default:
		return -EINVAL;
	}

	mmp_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
	mmp_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);

	sspa_sp &= ~(SSPA_SP_S_RST | SSPA_SP_FFLUSH);
	mmp_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
	mmp_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);

	/*
	 * FIXME: hw issue, for the tx serial port,
	 * can not config the master/slave mode;
	 * so must clean this bit.
	 * The master/slave mode has been set in the
	 * rx port.
	 */
	sspa_sp &= ~SSPA_SP_MSL;
	mmp_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);

	mmp_sspa_write_reg(sspa, SSPA_TXCTL, sspa_ctrl);
	mmp_sspa_write_reg(sspa, SSPA_RXCTL, sspa_ctrl);

	/* Since we are configuring the timings for the format by hand
	 * we have to defer some things until hw_params() where we
	 * know parameters like the sample size.
	 */
	sspa_priv->dai_fmt = fmt;
	return 0;
}

/*
 * Set the SSPA audio DMA parameters and sample size.
 * Can be called multiple times by oss emulation.
 */
static int mmp_sspa_hw_params(struct snd_pcm_substream *substream,
			       struct snd_pcm_hw_params *params,
			       struct snd_soc_dai *dai)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;
	struct sspa_priv *sspa_priv = snd_soc_dai_get_drvdata(dai);
	struct ssp_device *sspa = sspa_priv->sspa;
	struct pxa2xx_pcm_dma_params *dma_params;
	u32 sspa_ctrl;

	mmp_sspa_enable_clock(substream, dai);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		sspa_ctrl = mmp_sspa_read_reg(sspa, SSPA_TXCTL);
	else
		sspa_ctrl = mmp_sspa_read_reg(sspa, SSPA_RXCTL);

	sspa_ctrl &= ~SSPA_CTL_XFRLEN1_MASK;
	sspa_ctrl |= SSPA_CTL_XFRLEN1(params_channels(params) - 1);
	sspa_ctrl &= ~SSPA_CTL_XWDLEN1_MASK;
	sspa_ctrl |= SSPA_CTL_XWDLEN1(SSPA_CTL_32_BITS);
	sspa_ctrl &= ~SSPA_CTL_XSSZ1_MASK;

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S8:
		sspa_ctrl |= SSPA_CTL_XSSZ1(SSPA_CTL_8_BITS);
		break;
	case SNDRV_PCM_FORMAT_S16_LE:
		sspa_ctrl |= SSPA_CTL_XSSZ1(SSPA_CTL_16_BITS);
		break;
	case SNDRV_PCM_FORMAT_S20_3LE:
		sspa_ctrl |= SSPA_CTL_XSSZ1(SSPA_CTL_20_BITS);
		break;
	case SNDRV_PCM_FORMAT_S24_3LE:
		sspa_ctrl |= SSPA_CTL_XSSZ1(SSPA_CTL_24_BITS);
		break;
	case SNDRV_PCM_FORMAT_S32_LE:
		sspa_ctrl |= SSPA_CTL_XSSZ1(SSPA_CTL_32_BITS);
		break;
	default:
		return -EINVAL;
	}
// pr_err("FORCING SSPA FORMAT\n");
// sspa_ctrl = 0x80428042;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		mmp_sspa_write_reg(sspa, SSPA_TXCTL, sspa_ctrl);
		mmp_sspa_write_reg(sspa, SSPA_TXFIFO_LL, 0x1);
	} else {
		mmp_sspa_write_reg(sspa, SSPA_RXCTL, sspa_ctrl);
		mmp_sspa_write_reg(sspa, SSPA_RXFIFO_UL, 0x0);
	}

	dma_params = &sspa_priv->dma_params[substream->stream];
	dma_params->dev_addr = substream->stream == SNDRV_PCM_STREAM_PLAYBACK ?
				(sspa->phys_base + SSPA_TXD) :
				(sspa->phys_base + SSPA_RXD);
	snd_soc_dai_set_dma_data(cpu_dai, substream, dma_params);
	return 0;
}

static int mmp_sspa_trigger(struct snd_pcm_substream *substream, int cmd,
			     struct snd_soc_dai *dai)
{
	struct sspa_priv *sspa_priv = snd_soc_dai_get_drvdata(dai);
	struct ssp_device *sspa = sspa_priv->sspa;
	int ret = 0;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		/*
		 * whatever playback or capture, must enable rx.
		 * this is a hw issue, so need check if rx has been
		 * enabled or not; if has been enabled by another
		 * stream, do not enable again.
		 */
		if (!sspa_priv->running_cnt)
			mmp_sspa_rx_enable(sspa);

		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
			mmp_sspa_tx_enable(sspa);

		sspa_priv->running_cnt++;
		break;

	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		sspa_priv->running_cnt--;

		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
			mmp_sspa_tx_disable(sspa);

		/* have no capture stream, disable rx port */
		if (!sspa_priv->running_cnt)
			mmp_sspa_rx_disable(sspa);
		break;

	default:
		ret = -EINVAL;
	}

	return ret;
}

static int mmp_sspa_probe(struct snd_soc_dai *dai)
{
	struct sspa_priv *priv = dev_get_drvdata(dai->dev);

	snd_soc_dai_set_drvdata(dai, priv);
	return 0;

}

#define MMP_SSPA_RATES SNDRV_PCM_RATE_8000_192000
#define MMP_SSPA_FORMATS (SNDRV_PCM_FMTBIT_S8 | \
		SNDRV_PCM_FMTBIT_S16_LE | \
		SNDRV_PCM_FMTBIT_S24_LE | \
		SNDRV_PCM_FMTBIT_S24_LE | \
		SNDRV_PCM_FMTBIT_S32_LE)

static struct snd_soc_dai_ops mmp_sspa_dai_ops = {
	.startup	= mmp_sspa_startup,
	.shutdown	= mmp_sspa_shutdown,
	.trigger	= mmp_sspa_trigger,
	.hw_params	= mmp_sspa_hw_params,
	.set_sysclk	= mmp_sspa_set_dai_sysclk,
	.set_pll	= mmp_sspa_set_dai_pll,
	.set_fmt	= mmp_sspa_set_dai_fmt,
};

struct snd_soc_dai_driver mmp_sspa_dai = {
	.probe = mmp_sspa_probe,
	.playback = {
		.channels_min = 1,
		.channels_max = 128,
		.rates = MMP_SSPA_RATES,
		.formats = MMP_SSPA_FORMATS,
	},
	.capture = {
		.channels_min = 1,
		.channels_max = 2,
		.rates = MMP_SSPA_RATES,
		.formats = MMP_SSPA_FORMATS,
	},
	.ops = &mmp_sspa_dai_ops,
};

static __devinit int asoc_mmp_sspa_probe(struct platform_device *pdev)
{
	struct sspa_priv *priv;
	struct resource *res;

	priv = devm_kzalloc(&pdev->dev,
				sizeof(struct sspa_priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->sspa = devm_kzalloc(&pdev->dev,
				sizeof(struct ssp_device), GFP_KERNEL);
	if (priv->sspa == NULL)
		return -ENOMEM;

	priv->dma_params = devm_kzalloc(&pdev->dev,
			2 * sizeof(struct pxa2xx_pcm_dma_params), GFP_KERNEL);
	if (priv->dma_params == NULL)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (res == NULL)
		return -ENOMEM;

	priv->sspa->phys_base = res->start;
	priv->sspa->mmio_base = devm_request_and_ioremap(&pdev->dev, res);
	if (priv->sspa->mmio_base == NULL)
		return -ENODEV;

	priv->sspa->clk = clk_get(&pdev->dev, NULL);
	if (IS_ERR(priv->sspa->clk)) {
		dev_err(&pdev->dev, "unable to get clock!\n");
		return (PTR_ERR(priv->sspa->clk));
	}

	priv->dai_fmt = (unsigned int) -1;
	platform_set_drvdata(pdev, priv);

	pm_runtime_enable(&pdev->dev);
	/* Need some error handling here, see tegra20_i2s.c */

	return snd_soc_register_dai(&pdev->dev, &mmp_sspa_dai);
}

static int __devexit asoc_mmp_sspa_remove(struct platform_device *pdev)
{
	struct sspa_priv *priv;

	pm_runtime_disable(&pdev->dev);
	snd_soc_unregister_dai(&pdev->dev);

        priv = platform_get_drvdata(pdev);
	clk_put(priv->sspa->clk);
	return 0;
}

static const struct of_device_id asoc_mmp_sspa_dt_ids[] = {
	{ .compatible = "marvell,mmp-sspa-dai", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, asoc_mmp_sspa_dt_ids);

static struct platform_driver asoc_mmp_sspa_driver = {
	.driver = {
		.name = "mmp-sspa-dai",
		.owner = THIS_MODULE,
                .of_match_table = asoc_mmp_sspa_dt_ids,
		.pm = &mmp_sspa_pm,
	},
	.probe = asoc_mmp_sspa_probe,
	.remove = __devexit_p(asoc_mmp_sspa_remove),
};

module_platform_driver(asoc_mmp_sspa_driver);

MODULE_AUTHOR("Leo Yan <leoy at marvell.com <http://lists.infradead.org/mailman/listinfo/linux-arm-kernel>>");
MODULE_DESCRIPTION("MMP SSPA SoC Interface");
MODULE_LICENSE("GPL");
