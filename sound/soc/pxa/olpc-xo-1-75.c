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
#include <linux/timer.h>
#include <linux/gpio.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/soc-dapm.h>
#include <sound/jack.h>
#include <mach/olpc-xo-1-75.h>

#include "../codecs/rt5631.h"
#include "mmp-sspa.h"

#define MMP2_I2S_SYSCLK	0
#define RT5631_SYSCLK	1

static int olpc_xo_1_75_hw_params(struct snd_pcm_substream *substream,
				  struct snd_pcm_hw_params *params)
{
#if 1
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;
	int freq_out, sspa_mclk, sysclk;
	int sspa_div;

	if (params_rate(params) > 11025) {
		freq_out  = params_rate(params) * 512;
		sysclk    = params_rate(params) * 256;
		sspa_mclk = params_rate(params) * 64;
	} else {
		freq_out  = params_rate(params) * 1024;
		sysclk    = params_rate(params) * 512;
		sspa_mclk = params_rate(params) * 64;
	}
	sspa_div = freq_out;
	do_div(sspa_div, sspa_mclk);

	snd_soc_dai_set_sysclk(cpu_dai, MMP_SSPA_CLK_AUDIO, freq_out, 0);
	snd_soc_dai_set_pll(cpu_dai, MMP_SYSCLK, 0, freq_out, sysclk);
	snd_soc_dai_set_pll(cpu_dai, MMP_SSPA_CLK, 0, freq_out, sspa_mclk);

	// Need to do something analagous for rt5631
	snd_soc_dai_set_sysclk(codec_dai, RT5631_SYSCLK, sysclk, 0);

	return 0;
#else
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;
	unsigned int clk = 0;
	int bfs, rfs = 256, ret;
	u32 pll_out;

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

	/* Set the Codec DAI configuration */
	ret = snd_soc_dai_set_fmt(codec_dai, SND_SOC_DAIFMT_I2S
				  | SND_SOC_DAIFMT_NB_NF
				  | SND_SOC_DAIFMT_CBS_CFS);
	if (ret < 0) return ret;

	/* Set the AP DAI configuration */
	ret = snd_soc_dai_set_fmt(cpu_dai, SND_SOC_DAIFMT_I2S
				  | SND_SOC_DAIFMT_NB_NF
				  | SND_SOC_DAIFMT_CBS_CFS);
	if (ret < 0) return ret;

	ret = snd_soc_dai_set_sysclk(codec_dai, 0, pll_out,
				     SND_SOC_CLOCK_OUT);
	if (ret < 0) {
		pr_err("codec_dai sysclk err!\n");
		return ret;
	}

	ret = snd_soc_dai_set_sysclk(cpu_dai, MMP2_I2S_SYSCLK, clk,
				     SND_SOC_CLOCK_OUT);
	if (ret < 0)
		return ret;

	return 0;
#endif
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
	SND_SOC_DAPM_HP("Headphone Jack", olpc_xo_1_75_hp_event),
	SND_SOC_DAPM_MIC("Mic Jack", NULL),
};
static const struct snd_soc_dapm_route olpc_xo_1_75_audio_map[] = {
	{"Headphone Jack", NULL, "HPOL"},
	{"Headphone Jack", NULL, "HPOR"},
	{"MIC2", NULL, "Mic Jack"},
};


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
		.gpio		= 97,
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

static int olpc_xo_1_75_rt5631_init(struct snd_soc_pcm_runtime *rtd)
{
	struct snd_soc_codec *codec = rtd->codec;
	struct snd_soc_dapm_context *dapm = &codec->dapm;
	int ret;
	/* Add any controls? */

	snd_soc_dapm_enable_pin(dapm, "Headphone Jack");
	snd_soc_dapm_enable_pin(dapm, "Mic Jack");
	snd_soc_dapm_sync(dapm);

#if 0 // Adding jack gpios not working yet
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
#endif
	return 0;
err:
	return ret;
}

/* olpc_xo_1_75 digital audio interface glue - connects codec <--> CPU */
static struct snd_soc_dai_link olpc_xo_1_75_dai[] = {
  {
	.name		= "rt5631",
	.stream_name	= "rt5631",
	.codec_name	= "rt5631.0-001a",
	//	.platform_name	= "mmp-pcm-audio.0",
	.platform_name	= "mmp-pcm-audio",
	.cpu_dai_name	= "mmp-sspa-dai.0",
	.codec_dai_name	= "rt5631-hifi",
	.dai_fmt 	= SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF |
				SND_SOC_DAIFMT_CBS_CFS,
	.init		= olpc_xo_1_75_rt5631_init,
	.ops		= &olpc_xo_1_75_ops,
  },
};

/* olpc_xo_1_75 audio machine driver */
static struct snd_soc_card snd_soc_olpc_xo_1_75 = {
	.name		= "OLPC XO-1.75",
	.dai_link	= olpc_xo_1_75_dai,
	.num_links	= ARRAY_SIZE(olpc_xo_1_75_dai),

	.dapm_widgets = olpc_xo_1_75_dapm_widgets,
	.num_dapm_widgets = ARRAY_SIZE(olpc_xo_1_75_dapm_widgets),
	.dapm_routes = olpc_xo_1_75_audio_map,
	.num_dapm_routes = ARRAY_SIZE(olpc_xo_1_75_audio_map),
};


static int __devinit olpc_xo_1_75_probe(struct platform_device *pdev)
{
	int ret;
#if 0
	if (!machine_is_olpc_xo_1_75() && !machine_is_olpc_xo_3())
		return -ENODEV;
#endif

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

static struct platform_driver mmp_driver = {
	.driver		= {
		.name	= "olpc-xo-1-75-audio",
		.owner	= THIS_MODULE,
	},
	.probe		= olpc_xo_1_75_probe,
	.remove		= __devexit_p(olpc_xo_1_75_remove),
};


module_platform_driver(mmp_driver);

MODULE_AUTHOR("Lennert Buytenhek <buytenh@wantstofly.org>");
MODULE_DESCRIPTION("ALSA SoC OLPC XO-1.75");
MODULE_LICENSE("GPL");
