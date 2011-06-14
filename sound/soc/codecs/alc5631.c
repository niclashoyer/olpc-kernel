/*
 * alc5631.c  --  alc5631 ALSA Soc Audio driver
 *
 * Copyright 2009 Realtek Microelectronics
 * Author: flove <flove@realtek.com>
 *
 * Copyright 2011 Lennert Buytenhek <buytenh@wantstofly.org>
 *
 * Based on alc5623.c
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/module.h>
#include <linux/errno.h>
#include <linux/device.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <sound/initval.h>
#include <sound/soc.h>
#include <sound/tlv.h>

#define ALC5631_RESET		0x00

struct alc5631_priv {
	void *control_data;
	struct mutex mutex;
};

static inline int alc5631_reset(struct snd_soc_codec *codec)
{
	return snd_soc_write(codec, ALC5631_RESET, 0);
}

static int alc5631_probe(struct snd_soc_codec *codec)
{
	int ret;

	ret = snd_soc_codec_set_cache_io(codec, 8, 16, SND_SOC_I2C);
	if (ret < 0) {
		dev_err(codec->dev, "Failed to set cache I/O: %d\n", ret);
		return ret;
	}

	alc5631_reset(codec);

	return ret;
}

static int alc5631_remove(struct snd_soc_codec *codec)
{
	return 0;
}

static int alc5631_set_bias_level(struct snd_soc_codec *codec,
				  enum snd_soc_bias_level level)
{
	return 0;
}

static struct snd_soc_codec_driver soc_codec_device_alc5631 = {
	.probe		= alc5631_probe,
	.remove		= alc5631_remove,
	.set_bias_level	= alc5631_set_bias_level,
	.reg_word_size	= 2,
};

#define ALC5631_FORMATS		(SNDRV_PCM_FMTBIT_S8		| \
				 SNDRV_PCM_FMTBIT_S16_LE	| \
				 SNDRV_PCM_FMTBIT_S24_LE	| \
				 SNDRV_PCM_FMTBIT_S20_3LE)

static int alc5631_pcm_hw_params(struct snd_pcm_substream *substream,
                struct snd_pcm_hw_params *params, struct snd_soc_dai *dai)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_codec *codec = rtd->codec;

	snd_soc_write(codec, 0x02, 0x4e4e);
	snd_soc_write(codec, 0x04, 0xc0c0);
	snd_soc_write(codec, 0x14, 0xb0b0);
	snd_soc_write(codec, 0x1a, 0xdf00);
	snd_soc_write(codec, 0x1c, 0xdf00);
	snd_soc_write(codec, 0x22, 0x6600);
	snd_soc_write(codec, 0x28, 0xd0d0);
	snd_soc_write(codec, 0x2a, 0x9000);
	snd_soc_write(codec, 0x2c, 0x0000);
	snd_soc_write(codec, 0x34, 0x8001);
	snd_soc_write(codec, 0x3a, 0x9fe0);
	snd_soc_write(codec, 0x3c, 0xa01d);
	snd_soc_write(codec, 0x3e, 0xfc00);
	snd_soc_write(codec, 0x40, 0x8000);
	snd_soc_write(codec, 0x52, 0xec90);
	snd_soc_write(codec, 0x56, 0x4000);

	return 0;
}

static int alc5631_mute(struct snd_soc_dai *dai, int mute)
{
	return 0;
}

static int alc5631_set_dai_fmt(struct snd_soc_dai *codec_dai,
                unsigned int fmt)
{
	return 0;
}

static int alc5631_set_dai_sysclk(struct snd_soc_dai *codec_dai,
                int clk_id, unsigned int freq, int dir)
{
	return 0;
}

static int alc5631_set_dai_pll(struct snd_soc_dai *codec_dai, int pll_id,
                int source, unsigned int freq_in, unsigned int freq_out)
{
	return 0;
}

static struct snd_soc_dai_ops alc5631_dai_ops = {
	.hw_params	= alc5631_pcm_hw_params,
	.digital_mute	= alc5631_mute,
	.set_fmt	= alc5631_set_dai_fmt,
	.set_sysclk	= alc5631_set_dai_sysclk,
	.set_pll	= alc5631_set_dai_pll,
};

static struct snd_soc_dai_driver alc5631_dai = {
	.name		= "alc5631-hifi",
	.playback	= {
		.stream_name	= "Playback",
		.channels_min	= 1,
		.channels_max	= 2,
		.rate_min	= 8000,
		.rate_max	= 48000,
		.rates		= SNDRV_PCM_RATE_8000_192000,
		.formats	= ALC5631_FORMATS,
	},
	.capture	= {
		.stream_name	= "Capture",
		.channels_min	= 1,
		.channels_max	= 2,
		.rate_min	= 8000,
		.rate_max	= 48000,
		.rates		= SNDRV_PCM_RATE_8000_96000,
		.formats	= ALC5631_FORMATS,
	},
	.ops		= &alc5631_dai_ops,
};

static int alc5631_i2c_probe(struct i2c_client *client,
			     const struct i2c_device_id *id)
{
	struct alc5631_priv *alc5631;
	int ret;

	alc5631 = kzalloc(sizeof(struct alc5631_priv), GFP_KERNEL);
	if (alc5631 == NULL)
		return -ENOMEM;

	i2c_set_clientdata(client, alc5631);

	alc5631->control_data = client;
	mutex_init(&alc5631->mutex);

	ret = snd_soc_register_codec(&client->dev,
			&soc_codec_device_alc5631, &alc5631_dai, 1);
	if (ret < 0) {
		dev_err(&client->dev, "Failed to register codec: %d\n", ret);
		kfree(alc5631);
	}

	return ret;
}

static int __devexit alc5631_i2c_remove(struct i2c_client *i2c)
{
	struct alc5631_priv *alc5631 = i2c_get_clientdata(i2c);

	snd_soc_unregister_codec(&i2c->dev);
	kfree(alc5631);

	return 0;
}

static const struct i2c_device_id alc5631_id[] = {
	{ "alc5631", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, alc5631_id);

static struct i2c_driver alc5631_i2c_driver = {
	.driver = {
		.name = "alc5631",
		.owner = THIS_MODULE,
	},
	.probe = alc5631_i2c_probe,
	.remove = __devexit_p(alc5631_i2c_remove),
	.id_table = alc5631_id,
};

static int __init alc5631_init(void)
{
	return i2c_add_driver(&alc5631_i2c_driver);
}
module_init(alc5631_init);

static void __exit alc5631_exit(void)
{
	i2c_del_driver(&alc5631_i2c_driver);
}
module_exit(alc5631_exit);

MODULE_AUTHOR("Lennert Buytenhek <buytenh@wantstofly.org>");
MODULE_DESCRIPTION("ALC5631 ASoC driver");
MODULE_LICENSE("GPL");
