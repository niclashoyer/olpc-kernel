/*
 * SETi Co.,Ltd. VGA CMOS IMAGE SENSOR Driver
 *
 * A V4L2 driver for SETi SIV120D cameras.
 *
 * Copyright (C) 2011 Quanta Computer Inc.
 * Written by Peyton Huang <Peyton.Huang@quantatw.com>
 *
 * Based on ov7670 camera driver,
 * Copyright 2006-7 Jonathan Corbet <corbet@lwn.net>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version 2
 * as published by the Free Software Foundation.
 */

#ifndef SIV120D_H
#define SIV120D_H

/* --- Register banks --- */
#define	BANK_0_CONTROL	0
#define	BANK_1_AE	1
#define	BANK_2_AWB	2
#define	BANK_3_IDP	3

/* --- Common registers --- */
#define	REG_BLK_SEL	0x0
#define	REG_CHIPID	0x1
#define	REG_INFO	0x2
#define	REG_CNTR_A	0x3
#define	REG_CNTR_B	0x4
#define	  CNTR_B_HFLIP	0x1
#define	  CNTR_B_VFLIP  0x2
#define	REG_VMODE	0x5
/* 0x6 Reserved */
#define	REG_CNTR_C	0x7
/* 0x8~0xf Reserved */

/* --- Bank 0 control registers --- */
/* 0x10~0x16 Reserved */
#define	REG_LDO_CNTR	0x17
/* 0x18~0x1f Reserved */
#define	REG_P_BNKT	0x20
#define	REG_P_HBNKT	0x21
#define	REG_P_ROWFIL	0x22
#define	REG_P_VBNKT	0x23
#define	REG_S_BNKT	0x24
#define	REG_S_HBNKT	0x25
#define	REG_S_ROWFIL	0x26
#define	REG_S_VBNKT	0x27
/* 0x28~0xff Reserved */

/* --- Bank 1 AE registers --- */
#define	REG_AE_CNTR	0x10
#define	  AE_CNTR_AE_ENABLE 0x80
#define	REG_MAX_SHUTSTEP 0x11
#define	REG_Y_TARGET_N	0x12
#define	REG_Y_TARGET_CWF 0x13
#define	REG_Y_TARGET_A	0x14
#define	REG_YTGT_LEVEL	0x15
#define	REG_LOCK_LEVEL	0x16
#define	REG_SHUT_CNTR	0x17
#define	REG_AEADCT	0x18
#define	REG_DA2BR	0x19
#define	REG_D2B_RET_TIME 0x1A
#define	REG_BR2DA	0x1B
/* 0x1C Reserved */
#define	REG_INI_SHUTTIME 0x1D
#define	REG_INI_AGAIN	0x1E
/* 0x1f~0x2F Reserved */
#define	REG_SHTH	0x30
#define	REG_SHTL	0x31
#define	REG_AGAIN	0x32
/* 0x33 Reserved */
#define	REG_STST_P	0x34
#define	REG_STST_S	0x35
#define	REG_SF_P2S	0x36
/* 0x37~0x3F Reserved */
#define	REG_AG_MAX	0x40
#define	REG_AG_TOP1	0x41
#define	REG_AG_TOP0	0x42
#define	REG_AG_MIN1	0x43
#define	REG_AG_MIN0	0x44
#define	REG_G50_DEG	0x45
#define	REG_G33_DEC	0x46
#define	REG_G25_DEC	0x47
#define	REG_G20_DEC	0x48
#define	REG_G12_DEC	0x49
#define	REG_G09_DEC	0x4A
#define	REG_G06_DEC	0x4B
#define	REG_G03_DEC	0x4C
#define	REG_G100_INC	0x4D
#define	REG_G50_INC	0x4E
#define	REG_G33_INC	0x4F
#define	REG_G25_INC	0x50
#define	REG_G20_INC	0x51
#define	REG_G12_INC	0x52 
#define	REG_G09_INC	0x53
#define	REG_G06_INC	0x54
#define	REG_G03_INC	0x55
/* 0x56~0x5F Reserved */
#define	REG_WINA_USE	0x60
#define	REG_WINB_USE	0x61
#define	REG_WINC_USE	0x62
#define	REG_WIND_USE	0x63
#define	REG_WINE_USE	0x64
#define	REG_WINF_USE	0x65
#define	REG_WINA_WEIGHT	0x66
#define	REG_WINB_WEIGHT	0x67
#define	REG_WINC_WEIGHT 0x68 
#define	REG_WIND_WEIGHT	0x69
#define	REG_WINE_WEIGHT	0x6A
#define	REG_WINF_WEIGHT	0x6B
#define	REG_TOTAL_WEIGHT 0x6C
/* 0x6D~0xE9 Reserved */

/* --- Bank 2 AWB registers --- */
#define	REG_AWBCNTR1	0x10
#define	REG_AWBCNTR2	0x11
#define	REG_AWBCNTR3	0x12
#define	REG_CRTARGET	0x13
#define	REG_CBTARGET	0x14
#define	REG_RGNTOP	0x15
#define	REG_RGNBOT	0x16
#define	REG_BGNTOP	0x17
#define	REG_BGNBOT	0x18
#define	REG_WHTCRTOP	0x19
#define	REG_WHTCRBOT	0x1A
#define	REG_WHTCBTOP	0x1B
#define	REG_WHTCBBOT	0x1C
#define	REG_WHTCXTOP	0x1D
#define	REG_WHTCXBOT	0x1E
/* 0x1F Reserved */
#define	REG_AWBLTOP	0x20
#define	REG_AWBLBOT	0x21
#define	REG_RBLINE	0x22
#define	REG_RBOVER	0x23
#define	REG_AWBGRNG	0x24
#define	REG_WHTCNTL	0x25
#define	REG_WHTCNTN	0x26
#define	REG_BRTSRT	0x27
#define	REG_BRTRGNTOP	0x28
#define	REG_BRTRGNBOT	0x29
#define	REG_BRTBGNTOP	0x2A
#define	REG_BRTBGNBOT	0x2B
#define	REG_RGAINCONT	0x2C
#define	REG_BGAINCONT	0x2D
/* 0x2E~0x2F Reserved */
#define	REG_AWBWINHSH	0x30
#define	REG_AWBWINHSL	0x31
#define	REG_AWBWINVSH	0x32
#define	REG_AWBWINVSL	0x33
#define	REG_AWBWINHEH	0x34
#define	REG_AWBWINHEL	0x35
#define	REG_AWBWINVEH	0x36
#define	REG_AWBWINVEL	0x37
/* 0x38~0x3F Reserved */
#define	REG_AWBLRNG	0x40
#define	REG_AWBMRNG1	0x41
#define	REG_AWBNRNG2	0x42
#define	REG_AWBMRNG3	0x43
#define	REG_AWBSTEP1	0x44
#define	REG_AWBSTEP2	0x45
#define	REG_WINLRNG	0x46
/* 0x47~0x5E Reserved */
#define	REG_AWBSTST	0x5F
#define	REG_RGAIN	0x60
#define	REG_BGAIN	0x61
#define	REG_GGAIN	0x62
#define	REG_D20RGNI	0x63
#define	REG_D20BGNI	0x64
#define	REG_D20RGNO	0x65
#define	REG_D20BGNO	0x66
#define	REG_D30RGNI	0x67
#define	REG_D30BGNI	0x68
#define	REG_D30RGNO	0x69
#define	REG_D30BGNO	0x6A
#define	REG_CRAVG	0x6B
#define	REG_CBAVG	0x6C
#define	REG_CRWHT	0x6D
#define	REG_CBWHT	0x6E
/* 0x6F~0x70 Reserved */
#define	REG_AWBTST	0x71
#define	REG_FRGAIN	0x72
#define	REG_FBGAIN	0x73
#define	REG_T1RGAINBOT	0x74
#define	REG_T1RGAINTOP	0x75
#define	REG_T1BGAINBOT	0x76
#define	REG_T1BGAINTOP	0x77
#define	REG_T2RGAINBOT	0x78
#define	REG_T2RGAINTOP	0x79
#define	REG_T2BGAINBOT	0x7A
#define	REG_T2BGAINTOP	0x7B
#define	REG_T3RGAINBOT	0x7C
#define	REG_T3RGAINTOP	0x7D
#define	REG_T3BGAINBOT	0x7E
#define	REG_T3BGAINTOP	0x7F
#define	REG_YDIFFTH	0x80
#define	REG_DNPEXPOTOP	0x81
#define	REG_DNPEXPOBOT	0x82
#define	REG_YDIFFTH2	0x83
#define	REG_SKYEXPOTOP	0x84
#define	REG_SKYEXPOBOT	0x85
/* 0x90~0x97 Reserved */

/* --- Bank 3 IDP registers --- */
#define	REG_IPFUN	0x10
#define	REG_SIGCNT	0x11
#define	REG_OUTFMT	0x12
#define	REG_IPFUN2	0x13
#define	REG_IPFUN3	0x14
#define	REG_VBTC	0x15
/* 0x16 Reserved */
#define	REG_DPCNRCTRL	0x17
#define	REG_DPTHR	0x18
#define	REG_DPTHRMIN	0x19
#define	REG_DPTHRMAX	0x1A
#define	REG_DPTHRSLP	0x1B
#define	REG_NRTHR	0x1C
#define	REG_NRTHRMIN	0x1D
#define	REG_NRTHRMAX	0x1E
#define	REG_NRTHRSLP	0x1F
#define	REG_STRTNOR	0x20
#define	REG_STRTDRK	0x21
#define	REG_HxBLCL	0x22
#define	REG_RxBLCL	0x23
#define	REG_GrBLCL	0x24
#define	REG_GbBLCL	0x25
#define	REG_BxBLCL	0x26
/* 0x27~0x2E Reserved */
#define	REG_BLCCTRL	0x2F
#define	REG_GMA0	0x30
#define	REG_GMA1	0x31
#define	REG_GMA2	0x32
#define	REG_GMA3	0x33
#define	REG_GMA4	0x34
#define	REG_GMA5	0x35
#define	REG_GMA6	0x36
#define	REG_GMA7	0x37
#define	REG_GMA8	0x38
#define	REG_GMA9	0x39
#define	REG_GMAA	0x3A
#define	REG_GMAB	0x3B
#define	REG_GMAC	0x3C
#define	REG_GMAD	0x3D
#define	REG_GMAE	0x3E
#define	REG_GMAF	0x3F
#define	REG_SPOSIA	0x40
#define	REG_SPOSIB	0x41
#define	REG_SPOSIC	0x42
#define	REG_SPOSID	0x43
#define	REG_SPOSIE	0x44
#define	REG_SPOSIF	0x45
#define	REG_SHDHORR	0x46
#define	REG_SHDVERR	0x47
#define	REG_SHDHORGR	0x48
#define	REG_SHDVERGR	0x49
#define	REG_SHDHORGB	0x4A
#define	REG_SHDVERGB	0x4B
#define	REG_SHDHORB	0x4C
#define	REG_SHDVERB	0x4D
#define	REG_SHDCNTH	0x4E
#define	REG_SHDCNTX	0x4F
#define	REG_SHDCNTY	0x50
#define	REG_SSRT	0x51
#define	REG_SHDOFSRR	0x52
#define	REG_SHDOFSGR	0x53
#define	REG_SHDOFSGB	0x54
#define	REG_SHDOFSBB	0x55
#define	REG_SHDDRKCTRL1	0x56
#define	REG_SHDDRKCTRL2	0x57
#define	REG_SHDDRKCTRL3	0x58
/* 0x59~0x5F Reserved */
#define	REG_INTNMCNT	0x60
/* 0x61 Reserved */
#define	REG_ASLPCTRL	0x62
#define	REG_YDTECTRL	0x63
#define	REG_GPEVCTRL	0x64
/* 0x65 Reserved */
#define	REG_SATHRMIN	0x66
#define	REG_SATHRMAX	0x67
#define	REG_SATHRSRT	0x68
#define	REG_SATHRSLP	0x69
/* 0x6A~0x70 Reserved */
#define	REG_CMA11	0x71
#define	REG_CMA12	0x72
#define	REG_CMA13	0x73
#define	REG_CMA21	0x74
#define	REG_CMA22	0x75
#define	REG_CMA23	0x76
#define	REG_CMA31	0x77
#define	REG_CMA32	0x78
#define	REG_CMA33	0x79
#define	REG_CMB11	0x7A
#define	REG_CMB12	0x7B
#define	REG_CMB13	0x7C
#define	REG_CMB21	0x7D
#define	REG_CMB22	0x7E
#define	REG_CMB23	0x7F
#define	REG_CMB31	0x80
#define	REG_CMB32	0x81
#define	REG_CMB33	0x82
#define	REG_CMC11	0x83
#define	REG_CMC12	0x84
#define	REG_CMC13	0x85
#define	REG_CMC21	0x86
#define	REG_CMC22	0x87
#define	REG_CMC23	0x88
#define	REG_CMC31	0x89
#define	REG_CMC32	0x8A
#define	REG_CMC33	0x8B
#define	REG_CMASEL	0x8C
#define	REG_GPROGECNT	0x8D
#define	REG_GPROGEVAL	0x8E
/* 0x8F Reserved */
#define	REG_Geugain	0x90
#define	REG_Gedgain	0x91
#define	REG_Geucore	0x92
#define	REG_GeucoreStrt	0x93
/* 0x94 Reserved */
#define	REG_GeucoreSlop	0x95
#define	REG_Gedcore	0x96
#define	REG_GedcoreStrt	0x97
/* 0x98 Reserved */
#define	REG_GedcoreSlop	0x99
#define	REG_Geuclip	0x9A
#define	REG_Gedclip	0x9B
#define	REG_GESTART	0x9C
#define	REG_GESLOP	0x9D
#define	REG_Gedglevel	0x9E
#define	REG_Yeugain	0x9F
#define	REG_Yedgain	0xA0
#define	REG_Yeucore	0xA1
/* 0xA2 Reserved */
#define	REG_Yeuclip	0xA3
#define	REG_Yedclip	0xA4
#define	REG_YESTART	0xA5
#define	REG_YESLOP	0xA6
#define	REG_Yedglevel	0xA7
#define	REG_YGAIN	0xA8
#define	REG_CRGAIN	0xA9
#define	REG_CBGAIN	0xAA
#define	REG_BRTCNT	0xAB
#define	  BRTCNT_SIGN	0x80
#define	  BRTCNT_MASK	0x7F
#define	REG_CONTGAIN	0xAC
#define	  CONTGAIN_ENABLE 0x80
#define	  CONTGAIN_MASK	0x3F
#define	REG_IMGYOFST	0xAD
#define	REG_HUECOS	0xAE
#define	REG_HUESIN	0xAF
#define	REG_YTOP	0xB0
#define	REG_YBOT	0xB1
#define	REG_CRTOP	0xB2
#define	REG_CRBOT	0xB3
#define	REG_CBTOP	0xB4
#define	REG_CBBOT	0xB5
#define	REG_IEFCT	0xB6
#define	REG_CBEFCT	0xB7
#define	REG_CREFCT	0xB8
#define	REG_GSTRT	0xB9
#define	REG_GSLOP	0xBA
#define	REG_YXOFFSET	0xBB
#define	REG_CSGMTMN	0xBC
#define	REG_CSGMTMX	0xBD
#define	REG_CSGMTSRT	0xBE
#define	REG_CSGMTSLP	0xBF
#define	REG_WDATH	0xC0
#define	REG_WHSRTL	0xC1
#define	REG_WHWIDL	0xC2
#define	REG_WVSRTL	0xC3
#define	REG_WVWIDL	0xC4
/* 0xC5~0xCB Reserved */
#define	REG_CSC11	0xCC
#define	REG_CSC12	0xCD
#define	REG_CSC13	0xCE
#define	REG_CSC21	0xCF
#define	REG_CSC22	0xD0
#define	REG_CSC23	0xD1
#define	REG_CSC31	0xD2
#define	REG_CSC32	0xD3
#define	REG_CSC33	0xD4
/* 0xD5~0xD8 Reserved */
#define	REG_YSGMTMN	0xD9
#define	REG_YSGMTMX	0xDA
#define	REG_YSGMTSRT	0xDB
#define	REG_YSGMTSLP	0xDC
/* 0xDD Reserved */
#define	REG_NOIZCTRL	0xDE
#define	REG_DRKSTART	0xDF
#define	REG_DRKOFSYTARGET 0xE0
#define	REG_DRKOFSSTART	0xE1
#define	REG_DRKOFSSLOP	0xE2
#define	REG_DRKOFSMAX	0xE3
#define	REG_DRKOFSLVL	0xE4
/* 0xE5~0xFF Reserved */

#endif /* SIV120D_H */

