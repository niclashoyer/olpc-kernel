/*
 * linux/sound/soc/pxa/mmp2-sspa.c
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
#include <linux/of_device.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/initval.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>

#include <linux/io.h>

#include <linux/pxa2xx_ssp.h>
#include <sound/pxa2xx-lib.h>
#include "mmp-sspa.h"

#include "../../../arch/arm/mach-mmp/common.h"
#include "../../../arch/arm/mach-mmp/clock.h"

#include <mach/regs-apmu.h>
#include <mach/regs-sspa.h>
#include <mach/mmp_dma.h>

/* Use the older DMA scheme instead of the one from the mmp3-snapshot-2 tree */
#define OLD_DMA

/* This is needed because the two SSPAs are not exactly the same.
 * The clock control registers appear only in the SSPA1 register block,
 * and the SYSCLK output is only valid for SSPA1.
 */
enum sspa_num {
	MMP2_SSPA1 = 1,
	MMP2_SSPA2,
};

static void __iomem *mmp2_sspa_clk_mmio_base;
static int mmp2_sspa_is_mmp3;

/*
 * SSPA audio private data
 */
struct sspa_priv {
	struct ssp_device *sspa;
	unsigned int pll_freq;
	unsigned int sspa_freq;
	int dai_fmt;
	int suspend;
	int running_cnt;
/* Guarded by nonexistent config because not yet tested */
#ifdef CONFIG_MMP3_SSPA_PM
	uint32_t rxctrl;
	uint32_t rxsp;
	uint32_t rxfifo_ul;
	uint32_t rxint_mask;
	uint32_t txctrl;
	uint32_t txsp;
	uint32_t txfifo_ll;
	uint32_t txint_mask;
#endif

	struct pxa2xx_pcm_dma_params *dma_params;
};

static u32 mmp2_sspa_read_reg(struct ssp_device *sspa, u32 reg)
{
	//pr_err("%s: Reading %02x\n", __func__, reg);
	return __raw_readl(sspa->mmio_base + reg);
}

static void mmp2_sspa_write_reg(struct ssp_device *sspa, u32 reg, u32 val)
{
	//pr_err("%s: %02x <- %08x\n", __func__, reg, val);
	__raw_writel(val, sspa->mmio_base + reg);
}

static u32 mmp2_sspa_read_clk(u32 reg)
{
	//pr_err("%s: Reading %02x\n", __func__, reg);
	return __raw_readl(mmp2_sspa_clk_mmio_base + reg);
}

static void mmp2_sspa_write_clk(u32 val, u32 reg)
{
	//pr_err("%s: %02x <- %08x\n", __func__, reg, val);
	__raw_writel(val, mmp2_sspa_clk_mmio_base + reg);
}

static void mmp2_sspa_tx_enable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;

	sspa_sp = mmp2_sspa_read_reg(sspa, SSPA_TXSP);
	sspa_sp |= SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	sspa_sp &= ~SSPA_SP_S_RST;
	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
}

static void mmp2_sspa_tx_disable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;

	sspa_sp = mmp2_sspa_read_reg(sspa, SSPA_TXSP);
	sspa_sp |= SSPA_SP_WEN | SSPA_SP_FFLUSH | SSPA_SP_S_RST;
	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);

	sspa_sp &= ~SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);

	sspa_sp &= ~(SSPA_SP_FFLUSH | SSPA_SP_S_RST);
	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
}

static void mmp2_sspa_rx_enable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;
	sspa_sp = mmp2_sspa_read_reg(sspa, SSPA_RXSP);
	sspa_sp |= SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);
}

static void mmp2_sspa_rx_disable(struct ssp_device *sspa)
{
	unsigned int sspa_sp;

	sspa_sp = mmp2_sspa_read_reg(sspa, SSPA_RXSP);
	sspa_sp |= SSPA_SP_WEN | SSPA_SP_FFLUSH | SSPA_SP_S_RST;
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);

	sspa_sp &= ~SSPA_SP_S_EN;
	sspa_sp |= SSPA_SP_WEN;
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);

	sspa_sp &= ~(SSPA_SP_FFLUSH | SSPA_SP_S_RST);
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);
}

static void mmp2_sspa_clk_enable(struct ssp_device *sspa)
{
	unsigned int val;

	val = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);

	val |= (sspa->port_id == MMP2_SSPA1) ? SSPA_AUD_CTRL_S1_ENA : SSPA_AUD_CTRL_S2_ENA;

	mmp2_sspa_write_clk(val, SSPA_AUD_CTRL0);
}

static void mmp2_sspa_clk_disable(struct ssp_device *sspa)
{
	unsigned int val;

	val = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);

	val &= ~((sspa->port_id == MMP2_SSPA1) ? SSPA_AUD_CTRL_S1_ENA : SSPA_AUD_CTRL_S2_ENA);

	mmp2_sspa_write_clk(val, SSPA_AUD_CTRL0);
}

static void mmp2_sspa_sysclk_enable(struct ssp_device *sspa)
{
	unsigned int val;

	/* SYSCLK is only for SSPA1 */
	if (sspa->port_id == MMP2_SSPA2)
		return;

	val = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);
	val |= SSPA_AUD_CTRL_SYSCLK_ENA;
	mmp2_sspa_write_clk(val, SSPA_AUD_CTRL0);
}

#ifdef CONFIG_MMP3_SSPA_PM
static void mmp2_sspa_sysclk_disable(struct ssp_device *sspa)
{
	unsigned int val;

	/* SYSCLK is only for SSPA1 */
	if (sspa->port_id == MMP2_SSPA2)
		return;

	val = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);
	val &= ~AUD_CTL_SYSCLK_ENA;	/* AKA SSPA1_CLK_DIV2_EN */
	mmp2_sspa_write_clk(val, SSPA_AUD_CTRL0);
}
#endif

static void mmp2_sspa_dump_reg(struct ssp_device *sspa)
{
	dev_dbg(&sspa->pdev->dev, "RXD         %08x RXID        %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_RXD),
		mmp2_sspa_read_reg(sspa, SSPA_RXID));
	dev_dbg(&sspa->pdev->dev, "RXCTL       %08x RXSP        %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_RXCTL),
		mmp2_sspa_read_reg(sspa, SSPA_RXSP));
	dev_dbg(&sspa->pdev->dev, "RXFIFO_UL   %08x RXINT_MASK  %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_RXFIFO_UL),
		mmp2_sspa_read_reg(sspa, SSPA_RXINT_MASK));
	dev_dbg(&sspa->pdev->dev, "RXC         %08x RXFIFO_NOFS %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_RXC),
		mmp2_sspa_read_reg(sspa, SSPA_RXFIFO_NOFS));
	dev_dbg(&sspa->pdev->dev, "RXFIFO_SIZE %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_RXFIFO_SIZE));

	dev_dbg(&sspa->pdev->dev, "TXD         %08x TXID        %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_TXD),
		mmp2_sspa_read_reg(sspa, SSPA_TXID));
	dev_dbg(&sspa->pdev->dev, "TXCTL       %08x TXSP        %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_TXCTL),
		mmp2_sspa_read_reg(sspa, SSPA_TXSP));
	dev_dbg(&sspa->pdev->dev, "TXFIFO_LL   %08x TXINT_MASK  %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_TXFIFO_LL),
		mmp2_sspa_read_reg(sspa, SSPA_TXINT_MASK));
	dev_dbg(&sspa->pdev->dev, "TXC         %08x TXFIFO_NOFS %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_TXC),
		mmp2_sspa_read_reg(sspa, SSPA_TXFIFO_NOFS));
	dev_dbg(&sspa->pdev->dev, "TXFIFO_SIZE %08x\n",
		mmp2_sspa_read_reg(sspa, SSPA_TXFIFO_SIZE));

	return;
}

/*
 * Use of the pm_runtime system lets us enable and disable
 * power to the audio island at the right places within
 * the overall sequencing of the various ASoC components -
 * platform, dai, etc.  The ASoC frameword calls the
 * runtime_resume op before any of the subordinate components
 * that need audio island power and clocks, and call the
 * runtime_suspend op when done with those components.
 */
static int mmp2_sspa_runtime_resume(struct device *dev)
{
	struct sspa_priv *priv = dev_get_drvdata(dev);
	struct ssp_device *sspa = priv->sspa;

	/* This is the clock external to the SSPA, in the PMUA */
	/* The external enable routine may also power on the audio island  */
	return clk_prepare_enable(sspa->clk);
}

static int mmp2_sspa_runtime_suspend(struct device *dev)
{
	struct sspa_priv *priv = dev_get_drvdata(dev);
	struct ssp_device *sspa = priv->sspa;

	/* This is the clock external to the SSPA, in the PMUA */
	/* The external disable routine may also power off the audio island */
	clk_disable_unprepare(sspa->clk);
	return 0;
}

static const struct dev_pm_ops mmp2_sspa_pm __devinitconst = {
	SET_RUNTIME_PM_OPS(mmp2_sspa_runtime_suspend, mmp2_sspa_runtime_resume, NULL)
};

#ifndef OLD_DMA
static struct mmp2_adma_params mmp2_pcm_adma_params[] = {
	[0] = {
		.name = "SSPA1 PCM out",
	},
	[1] = {
		.name = "SSPA1 PCM in",
	},
	[2] = {
		.name = "SSPA2 PCM out",
	},
	[3] = {
		.name = "SSPA2 PCM in",
	},
};

static struct mmp2_adma_params*
mmp2_sspa_get_dma_params(int id, struct ssp_device *sspa, int width, int out)
{
	struct mmp2_adma_params *dma;
	int index;

	index = (id << 1) + (!out);
	if (index >= ARRAY_SIZE(mmp2_pcm_adma_params))
		return NULL;

	dma = &mmp2_pcm_adma_params[index];
	dma->dcmd = (out ? (TDCR_DSTDIR_ADDR_HOLD | TDCR_SRCDIR_ADDR_INC) :
			   (TDCR_SRCDIR_ADDR_HOLD | TDCR_DSTDIR_ADDR_INC)) |
		    TDCR_PACKMOD | TDCR_BURSTSZ_4B | TDCR_FETCHND | width;
	dma->dma_ch = out ? sspa->drcmr_tx : sspa->drcmr_rx;
	dma->dev_addr = out ? (sspa->phys_base + SSPA_TXD) :
			      (sspa->phys_base + SSPA_RXD);
	return dma;
}
#endif

static int mmp3_sspa_startup(struct snd_pcm_substream *substream,
			     struct snd_soc_dai *cpu_dai)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = priv->sspa;

	if (!cpu_dai->active)
		mmp2_sspa_clk_enable(sspa);

	return 0;
}

static void mmp3_sspa_shutdown(struct snd_pcm_substream *substream,
	struct snd_soc_dai *dai)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(dai);
	struct ssp_device *sspa = priv->sspa;

	if (dai->active) /* another stream active */
		return;

	mmp2_sspa_clk_disable(sspa);

	/* When the SSPA is off, other code might power off the audio island
	 * Should that happen, the SSPA register settings will be lost,
	 * so we mustn't assume that we still know the settings.
	 */
	priv->dai_fmt = (unsigned int) -1;

	return;
}
#ifdef CONFIG_MMP3_SSPA_PM

static uint32_t aud_ctrl;
static uint32_t aud_pll_ctrl0;
static uint32_t aud_pll_ctrl1;

static int mmp3_sspa_suspend(struct snd_soc_dai *cpu_dai)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = priv->sspa;

	pr_debug("%s: sspa id = %d\n", __func__, cpu_dai->id);

	/* other card's dai link has suspended already */
	if (priv->suspend)
		return 0;

	if (!cpu_dai->active)
		mmp2_sspa_clk_enable(priv)

	priv->rxctrl      = mmp2_sspa_read_reg(sspa, SSPA_RXCTL);
	priv->rxsp        = mmp2_sspa_read_reg(sspa, SSPA_RXSP);
	priv->rxfifo_ul   = mmp2_sspa_read_reg(sspa, SSPA_RXFIFO_UL);
	priv->rxint_mask  = mmp2_sspa_read_reg(sspa, SSPA_RXINT_MASK);

	priv->txctrl      = mmp2_sspa_read_reg(sspa, SSPA_TXCTL);
	priv->txsp        = mmp2_sspa_read_reg(sspa, SSPA_TXSP);
	priv->txfifo_ll   = mmp2_sspa_read_reg(sspa, SSPA_TXFIFO_LL);
	priv->txint_mask  = mmp2_sspa_read_reg(sspa, SSPA_TXINT_MASK);

	pr_debug("rxctrl %x rxsp %x rxfifo_ul %x rxint_mask %x\n",
		priv->rxctrl, priv->rxsp,
		priv->rxfifo_ul, priv->rxint_mask);
	pr_debug("txctrl %x txsp %x txfifo_ll %x txint_mask %x\n",
		priv->txctrl, priv->txsp,
		priv->txfifo_ll, priv->txint_mask);

	if (cpu_dai->id == MMP2_SSPA1) {
		aud_ctrl      = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);
		aud_pll_ctrl0 = mmp2_sspa_read_clk(SSPA_AUD_PLL_CTL0);
		aud_pll_ctrl1 = mmp2_sspa_read_clk(SSPA_AUD_PLL_CTL1);
		mmp2_sspa_sysclk_disable(sspa);
	}

	mmp2_sspa_tx_disable(sspa);
	mmp2_sspa_rx_disable(sspa);
	mmp2_sspa_clk_disable(sspa);
	priv->suspend = 1;
	return 0;
}

static int mmp3_sspa_resume(struct snd_soc_dai *cpu_dai)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = priv->sspa;
	u32 sspa_sp;

	pr_debug("%s: sspa id = %d\n", __func__, cpu_dai->id);

	if (!priv->suspend)
		return 0;

	if (cpu_dai->id == MMP2_SSPA1) {
		mmp2_sspa_write_clk(aud_ctrl,      SSPA_AUD_CTRL0);
		mmp2_sspa_write_clk(aud_pll_ctrl0, SSPA_AUD_PLL_CTL0);
		mmp2_sspa_write_clk(aud_pll_ctrl1, SSPA_AUD_PLL_CTL1);
		mmp2_sspa_sysclk_enable(sspa);
	}

	mmp2_sspa_clk_enable(sspa, cpu_dai->id);

	pr_debug("%s: aud_ctrl = %x, aud_pll_ctrl0 = %x, "
			"aud_pll_ctrl1 = %x\n",
			__func__,
			mmp2_sspa_read_clk(SSPA_AUD_CTRL0),
			mmp2_sspa_read_clk(SSPA_AUD_PLL_CTL0),
			mmp2_sspa_read_clk(SSPA_AUD_PLL_CTL1));

	pr_debug("rxctrl %x rxsp %x rxfifo_ul %x rxint_mask %x\n",
		priv->rxctrl, priv->rxsp,
		priv->rxfifo_ul, priv->rxint_mask);
	pr_debug("txctrl %x txsp %x txfifo_ll %x txint_mask %x\n",
		priv->txctrl, priv->txsp,
		priv->txfifo_ll, priv->txint_mask);

	sspa_sp = priv->rxsp | SSPA_SP_WEN |
		  SSPA_SP_FFLUSH | SSPA_SP_S_RST;
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);
	mmp2_sspa_write_reg(sspa, SSPA_RXCTL, priv->rxctrl);
	mmp2_sspa_write_reg(sspa, SSPA_RXFIFO_UL, priv->rxfifo_ul);
	mmp2_sspa_write_reg(sspa, SSPA_RXINT_MASK, priv->rxint_mask);
	sspa_sp &= ~(SSPA_SP_FFLUSH | SSPA_SP_S_RST);
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);

	sspa_sp = priv->txsp | SSPA_SP_WEN |
		  SSPA_SP_FFLUSH | SSPA_SP_S_RST;
	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
	mmp2_sspa_write_reg(sspa, SSPA_TXCTL, priv->txctrl);
	mmp2_sspa_write_reg(sspa, SSPA_TXFIFO_LL, priv->txfifo_ll);
	mmp2_sspa_write_reg(sspa, SSPA_TXINT_MASK, priv->txint_mask);
	sspa_sp &= ~(SSPA_SP_FFLUSH | SSPA_SP_S_RST);
	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);

	if (!cpu_dai->active)
		mmp2_sspa_clk_disable(sspa, cpu_dai->id);

	mmp2_sspa_dump_reg(sspa);
	priv->suspend = 0;
	return 0;
}

#else
#define mmp3_sspa_suspend	NULL
#define mmp3_sspa_resume	NULL
#endif

/*
 * Set the SSP ports SYSCLK.
 */
static int mmp3_sspa_set_dai_sysclk(struct snd_soc_dai *cpu_dai,
				    int clk_id, unsigned int freq, int dir)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = priv->sspa;
	int val, div;

	div = priv->sspa_freq;
	do_div(div, freq);
	pr_debug("%s: divider = %d\n", __func__, div);

	val  = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);
	val &= ~SSPA_AUD_CTRL_SYSCLK_DIV_MASK;
	val |= SSPA_AUD_CTRL_SYSCLK_DIV(div);
	mmp2_sspa_write_clk(val, SSPA_AUD_CTRL0);

	mmp2_sspa_sysclk_enable(sspa);

	return 0;
}

/*
 * Set the SSP clock dividers.
 */
static int mmp2_sspa_set_dai_clkdiv(struct snd_soc_dai *cpu_dai,
				    int div_id, int divisor)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
        struct ssp_device *sspa = priv->sspa;
	int val, numerator;

	val = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);
	if (sspa->port_id == MMP2_SSPA1) {
		val &= ~SSPA_AUD_CTRL_S1_CLK_DIV_MASK;
		val |= SSPA_AUD_CTRL_S1_CLK_DIV(divisor);
	} else {
		val &= ~SSPA_AUD_CTRL_S2_CLK_DIV_MASK;
		val |= SSPA_AUD_CTRL_S2_CLK_DIV(divisor);
	}
	mmp2_sspa_write_clk(val, SSPA_AUD_CTRL0);

	numerator = priv->pll_freq;
	do_div(numerator, divisor);
	priv->sspa_freq = numerator;

	return 0;
}

static int mmp2_sspa_set_pll(struct ssp_device *sspa, int mclk, int fbcclk,
			      int fract, int oclk_pattern, int oclk_modulo)
{
	u32 val;
	int i;

	/* Set this PLL_CTL0 register first because the PLL start or
	 * restart is triggered by the write to PLL_CTL1.  The
	 * PLL_CTL0 settings must be in place beforehand so the PLL
	 * will start at the correct frequency.  The PLL might not
	 * lock if they are written in the wrong order, if the
	 * preexisting value in PLL_CTL0 is inconsistent with the new
	 * setting of PLL_CTRL1.  Then subsequent register accesses
	 * can hang.
	 */
	val = SSPA_AUD_PLL_CTRL0_DIV_MCLK1(((mclk) & 0x2) >> 1) |
		SSPA_AUD_PLL_CTRL0_DIV_OCLK_MODULO(oclk_modulo) |
		SSPA_AUD_PLL_CTRL0_FRACT(fract) |
		SSPA_AUD_PLL_CTRL0_ENA_DITHER |
		SSPA_AUD_PLL_CTRL0_DIV_FBCCLK((fbcclk) & 0x3) |
		SSPA_AUD_PLL_CTRL0_DIV_MCLK((mclk) & 0x1) |
		SSPA_AUD_PLL_CTRL0_PU;

	mmp2_sspa_write_clk(val, SSPA_AUD_PLL_CTL0);

	/* The high bits of mclk and fbcclk will be 0 on MMP2 so the
	 * (nonexistent on MMP2) MSB fields will be set to 0
	 */
	val = SSPA_AUD_PLL_CTRL1_DIV_MCLK_MSB2(((mclk) & 0xc) >> 2) |
		SSPA_AUD_PLL_CTRL1_DIV_FBCCLK_MSB(((fbcclk) & 0x3c) >> 2) |
		SSPA_AUD_PLL_CTRL1_CLK_SEL_AUDIO_PLL |
		SSPA_AUD_PLL_CTRL1_DIV_OCLK_PATTERN(oclk_pattern);
	mmp2_sspa_write_clk(val, SSPA_AUD_PLL_CTL1);

	/* Wait for the hardware to set the "PLL is locked in" bit */
	for (i = 0; i < 50; i++) {
		val = mmp2_sspa_read_clk(SSPA_AUD_PLL_CTL1);
		if (val & SSPA_AUD_PLL_CTRL1_PLL_LOCK)
			goto pll_locked;
		udelay(10);
	}
	pr_err("%s: PLL did not lock\n", __func__);
	return -ENODEV;

pll_locked:
	val = mmp2_sspa_read_clk(SSPA_AUD_CTRL0);
	if (sspa->port_id == MMP2_SSPA1) {
		val &= ~SSPA_AUD_CTRL_S1_CLK_SEL_MASK;
		val |= SSPA_AUD_CTRL_S1_CLK_SEL_AUDIO_PLL;
	} else {
		val &= ~SSPA_AUD_CTRL_S2_CLK_SEL_MASK;
		val |= SSPA_AUD_CTRL_S2_CLK_SEL_AUDIO_PLL;
	}
	mmp2_sspa_write_clk(val, SSPA_AUD_CTRL0);

	pr_debug("aud_ctrl = %x, aud_pll_ctrl0 = %x, "
		"aud_pll_ctrl1 = %x\n",
		mmp2_sspa_read_clk(SSPA_AUD_CTRL0),
		mmp2_sspa_read_clk(SSPA_AUD_PLL_CTL0),
		mmp2_sspa_read_clk(SSPA_AUD_PLL_CTL1));

	return 0;
}

/* Possible PLL post-divisors and their corresponding modulo/pattern values */
struct mmp_postdiv {
	unsigned char divisor;
	unsigned char modulo;
	unsigned char pattern;
};

static struct mmp_postdiv mmp_sspa_divisors[] = {
	/* div mod pat */
	{   1,  3,  0, },
	{   2,  5,  0, },
	{   4,  0,  0, },
	{   6,  1,  1, },
	{   8,  1,  0, },
	{   9,  1,  2, },
	{  12,  2,  1, },
	{  16,  2,  0, },
	{  18,  2,  2, },
	{  24,  4,  1, },
	{  36,  4,  2, },
	{  48,  6,  1, },
	{  72,  6,  2, },
	{   0,  0,  0, }, /* End of list marker */
};

/* Possible VCO values */
static unsigned int mmp_vco_frequencies[] = {
	/*      0          1          2 */
	135475200, 147456000, 104000000,
};
#define MMP2_NUM_VCOFREQS 2
#define MMP3_NUM_VCOFREQS 3

/* Possible input frequencies */
static unsigned int mmp_infreqs[] = {
	/*     0         1         2         3         4         5         6 */
	26000000, 38400000, 11289600, 12288000, 13000000, 19200000, 25000000, 
};
#define MMP2_NUM_INFREQS 2
#define MMP3_NUM_INFREQS 7

/* mclk, fbcclk, fract values for all combinations of */
/* input frequency and VCO frequency */

struct mmp_prediv {
	unsigned char mclk;
	unsigned char fbcclk;
	unsigned short fract;
};

static struct mmp_prediv mmp2_predivs[] = {
	/* mclk fbcclk   fract */	/* in vco  freq_in   freq_vco  */
	{    0,     0, 0x8a18, },	/* [0][0] 26000000, 135475200 */
	{    0,     1, 0x0da1, },	/* [0][1] 26000000, 147456000 */

	{    1,     2, 0x8208, },	/* [1][0] 38400000, 135475200 */
	{    1,     3, 0xaaaa, },	/* [1][1] 38400000, 147456000 */
};

static struct mmp_prediv mmp3_predivs[] = {
	/* mclk fbcclk   fract */	/* in vco  freq_in   freq_vco */
	{    6,    31, 0x8a18, },	/* [0][0] 26000000, 135475200 */
	{    6,    34, 0x0da1, },	/* [0][1] 26000000, 147456000 */
	{    8,    32, 0x0000, },	/* [0][2] 26000000, 104000000 */

	{    6,    38, 0x8208, },	/* [1][0] 38400000, 135475200 */
	{    6,    35, 0xaaaa, },	/* [1][1] 38400000, 147456000 */
	{   10,    27, 0x3269, },	/* [1][2] 38400000, 104000000 */

	{    3,    36, 0x0000, },	/* [2][0] 11289600, 135475200 */
	{    3,    39, 0x4ccc, },	/* [2][1] 11289600, 147456000 */
	{    5,    46, 0x155f, },	/* [2][2] 11289600, 104000000 */

	{    3,    33, 0x2526, },	/* [3][0] 12288000, 135475200 */
	{    3,    36, 0x0000, },	/* [3][1] 12288000, 147456000 */
	{    5,    42, 0x7b01, },	/* [3][2] 12288000, 104000000 */

	{    3,    31, 0x8a18, },	/* [4][0] 13000000, 135475200 */
	{    3,    34, 0x0da1, },	/* [4][1] 13000000, 147456000 */
	{    4,    32, 0x0000, },	/* [4][2] 13000000, 104000000 */

	{    5,    35, 0x8208, },	/* [5][0] 19200000, 135475200 */
	{    5,    38, 0xaaaa, },	/* [5][1] 19200000, 147456000 */
	{    5,    27, 0x3269, },	/* [5][2] 19200000, 104000000 */

	{    5,    27, 0x3978, },	/* [6][0] 25000000, 135475200 */
	{    6,    35, 0xb44b, },	/* [6][1] 25000000, 147456000 */
	{    7,    29, 0x4384, },	/* [6][2] 25000000, 104000000 */
};

static int mmp2_sspa_set_audio_pll(struct ssp_device *sspa, unsigned int freq_in,
				   unsigned int freq_out)
{
	struct mmp_prediv *prediv;
	struct mmp_postdiv *postdiv;
	int vco_index, num_vcofreqs;
	int in_index, num_infreqs;
	int ret;

	num_infreqs = mmp2_sspa_is_mmp3 ? MMP3_NUM_INFREQS : MMP2_NUM_INFREQS;

	for (in_index = 0; in_index < num_infreqs; in_index++)
		if (mmp_infreqs[in_index] == freq_in)
			goto found_infreq;

	return -ENODEV;

found_infreq:
	num_vcofreqs = mmp2_sspa_is_mmp3 ? MMP3_NUM_VCOFREQS : MMP2_NUM_VCOFREQS;

	prediv = mmp2_sspa_is_mmp3 ? mmp3_predivs : mmp2_predivs;
	prediv += in_index * num_vcofreqs;

	/* prediv now points to the sub-array of entries for freq_in */
	/* Find a VCO frequency that is a divisor times the output frequency */
	for (vco_index = 0; vco_index < num_vcofreqs; vco_index++)
		for (postdiv = mmp_sspa_divisors; postdiv->divisor; postdiv++)
			if (freq_out * postdiv->divisor ==
			    mmp_vco_frequencies[vco_index])
				goto found_vco_and_divisor;
	return -ENODEV;

found_vco_and_divisor:
	prediv += vco_index;

	pr_debug("%s: found - vco_index %d postdiv->divisor %d\n", __func__, vco_index, postdiv->divisor);
	ret = mmp2_sspa_set_pll(sspa, prediv->mclk, prediv->fbcclk,
			  prediv->fract, postdiv->pattern, postdiv->modulo);

	return ret;
}

static int mmp2_sspa_set_dai_pll(struct snd_soc_dai *cpu_dai, int pll_id,
				 int source, unsigned int freq_in,
				 unsigned int freq_out)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	int ret = 0;

	switch (pll_id) {
	case SSPA_AUDIO_PLL:
		ret = mmp2_sspa_set_audio_pll(priv->sspa, freq_in, freq_out);
		break;
	case SSPA_I2S_PLL:
		break;
	default:
		ret = -ENODEV;
	}

	if (!ret)
		priv->pll_freq = freq_out;

	return ret;
}

/*
 * Set up the sspa dai format. The sspa port must be inactive
 * before calling this function as the physical
 * interface format is changed.
 */
static int mmp2_sspa_set_dai_fmt(struct snd_soc_dai *cpu_dai,
				 unsigned int fmt)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = priv->sspa;
	u32 sspa_sp, sspa_ctrl;

	pr_debug("%s: enter\n", __func__);

	/* check if we need to change anything at all */
	if (priv->dai_fmt == fmt)
		return 0;

	/* we can only change the settings if the port is not in use */
	if ((mmp2_sspa_read_reg(sspa, SSPA_TXSP) & SSPA_SP_S_EN) ||
	    (mmp2_sspa_read_reg(sspa, SSPA_RXSP) & SSPA_SP_S_EN)) {
		dev_err(&sspa->pdev->dev,
			"can't change hardware dai format: stream is in use\n");
		return -EINVAL;
	}

	/* reset port settings */
	sspa_sp = SSPA_SP_WEN | SSPA_SP_S_RST | SSPA_SP_FFLUSH;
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
		sspa_ctrl |= SSPA_CTL_XDATDLY(1);
		break;
	default:
		return -EINVAL;
	}

	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);

	sspa_sp &= ~(SSPA_SP_S_RST | SSPA_SP_FFLUSH);
	mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
	mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);

	mmp2_sspa_write_reg(sspa, SSPA_TXCTL, sspa_ctrl);
	mmp2_sspa_write_reg(sspa, SSPA_RXCTL, sspa_ctrl);

	mmp2_sspa_dump_reg(sspa);

	/* Since we are configuring the timings for the format by hand
	 * we have to defer some things until hw_params() where we
	 * know parameters like the sample size.
	 */
	priv->dai_fmt = fmt;
	return 0;
}

/*
 * Set the SSPA audio DMA parameters and sample size.
 * Can be called multiple times by oss emulation.
 */
static int mmp3_sspa_hw_params(struct snd_pcm_substream *substream,
			       struct snd_pcm_hw_params *params,
			       struct snd_soc_dai *cpu_dai)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = priv->sspa;
	struct pxa2xx_pcm_dma_params *dma_data;  // DMA diff
	u32 sspa_ctrl, sspa_sp, as_width;
	u32 bits_per_frame, word_size;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		sspa_ctrl = mmp2_sspa_read_reg(sspa, SSPA_TXCTL);
		sspa_sp   = mmp2_sspa_read_reg(sspa, SSPA_TXSP);
	} else {
		sspa_ctrl = mmp2_sspa_read_reg(sspa, SSPA_RXCTL);
		sspa_sp   = mmp2_sspa_read_reg(sspa, SSPA_RXSP);
	}

	sspa_ctrl &= ~SSPA_CTL_XFRLEN1_MASK;
	sspa_ctrl |= SSPA_CTL_XFRLEN1(params_channels(params) - 1);
	sspa_ctrl &= ~SSPA_CTL_XWDLEN1_MASK;
	sspa_ctrl &= ~SSPA_CTL_XSSZ1_MASK;

	sspa_sp &= ~SSPA_SP_FPER_MASK;
	sspa_sp &= ~SSPA_SP_FWID_MASK;

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S8:
		word_size = SSPA_CTL_8_BITS;
		bits_per_frame = 16;
		as_width = TDCR_SSZ_8_BITS;
		break;
	case SNDRV_PCM_FORMAT_S16_LE:
		word_size = SSPA_CTL_32_BITS;
		bits_per_frame = 32;
		as_width = TDCR_SSZ_16_BITS;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		word_size = SSPA_CTL_24_BITS;
		bits_per_frame = 48;
		as_width = TDCR_SSZ_24_BITS;
		break;
	case SNDRV_PCM_FORMAT_S32_LE:
		word_size = SSPA_CTL_32_BITS;
		bits_per_frame = 64;
		as_width = TDCR_SSZ_32_BITS;

		break;
	default:
		return -EINVAL;
	}

	/* I2S protocol: need to double the audio sample size to ensure
	 * that word_size bit can be sent out. the word_size - 1 length of
	 * 0 would be ignored in codec. it should be also appiled to other
	 * formats besides S16_LE */
	sspa_ctrl |= SSPA_CTL_XSSZ1(word_size) |
		     SSPA_CTL_XWDLEN1(word_size);
	sspa_sp |= SSPA_SP_FPER((bits_per_frame << 1) - 1) |
		     SSPA_SP_FWID(bits_per_frame - 1);

	sspa_sp |= SSPA_SP_WEN;
	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		mmp2_sspa_write_reg(sspa, SSPA_TXCTL, sspa_ctrl);
		mmp2_sspa_write_reg(sspa, SSPA_TXFIFO_LL, 0x1);
		mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp);
	} else {
		mmp2_sspa_write_reg(sspa, SSPA_RXCTL, sspa_ctrl);
		mmp2_sspa_write_reg(sspa, SSPA_RXFIFO_UL, 0x0);
		mmp2_sspa_write_reg(sspa, SSPA_RXSP, sspa_sp);
		if (mmp2_sspa_is_mmp3 && sspa_sp & SSPA_SP_MSL) {
			/* FIXME: hw issue, for the rx port, can not config the
			 * master mode in TXSP register. and must clear this bit
			 * in TXSP register */
			sspa_sp = mmp2_sspa_read_reg(sspa, SSPA_TXSP);
			sspa_sp |= SSPA_SP_WEN;
			mmp2_sspa_write_reg(sspa, SSPA_TXSP, sspa_sp & ~SSPA_SP_MSL);
		}
	}

	mmp2_sspa_dump_reg(sspa);

#ifdef OLD_DMA
	/* Experimentally, not having the three printk statements below causes
	 * operation to hang when running this code. There must be some
	 * timing related misbehavior
	 */
        dma_data = &priv->dma_params[substream->stream == SNDRV_PCM_STREAM_PLAYBACK];
        dma_data->dev_addr = sspa->phys_base +
		(substream->stream == SNDRV_PCM_STREAM_PLAYBACK) ? SSPA_TXD : SSPA_RXD;
#else
	dma_data = mmp2_sspa_get_dma_params(sspa->port_id, sspa, as_width,
			substream->stream == SNDRV_PCM_STREAM_PLAYBACK);
#endif

	snd_soc_dai_set_dma_data(cpu_dai, substream, dma_data);

	if  (substream->stream == SNDRV_PCM_STREAM_CAPTURE)
		mmp2_sspa_rx_enable(sspa);

	return 0;
}

static int mmp3_sspa_trigger(struct snd_pcm_substream *substream,
			     int cmd, struct snd_soc_dai *cpu_dai)
{
	struct sspa_priv *priv = snd_soc_dai_get_drvdata(cpu_dai);
	struct ssp_device *sspa = priv->sspa;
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
		if (!priv->running_cnt)
			mmp2_sspa_rx_enable(sspa);

		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
			mmp2_sspa_tx_enable(sspa);

		priv->running_cnt++;
		break;

	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		priv->running_cnt--;

		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
			mmp2_sspa_tx_disable(sspa);

		/* have no capture stream, disable rx port */
		if (!priv->running_cnt)
			mmp2_sspa_rx_disable(sspa);
		break;

	default:
		ret = -EINVAL;
	}

	return ret;
}

#define MMP_SSPA_RATES SNDRV_PCM_RATE_8000_192000
/* FIXME: why doesn't S24_LE work? (#12366) */
#define MMP_SSPA_FORMATS (SNDRV_PCM_FMTBIT_S8 | \
		SNDRV_PCM_FMTBIT_S16_LE | \
		SNDRV_PCM_FMTBIT_S32_LE)

static struct snd_soc_dai_ops mmp3_sspa_dai_ops = {
	.startup	= mmp3_sspa_startup,
	.shutdown	= mmp3_sspa_shutdown,
	.trigger	= mmp3_sspa_trigger,
	.hw_params	= mmp3_sspa_hw_params,
	.set_sysclk	= mmp3_sspa_set_dai_sysclk,
	.set_clkdiv	= mmp2_sspa_set_dai_clkdiv,
	.set_pll	= mmp2_sspa_set_dai_pll,
	.set_fmt	= mmp2_sspa_set_dai_fmt,
};

static int mmp3_sspa_probe(struct snd_soc_dai *dai)
{
	struct sspa_priv *priv = dev_get_drvdata(dai->dev);

	snd_soc_dai_set_drvdata(dai, priv);
	return 0;
}

struct snd_soc_dai_driver mmp3_sspa_dai = {
	.probe = mmp3_sspa_probe,
	.suspend = mmp3_sspa_suspend,
	.resume = mmp3_sspa_resume,
	.playback = {
		.channels_min = 1,
		.channels_max = 2,
		.rates = MMP_SSPA_RATES,
		.formats = MMP_SSPA_FORMATS,
	},
	.capture = {
		.channels_min = 1,
		.channels_max = 2,
		/* FIXME: other recording rates are unreliable (#12289) */
		.rates = SNDRV_PCM_RATE_48000,
		.formats = MMP_SSPA_FORMATS,
	},
	.ops = &mmp3_sspa_dai_ops,
};
EXPORT_SYMBOL_GPL(mmp3_sspa_dai);

/* With this ordering the newest matching compatible will be found first */
static const struct of_device_id asoc_sspa_dt_ids[] = {
	{ .compatible = "marvell,mmp3-sspa-dai", .data = (void *)3, },
	{ .compatible = "marvell,mmp2-sspa-dai", .data = (void *)2, },
	{ .compatible = "marvell,mmp-sspa-dai",  .data = (void *)1, },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, asoc_sspa_dt_ids);

static __devinit int asoc_sspa_probe(struct platform_device *pdev)
{
	struct sspa_priv *priv;
	struct resource *res;
	struct device_node *np = pdev->dev.of_node;
	const struct of_device_id *of_id;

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

	priv->sspa->pdev = pdev;
	priv->sspa->phys_base = res->start;

	/* It is tempting to use pdev->id to determine the SSPA
	 * number, but that works only if platform data is present,
	 * failing if the driver is instantiated from a device tree .
	 * The following depends on a hardware fact that is true for
	 * all MMP variants that this driver currently supports.
	 */
	priv->sspa->port_id = (res->start & 0x100) ? MMP2_SSPA2 : MMP2_SSPA1;

	priv->sspa->mmio_base = devm_request_and_ioremap(&pdev->dev, res);
	if (priv->sspa->mmio_base == NULL)
		return -ENODEV;

	if (!mmp2_sspa_clk_mmio_base) {
		/* Both SSPA1's and SSPA2's clock control registers for are SSPA1's
		 * register block.
		 */
		if (priv->sspa->port_id == MMP2_SSPA1)
			mmp2_sspa_clk_mmio_base = priv->sspa->mmio_base;
		else
			mmp2_sspa_clk_mmio_base = devm_ioremap_nocache(&pdev->dev,
							     res->start & ~0x100, 0x100);
		if (!mmp2_sspa_clk_mmio_base)
			return -ENODEV;
	}

	if (np) {
		of_id = of_match_device(asoc_sspa_dt_ids, &pdev->dev);
		mmp2_sspa_is_mmp3 = (int)(of_id->data) == 3;
                /* FIXME - we need some way to detect is_mmp3 from platform data */
	}

	/* This is the external clock controlled by PMUA.
	 * Enabling/disabling it might also turn the audio island on/off .
	 */
	priv->sspa->clk = clk_get(&pdev->dev, NULL);
	if (IS_ERR(priv->sspa->clk)) {
		dev_err(&pdev->dev, "unable to get clock!\n");
		return (PTR_ERR(priv->sspa->clk));
	}

	priv->dai_fmt = (unsigned int) -1;
	platform_set_drvdata(pdev, priv);

	/* See earlier commentary about pm_runtime */
	pm_runtime_enable(&pdev->dev);
	/* Need some error handling here, see tegra20_i2s.c */

	return snd_soc_register_dai(&pdev->dev, &mmp3_sspa_dai);
}

static int __devexit asoc_sspa_remove(struct platform_device *pdev)
{
	struct sspa_priv *priv;
	pm_runtime_disable(&pdev->dev);
	snd_soc_unregister_dai(&pdev->dev);

        priv = platform_get_drvdata(pdev);
	clk_put(priv->sspa->clk);
	devm_kfree(&pdev->dev, priv);
	return 0;
}

static struct platform_driver asoc_sspa_driver = {
	.driver = {
		.name = "mmp2-sspa-dai",
		.owner = THIS_MODULE,
                .of_match_table = asoc_sspa_dt_ids,
		.pm = &mmp2_sspa_pm,
	},
	.probe = asoc_sspa_probe,
	.remove = __devexit_p(asoc_sspa_remove),
};

module_platform_driver(asoc_sspa_driver);

MODULE_AUTHOR("zhouqiao@marvell.com");
MODULE_AUTHOR("wmb@laptop.org");
MODULE_DESCRIPTION("MMP3 SSPA SoC Interface");
MODULE_LICENSE("GPL");
