/*
 * OLPC HGPK (XO-1) touchpad PS/2 mouse driver
 *
 * Copyright (c) 2006-2008 One Laptop Per Child
 * Authors:
 *   Zephaniah E. Hull
 *   Andres Salomon <dilinger@debian.org>
 *
 * This driver is partly based on the ALPS driver, which is:
 *
 * Copyright (c) 2003 Neil Brown <neilb@cse.unsw.edu.au>
 * Copyright (c) 2003-2005 Peter Osterlund <petero2@telia.com>
 * Copyright (c) 2004 Dmitry Torokhov <dtor@mail.ru>
 * Copyright (c) 2005 Vojtech Pavlik <vojtech@suse.cz>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

/*
 * The spec from ALPS is available from
 * <http://wiki.laptop.org/go/Touch_Pad/Tablet>.  It refers to this
 * device as HGPK (Hybrid GS, PT, and Keymatrix).
 *
 * The earliest versions of the device had simultaneous reporting; that
 * was removed.  After that, the device used the Advanced Mode GS/PT streaming
 * stuff.  That turned out to be too buggy to support, so we've finally
 * switched to Mouse Mode (which utilizes only the center 1/3 of the touchpad).
 *
 * fast forward some months or years:  it turns out the touchpad
 * is so unusable (some touchpads, some environments, some users)
 * that it's worth seeing if a resistive-based touchpad would be
 * useful.  so the code now offers a "ptmode" setting, which
 * turns it into a big pressure sensitive (instead of capacitive)
 * touchpad.  mouse reports are still relative.
 */

// enable to cause the PT mode to give true absolute reports, on
// a separate device.
#undef PENTABLET_IS_ABSOLUTE

#define ILLEGAL_XY 999999

// enable to cause the PT mode to only use the center third of the pad
#undef CENTER_AREA_ONLY
#ifdef CENTER_AREA_ONLY
#define USEFUL_LEFT 333
#define USEFUL_RIGHT 666
#else
#define USEFUL_LEFT 0
#define USEFUL_RIGHT 1000
#endif

#define DEBUG
#include <linux/input.h>
#include <linux/serio.h>
#include <linux/libps2.h>
#include <linux/delay.h>
#include <asm/olpc.h>

#include "psmouse.h"
#include "hgpk.h"

static int tpdebug;
module_param(tpdebug, int, 0644);
MODULE_PARM_DESC(tpdebug, "enable debugging, dumping packets to KERN_DEBUG.");

static int advanced = 0;
module_param(advanced, int, 0644);
MODULE_PARM_DESC(advanced, "use 6-byte packet advanced mode initially.");

static int ptmode = 0;
module_param(ptmode, int, 0644);
MODULE_PARM_DESC(ptmode, "operate in pressure tablet mode initially.");

static int discard_threshold = 60;
module_param(discard_threshold, int, 0644);
MODULE_PARM_DESC(discard_threshold,
	"packets with a delta this large will be discarded, "
	"and a recalibration may be scheduled.");

static int jumpy_delay = 20;
module_param(jumpy_delay, int, 0644);
MODULE_PARM_DESC(jumpy_delay,
	"delay (ms) before recal after jumpiness detected");

static int spew_delay = 1;
module_param(spew_delay, int, 0644);
MODULE_PARM_DESC(spew_delay,
	"delay (ms) before recal after packet spew detected");

static int recal_guard_time = 0;
module_param(recal_guard_time, int, 0644);
MODULE_PARM_DESC(recal_guard_time,
	"recal will be retried if packet received in this interval (ms)");

static int post_interrupt_delay = 40;
module_param(post_interrupt_delay, int, 0644);
MODULE_PARM_DESC(post_interrupt_delay,
	"delay (ms) before recal after recal attempt interrupted");

static int autorecal = 1;
module_param(autorecal, int, 0644);
MODULE_PARM_DESC(autorecal, "enable recalibration in the driver");


/*
 * see if new value is within 20% of half of old value
 */
static int approx_half(int curr, int prev)
{
	int belowhalf, abovehalf;

	if (curr < 5 || prev < 5)
		return 0;

	belowhalf = (prev * 8) / 20;
	abovehalf = (prev * 12) / 20;

	return belowhalf < curr && curr <= abovehalf;
}

/*
 * Throw out oddly large packets, and any that immediately follow whose
 * values are each approximately half of the previous.  It seems
 * that the ALPS firmware emits errant packets, and they get averaged
 * out slowly.
 */
static int hgpk_discard_decay_hack(struct psmouse *psmouse, int x, int y)
{
	struct hgpk_data *priv = psmouse->private;
	int do_recal = 0;
	int avx, avy;

	avx = abs(x);
	avy = abs(y);

	// discard if too big, or half that but > 4 times the prev delta
	if (avx > discard_threshold ||
		(avx > discard_threshold/2 && ((avx / 4) > priv->xlast))) {
		hgpk_err(psmouse, "detected %dpx jump in x\n", x);
		priv->xbigj = avx;
	} else if (approx_half(avx, priv->xbigj) ) {
		hgpk_err(psmouse, "detected secondary %dpx jump in x\n", x);
		priv->xbigj = avx;
		priv->xsaw_secondary++;
	} else {
		if (priv->xbigj && priv->xsaw_secondary > 1)
			do_recal = 1;
		priv->xbigj = 0;
		priv->xsaw_secondary = 0;
	}

	if (avy > discard_threshold ||
		(avy > discard_threshold/2 && ((avy / 4) > priv->ylast))) {
		hgpk_err(psmouse, "detected %dpx jump in y\n", y);
		priv->ybigj = avy;
	} else if (approx_half(avy, priv->ybigj)) {
		hgpk_err(psmouse, "detected secondary %dpx jump in y\n", y);
		priv->ybigj = avy;
		priv->ysaw_secondary++;
	} else {
		if (priv->ybigj && priv->ysaw_secondary > 1)
			do_recal = 1;
		priv->ybigj = 0;
		priv->ysaw_secondary = 0;
	}

	priv->xlast = avx;
	priv->ylast = avy;

	if (do_recal && jumpy_delay) {
		hgpk_err(psmouse, "scheduling recalibration\n");
		psmouse_queue_work(psmouse, &priv->recalib_wq,
				msecs_to_jiffies(jumpy_delay));
	}

	return priv->xbigj || priv->ybigj;
}

/*
 * We have no idea why this particular hardware bug occurs.  The touchpad
 * will randomly start spewing packets without anything touching the
 * pad.  This wouldn't necessarily be bad, but it's indicative of a
 * severely miscalibrated pad; attempting to use the touchpad while it's
 * spewing means the cursor will jump all over the place, and act "drunk".
 *
 * The packets that are spewed tend to all have deltas between -2 and 2, and
 * the cursor will move around without really going very far.  It will
 * tend to end up in the same location; if we tally up the changes over
 * 100 packets, we end up w/ a final delta of close to 0.  This happens
 * pretty regularly when the touchpad is spewing, and is pretty hard to
 * manually trigger (at least for *my* fingers).  So, it makes a perfect
 * scheme for detecting spews.
 */
static void hgpk_spewing_hack(struct psmouse *psmouse,
			      int l, int r, int x, int y)
{
	struct hgpk_data *priv = psmouse->private;

	/* ignore button press packets; many in a row could trigger
	 * a false-positive! */
	if (l || r)
		return;

	if (abs(x) > 3 || abs(y) > 3)
		priv->spew_flag = SPEW_RESET;

	if (priv->spew_flag == SPEW_RESET) {
		/* reset after a recalibration */
		priv->count = 0;
		priv->x_tally = 0;
		priv->y_tally = 0;
		priv->spew_flag = SPEW_INIT;
	}

	//hgpk_dbg(psmouse, "pc %d was x %d y %d is x %d y %d\n",
	//	priv->count, priv->xv[priv->count], priv->yv[priv->count], x, y);

	if (priv->spew_flag == SPEW_FULL) {
		priv->x_tally -= priv->xv[priv->count];
		priv->y_tally -= priv->yv[priv->count];
	}
	priv->x_tally += (priv->xv[priv->count] = x);
	priv->y_tally += (priv->yv[priv->count] = y);

	//hgpk_dbg(psmouse, "pc %d tx %d ty %d\n",
	//	priv->count, priv->x_tally, priv->y_tally);

	if (++priv->count >= SPEW_WATCH_COUNT) {
		priv->spew_flag = SPEW_FULL;
		priv->count = 0;
	}

	if (priv->spew_flag == SPEW_FULL && spew_delay) {
		if (abs(priv->x_tally) < 3 && abs(priv->y_tally) < 3) {
			hgpk_err(psmouse, "packet spew detected (%d,%d)\n",
				 priv->x_tally, priv->y_tally);
			psmouse_queue_work(psmouse, &priv->recalib_wq,
				msecs_to_jiffies(spew_delay));
		}
	}
}

/*
 * HGPK Mouse Mode format (standard mouse format, sans middle button)
 *
 * byte 0:	y-over	x-over	y-neg	x-neg	1	0	swr	swl
 * byte 1:	x7	x6	x5	x4	x3	x2	x1	x0
 * byte 2:	y7	y6	y5	y4	y3	y2	y1	y0
 *
 * swr/swl are the left/right buttons.
 * x-neg/y-neg are the x and y delta negative bits
 * x-over/y-over are the x and y overflow bits
 *
 * ---
 *
 * HGPK Advanced Mode - single-mode format
 *
 * byte 0(PT):  1    1    0    0    1    1     1     1
 * byte 0(GS):  1    1    1    1    1    1     1     1
 * byte 1:      0   x6   x5   x4   x3   x2    x1    x0
 * byte 2(PT):  0    0   x9   x8   x7    ? pt-dsw    0
 * byte 2(GS):  0  x10   x9   x8   x7    ? gs-dsw pt-dsw
 * byte 3:      0   y9   y8   y7    1    0   swr   swl
 * byte 4:      0   y6   y5   y4   y3   y2    y1    y0
 * byte 5:      0   z6   z5   z4   z3   z2    z1    z0
 *
 * ?'s are not defined in the protocol spec, may vary between models.
 *
 * swr/swl are the left/right buttons.
 *
 * pt-dsw/gs-dsw indicate that the pt/gs sensor is detecting a
 * pen/finger
 */

static int hgpk_validate_byte(unsigned char *packet)
{
	return (packet[0] & 0x0C) != 0x08;
}

static int hgpk_validate_advanced_byte(unsigned char *packet, int pktcnt)
{
	BUG_ON(pktcnt < 1);

	if (packet[0] != HGPK_PT && packet[0] != HGPK_GS)
		return -1;

	/* bytes 2 - 6 should have 0 in the highest bit */
	if (pktcnt >= 2 && pktcnt <= 6 && (packet[pktcnt - 1] & 0x80))
		return -1;

	return 0;
}


static void hgpk_process_packet(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;
	struct input_dev *gs = psmouse->dev;
	unsigned char *packet = psmouse->packet;
	int x, y, z, left, right;
	int down, pt_down, buttons;
	int discard = 0;
	int tmp;

	if (priv->advanced) {
		BUG_ON(psmouse->pktcnt < 6);
		
		left = !!(packet[3] & 1);
		right = !!(packet[3] & 2);
		buttons = (packet[3] & 3);
		x = packet[1] | ((packet[2] & 0x78) << 4);
		y = packet[4] | ((packet[3] & 0x70) << 3);
		z = packet[5];

		if (priv->ptmode) {
			BUG_ON(packet[0] == HGPK_GS);
			pt_down = !!(packet[2] & 2);
			if (tpdebug) {
				hgpk_dbg(psmouse, "ptmode: l=%d r=%d p=%d x=%d y=%d z=%d\n",
					    left, right, pt_down,
					    x, y, z);
			}

			if (pt_down) {
				if (priv->isdown++ > 2 &&
					x >= USEFUL_LEFT &&
					x < USEFUL_RIGHT) {
					x -= USEFUL_LEFT;

#ifdef PENTABLET_IS_ABSOLUTE
					input_report_abs(priv->pt, ABS_X, x);
					input_report_abs(priv->pt, ABS_Y, y);
					input_report_abs(priv->pt, ABS_PRESSURE, z);
#else
					if (priv->xlast == ILLEGAL_XY) priv->xlast = x;
					if (priv->ylast == ILLEGAL_XY) priv->ylast = y;
					input_report_rel(priv->pt, REL_X, x - priv->xlast);
					input_report_rel(priv->pt, REL_Y, y - priv->ylast);
					priv->xlast = x;
					priv->ylast = y;
#endif
				}
			} else {
			    priv->isdown = 0;
#ifndef PENTABLET_IS_ABSOLUTE
	    		    priv->xlast = priv->ylast = ILLEGAL_XY;
#endif
			}

			input_report_key(priv->pt, BTN_LEFT, left);
			input_report_key(priv->pt, BTN_RIGHT, right);

#ifdef PENTABLET_IS_ABSOLUTE
			input_report_key(priv->pt, BTN_TOUCH, pt_down);
#endif

			input_sync(priv->pt);

			return;
		}

		BUG_ON(packet[0] == HGPK_PT);

		pt_down = !!(packet[2] & 1);
		down = !!(packet[2] & 2);

		if (tpdebug) {
			hgpk_dbg(psmouse, "l=%d r=%d p=%d g=%d x=%d y=%d z=%d\n",
				    left, right, pt_down, down,
				    x, y, z);
		}

		if (!down) {
			priv->isdown = 0;

			if (buttons != priv->buttons) {
				x = y = 0;
				goto justbuttons;
			}
			if (tpdebug)
				hgpk_dbg(psmouse, "not down, no buttons, toss\n");
			return;
		}

		/* the pad seems to give us duplicates pretty
		 * often.  they screw up our relative calcs, and
		 * our jump detection
		 */

		if (x == priv->abs_x && y == priv->abs_y) {
			if (++priv->getting_duped) {
				if (priv->getting_duped > SPEW_WATCH_COUNT) {
					if (tpdebug)
						hgpk_dbg(psmouse, "hard spew detected\n");
					psmouse_queue_work(psmouse, &priv->recalib_wq,
						    msecs_to_jiffies(spew_delay));
				}

				if (tpdebug)
					hgpk_dbg(psmouse, "dupe\n");
				return;
			}
		} else {
			priv->getting_duped = 0;
		}

		/* the first packet after the finger goes down
		 * only establishes the baseline for relative movement.
		 * (ignore possibility of finger going down and button
		 * being pressed simultaneously.)
		 */
		if (!priv->isdown) {
			priv->abs_x = x;
			priv->abs_y = y;
			priv->isdown = 1;
			return;
		}

		tmp = x; x -= priv->abs_x; priv->abs_x = tmp;
		tmp = y; y -= priv->abs_y; priv->abs_y = tmp;

		if (tpdebug) {
			hgpk_dbg(psmouse, "rx=%d ry=%d\n", x, y);
		}

	} else {
		left  = !!(packet[0] & 1);
		right = !!(packet[0] & 2);
		buttons = (packet[0] & 3);

		if (packet[0] & 0xc0) {
			hgpk_dbg(psmouse,
				"overflow -- p0 0x%02x p1 0x%02x/%d"
				" p2 0x%02x/%d\n", packet[0], packet[1],
				packet[1], packet[2], packet[2]);
		}

		x = packet[1] - ((packet[0] << 4) & 0x100);
		y = ((packet[0] << 3) & 0x100) - packet[2];
		if (tpdebug) {
			hgpk_dbg(psmouse, "l=%d r=%d x=%d y=%d\n",
				left, right, x, y);
		}

	}

	if (hgpk_discard_decay_hack(psmouse, x, y))
		discard = 1;
	else
		hgpk_spewing_hack(psmouse, left, right, x, y);

	if (discard) {
		if (tpdebug)
			hgpk_dbg(psmouse, "discarding\n");
		return;
	}

    justbuttons:

	priv->buttons = buttons;

	input_report_key(gs, BTN_LEFT, left);
	input_report_key(gs, BTN_RIGHT, right);

	input_report_rel(gs, REL_X, x);
	input_report_rel(gs, REL_Y, y);

	input_sync(gs);
}

static psmouse_ret_t hgpk_process_byte(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;

	if (priv->advanced) {
		if (hgpk_validate_advanced_byte
				(psmouse->packet, psmouse->pktcnt)) {
			hgpk_dbg(psmouse,
				"%s: (%d bytes): %02x %02x %02x %02x %02x %02x\n",
				__func__, 
				psmouse->pktcnt, psmouse->packet[0],
				psmouse->packet[1], psmouse->packet[2],
				psmouse->packet[3], psmouse->packet[4],
				psmouse->packet[5]);
			return PSMOUSE_BAD_DATA;
		}
	} else {
		if (hgpk_validate_byte(psmouse->packet)) {
			hgpk_dbg(psmouse, "%s: (%d) %02x %02x %02x\n",
				__func__,
				psmouse->pktcnt, psmouse->packet[0],
				psmouse->packet[1], psmouse->packet[2]);
			return PSMOUSE_BAD_DATA;
		}
	}

	if (psmouse->pktcnt >= psmouse->pktsize) {
		hgpk_process_packet(psmouse);
		return PSMOUSE_FULL_PACKET;
	}

	if (priv->recalib_window) {
		if (time_before(jiffies, priv->recalib_window)) {
			/* Got a packet inside our recalibration
			 * window, schedule another recalibration.
			 */
			hgpk_dbg(psmouse,
				 "packet inside calibration window, "
				 "queueing another recalibration\n");
			psmouse_queue_work(psmouse, &priv->recalib_wq,
					msecs_to_jiffies(post_interrupt_delay));
		}
		priv->recalib_window = 0;
	}

	return PSMOUSE_GOOD_DATA;
}

/*
 * Touchpad should be disabled before calling this!
 */
static int hgpk_gspt_mode(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	struct hgpk_data *priv = psmouse->private;

	if (!priv->ptmode)
		return 0;

	if (tpdebug)
		hgpk_dbg(psmouse, "hgpk_gspt_mode: ptmode\n");

	/*
	 * PT mode: F2, F2, F2, E7
	 * GS mode: F2, F2, F2, E6
	 */
	if (ps2_command(ps2dev, NULL, 0xF2) ||
			ps2_command(ps2dev, NULL, 0xF2) ||
			ps2_command(ps2dev, NULL, 0xF2))
		return -EIO;

	if (ps2_command(ps2dev, NULL, priv->ptmode ? 0xE7 : 0xE6))
		return -EIO;

	if (tpdebug)
		hgpk_dbg(psmouse, "hgpk_gspt_mode: halfway\n");

	return 0;
}

static int hgpk_select_mode(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	struct hgpk_data *priv = psmouse->private;

	if (tpdebug)
		hgpk_dbg(psmouse, "hgpk_select_mode...\n");

	priv->isdown = 0;

	psmouse->pktsize = priv->advanced ? 6 : 3;

	if (priv->advanced) {

	    if (tpdebug)
		    hgpk_dbg(psmouse, "hgpk_select_mode: advanced\n");

	    /* Switch to 'Advanced mode.', four disables in a row. */
	    if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			    ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			    ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			    ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		    return -1;

	    priv->xlast = priv->ylast = ILLEGAL_XY;

	    if (hgpk_gspt_mode(psmouse)) {
		    hgpk_warn(psmouse, "Failed to set PT mode\n");
		    return -1;
	    }
	}

	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_ENABLE))
		return -EIO;

	/* tell the irq handler to stop ignoring packets */
	psmouse_set_state(psmouse, PSMOUSE_ACTIVATED);

	if (tpdebug)
		hgpk_warn(psmouse,
			"Switched to mode 0x%x successful.\n", priv->ptmode);
	
	return 0;
}

static int hgpk_force_recalibrate(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	struct hgpk_data *priv = psmouse->private;

	/* C-series touchpads added the recalibrate command */
	if (psmouse->model < HGPK_MODEL_C)
		return 0;

	if (!autorecal) {
		hgpk_dbg(psmouse, "recalibrations disabled, ignoring\n");
		return 0;
	}

	hgpk_dbg(psmouse, "Recalibrating touchpad..\n");

	/* we don't want to race with the irq handler, nor with resyncs */
	psmouse_set_state(psmouse, PSMOUSE_INITIALIZING);

	/* start by resetting the device */
	psmouse_reset(psmouse);

	/* send the recalibrate request */
	if (ps2_command(ps2dev, NULL, 0xf5) ||
	    ps2_command(ps2dev, NULL, 0xf5) ||
	    ps2_command(ps2dev, NULL, 0xe6) ||
	    ps2_command(ps2dev, NULL, 0xf5)) {
		return -1;
	}

	/* according to ALPS, 150mS is required for recalibration */
	msleep(150);

	priv->spew_flag = SPEW_RESET;

	if (hgpk_select_mode(psmouse)) {
		hgpk_err(psmouse, "Failed to reinit touchpad!\n");
		return -1;
	}

	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_ENABLE))
		return -1;

	psmouse_set_state(psmouse, PSMOUSE_ACTIVATED);
	if (tpdebug)
		hgpk_dbg(psmouse, "touchpad reactivated\n");

	/* If we get packets right away after recalibrating,,
	 * it's likely that a finger was on the touchpad.  If so,
	 * it's probably miscalibrated, so we schedule another.
	 */
	if (recal_guard_time) {
		priv->recalib_window =
			jiffies +  msecs_to_jiffies(recal_guard_time);
	}

	return 0;
}

/*
 * This puts the touchpad in a power saving mode; according to
 * ALPS, current consumption goes down to 50uA after running
 * this.  To turn power back on, we drive MS-DAT low.  Measuring
 * with a 1mA resolution ammeter says that the current on the
 * SUS_3.3V rail drops from 3mA or 4mA to 0 when we do this.
 *
 * We have no formal spec that details this operation -- the 
 * low-power sequence came from a long-lost email trail.
 *
 */
static int hgpk_toggle_powersave(struct psmouse *psmouse, int enable)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	int timeo;

	/* Added on D-series touchpads */
	if (psmouse->model < HGPK_MODEL_D)
		return 0;

	if (enable) {
		psmouse_set_state(psmouse, PSMOUSE_INITIALIZING);

		/*
		 * Sending a byte will drive MS-DAT low; this will wake up
		 * the controller.  Once we get an ACK back from it, it
		 * means we can continue with the touchpad re-init.  ALPS
		 * tells us that 1s should be long enough, so set that as
		 * the upper bound.  (in practice, it takes about 3 loops.)
		 */
		for (timeo = 40; timeo > 0; timeo--) {
			if (!ps2_sendbyte(&psmouse->ps2dev,
					PSMOUSE_CMD_DISABLE, 20))
				break;
			msleep(25);
		}

		psmouse_reset(psmouse);

		if (hgpk_select_mode(psmouse)) {
			hgpk_err(psmouse, "Failed to reinit touchpad!\n");
			return -1;
		}
		/* should be all set, enable the touchpad */
		ps2_command(&psmouse->ps2dev, NULL, PSMOUSE_CMD_ENABLE);
		psmouse_set_state(psmouse, PSMOUSE_ACTIVATED);
		hgpk_dbg(psmouse, "Touchpad powered up.\n");

	} else {
		hgpk_dbg(psmouse, "Powering off touchpad.\n");

		if (ps2_command(ps2dev, NULL, 0xec) ||
		    ps2_command(ps2dev, NULL, 0xec) ||
		    ps2_command(ps2dev, NULL, 0xea)) {
			return -1;
		}

		psmouse_set_state(psmouse, PSMOUSE_IGNORE);

		/* probably won't see an ACK, the touchpad will be off */
		ps2_sendbyte(&psmouse->ps2dev, 0xec, 20);
	}

	return 0;
}

static int hgpk_poll(struct psmouse *psmouse)
{
	/* We can't poll, so always return failure. */
	return -1;
}

static int hgpk_reconnect(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;

	/* During suspend/resume the ps2 rails remain powered.  We don't want
	 * to do a reset because it's flush data out of buffers; however,
	 * earlier prototypes (B1) had some brokenness that required a reset.
	 */
	if (olpc_board_at_least(olpc_board(BOARD_XO_1_B2)))
		if (psmouse->ps2dev.serio->dev.power.power_state.event !=
				PM_EVENT_ON)
			return 0;

	psmouse_reset(psmouse);

	if (hgpk_select_mode(psmouse)) {
		hgpk_err(psmouse, "failed to reenable advanced mode.\n");
		return -1;
	}

	if (tpdebug)
		hgpk_dbg(psmouse, "touchpad reconnected.\n");

	priv->powered = 1;

	return 0;
}

static ssize_t hgpk_show_powered(struct psmouse *psmouse, void *data, char *buf)
{
	struct hgpk_data *priv = psmouse->private;

	return sprintf(buf, "%d\n", priv->powered);
}

static ssize_t hgpk_set_powered(struct psmouse *psmouse, void *data,
				const char *buf, size_t count)
{
	struct hgpk_data *priv = psmouse->private;
	unsigned long value;
	int err;

	err = strict_strtoul(buf, 10, &value);
	if (err || value > 1)
		return -EINVAL;

	if (value != priv->powered) {
		/*
		 * hgpk_toggle_powersave will deal w/ state so
		 * we're not racing w/ irq
		 */
		err = hgpk_toggle_powersave(psmouse, value);
		if (!err)
			priv->powered = value;
	}

	return err ? err : count;
}

__PSMOUSE_DEFINE_ATTR(powered, S_IWUSR | S_IRUGO, NULL,
		      hgpk_show_powered, hgpk_set_powered, false);

static ssize_t hgpk_trigger_recal_show(struct psmouse *psmouse,
		void *data, char *buf)
{
	return -EINVAL;
}

static ssize_t hgpk_trigger_recal(struct psmouse *psmouse, void *data,
				const char *buf, size_t count)
{
	struct hgpk_data *priv = psmouse->private;
	unsigned long value;
	int err;

	err = strict_strtoul(buf, 10, &value);
	if (err || value != 1)
		return -EINVAL;

	/*
	 * We queue work instead of doing recalibration right here
	 * to avoid adding locking to to hgpk_force_recalibrate()
	 * since workqueue provides serialization.
	 */
	psmouse_queue_work(psmouse, &priv->recalib_wq, 0);
	return count;
}

__PSMOUSE_DEFINE_ATTR(recalibrate, S_IWUSR | S_IRUGO, NULL,
		      hgpk_trigger_recal_show, hgpk_trigger_recal, false);

static ssize_t hgpk_show_ptmode(struct psmouse *psmouse, void *data, char *buf)
{
	struct hgpk_data *priv = psmouse->private;

	return sprintf(buf, "%d\n", priv->ptmode);
}

static ssize_t hgpk_set_ptmode(struct psmouse *psmouse, void *data,
				const char *buf, size_t count)
{
	struct hgpk_data *priv = psmouse->private;
	unsigned long value;
	int err;

	err = strict_strtoul(buf, 10, &value);
	if (err || value > 1)
		return -EINVAL;

	// if (value != priv->ptmode) {
		priv->pending_ptmode = value;
		psmouse_queue_work(psmouse, &priv->ptmode_switch_wq, 0);
	// }

	return err ? err : count;
}

__PSMOUSE_DEFINE_ATTR(ptmode, S_IWUSR | S_IRUGO, NULL,
		      hgpk_show_ptmode, hgpk_set_ptmode, 0);

static ssize_t hgpk_trigger_recal_show(struct psmouse *psmouse,
		void *data, char *buf)
{
	return -EINVAL;
}

static ssize_t hgpk_trigger_recal(struct psmouse *psmouse, void *data,
				const char *buf, size_t count)
{
	struct hgpk_data *priv = psmouse->private;
	unsigned long value;
	int err;

	err = strict_strtoul(buf, 10, &value);
	if (err || value != 1)
		return -EINVAL;

	/*
	 * We queue work instead of doing recalibration right here
	 * to avoid adding locking to to hgpk_force_recalibrate()
	 * since workqueue provides serialization.
	 */
	psmouse_queue_work(psmouse, &priv->recalib_wq, 0);
	return count;
}

__PSMOUSE_DEFINE_ATTR(recalibrate, S_IWUSR | S_IRUGO, NULL,
		      hgpk_trigger_recal_show, hgpk_trigger_recal, 0);

static void hgpk_disconnect(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;

	device_remove_file(&psmouse->ps2dev.serio->dev,
			   &psmouse_attr_powered.dattr);
	device_remove_file(&psmouse->ps2dev.serio->dev,
			&psmouse_attr_ptmode.dattr);

	if (psmouse->model >= HGPK_MODEL_C)
		device_remove_file(&psmouse->ps2dev.serio->dev,
				   &psmouse_attr_recalibrate.dattr);

	psmouse_reset(psmouse);
	kfree(priv);
	if (tpdebug)
		hgpk_dbg(psmouse, "touchpad disconnect.\n");
}

static void hgpk_ptmode_switch(struct work_struct *work)
{
	struct delayed_work *w = container_of(work, struct delayed_work, work);
	struct hgpk_data *priv = container_of(w, struct hgpk_data, ptmode_switch_wq);
	struct psmouse *psmouse = priv->psmouse;
	struct ps2dev *ps2dev = &psmouse->ps2dev;

	if (tpdebug)
		hgpk_dbg(psmouse, "Starting mode switch to PT == %d. [%lu]\n",
				priv->pending_ptmode, jiffies);

	if (priv->pending_ptmode == priv->ptmode &&
	    priv->pending_ptmode == priv->advanced) {
		hgpk_dbg(psmouse, "Already in target mode, no-op.\n");
		return;
	}

	/* ptmode needs advanced, and we run in mouse mode otherwise */
	priv->advanced = priv->ptmode = priv->pending_ptmode;

	/* tell the irq handler to ignore any further packets */
	psmouse_set_state(psmouse, PSMOUSE_INITIALIZING);

	psmouse_reset(psmouse);

	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		goto bad;
	/*
	 * ALPS tells us that it may take up to 20msec for the disable to
	 * take effect; however, ps2_command() will wait up to 200msec for
	 * the ACK to come back (and I'm assuming that by the time the
	 * hardware sends back its ACK, it has stopped sending bytes).
	 */

	if (hgpk_select_mode(psmouse))
		goto bad;

	return;
bad:
	hgpk_warn(psmouse, "Failure to switch modes, resetting device...\n");
	hgpk_reconnect(psmouse);
}

static void hgpk_recalib_work(struct work_struct *work)
{
	struct delayed_work *w = to_delayed_work(work);
	struct hgpk_data *priv = container_of(w, struct hgpk_data, recalib_wq);
	struct psmouse *psmouse = priv->psmouse;

	if (hgpk_force_recalibrate(psmouse))
		hgpk_err(psmouse, "recalibration failed!\n");
}

static int hgpk_register(struct psmouse *psmouse)
{
	struct input_dev *gs = psmouse->dev;
	struct hgpk_data *priv = psmouse->private;
	int err;

#ifdef PENTABLET_IS_ABSOLUTE
	// use a separate device for the absolute tablet
	struct input_dev *pt;
	pt = input_allocate_device();
	if (!pt)
		return -1;
	priv->pt = pt;
#else
	priv->pt = gs;
#endif

	/* mouse mode setup */
	__clear_bit(BTN_MIDDLE, gs->keybit);
	__set_bit(EV_KEY, gs->evbit);
	__set_bit(EV_REL, gs->evbit);

	__set_bit(REL_X, gs->relbit);
	__set_bit(REL_Y, gs->relbit);

	__set_bit(BTN_LEFT, gs->keybit);
	__set_bit(BTN_RIGHT, gs->keybit);


#ifdef PENTABLET_IS_ABSOLUTE
	/* tablet setup -- need a second device */
	snprintf(priv->pt_phys, sizeof(priv->pt_phys),
		"%s/input1", psmouse->ps2dev.serio->phys);
	pt->phys = priv->pt_phys;
	pt->name = "OLPC ALPS PenTablet";
	pt->id.bustype = BUS_I8042;
	pt->id.vendor  = 0x0002;
	pt->id.product = PSMOUSE_HGPK;
	pt->id.version = psmouse->model;

	__set_bit(EV_KEY, pt->evbit);
	__set_bit(EV_ABS, pt->evbit);

	__set_bit(BTN_LEFT, pt->keybit);
	__set_bit(BTN_RIGHT, pt->keybit);
	// __set_bit(BTN_TOUCH, pt->keybit);


	// the edge of the pad is sloppy.  report 5 points less
	// movement than we have, to be _sure_ we can touch the
	// edges of the screen.
	input_set_abs_params(pt, ABS_X, 5, USEFUL_LEFT - 5, 0, 0);
	input_set_abs_params(pt, ABS_Y, 5, 235, 0, 0);
        input_set_abs_params(pt, ABS_PRESSURE, 0, 127, 0, 0);

	if (input_register_device(pt)) {
		hgpk_err(psmouse, "Failed to register PenTablet\n");
		input_free_device(pt);
		return -1;
	}
#endif

	/* register handlers */
	psmouse->protocol_handler = hgpk_process_byte;
	psmouse->poll = hgpk_poll;
	psmouse->disconnect = hgpk_disconnect;
	psmouse->reconnect = hgpk_reconnect;
	psmouse->pktsize = priv->advanced ? 6 : 3;

	/* Disable the idle resync. */
	psmouse->resync_time = 0;
	/* Reset after a lot of bad bytes. */
	psmouse->resetafter = 1024;

	err = device_create_file(&psmouse->ps2dev.serio->dev,
				 &psmouse_attr_powered.dattr);
	if (err) {
		hgpk_err(psmouse, "Failed creating 'powered' sysfs node\n");
#ifdef PENTABLET_IS_ABSOLUTE
		input_free_device(pt);
#endif
		return err;
	}

	err = device_create_file(&psmouse->ps2dev.serio->dev,
				 &psmouse_attr_ptmode.dattr);
	if (err) {
		hgpk_err(psmouse, "Failed creating 'powered' sysfs node\n");
		device_remove_file(&psmouse->ps2dev.serio->dev,
				&psmouse_attr_powered.dattr);
#ifdef PENTABLET_IS_ABSOLUTE
		input_free_device(pt);
#endif
		return err;
	}

	/* C-series touchpads added the recalibrate command */
	if (psmouse->model >= HGPK_MODEL_C) {
		err = device_create_file(&psmouse->ps2dev.serio->dev,
					 &psmouse_attr_recalibrate.dattr);
		if (err) {
			hgpk_err(psmouse,
				"Failed creating 'recalibrate' sysfs node\n");
			device_remove_file(&psmouse->ps2dev.serio->dev,
					&psmouse_attr_powered.dattr);
			device_remove_file(&psmouse->ps2dev.serio->dev,
					&psmouse_attr_ptmode.dattr);
#ifdef PENTABLET_IS_ABSOLUTE
			input_free_device(pt);
#endif
			return err;
		}
	}

	return 0;
}

int hgpk_init(struct psmouse *psmouse)
{
	struct hgpk_data *priv;
	int err = -ENOMEM;

	priv = kzalloc(sizeof(struct hgpk_data), GFP_KERNEL);
	if (!priv)
		goto alloc_fail;

	psmouse->private = priv;
	priv->psmouse = psmouse;
	priv->powered = true;
	priv->xlast = priv->ylast = 10000;
	priv->ptmode = ptmode;
	priv->advanced = advanced || ptmode;
	priv->xlast = priv->ylast = ILLEGAL_XY;
	INIT_DELAYED_WORK(&priv->ptmode_switch_wq, hgpk_ptmode_switch);
	INIT_DELAYED_WORK(&priv->recalib_wq, hgpk_recalib_work);

	err = psmouse_reset(psmouse);
	if (err)
		goto init_fail;

	err = hgpk_select_mode(psmouse);
	if (err) {
		hgpk_err(psmouse, "failed to enable advanced mode\n");
		goto init_fail;
	}

	err = hgpk_register(psmouse);
	if (err)
		goto init_fail;

	return 0;

init_fail:
	kfree(priv);
alloc_fail:
	return err;
}

static enum hgpk_model_t hgpk_get_model(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param[3];

	/* E7, E7, E7, E9 gets us a 3 byte identifier */
	if (ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
	    ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
	    ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
	    ps2_command(ps2dev, param, PSMOUSE_CMD_GETINFO)) {
		return -EIO;
	}

	hgpk_dbg(psmouse, "ID: %02x %02x %02x\n", param[0], param[1], param[2]);

	/* HGPK signature: 0x67, 0x00, 0x<model> */
	if (param[0] != 0x67 || param[1] != 0x00)
		return -ENODEV;

	hgpk_info(psmouse, "OLPC touchpad revision 0x%x\n", param[2]);

	return param[2];
}

int hgpk_detect(struct psmouse *psmouse, bool set_properties)
{
	int version;

	version = hgpk_get_model(psmouse);
	if (version < 0)
		return version;

	if (set_properties) {
		psmouse->vendor = "ALPS";
		psmouse->name = "HGPK";
		psmouse->model = version;
	}

	return 0;
}
