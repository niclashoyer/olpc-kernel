/*
 * OLPC HGPK (XO-1) touchpad PS/2 mouse driver
 */

#ifndef _HGPK_H
#define _HGPK_H

#define HGPK_GS		0xff       /* The GlideSensor */
#define HGPK_PT		0xcf       /* The PenTablet */

enum hgpk_model_t {
	HGPK_MODEL_PREA = 0x0a,	/* pre-B1s */
	HGPK_MODEL_A = 0x14,	/* found on B1s, PT disabled in hardware */
	HGPK_MODEL_B = 0x28,	/* B2s, has capacitance issues */
	HGPK_MODEL_C = 0x3c,
	HGPK_MODEL_D = 0x50,	/* C1, mass production */
};

enum {
	SPEW_RESET = 0,
	SPEW_INIT,
	SPEW_FULL
};

#define SPEW_WATCH_COUNT 42  // at 12ms/packet, this is 1/2 second
struct hgpk_data {
	struct psmouse *psmouse;
	struct input_dev *pt;		/* glidesensor pen tablet*/
#ifdef PENTABLET_IS_ABSOLUTE
	char pt_name[32];
	char pt_phys[32];
#endif
	int powered;
	int isdown, buttons;
	int advanced, ptmode, pending_ptmode;
	int getting_duped;
	int abs_x, abs_y;  /* for computing delta in advanced mode  */
	int count, spew_flag, x_tally, y_tally;	/* hardware workaround stuff */
	int xbigj, ybigj, xlast, ylast;	/* ditto */
	unsigned int xv[SPEW_WATCH_COUNT], yv[SPEW_WATCH_COUNT];
	int xsaw_secondary;
	int ysaw_secondary;
	unsigned long recalib_window;
	struct delayed_work recalib_wq;
	struct delayed_work ptmode_switch_wq;
};

#define hgpk_dbg(psmouse, format, arg...)		\
	dev_dbg(&(psmouse)->ps2dev.serio->dev, format, ## arg)
#define hgpk_err(psmouse, format, arg...)		\
	dev_err(&(psmouse)->ps2dev.serio->dev, format, ## arg)
#define hgpk_info(psmouse, format, arg...)		\
	dev_info(&(psmouse)->ps2dev.serio->dev, format, ## arg)
#define hgpk_warn(psmouse, format, arg...)		\
	dev_warn(&(psmouse)->ps2dev.serio->dev, format, ## arg)
#define hgpk_notice(psmouse, format, arg...)		\
	dev_notice(&(psmouse)->ps2dev.serio->dev, format, ## arg)

#ifdef CONFIG_MOUSE_PS2_OLPC
int hgpk_detect(struct psmouse *psmouse, bool set_properties);
int hgpk_init(struct psmouse *psmouse);
#else
static inline int hgpk_detect(struct psmouse *psmouse, bool set_properties)
{
	return -ENODEV;
}
static inline int hgpk_init(struct psmouse *psmouse)
{
	return -ENODEV;
}
#endif

#endif
