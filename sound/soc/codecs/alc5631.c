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
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <sound/initval.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/soc-dapm.h>
#include <sound/tlv.h>
#include "alc5623.h"

#define GPIO_DC_MODE		143
#define ALC5631_RESET		0x00

#define ALC5631_GBL_CLK_PLL_SOUR_SEL_BITCLK (1 << 12)
#define ALC5631_GBL_CLK_SYS_SOUR_SEL_PLL ((1 << 14) | (1 << 15))
#define ALC5631_MISC_M_DAC_L_INPUT (1 << 15)
#define ALC5631_MISC_M_DAC_R_INPUT (1 << 7)
#define ALC5631_MIC_INPUT_CONTROL 	0x0E
#define ALC5631_STEREO_DAC_CONTROL	0x10
#define ALC5631_ADC_CONTROL1 		0x12
#define ALC5631_STEREO_ADC_CONTROL1 	0x12
#define ALC5631_ADC_CONTROL2 		0x16
#define ALC5631_OUTMIXER_L_CTRL 	0x1a
#define ALC5631_DIG_MIC_CTRL 		0x24
#define ALC5631_MONO_INPUT_VOL 		0x26
#define ALC5631_SPK_MIXER_CTRL 		0x28
#define ALC5631_ADC_REC_MIXER			0x14
#define ALC5631_OUTMIXER_R_CTRL 0x1c
#define ALC5631_AXO1MIXER_CTRL 0x1e
#define ALC5631_AXO2MIXER_CTRL 0x20

#define ALC5631_SPK_MONO_OUT_CTRL 	0x2a
#define ALC5631_SPK_MONO_HP_OUT_CTRL 	0x2c
#define ALC5631_STEREO_AD_DA_CLK_CTRL 	0x38
#define ALC5631_PWR_MANAG_ADD1 		0x3a
#define ALC5631_PWR_MANAG_ADD2 		0x3b
#define ALC5631_PWR_MANAG_ADD3 		0x3c
#define ALC5631_PWR_MANAG_ADD4 		0x3e
#define VIRTUAL_POWER_CONTROL 		0x90
#define ALC5631_INT_ST_IRQ_CTRL_1	0X48			//INTERNAL STATUS AND IRQ CONTROL 1
#define ALC5631_INT_ST_IRQ_CTRL_2	0X4A			//INTERNAL STATUS AND IRQ CONTROL 1
#define ALC5631_DEPOP_FUN_CTRL_1	0X54			//DE-POP FUNCTION CONTROL 1
#define ALC5631_DEPOP_FUN_CTRL_2	0X56			//DE-POP FUNCTION CONTROL 2
#define ALC5631_SOFT_VOL_CTRL 		0x5c
#define ALC5631_FORMATS		(SNDRV_PCM_FMTBIT_S8		| \
				 SNDRV_PCM_FMTBIT_S16_LE	| \
				 SNDRV_PCM_FMTBIT_S24_LE	| \
				 SNDRV_PCM_FMTBIT_S20_3LE)

#define ALC5631_DAI_I2S_DL_MASK			(3 <<  2)
#define ALC5631_DAI_I2S_DL_16			(0 <<  2)
#define ALC5631_DAI_I2S_DL_20			(1 <<  2)
#define	ALC5631_DAI_I2S_DL_24			(2 <<  2)
#define ALC5631_DAI_I2S_DL_8			(3 <<  2)

#define ALC5631_DAI_I2S_DF_PCM_A		(2 <<  0)
#define ALC5631_DAI_I2S_DF_PCM_B		(3 <<  0)
#define	ALC5631_DAI_I2S_DF_LEFT			(1 <<  0)
#define ALC5631_DAI_I2S_DF_I2S			(0 <<  0)

//Power managment addition 1 (0x3A),0:Disable,1:Enable
#define PWR_MAIN_I2S_EN					(0x1<<15)
#define PWR_CLASS_D						(0x1<<12)	
#define PWR_ADC_L_CLK					(0x1<<11)
#define PWR_ADC_R_CLK					(0x1<<10)
#define PWR_DAC_L_CLK					(0x1<< 9)
#define	PWR_DAC_R_CLK					(0x1<< 8)
#define	PWR_DAC_REF						(0x1<< 7)
#define	PWR_DAC_L_TO_MIXER					(0x1<< 6)
#define	PWR_DAC_R_TO_MIXER					(0x1<<5)


//Power managment addition 2 (0x3B),0:Disable,1:Enable
#define PWR_OUTMIXER_L					(0x1<<15)
#define PWR_OUTMIXER_R					(0x1<<14)
#define PWR_SPKMIXER_L					(0x1<<13)
#define PWR_SPKMIXER_R					(0x1<<12)
#define PWR_RECMIXER_L					(0x1<<11)
#define PWR_RECMIXER_R					(0x1<<10)
#define PWR_MIC1_BOOT_GAIN				(0x1<< 5)
#define PWR_MIC2_BOOT_GAIN				(0x1<< 4)
#define PWR_MICBIAS1_VOL				(0x1<< 3)
#define PWR_MICBIAS2_VOL				(0x1<< 2)
#define PWR_PLL							(0x1<< 1)


//Power managment addition 3(0x3C),0:Disable,1:Enable
#define PWR_VREF					(0x1<<15)
#define PWR_FAST_VREF_CTRL			(0x1<<14)
#define PWR_MAIN_BIAS				(0x1<<13)
#define PWR_AXO1MIXER				(0x1<<11)
#define PWR_AXO2MIXER				(0x1<<10)
#define PWR_MONOMIXER				(0x1<< 9)
#define PWR_MONO_DEPOP_DIS			(0x1<< 8)
#define PWR_MONO_AMP_EN				(0x1<< 7)
#define PWR_CHARGE_PUMP				(0x1<<4)
#define PWR_HP_L_AMP				(0x1<<3)
#define PWR_HP_R_AMP				(0x1<<2)
#define PWR_HP_DEPOP_DIS			(0x1<<1)
#define PWR_HP_AMP_DRIVING			(0x1)


//Power managment addition 4(0x3E),0:Disable,1:Enable
#define PWR_SPK_L_VOL				(0x1<<15)
#define PWR_SPK_R_VOL				(0x1<<14)
#define PWR_LOUT_VOL				(0x1<<13)
#define PWR_ROUT_VOL				(0x1<<12)
#define PWR_HP_L_OUT_VOL			(0x1<<11)
#define PWR_HP_R_OUT_VOL			(0x1<<10)
#define PWR_AXIL_IN_VOL				(0x1<< 9)
#define PWR_AXIR_IN_VOL				(0x1<< 8)
#define PWR_MONO_IN_P_VOL			(0x1<< 7)
#define PWR_MONO_IN_N_VOL			(0x1<< 6)


struct alc5631_priv {
	void *control_data;
	struct mutex mutex;
	unsigned int sysclk;
	struct snd_soc_jack *jack;
};

static void snd_soc_set(struct snd_soc_codec *codec, unsigned int reg, u32 mask)
{
  snd_soc_write(codec, reg, snd_soc_read(codec, reg) | mask);
}

static void snd_soc_clr(struct snd_soc_codec *codec, unsigned int reg, u32 mask)
{
  snd_soc_write(codec, reg, snd_soc_read(codec, reg) & ~mask);
}
#if 0
static void print_regs(struct snd_soc_codec *codec) {
	printk ("REGS---\n"
		"02: %08x\n04: %08x\n3a: %08x\n3b: %08x\n3c: %08x\n3e: %08x\n"
		"5c: %08x\n4a: %08x\n6a: %08x\n6c: %08x\n54: %08x\n",
		snd_soc_read(codec, 0x02),
		snd_soc_read(codec, 0x04),
		snd_soc_read(codec, 0x3a),
		snd_soc_read(codec, 0x3b),
		snd_soc_read(codec, 0x3c),
		snd_soc_read(codec, 0x3e),
		snd_soc_read(codec, 0x5c),
		snd_soc_read(codec, 0x4a),
		snd_soc_read(codec, 0x6a),
		snd_soc_read(codec, 0x6c),
		snd_soc_read(codec, 0x54));
}
#endif
//static const DECLARE_TLV_DB_SCALE(hp_tlv, -4650, 150, 0);

static const DECLARE_TLV_DB_LINEAR(hp_tlv, -4650, 1200);
static const DECLARE_TLV_DB_SCALE(vol_tlv, -3450, 150, 0);
static const DECLARE_TLV_DB_SCALE(vol1_tlv, -2100, 300, 0);
static const DECLARE_TLV_DB_SCALE(vol2_tlv, -2850, 38, 0);
static const DECLARE_TLV_DB_SCALE(adc_rec_tlv, -9562, 38, 0);

//static const DECLARE_TLV_DB_SCALE(dac_tlv, -9562, 38, 0);
static const DECLARE_TLV_DB_LINEAR(dac_tlv, -9562, 0);

static const unsigned int bias_tlv[] = {
	TLV_DB_RANGE_HEAD(2),
	0, 0, TLV_DB_SCALE_ITEM(90, 0, 0),
	1, 1, TLV_DB_SCALE_ITEM(75, 0, 0),
};
static const unsigned int boost_tlv[] = {
	TLV_DB_RANGE_HEAD(2),
	0, 0, TLV_DB_SCALE_ITEM(0, 0, 0),
	1, 1, TLV_DB_SCALE_ITEM(2000, 0, 0),
};
static const unsigned int boost1_tlv[] = {
	TLV_DB_RANGE_HEAD(9),
	0, 0, TLV_DB_SCALE_ITEM(0, 0, 0),
	1, 1, TLV_DB_SCALE_ITEM(2000, 0, 0),
	2, 2, TLV_DB_SCALE_ITEM(2400, 0, 0),
	3, 3, TLV_DB_SCALE_ITEM(3000, 0, 0),
	4, 4, TLV_DB_SCALE_ITEM(3500, 0, 0),
	5, 5, TLV_DB_SCALE_ITEM(4000, 0, 0),
	6, 6, TLV_DB_SCALE_ITEM(4400, 0, 0),
	7, 7, TLV_DB_SCALE_ITEM(5000, 0, 0),
	8, 8, TLV_DB_SCALE_ITEM(5200, 0, 0),
};
static const unsigned int dig_tlv[] = {
	TLV_DB_RANGE_HEAD(8),
	0, 0, TLV_DB_SCALE_ITEM(0, 0, 0),
	1, 1, TLV_DB_SCALE_ITEM(800, 0, 0),
	2, 2, TLV_DB_SCALE_ITEM(2100, 0, 0),
	3, 3, TLV_DB_SCALE_ITEM(3160, 0, 0),
	4, 4, TLV_DB_SCALE_ITEM(3860, 0, 0),
	5, 5, TLV_DB_SCALE_ITEM(4500, 0, 0),
	6, 6, TLV_DB_SCALE_ITEM(5900, 0, 0),
	7, 7, TLV_DB_SCALE_ITEM(7400, 0, 0),
};

static const unsigned int spk_tlv[] = {
	TLV_DB_RANGE_HEAD(40),
	0, 0, TLV_DB_SCALE_ITEM(1200, 0, 0),
	1, 1, TLV_DB_SCALE_ITEM(1050, 0, 0),
	2, 2, TLV_DB_SCALE_ITEM(900, 0, 0),
	3, 3, TLV_DB_SCALE_ITEM(750, 0, 0),
	4, 4, TLV_DB_SCALE_ITEM(600, 0, 0),
	5, 5, TLV_DB_SCALE_ITEM(450, 0, 0),
	6, 6, TLV_DB_SCALE_ITEM(300, 0, 0),
	7, 7, TLV_DB_SCALE_ITEM(150, 0, 0),
	8, 8, TLV_DB_SCALE_ITEM(0, 0, 0),
	9, 9, TLV_DB_SCALE_ITEM(-150, 0, 0),
	10, 10, TLV_DB_SCALE_ITEM(-300, 0, 0),
	11, 11, TLV_DB_SCALE_ITEM(-450, 0, 0),
	12, 12, TLV_DB_SCALE_ITEM(-600, 0, 0),
	13, 13, TLV_DB_SCALE_ITEM(-750, 0, 0),
	14, 14, TLV_DB_SCALE_ITEM(-900, 0, 0),
	15, 15, TLV_DB_SCALE_ITEM(-1050, 0, 0),
	16, 16, TLV_DB_SCALE_ITEM(-1200, 0, 0),
	17, 17, TLV_DB_SCALE_ITEM(-1350, 0, 0),
	18, 18, TLV_DB_SCALE_ITEM(-1500, 0, 0),
	19, 19, TLV_DB_SCALE_ITEM(-1650, 0, 0),
	20, 20, TLV_DB_SCALE_ITEM(-1800, 0, 0),
	21, 21, TLV_DB_SCALE_ITEM(-1950, 0, 0),
	22, 22, TLV_DB_SCALE_ITEM(-2100, 0, 0),
	23, 23, TLV_DB_SCALE_ITEM(-2250, 0, 0),
	24, 24, TLV_DB_SCALE_ITEM(-2400, 0, 0),
	25, 25, TLV_DB_SCALE_ITEM(-2550, 0, 0),
	26, 26, TLV_DB_SCALE_ITEM(-2700, 0, 0),
	27, 27, TLV_DB_SCALE_ITEM(-2850, 0, 0),
	28, 28, TLV_DB_SCALE_ITEM(-3000, 0, 0),
	29, 29, TLV_DB_SCALE_ITEM(-3150, 0, 0),
	30, 30, TLV_DB_SCALE_ITEM(-3300, 0, 0),
	31, 31, TLV_DB_SCALE_ITEM(-3450, 0, 0),
	32, 32, TLV_DB_SCALE_ITEM(-3600, 0, 0),
	33, 33, TLV_DB_SCALE_ITEM(-3750, 0, 0),
	34, 34, TLV_DB_SCALE_ITEM(-3900, 0, 0),
	35, 35, TLV_DB_SCALE_ITEM(-4050, 0, 0),
	36, 36, TLV_DB_SCALE_ITEM(-4200, 0, 0),
	37, 37, TLV_DB_SCALE_ITEM(-4350, 0, 0),
	38, 38, TLV_DB_SCALE_ITEM(-4500, 0, 0),
	39, 39, TLV_DB_SCALE_ITEM(-4650, 0, 0),
};


static int dc_mode_get(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	ucontrol->value.enumerated.item[0] = gpio_get_value(GPIO_DC_MODE);
	return 0;
}

static int dc_mode_put(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	int setting = ucontrol->value.enumerated.item[0];
	struct snd_soc_codec *codec = kcontrol->private_data;

	if (setting != 0) {
	  snd_soc_clr(codec, 0x22, 0xff00);
	  snd_soc_clr(codec, 0x40, 0x0040);
	}
	else
	  snd_soc_write(codec, 0x22, 0x5500);
	gpio_set_value(GPIO_DC_MODE, setting);
	return 0;
}

static const struct snd_kcontrol_new alc5623_snd_controls[] = {
	SOC_DOUBLE_TLV("Speaker Playback Volume",
			0x02, 8, 0, 63, 1, spk_tlv),
	SOC_DOUBLE("Speaker Playback Switch",
			0x02, 15, 7, 1, 0),

	SOC_DOUBLE_TLV("Headphone Playback Volume",
			ALC5623_HP_OUT_VOL, 8, 0, 31, 1, hp_tlv),
	SOC_DOUBLE("Headphone Playback Switch",
			ALC5623_HP_OUT_VOL, 14, 6, 1, 1),
	SOC_SINGLE("MIC Bias", 0x3B, 2, 2, 1),
	SOC_DOUBLE("Mic Boost Enable", 0x3b, 5, 4, 1, 1),
#if 0
	SOC_DOUBLE_TLV("Mic Boost Enable",
		       0x22, 12, 8, 15, 1, boost_tlv),
	SOC_DOUBLE_TLV("Auxout Playback Volume",
		       ALC5623_MONO_AUX_OUT_VOL, 8, 0, 31, 1, hp_tlv),
#endif
	SOC_DOUBLE("Auxout Playback Switch",
		   ALC5623_MONO_AUX_OUT_VOL, 15, 7, 1, 1),

	SOC_DOUBLE_TLV("AuxI Capture Volume",
		       0x0A, 8, 0, 31, 1, vol_tlv),
#if 0
	SOC_DOUBLE("ADC Capture Switch",
		   ALC5631_ADC_CONTROL1, 15, 7, 1, 1),
#endif

	SOC_DOUBLE_TLV("Mic Capture Volume",
		       0x1E, 12, 8, 7, 1, vol1_tlv),

	SOC_DOUBLE_TLV("ADC Capture Volume",
		       0x16, 8, 0, 127, 1, adc_rec_tlv),
	SOC_DOUBLE_TLV("Capture",
		       0x16, 8, 0, 127, 1, adc_rec_tlv),

	SOC_DOUBLE("ADC Capture Switch",
		   ALC5631_ADC_CONTROL1, 15, 7, 1, 1),

	SOC_DOUBLE_TLV("Capture Gain",
		       0x22, 12, 8, 8, 1, boost1_tlv),
#if 0
	SOC_SINGLE_TLV("Speaker AC Gain",
		       0x40, 14, 12, 1, dig_tlv),
#endif
	SOC_SINGLE_BOOL_EXT("DC Mode Enable", 0, dc_mode_get, dc_mode_put),
};

#define snd_soc_write_mask(a, b, c, d) {}
static int spk_event(struct snd_soc_dapm_widget *w, 
	struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = w->codec;
	unsigned int l, r;
	
	l = snd_soc_read(codec, VIRTUAL_POWER_CONTROL) & 0x0001;
	r = (snd_soc_read(codec, VIRTUAL_POWER_CONTROL) & 0x0002) >> 1;
	
	switch (event) {
	case SND_SOC_DAPM_POST_PMD:

		snd_soc_write_mask(codec, ALC5623_SPK_OUT_VOL, 0x8080, 0x8080);

		if ((l == 0) && (r == 0))
			snd_soc_write_mask(codec, ALC5631_PWR_MANAG_ADD1, 0x0000, 0x1000);
			
		snd_soc_write_mask(codec, ALC5631_PWR_MANAG_ADD4, 0x0000, 0xC000);
		break;
	case SND_SOC_DAPM_POST_PMU:
		if ((l != 0) || (r != 0))
			snd_soc_write_mask(codec, ALC5631_PWR_MANAG_ADD1, 0x1000, 0x1000);
		snd_soc_write_mask(codec, ALC5631_PWR_MANAG_ADD4, 0xC000, 0xC000);
		snd_soc_write_mask(codec, ALC5623_SPK_OUT_VOL, 0x0000, 0x8080);
		break;
	default:
		return -EINVAL;	
	}
	
	return 0;
}


static void hp_depop2(struct snd_soc_codec *codec,unsigned int EnableHPOut)
{	
#if 0
	unsigned int SoftVol,HPZeroCross;

	SoftVol = snd_soc_read(codec, ALC5631_SOFT_VOL_CTRL);
	snd_soc_write(codec, ALC5631_SOFT_VOL_CTRL,0);
	HPZeroCross=snd_soc_read(codec, ALC5631_INT_ST_IRQ_CTRL_2);
	snd_soc_write(codec,ALC5631_INT_ST_IRQ_CTRL_2,HPZeroCross&0xf7ff);
	//disable Zero Cross of HP
	//enable HP out
	if(EnableHPOut)
	{		
		
		snd_soc_write_index_reg(codec,0x56,0x303e);
		
		snd_soc_write_mask(codec,
				   ALC5631_PWR_MANAG_ADD3,
				   PWR_CHARGE_PUMP|PWR_HP_L_AMP|PWR_HP_R_AMP,
				   PWR_CHARGE_PUMP|PWR_HP_L_AMP|PWR_HP_R_AMP);												 
		snd_soc_write(codec,ALC5631_DEPOP_FUN_CTRL_1,POW_ON_SOFT_GEN|EN_DEPOP2_FOR_HP);
		schedule_timeout_uninterruptible(msecs_to_jiffies(100));	
		snd_soc_write_mask(codec,ALC5631_PWR_MANAG_ADD3,PWR_HP_DEPOP_DIS|PWR_HP_AMP_DRIVING,PWR_HP_DEPOP_DIS|PWR_HP_AMP_DRIVING);
	}
	else	//disable HP out
	{
		snd_soc_write_index_reg(codec,0x56,0x303F);	
		snd_soc_write(codec,ALC5631_DEPOP_FUN_CTRL_1,POW_ON_SOFT_GEN|EN_MUTE_UNMUTE_DEPOP|PD_HPAMP_L_ST_UP|PD_HPAMP_R_ST_UP);
		schedule_timeout_uninterruptible(msecs_to_jiffies(75));
		snd_soc_write(codec,ALC5631_DEPOP_FUN_CTRL_1,POW_ON_SOFT_GEN|PD_HPAMP_L_ST_UP|PD_HPAMP_R_ST_UP);
		snd_soc_write_mask(codec,ALC5631_PWR_MANAG_ADD3,0,PWR_HP_DEPOP_DIS|PWR_HP_AMP_DRIVING);	
		snd_soc_write(codec,ALC5631_DEPOP_FUN_CTRL_1,POW_ON_SOFT_GEN|EN_DEPOP2_FOR_HP|PD_HPAMP_L_ST_UP|PD_HPAMP_R_ST_UP);
		schedule_timeout_uninterruptible(msecs_to_jiffies(80));	
		snd_soc_write(codec,ALC5631_DEPOP_FUN_CTRL_1,POW_ON_SOFT_GEN);
		snd_soc_write_mask(codec,ALC5631_PWR_MANAG_ADD3,0,PWR_CHARGE_PUMP|PWR_HP_L_AMP|PWR_HP_R_AMP);
	}
	
	snd_soc_write(codec,ALC5631_SOFT_VOL_CTRL,SoftVol);
	snd_soc_write(codec,ALC5631_INT_ST_IRQ_CTRL_2,HPZeroCross);	
#endif
}

static void HP_Mute_Unmute_Depop(struct snd_soc_codec *codec,unsigned int EnableHPOut)
{
#if 0
	unsigned int SoftVol,HPZeroCross;
	printk ("Enter hp_mute_unmute_depop\n");

	SoftVol = snd_soc_read(codec, ALC5631_SOFT_VOL_CTRL);
	snd_soc_write(codec,ALC5631_SOFT_VOL_CTRL,0);
	HPZeroCross=snd_soc_read(codec, ALC5631_INT_ST_IRQ_CTRL_2);
	snd_soc_write(codec,ALC5631_INT_ST_IRQ_CTRL_2,HPZeroCross&0xf7ff);	//disable Zero Cross of HP

	if(EnableHPOut)	//unmute HP out
	{
		schedule_timeout_uninterruptible(msecs_to_jiffies(10));
		snd_soc_write_index_reg(codec,0x56,0x302f);				
		snd_soc_write(codec,ALC5631_DEPOP_FUN_CTRL_1,
			      POW_ON_SOFT_GEN|EN_MUTE_UNMUTE_DEPOP|EN_HP_R_M_UN_MUTE_DEPOP|EN_HP_L_M_UN_MUTE_DEPOP);
		snd_soc_write_mask(codec,ALC5631_HP_OUT_VOL,0x0000,0x8080);
		schedule_timeout_uninterruptible(msecs_to_jiffies(160));	

	}
	else		//mute HP out
	{	
		snd_soc_write_index_reg(codec,0x56,0x302f);	
		snd_soc_write(codec,ALC5631_DEPOP_FUN_CTRL_1,
			      POW_ON_SOFT_GEN|EN_MUTE_UNMUTE_DEPOP|EN_HP_R_M_UN_MUTE_DEPOP|EN_HP_L_M_UN_MUTE_DEPOP);
		snd_soc_write_mask(codec,ALC5631_HP_OUT_VOL,0x8080,0x8080);			
		schedule_timeout_uninterruptible(msecs_to_jiffies(150));
	}
	
	snd_soc_write(codec,ALC5631_SOFT_VOL_CTRL,SoftVol);
	snd_soc_write(codec,ALC5631_INT_ST_IRQ_CTRL_2,HPZeroCross);
#endif
}

static int open_hp_end_widgets(struct snd_soc_codec *codec)
{
	HP_Mute_Unmute_Depop(codec,1);
	return 0;
}

static int close_hp_end_widgets(struct snd_soc_codec *codec)
{
	HP_Mute_Unmute_Depop(codec,0);
	return 0;
}

static int hp_event(struct snd_soc_dapm_widget *w, 
	struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = w->codec;
	unsigned int l, r;
	static unsigned int hp_out_enable=0;

	printk ("Enter hp_event\n");
	l = (snd_soc_read(codec, ALC5631_PWR_MANAG_ADD4) & (0x01 << 11)) >> 11;
	r = (snd_soc_read(codec, ALC5631_PWR_MANAG_ADD4) & (0x01 << 10)) >> 10;
	
	switch (event) {
	case SND_SOC_DAPM_PRE_PMD:
		if ((l && r) && (hp_out_enable))
		{
			close_hp_end_widgets(codec);
			hp_depop2(codec,0);	
			hp_out_enable=0;
		}
		break;
	case SND_SOC_DAPM_POST_PMU:
		if ((l && r)&&(!hp_out_enable))
		{
			hp_depop2(codec,1);
			open_hp_end_widgets(codec);
			hp_out_enable=1;
		}
		break;
	default:
		return -EINVAL;	
	}
	return 0;
}

/*
 * DAPM Controls
 */
#if 0
There are five digital/analog mixers in ALC5631Q.
•
Output mixer - OUTMIXL/R
The stereo analog mixer can do mixing for DAC output and analog input. The mixer output is mainly
for headphone output. Each input path has it’s mute function to the mixer block in Reg-1A and
Reg-1C. pow_outmix and pow_outmixr can be used to power on/off OUTMIXL/R
•
Speaker mixer – SPKMIXL/R
The stereo analog mixer can do mixing for OUTMIX output and analog input. The mixer output is for
speaker output. Each input path has it’s mute function to the mixer block in Reg-28. pow_spkmixl and
pow_spkmixr can be used to power on/off SPKMIXL/R.
•
AUX_Out mixer – AXO1/2MIX
The stereo analog mixer can do mixing for analog input and DAC output. The mixer output is for
line-out output for drive external amplifier. Each input path has individual mute function to the mixer
block in Reg-1E. pow_axo1 and pow_axo2 can be used to power on/off AXOMIX.
•
Record mixer – RECMIXL/R
The stereo analog mixer can do mixing for analog input and OUTMIX output. The mixer output is for
ADC input. Each input path has it’s mute function to the mixer block in Reg-14. pow_recmixl and
pow_recmixr can be used to power on/off RECMIXL/R
•
DMIC mixer – DMICMIX
The stereo digital mixer can do mixing for digital microphone input and ADC output. The mixer
output is digital data and send to I2S output. en_dmic can be used to power on/off DMICMIX.
 Each mixer has it’s power down control by register. And can power down single channel of stereo
mixer independent. It can easy to control the power management to achieve enhance power savin

#endif

static const struct snd_kcontrol_new alc5631_speaker_left_mixer_controls[] = {
SOC_DAPM_SINGLE("RECMIXL Playback Switch", ALC5631_SPK_MIXER_CTRL, 15, 1, 1),
SOC_DAPM_SINGLE("MIC1_P Playback Switch", ALC5631_SPK_MIXER_CTRL, 14, 1, 1),	
SOC_DAPM_SINGLE("DACL Playback Switch", ALC5631_SPK_MIXER_CTRL, 13, 1, 1),
SOC_DAPM_SINGLE("OUTMIXL Playback Switch", ALC5631_SPK_MIXER_CTRL, 12, 1, 1)
};

static const struct snd_kcontrol_new alc5631_speaker_right_mixer_controls[] = {
SOC_DAPM_SINGLE("OUTMIXR Playback Switch", ALC5631_SPK_MIXER_CTRL, 4, 1, 1),
SOC_DAPM_SINGLE("DACR Playback Switch", ALC5631_SPK_MIXER_CTRL, 5, 1, 1),
SOC_DAPM_SINGLE("MIC2_P Playback Switch", ALC5631_SPK_MIXER_CTRL, 6, 1, 1),
SOC_DAPM_SINGLE("RECMIXR Playback Switch", ALC5631_SPK_MIXER_CTRL, 7, 1, 1),
};

static const struct snd_kcontrol_new alc5631_output_left_mixer_controls[] = {
SOC_DAPM_SINGLE("RECMIXL Playback Switch", ALC5631_OUTMIXER_L_CTRL, 15, 1, 1),
SOC_DAPM_SINGLE("RECMIXR Playback Switch", ALC5631_OUTMIXER_L_CTRL, 14, 1, 1),
SOC_DAPM_SINGLE("DACL Playback Switch", ALC5631_OUTMIXER_L_CTRL, 13, 1, 1),
SOC_DAPM_SINGLE("MIC1L Playback Switch", ALC5631_OUTMIXER_L_CTRL, 12, 1, 1),
SOC_DAPM_SINGLE("MIC2L Playback Switch", ALC5631_OUTMIXER_L_CTRL, 11, 1, 1),
SOC_DAPM_SINGLE("MONOIN_RXP Playback Switch", ALC5631_OUTMIXER_L_CTRL, 10, 1, 1),
SOC_DAPM_SINGLE("AXIL Playback Switch", ALC5631_OUTMIXER_L_CTRL, 9, 1, 1),
SOC_DAPM_SINGLE("AXIR Playback Switch", ALC5631_OUTMIXER_L_CTRL, 8, 1, 1),
};

static const struct snd_kcontrol_new alc5631_output_right_mixer_controls[] = {
SOC_DAPM_SINGLE("RECMIXL Playback Switch", ALC5631_OUTMIXER_R_CTRL, 15, 1, 1),
SOC_DAPM_SINGLE("RECMIXR Playback Switch", ALC5631_OUTMIXER_R_CTRL, 14, 1, 1),
SOC_DAPM_SINGLE("DACR Playback Switch", ALC5631_OUTMIXER_R_CTRL, 13, 1, 1),
SOC_DAPM_SINGLE("MIC1R Playback Switch", ALC5631_OUTMIXER_R_CTRL, 12, 1, 1),
SOC_DAPM_SINGLE("MIC2R Playback Switch", ALC5631_OUTMIXER_R_CTRL, 11, 1, 1),
SOC_DAPM_SINGLE("MONOIN_RXN Playback Switch", ALC5631_OUTMIXER_R_CTRL, 10, 1, 1),
SOC_DAPM_SINGLE("AXIL Playback Switch", ALC5631_OUTMIXER_R_CTRL, 9, 1, 1),
SOC_DAPM_SINGLE("AXIR Playback Switch", ALC5631_OUTMIXER_R_CTRL, 8, 1, 1),
};


static const struct snd_kcontrol_new alc5631_recmixl_mixer_controls[] = {
SOC_DAPM_SINGLE("OUTMIXL Capture Switch", ALC5631_ADC_REC_MIXER, 15, 1, 1),
SOC_DAPM_SINGLE("MIC1_BST1 Capture Switch", ALC5631_ADC_REC_MIXER, 14, 1, 1),
SOC_DAPM_SINGLE("AXILVOL Capture Switch", ALC5631_ADC_REC_MIXER, 13, 1, 1),
SOC_DAPM_SINGLE("MONOIN_RX Capture Switch", ALC5631_ADC_REC_MIXER, 12, 1, 1),
};

static const struct snd_kcontrol_new alc5631_recmixr_mixer_controls[] = {
SOC_DAPM_SINGLE("MONOIN_RX Capture Switch", ALC5631_ADC_REC_MIXER, 4, 1, 1),
SOC_DAPM_SINGLE("AXIRVOL Capture Switch", ALC5631_ADC_REC_MIXER, 5, 1, 1),
SOC_DAPM_SINGLE("MIC2_BST2 Capture Switch", ALC5631_ADC_REC_MIXER, 6, 1, 1),
SOC_DAPM_SINGLE("OUTMIXR Capture Switch", ALC5631_ADC_REC_MIXER, 7, 1, 1),
};

static const struct snd_kcontrol_new alc5631_AXO1MIX_mixer_controls[] = {
SOC_DAPM_SINGLE("MIC1_BST1 Playback Switch", ALC5631_AXO1MIXER_CTRL, 15 , 1, 1),
SOC_DAPM_SINGLE("MIC2_BST2 Playback Switch", ALC5631_AXO1MIXER_CTRL, 11, 1, 1), 	
SOC_DAPM_SINGLE("OUTVOLL Playback Switch", ALC5631_AXO1MIXER_CTRL, 7 ,1 ,1),
SOC_DAPM_SINGLE("OUTVOLR Playback Switch", ALC5631_AXO1MIXER_CTRL, 6, 1, 1),
};


static const struct snd_kcontrol_new alc5631_AXO2MIX_mixer_controls[] = {
SOC_DAPM_SINGLE("MIC1_BST1 Playback Switch", ALC5631_AXO2MIXER_CTRL, 15, 1, 1),
SOC_DAPM_SINGLE("MIC2_BST2 Playback Switch", ALC5631_AXO2MIXER_CTRL, 11, 1, 1),	 
SOC_DAPM_SINGLE("OUTVOLL Playback Switch", ALC5631_AXO2MIXER_CTRL, 7, 1, 1),
SOC_DAPM_SINGLE("OUTVOLR Playback Switch", ALC5631_AXO2MIXER_CTRL, 6, 1 ,1),		
};


static const struct snd_kcontrol_new alc5631_spolmix_mixer_controls[] = {
SOC_DAPM_SINGLE("SPKVOLL Playback Switch", ALC5631_SPK_MONO_OUT_CTRL, 15, 1, 1),
SOC_DAPM_SINGLE("SPKVOLR Playback Switch", ALC5631_SPK_MONO_OUT_CTRL, 14, 1, 1),	
};


static const struct snd_kcontrol_new alc5631_spormix_mixer_controls[] = {
SOC_DAPM_SINGLE("SPKVOLL Playback Switch", ALC5631_SPK_MONO_OUT_CTRL, 13, 1, 1),
SOC_DAPM_SINGLE("SPKVOLR Playback Switch", ALC5631_SPK_MONO_OUT_CTRL, 12, 1, 1),
};


static const struct snd_kcontrol_new alc5631_monomix_mixer_controls[] = {
SOC_DAPM_SINGLE("OUTVOLL Playback Switch", ALC5631_SPK_MONO_OUT_CTRL, 11, 1, 1),
SOC_DAPM_SINGLE("OUTVOLR Playback Switch", ALC5631_SPK_MONO_OUT_CTRL, 10, 1, 1),
};

static const char *alc5631_spol_source_sel[] = {"SPOLMIX", "MONOIN_RX", "VDAC", "DACL"};
static const char *alc5631_spor_source_sel[] = {"SPORMIX", "MONOIN_RX", "VDAC", "DACR"};
static const char *alc5631_mono_source_sel[] = {"MONOMIX", "MONOIN_RX", "VDAC"};
static const char *alc5631_input_mode_source_sel[] = {"Single-end", "Differential"}; 
static const char *alc5631_mic_boost[] = {"Bypass", "+20db", "+24db", "+30db",	
			"+35db", "+40db", "+44db", "+50db", "+52db"};

static const struct soc_enum alc5631_enum[] = {
SOC_ENUM_SINGLE(ALC5631_SPK_MONO_HP_OUT_CTRL, 14, 4, alc5631_spol_source_sel), 	 /*0*/
SOC_ENUM_SINGLE(ALC5631_SPK_MONO_HP_OUT_CTRL, 10, 4, alc5631_spor_source_sel),  	/*1*/
SOC_ENUM_SINGLE(ALC5631_SPK_MONO_HP_OUT_CTRL, 6, 3, alc5631_mono_source_sel),	/*2*/
SOC_ENUM_SINGLE(ALC5631_MIC_INPUT_CONTROL, 15, 2,  alc5631_input_mode_source_sel),	/*3*/
SOC_ENUM_SINGLE(ALC5631_MIC_INPUT_CONTROL, 7, 2,  alc5631_input_mode_source_sel),	/*4*/
SOC_ENUM_SINGLE(ALC5631_MONO_INPUT_VOL, 15, 2, alc5631_input_mode_source_sel),	/*5*/
SOC_ENUM_SINGLE(ALC5623_MIC_CTRL, 12, 9, alc5631_mic_boost),			/*6*/
SOC_ENUM_SINGLE(ALC5623_MIC_CTRL, 8, 9, alc5631_mic_boost),			/*7*/
};

static const struct snd_kcontrol_new alc5631_spol_mux_control = 
SOC_DAPM_ENUM("Route", alc5631_enum[0]);
static const struct snd_kcontrol_new alc5631_spor_mux_control = 
SOC_DAPM_ENUM("Route", alc5631_enum[1]);

static const struct snd_soc_dapm_widget alc5631_extra_dapm_widgets[] = {
        SND_SOC_DAPM_HP("Headphone Jack", hp_event),
	SND_SOC_DAPM_MIC("Microphone Jack", NULL),
};

static const struct snd_kcontrol_new alc5631_mono_mux_control = 
SOC_DAPM_ENUM("Route", alc5631_enum[2]);

static const struct snd_soc_dapm_widget alc5631_dapm_widgets[] = {

SND_SOC_DAPM_INPUT("MIC1"),
SND_SOC_DAPM_INPUT("MIC2"),
SND_SOC_DAPM_INPUT("AXIL"),
SND_SOC_DAPM_INPUT("AXIR"),
SND_SOC_DAPM_INPUT("MONOIN_RXN"),
SND_SOC_DAPM_INPUT("MONOIN_RXP"),

SND_SOC_DAPM_PGA("Mic1 Boost", ALC5631_PWR_MANAG_ADD2, 5, 0, NULL, 0),  
SND_SOC_DAPM_PGA("Mic2 Boost", ALC5631_PWR_MANAG_ADD2, 4, 0, NULL, 0), 
SND_SOC_DAPM_PGA("MONOIN_RXP Boost", ALC5631_PWR_MANAG_ADD4, 7, 0, NULL, 0), 
SND_SOC_DAPM_PGA("MONOIN_RXN Boost", ALC5631_PWR_MANAG_ADD4, 6, 0, NULL, 0), 
SND_SOC_DAPM_PGA("AXIL Boost", ALC5631_PWR_MANAG_ADD4, 9, 0, NULL, 0), 
SND_SOC_DAPM_PGA("AXIR Boost", ALC5631_PWR_MANAG_ADD4, 8, 0, NULL, 0),
SND_SOC_DAPM_MIXER("MONO_IN", SND_SOC_NOPM, 0, 0, NULL, 0),

SND_SOC_DAPM_MIXER("RECMIXL Mixer", ALC5631_PWR_MANAG_ADD2, 11, 0, 
	&alc5631_recmixl_mixer_controls[0], ARRAY_SIZE(alc5631_recmixl_mixer_controls)),
SND_SOC_DAPM_MIXER("RECMIXR Mixer", ALC5631_PWR_MANAG_ADD2, 10, 0, 
	&alc5631_recmixr_mixer_controls[0], ARRAY_SIZE(alc5631_recmixr_mixer_controls)),

SND_SOC_DAPM_MIXER("ADC Mixer", SND_SOC_NOPM, 0, 0, NULL, 0),

SND_SOC_DAPM_ADC("Left ADC", "Left ADC HIFI Capture", ALC5631_PWR_MANAG_ADD1, 11, 0),
SND_SOC_DAPM_ADC("Right ADC", "Right ADC HIFI Capture", ALC5631_PWR_MANAG_ADD1, 10, 0),
SND_SOC_DAPM_DAC("Left DAC", "Left DAC HIFI Playback", ALC5631_PWR_MANAG_ADD1, 9, 0),
SND_SOC_DAPM_DAC("Right DAC", "Right DAC HIFI Playback", ALC5631_PWR_MANAG_ADD1, 8, 0),
SND_SOC_DAPM_DAC("Voice DAC", "Voice DAC Mono Playback", SND_SOC_NOPM, 0, 0),
SND_SOC_DAPM_PGA("Voice DAC Boost", SND_SOC_NOPM, 0, 0, NULL, 0),

SND_SOC_DAPM_MIXER("SPKMIXL Mixer", ALC5631_PWR_MANAG_ADD2, 13, 0, 
	&alc5631_speaker_left_mixer_controls[0], ARRAY_SIZE(alc5631_speaker_left_mixer_controls)),
SND_SOC_DAPM_MIXER("OUTMIXL Mixer", ALC5631_PWR_MANAG_ADD2, 15, 0, 
	&alc5631_output_left_mixer_controls[0], ARRAY_SIZE(alc5631_output_left_mixer_controls)),
SND_SOC_DAPM_MIXER("OUTMIXR Mixer", ALC5631_PWR_MANAG_ADD2, 14, 0, 
		   &alc5631_output_right_mixer_controls[0], ARRAY_SIZE(alc5631_output_right_mixer_controls)),
SND_SOC_DAPM_MIXER("SPKMIXR Mixer", ALC5631_PWR_MANAG_ADD2, 12, 0, 
	&alc5631_speaker_right_mixer_controls[0], ARRAY_SIZE(alc5631_speaker_right_mixer_controls)),

SND_SOC_DAPM_PGA("Left SPK Vol", ALC5631_PWR_MANAG_ADD4, 15, 0, NULL, 0),
SND_SOC_DAPM_PGA("Right SPK Vol", ALC5631_PWR_MANAG_ADD4, 14, 0, NULL, 0),

SND_SOC_DAPM_PGA_E("Left HP Vol", ALC5631_PWR_MANAG_ADD4, 11, 0, NULL, 0,
		hp_event, SND_SOC_DAPM_PRE_PMD | SND_SOC_DAPM_POST_PMU),
SND_SOC_DAPM_PGA_E("Right HP Vol", ALC5631_PWR_MANAG_ADD4, 10, 0, NULL, 0,
		hp_event, SND_SOC_DAPM_PRE_PMD | SND_SOC_DAPM_POST_PMU),

SND_SOC_DAPM_PGA("Left Out Vol", ALC5631_PWR_MANAG_ADD4, 13, 0, NULL, 0),
SND_SOC_DAPM_PGA("Right Out Vol", ALC5631_PWR_MANAG_ADD4, 12, 0, NULL, 0),

SND_SOC_DAPM_MIXER("AXO1MIX Mixer", ALC5631_PWR_MANAG_ADD3, 11, 0, 
	&alc5631_AXO1MIX_mixer_controls[0], ARRAY_SIZE(alc5631_AXO1MIX_mixer_controls)),
SND_SOC_DAPM_MIXER("SPOLMIX Mixer", SND_SOC_NOPM, 0, 0, 
	&alc5631_spolmix_mixer_controls[0], ARRAY_SIZE(alc5631_spolmix_mixer_controls)),
SND_SOC_DAPM_MIXER("MONOMIX Mixer", ALC5631_PWR_MANAG_ADD3, 9, 0, 
	&alc5631_monomix_mixer_controls[0], ARRAY_SIZE(alc5631_monomix_mixer_controls)),
SND_SOC_DAPM_MIXER("SPORMIX Mixer", SND_SOC_NOPM, 0, 0, 
	&alc5631_spormix_mixer_controls[0], ARRAY_SIZE(alc5631_spormix_mixer_controls)),
SND_SOC_DAPM_MIXER("AXO2MIX Mixer", ALC5631_PWR_MANAG_ADD3, 10, 0, 
	&alc5631_AXO2MIX_mixer_controls[0], ARRAY_SIZE(alc5631_AXO2MIX_mixer_controls)), 


SND_SOC_DAPM_MUX("SPOL Mux", SND_SOC_NOPM, 0, 0, &alc5631_spol_mux_control),
SND_SOC_DAPM_MUX("SPOR Mux", SND_SOC_NOPM, 0, 0, &alc5631_spor_mux_control),
SND_SOC_DAPM_MUX("Mono Mux", SND_SOC_NOPM, 0, 0, &alc5631_mono_mux_control),

SND_SOC_DAPM_PGA("Mono Amp", ALC5631_PWR_MANAG_ADD3, 7, 0, NULL, 0),
SND_SOC_DAPM_PGA_E("SPKL Amp", VIRTUAL_POWER_CONTROL, 0, 0, NULL, 0,
		spk_event, SND_SOC_DAPM_POST_PMD | SND_SOC_DAPM_POST_PMU),
SND_SOC_DAPM_PGA_E("SPKR Amp", VIRTUAL_POWER_CONTROL, 1, 0, NULL, 0,
		spk_event, SND_SOC_DAPM_POST_PMD | SND_SOC_DAPM_POST_PMU),


SND_SOC_DAPM_OUTPUT("LOUT"),
SND_SOC_DAPM_OUTPUT("ROUT"),
SND_SOC_DAPM_OUTPUT("SPOL"),
SND_SOC_DAPM_OUTPUT("SPOR"),
SND_SOC_DAPM_OUTPUT("HPOL"),
SND_SOC_DAPM_OUTPUT("HPOR"),
SND_SOC_DAPM_OUTPUT("MONO"),
};
static const struct snd_soc_dapm_route audio_map[] = {

	{"Mic1 Boost", NULL, "MIC1"},
	{"Mic2 Boost", NULL, "MIC2"},
	{"MONOIN_RXP Boost", NULL, "MONOIN_RXP"},
	{"MONOIN_RXN Boost", NULL, "MONOIN_RXN"},
	{"AXIL Boost", NULL, "AXIL"},
	{"AXIR Boost", NULL, "AXIR"},
#if 0
	{"MONO_IN", NULL, "MONOIN_RXP Boost"},
	{"MONO_IN", NULL, "MONOIN_RXN Boost"},
#endif

	{"RECMIXL Mixer", "OUTMIXL Capture Switch", "OUTMIXL Mixer"},
	{"RECMIXL Mixer", "MIC1_BST1 Capture Switch", "Mic1 Boost"},
	{"RECMIXL Mixer", "AXILVOL Capture Switch", "AXIL Boost"},
	{"RECMIXL Mixer", "MONOIN_RX Capture Switch", "MONO_IN"},

	{"RECMIXR Mixer", "OUTMIXR Capture Switch", "OUTMIXR Mixer"},
	{"RECMIXR Mixer", "MIC2_BST2 Capture Switch", "Mic2 Boost"},
	{"RECMIXR Mixer", "AXIRVOL Capture Switch", "AXIR Boost"},
	{"RECMIXR Mixer", "MONOIN_RX Capture Switch", "MONO_IN"},

	{"ADC Mixer", NULL, "RECMIXL Mixer"},
	{"ADC Mixer", NULL, "RECMIXR Mixer"},
	{"Left ADC", NULL, "ADC Mixer"},
	{"Right ADC", NULL,"ADC Mixer"},	

	{"Voice DAC Boost", NULL, "Voice DAC"},

	{"SPKMIXL Mixer", "RECMIXL Playback Switch", "RECMIXL Mixer"},
	{"SPKMIXL Mixer", "MIC1_P Playback Switch", "MIC1"},
	{"SPKMIXL Mixer", "DACL Playback Switch", "Left DAC"},
	{"SPKMIXL Mixer", "OUTMIXL Playback Switch", "OUTMIXL Mixer"},

	{"SPKMIXR Mixer", "OUTMIXR Playback Switch", "OUTMIXR Mixer"},
	{"SPKMIXR Mixer", "DACR Playback Switch", "Right DAC"},
	{"SPKMIXR Mixer", "MIC2_P Playback Switch", "MIC2"},
	{"SPKMIXR Mixer", "RECMIXR Playback Switch", "RECMIXR Mixer"},


	{"OUTMIXL Mixer", "RECMIXL Playback Switch", "RECMIXL Mixer"},
	{"OUTMIXL Mixer", "RECMIXR Playback Switch", "RECMIXR Mixer"},
	{"OUTMIXL Mixer", "DACL Playback Switch", "Left DAC"},
//	{"OUTMIXL Mixer", "MIC1_BST1 Playback Switch", "Mic1 Boost"},
//	{"OUTMIXL Mixer", "MIC2_BST2 Playback Switch", "Mic2 Boost"},
	{"OUTMIXL Mixer", "MONOIN_RXP Playback Switch", "MONOIN_RXP Boost"},
//	{"OUTMIXL Mixer", "AXILVOL Playback Switch", "AXIL Boost"},
//	{"OUTMIXL Mixer", "AXIRVOL Playback Switch", "AXIR Boost"},
//	{"OUTMIXL Mixer", "VDAC Playback Switch", "Voice DAC Boost"},

	{"OUTMIXR Mixer", "RECMIXL Playback Switch", "RECMIXL Mixer"},
	{"OUTMIXR Mixer", "RECMIXR Playback Switch", "RECMIXR Mixer"},
	{"OUTMIXR Mixer", "DACR Playback Switch", "Right DAC"},
//	{"OUTMIXR Mixer", "MIC1_BST1 Playback Switch", "Mic1 Boost"},
//	{"OUTMIXR Mixer", "MIC2_BST2 Playback Switch", "Mic2 Boost"},
	{"OUTMIXR Mixer", "MONOIN_RXN Playback Switch", "MONOIN_RXN Boost"},
//	{"OUTMIXR Mixer", "AXILVOL Playback Switch", "AXIL Boost"},
//	{"OUTMIXR Mixer", "AXIRVOL Playback Switch", "AXIR Boost"},
//	{"OUTMIXR Mixer", "VDAC Playback Switch", "Voice DAC Boost"},

	{"Left SPK Vol",  NULL, "SPKMIXL Mixer"},
	{"Right SPK Vol",  NULL, "SPKMIXR Mixer"},
	{"Left HP Vol",  NULL, "OUTMIXL Mixer"},
	{"Left Out Vol",  NULL, "OUTMIXL Mixer"},
	{"Right Out Vol",  NULL, "OUTMIXR Mixer"},
	{"Right HP Vol",  NULL, "OUTMIXR Mixer"},

	{"Headphone Jack", NULL, "HPOR"},
	{"Headphone Jack", NULL, "HPOL"},

//	{"AXO1MIX Mixer", "MIC1_BST1 Playback Switch", "Mic1 Boost"},
//	{"AXO1MIX Mixer", "OUTVOLL Playback Switch", "Left Out Vol"},
//	{"AXO1MIX Mixer", "OUTVOLR Playback Switch", "Right Out Vol"},
//	{"AXO1MIX Mixer", "MIC2_BST2 Playback Switch", "Mic2 Boost"},


//	{"AXO2MIX Mixer", "MIC1_BST1 Playback Switch", "Mic1 Boost"},
//	{"AXO2MIX Mixer", "OUTVOLL Playback Switch", "Left Out Vol"},
//	{"AXO2MIX Mixer", "OUTVOLR Playback Switch", "Right Out Vol"},
//	{"AXO2MIX Mixer", "MIC2_BST2 Playback Switch", "Mic2 Boost"},

	{"SPOLMIX Mixer", "SPKVOLL Playback Switch", "Left SPK Vol"},
	{"SPOLMIX Mixer", "SPKVOLR Playback Switch", "Right SPK Vol"},

	{"SPORMIX Mixer", "SPKVOLL Playback Switch", "Left SPK Vol"},
	{"SPORMIX Mixer", "SPKVOLR Playback Switch", "Right SPK Vol"},

	{"MONOMIX Mixer", "OUTVOLL Playback Switch", "Left Out Vol"},
	{"MONOMIX Mixer", "OUTVOLR Playback Switch", "Right Out Vol"},

	{"SPOL Mux", "SPOLMIX", "SPOLMIX Mixer"},
	{"SPOL Mux", "MONOIN_RX", "MONO_IN"},
	{"SPOL Mux", "VDAC", "Voice DAC Boost"},
	{"SPOL Mux", "DACL", "Left DAC"},

	{"SPOR Mux", "SPORMIX", "SPORMIX Mixer"},
	{"SPOR Mux", "MONOIN_RX", "MONO_IN"},
	{"SPOR Mux", "VDAC", "Voice DAC Boost"},
	{"SPOR Mux", "DACR", "Right DAC"},
	
	{"Mono Mux", "MONOMIX", "MONOMIX Mixer"},
	{"Mono Mux", "MONOIN_RX", "MONO_IN"},
	{"Mono Mux", "VDAC", "Voice DAC Boost"},

	{"SPKL Amp", NULL, "SPOL Mux"},
	{"SPKR Amp", NULL, "SPOR Mux"},
	{"Mono Amp", NULL, "Mono Mux"},
	
	{"LOUT", NULL, "AXO1MIX Mixer"},
	{"ROUT", NULL, "AXO2MIX Mixer"},
	{"SPOL", NULL, "SPKL Amp"},
	{"SPOR", NULL, "SPKR Amp"},
	{"HPOL", NULL, "Left HP Vol"},
	{"HPOR", NULL, "Right HP Vol"},
	{"MONO", NULL, "Mono Amp"}

};

static inline int alc5631_reset(struct snd_soc_codec *codec)
{
	return snd_soc_write(codec, ALC5631_RESET, 0);
}

static int alc5631_probe(struct snd_soc_codec *codec)
{
	int ret;
	struct snd_soc_dapm_context *dapm = &codec->dapm;

	ret = snd_soc_codec_set_cache_io(codec, 8, 16, SND_SOC_I2C);
	if (ret < 0) {
		dev_err(codec->dev, "Failed to set cache I/O: %d\n", ret);
		return ret;
	}

	alc5631_reset(codec);

	/* Eventually replace all register numbers with defines */
	snd_soc_write(codec, 0x3c, 0xa000); 
	mdelay(80); 
	snd_soc_write(codec, 0x3c, 0xe000); 

	//	snd_soc_set(codec, 0x02, 0xc0c0);
	snd_soc_set(codec, 0x02, 0xcfcf);
	snd_soc_set(codec, 0x04, 0xc0c0);

	//	snd_soc_set(codec, 0x06, 0xfcfc);
	snd_soc_set(codec, 0x06, 0xa080);
	snd_soc_write(codec, 0x12, 0x8080); //808f
	snd_soc_write(codec, 0x14, 0xb0b0);

	snd_soc_write(codec, 0x22, 0x5500);
	snd_soc_write(codec, 0x1a, 0xdfc0);
	snd_soc_write(codec, 0x1c, 0xdfc0);

	snd_soc_write(codec, 0x28, 0xd8d8); 
	snd_soc_write(codec, 0x2a, 0x6c00);

	snd_soc_write(codec, 0x40, 0x3e00);
	//	snd_soc_write(codec, 0x68, 0xa553); /* Enable for pseudo stereo * /
	snd_soc_write(codec, 0x2c, 0x0000);
	snd_soc_write(codec, 0x4a, 0x0f18);
	//	snd_soc_write(codec, 0x5a, 0x4000); /* Not sure if this setting to GPIO is needed * /

	snd_soc_write(codec, 0x0e, 0x0000);
//	snd_soc_write(codec, 0x0e, 0x8080);

	snd_soc_write(codec, 0x34, 0x8001);
	snd_soc_write(codec, 0x42, 0x0000); // don't use pll
	snd_soc_set(codec, 0x38, 0x1000);

	snd_soc_write(codec, 0x3a, 0x90e0);
	snd_soc_write(codec, 0x3b, 0x0030); /* for Measure */

	snd_soc_add_controls(codec, alc5623_snd_controls,
			ARRAY_SIZE(alc5623_snd_controls));

	snd_soc_dapm_new_controls(dapm, alc5631_dapm_widgets,
				  ARRAY_SIZE(alc5631_dapm_widgets));
	snd_soc_dapm_new_controls(dapm, alc5631_extra_dapm_widgets,
				  ARRAY_SIZE(alc5631_extra_dapm_widgets));
	snd_soc_dapm_add_routes(dapm, audio_map, ARRAY_SIZE(audio_map));
	//	snd_soc_dapm_enable_pin(dapm, "Headphone Jack");
	//	snd_soc_dapm_enable_pin(dapm, "Microphone Jack");

	return ret;
}

static int alc5631_remove(struct snd_soc_codec *codec)
{
  return 0;
}
/* Debug code for Realtek has been added temporarily */
void rt5631_reg_dump(struct snd_soc_codec *codec)
{
	int i, val;
	printk (KERN_DEBUG "RT5631 Register Dump:\n");
	for(i = 0; i < 0x7e; i++) {
		val = snd_soc_read(codec, i);
		if (val)
			printk (KERN_DEBUG "\t0x%02x : 0x%04x\n", i, val);
	}
}

static int alc5631_set_bias_level(struct snd_soc_codec *codec,
				  enum snd_soc_bias_level level)
{
	switch (level) {
	case SND_SOC_BIAS_ON:
		rt5631_reg_dump(codec);
		break;
	case SND_SOC_BIAS_PREPARE:
	case SND_SOC_BIAS_STANDBY:
	case SND_SOC_BIAS_OFF:
		break;
	default:
		break;
	}
	codec->dapm.bias_level = level;

	return 0;
}


static struct snd_soc_codec_driver soc_codec_device_alc5631 = {
	.probe		= alc5631_probe,
	.remove		= alc5631_remove,
	.set_bias_level	= alc5631_set_bias_level,
	.reg_word_size	= 2,
};

static int alc5631_pcm_hw_params(struct snd_pcm_substream *substream,
                struct snd_pcm_hw_params *params, struct snd_soc_dai *dai)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_codec *codec = rtd->codec;
	u16 iface;
	int is_play = substream->stream == SNDRV_PCM_STREAM_PLAYBACK;

	/* set iface & srate */

	iface = snd_soc_read(codec, ALC5623_DAI_CONTROL);
	iface &= ~ALC5631_DAI_I2S_DL_MASK;

	/* bit size */
	switch (params_format(params)) {

	case SNDRV_PCM_FORMAT_S16_LE:
		iface |= ALC5631_DAI_I2S_DL_16;
		break;
	case SNDRV_PCM_FORMAT_S20_3LE:
		iface |= ALC5631_DAI_I2S_DL_20;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		iface |= ALC5631_DAI_I2S_DL_24;
		break;
	case SNDRV_PCM_FORMAT_S8:
		iface |= ALC5631_DAI_I2S_DL_8;
		break;
	default:
		return -EINVAL;
	}

	snd_soc_write(codec, ALC5623_DAI_CONTROL, iface);
	if (is_play) {
		snd_soc_write(codec, 0x3c, 0xe000);
		snd_soc_write(codec, 0x3a, 0x90e0);

		snd_soc_write(codec, 0x3e, 0xcc00);
		snd_soc_write(codec, 0x3a, 0x93e0);
		snd_soc_set(codec, 0x3b, 0xf000);

		snd_soc_clr(codec, 0x02, 0x8080);
		//snd_soc_write(codec, 0x02, 0x4040);
		snd_soc_clr(codec, 0x04, 0x8080);

		snd_soc_write(codec, 0x5c, 0x07e0);
		snd_soc_set(codec, 0x4a, 0x0f10);
	}
	else {
		snd_soc_write(codec, 0x3a, 0x8080);
		snd_soc_write(codec, 0x3b, 0x000e);

		snd_soc_set(codec, 0x4a, 0xcf10);
		snd_soc_set(codec, 0x3c, 0x2000);

		snd_soc_write(codec, 0x3b, 0x0c0e);
		snd_soc_set(codec, 0x3b, 0x0030);
		snd_soc_set(codec, 0x3a, 0x0300);
	}

	return 0;
}

static int alc5631_mute(struct snd_soc_dai *dai, int mute)
{
	struct snd_soc_codec *codec = dai->codec;
	if (mute) {
		snd_soc_set(codec, ALC5631_STEREO_ADC_CONTROL1,
			    ALC5631_MISC_M_DAC_L_INPUT | ALC5631_MISC_M_DAC_R_INPUT);
	}
	else 
		snd_soc_clr(codec, ALC5631_STEREO_ADC_CONTROL1,
			      ALC5631_MISC_M_DAC_L_INPUT | ALC5631_MISC_M_DAC_R_INPUT);

	return 0;
}

static int alc5631_set_dai_fmt(struct snd_soc_dai *codec_dai,
                unsigned int fmt)
{	
	struct snd_soc_codec *codec = codec_dai->codec;
	u16 iface = 0;

	/* set master/slave audio interface */
	switch (fmt & SND_SOC_DAIFMT_MASTER_MASK) {
	case SND_SOC_DAIFMT_CBM_CFM:
		iface = ALC5623_DAI_SDP_MASTER_MODE;
		break;
	case SND_SOC_DAIFMT_CBS_CFS:
		iface = ALC5623_DAI_SDP_SLAVE_MODE;
		break;
	default:
		return -EINVAL;
	}

	/* interface format */
	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		iface |= ALC5631_DAI_I2S_DF_I2S;
		break;
	case SND_SOC_DAIFMT_LEFT_J:
		iface |= ALC5631_DAI_I2S_DF_LEFT;
		break;
	case SND_SOC_DAIFMT_DSP_A:
		iface |= ALC5631_DAI_I2S_DF_PCM_A;
		break;
	case SND_SOC_DAIFMT_DSP_B:
		iface |= ALC5631_DAI_I2S_DF_PCM_B;
		break;
	default:
		return -EINVAL;
	}

	/* clock inversion */
	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		break;
	case SND_SOC_DAIFMT_IB_IF:
		iface |= ALC5623_DAI_MAIN_I2S_BCLK_POL_CTRL;
		break;
	case SND_SOC_DAIFMT_IB_NF:
		iface |= ALC5623_DAI_MAIN_I2S_BCLK_POL_CTRL;
		break;
	case SND_SOC_DAIFMT_NB_IF:
		break;
	default:
		return -EINVAL;
	}
	return snd_soc_write(codec, ALC5623_DAI_CONTROL, iface);
}

static int alc5631_set_dai_sysclk(struct snd_soc_dai *codec_dai,
                int clk_id, unsigned int freq, int dir)
{
  return 0;
}


static void alc5631_dai_shutdown(struct snd_pcm_substream *substream,
			       struct snd_soc_dai *dai)
{
	int is_play = substream->stream == SNDRV_PCM_STREAM_PLAYBACK;
	struct snd_soc_codec *codec = dai->codec;

	if (is_play) {
		snd_soc_set(codec, 0x02, 0xc0c0);
		snd_soc_set(codec, 0x04, 0xc0c0);
		snd_soc_set(codec, 0x4a, 0x0710);
#if 0
		snd_soc_write(codec, 0x5c, 0x0000);

		snd_soc_write(codec, 0x6a, 0x0056);
		snd_soc_write(codec, 0x6c, 0x302f);
		snd_soc_write(codec, 0x54, 0xc003);
		snd_soc_write(codec, 0x5c, 0x07e0);
		snd_soc_set(codec, 0x4a, 0x0800);

		snd_soc_write(codec, 0x5c, 0x0000);
		snd_soc_clr(codec, 0x4a, 0x0800);
		snd_soc_write(codec, 0x6a, 0x0056);
		snd_soc_write(codec, 0x6c, 0x303f);
		snd_soc_write(codec, 0x54, 0xc030);
		mdelay(75);
		snd_soc_write(codec, 0x54, 0x8000);

		snd_soc_write(codec, 0x5c, 0x07e0);


		snd_soc_write(codec, 0x3b, 0x0002);
		snd_soc_write(codec, 0x3a, 0x90e0);
#endif
		snd_soc_set(codec, 0x4a, 0x0f10);
		snd_soc_write(codec, 0x3c, 0xe000);
		snd_soc_write(codec, 0x3b, 0x0000);
		snd_soc_write(codec, 0x3a, 0x0000);
		snd_soc_write(codec, 0x3e, 0x0000);

	} else {
		snd_soc_write(codec, 0x3a, 0x8080);
		snd_soc_write(codec, 0x3b, 0x0c0e);
		snd_soc_write(codec, 0x3b, 0x0002);

		snd_soc_clr(codec, 0x3c, 0x2000);
		snd_soc_write(codec, 0x3a, 0x0000);
		snd_soc_write(codec, 0x3b, 0x0000);
		snd_soc_set(codec, 0x4a, 0x0f10);
	}
}
static int alc5631_dai_prepare(struct snd_pcm_substream *substream,
			       struct snd_soc_dai *codec_dai) {
	struct snd_soc_codec *codec = codec_dai->codec;
	int is_capture = substream->stream == SNDRV_PCM_STREAM_CAPTURE;

	if (is_capture)
		snd_soc_set(codec, 0x3a, 0x0c00);
	return 0;
}

static struct snd_soc_dai_ops alc5631_dai_ops = {
	.hw_params	= alc5631_pcm_hw_params,
	.digital_mute	= alc5631_mute,
	.set_fmt	= alc5631_set_dai_fmt,
	.set_sysclk	= alc5631_set_dai_sysclk,
	.prepare	= alc5631_dai_prepare,
	.shutdown	= alc5631_dai_shutdown,
};
static struct snd_soc_dai_driver alc5631_dai = {
	.name		= "alc5631-hifi",
	.playback	= {
		.stream_name	= "Playback",
		.channels_min	= 1,
		.channels_max	= 2,
		.rate_min	= 16000,
		.rate_max	= 192000,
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

	gpio_request(GPIO_DC_MODE, "mic-dc-mode");
	gpio_direction_output(GPIO_DC_MODE, 0);
	gpio_set_value(GPIO_DC_MODE, 0);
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
