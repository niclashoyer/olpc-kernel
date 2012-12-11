#ifndef _PXA688_HDMI_H
#define _PXA688_HDMI_H

#ifdef DEBUG
#undef DEBUG
#define hdmi_dbg(fmt, args...) \
        printk(KERN_INFO "%s:%d> " fmt, __func__, __LINE__ , ## arg)
#else
#define hdmi_dbg(fmt, args...) \
        do { } while (0)
#endif /* DEBUG */

#define HDMI_PLL_FREQ_25MHz     25
#define HDMI_PLL_FREQ_27MHz     27
#define HDMI_PLL_FREQ_54MHz     54
#define HDMI_PLL_FREQ_74MHz     74
#define HDMI_PLL_FREQ_108MHz    108
#define HDMI_PLL_FREQ_148MHz    148

#define HDMI_OFFSET   (0xC00) 
#define HDMI_DATA   (0x00) 
#define HDMI_ADDR   (0x04)

#define DVI_MODE        0
#define HDMI_MODE       HDTX_HDMI_CTRL_HDMI_MODE
#define SELECT_HDMI_CLOCK       3<<LCD_TCLK_DIV_TCLK_SOURCE_SELECT_BASE
#define HDMI_TCLK_BYPASS        1<<LCD_TCLK_DIV_CFG_TCLKNX_DIV_BASE

struct pxa688_hdmi_mach_info {
        u32 hpd_gpio;
	struct i2c_adapter *ddc_port;
};

enum hdmi_hdmi_dvi {
        HDMI_DVI = 0,
        HDMI_HDMI = 1
};

/* HDMI timing structure */
struct hdmi_video_timings {
        u16 x_res;
        u16 y_res;
        /* Unit: KHz */
        u32 pixel_clock;
        u16 hsw;
        u16 hfp;
        u16 hbp;
        u16 vsw;
        u16 vfp;
        u16 vbp;
        bool vsync_pol;
        bool hsync_pol;
        bool interlace;
};

struct hdmi_cm {
        int     code;
        int     mode;
};

struct hdmi_config {
        struct hdmi_video_timings timings;
        struct hdmi_cm cm;
};

struct hdmi_pll_config {
	unsigned int freq;
	unsigned int postdiv;
	unsigned int freq_offset_inner;
	unsigned int hdmi_pll_fbdiv;
	unsigned int hdmi_pll_refdiv;
	unsigned int kvco;
};
#endif

