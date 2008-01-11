/*
 * OLPC touchpad PS/2 mouse driver
 *
 * Copyright (c) 2006 One Laptop Per Child, inc.
 * Authors Zephaniah E. Hull and Andres Salomon <dilinger@laptop.org>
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

#define OLPC_GS		1	/* The GS sensor. */
#define OLPC_PT		2	/* The PT sensor. */

#define OLPC_PKT_PT	0xcf
#define OLPC_PKT_GS	0xff

static int olpc_absolute_mode(struct psmouse *psmouse, int mode);

/*
 * Model-specific hacks and commands.
 */

/*
 * With older hardware, a finger-up event is sometimes not sent.  If it's been
 * more than 30mS since the last packet, we can safely assume that there was
 * a finger-up event that we never received.
 */
static void olpc_check_fingerup(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;
	struct timeval now_tv;
	s64 now_ns;

/* XXX: once we're sure this doesn't occur on new hardware, uncomment this..
	if (psmouse->model >= HGPK_MODEL_C)
		return;
*/

	do_gettimeofday(&now_tv);
	now_ns = timeval_to_ns(&now_tv);
	if (now_ns >= priv->late) {
		struct input_dev *pt = psmouse->dev;
		struct input_dev *gs = priv->gs;

		input_report_key(pt, BTN_TOUCH, 0);
		input_report_key(pt, BTN_TOOL_PEN, 0);
		input_report_key(gs, BTN_TOUCH, 0);
		input_report_key(gs, BTN_TOOL_FINGER, 0);

		input_sync(pt);
		input_sync(gs);
		hgpk_dbg(psmouse, "Missing finger-up packet "
				"detected, working around buggy hardware.\n");
	}

	priv->late = now_ns + (30 * NSEC_PER_MSEC);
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
static int olpc_fingerdown_hack(struct psmouse *psmouse, int x, int y,
		int gs_down, int pt_down)
{
	struct olpc_data *priv = psmouse->private;
	struct input_dev *pt = psmouse->dev;
	struct input_dev *gs = priv->gs;

	if (psmouse->model < HGPK_MODEL_C)
		return 0;

	/* we only care about x=0, y=0 packets */
	if (x != 0 || y != 0)
		return 0;

	/*
	 * if we're a {gs,pt}_down packet but we were not previously down,
	 * we're going to assume that this is one of those spurious packets
	 * that needs to be worked around.
	 */
	switch (psmouse->packet[0]) {
		case OLPC_PKT_GS:
			if (gs_down && !test_bit(BTN_TOUCH, gs->key)) {
				hgpk_dbg(psmouse, "Spurious GS finger-down "
						"packet, throwing away.\n");
				return 1;
			}
			break;
		
		case OLPC_PKT_PT:
			if (pt_down && !test_bit(BTN_TOUCH, pt->key)) {
				hgpk_dbg(psmouse, "Spurious PT finger-down "
						"packet, throwing away.\n");
				return 1;
			}
			break;
	}

	return 0;
}

/*
 * In general, we have lots of calibration problems that manifest
 * themselves as jumpy mouse pointers.  Miscalibration, capacitance issues
 * with the hardware, etc; these make the touchpad detect errant packets
 * at random places all over the place.  Since we don't expect large deltas
 * to ever actually be useful, we'll ignore packets that contain large
 * coordinate deltas.
 */
static int olpc_big_delta_hack(struct psmouse *psmouse, int x, int y,
		int gs_down, int pt_down)
{
	struct olpc_data *priv = psmouse->private;
	struct input_dev *pt = psmouse->dev;
	struct input_dev *gs = priv->gs;

	/* afaik, this happens on all hardware */

	if (psmouse->packet[0] == OLPC_PKT_PT && pt_down &&
			test_bit(BTN_TOUCH, pt->key)) {
		/* we're not a finger-down packet */
		if (abs(pt->abs[ABS_X] - x) > ignore_delta ||
				abs(pt->abs[ABS_Y] - y) > ignore_delta) {
			hgpk_dbg(psmouse, "axis change (%d,%d) => "
					"(%d,%d) is over delta threshold, "
					"throwing away packet.\n",
					pt->abs[ABS_X], pt->abs[ABS_Y], x, y);
			return 1;
		}
	} else if (psmouse->packet[0] == OLPC_PKT_GS && gs_down &&
			test_bit(BTN_TOUCH, gs->key)) {
		/* we're not a finger-down packet */
		if (abs(gs->abs[ABS_X] - x) > ignore_delta ||
				abs(gs->abs[ABS_Y] - y) > ignore_delta) {
			hgpk_dbg(psmouse, "axis change (%d,%d) => "
					"(%d,%d) is over delta threshold, "
					"throwing away packet.\n",
					gs->abs[ABS_X], gs->abs[ABS_Y], x, y);
			return 1;
		}
	}

	/* TODO: if we get enough of these, force a calibration! */

	return 0;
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

	if (packet[0] != OLPC_PKT_PT && packet[0] != OLPC_PKT_GS)
		return -1;

	/* bytes 2 - 6 should have 0 in the highest bit */
	if (pktcnt >= 2 && pktcnt <= 6 && (packet[pktcnt - 1] & 0x80))
		return -1;

	return 0;
}

static void hgpk_decode_packet(struct psmouse *psmouse, struct hgpk_packet_t *p)
{
	unsigned char *packet = psmouse->packet;

	BUG_ON(psmouse->pktcnt < 6);
	
	p->left = packet[3] & 1;
	p->right = !!(packet[3] & 2);
	p->x = packet[1] | ((packet[2] & 0x78) << 4);
	p->y = packet[4] | ((packet[3] & 0x70) << 3);
	p->z = packet[5];

	if (packet[0] == OLPC_PKT_GS) {
		p->pt_down = !!(packet[2] & 1);
		p->gs_down = !!(packet[2] & 2);
		p->dev = ((struct olpc_data *) psmouse->private)->gs;
	} else if (packet[0] == OLPC_PKT_PT) {
		p->pt_down = !!(packet[2] & 2);
		p->gs_down = 0;
		p->dev = psmouse->dev;
	}

	if (tpdebug) {
		hgpk_dbg(psmouse, "%s %02x %02x %02x %02x %02x %02x\n",
				__func__, psmouse->packet[0],
				psmouse->packet[1], psmouse->packet[2],
				psmouse->packet[3], psmouse->packet[4],
				psmouse->packet[5]);
		hgpk_dbg(psmouse, "l=%d r=%d p=%d g=%d x=%d y=%d z=%d\n",
				p->left, p->right, p->pt_down, p->gs_down,
				p->x, p->y, p->z);
	}
}

static void olpc_process_packet_gspt(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;
	struct input_dev *pt = psmouse->dev;
	struct input_dev *gs = priv->gs;
	struct hgpk_packet_t pkt;

	hgpk_decode_packet(psmouse, &pkt);	

	olpc_check_fingerup(psmouse);
	if (olpc_fingerdown_hack(psmouse, pkt.x, pkt.y, pkt.gs_down, pkt.pt_down))
		return;
	if (olpc_big_delta_hack(psmouse, pkt.x, pkt.y, pkt.gs_down, pkt.pt_down))
		return;

	if (psmouse->packet[0] == OLPC_PKT_PT) {
		input_report_key(pt, BTN_LEFT, pkt.left);
		input_report_key(pt, BTN_RIGHT, pkt.right);
	} else if (psmouse->packet[0] == OLPC_PKT_GS) {
		input_report_key(pt, BTN_LEFT, pkt.left);
		input_report_key(pt, BTN_RIGHT, pkt.right);
		input_report_key(gs, BTN_LEFT, pkt.left);
		input_report_key(gs, BTN_RIGHT, pkt.right);
	}

	input_report_key(pt, BTN_TOUCH, pkt.pt_down);
	input_report_key(pt, BTN_TOOL_PEN, pkt.pt_down);
	input_report_key(gs, BTN_TOUCH, pkt.gs_down);
	input_report_key(gs, BTN_TOOL_FINGER, pkt.gs_down);

	input_report_abs(gs, ABS_PRESSURE, pkt.z);

	if (psmouse->packet[0] == OLPC_PKT_PT && pkt.pt_down) {
		input_report_abs(pt, ABS_X, pkt.x);
		input_report_abs(pt, ABS_Y, pkt.y);
	} else if (psmouse->packet[0] == OLPC_PKT_GS && pkt.gs_down) {
		input_report_abs(gs, ABS_X, pkt.x);
		input_report_abs(gs, ABS_Y, pkt.y);
	}

	input_sync(pt);
	input_sync(gs);

	if (priv->pending_mode == OLPC_GS &&
			psmouse->packet[0] == OLPC_PKT_PT && pkt.pt_down) {
		priv->pending_mode = 0;
		cancel_delayed_work(&priv->mode_switch);
	}

	if (psmouse->model != HGPK_MODEL_A) {
		int pending = 0;
		if (psmouse->packet[0] == OLPC_PKT_PT && !pkt.pt_down)
			pending = OLPC_GS;
		else if (psmouse->packet[0] == OLPC_PKT_GS && pkt.pt_down)
			pending = OLPC_PT;

		if (priv->current_mode == pending) {
			priv->pending_mode = 0;
			pending = priv->current_mode;
		}
		else if (priv->pending_mode != pending) {
			priv->pending_mode = pending;
			if (tpdebug)
				hgpk_warn(psmouse, "scheduling mode switch to %s.\n",
						pending == OLPC_GS ? "GS" : "PT");

			/*
			 * Apply a de-bounce when switching from PT to GS, to allow for
			 * spurious PT-up packets.
			 */
			if (priv->pending_mode == OLPC_GS)
				queue_delayed_work(kpsmoused_wq, &priv->mode_switch, msecs_to_jiffies(50));
			else
				queue_delayed_work(kpsmoused_wq, &priv->mode_switch, 0);
		}
	}
}

static psmouse_ret_t olpc_process_byte(struct psmouse *psmouse)
{
	if (hgpk_validate_byte(psmouse->packet, psmouse->pktcnt)) {
		hgpk_dbg(psmouse, "%s: (%d) %02x %02x %02x %02x %02x %02x\n",
				__func__, psmouse->pktcnt, psmouse->packet[0],
				psmouse->packet[1], psmouse->packet[2],
				psmouse->packet[3], psmouse->packet[4],
				psmouse->packet[5]);
		return PSMOUSE_BAD_DATA;
	}

	if (psmouse->pktcnt == 6) {
		olpc_process_packet_gspt(psmouse);
		return PSMOUSE_FULL_PACKET;
	}

	return PSMOUSE_GOOD_DATA;
}

static enum hgpk_model_t olpc_get_model(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param[4];

	/*
	 * Now try "E7 report".
	 */
	if (ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
	    ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
	    ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21))
		return -EIO;

	param[0] = param[1] = param[2] = 0xff;
	if (ps2_command(ps2dev, param, PSMOUSE_CMD_GETINFO))
		return -EIO;

	pr_debug("olpc.c(%d): E7 report: %2.2x %2.2x %2.2x",
		__LINE__, param[0], param[1], param[2]);


	/* HGPK signature: 0x67, 0x00, 0x<model> */
	if (param[0] != 0x67 || param[1] != 0x00)
		return -ENODEV;
	
	hgpk_info(psmouse, "OLPC touchpad revision 0x%x\n", param[2]);
	return param[2];
}

/*
 * Touchpad should be disabled before calling this!
 */
static int olpc_new_mode(struct psmouse *psmouse, int mode)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	struct olpc_data *priv = psmouse->private;
	unsigned char param;
	int ret;

	if (tpdebug)
		hgpk_warn(psmouse, "Switching to %d. [%lu]\n", mode, jiffies);

	if ((ret = ps2_command(ps2dev, &param, 0x01F2)))
		goto failed;
	if ((ret = ps2_command(ps2dev, &param, 0x01F2)))
		goto failed;
	if ((ret = ps2_command(ps2dev, &param, 0x01F2)))
		goto failed;

	switch (mode) {
	default:
		hgpk_warn(psmouse, "Invalid mode %d. Defaulting to OLPC_GS.\n", mode);
	case OLPC_GS:
		ret = ps2_command(ps2dev, NULL, 0xE6);
		break;
	case OLPC_PT:
		ret = ps2_command(ps2dev, NULL, 0xE7);
		break;
	}
	if (ret)
		goto failed;

	/* XXX: This is a bit hacky, make sure this isn't screwing stuff up. */
	psmouse->pktcnt = psmouse->out_of_sync = 0;
	psmouse->last = jiffies;
	psmouse->state = PSMOUSE_ACTIVATED;

	if ((ret = ps2_command(ps2dev, NULL, PSMOUSE_CMD_ENABLE)))
		goto failed;

	priv->current_mode = mode;
	priv->pending_mode = 0;
	if (tpdebug)
		hgpk_warn(psmouse, "Switched to mode %d successful.\n", mode);

failed:
	if (ret)
		hgpk_warn(psmouse, "Mode switch to %d failed! (%d) [%lu]\n", mode, ret, jiffies);
	return ret;
}

static int olpc_absolute_mode(struct psmouse *psmouse, int mode)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;

	/* Switch to 'Advanced mode.', four disables in a row. */
	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		return -1;
	
	return olpc_new_mode(psmouse, mode);
}

/*
 * olpc_poll() - poll the touchpad for current motion packet.
 * Used in resync.
 * Note: We can't poll, so always return failure.
 */
static int olpc_poll(struct psmouse *psmouse)
{
	return -1;
}

static int olpc_reconnect(struct psmouse *psmouse)
{
	if (olpc_board_at_least(olpc_board(0xb2)))
		if (psmouse->ps2dev.serio->dev.power.power_state.event != PM_EVENT_ON)
			return 0;

	psmouse_reset(psmouse);

	if (olpc_absolute_mode(psmouse, OLPC_GS)) {
		hgpk_err(psmouse, "Failed to reenable absolute mode.\n");
		return -1;
	}

	return 0;
}

static void olpc_disconnect(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;

	psmouse_reset(psmouse);
	input_unregister_device(priv->gs);
	kfree(priv);
}

static void olpc_mode_switch(struct work_struct *w)
{
	struct delayed_work *work = container_of(w, struct delayed_work, work);
	struct olpc_data *priv = container_of(work, struct olpc_data, mode_switch);
	struct psmouse *psmouse = priv->psmouse;
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	int pending_mode, ret;

	if (priv->pending_mode == priv->current_mode) {
		priv->pending_mode = 0;
		hgpk_dbg(psmouse, "In switch_mode, no target mode.\n");
		return;
	}

	if (tpdebug)
		hgpk_dbg(psmouse, "Disable for switch to %d. [%lu]\n", priv->pending_mode, jiffies);

	/* XXX: This is a bit hacky, make sure this isn't screwing stuff up. */
	psmouse->state = PSMOUSE_INITIALIZING;

	ret = ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE);
	if (ret) {
		/* XXX: if this ever fails, we need to do a full reset! */
		hgpk_warn(psmouse, "Disable failed for switch to %d. (%d) [%lu]\n", priv->pending_mode, ret, jiffies);
		return;
	}

	/*
	 * ALPS tells us that it may take up to 20msec for the disable to
	 * take effect; however, ps2_command() will wait up to 200msec for
	 * the ACK to come back (and I'm assuming that by the time the
	 * hardware sends back its ACK, it has stopped sending bytes).
	 */
	pending_mode = priv->pending_mode;

	if (olpc_new_mode(psmouse, priv->pending_mode))
		goto bad;

	/*
	 * Deal with a potential race condition.
	 *
	 * If there is a brief tap of a stylus or a fingernail that
	 * triggers a mode switch to PT mode, and the stylus/fingernail is
	 * lifted after the DISABLE above, but before we reenable in the new mode,
	 * then we can get stuck in PT mode.
	 */
	if (pending_mode == OLPC_PT) {
		priv->pending_mode = OLPC_GS;
		queue_delayed_work(kpsmoused_wq, &priv->mode_switch, msecs_to_jiffies(50));
	}

	return;

bad:
	hgpk_warn(psmouse, "Failure to switch modes, resetting device...\n");
	olpc_reconnect(psmouse);
}

int olpc_init(struct psmouse *psmouse)
{
	struct olpc_data *priv;
	struct input_dev *pt = psmouse->dev;
	struct input_dev *gs;

	priv = kzalloc(sizeof(struct olpc_data), GFP_KERNEL);
	gs = input_allocate_device();
	if (!priv || !gs)
		goto free_mem;

	psmouse->private = priv;
	priv->gs = gs;
	priv->psmouse = psmouse;

	psmouse_reset(psmouse);

	if (olpc_absolute_mode(psmouse, OLPC_GS)) {
		hgpk_err(psmouse, "Failed to enable absolute mode\n");
		goto free_mem;
	}

	/*
	 * Unset some of the default bits for things we don't have.
	 */
	pt->evbit[LONG(EV_REL)] &= ~BIT(EV_REL);
	pt->relbit[LONG(REL_X)] &= ~(BIT(REL_X) | BIT(REL_Y));
	pt->keybit[LONG(BTN_MIDDLE)] &= ~BIT(BTN_MIDDLE);

	pt->evbit[LONG(EV_KEY)] |= BIT(EV_KEY);
	pt->keybit[LONG(BTN_TOUCH)] |= BIT(BTN_TOUCH);
	pt->keybit[LONG(BTN_TOOL_PEN)] |= BIT(BTN_TOOL_PEN);
	pt->keybit[LONG(BTN_LEFT)] |= BIT(BTN_LEFT) | BIT(BTN_RIGHT);

	pt->evbit[LONG(EV_ABS)] |= BIT(EV_ABS);
	input_set_abs_params(pt, ABS_X, 2, 1000, 0, 0);
	input_set_abs_params(pt, ABS_Y, 0, 717, 0, 0);

	snprintf(priv->phys, sizeof(priv->phys),
		"%s/input1", psmouse->ps2dev.serio->phys);
	gs->phys = priv->phys;
	gs->name = "OLPC ALPS GlideSensor";
	gs->id.bustype = BUS_I8042;
	gs->id.vendor  = 0x0002;
	gs->id.product = PSMOUSE_OLPC;
	gs->id.version = psmouse->model;

	gs->evbit[LONG(EV_KEY)] |= BIT(EV_KEY);
	gs->keybit[LONG(BTN_TOUCH)] |= BIT(BTN_TOUCH);
	gs->keybit[LONG(BTN_TOOL_FINGER)] |= BIT(BTN_TOOL_FINGER);
	gs->keybit[LONG(BTN_LEFT)] |= BIT(BTN_LEFT) | BIT(BTN_RIGHT);

	/* bernie: argh -- needed for hal to see it as a mouse */
	gs->relbit[LONG(REL_X)] |= BIT(REL_X) | BIT(REL_Y);
	gs->evbit[LONG(EV_ABS)] |= BIT(EV_ABS);
	input_set_abs_params(gs, ABS_X, 350, 512, 0, 0);
	input_set_abs_params(gs, ABS_Y, 70, 325, 0, 0);
	/* bernie: argh -- needed for hal to see it as a mouse */
	/* input_set_abs_params(gs, ABS_PRESSURE, 0, 63, 0, 0); */

	if (input_register_device(gs)) {
		hgpk_err(psmouse, "Failed to register GlideSensor\n");
		goto unreg_gs;
	}

	psmouse->protocol_handler = olpc_process_byte;
	psmouse->poll = olpc_poll;
	psmouse->disconnect = olpc_disconnect;
	psmouse->reconnect = olpc_reconnect;
	psmouse->pktsize = 6;

	/* Disable the idle resync. */
	psmouse->resync_time = 0;
	/* Reset after a lot of bad bytes. */
	psmouse->resetafter = 1024;

	INIT_DELAYED_WORK(&priv->mode_switch, olpc_mode_switch);

	return 0;

unreg_gs:
	input_unregister_device(gs);
free_mem:
	if (gs)
		input_free_device(gs);
	if (priv)
		kfree(priv);
	return -1;
}

int olpc_detect(struct psmouse *psmouse, int set_properties)
{
	int version;

	version = olpc_get_model(psmouse);
	if (version < 0)
		return version;

	if (set_properties) {
		psmouse->vendor = "ALPS";
		psmouse->name = "PenTablet";
		psmouse->model = version;
	}
	return 0;
}
