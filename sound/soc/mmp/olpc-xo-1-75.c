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
#include <sound/soc.h>
#include <sound/jack.h>

#include <asm/mach-types.h>
#include <mach/hardware.h>
#include <mach/olpc-xo-1-75.h>

#include "mmp2-i2s.h"

static int olpc_xo_1_75_hw_params(struct snd_pcm_substream *substream,
	struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;
	unsigned int clk = 0;
	int ret = 0;

	switch (params_rate(params)) {
	case 8000:
	case 16000:
	case 48000:
	case 96000:
		clk = 12288000;
		break;
	case 11025:
	case 22050:
	case 44100:
		clk = 11289600;
		break;
	default:
		clk = 12288000;
	}

	ret = snd_soc_dai_set_fmt(codec_dai, SND_SOC_DAIFMT_LEFT_J |
		SND_SOC_DAIFMT_NB_NF | SND_SOC_DAIFMT_CBS_CFS);
	if (ret < 0)
		return ret;
	ret = snd_soc_dai_set_fmt(cpu_dai, SND_SOC_DAIFMT_LEFT_J |
		SND_SOC_DAIFMT_NB_NF | SND_SOC_DAIFMT_CBS_CFS);
	if (ret < 0)
		return ret;

#if 0
	ret = snd_soc_dai_set_sysclk(codec_dai, ALC5631_SYSCLK, 0,
		SND_SOC_CLOCK_IN);
	if (ret < 0)
		return ret;
#endif

	ret = snd_soc_dai_set_sysclk(cpu_dai, MMP2_I2S_SYSCLK, clk,
		SND_SOC_CLOCK_OUT);
	if (ret < 0)
		return ret;
	return 0;
}

static struct snd_soc_jack mic_jack;
static struct snd_soc_jack hp_jack;

static struct snd_soc_jack_pin hp_jack_pins[] = {
	{ .pin = "Headphone Jack", .mask = SND_JACK_HEADPHONE, },
};

static struct snd_soc_jack_pin mic_jack_pins[] = {
	{ .pin = "Microphone Jack", .mask = SND_JACK_MICROPHONE, },
};

static struct snd_soc_jack_gpio mic_jack_gpios[] = {
	{
		.gpio		= 96,
		.name		= "micdet-gpio",
		.report		= SND_JACK_MICROPHONE,
		.debounce_time	= 200,
		.invert		= 1,
	},
};

static struct snd_soc_jack_gpio hp_jack_gpios[] = {
	{
		.gpio		= 97,
		.name		= "hsdet-gpio",
		.report		= SND_JACK_HEADPHONE,
		.debounce_time	= 200,
		.invert		= 1,
	},
};

static int olpc_xo_1_75_alc5631_init(struct snd_soc_pcm_runtime *rtd)
{
	struct snd_soc_codec *codec = rtd->codec;
	int ret;

	ret = snd_soc_jack_new(codec, "Microphone Jack", SND_JACK_MICROPHONE,
			       &mic_jack);
	if (ret) goto err;
	ret = snd_soc_jack_add_pins(&mic_jack, ARRAY_SIZE(mic_jack_pins),
				    mic_jack_pins);
	if (ret) goto err;
	ret = snd_soc_jack_add_gpios(&mic_jack, ARRAY_SIZE(mic_jack_gpios),
				     mic_jack_gpios);

	ret = snd_soc_jack_new(codec, "Headphone Jack", SND_JACK_HEADPHONE,
			       &hp_jack);
	if (ret) goto free;
	ret = snd_soc_jack_add_pins(&hp_jack, ARRAY_SIZE(hp_jack_pins),
				    hp_jack_pins);
	if (ret) goto free;
	ret = snd_soc_jack_add_gpios(&hp_jack, ARRAY_SIZE(hp_jack_gpios),
				     hp_jack_gpios);
	if (ret) goto free;
	return 0;
free:
	snd_soc_jack_free_gpios(&mic_jack, ARRAY_SIZE(mic_jack_gpios),
				mic_jack_gpios);
err:
	return ret;
}

static struct snd_soc_ops olpc_xo_1_75_ops = {
	.hw_params = olpc_xo_1_75_hw_params,
};

/* olpc_xo_1_75 digital audio interface glue - connects codec <--> CPU */
static struct snd_soc_dai_link olpc_xo_1_75_dai = {
	.name		= "alc5631",
	.stream_name	= "alc5631",
	.codec_name	= "alc5631.0-001a",
	.platform_name	= "mmp2-pcm-audio.0",
	.cpu_dai_name	= "mmp2-i2s.0",
	.codec_dai_name	= "alc5631-hifi",
	.init		= olpc_xo_1_75_alc5631_init,
	.ops		= &olpc_xo_1_75_ops,
};

/* olpc_xo_1_75 audio machine driver */
static struct snd_soc_card snd_soc_olpc_xo_1_75 = {
	.name		= "OLPC XO-1.75",
	.dai_link	= &olpc_xo_1_75_dai,
	.num_links	= 1,
};

static struct platform_device *olpc_xo_1_75_snd_device;

static int __init olpc_xo_1_75_init(void)
{
	int ret;

	if (!machine_is_olpc_xo_1_75())
		return -ENODEV;

	olpc_xo_1_75_snd_device = platform_device_alloc("soc-audio", -1);
	if (!olpc_xo_1_75_snd_device)
		return -ENOMEM;

	platform_set_drvdata(olpc_xo_1_75_snd_device, &snd_soc_olpc_xo_1_75);

	ret = platform_device_add(olpc_xo_1_75_snd_device);
	if (ret)
		platform_device_put(olpc_xo_1_75_snd_device);

	return ret;
}

static void __exit olpc_xo_1_75_exit(void)
{
	snd_soc_jack_free_gpios(&hp_jack, ARRAY_SIZE(hp_jack_gpios),
				hp_jack_gpios);
	snd_soc_jack_free_gpios(&mic_jack, ARRAY_SIZE(mic_jack_gpios),
				mic_jack_gpios);
	platform_device_unregister(olpc_xo_1_75_snd_device);

}

module_init(olpc_xo_1_75_init);
module_exit(olpc_xo_1_75_exit);

MODULE_AUTHOR("Lennert Buytenhek <buytenh@wantstofly.org>");
MODULE_DESCRIPTION("ALSA SoC OLPC XO-1.75");
MODULE_LICENSE("GPL");
