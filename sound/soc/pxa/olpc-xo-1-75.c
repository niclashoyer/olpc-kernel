/*
 * sound/soc/mmp/olpc-xo-1-75.c
 *
 * OLPC XO-1.75 SoC audio driver.
 *
 * Based on sound/soc/pxa/z2.c.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */

#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/timer.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/gpio.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/soc-dapm.h>
#include <sound/jack.h>

#include "../codecs/rt5631.h"

#include <asm/mach-types.h>
#include <mach/hardware.h>
#include <mach/olpc-xo-1-75.h>
#include "mmp-sspa.h"

struct rt5631_init_reg {
  u8 reg;
  u16 val;
};

static struct rt5631_init_reg init_list[] = {
//  {RT5631_SPK_OUT_VOL, 0xd8d8},
  {RT5631_SPK_OUT_VOL, 0x5050},
  {RT5631_HP_OUT_VOL, 0xc0c0},
  {RT5631_MONO_AXO_1_2_VOL, 0xa080},
  {RT5631_STEREO_DAC_VOL_1, 0x0000},
  {RT5631_STEREO_DAC_VOL_2, 0x0000},
  {RT5631_AUX_IN_VOL, 0x0000},
  {RT5631_ADC_REC_MIXER, 0xb0b0},
  {RT5631_MIC_CTRL_2, 0x7700},
  {RT5631_OUTMIXER_L_CTRL, 0xdfC0},
  {RT5631_OUTMIXER_R_CTRL, 0xdfC0},
  {RT5631_SPK_MIXER_CTRL, 0xd8d8},
  {RT5631_MONO_INPUT_VOL, 0x8404},
  {RT5631_SPK_MONO_OUT_CTRL, 0x6c00},
  {RT5631_GEN_PUR_CTRL_REG, 0x4e00},
  {RT5631_SPK_MONO_HP_OUT_CTRL, 0xcc00},
  {RT5631_INT_ST_IRQ_CTRL_2, 0x4f18},
  {RT5631_MIC_CTRL_1        , 0x0000},
};

#define RT5631_INIT_REG_LEN ARRAY_SIZE(init_list)

static int rt5631_reg_init(struct snd_soc_codec *codec)
{
	int i;

	pr_err("OLPC CODEC Init\n");
	for (i = 0; i < RT5631_INIT_REG_LEN; i++) {
		snd_soc_write(codec, init_list[i].reg, init_list[i].val);
	}
	pr_err("OLPC CODEC Init End\n");

	return 0;
}

static struct snd_soc_dai_link olpc_xo_1_75_dai;

static int olpc_xo_1_75_hw_params(struct snd_pcm_substream *substream,
	struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;
	unsigned int clk = 0;
	int bfs, rfs = 256, ret;
	u32 pll_out;
	printk ("Enter olpc hw params\n");
	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_U8:
	case SNDRV_PCM_FORMAT_S8:
		bfs = 16;
		break;
	case SNDRV_PCM_FORMAT_U16_LE:
	case SNDRV_PCM_FORMAT_S16_LE:
		bfs = 32;
		break;
	}

	switch (params_rate(params)) {
	case 8000:
	case 16000:
	case 32000:
	case 48000:
	case 96000:
		clk = 12288000;
		rfs = 256;
		break;
	case 22050:
	case 44100:
	case 88200:
		clk = 11289600;
		rfs = 256;
		break;
	case 64000:
		clk = 12288000;
		rfs = 384;
		break;
	case 11025:
		clk = 11289600;
		rfs = 512;
		break;
	}

	pll_out = params_rate(params) * rfs;

	ret = snd_soc_dai_set_sysclk(codec_dai, 0, pll_out,
				     SND_SOC_CLOCK_OUT);
	if (ret < 0) {
		pr_err("codec_dai sysclk err!\n");
		return ret;
	}

//	ret = snd_soc_dai_set_sysclk(cpu_dai, MMP2_I2S_SYSCLK, clk,
	ret = snd_soc_dai_set_sysclk(cpu_dai, MMP_SSPA_CLK_AUDIO, clk,
				     SND_SOC_CLOCK_OUT);
	if (ret < 0)
		return ret;

	ret = snd_soc_dai_set_fmt(codec_dai, olpc_xo_1_75_dai.dai_fmt);
        if (ret < 0)
		return ret;

        /* Set the AP DAI configuration */
        ret = snd_soc_dai_set_fmt(cpu_dai, olpc_xo_1_75_dai.dai_fmt);
	if (ret < 0)
		return ret;

	return 0;
}

/* olpc_xo_1_75 dapm event handlers */
static int olpc_xo_1_75_hp_event(struct snd_soc_dapm_widget *w,
        struct snd_kcontrol *k, int event)
{
	struct snd_soc_codec *codec = w->dapm->codec;

        if (SND_SOC_DAPM_EVENT_ON(event)) {
                rt5631_spkr_mute(codec, 1);
        } else {
                rt5631_spkr_mute(codec, 0);
	}
        return 0;
}

static const struct snd_soc_dapm_widget olpc_xo_1_75_dapm_widgets[] = {
	SND_SOC_DAPM_HP("Headphone Jack", NULL),
	SND_SOC_DAPM_MIC("Mic Jack", NULL),
};
static const struct snd_soc_dapm_route olpc_xo_1_75_audio_map[] = {
	{"Headphone Jack", NULL, "HPOL"},
	{"Headphone Jack", NULL, "HPOR"},
	{"MIC2", NULL, "Mic Jack"},
};

#if 1 /* Need to make this conditional for mmp3 */
#define HP_GPIO 13

#else
#define HP_GPIO 97
#endif


static struct snd_soc_jack mic_jack;
static struct snd_soc_jack hp_jack;

static struct snd_soc_jack_pin hp_jack_pins[] = {
	{
		.pin	= "Headphone Jack",
		.mask	= SND_JACK_HEADPHONE,
	},

};

static struct snd_soc_jack_pin mic_jack_pins[] = {
	{
		.pin	= "Mic Jack",
		.mask	= SND_JACK_MICROPHONE,
	},
};

static struct snd_soc_jack_gpio hp_jack_gpios[] = {
	{
		.gpio		= HP_GPIO,

		.name		= "hsdet-gpio",
		.report		= SND_JACK_HEADPHONE,
		.debounce_time	= 200,
	},
};

static struct snd_soc_jack_gpio mic_jack_gpios[] = {
	{
		.gpio		= 96,
		.name		= "micdet-gpio",
		.report		= SND_JACK_MICROPHONE,
		.debounce_time	= 200,

	},
};

static struct snd_soc_ops olpc_xo_1_75_ops = {
	.hw_params = olpc_xo_1_75_hw_params,
};

static int olpc_xo_1_75_alc5631_init(struct snd_soc_pcm_runtime *rtd)
{
	struct snd_soc_codec *codec = rtd->codec;
	struct snd_soc_dapm_context *dapm = &codec->dapm;

	int ret;

	/* Add olpc_xo_175 specific widgets */
	ret = snd_soc_dapm_new_controls(dapm, olpc_xo_1_75_dapm_widgets,
					ARRAY_SIZE(olpc_xo_1_75_dapm_widgets));
	if (ret)
		return ret;

	snd_soc_dapm_enable_pin(dapm, "Headphone Jack");
	snd_soc_dapm_enable_pin(dapm, "Mic Jack");
	snd_soc_dapm_sync(dapm);

	ret = snd_soc_dapm_add_routes(dapm, olpc_xo_1_75_audio_map,
				      ARRAY_SIZE(olpc_xo_1_75_audio_map));
	if (ret)
		return ret;

	ret = snd_soc_jack_new(codec, "Mic Jack", SND_JACK_MICROPHONE,
			       &mic_jack);
	if (ret)
		goto err;

	ret = snd_soc_jack_new(codec, "Headphone Jack", SND_JACK_HEADPHONE,
			       &hp_jack);
	if (ret)
		goto err;

	snd_soc_jack_add_pins(&hp_jack, ARRAY_SIZE(hp_jack_pins),
			      hp_jack_pins);

	ret = snd_soc_jack_add_gpios(&hp_jack, ARRAY_SIZE(hp_jack_gpios),
				     hp_jack_gpios);
	if (ret)
		goto err;

	snd_soc_jack_add_pins(&mic_jack, ARRAY_SIZE(mic_jack_pins),
			      mic_jack_pins);

	ret = snd_soc_jack_add_gpios(&mic_jack, ARRAY_SIZE(mic_jack_gpios),
				     mic_jack_gpios);
	if (ret)
		goto err;

//	rt5631_reg_init(rtd->codec);

	return 0;
err:
	return ret;
}

#define DEFAULT_DAI_FORMAT \
  (SND_SOC_DAIFMT_I2S|SND_SOC_DAIFMT_NB_NF|SND_SOC_DAIFMT_CBS_CFS)

/* olpc_xo_1_75 digital audio interface glue - connects codec <--> CPU */
static struct snd_soc_dai_link olpc_xo_1_75_dai = {
#ifndef CONFIG_OF
	.name		= "rt5631",
	.stream_name	= "rt5631",
	.codec_name	= "rt5631.2-001a",
	.platform_name	= "0.pcm",	     // mmp-pcm.c
	.cpu_dai_name	= "c0ffdc00.audio",  // mmp-sspa.c
	.codec_dai_name	= "rt5631-hifi",
#endif
	.dai_fmt = DEFAULT_DAI_FORMAT,
	.init		= olpc_xo_1_75_alc5631_init,
	.ops		= &olpc_xo_1_75_ops,
};

/* olpc_xo_1_75 audio machine driver */
static struct snd_soc_card snd_soc_olpc_xo_1_75 = {
	.name		= "OLPC XO-1.75",
	.owner = THIS_MODULE,
	.dai_link	= &olpc_xo_1_75_dai,
	.num_links	= 1,

	.dapm_widgets = olpc_xo_1_75_dapm_widgets,
        .num_dapm_widgets = ARRAY_SIZE(olpc_xo_1_75_dapm_widgets),
        .dapm_routes = olpc_xo_1_75_audio_map,
        .num_dapm_routes = ARRAY_SIZE(olpc_xo_1_75_audio_map),
};

static int __devinit olpc_xo_1_75_probe(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node;
	int ret;

	if (np) {
		struct device_node *other_np;

		other_np = of_parse_phandle(np, "codec-node", 0);
		if (other_np) {
			olpc_xo_1_75_dai.codec_of_node = other_np;
			olpc_xo_1_75_dai.codec_name = NULL;
			of_node_put(other_np);
		}

		other_np = of_parse_phandle(np, "cpu-dai-node", 0);
		if (other_np) {
			olpc_xo_1_75_dai.cpu_dai_of_node = other_np;
			olpc_xo_1_75_dai.cpu_dai_name = NULL;
			of_node_put(other_np);
		}

		other_np = of_parse_phandle(np, "platform-node", 0);
		if (other_np) {
			olpc_xo_1_75_dai.platform_of_node = other_np;
			olpc_xo_1_75_dai.platform_name = NULL;
			of_node_put(other_np);
		}

		of_property_read_u32(np, "dai-format", &olpc_xo_1_75_dai.dai_fmt);
		of_property_read_string(np, "codec-dai-name", &olpc_xo_1_75_dai.codec_dai_name);
		of_property_read_string(np, "dai-link-name", &olpc_xo_1_75_dai.name);
		of_property_read_string(np, "codec-dai-name", &olpc_xo_1_75_dai.stream_name);
	}

	snd_soc_olpc_xo_1_75.dev = &pdev->dev;
	ret = snd_soc_register_card(&snd_soc_olpc_xo_1_75);
	if (ret)
		dev_err(&pdev->dev, "snd_soc_register_card() failed: %d\n",
			ret);

	return ret;
}

static int __devexit olpc_xo_1_75_remove(struct platform_device *pdev)
{
	snd_soc_unregister_card(&snd_soc_olpc_xo_1_75);
	return 0;
}

static const struct of_device_id olpc_xo_1_75_dt_ids[] = {
	{ .compatible = "olpc,xo4-audio", },
	{ .compatible = "olpc,xo3-audio", },
	{ .compatible = "olpc,xo1.75-audio", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, olpc_xo_1_75_dt_ids);


static struct platform_driver olpc_xo_1_75_snd_driver = {
	.driver		= {
		.name	= "olpc-xo-1-75-audio",
		.owner	= THIS_MODULE,
                .of_match_table = olpc_xo_1_75_dt_ids,
	},
	.probe		= olpc_xo_1_75_probe,
	.remove		= __devexit_p(olpc_xo_1_75_remove),
};

module_platform_driver(olpc_xo_1_75_snd_driver);

MODULE_AUTHOR("Lennert Buytenhek <buytenh@wantstofly.org>");
MODULE_DESCRIPTION("ALSA SoC OLPC XO-1.75");
MODULE_LICENSE("GPL");
