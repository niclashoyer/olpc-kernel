/*
 * OLPC touchpad PS/2 mouse driver
 *
 * Copyright (c) 2006-2008 One Laptop Per Child
 * Authors:
 *   Zephaniah E. Hull
 *   Andres Salomon <dilinger@laptop.org>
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
 * The touchpad on the OLPC is fairly wide, with the entire area usable
 * as a tablet (Pen Tablet/PT), and the center 1/3rd also usable as a
 * touchpad (Glide Sensor/GS).  The spec from ALPS is available from
 * <http://wiki.laptop.org/go/Touch_Pad/Tablet>.  It refers to this
 * device as HGPK (Hybrid GS, PT, and Keymatrix).
 *
 * Earlier version of the device had simultaneous reporting; however, that
 * was removed.  Instead, the device now reports packets in one mode, and
 * tells the driver when a mode switch needs to happen.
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

static int ignore_delta = 60;
module_param(ignore_delta, int, 0644);
MODULE_PARM_DESC(ignore_delta, "ignore packets that cause an X or Y delta larger than this value.");

static int mousemode = 1;
module_param(mousemode, int, 0644);
MODULE_PARM_DESC(mousemode, "switch driver to Mouse Mode instead of Advanced Mode.");

/*
 * With older hardware, a finger-up event is sometimes not sent.  If it's been
 * more than 50mS since the last packet, we can safely assume that there was
 * a finger-up event that we never received.
 */
static void hgpk_fingerup_hack(struct psmouse *psmouse, struct hgpk_packet *p)
{
	struct hgpk_data *priv = psmouse->private;
	struct timeval now_tv;
	s64 now_ns;

	if (psmouse->model >= HGPK_MODEL_C)
		return;

	if (p->gs_down || p->pt_down) {
		do_gettimeofday(&now_tv);
		now_ns = timeval_to_ns(&now_tv);

		if (priv->late && now_ns >= priv->late) {
			struct input_dev *pt = psmouse->dev;
			struct input_dev *gs = priv->gs;

			input_report_key(pt, BTN_TOUCH, 0);
			input_report_key(gs, BTN_TOUCH, 0);
			input_sync(pt);
			input_sync(gs);
			hgpk_dbg(psmouse, "Missing finger-up packet detected, "
					"working around buggy hardware.\n");
		}
		priv->late = now_ns + (50 * NSEC_PER_MSEC);
	} else
		priv->late = 0;
}

/*
 * C and D series touchpads send an extra finger-up packet to ensure we've
 * seen it.  That's all well and good, but for some uncomprehensible reason
 * they sometimes also get stuck in a state where they also send an
 * extra finger-down packet with coordinates of x=0, y=0.  This royally
 * screws relative positioning; end users see it as the touchpad jumping
 * around when they first put their finger down.  This works around that.
 *
 * *Sigh*. ALPS..
 */
static void hgpk_fingerdown_hack(struct psmouse *psmouse, struct hgpk_packet *p)
{
	if (psmouse->model < HGPK_MODEL_C)
		return;

	/* we only care about x=0, y=0 packets */
	if (p->x != 0 || p->y != 0)
		return;

	/*
	 * if we're a gs_down packet but we were not previously down,
	 * we're going to assume that this is one of those spurious packets
	 * that needs to be worked around.
	 */
	if (p->gs_down && !test_bit(BTN_TOUCH, p->dev->key)) {
		hgpk_dbg(psmouse, "spurious GS finger-down packet\n");
		p->gs_down = 0;
	} else if (p->pt_down && !test_bit(BTN_TOUCH, p->dev->key)) {
		hgpk_dbg(psmouse, "spurious PT finger-down packet\n");
		p->pt_down = 0;
	}
}

/*
 * In general, we have lots of calibration problems that manifest
 * themselves as jumpy mouse pointers.  Miscalibration, capacitance issues
 * with the hardware, etc; these make the touchpad detect errant packets
 * at random places all over the place.  Since we don't expect large deltas
 * to ever actually be useful, we'll large axis changes that go over our
 * threshold.
 */
static void hgpk_big_delta_hack(struct psmouse *psmouse, struct hgpk_packet *p)
{
	struct hgpk_data *priv = psmouse->private;
	struct input_dev *dev = p->dev;

	/* afaik, this happens on all hardware */

	/* ignore finger-up packets */
	if (!p->pt_down && !p->gs_down)
		goto done;

	/* ensure that we're not a finger-down packet */
	if ((p->pt_down && !test_bit(BTN_TOUCH, dev->key)) || 
			(p->gs_down && !test_bit(BTN_TOUCH, dev->key)))
		goto done;

	if (abs(dev->abs[ABS_X] - p->x) > ignore_delta ||
			abs(dev->abs[ABS_Y] - p->y) > ignore_delta) {
		hgpk_dbg(psmouse, "axis change (%d,%d) => (%d,%d) is over "
				"delta threshold\n", dev->abs[ABS_X],
				dev->abs[ABS_Y], p->x, p->y);
		input_report_key(dev, BTN_TOUCH, 0);
		input_sync(dev);


		/* two in a row is a pretty good indicator of miscalibration */
//		if (priv->axis_errors++) {
			/* wait 2s for finger removal, and then recalibrate */
			queue_delayed_work(kpsmoused_wq, &priv->recalib_wq,
					msecs_to_jiffies(2000));
//			priv->axis_errors = 0;
//		}
		return;
	}
done:
//	priv->axis_errors = 0;	
	return;
}

/*
 * This is my favorite touchpad hardware bug.  I'm entirely not sure what
 * triggers it (I've seen it triggered while the laptop was left on overnight,
 * but my cat could have very well been using it/sleeping on it).  However,
 * the touchpad will randomly get stuck in a state where it constantly spews
 * packets without a finger being on it.  A recalibration will fix it, but
 * without that it will go on for days (auto-recalibration doesn't catch it,
 * either).  The packets tend to either have the same coordinates, or be
 * 1px away from each other; ie, (283,139,6) -> (284,139,5) -> (285,139,5) ->
 * (286,139,6) -> (286,139,6) -> etc.  We have a number of workarounds here..
 */
static void hgpk_spewing_hack(struct psmouse *psmouse, struct hgpk_packet *p)
{
	struct hgpk_data *priv = psmouse->private;
	struct input_dev *dev = p->dev;
	int repeat_axes;

	if (psmouse->model < HGPK_MODEL_C)
		return;

	/* ignore 0, 0 packets */
	if (p->x == 0 && p->y == 0)
		return;

	/* PT packets don't count */
	if (p->pt_down) {
		priv->repeat_pkts = 0;
		return;
	}

	/* 
	 * If we see 2s+ worth of packets that have at least 2 axis deltas of
	 * only 1px, that's a good indication that we're spewing packets.
	 * We're going to ignore z=15, though; that's pretty indicative of
	 * an actual finger on the touchpad just staying still.
	 */
	if (p->z == 0 || p->z == 15)
		goto next_hack;
	repeat_axes = abs(p->x - dev->abs[ABS_X]) < 2 ? 1 : 0;
	repeat_axes += abs(p->y - dev->abs[ABS_Y]) < 2 ? 1 : 0;
	repeat_axes += abs(p->z - dev->abs[ABS_PRESSURE]) < 2 ? 1 : 0;
	if (repeat_axes > 1) {
		priv->repeat_pkts++;
		/* we get 1 packet about every 24mS */
		if (priv->repeat_pkts > 83) {
			queue_delayed_work(kpsmoused_wq, &priv->recalib_wq, 0);
			priv->repeat_pkts = 0;
		}
	}
	else
		priv->repeat_pkts = 0;
	return;

next_hack:
	/*
	 * 10s of y and z not changing is another kind of miscalibration.
	 */
	repeat_axes = (p->y == dev->abs[ABS_Y]) ? 1 : 0;
	repeat_axes += (p->z == dev->abs[ABS_PRESSURE]) ? 1 : 0;
	if (repeat_axes > 1) {
		priv->repeat_pkts++;
		if (priv->repeat_pkts > 416) {
			queue_delayed_work(kpsmoused_wq, &priv->recalib_wq, 0);
			priv->repeat_pkts = 0;
		}
	}
	else
		priv->repeat_pkts = 0;
}

/*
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

static int hgpk_validate_byte(unsigned char *packet, int pktcnt)
{
	BUG_ON(pktcnt < 1);

	if (packet[0] != HGPK_PT && packet[0] != HGPK_GS)
		return -1;

	/* bytes 2 - 6 should have 0 in the highest bit */
	if (pktcnt >= 2 && pktcnt <= 6 && (packet[pktcnt - 1] & 0x80))
		return -1;

	return 0;
}

/*
 * HGPK Mouse Mode format
 *
 * byte 0:	y-over	x-over	y-neg	x-neg	1	0	swr	swl
 * byte 1:	x7	x6	x5	x4	x3	x2	x1	x0
 * byte 2:	y7	y6	y5	y4	y3	y2	y1	y0
 *
 * swr/swl are the left/right buttons.
 * x-neg/y-neg are the x and y delta negative bits
 * x-over/y-over are the x and y overflow bits
 */

static int mousemode_validate_byte(unsigned char *packet)
{
	if (!(packet[0] & (1<<3)) || (packet[0] & (1<<2)))
		return -1;

	return 0;
}

static void hgpk_decode_packet(struct psmouse *psmouse, struct hgpk_packet *p)
{
	unsigned char *packet = psmouse->packet;

	BUG_ON(psmouse->pktcnt < 6);
	
	p->left = packet[3] & 1;
	p->right = !!(packet[3] & 2);
	p->x = packet[1] | ((packet[2] & 0x78) << 4);
	p->y = packet[4] | ((packet[3] & 0x70) << 3);
	p->z = packet[5];

	if (packet[0] == HGPK_GS) {
		p->pt_down = !!(packet[2] & 1);
		p->gs_down = !!(packet[2] & 2);
		p->dev = ((struct hgpk_data *) psmouse->private)->gs;
		if (p->pt_down) {
			/* we miss spurious PT finger-downs if pt_down is set */
			p->mode_switch = HGPK_PT;
			p->pt_down = 0;
		} else {
			p->mode_switch = 0;
		}
	} else if (packet[0] == HGPK_PT) {
		p->pt_down = !!(packet[2] & 2);
		p->gs_down = 0;
		p->dev = psmouse->dev;
		p->mode_switch = !p->pt_down ? HGPK_GS : 0;
	}

	if (tpdebug) {
		hgpk_dbg(psmouse, "l=%d r=%d p=%d g=%d x=%d y=%d z=%d m=%x\n",
				p->left, p->right, p->pt_down, p->gs_down,
				p->x, p->y, p->z, p->mode_switch);
	}
}

static void mousemode_process_packet(struct psmouse *psmouse)
{
	struct input_dev *dev = psmouse->dev;
	unsigned char *packet = psmouse->packet;
	int x, y, left, right;

	left = packet[0] & 1;
	right = (packet[0] >> 1) & 1;

	x = packet[1] - ((packet[0] << 4) & 0x100);
	y = ((packet[0] << 3) & 0x100) - packet[2];

	if (tpdebug) {
		hgpk_dbg(psmouse, "0=%02x 1=%02x 2=%02x\n", packet[0],
				packet[1], packet[2]);
		hgpk_dbg(psmouse, "l=%d r=%d x=%d y=%d xover=%d yover=%d\n",
				left, right, x, y, !!(packet[0] & (1<<6)),
				!!(packet[0] & (1<<7)));
	}

	input_report_key(dev, BTN_LEFT, left);
	input_report_key(dev, BTN_RIGHT, right);

	input_report_rel(dev, REL_X, x);
	input_report_rel(dev, REL_Y, y);

	input_sync(dev);
}

static void hgpk_process_packet_gspt(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;
	struct input_dev *pt = psmouse->dev;
	struct input_dev *gs = priv->gs;
	struct hgpk_packet pkt;

	hgpk_decode_packet(psmouse, &pkt);	

	hgpk_fingerup_hack(psmouse, &pkt);
	hgpk_fingerdown_hack(psmouse, &pkt);
	hgpk_big_delta_hack(psmouse, &pkt);
	hgpk_spewing_hack(psmouse, &pkt);

        input_report_key(pkt.dev, BTN_LEFT, pkt.left);
        input_report_key(pkt.dev, BTN_RIGHT, pkt.right);

	input_report_key(pt, BTN_TOUCH, pkt.pt_down);
	input_report_key(gs, BTN_TOUCH, pkt.gs_down);

	input_report_abs(pkt.dev, ABS_X, pkt.x);
	input_report_abs(pkt.dev, ABS_Y, pkt.y);
	input_report_abs(pkt.dev, ABS_PRESSURE, pkt.z);

	input_sync(pt);
	input_sync(gs);

	if (priv->recalib_window) {
		if (time_before(jiffies, priv->recalib_window)) {
			/* 
			 * ugh, got a packet inside our recalibration
			 * window, schedule another recalibration.
			 */
			hgpk_dbg(psmouse, "packet inside calibration window, "
					"queueing another recalibration\n");
			queue_delayed_work(kpsmoused_wq, &priv->recalib_wq,
					msecs_to_jiffies(1000));
		}
		priv->recalib_window = 0;
	}

	if (psmouse->model != HGPK_MODEL_A) {
		if (priv->pending_mode && (!pkt.mode_switch  || 
				priv->current_mode == pkt.mode_switch)) {
			priv->pending_mode = 0;
			cancel_delayed_work(&priv->switch_wq);
		}
		else if (priv->pending_mode != pkt.mode_switch) {
			priv->pending_mode = pkt.mode_switch;

			/* allow for spurious mode_switch packets by delaying */
			queue_delayed_work(kpsmoused_wq, &priv->switch_wq,
					msecs_to_jiffies(50));
		}
	}
}

static psmouse_ret_t mousemode_process_byte(struct psmouse *psmouse)
{
	if (mousemode_validate_byte(psmouse->packet)) {
		hgpk_dbg(psmouse, "%s: (%d) %02x %02x %02x\n",
				__func__, psmouse->pktcnt, psmouse->packet[0],
				psmouse->packet[1], psmouse->packet[2]);
		return PSMOUSE_BAD_DATA;
	}

	if (psmouse->pktcnt == psmouse->pktsize) {
		mousemode_process_packet(psmouse);
		return PSMOUSE_FULL_PACKET;
	}

	return PSMOUSE_GOOD_DATA;
}

static psmouse_ret_t hgpk_process_byte(struct psmouse *psmouse)
{
	if (hgpk_validate_byte(psmouse->packet, psmouse->pktcnt)) {
		hgpk_dbg(psmouse,
				"invalid packet (%d bytes): %02x %02x %02x %02x %02x %02x\n",
				psmouse->pktcnt, psmouse->packet[0],
				psmouse->packet[1], psmouse->packet[2],
				psmouse->packet[3], psmouse->packet[4],
				psmouse->packet[5]);
		return PSMOUSE_BAD_DATA;
	}

	if (psmouse->pktcnt == 6) {
		hgpk_process_packet_gspt(psmouse);
		return PSMOUSE_FULL_PACKET;
	}

	return PSMOUSE_GOOD_DATA;
}

static int hgpk_force_recalibrate(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	struct hgpk_data *priv = psmouse->private;
	struct input_dev *pt = psmouse->dev;
	struct input_dev *gs = priv->gs;

	/* C-series touchpads added the recalibrate command */
	if (psmouse->model < HGPK_MODEL_C)
		return 0;

	if (ps2_command(ps2dev, NULL, 0xf5) ||
			ps2_command(ps2dev, NULL, 0xf5) ||
			ps2_command(ps2dev, NULL, 0xe6) ||
			ps2_command(ps2dev, NULL, 0xf5))
		return -1;

	/* send a finger-up event so the cursor doesn't jump around */
	input_report_key(pt, BTN_TOUCH, 0);
	input_report_key(gs, BTN_TOUCH, 0);
	input_sync(pt);
	input_sync(gs);

	/* according to ALPS, 150mS is required for recalibration */
	msleep(150);

	/*
	 * XXX: If a finger is down during this delay, recalibration will
	 * detect capacitance incorrectly.  This is a hardware bug, and
	 * we may need to work around that here.
	 */

	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_ENABLE))
		return -1;

	/*
	 * After we recalibrate, we shouldn't get any packets for 2s.  If
	 * we do, it's likely that someone's finger was on the touchpad.
	 * If someone's finger *was* on the touchpad, it's probably
	 * miscalibrated.  So, we should schedule another recalibration
	 */
	priv->recalib_window = jiffies +  msecs_to_jiffies(2000);

	return 0;
}

static enum hgpk_model_t hgpk_get_model(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param[3];

 	/* E7, E7, E7, E9 gets us a 3 byte identifier */
	if (ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
			ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
			ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
			ps2_command(ps2dev, param, PSMOUSE_CMD_GETINFO))
		return -EIO;

	hgpk_dbg(psmouse, "ID: %02x %02x %02x", param[0], param[1], param[2]);

	/* HGPK signature: 0x67, 0x00, 0x<model> */
	if (param[0] != 0x67 || param[1] != 0x00)
		return -ENODEV;
	
	hgpk_info(psmouse, "OLPC touchpad revision 0x%x\n", param[2]);
	return param[2];
}

/*
 * Touchpad should be disabled before calling this!
 */
static int hgpk_new_mode(struct psmouse *psmouse, int mode)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	struct hgpk_data *priv = psmouse->private;

	/*
	 * PT mode: F2, F2, F2, E7
	 * GS mode: F2, F2, F2, E6
	 */
	if (ps2_command(ps2dev, NULL, 0xF2) ||
			ps2_command(ps2dev, NULL, 0xF2) ||
			ps2_command(ps2dev, NULL, 0xF2))
		return -EIO;

	if (mode == HGPK_GS) {
		if (ps2_command(ps2dev, NULL, 0xE6))
			return -EIO;
	} else {
		if (ps2_command(ps2dev, NULL, 0xE7))
			return -EIO;
	}

	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_ENABLE))
		return -EIO;

	/* tell the irq handler to stop ignoring packets */
	psmouse_set_state(psmouse, PSMOUSE_ACTIVATED);

	priv->current_mode = mode;
	priv->pending_mode = 0;
	if (tpdebug)
		hgpk_warn(psmouse, "Switched to mode 0x%x successful.\n", mode);

	return 0;
}

static int hgpk_advanced_mode(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;

	/* Switch to 'Advanced mode.', four disables in a row. */
	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		return -1;
	
	return hgpk_new_mode(psmouse, HGPK_GS);
}

/*
 * This kills power to the touchpad; according to ALPS, current consumption
 * goes down to 50uA after running this.  To turn power back on, we drive
 * MS-DAT low.
 */
static int hgpk_toggle_power(struct psmouse *psmouse, int enable)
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
		 * the upper bound.
		 */
		for (timeo = 20; timeo > 0; timeo--) {
			if (!ps2_sendbyte(&psmouse->ps2dev,
					PSMOUSE_CMD_DISABLE, 20))
				break;
			msleep(50);
		}

		psmouse_reset(psmouse);

		if (!mousemode && hgpk_advanced_mode(psmouse)) {
			hgpk_err(psmouse, "Failed to reinit touchpad!\n");
			return -1;
		}
	} else {
		hgpk_dbg(psmouse, "Powering off touchpad.\n");
		psmouse_set_state(psmouse, PSMOUSE_IGNORE);

		if (ps2_command(ps2dev, NULL, 0xec) ||
				ps2_command(ps2dev, NULL, 0xec) ||
				ps2_command(ps2dev, NULL, 0xea))
			return -1;
		/* probably won't see an ACK, the touchpad will be off */
		ps2_sendbyte(&psmouse->ps2dev, 0xec, 20);
	}
      
	return 0;
}

/*
 * poll the touchpad for current motion packet.
 * Used in resync.
 * Note: We can't poll, so always return failure.
 */
static int hgpk_poll(struct psmouse *psmouse)
{
	return -1;
}

static int hgpk_reconnect(struct psmouse *psmouse)
{
	if (olpc_board_at_least(olpc_board(0xb2)))
		if (psmouse->ps2dev.serio->dev.power.power_state.event != PM_EVENT_ON)
			return 0;

	psmouse_reset(psmouse);

	if (!mousemode && hgpk_advanced_mode(psmouse)) {
		hgpk_err(psmouse, "failed to reenable advanced mode.\n");
		return -1;
	}

	return 0;
}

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

	retval = hgpk_toggle_power(psmouse, val);
	if (!retval)
		priv->powered = val;

done:
	serio_unpin_driver(serio);
	return retval ? retval : count;
}

static DEVICE_ATTR(powered, S_IWUSR | S_IRUGO, hgpk_show_powered,
		hgpk_set_powered);

static void hgpk_disconnect(struct psmouse *psmouse)
{
	struct hgpk_data *priv = psmouse->private;
	
	device_remove_file(&psmouse->ps2dev.serio->dev, &dev_attr_powered);
	psmouse_reset(psmouse);
	flush_scheduled_work();
	if (!mousemode)
		input_unregister_device(priv->gs);
	kfree(priv);
}

static void hgpk_mode_switch(struct work_struct *work)
{
	struct delayed_work *w = container_of(work, struct delayed_work, work);
	struct hgpk_data *priv = container_of(w, struct hgpk_data, switch_wq);
	struct psmouse *psmouse = priv->psmouse;
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	int pending_mode;

	if (tpdebug)
		hgpk_dbg(psmouse, "Starting mode switch to 0x%x. [%lu]\n",
				priv->pending_mode, jiffies);

	if (priv->pending_mode == priv->current_mode) {
		priv->pending_mode = 0;
		hgpk_dbg(psmouse, "Already in target mode, no-op.\n");
		return;
	}

	/* tell the irq handler to ignore any further packets */
	psmouse_set_state(psmouse, PSMOUSE_INITIALIZING);
	priv->late = 0;

	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		goto bad;

	/*
	 * ALPS tells us that it may take up to 20msec for the disable to
	 * take effect; however, ps2_command() will wait up to 200msec for
	 * the ACK to come back (and I'm assuming that by the time the
	 * hardware sends back its ACK, it has stopped sending bytes).
	 */
	pending_mode = priv->pending_mode;

	if (hgpk_new_mode(psmouse, priv->pending_mode))
		goto bad;

	/*
	 * Deal with a potential race condition.
	 *
	 * If there is a brief tap of a stylus or a fingernail that
	 * triggers a mode switch to PT mode, and the stylus/fingernail is
	 * lifted after the DISABLE above, but before we reenable in the
	 * new mode then we can get stuck in PT mode.
	 */
	if (pending_mode == HGPK_PT) {
		priv->pending_mode = HGPK_GS;
		queue_delayed_work(kpsmoused_wq, &priv->switch_wq,
				msecs_to_jiffies(50));
	}

	return;
bad:
	hgpk_warn(psmouse, "Failure to switch modes, resetting device...\n");
	hgpk_reconnect(psmouse);
}

static void hgpk_recalib_work(struct work_struct *work)
{
	struct delayed_work *w = container_of(work, struct delayed_work, work);
	struct hgpk_data *priv = container_of(w, struct hgpk_data, recalib_wq);
	struct psmouse *psmouse = priv->psmouse;

	hgpk_dbg(psmouse, "Recalibrating touchpad..\n");

	if (hgpk_force_recalibrate(psmouse))
		hgpk_err(psmouse, "Recalibration failed!\n");
}

static int mousemode_init(struct psmouse *psmouse)
{
	struct input_dev *dev = psmouse->dev;

	/* Unset all the things that dev-base sets */
	dev->evbit[0] &= ~(BIT_MASK(EV_KEY) | BIT_MASK(EV_REL));
	dev->keybit[BIT_WORD(BTN_MOUSE)] &= ~(BIT_MASK(BTN_LEFT) |
			BIT_MASK(BTN_MIDDLE) | BIT_MASK(BTN_RIGHT));
	dev->relbit[0] &= ~(BIT_MASK(REL_X) | BIT_MASK(REL_Y));

	/* Set all the things we *do* have */
	set_bit(EV_KEY, dev->evbit);
	set_bit(EV_REL, dev->evbit);

	set_bit(REL_X, dev->relbit);
	set_bit(REL_Y, dev->relbit);

	set_bit(BTN_LEFT, dev->keybit);
	set_bit(BTN_RIGHT, dev->keybit);
//	set_bit(BTN_TOUCH, pt->keybit);

	psmouse->protocol_handler = mousemode_process_byte;
	psmouse->poll = hgpk_poll;
	psmouse->disconnect = hgpk_disconnect;
	psmouse->reconnect = hgpk_reconnect;
	psmouse->pktsize = 3;

	/* Disable the idle resync. */
	psmouse->resync_time = 0;
	/* Reset after a lot of bad bytes. */
	psmouse->resetafter = 1024;

	if (device_create_file(&psmouse->ps2dev.serio->dev,
			&dev_attr_powered)) {
		hgpk_err(psmouse, "Failed to create sysfs attribute\n");
		return -1;
	}

	return 0;
}

int olpc_init(struct psmouse *psmouse)
{
	struct hgpk_data *priv;
	struct input_dev *pt = psmouse->dev;
	struct input_dev *gs;

	priv = kzalloc(sizeof(struct hgpk_data), GFP_KERNEL);
	gs = input_allocate_device();
	if (!priv || !gs)
		goto init_fail;

	psmouse->private = priv;
	priv->gs = gs;
	priv->psmouse = psmouse;
	priv->powered = 1;

	psmouse_reset(psmouse);

	/* o/~ EM EYE CEE, KAY EE WHY, EM OH YOU ES CEE o/~ */
	if (mousemode)
		return mousemode_init(psmouse);

	if (hgpk_advanced_mode(psmouse)) {
		hgpk_err(psmouse, "failed to enable advanced mode\n");
		goto init_fail;
	}

	/* Unset all the things that psmouse-base sets */
	pt->evbit[0] &= ~(BIT_MASK(EV_KEY) | BIT_MASK(EV_REL));
	pt->keybit[BIT_WORD(BTN_MOUSE)] &= ~(BIT_MASK(BTN_LEFT) |
			BIT_MASK(BTN_MIDDLE) | BIT_MASK(BTN_RIGHT));
	pt->relbit[0] &= ~(BIT_MASK(REL_X) | BIT_MASK(REL_Y));

	/* Set all the things we *do* have */
	set_bit(EV_KEY, pt->evbit);
	set_bit(EV_ABS, pt->evbit);

	set_bit(BTN_LEFT, pt->keybit);
	set_bit(BTN_RIGHT, pt->keybit);
	set_bit(BTN_TOUCH, pt->keybit);

	input_set_abs_params(pt, ABS_X, 2, 1000, 0, 0);
	input_set_abs_params(pt, ABS_Y, 0, 717, 0, 0);
        input_set_abs_params(pt, ABS_PRESSURE, 0, 127, 0, 0);

	snprintf(priv->phys, sizeof(priv->phys),
		"%s/input1", psmouse->ps2dev.serio->phys);
	gs->phys = priv->phys;
	gs->name = "OLPC ALPS GlideSensor";
	gs->id.bustype = BUS_I8042;
	gs->id.vendor  = 0x0002;
	gs->id.product = PSMOUSE_OLPC;
	gs->id.version = psmouse->model;

	set_bit(EV_KEY, gs->evbit);
	set_bit(EV_ABS, gs->evbit);

	set_bit(BTN_LEFT, gs->keybit);
	set_bit(BTN_RIGHT, gs->keybit);
	set_bit(BTN_TOUCH, gs->keybit);

	input_set_abs_params(gs, ABS_X, 350, 512, 0, 0);
	input_set_abs_params(gs, ABS_Y, 70, 325, 0, 0);
	input_set_abs_params(gs, ABS_PRESSURE, 0, 15, 0, 0);

	if (input_register_device(gs)) {
		hgpk_err(psmouse, "Failed to register GlideSensor\n");
		goto init_fail;
	}

	psmouse->protocol_handler = hgpk_process_byte;
	psmouse->poll = hgpk_poll;
	psmouse->disconnect = hgpk_disconnect;
	psmouse->reconnect = hgpk_reconnect;
	psmouse->pktsize = 6;

	/* Disable the idle resync. */
	psmouse->resync_time = 0;
	/* Reset after a lot of bad bytes. */
	psmouse->resetafter = 1024;

	INIT_DELAYED_WORK(&priv->switch_wq, hgpk_mode_switch);
	INIT_DELAYED_WORK(&priv->recalib_wq, hgpk_recalib_work);

	if (device_create_file(&psmouse->ps2dev.serio->dev,
			&dev_attr_powered)) {
		hgpk_err(psmouse, "Failed to create sysfs attribute\n");
		goto attr_fail;
	}


	return 0;

attr_fail:
	input_unregister_device(gs);
	gs = NULL;
init_fail:
	input_free_device(gs);
	kfree(priv);
	return -1;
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
