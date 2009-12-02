/*
 * Copyright 1998-2008 VIA Technologies, Inc. All Rights Reserved.
 * Copyright 2001-2008 S3 Graphics, Inc. All Rights Reserved.

 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation;
 * either version 2, or (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTIES OR REPRESENTATIONS; without even
 * the implied warranty of MERCHANTABILITY or FITNESS FOR
 * A PARTICULAR PURPOSE.See the GNU General Public License
 * for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc.,
 * 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

#ifndef __VIAFBDEV_H__
#define __VIAFBDEV_H__

#include <linux/proc_fs.h>
#include <linux/fb.h>
#include <linux/spinlock.h>

#include "ioctl.h"
#include "share.h"
#include "chip.h"
#include "hw.h"
#include "via_i2c.h"

#define VERSION_MAJOR       2
#define VERSION_KERNEL      6	/* For kernel 2.6 */

#define VERSION_OS          0	/* 0: for 32 bits OS, 1: for 64 bits OS */
#define VERSION_MINOR       4

#define VIAFB_NUM_I2C		5

/*
 * From VIA X Driver
 */
typedef struct{
	u32 interruptflag;         /* 200 */
	u32 ramtab;                /* 204 */
	u32 alphawin_hvstart;      /* 208 */
	u32 alphawin_size;         /* 20c */
	u32 alphawin_ctl;          /* 210 */
	u32 crt_startaddr;         /* 214 */
	u32 crt_startaddr_2;       /* 218 */
	u32 alphafb_stride ;       /* 21c */
	u32 color_key;             /* 220 */
	u32 alphafb_addr;          /* 224 */
	u32 chroma_low;            /* 228 */
	u32 chroma_up;             /* 22c */
	u32 video1_ctl;            /* 230 */
	u32 video1_fetch;          /* 234 */
	u32 video1y_addr1;         /* 238 */
	u32 video1_stride;         /* 23c */
	u32 video1_hvstart;        /* 240 */
	u32 video1_size;           /* 244 */
	u32 video1y_addr2;         /* 248 */
	u32 video1_zoom;           /* 24c */
	u32 video1_mictl;          /* 250 */
	u32 video1y_addr0;         /* 254 */
	u32 video1_fifo;           /* 258 */
	u32 video1y_addr3;         /* 25c */
	u32 hi_control;            /* 260 */
	u32 snd_color_key;         /* 264 */
	u32 v3alpha_prefifo;       /* 268 */
	u32 v1_source_w_h;         /* 26c */
	u32 hi_transparent_color;  /* 270 */
	u32 v_display_temp;        /* 274 :No use */
	u32 v3alpha_fifo;          /* 278 */
	u32 v3_source_width;       /* 27c */
	u32 dummy1;                /* 280 */
	u32 video1_CSC1;           /* 284 */
	u32 video1_CSC2;           /* 288 */
	u32 video1u_addr0;         /* 28c */
	u32 video1_opqctl;         /* 290 */
	u32 video3_opqctl;         /* 294 */
	u32 compose;               /* 298 */
	u32 dummy2;                /* 29c */
	u32 video3_ctl;            /* 2a0 */
	u32 video3_addr0;          /* 2a4 */
	u32 video3_addr1;          /* 2a8 */
	u32 video3_stride;         /* 2ac */
	u32 video3_hvstart;        /* 2b0 */
	u32 video3_size;           /* 2b4 */
	u32 v3alpha_fetch;         /* 2b8 */
	u32 video3_zoom;           /* 2bc */
	u32 video3_mictl;          /* 2c0 */
	u32 video3_CSC1;           /* 2c4 */
	u32 video3_CSC2;           /* 2c8 */
	u32 v3_display_temp;       /* 2cc */
	u32 cursor_mode;
	u32 cursor_pos;
	u32 cursor_org;
	u32 cursor_bg;
	u32 cursor_fg;
	u32 video1u_addr1;         /* 2e4 */
	u32 video1u_addr2;         /* 2e8 */
	u32 video1u_addr3;         /* 2ec */
	u32 video1v_addr0;         /* 2f0 */
	u32 video1v_addr1;         /* 2f4 */
	u32 video1v_addr2;         /* 2f8 */
	u32 video1v_addr3;         /* 2fc */
}  video_via_regs;

struct viafb_par {
	int bpp;
	int hres;
	int vres;
	int linelength;
	u32 xoffset;
	u32 yoffset;

	void __iomem *io_virt;	/*iospace virtual memory address */
	unsigned int io;	/*io space address */
	u32 fbmem_free;		/* Free FB memory */
	u32 fbmem_used;		/* Use FB memory size */
	u32 cursor_start;	/* Cursor Start Address */
	u32 VQ_start;		/* Virtual Queue Start Address */
	u32 VQ_end;		/* Virtual Queue End Address */
	u32 camera_memory;	/* FB memory for camera frames */
	u32 iga_path;
	struct proc_dir_entry *proc_entry;	/*viafb proc entry */
	u8 duoview;		/*Is working in duoview mode? */
	/*
	 * (jc) I believe one should use locking to protect against
	 * concurrent access to the device ports and registers.  Thus,
	 * this lock.  Use of it is *far* from universal, though...
	 * someday...
	 */
	spinlock_t reg_lock;

	/* All the information will be needed to set engine */
	struct tmds_setting_information *tmds_setting_info;
	struct crt_setting_information *crt_setting_info;
	struct lvds_setting_information *lvds_setting_info;
	struct lvds_setting_information *lvds_setting_info2;
	struct chip_information *chip_info;

	/* some information related to video playing */
	int video_on_crt;
	int video_on_dvi;
	int video_on_lcd;

    	/* For suspend/resume */
	video_via_regs saved_video_regs;
};

struct viafb_modeinfo {
	u32 xres;
	u32 yres;
	int mode_index;
};
extern unsigned int viafb_second_virtual_yres;
extern unsigned int viafb_second_virtual_xres;
extern unsigned int viafb_second_offset;
extern int viafb_second_size;
extern int viafb_SAMM_ON;
extern int viafb_dual_fb;
extern int viafb_LCD2_ON;
extern int viafb_LCD_ON;
extern int viafb_DVI_ON;
extern int viafb_accel;
extern int viafb_hotplug;
extern int viafb_memsize;

extern int strict_strtoul(const char *cp, unsigned int base,
	unsigned long *res);

void viafb_memory_pitch_patch(struct fb_info *info);
void viafb_fill_var_timing_info(struct fb_var_screeninfo *var, int refresh,
			  int mode_index);
int viafb_get_mode_index(int hres, int vres);
u8 viafb_gpio_i2c_read_lvds(struct lvds_setting_information
	*plvds_setting_info, struct lvds_chip_information
	*plvds_chip_info, u8 index);
void viafb_gpio_i2c_write_mask_lvds(struct lvds_setting_information
			      *plvds_setting_info, struct lvds_chip_information
			      *plvds_chip_info, struct IODATA io_data);
int via_fb_pci_probe(struct pci_dev *pdev, const struct pci_device_id *ent);
void via_fb_pci_remove(struct pci_dev *pdev);
int viafb_suspend(struct pci_dev *pdev, pm_message_t state);
int viafb_resume(struct pci_dev *pdev);
#endif /* __VIAFBDEV_H__ */
