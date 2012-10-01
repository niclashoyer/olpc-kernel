/*
 * sound/soc/mmp/mmp2-i2s.c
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
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <mach/addr-map.h>
#include "mmp2-i2s.h"
#include <asm/delay.h>

/*
 * - Reading from the SSPA RX FIFO via the SSPA_RX_DATA register and
 *   writing to the TX FIFO via the SSPA_TX_DATA register doesn't appear
 *   to be possible -- the only to move data to/from the FIFOs is by
 *   using the ADMA engines.
 *
 * - The SSPA unit drives BITCLK(SCLK) and SYNC(SFRM) if at least one
 *   of the RX/TX Master Slave Configuration bits is set.
 *
 * - The FIFO upper/lower limit comparator outputs are also used as
 *   DMA transfer request signals to the ADMA engines.
 *
 * - The SSPA1 DIV and DIV2 related fields in SSPA_AUD_CTRL0 are swapped
 *   in the documentation:
 *   - bits 22:16 generate SSPA2 BITCLK from its source clock.
 *   - bits  14:8 generate SSPA1 BITCLK from its source clock.
 *   - bits   6:0 generate SSPA1 SYSCLK from its source clock.
 */

#define PMUM_ISCCR1		(APB_VIRT_BASE + 0x50040)
#define PMUM_ISCCR2		(APB_VIRT_BASE + 0x50044)

#define RX_CTRL_OFF		0x0008
#define RX_SP_CTRL_OFF		0x000c
#define RX_FIFO_UL_OFF		0x0010
#define TX_CTRL_OFF		0x0088
#define TX_SP_CTRL_OFF		0x008c
#define TX_FIFO_LL_OFF		0x0090
#define SSPA_AUD_CTRL0_OFFSET	0x0034

#ifdef CONFIG_SND_MMP3_SOC
#define PMUA_AUDIO_BASE 		(AXI_VIRT_BASE + 0x82800)
#define PMUA_AUDIO_CLK_RES_CTRL 	(PMUA_AUDIO_BASE + 0x10c)
#define PMUA_AUDIO_DSA 			(PMUA_AUDIO_BASE + 0x164)
#define PMUA_AUDIO_ISLD_DSPA_CTRL 	(PMUA_AUDIO_BASE + 0x1e4)
#define PMUA_AUDIO_SRAM_PWR 		(PMUA_AUDIO_BASE + 0x240)
#else
#define PMUA_AUDIO_CLK_RES_CTRL (AXI_VIRT_BASE + 0x8290c)
#endif

/*
 * Rx/Tx serial port control register bits.
 */
#define SPC_PLEASE		0x80000000  /* Needed to write bits 4-27 */
/* 20-27: frame sync width */
#define SPC_INT_CLOCK		0x00040000  /* Internal/external clock */
#define SPC_CLK_TRAILING	0x00020000  /* 1 = trailing-edge clock */
#define SPC_CLK_FSP_LOW		0x00010000  /* 1 = active low fsync */
/* 4-15: frame sync active */
#define SPC_FIFO_FLUSH		0x00000004  /* Flush the FIFO */
#define SPC_RESET		0x00000002  /* Reset clk registers */
#define SPC_ENABLE		0x00000001  /* Enable the device */

struct mmp2_i2s_priv {
	int	id;
	void	*regs;
	int	mclk;
	u32	ctrl;
	u32	sp_ctrl;
	u32	saved_tx_sspa;
	u32	saved_rx_sspa;

#ifdef CONFIG_PM
	/* Values of registers saved over a suspend */
	u32	s_isccr1, s_isccr2, s_aud_ctrl0;
	u32	s_rx_ctrl, s_rx_sp_ctrl;
	u32	s_tx_ctrl, s_tx_sp_ctrl;
#endif
};

/*
 * Some of the fields from the Audio bus clock/reset control register.
 * For all of these bits, 1 = normal operation.
 */
#define	PMUA_AUDIO_PWRUP	0x0600	/* Power up audio */
#define PMUA_AUDIO_ISB		0x0100  /* Audio controller isolation */
#define PMUA_AUDIO_CLK_EN	0x0010	/* Clock enable */
#define PMUA_AUDIO_RST		0x0002	/* Audio bus reset (release) */

static void mmp2_reset_clock_control(void)
{
	// Reinitialize main clock to the SSPA each time codec is turned on.
	u32 val;

#ifdef CONFIG_SND_MMP3_SOC
	__raw_writel(0x200, PMUA_AUDIO_CLK_RES_CTRL);
	udelay(10);

	__raw_writel(0x600, PMUA_AUDIO_CLK_RES_CTRL);
	udelay(10);

	__raw_writel(0x1, PMUA_AUDIO_SRAM_PWR);
	udelay(10);

	__raw_writel(0x3, PMUA_AUDIO_SRAM_PWR);
	udelay(10);

	__raw_writel(0x7, PMUA_AUDIO_SRAM_PWR);
	udelay(10);

	__raw_writel(0xf, PMUA_AUDIO_SRAM_PWR);
	udelay(10);

	__raw_writel(0x700, PMUA_AUDIO_CLK_RES_CTRL);
	__raw_writel(0x704, PMUA_AUDIO_CLK_RES_CTRL);

	do {
	} while (__raw_readl(PMUA_AUDIO_CLK_RES_CTRL) & 4);	/* and wait until done */

	__raw_writel(0x1, PMUA_AUDIO_DSA);		/* Unreset AXI */
	__raw_writel(0x5, PMUA_AUDIO_DSA);		/* Unreset APB */

	val = __raw_readl(PMUA_AUDIO_ISLD_DSPA_CTRL);
	val |= 0x10;
	__raw_writel(val | 0x10, PMUA_AUDIO_ISLD_DSPA_CTRL);	/* Enable dummy clocks to SRAMs */
	udelay(250);
	__raw_writel(val & ~0x10, PMUA_AUDIO_ISLD_DSPA_CTRL);/* Disable dummy clocks to SRAMs */

	__raw_writel(0x7, PMUA_AUDIO_DSA);		/* Unreset AXI */
	__raw_writel(0xf, PMUA_AUDIO_DSA);		/* Unreset APB */

#else
	val = __raw_readl(PMUA_AUDIO_CLK_RES_CTRL);
	val |= PMUA_AUDIO_PWRUP;
	__raw_writel(val, PMUA_AUDIO_CLK_RES_CTRL);
	udelay(10);
	val |= PMUA_AUDIO_CLK_EN;
	__raw_writel(val, PMUA_AUDIO_CLK_RES_CTRL);
	udelay(10);
	val |= PMUA_AUDIO_ISB;
	__raw_writel(val, PMUA_AUDIO_CLK_RES_CTRL);
	udelay(10);
	val |= PMUA_AUDIO_RST;
	__raw_writel(val, PMUA_AUDIO_CLK_RES_CTRL);
	udelay(10);
#endif 
}

/*
 * Power down the SSPA.
 */
static void mmp2_i2s_power_down(void)
{
	u32 reg = __raw_readl(PMUA_AUDIO_CLK_RES_CTRL);

	reg &= ~(PMUA_AUDIO_PWRUP | PMUA_AUDIO_CLK_EN | PMUA_AUDIO_ISB |
			PMUA_AUDIO_RST);
	__raw_writel(reg, PMUA_AUDIO_CLK_RES_CTRL);
}



static int mmp2_i2s_set_sysclk(struct snd_soc_dai *dai,
			       int clk_id, unsigned int freq, int dir)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);
	u32 val;

	if (clk_id != MMP2_I2S_SYSCLK || dir != SND_SOC_CLOCK_OUT)
		return -EINVAL;

	/*
	 * jc: This code sets bit 28, which is documented as reserved.
	 * Changing the code to 0xc0000000 doesn't appear to change
	 * anything, though.
	 */

	if (freq == 11289600) {
		/*
		 * 99666667 Hz * 64 / 565 = 11289676 Hz.
		 */
		val = 0xd0000000 | (64 << 15) | 565;
	} else if (freq == 12288000) {
		/*
		 * 99666667 Hz * 9 / 73 = 12287671 Hz.
		 */
		val = 0xd0000000 | (9 << 15) | 73;
	} else {
		return -EINVAL;
	}

	if (priv->id == 0)
		__raw_writel(val, PMUM_ISCCR1);
	else
		__raw_writel(val, PMUM_ISCCR2);

	priv->mclk = freq;

	/*
	 * Use the PMU I2S clock output as clock source, and if this
	 * is SSPA1, set the I2S:SYSCLK ratio to 1:1 and enable SYSCLK
	 * output.
	 */
	val = __raw_readl(priv->regs + SSPA_AUD_CTRL0_OFFSET);


	if (priv->id == 0) {
		val &= ~0x00007fff;
		val |=  0x00000083;
	} else {
		val &= ~0x007f0000;
		val |=  0x00800000;
	}

	__raw_writel(val, priv->regs + SSPA_AUD_CTRL0_OFFSET);
	return 0;
}

static int mmp2_i2s_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);
	u32 ctrl;
	u32 sp_ctrl;
	u32 val;

	ctrl = 0x00000000;
	sp_ctrl = SPC_PLEASE;

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		ctrl |= 0x00080000;
		sp_ctrl |= 0x00000000;
		break;
	case SND_SOC_DAIFMT_LEFT_J:
		ctrl |= 0x00000000;
		sp_ctrl |= 0x00000000;
		break;
	case SND_SOC_DAIFMT_RIGHT_J:
		ctrl |= 0x00000008;
		sp_ctrl |= 0x00000000;
		break;
	case SND_SOC_DAIFMT_DSP_A:
		ctrl |= 0x00080000;
		sp_ctrl |= SPC_CLK_FSP_LOW;
		break;
	case SND_SOC_DAIFMT_DSP_B:
		ctrl |= 0x00000000;
		sp_ctrl |= SPC_CLK_FSP_LOW;
		break;
	default:
		return -EINVAL;
	}


	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		break;
	case SND_SOC_DAIFMT_NB_IF:
		sp_ctrl ^= SPC_CLK_FSP_LOW;
		break;
	case SND_SOC_DAIFMT_IB_NF:
		sp_ctrl ^= SPC_CLK_TRAILING;
		break;
	case SND_SOC_DAIFMT_IB_IF:
		sp_ctrl ^= (SPC_CLK_FSP_LOW | SPC_CLK_TRAILING);
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_MASTER_MASK) {
	case SND_SOC_DAIFMT_CBS_CFS:
		sp_ctrl ^= SPC_INT_CLOCK;
		break;
	case SND_SOC_DAIFMT_CBM_CFM:
		break;
	default:
		return -EINVAL;
	}

	sp_ctrl |= SPC_CLK_FSP_LOW; // Sync bit

	val = __raw_readl(priv->regs + RX_CTRL_OFF);
	val &= ~0x00080008;
	val |= ctrl;
	__raw_writel(val, priv->regs + RX_CTRL_OFF);

	val = __raw_readl(priv->regs + RX_SP_CTRL_OFF);
	val &= ~(SPC_CLK_FSP_LOW|SPC_CLK_TRAILING|SPC_INT_CLOCK);
	val |= sp_ctrl;
	__raw_writel(val, priv->regs + RX_SP_CTRL_OFF);

	val = __raw_readl(priv->regs + TX_CTRL_OFF);
	val &= ~0x00080008;
	val |= ctrl;
	__raw_writel(val, priv->regs + TX_CTRL_OFF);

	val = __raw_readl(priv->regs + TX_SP_CTRL_OFF);
	val &= ~(SPC_CLK_FSP_LOW|SPC_CLK_TRAILING|SPC_INT_CLOCK);
	val |= sp_ctrl;
	__raw_writel(val, priv->regs + TX_SP_CTRL_OFF);

	priv->ctrl = ctrl;
	priv->sp_ctrl = sp_ctrl;

	return 0;
}

static int mmp2_i2s_hw_params(struct snd_pcm_substream *substream,
			      struct snd_pcm_hw_params *params,
			      struct snd_soc_dai *dai)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);
	int bits;
	u32 ctrl;
	u32 sp_ctrl;
	int bitclk;
	int div;
	u32 val, tmp;

	ctrl = priv->ctrl;
	sp_ctrl = priv->sp_ctrl;

	if (params_channels(params) == 2)
		ctrl |= 0x80000000;

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S8:
		bits = 8;
		ctrl |= 0x00000000;
		break;
	case SNDRV_PCM_FORMAT_S16_LE:
		bits = 16;
		ctrl |= 0x00420042;
		break;
	case SNDRV_PCM_FORMAT_S20_3LE:
		bits = 20;
		ctrl |= 0x00630063;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		bits = 24;
		ctrl |= 0x00840084;
		break;
	case SNDRV_PCM_FORMAT_S32_LE:
		bits = 32;
		ctrl |= 0x00a500a5;
		break;
	default:
		return -EINVAL;
	}

	sp_ctrl |= (bits - 1) << 20;
	sp_ctrl |= (2 * bits - 1) << 4;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		__raw_writel(ctrl, priv->regs + TX_CTRL_OFF);
		/* If playback, tx is master, and rx is slave */
		tmp = sp_ctrl | SPC_INT_CLOCK | SPC_PLEASE;
		__raw_writel(tmp, priv->regs + TX_SP_CTRL_OFF);

		tmp = __raw_readl(priv->regs + RX_SP_CTRL_OFF) & ~SPC_INT_CLOCK;
		__raw_writel(tmp | SPC_PLEASE, priv->regs + RX_SP_CTRL_OFF);
	} else {
		__raw_writel(ctrl, priv->regs + RX_CTRL_OFF);

		/* If capture, rx is master, and tx is slave */
		tmp = sp_ctrl | SPC_INT_CLOCK | SPC_PLEASE;
		__raw_writel(tmp, priv->regs + RX_SP_CTRL_OFF);

		tmp = __raw_readl(priv->regs + TX_SP_CTRL_OFF) & ~SPC_INT_CLOCK;
		__raw_writel(tmp | SPC_PLEASE, priv->regs + TX_SP_CTRL_OFF);
	}

	bitclk = 2 * params_rate(params) * bits;
	div = (priv->mclk / bitclk) & 0x3f;


	val = __raw_readl(priv->regs + SSPA_AUD_CTRL0_OFFSET);
	if (priv->id == 0) {
		val &= ~0x00007f00;
		val |=  0x00000100 | (div << 9);
	} else {
		val &= ~0x007f0000;
		val |=  0x00010000 | (div << 17);
	}
	__raw_writel(val, priv->regs + SSPA_AUD_CTRL0_OFFSET);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
	  priv->saved_tx_sspa = val;
	else
	  priv->saved_rx_sspa = val;

	/* For recording, we enforce setting the clock before setting record 
	   bits in codec, therefore the following is done this early. */
	if (substream->stream == SNDRV_PCM_STREAM_CAPTURE) {
		void *reg = priv->regs + RX_SP_CTRL_OFF;
		val = __raw_readl(reg);
		val |= SPC_ENABLE;
		__raw_writel(val, reg);
	}

	return 0;
}


static void mmp2_i2s_start_playback(void *regs)
{
	u32 val;

	// make playback the master here

	val = __raw_readl(regs + TX_SP_CTRL_OFF);
	__raw_writel(val | SPC_FIFO_FLUSH | SPC_RESET,
		     regs + TX_SP_CTRL_OFF);
	__raw_writel(val | SPC_ENABLE, regs + TX_SP_CTRL_OFF);
}

static void mmp2_i2s_stop_playback(void *regs)
{
	u32 val;

	val = __raw_readl(regs + TX_SP_CTRL_OFF);
	__raw_writel(val & ~SPC_ENABLE, regs + TX_SP_CTRL_OFF);
}

static void mmp2_i2s_start_capture(void *regs)
{
	u32 val;

	val = __raw_readl(regs + RX_SP_CTRL_OFF);
	__raw_writel(val | SPC_FIFO_FLUSH | SPC_RESET,
		     regs + RX_SP_CTRL_OFF);
	__raw_writel(val | SPC_ENABLE, regs + RX_SP_CTRL_OFF);
}

static void mmp2_i2s_stop_capture(void *regs )
{
	u32 val;

	val = __raw_readl(regs + RX_SP_CTRL_OFF);
	__raw_writel(val & ~SPC_ENABLE, regs + RX_SP_CTRL_OFF);
}

static int mmp2_i2s_trigger(struct snd_pcm_substream *substream, int cmd,
			    struct snd_soc_dai *dai)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);
	void *ctrl;
	u32 val;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		ctrl = priv->regs + TX_SP_CTRL_OFF;
	else
		ctrl = priv->regs + RX_SP_CTRL_OFF;

	val = __raw_readl(ctrl);
	if (cmd == SNDRV_PCM_TRIGGER_START) {

	  if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		  mmp2_i2s_start_playback(priv->regs);
	  else
		  mmp2_i2s_start_capture(priv->regs);

	} else if (cmd == SNDRV_PCM_TRIGGER_STOP ||
		   cmd == SNDRV_PCM_TRIGGER_SUSPEND) {

	  if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		  mmp2_i2s_stop_playback(priv->regs);
	  else
		  mmp2_i2s_stop_capture(priv->regs);
	} else {
		return -EINVAL;
	}
	return 0;
}
static int mmp2_i2s_startup(struct snd_pcm_substream *stream,
			    struct snd_soc_dai *dai)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);
	u32 val;
	mmp2_reset_clock_control();

	val = __raw_readl(priv->regs + TX_SP_CTRL_OFF);
	__raw_writel(val | SPC_FIFO_FLUSH | SPC_RESET, priv->regs + TX_SP_CTRL_OFF);

	val = __raw_readl(priv->regs + RX_SP_CTRL_OFF);
	__raw_writel(val | SPC_FIFO_FLUSH | SPC_RESET, priv->regs + RX_SP_CTRL_OFF);

	return 0;
}
static int mmp2_i2s_hw_free(struct snd_pcm_substream *stream,
			    struct snd_soc_dai *dai) {
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);
	u32 val;

	if (stream->stream == SNDRV_PCM_STREAM_CAPTURE) {
		/* WORKAROUND- shb:
		 * if you disable receive, set master back to transmit. This is
		 * to remedy the case where the playback stream was not closed while
		 * recording started and ended, then playback was supposed to continue.
		 */
		val =__raw_readl(priv->regs + TX_SP_CTRL_OFF);
		__raw_writel ((val | SPC_PLEASE |  SPC_INT_CLOCK) & (~SPC_RESET),
			      priv->regs + TX_SP_CTRL_OFF);

		val =__raw_readl(priv->regs + RX_SP_CTRL_OFF);
		__raw_writel ((val & ~SPC_INT_CLOCK) | SPC_PLEASE,
			      priv->regs + RX_SP_CTRL_OFF);
	}

	if ((stream->stream == SNDRV_PCM_STREAM_PLAYBACK)) {
		__raw_writel(priv->saved_rx_sspa, priv->regs + SSPA_AUD_CTRL0_OFFSET);
	      priv->saved_tx_sspa = 0;
	}
	else if ((stream->stream == SNDRV_PCM_STREAM_CAPTURE)) {
	      __raw_writel(priv->saved_tx_sspa, priv->regs + SSPA_AUD_CTRL0_OFFSET);
	      priv->saved_rx_sspa = 0;
	}
	return 0;
}

static struct snd_soc_dai_ops mmp2_i2s_dai_ops = {
	.startup        = mmp2_i2s_startup,
	.set_sysclk	= mmp2_i2s_set_sysclk,
	.set_fmt	= mmp2_i2s_set_fmt,
	.hw_params	= mmp2_i2s_hw_params,
	.hw_free	= mmp2_i2s_hw_free,
	.trigger	= mmp2_i2s_trigger,
};

static int mmp2_i2s_probe(struct snd_soc_dai *dai)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);

	__raw_writel(0x00000010, priv->regs + TX_FIFO_LL_OFF);
	__raw_writel(0x00000010, priv->regs + RX_FIFO_UL_OFF);
	__raw_writel(0x00000000, priv->regs + SSPA_AUD_CTRL0_OFFSET);

	return 0;
}

static int mmp2_i2s_remove(struct snd_soc_dai *dai)
{
	return 0;
}

#ifdef CONFIG_PM
/*
 * Suspend the device.  Here we save the registers but leave it
 * powered up in case somebody tries to access it (yes, that does
 * happen).
 */
static int mmp2_i2s_suspend(struct snd_soc_dai *dai)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);

	/*
	 * Note that ISCCRn are saved/restored in mmp2_pm.c as well;
	 * we almost certainly don't need both.
	 */
	priv->s_isccr1 = __raw_readl(PMUM_ISCCR1);
	writel(priv->s_isccr1 & 0x7fffffff, PMUM_ISCCR1);
	priv->s_isccr2 = __raw_readl(PMUM_ISCCR2);
	writel(priv->s_isccr2 & 0x7fffffff, PMUM_ISCCR2);
	priv->s_aud_ctrl0 = __raw_readl(priv->regs + SSPA_AUD_CTRL0_OFFSET);
	priv->s_rx_ctrl = __raw_readl(priv->regs + RX_CTRL_OFF);
	priv->s_rx_sp_ctrl = __raw_readl(priv->regs + RX_SP_CTRL_OFF);
	priv->s_tx_ctrl = __raw_readl(priv->regs + TX_CTRL_OFF);
	priv->s_tx_sp_ctrl = __raw_readl(priv->regs + TX_SP_CTRL_OFF);
	return 0;
}

static int mmp2_i2s_resume(struct snd_soc_dai *dai)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(dai->dev);

	/*
	 * Reset everything to a known, powered-up state.
	 */
	mmp2_reset_clock_control();
	__raw_writel(SPC_FIFO_FLUSH | SPC_RESET, priv->regs + TX_SP_CTRL_OFF);
	__raw_writel(SPC_FIFO_FLUSH | SPC_RESET, priv->regs + RX_SP_CTRL_OFF);
	mmp2_i2s_probe(dai);
	/*
	 * Then reload the saved registers.
	 */
	__raw_writel(priv->s_isccr1, PMUM_ISCCR1);
	__raw_writel(priv->s_isccr2, PMUM_ISCCR2);
	__raw_writel(priv->s_aud_ctrl0, priv->regs + SSPA_AUD_CTRL0_OFFSET);
	__raw_writel(priv->s_rx_ctrl, priv->regs + RX_CTRL_OFF);
	__raw_writel(priv->s_rx_sp_ctrl | SPC_PLEASE,
			priv->regs + RX_SP_CTRL_OFF);
	__raw_writel(priv->s_tx_ctrl, priv->regs + TX_CTRL_OFF);
	__raw_writel(priv->s_tx_sp_ctrl | SPC_PLEASE,
			priv->regs + TX_SP_CTRL_OFF);
	return 0;
}
#endif /* CONFIG_PM */


static struct snd_soc_dai_driver mmp2_i2s_dai = {
	.probe			= mmp2_i2s_probe,
	.remove			= mmp2_i2s_remove,
#ifdef CONFIG_PM
	.suspend		= mmp2_i2s_suspend,
	.resume			= mmp2_i2s_resume,
#endif
	.playback		= {
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= SNDRV_PCM_RATE_8000_192000,
		.formats	= SNDRV_PCM_FMTBIT_S16_LE,
	},
	.capture = {
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= SNDRV_PCM_RATE_8000_192000,
		.formats	= SNDRV_PCM_FMTBIT_S16_LE,
	},
	.ops			= &mmp2_i2s_dai_ops,
};

static int mmp2_i2s_drv_probe(struct platform_device *pdev)
{
	struct resource *res_mem;
	void *regs;
	struct mmp2_i2s_priv *priv;
	int ret;

	res_mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (res_mem == NULL)
		return -EINVAL;

	regs = ioremap(res_mem->start, resource_size(res_mem));

	if (regs == NULL)
		return -EINVAL;

	priv = kzalloc(sizeof(*priv), GFP_KERNEL);
	if (priv == NULL) {
		iounmap(regs);
		return -ENOMEM;
	}

	priv->id = pdev->id;
	priv->regs = regs;
	priv->mclk = 0;
	priv->ctrl = 0;
	priv->sp_ctrl = 0;
	priv->saved_tx_sspa = 0;
	priv->saved_rx_sspa = 0;
	priv->sp_ctrl = 0;

	dev_set_drvdata(&pdev->dev, priv);

	ret= snd_soc_register_dai(&pdev->dev, &mmp2_i2s_dai);

	return ret;
}

static int __devexit mmp2_i2s_drv_remove(struct platform_device *pdev)
{
	struct mmp2_i2s_priv *priv = dev_get_drvdata(&pdev->dev);

	iounmap(priv->regs);
	kfree(priv);

	snd_soc_unregister_dai(&pdev->dev);

	return 0;
}

#ifdef CONFIG_PM
static int mmp2_i2s_drv_suspend(struct platform_device *pdev,
	pm_message_t state)
{
	if (state.event == PM_EVENT_SUSPEND)
		mmp2_i2s_power_down();
	return 0;
}

static int mmp2_i2s_drv_resume(struct platform_device *pdev)
{
	return 0;
}
#endif

static struct platform_driver mmp2_i2s_driver = {
	.probe		= mmp2_i2s_drv_probe,
	.remove		= __devexit_p(mmp2_i2s_drv_remove),
#ifdef CONFIG_PM
	.suspend	= mmp2_i2s_drv_suspend,
	.resume		= mmp2_i2s_drv_resume,
#endif
	.driver		= {
		.name	= "mmp-sspa-dai",
		.owner	= THIS_MODULE,
	},
};

module_platform_driver(mmp2_i2s_driver);

/* Module information */
MODULE_AUTHOR("Lennert Buytenhek <buytenh@wantstofly.org>");
MODULE_DESCRIPTION("MMP2 I2S SoC Interface");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:mmp2-i2s");
