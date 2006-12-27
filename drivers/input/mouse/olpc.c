/*
 * OLPC touchpad PS/2 mouse driver
 *
 * Copyright (c) 2006 One Laptop Per Child, inc.
 * Author Zephaniah E. Hull.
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
 * as a tablet, and the center 1/3rd also usable as a touchpad.
 *
 * The device has simultaneous reporting, so that both can be used at once.
 *
 * The PT+GS protocol is similar to the base ALPS protocol, in that the
 * GS data is where the ALPS parser would expect to find it, however
 * there are several additional bytes, the button bits are in a
 * different byte, and the bits used for finger and gesture indication
 * are replaced by two bits which indicate if it is reporting PT or GS
 * coordinate data in that packet.
 */

#include <linux/input.h>
#include <linux/serio.h>
#include <linux/libps2.h>

#include "psmouse.h"
#include "olpc.h"
static int tpmode = 0;
module_param(tpmode, int, 0644);

static int tpdebug;
module_param(tpdebug, int, 0644);

#define OLPC_GS		1	/* The GS sensor. */
#define OLPC_PT		2	/* The PT sensor. */

static struct olpc_model_info olpc_model_data[] = {
	{ { 0x67, 0x00, 0x0a }, OLPC_GS | OLPC_PT }, /* 1st gen. */
	{ { 0x67, 0x00, 0x14 }, OLPC_GS }, /* 2nd gen. */
	{ { 0x67, 0x00, 0x28 }, OLPC_GS | OLPC_PT }, /* 3nd gen. */
};

#define OLPC_PKT_PT	0xcf
#define OLPC_PKT_GS	0xff

static int olpc_absolute_mode(struct psmouse *psmouse, int mode);

/*
 * OLPC absolute Mode - single-mode format
 *
 * byte 0:      1    1    0    0    1    1     1     1
 * byte 1:      0   x6   x5   x4   x3   x2    x1    x0
 * byte 2(PT):  0    0   x9   x8   x7    ? pt-dsw gs-dsw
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

static void olpc_process_packet_gspt(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;
	unsigned char *packet = psmouse->packet;
	struct input_dev *dev = psmouse->dev;
	struct input_dev *dev2 = priv->dev2;
	int x, y, z, gs_down = 0, pt_down = 0, left, right;

	left = packet[3] & 1;
	right = packet[3] & 2;
	x = packet[1] | ((packet[2] & 0x78) << (7 - 3));
	y = packet[4] | ((packet[3] & 0x70) << (7 - 4));
	z = packet[5];

	if (psmouse->packet[0] == OLPC_PKT_GS) {
		pt_down = !!(packet[2] & 1);
		gs_down = !!(packet[2] & 2);
	} else if (psmouse->packet[0] == OLPC_PKT_PT) {
		gs_down = !!(packet[2] & 1);
		pt_down = !!(packet[2] & 2);
	}

	if (tpdebug) {
		printk(KERN_DEBUG "%s %02x %02x %02x %02x %02x %02x\n",
		       __FUNCTION__, psmouse->packet[0], psmouse->packet[1],
		       psmouse->packet[2], psmouse->packet[3], psmouse->packet[4],
		       psmouse->packet[5]);
		printk(KERN_DEBUG "l=%d r=%d p=%d g=%d x=%d y=%d z=%d\n",
		       left, right, pt_down, gs_down, x, y, z);
	}

	if (psmouse->packet[0] == OLPC_PKT_PT) {
		input_report_key(dev, BTN_LEFT, left);
		input_report_key(dev, BTN_RIGHT, right);
	} else if (psmouse->packet[0] == OLPC_PKT_GS) {
		input_report_key(dev, BTN_LEFT, left);
		input_report_key(dev, BTN_RIGHT, right);
		input_report_key(dev2, BTN_LEFT, left);
		input_report_key(dev2, BTN_RIGHT, right);
	}

	input_report_key(dev, BTN_TOUCH, pt_down);
	input_report_key(dev, BTN_TOOL_PEN, pt_down);
	input_report_key(dev2, BTN_TOUCH, gs_down);
	input_report_key(dev2, BTN_TOOL_FINGER, gs_down);

	input_report_abs(dev2, ABS_PRESSURE, z);

	if (psmouse->packet[0] == OLPC_PKT_PT && pt_down) {
		input_report_abs(dev, ABS_X, x);
		input_report_abs(dev, ABS_Y, y);
	} else if (psmouse->packet[0] == OLPC_PKT_GS && gs_down) {
		input_report_abs(dev2, ABS_X, x);
		input_report_abs(dev2, ABS_Y, y);
	}

	input_sync(dev);
	input_sync(dev2);

	if (!priv->pending_mode)
		goto switch_mode;

	if (priv->pending_mode == OLPC_GS && pt_down) {
		priv->pending_mode = 0;
		cancel_delayed_work(&priv->modeswitch_work_0);
	}

	return;

switch_mode:
	if (priv->i->flags & OLPC_PT && priv->i->flags & OLPC_GS) {
		if (psmouse->packet[0] == OLPC_PKT_PT && !pt_down) {
			printk(KERN_WARNING "Scheduling switch to GS.\n");
			priv->pending_mode = OLPC_GS;
			queue_work(kpsmoused_wq, &priv->modeswitch_work_0);
		} else if (psmouse->packet[0] == OLPC_PKT_GS && pt_down) {
			printk(KERN_WARNING "Scheduling switch to PT.\n");
			priv->pending_mode = OLPC_PT;
			queue_work(kpsmoused_wq, &priv->modeswitch_work_0);
		}
	}
}

static psmouse_ret_t olpc_process_byte(struct psmouse *psmouse)
{
	psmouse_ret_t ret = PSMOUSE_BAD_DATA;

	if (psmouse->packet[0] != OLPC_PKT_PT &&
	    psmouse->packet[0] != OLPC_PKT_GS)
		goto out;

	/* Bytes 2 - 6 should have 0 in the highest bit */
	if (psmouse->pktcnt >= 2 && psmouse->pktcnt <= 6 &&
			(psmouse->packet[psmouse->pktcnt - 1] & 0x80))
		goto out;

	if (psmouse->pktcnt == 6) {
		olpc_process_packet_gspt(psmouse);
		ret = PSMOUSE_FULL_PACKET;
		goto out;
	}

	ret = PSMOUSE_GOOD_DATA;
out:
	if (ret != PSMOUSE_GOOD_DATA && ret != PSMOUSE_FULL_PACKET)
		printk(KERN_DEBUG "%s: (%d) %02x %02x %02x %02x %02x %02x\n",
		       __FUNCTION__, psmouse->pktcnt, psmouse->packet[0],
			   psmouse->packet[1], psmouse->packet[2],
			   psmouse->packet[3], psmouse->packet[4],
		       psmouse->packet[5]);
	return ret;
}

static struct olpc_model_info *olpc_get_model(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param[4];
	int i;

	/*
	 * Now try "E7 report". Allowed responses are in
	 * olpc_model_data[].signature
	 */
	if (ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
	    ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21) ||
	    ps2_command(ps2dev,  NULL, PSMOUSE_CMD_SETSCALE21))
		return NULL;

	param[0] = param[1] = param[2] = 0xff;
	if (ps2_command(ps2dev, param, PSMOUSE_CMD_GETINFO))
		return NULL;

	pr_debug("olpc.c(%d): E7 report: %2.2x %2.2x %2.2x",
		__LINE__, param[0], param[1], param[2]);

	for (i = 0; i < ARRAY_SIZE(olpc_model_data); i++)
		if (!memcmp(param, olpc_model_data[i].signature,
				sizeof(olpc_model_data[i].signature)))
			return olpc_model_data + i;

	return NULL;
}

static int olpc_find_mode (struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;
	int mode;

	if (tpmode < -1 || tpmode > 4)
		return -1;

	if (tpmode)
		priv->i->flags = tpmode;

	mode = priv->i->flags;

	if (mode & OLPC_GS) {
		priv->initial = OLPC_GS;
	} else if (mode & OLPC_PT) {
		priv->initial = OLPC_PT;
	} else
		return -1;

	return priv->initial;
}

static int olpc_absolute_mode(struct psmouse *psmouse, int mode)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param;

	/* Switch to 'Advanced mode.', four disables in a row. */
	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
			ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		return -1;

	if (ps2_command(ps2dev, &param, 0x01F2))
		return -3;
	if (ps2_command(ps2dev, &param, 0x01F2))
		return -4;
	if (ps2_command(ps2dev, &param, 0x01F2))
		return -5;

	switch(mode) {
	default:
		printk(KERN_WARNING __FILE__ ": Invalid tpmode %d. Default to GS mode\n", tpmode);
	case OLPC_GS: /* GS only */
		if (ps2_command(ps2dev, NULL, 0xE6))
			return -8;
		break;
	case OLPC_PT: /* PT only */
		if (ps2_command(ps2dev, NULL, 0xE7))
			return -9;
		break;
	}

	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_ENABLE))
		return -10;

	return 0;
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
	struct olpc_data *priv = psmouse->private;

	psmouse_reset(psmouse);

	if (!(priv->i = olpc_get_model(psmouse)))
		return -1;

	if (olpc_find_mode (psmouse) < 0)
		return -1;

	if (olpc_absolute_mode(psmouse, priv->initial)) {
		printk(KERN_ERR __FILE__ ": Failed to reenable absolute mode.\n");
		return -1;
	}

	return 0;
}

static void olpc_disconnect(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;

	psmouse_reset(psmouse);
	input_unregister_device(priv->dev2);
	kfree(priv);
}

static void olpc_switch_mode_0 (void *p)
{
	struct psmouse *psmouse = p;
	struct olpc_data *priv = psmouse->private;
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	int pending_mode, ret, count;
	unsigned char param[3];

	pending_mode = priv->pending_mode;
	if (!pending_mode) {
		printk (KERN_WARNING __FILE__ ": In switch_mode, no target mode.\n");
		return;
	}
	if (pending_mode == priv->current_mode && 0) {
		printk (KERN_WARNING __FILE__ ": In switch_mode, pending == current.\n");
		return;
	}

	if (tpdebug)
		printk(KERN_WARNING __FILE__ ": Disable for switch to %d. [%lu]\n", pending_mode, jiffies);

	/* XXX: This is a bit hacky, make sure this isn't screwing stuff up. */
	psmouse->state = PSMOUSE_INITIALIZING;

	ret = ps2_command(ps2dev, NULL, 0xF5);
	if (ret) {
		/* XXX: if this ever fails, we need to do a full reset! */
		printk(KERN_WARNING __FILE__ ": Disable failed for switch to %d. (%d) [%lu]\n", pending_mode, ret, jiffies);
		return;
	}

	/* Wait 20ms, then continue. */
	queue_delayed_work(kpsmoused_wq, &priv->modeswitch_work_1, HZ/10);
}

static void olpc_switch_mode_1 (void *p)
{
	struct psmouse *psmouse = p;
	struct olpc_data *priv = psmouse->private;
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param[3];
	int ret = 0, pending_mode, count;

	pending_mode = priv->pending_mode;
	if (!pending_mode) {
		printk (KERN_WARNING __FILE__ ": In switch_mode, no target mode.\n");
		return;
	}
	if (pending_mode == priv->current_mode && 0) {
		printk (KERN_WARNING __FILE__ ": In switch_mode, pending == current.\n");
		return;
	}

	if (tpdebug)
		printk(KERN_WARNING __FILE__ ": Switching to %d. [%lu]\n", pending_mode, jiffies);

	if (ps2_command(ps2dev, param, 0x01F2)) {
		ret = 3;
		goto bad;
	}
	if (ps2_command(ps2dev, param, 0x01F2)) {
		ret = 4;
		goto bad;
	}
	if (ps2_command(ps2dev, param, 0x01F2)) {
		ret = 5;
		goto bad;
	}

	switch(pending_mode) {
	default:
		printk(KERN_WARNING __FILE__ ": Invalid tpmode %d. Default to simultaneous mode\n", tpmode);
	case OLPC_GS: /* GS only */
		if (ps2_command(ps2dev, NULL, 0xE6)) {
			ret = -20;
			goto bad;
		}
		break;
	case OLPC_PT: /* PT only */
		if (ps2_command(ps2dev, NULL, 0xE7)) {
			ret = -30;
			goto bad;
		}
		break;
	}

	count = 0;
	while (count++ < 5) {
		/* XXX: This is a bit hacky, make sure this isn't screwing stuff up. */
		psmouse->pktcnt = psmouse->out_of_sync = 0;
		psmouse->last = jiffies;
		psmouse->state = PSMOUSE_ACTIVATED;

		ret = ps2_sendbyte(ps2dev, 0xF4, 500);
		if (!ret) {
			break;
		} else if (tpdebug) {
			printk(KERN_WARNING __FILE__ ": Enable failed for switch to %d. (%d) [%lu]\n", pending_mode, ret, jiffies);
		}
		ps2_command(ps2dev, param, 0x03E9);
	}

	if (tpdebug)
		printk(KERN_WARNING __FILE__ ": Switched to %d: %d.\n", pending_mode, ret);

	if (!ret)
		priv->current_mode = pending_mode;
	priv->pending_mode = 0;

	return;

bad:
	printk(KERN_WARNING __FILE__ ": Failure in switching to %d. (%d)  Retrying..\n", pending_mode, ret);
	/* Delay, restart. */
	queue_delayed_work(kpsmoused_wq, &priv->modeswitch_work_1, HZ/10);
}

int olpc_init(struct psmouse *psmouse)
{
	struct olpc_data *priv;
	struct input_dev *dev = psmouse->dev;
	struct input_dev *dev2;

	priv = kzalloc(sizeof(struct olpc_data), GFP_KERNEL);
	dev2 = input_allocate_device();
	if (!priv || !dev2)
		goto init_fail;

	psmouse->private = priv;
	priv->dev2 = dev2;

	if (!(priv->i = olpc_get_model(psmouse)))
		goto init_fail;

	if (olpc_find_mode (psmouse) < 0) {
		printk(KERN_ERR __FILE__ ": Failed to identify proper mode\n");
		goto init_fail;
	}

	if (olpc_absolute_mode(psmouse, priv->initial)) {
		printk(KERN_ERR __FILE__ ": Failed to enable absolute mode\n");
		goto init_fail;
	}

	/*
	 * Unset some of the default bits for things we don't have.
	 */
	dev->evbit[LONG(EV_REL)] &= ~BIT(EV_REL);
	dev->relbit[LONG(REL_X)] &= ~(BIT(REL_X) | BIT(REL_Y));
	dev->keybit[LONG(BTN_MIDDLE)] &= ~BIT(BTN_MIDDLE);

	dev->evbit[LONG(EV_KEY)] |= BIT(EV_KEY);
	dev->keybit[LONG(BTN_TOUCH)] |= BIT(BTN_TOUCH);
	dev->keybit[LONG(BTN_TOOL_PEN)] |= BIT(BTN_TOOL_PEN);
	dev->keybit[LONG(BTN_LEFT)] |= BIT(BTN_LEFT) | BIT(BTN_RIGHT);

	dev->evbit[LONG(EV_ABS)] |= BIT(EV_ABS);
	input_set_abs_params(dev, ABS_X, 42, 980, 0, 0);
	input_set_abs_params(dev, ABS_Y, 32, 1023, 0, 0);

	snprintf(priv->phys, sizeof(priv->phys),
		"%s/input1", psmouse->ps2dev.serio->phys);
	dev2->phys = priv->phys;
	dev2->name = "OLPC ALPS GlideSensor";
	dev2->id.bustype = BUS_I8042;
	dev2->id.vendor  = 0x0002;
	dev2->id.product = PSMOUSE_OLPC;
	dev2->id.version = 0x0000;

	dev2->evbit[LONG(EV_KEY)] |= BIT(EV_KEY);
	dev2->keybit[LONG(BTN_TOUCH)] |= BIT(BTN_TOUCH);
	dev2->keybit[LONG(BTN_TOOL_FINGER)] |= BIT(BTN_TOOL_FINGER);
	dev2->keybit[LONG(BTN_LEFT)] |= BIT(BTN_LEFT) | BIT(BTN_RIGHT);

	dev2->evbit[LONG(EV_ABS)] |= BIT(EV_ABS);
	input_set_abs_params(dev2, ABS_X, 350, 512, 0, 0);
	input_set_abs_params(dev2, ABS_Y, 70, 325, 0, 0);
	input_set_abs_params(dev2, ABS_PRESSURE, 0, 63, 0, 0);

	if (input_register_device(dev2)) {
		printk(KERN_ERR __FILE__ ": Failed to register GlideSensor\n");
		goto init_fail;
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

	INIT_WORK(&priv->modeswitch_work_0, olpc_switch_mode_0, psmouse);
	INIT_WORK(&priv->modeswitch_work_1, olpc_switch_mode_1, psmouse);

	return 0;

init_fail:
	input_free_device(dev2);
	kfree(priv);
	return -1;
}

int olpc_detect(struct psmouse *psmouse, int set_properties)
{
	if (!olpc_get_model(psmouse))
		return -1;

	if (set_properties) {
		psmouse->vendor = "ALPS";
		psmouse->name = "PenTablet";
		psmouse->model = 0;
	}
	return 0;
}

