/*
 * OLPC HGPK (XO-1) touchpad PS/2 mouse driver
 *
 * Copyright (c) 2006-2008 One Laptop Per Child
 * Authors:
 *   Zephaniah E. Hull
 *   Andres Salomon <dilinger@debian.org>
 *   Paul Fox <pgf@laptop.org>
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
 */

#define DEBUG
#include <linux/input.h>
#include <linux/serio.h>
#include <linux/libps2.h>
#include <linux/delay.h>
#include <asm/olpc.h>

#include "psmouse.h"
#include "olpc.h"

static int tpdebug;
module_param(tpdebug, int, 0644);
MODULE_PARM_DESC(tpdebug, "enable debugging, dumping packets to KERN_DEBUG.");

static int advanced = 0;
module_param(advanced, int, 0644);
MODULE_PARM_DESC(advanced, "use 6-byte packet advanced mode.");

static int recalib_delta = 1000;
module_param(recalib_delta, int, 0644);
MODULE_PARM_DESC(recalib_delta,
	"deprecated");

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
		queue_delayed_work(kpsmoused_wq, &priv->recalib_wq,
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
			queue_delayed_work(kpsmoused_wq, &priv->recalib_wq,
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

	// if (packet[0] != HGPK_PT && packet[0] != HGPK_GS)
	if (packet[0] != HGPK_GS)
		return -1;

	/* bytes 2 - 6 should have 0 in the highest bit */
	if (pktcnt >= 2 && pktcnt <= 6 && (packet[pktcnt - 1] & 0x80))
		return -1;

	return 0;
}


static void hgpk_process_packet(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;
	struct input_dev *dev = psmouse->dev;
	unsigned char *packet = psmouse->packet;
	int x, y, z, left, right;
	int down, pt_down, buttons;
	int discard = 0;
	int tmp;

	if (advanced) {
		BUG_ON(psmouse->pktcnt < 6);
		
		left = !!(packet[3] & 1);
		right = !!(packet[3] & 2);
		buttons = (packet[3] & 3);
		x = packet[1] | ((packet[2] & 0x78) << 4);
		y = packet[4] | ((packet[3] & 0x70) << 3);
		z = packet[5];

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
					queue_delayed_work(kpsmoused_wq, &priv->recalib_wq,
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
				"overflow -- p0 0x%02x p1 0x%02x/%d p2 0x%02x/%d\n",
				packet[0], packet[1], packet[1], packet[2], packet[2]);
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

	input_report_key(dev, BTN_LEFT, left);
	input_report_key(dev, BTN_RIGHT, right);

	input_report_rel(dev, REL_X, x);
	input_report_rel(dev, REL_Y, y);

	input_sync(dev);
}

static psmouse_ret_t hgpk_process_byte(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;

	if (advanced) {
		if (hgpk_validate_advanced_byte(psmouse->packet, psmouse->pktcnt)) {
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
			queue_delayed_work(kpsmoused_wq, &priv->recalib_wq,
					msecs_to_jiffies(post_interrupt_delay));
		}
		priv->recalib_window = 0;
	}

	return PSMOUSE_GOOD_DATA;
}

static int hgpk_advanced_mode(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;

	if (!advanced)
		return 0;

	/* Switch to 'Advanced mode.', four disables in a row. */
	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		return -1;
	
	return 0; // hgpk_new_mode(psmouse, HGPK_GS);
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

	priv->isdown = 0;
	priv->spew_flag = SPEW_RESET;

	if (hgpk_advanced_mode(psmouse)) {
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

		if (hgpk_advanced_mode(psmouse)) {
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
	if (olpc_board_at_least(olpc_board(0xb2)))
		if (psmouse->ps2dev.serio->dev.power.power_state.event !=
				PM_EVENT_ON)
			return 0;

	psmouse_reset(psmouse);

	if (hgpk_advanced_mode(psmouse)) {
		hgpk_err(psmouse, "failed to reenable advanced mode.\n");
		return -1;
	}

	if (tpdebug)
		hgpk_dbg(psmouse, "touchpad reconnected.\n");

	priv->powered = 1;

	return 0;
}

#ifdef LATER
static ssize_t hgpk_show_powered(struct psmouse *psmouse, void *data, char *buf)
		struct device_attribute *attr, char *buf)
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

static DEVICE_ATTR(powered, S_IWUSR | S_IRUGO, hgpk_show_powered, hgpk_set_powered);
#else
static ssize_t hgpk_show_powered(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct serio *serio = to_serio_port(dev);
	struct psmouse *psmouse;
	struct hgpk_data *priv;
	int retval;

	retval = serio_pin_driver(serio);
	if (retval)
		return retval;

	psmouse = serio_get_drvdata(serio);
	priv = psmouse->private;

	retval = sprintf(buf, "%d\n", priv->powered);
	serio_unpin_driver(serio);
	return retval;
}

static ssize_t hgpk_set_powered(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct serio *serio = to_serio_port(dev);
	struct psmouse *psmouse;
	struct hgpk_data *priv;
	unsigned long val;
	int retval;

	if (*buf == '1')
		val = 1;
	else if (*buf == '0')
		val = 0;
	else
		return -EINVAL;

	retval = serio_pin_driver(serio);
	if (retval)
		return retval;

/*
 * FUCK IT.  I don't fucking care.  locking in psmouse is fucking retarded!
	retval = mutex_lock_interruptible(&psmouse_mutex);
	if (retval)
		goto out_unpin;
*/

	psmouse = serio_get_drvdata(serio);
	priv = psmouse->private;

	if (val == priv->powered)
		goto done;

	retval = hgpk_toggle_powersave(psmouse, val);
	if (!retval)
		priv->powered = val;

done:
	serio_unpin_driver(serio);
	return retval ? retval : count;
}

static DEVICE_ATTR(powered, S_IWUSR | S_IRUGO, hgpk_show_powered, hgpk_set_powered);
#endif

static ssize_t hgpk_trigger_recal_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return -EINVAL;
}

static ssize_t hgpk_trigger_recal(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct serio *serio = to_serio_port(dev);
	struct psmouse *psmouse = serio_get_drvdata(serio);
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
	queue_delayed_work(kpsmoused_wq, &priv->recalib_wq, 0);
	return count;
}

static DEVICE_ATTR(recalibrate, S_IWUSR | S_IRUGO, hgpk_trigger_recal_show, hgpk_trigger_recal);

static void hgpk_disconnect(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;

	device_remove_file(&psmouse->ps2dev.serio->dev, &dev_attr_powered);

	if (psmouse->model >= HGPK_MODEL_C)
		device_remove_file(&psmouse->ps2dev.serio->dev,
				    &dev_attr_recalibrate);

	psmouse_reset(psmouse);
	kfree(priv);
	if (tpdebug)
		hgpk_dbg(psmouse, "touchpad disconnect.\n");
}

static void hgpk_recalib_work(struct work_struct *work)
{
	struct delayed_work *w = container_of(work, struct delayed_work, work);
	struct hgpk_data *priv = container_of(w, struct hgpk_data, recalib_wq);
	struct psmouse *psmouse = priv->psmouse;

	if (hgpk_force_recalibrate(psmouse))
		hgpk_err(psmouse, "recalibration failed!\n");
}

static int hgpk_register(struct psmouse *psmouse)
{
	struct input_dev *dev = psmouse->dev;
	int err;

	/* unset the things that psmouse-base sets which we don't have */
	__clear_bit(BTN_MIDDLE, dev->keybit);

	/* set the things we do have */
	__set_bit(EV_KEY, dev->evbit);
	__set_bit(EV_REL, dev->evbit);

	__set_bit(REL_X, dev->relbit);
	__set_bit(REL_Y, dev->relbit);

	__set_bit(BTN_LEFT, dev->keybit);
	__set_bit(BTN_RIGHT, dev->keybit);

	/* register handlers */
	psmouse->protocol_handler = hgpk_process_byte;
	psmouse->poll = hgpk_poll;
	psmouse->disconnect = hgpk_disconnect;
	psmouse->reconnect = hgpk_reconnect;
	psmouse->pktsize = advanced ? 6 : 3;

	/* Disable the idle resync. */
	psmouse->resync_time = 0;
	/* Reset after a lot of bad bytes. */
	psmouse->resetafter = 1024;

	err = device_create_file(&psmouse->ps2dev.serio->dev,
				 &dev_attr_powered);
	if (err) {
		hgpk_err(psmouse, "Failed creating 'powered' sysfs node\n");
		return err;
	}

	/* C-series touchpads added the recalibrate command */
	if (psmouse->model >= HGPK_MODEL_C) {
		err = device_create_file(&psmouse->ps2dev.serio->dev,
					 &dev_attr_recalibrate);
		if (err) {
			hgpk_err(psmouse,
				"Failed creating 'recalibrate' sysfs node\n");
			device_remove_file(&psmouse->ps2dev.serio->dev,
					&dev_attr_powered);
			return err;
		}
	}

	return 0;
}

int olpc_init(struct psmouse *psmouse)
{
	struct hgpk_data *priv;
	int err = -ENOMEM;

	priv = kzalloc(sizeof(struct hgpk_data), GFP_KERNEL);
	if (!priv)
		goto alloc_fail;

	psmouse->private = priv;
	priv->psmouse = psmouse;
	priv->powered = 1;
	priv->xlast = priv->ylast = 10000;
	INIT_DELAYED_WORK(&priv->recalib_wq, hgpk_recalib_work);

	err = psmouse_reset(psmouse);
	if (err)
		goto init_fail;


	err = hgpk_advanced_mode(psmouse);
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

int olpc_detect(struct psmouse *psmouse, int set_properties)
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
