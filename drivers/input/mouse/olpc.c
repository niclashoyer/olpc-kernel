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

static const struct olpc_model_info olpc_model_data[] = {
	{ { 0x67, 0x00, 0x0a }, 0 }, /* v1 in PT+GS mode. */
	{ { 0x67, 0x00, 0x14 }, 0 }, /* v2 in PT+GS mode. */
	{ { 0x67, 0x00, 0x28 }, 1 }, /* v3, single-mode. */
};

#define OLPC_PKT_SIM	0xeb
#define OLPC_PKT_PT	0xcf
#define OLPC_PKT_GS	0xff

/*
 * OLPC absolute Mode - simultaneous format
 *
 * byte 0:  1    1    1    0    1    0     1     1
 * byte 1:  0  gx6  gx5  gx4  gx3  gx2   gx1   gx0
 * byte 2:  0  gx10 gx9  gx8  gx7  px9   px8   px7
 * byte 3:  0  gy9  gy8  gy7    1    ? pt-dsw gs-dsw
 * byte 4:  0  gy6  gy5  gy4  gy3  gy2   gy1   gy0
 * byte 5:  0  gz6  gz5  gz4  gz3  gz2   gz1   gz0
 * byte 6:  0  py9  py8  py7    1    ?   swr   swl
 * byte 7:  0  py6  py5  py4  py3  py2   py1   py0
 * byte 8:  0  px6  px5  px4  px3  px2   px1   px0
 *
 * ?'s are not defined in the protocol spec, may vary between models.
 *
 * gx/gy/gz is for the GlideSensor.
 * px/py is for the PenTablet sensor.
 *
 * swr/swl are the left/right buttons.
 *
 * pt-dsw/gs-dsw indicate that the pt/gs sensor is detecting a
 * pen/finger and is thus sending data this packet.
 */

static void olpc_process_packet(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;
	unsigned char *packet = psmouse->packet;
	struct input_dev *dev = psmouse->dev;
	struct input_dev *dev2 = priv->dev2;
	int px, py, gx, gy, gz, gs_down, pt_down, left, right;

	left = packet[6] & 1;
	right = packet[6] & 2;
	gx = packet[1] | ((packet[2] & 0x78) << (7 - 3));
	gy = packet[4] | ((packet[3] & 0x70) << (7 - 4));
	gz = packet[5];
	px = packet[8] | ((packet[2] & 0x7) << 7);
	py = packet[7] | ((packet[6] & 0x70) << (7 - 4));

	pt_down = packet[3] & 1;
	gs_down = packet[3] & 2;

	input_report_key(dev, BTN_LEFT, left);
	input_report_key(dev2, BTN_LEFT, left);
	input_report_key(dev, BTN_RIGHT, right);
	input_report_key(dev2, BTN_RIGHT, right);

	input_report_key(dev, BTN_TOUCH, pt_down);
	input_report_key(dev, BTN_TOOL_PEN, pt_down);
	input_report_key(dev2, BTN_TOUCH, gs_down);
	input_report_key(dev2, BTN_TOOL_FINGER, gs_down);

	if (gs_down) {
		input_report_abs(dev2, ABS_X, gx);
		input_report_abs(dev2, ABS_Y, gy);
	}
	input_report_abs(dev2, ABS_PRESSURE, gz);

	if (pt_down) {
		input_report_abs(dev, ABS_X, px);
		input_report_abs(dev, ABS_Y, py);
	}

	input_sync(dev);
	input_sync(dev2);
}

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

static void olpc_process_pt_packet(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;
	unsigned char *packet = psmouse->packet;
	struct input_dev *dev = psmouse->dev;
	struct input_dev *dev2 = priv->dev2;
	int x, y, z, gs_down, pt_down, left, right;

	left = packet[3] & 1;
	right = packet[3] & 2;
	x = packet[1] | ((packet[2] & 0x78) << (7 - 3));
	y = packet[4] | ((packet[3] & 0x70) << (7 - 4));
	z = packet[5];

	pt_down = packet[2] & 2;
	gs_down = packet[2] & 1;

	if (tpdebug) {
		printk(KERN_DEBUG "%s %02x %02x %02x %02x %02x %02x\n",
		       __func__, psmouse->packet[0], psmouse->packet[1],
		       psmouse->packet[2], psmouse->packet[3], psmouse->packet[4],
		       psmouse->packet[5]);
		printk(KERN_DEBUG "l=%d r=%d p=%d g=%d x=%d y=%d z=%d\n",
		       left, right, pt_down, gs_down, x, y, z);
	}

	input_report_key(dev, BTN_LEFT, left);
	input_report_key(dev2, BTN_LEFT, left);
	input_report_key(dev, BTN_RIGHT, right);
	input_report_key(dev2, BTN_RIGHT, right);

	input_report_key(dev, BTN_TOUCH, pt_down);
	input_report_key(dev, BTN_TOOL_PEN, pt_down);
	input_report_key(dev2, BTN_TOUCH, gs_down);
	input_report_key(dev2, BTN_TOOL_FINGER, gs_down);

	input_report_abs(dev2, ABS_PRESSURE, z);

	if (pt_down) {
		input_report_abs(dev, ABS_X, x);
		input_report_abs(dev, ABS_Y, y);
	}

	input_sync(dev);
	input_sync(dev2);
}

static void olpc_process_gs_packet(struct psmouse *psmouse)
{
	struct olpc_data *priv = psmouse->private;
	unsigned char *packet = psmouse->packet;
	struct input_dev *dev = psmouse->dev;
	struct input_dev *dev2 = priv->dev2;
	int x, y, z, gs_down, pt_down, left, right;

	left = packet[3] & 1;
	right = packet[3] & 2;
	x = packet[1] | ((packet[2] & 0x78) << (7 - 3));
	y = packet[4] | ((packet[3] & 0x70) << (7 - 4));
	z = packet[5];

	gs_down = packet[2] & 2;
	pt_down = packet[2] & 1;

	if (tpdebug) {
		printk(KERN_DEBUG "%s %02x %02x %02x %02x %02x %02x\n",
		       __func__, psmouse->packet[0], psmouse->packet[1],
		       psmouse->packet[2], psmouse->packet[3], psmouse->packet[4],
		       psmouse->packet[5]);
		printk(KERN_DEBUG "l=%d r=%d p=%d g=%d x=%d y=%d z=%d\n",
		       left, right, pt_down, gs_down, x, y, z);
	}

	input_report_key(dev, BTN_LEFT, left);
	input_report_key(dev2, BTN_LEFT, left);
	input_report_key(dev, BTN_RIGHT, right);
	input_report_key(dev2, BTN_RIGHT, right);

	input_report_key(dev, BTN_TOUCH, pt_down);
	input_report_key(dev, BTN_TOOL_PEN, pt_down);
	input_report_key(dev2, BTN_TOUCH, gs_down);
	input_report_key(dev2, BTN_TOOL_FINGER, gs_down);

	input_report_abs(dev2, ABS_PRESSURE, z);

	if (gs_down) {
		input_report_abs(dev2, ABS_X, x);
		input_report_abs(dev2, ABS_Y, y);
	}

	input_sync(dev);
	input_sync(dev2);
}

static psmouse_ret_t olpc_process_byte(struct psmouse *psmouse)
{
	psmouse_ret_t ret = PSMOUSE_BAD_DATA;

	if (psmouse->packet[0] != OLPC_PKT_SIM &&
	    psmouse->packet[0] != OLPC_PKT_PT &&
	    psmouse->packet[0] != OLPC_PKT_GS)
		goto out;

	/* Bytes 2 - 9 should have 0 in the highest bit */
	if (psmouse->pktcnt >= 2 && psmouse->pktcnt <= 9 &&
			(psmouse->packet[psmouse->pktcnt - 1] & 0x80))
		goto out;

	/*
	 * For simultaneous mode, bytes 4 and 7 should have 1 in the 4th bit,
	 * and the high bit unset.
	 */
	if (psmouse->packet[0] == OLPC_PKT_SIM &&
	    (psmouse->pktcnt == 4 || psmouse->pktcnt == 7) &&
	    ((psmouse->packet[psmouse->pktcnt - 1] & 0x88) != 8))
		goto out;

	/*
	 * For single mode, byte 4 should have bit 3 set and bit 2 clear
	 */
	if (psmouse->packet[0] != OLPC_PKT_SIM &&
	    psmouse->pktcnt == 4 &&
	    ((psmouse->packet[psmouse->pktcnt - 1] & 0xc) != 0x8))
		goto out;

	if (psmouse->packet[0] == OLPC_PKT_PT &&
	    psmouse->pktcnt == 6) {
		olpc_process_pt_packet(psmouse);
		ret = PSMOUSE_FULL_PACKET;
		goto out;
	} else if (psmouse->packet[0] == OLPC_PKT_GS &&
		   psmouse->pktcnt == 6) {
		olpc_process_gs_packet(psmouse);
		ret = PSMOUSE_FULL_PACKET;
		goto out;
	} else if (psmouse->pktcnt == 9) {
		olpc_process_packet(psmouse);

		ret = PSMOUSE_FULL_PACKET;
		goto out;
	}

	ret = PSMOUSE_GOOD_DATA;
out:
	if (ret != PSMOUSE_GOOD_DATA)
		dev_dbg(psmouse->dev->cdev.dev, "olpc.c(%d): ret: %d, len: %u,"
			"data: %2.2x %2.2x %2.2x %2.2x %2.2x %2.2x %2.2x %2.2x %2.2x",
			__LINE__, ret, psmouse->pktcnt,
			psmouse->packet[0], psmouse->packet[1],
			psmouse->packet[2], psmouse->packet[3],
			psmouse->packet[4], psmouse->packet[5],
			psmouse->packet[6], psmouse->packet[7],
			psmouse->packet[8]);
	return ret;
}

static const struct olpc_model_info *olpc_get_model(struct psmouse *psmouse)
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

static int olpc_absolute_mode(struct psmouse *psmouse)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param;

	/* Switch to 'Advanced mode.', four disables in a row. */
	if (ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
	    ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
	    ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE) ||
	    ps2_command(ps2dev, NULL, PSMOUSE_CMD_DISABLE))
		return -1;

	/*
	 * Switch to simultaneous mode, F2 (GETID) three times with no
	 * arguments or reply, followed by SETRES with an argument of 2.
	 */
	ps2_command(ps2dev, NULL, 0xF2);
	ps2_command(ps2dev, NULL, 0xF2);
	ps2_command(ps2dev, NULL, 0xF2);
	switch(tpmode) {
	default:
		printk(KERN_WARNING "Invalid tpmode %d. Default to simultaneous mode\n", tpmode);
	case 0: /* Dual mode */
		param = 0x02;
		ps2_command(ps2dev, &param, PSMOUSE_CMD_SETRES);
		ps2_command(ps2dev, NULL, PSMOUSE_CMD_ENABLE);
		break;
	case 1: /* GS only */
		ps2_command(ps2dev, NULL, 0xe6);
		break;
	case 2: /* PT only */
		ps2_command(ps2dev, NULL, 0xe7);
		break;
	}
	param = 100;
	ps2_command(ps2dev, &param, PSMOUSE_CMD_SETRES);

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

	if (olpc_absolute_mode(psmouse)) {
		printk(KERN_ERR "olpc.c: Failed to reenable absolute mode.\n");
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

	if (!tpmode && (priv->i->flags & 1)) {
		/* Can't do dual-mode on newest device; use GS mode to start */
		tpmode = 1;
	}
	if (olpc_absolute_mode(psmouse)) {
		printk(KERN_ERR "olpc.c: Failed to enable absolute mode\n");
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

	if (input_register_device(dev2))
		goto init_fail;

	psmouse->protocol_handler = olpc_process_byte;
	psmouse->poll = olpc_poll;
	psmouse->disconnect = olpc_disconnect;
	psmouse->reconnect = olpc_reconnect;
	psmouse->pktsize = 9;

	/* Disable the idle resync. */
	psmouse->resync_time = 0;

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

