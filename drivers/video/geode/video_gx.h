/*
 * Geode GX video device
 *
 * Copyright (C) 2006 Arcom Control Systems Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */
#ifndef __VIDEO_GX_H__
#define __VIDEO_GX_H__

extern struct geode_vid_ops gx_vid_ops;

/* GX Flatpanel control MSR */
#define GX_VP_MSR_PAD_SELECT           0xC0002011
#define GX_VP_PAD_SELECT_MASK          0x3FFFFFFF
#define GX_VP_PAD_SELECT_TFT           0x1FFFFFFF

/* Geode GX video processor registers */

#define GX_VCFG         0x0000

#define GX_DCFG		0x0008
#  define GX_DCFG_CRT_EN		0x00000001
#  define GX_DCFG_HSYNC_EN		0x00000002
#  define GX_DCFG_VSYNC_EN		0x00000004
#  define GX_DCFG_DAC_BL_EN		0x00000008
#  define GX_DCFG_FP_PWR_EN		0x00000040
#  define GX_DCFG_FP_DATA_EN		0x00000080
#  define GX_DCFG_CRT_HSYNC_POL		0x00000100
#  define GX_DCFG_CRT_VSYNC_POL		0x00000200
#  define GX_DCFG_CRT_SYNC_SKW_MASK	0x0001C000
#  define GX_DCFG_CRT_SYNC_SKW_DFLT	0x00010000
#  define GX_DCFG_VG_CK			0x00100000
#  define GX_DCFG_GV_GAM		0x00200000
#  define GX_DCFG_DAC_VREF		0x04000000

/* Geode GX MISC video configuration */

#define GX_MISC 0x50
#define GX_MISC_GAM_EN     0x00000001
#define GX_MISC_DAC_PWRDN  0x00000400
#define GX_MISC_A_PWRDN    0x00000800

/* Gamma correction RAM - address and data registers */

#define GX_GAR 0x038
#define GX_GDR 0x040

#define GXFB_GAMMA_DWORDS 256 /* number of dwords in the gamma ram */
#define GXFB_GAMMA_SIZE (GXFB_GAMMA_DWORDS * sizeof(unsigned int))

/* Geode GX flat panel display control registers */

#define GX_FP_PT1 0x0400
#define GX_FP_PT1_VSIZE_MASK 0x7FF0000
#define GX_FP_PT1_VSIZE_SHIFT 16

#define GX_FP_PT2 0x408
#define GX_FP_PT2_VSP (1 << 23)
#define GX_FP_PT2_HSP (1 << 22)

#define GX_FP_PM 0x410
#  define GX_FP_PM_P 0x01000000

#define GX_FP_DFC 0x418

/* Geode GX clock control MSRs */

#define MSR_GLCP_SYS_RSTPLL	0x4c000014
#  define MSR_GLCP_SYS_RSTPLL_DOTPREDIV2	(0x0000000000000002ull)
#  define MSR_GLCP_SYS_RSTPLL_DOTPREMULT2	(0x0000000000000004ull)
#  define MSR_GLCP_SYS_RSTPLL_DOTPOSTDIV3	(0x0000000000000008ull)

#define MSR_GLCP_DOTPLL		0x4c000015
#  define MSR_GLCP_DOTPLL_DOTRESET		(0x0000000000000001ull)
#  define MSR_GLCP_DOTPLL_BYPASS		(0x0000000000008000ull)
#  define MSR_GLCP_DOTPLL_LOCK			(0x0000000002000000ull)

/* This register is used to store the register during suspend */

#define GP_REG_SIZE 0x50
#define DC_REG_SIZE 0x90
#define VP_REG_SIZE 0x138
#define FP_REG_SIZE 0x70

#define DC_PAL_SIZE 0x104

struct gxregs {
  
	struct {
		u64 padsel;
		u64 dotpll;
		u64 rstpll;
	} msr;
	
	union {
		unsigned char b[GP_REG_SIZE];
		struct {
			u32 dst_offset;         /* 0x00 */
			u32 src_offset;         /* 0x04 */
			u32 stride;             /* 0x08 */
			u32 wid_height;         /* 0x0C */
			u32 src_color_fg;       /* 0x10 */
			u32 src_color_bg;       /* 0x14 */
			u32 pat_color_0;        /* 0x18 */
			u32 pat_color_1;        /* 0x1C */
			u32 pat_color_2;        /* 0x20 */
			u32 pat_color_3;        /* 0x24 */
			u32 pat_color_4;        /* 0x28 */
			u32 pat_color_5;        /* 0x2C */
			u32 pat_data_0;         /* 0x30 */
			u32 pat_data_1;         /* 0x34 */
			u32 raster_mode;        /* 0x38 */
			u32 vector_mode;        /* 0x3C */
			u32 blt_mode;           /* 0x40 */
			u32 blit_status;        /* 0x4C */
			u32 hst_src;            /* 0x48 */
			u32 base_offset;        /* 0x4C */
		} r;
	} gp;

	union {
		unsigned char b[DC_REG_SIZE];
		
		struct {
			u32 unlock;             /* 0x00 */
			u32 gcfg;               /* 0x04 */
			u32 dcfg;               /* 0x08 */
			u32 rsvd1;              /* 0x0C */
			u32 fb_st_offset;       /* 0x10 */
			u32 cb_st_offset;       /* 0x14 */
			u32 curs_st_offset;     /* 0x18 */
			u32 icon_st_offset;     /* 0x1C */
			u32 vid_y_st_offset;    /* 0x20 */
			u32 vid_u_st_offset;    /* 0x24 */
			u32 vid_v_st_offset;    /* 0x28 */
			u32 rsvd7;              /* 0x2c */
			u32 line_size;          /* 0x30 */
			u32 gfx_pitch;          /* 0x34 */
			u32 vid_yuv_pitch;      /* 0x38 */
			u32 rsvd2;              /* 0x3C */
			u32 h_active_timing;    /* 0x40 */
			u32 h_blank_timing;     /* 0x44 */
			u32 h_sync_timing;      /* 0x48 */
			u32 rsvd3;              /* 0x4C */
			u32 v_active_timing;    /* 0x50 */
			u32 v_blank_timing;     /* 0x54 */
			u32 v_sync_timing;      /* 0x58 */
			u32 rsvd4;              /* 0x5C */
			u32 dc_cursor_x;        /* 0x60 */
			u32 dc_cursor_y;        /* 0x64 */
			u32 dc_icon_x;          /* 0x68 */
			u32 dc_line_cnt;        /* 0x6C */
			u32 rsvd5;              /* 0x70 - palette address */
			u32 rsvd6;              /* 0x74 - palette data */
			u32 dfifo_diag;         /* 0x78 */
			u32 cfifo_diag;         /* 0x7C */
			u32 dc_vid_ds_delta;    /* 0x80 */
			u32 gliu0_mem_offset;   /* 0x84 */
			u32 dv_acc;             /* 0x8C */
		} r;
	} dc;
	
	union {
		unsigned char b[VP_REG_SIZE];
		
		struct {
			u64 vcfg;               /* 0x00 */
			u64 dcfg;               /* 0x08 */
			u64 vx;                 /* 0x10 */
			u64 vy;                 /* 0x18 */
			u64 vs;                 /* 0x20 */
			u64 vck;                /* 0x28 */
			u64 vcm;                /* 0x30 */
			u64 rsvd1;              /* 0x38 - Gamma address*/
			u64 rsvd2;              /* 0x40 - Gamma data*/
			u64 rsvd3;              /* 0x48 */
			u64 misc;               /* 0x50 */
			u64 ccs;                /* 0x58 */
			u64 rsvd4[3];           /* 0x60-0x70 */
			u64 vdc;                /* 0x78 */             
			u64 vco;                /* 0x80 */
			u64 crc;                /* 0x88 */
			u64 crc32;              /* 0x90 */
			u64 vde;                /* 0x98 */
			u64 cck;                /* 0xA0 */
			u64 ccm;                /* 0xA8 */
			u64 cc1;                /* 0xB0 */
			u64 cc2;                /* 0xB8 */
			u64 a1x;                /* 0xC0 */
			u64 a1y;                /* 0xC8 */
			u64 a1c;                /* 0xD0 */
			u64 a1t;                /* 0xD8 */
			u64 a2x;                /* 0xE0 */
			u64 a2y;                /* 0xE8 */
			u64 a2c;                /* 0xF0 */
			u64 a2t;                /* 0xF8 */
			u64 a3x;                /* 0x100 */
			u64 a3y;                /* 0x108 */
			u64 a3c;                /* 0x110 */
			u64 a3t;                /* 0x118 */
			u64 vrr;                /* 0x120 */
			u64 awt;                /* 0x128 */
			u64 vtm;                /* 0x130 */
		} r;
	} vp;

	union {
		unsigned char b[FP_REG_SIZE];

		struct {
			u64 pt1;                /* 0x400 */
			u64 pt2;                /* 0x408 */
			u64 pm;                 /* 0x410 */
			u64 dfc;                /* 0x418 */
			u64 blfsr;              /* 0x420 */
			u64 rlfsr;              /* 0x428 */
			u64 fmi;                /* 0x430 */
			u64 fmd;                /* 0x438 */
			u64 rsvd;               /* 0x440 */
			u64 dca;                /* 0x448 */
			u64 dmd;                /* 0x450 */
			u64 crc;                /* 0x458 */
			u64 fbb;                /* 0x460 */
			u64 crc32;              /* 0x468 */
		} r;
	} fp;

	u32 pal[DC_PAL_SIZE];
	u32 gamma[255];
};

int gxfb_powerdown(struct fb_info *info);
int gxfb_powerup(struct fb_info *info);

void gx_set_dclk_frequency(struct fb_info *info);
unsigned int gx_get_dclk(struct fb_info *info);

void gx_save_regs(struct fb_info *info, struct gxregs *regs);
void gx_restore_regs(struct fb_info *info, struct gxregs *regs);

#endif /* !__VIDEO_GX_H__ */
