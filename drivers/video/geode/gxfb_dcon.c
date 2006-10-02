/*
 *  Mainly by David Woodhouse, somewhat modified by Jordan Crouse
 *  
 * Jordan's work is copyright (C) 2006 Advanced Micro Devices, Inc.
 *
 * This program is free software.  You can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation: either version 1 or
 * (at your option) any later version.
 */


#include <linux/kernel.h>
#include <linux/fb.h>
#include "geodefb.h"
#include <linux/i2c.h>
#include <linux/platform_device.h>
#include <linux/i2c-id.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <asm/uaccess.h>
#include <asm/tsc.h>

#include "gxfb_dcon.h"

/* Module definitions */

int resumeline = 905;
module_param(resumeline, int, 0444);

static int noinit;
module_param(noinit, int, 0444);

/* ioctl() defines */

#define DCONIOC_SOURCE		_IOW('d', 0, int)
#define DCONIOC_OUTPUT		_IOW('d', 1, int)
#define DCONIOC_SETREG		_IOW('d', 2, int)
#define DCONIOC_DUMPREG		_IOW('d', 3, int)
#define DCONIOC_GETREG		_IOW('d', 4, int)
#define DCONIOC_SETBL           _IOW('d', 5, int)
#define DCONIOC_GETBL           _IOW('d', 6, int)

/* I2C structures */

static struct i2c_driver dcon_driver;
static struct i2c_client *dcon_client;

/* Platform devices */
static struct platform_device *dcon_bl_dev;

/* Base address of the GPIO registers */
static unsigned long gpio_base;

/* Current source */
static int dcon_source = DCON_SOURCE_CPU;

/* Current output type */
static int dcon_output = DCON_OUTPUT_COLOR;

/* Shadow register for the DCON_REG_MODE register */
static unsigned short dcon_disp_mode;

/* Variables used during switches */
int dcon_waiting;

static DECLARE_WAIT_QUEUE_HEAD(dcon_mode_wq);
extern unsigned long gxfb_dc_regs;

extern int gxfb_powerdown(struct fb_info *info);
extern int gxfb_powerup(struct fb_info *info);


#define dcon_write(reg,val) i2c_smbus_write_word_data(dcon_client,reg,val)
#define dcon_read(reg) i2c_smbus_read_word_data(dcon_client,reg)

/* ===== API functions - these are called by a variety of users ==== */

static int gxfb_bl_val = -1;

/* To cut down on SMBUS, we assume that getbl and setbl are the only entities that change the BL,
   so we shadow the variable
*/

int gxfb_dcon_getbl(void) {

  if (dcon_client == NULL)
    return 0;

  if (gxfb_bl_val == -1)
	  gxfb_bl_val = dcon_read(DCON_REG_BRIGHT) & 0x0F;

  return (dcon_disp_mode & MODE_BL_ENABLE) ? gxfb_bl_val : 0;
}

void gxfb_dcon_setbl(int level) {

  if (dcon_client == NULL)
    return;

  if (level == 0) {
	  if ((dcon_disp_mode & MODE_BL_ENABLE)) {
		  dcon_disp_mode &= ~MODE_BL_ENABLE;
		  dcon_write(DCON_REG_MODE, dcon_disp_mode);
	  }

	  return;
  }

  if (!(dcon_disp_mode & MODE_BL_ENABLE)) {
	  dcon_disp_mode |= MODE_BL_ENABLE;
	  dcon_write(DCON_REG_MODE, dcon_disp_mode);
  }

  gxfb_bl_val = level & 0x0F;
  dcon_write(DCON_REG_BRIGHT, gxfb_bl_val);
}

EXPORT_SYMBOL(gxfb_dcon_getbl);
EXPORT_SYMBOL(gxfb_dcon_setbl);

static int dcon_set_source(struct fb_info *info, int arg)
{
	struct geodefb_par *par = info->par;

	if (dcon_source == arg)
		return 0;

	dcon_source = arg;

	if (arg == DCON_SOURCE_CPU) {
		unsigned long timeo = jiffies + (10 * HZ);
		unsigned long scanline1, scanline2;

		/* Power up the graphics engine */
		gxfb_powerup(info);

		/* Wait for up to a second for our output to coincide with
		   DCON's */

		while (time_before(jiffies, timeo)) {
			unsigned long dconblnk =
				(inl(gpio_base + GPIOx_READ_BACK) >> 12) & 1;
			scanline1 =
				readl((void __iomem *)(gxfb_dc_regs + 0x6c));
			scanline1 >>= 16;
			scanline1 &= 0x7ff;

			if (!dconblnk && scanline1 >= resumeline &&
			    scanline1 <= (resumeline+2))
				goto ready;

#if 0
			if (!dconblnk)
				printk("Not ready. blnk %ld, line %ld\n",
				       dconblnk, scanline1);
#endif
		}

		printk("Wait for VGA ready timed out\n");
ready:
		outl(1<<11, gpio_base + GPIOx_OUT_VAL);
		scanline2 = readl((void __iomem *)(gxfb_dc_regs + 0x6c));
		scanline2 >>= 16;
		scanline2 &= 0x7ff;
		printk("Re-enabled between %ld and %ld\n",
				scanline1, scanline2);

	} else {
		int t;
		DECLARE_WAITQUEUE(wait, current);

		add_wait_queue(&dcon_mode_wq, &wait);
		set_current_state(TASK_UNINTERRUPTIBLE);
		dcon_waiting = 1;

		/* Clear GPIO11 (DCONLOAD) - this implies that the DCON is in 
		   control */

		outl(1 << (11 + 16), gpio_base + GPIOx_OUT_VAL);
		
		t = schedule_timeout(HZ/2);
		remove_wait_queue(&dcon_mode_wq, &wait);
		set_current_state(TASK_RUNNING);

		if (dcon_waiting) {
			printk("Timeout entering DCON mode\n");

			/* Re-enable GPIO11 - we never gave up control */
			outl(1 << 11, gpio_base + GPIOx_OUT_VAL);

			return -1;
		}

		/* Turn off the graphics engine completely */
		gxfb_powerdown(info);
	}

	return 0;
}

static int dcon_set_output(struct fb_info *info, int arg)
{
	if (dcon_output == arg)
		return 0;

	dcon_output = arg;

	if (arg == DCON_OUTPUT_MONO) {
		dcon_disp_mode &= ~(MODE_CSWIZZLE | MODE_COL_AA);
		dcon_disp_mode |= MODE_MONO_LUMA;
	}
	else {
		dcon_disp_mode &= ~(MODE_MONO_LUMA);
		dcon_disp_mode |= (MODE_CSWIZZLE | MODE_COL_AA);
	}

	i2c_smbus_write_word_data(dcon_client, DCON_REG_MODE, dcon_disp_mode);

	return 0;
}

static int gxfb_dcon_ioctl(struct fb_info *info, unsigned int cmd,
			   unsigned long arg)
{
	int karg;
	int ret = 0;
	unsigned short reg, val;

	switch (cmd) {
	case DCONIOC_SOURCE:
		if (get_user(karg, (int __user *)arg))
			return -EFAULT;

		if (karg > 1 || karg < -1)
			return -EINVAL;

		if (karg > -1)
			ret = dcon_set_source(info, karg);

		if (ret) 
			karg = -1;
		else
			karg = dcon_source;

		ret = 0;
		break;

	case DCONIOC_OUTPUT:
		if (get_user(karg, (int __user *)arg))
			return -EFAULT;

		if (karg > 1 || karg < -1)
			return -EINVAL;

		if (karg > -1)
			ret = dcon_set_output(info, karg);

		if (ret) 
			return ret;

		karg = dcon_output;
		break;

	case DCONIOC_SETREG:
		if (get_user(karg, (int __user *)arg))
			return -EFAULT;
		reg = karg >> 16;
		val = karg & 0xffff;

		if (reg >= 128)
			return -EINVAL;

		i2c_smbus_write_word_data(dcon_client, reg, val);
		karg = 0;
		break;

	case DCONIOC_GETREG:
		if (get_user(karg, (int __user *)arg))
			return -EFAULT;

		if (karg >= 128)
			return -EINVAL;

		karg = i2c_smbus_read_word_data(dcon_client, karg);
		break;

	case DCONIOC_DUMPREG:
		for (reg = 0; reg < 11; reg++) {
			val = i2c_smbus_read_word_data(dcon_client, reg);
			printk("Reg %d: 0x%x\n", reg, val);
		}
		karg = 0;
		break;

	case DCONIOC_SETBL:	  
		if (get_user(karg, (int __user *)arg))
			return -EFAULT;

		gxfb_dcon_setbl(karg);
		karg = 0;
		break;

	case DCONIOC_GETBL:
		if (get_user(karg, (int __user *)arg))
			return -EFAULT;

		karg = gxfb_dcon_getbl();
		break;

	default:
		return -ENOTTY;
	}
	if (put_user(karg, (int __user *)arg))
		return -EFAULT;
	return ret;
}

static unsigned short normal_i2c[] = { 0x0D, I2C_CLIENT_END };
I2C_CLIENT_INSMOD;

extern int (*gxfb_ioctl_func)(struct fb_info *info, unsigned int cmd,
		       unsigned long arg);


static int dcon_probe(struct i2c_adapter *adap, int addr, int kind)
{
	struct i2c_client *client;
	uint16_t ver;
	int rc;

	if (adap->id != I2C_HW_SMBUS_SCX200) {
		printk(KERN_ERR "gxfb-dcon: Invalid I2C bus (%d not %d)\n",
				adap->id, I2C_HW_SMBUS_SCX200);
		return -ENXIO;
	}

	client = kzalloc(sizeof(struct i2c_client), GFP_KERNEL);
	if (client == NULL)
		return -ENOMEM;

	strncpy(client->name, "DCON", I2C_NAME_SIZE);
	client->addr = addr;
	client->adapter = adap;
	client->driver = &dcon_driver;

	if ((rc = i2c_attach_client(client)) != 0) {
		printk(KERN_ERR "gxfb-dcon: Unable to attach the I2C client.\n");
		kfree(client);
		return rc;
	}

	ver = i2c_smbus_read_word_data(client, DCON_REG_ID);

	if ((ver >> 8) != 0xDC) {
		/* Not a DCON chip? */
		printk(KERN_ERR "gxfb-dcon: DCON ID not 0xDCxx: 0x%04x instead.\n", ver);
		i2c_detach_client(client);
		kfree(client);
		return -ENXIO;
	}

	printk(KERN_INFO "gxfb-dcon: Discovered DCON version %x\n", ver & 0xFF);

	dcon_client = client;
	gxfb_ioctl_func = gxfb_dcon_ioctl;

	if (!noinit) {
		/* Initialize the DCON registers */

		/* Switch to OLPC mode */
		i2c_smbus_write_word_data(client, 0x0b, 0x002);

		/* Colour swizzle, AA, no passthrough, backlight */

		dcon_disp_mode = MODE_PASSTHRU | MODE_BL_ENABLE |
			MODE_CSWIZZLE | MODE_COL_AA;

		i2c_smbus_write_word_data(client, DCON_REG_MODE,
				dcon_disp_mode);

		/* Initialise SDRAM */

		i2c_smbus_write_word_data(client, 0x3a, 0xe040);
		i2c_smbus_write_word_data(client, 0x3b, 0x0028);
		i2c_smbus_write_word_data(client, 0x3c, 0x0000);
		i2c_smbus_write_word_data(client, 0x3d, 0x0000);
		i2c_smbus_write_word_data(client, 0x3e, 0x400f);
		i2c_smbus_write_word_data(client, 0x3f, 0x04b0);
		i2c_smbus_write_word_data(client, 0x40, 0x0384);
		i2c_smbus_write_word_data(client, 0x41, 0x0101);
		i2c_smbus_write_word_data(client, 0x42, 0x0101);
		i2c_smbus_write_word_data(client, 0x43, 0x0101);
	}

	/* Now create a backlight device on the platform bus - note that failures here are non fatal */

	dcon_bl_dev = platform_device_alloc("dcon-bl", -1);

	if (dcon_bl_dev == NULL) {
		printk(KERN_INFO "gxfb-dcon: Couldn't allocate the BL device.\n");
		return 0;
	}

	if (platform_device_add(dcon_bl_dev)) {
		printk(KERN_INFO "gxfb-dcon: Couldn't attach the BL device.\n");
		platform_device_put(dcon_bl_dev);
		dcon_bl_dev = NULL;
	}

	return 0;
}

static int dcon_attach(struct i2c_adapter *adap)
{
	int ret;

	ret = i2c_probe(adap, &addr_data, dcon_probe);

	if (dcon_client == NULL)
		printk(KERN_ERR "gxfb-dcon: No DCON found on SMBus\n");

	return ret;
}

static int dcon_detach(struct i2c_client *client)
{
	int rc;
	gxfb_ioctl_func = NULL;
	dcon_client = NULL;

	if ((rc = i2c_detach_client(client)) == 0)
		kfree(i2c_get_clientdata(client));

	if (dcon_bl_dev != NULL)
		platform_device_unregister(dcon_bl_dev);

	return rc;
}

static struct i2c_driver dcon_driver = {
	.driver = {
		.name	= "DCON",
	},
	.id = I2C_DRIVERID_DCON,
	.attach_adapter = dcon_attach,
	.detach_client = dcon_detach,
};



int dcon_interrupt(int irq, void *id, struct pt_regs *regs)
{
	unsigned long gpios = inl(gpio_base + GPIOx_READ_BACK);
	int dconstat = (gpios >> 5) & 3;
	int dconblnk = (gpios >> 12) & 1;
	cycles_t foo = get_cycles();
	static cycles_t foo1;
	static int lastec7;

	unsigned long scanline = readl((void __iomem *)(gxfb_dc_regs + 0x6c));
	int ec7 = inl(gpio_base + 0xDC);
	int dconirq = (gpios >> 7) & 1;

	scanline >>= 16;
	scanline &= 0x7ff;
	printk("IRQ! TSC %08lx (+%ld), line %ld, STAT %d BLNK %d IRQ %d EC7 %d:+%d\n",
	       (long)foo, (long)(foo-foo1), scanline, dconstat, dconblnk, dconirq, ec7, ec7-lastec7);
	foo1 = foo;
	lastec7 = ec7;

	/* Clear the negative edge status for GPIO7 */
	outl(1 << 7, gpio_base + GPIOx_NEGEDGE_STS);

#if 0
	printk("GPIOL_NEGEDGE_STS[7] is %d\n", (inl(gpio_base+0x4c)>>7) & 1);

	outl(1<<7, gpio_base+0x4c);
	outl(1<<(16+7), gpio_base + GPIOx_EVNTCNT_EN);
	outl(1<<(7), gpio_base + GPIOx_EVNTCNT_EN);
#endif
	if (dconstat == 2) {
		dcon_waiting = 0;
		wake_up(&dcon_mode_wq);
	}
	return IRQ_HANDLED;
}


/* List of GPIOs that we care about:
   (in)  GPIO12   -- DCONBLNK
   (in)  GPIO[56] -- DCONSTAT[01]
   (out) GPIO11   -- DCONLOAD
*/

#define IN_GPIOS ((1<<5) | (1<<6) | (1<<12))
#define OUT_GPIOS (1<<11)

int __init gxfb_dcon_init(void)
{
	unsigned long lo, hi;
	unsigned char lob;

	rdmsr(MSR_LBAR_GPIO, lo, hi);

	/* Check the mask and whether GPIO is enabled (sanity check) */
	if (hi != 0x0000f001) {
		printk(KERN_WARNING "GPIO not enabled -- cannot use DCON\n");
		return -ENODEV;
	}

	/* Mask off the IO base address */
	gpio_base = lo & 0x0000ff00;

	/* Set the directions for the GPIO pins */

	outl(OUT_GPIOS | (IN_GPIOS << 16), gpio_base + GPIOx_OUT_EN);
	outl(IN_GPIOS | (OUT_GPIOS << 16), gpio_base + GPIOx_IN_EN);

	/* Turn off the event enable for GPIO7 just to be safe */
	outl(1 << (16 + 7), gpio_base + GPIOx_EVNT_EN);

	/* Set up the interrupt mappings first, so we can collect the
	 * first interrupt when it happens 
	 */

	hi = inl(gpio_base + GPIO_MAP_X);
	hi &= 0x0fffffff;
	hi |= 0x70000000;
	outl(hi, gpio_base + GPIO_MAP_X);

	/* Don't map the GPIO12 interrupt */

	hi = inl(gpio_base + GPIO_MAP_Y);
	hi &= 0xfff0ffff;
	hi |= 0x00000000;	
	outl(hi, gpio_base + GPIO_MAP_Y);

	/* Enable GPIO IRQ 7 to trigger the PIC interrupt in the Z sources */

	rdmsr(0x51400023, hi, lo);
	hi &= 0x0fffffff;
	hi |= (DCON_IRQ << 28);
	wrmsrl(0x51400023, hi);

	/* Select edge level for interrupt (in PIC) */

	lob = inb(0x4d0);
	lob &= ~(1 << DCON_IRQ);
	outb(lob, 0x4d0);

	/* Register the interupt handler */
	request_irq(DCON_IRQ, &dcon_interrupt, 0, "DCON", &dcon_driver);

	/* Clear INV_EN for GPIO7 (DCONIRQ) */
	outl((1<<(16+7)), gpio_base + GPIOx_INV_EN);

	/* Enable filter for GPIO12 (DCONBLANK) */
	outl(1<<(12), gpio_base + GPIOx_IN_FLTR_EN);

	/* Disable filter for GPIO7 */
	outl(1<<(16+7), gpio_base + GPIOx_IN_FLTR_EN);

	/* Disable event counter for GPIO7 (DCONIRQ) and GPIO12 (DCONBLANK) */

	outl(1<<(16+7), gpio_base + GPIOx_EVNTCNT_EN);
	outl(1<<(16+12), gpio_base + GPIOx_EVNTCNT_EN);

	/* Add GPIO12 to the Filter Event Pair #7 */
	outb(12, gpio_base + GPIO_FE7_SEL);

	/* Turn off negative Edge Enable for GPIO12 */
	outl(1<<(16+12), gpio_base + GPIOx_NEGEDGE_EN);

	/* Enable negative Edge Enable for GPIO7 */
	outl(1<<7, gpio_base + GPIOx_NEGEDGE_EN);

	/* Zero the filter amount for Filter Event Pair #7 */
	outw(0, gpio_base + GPIO_FLT7_AMNT);

	/* Clear the negative edge status for GPIO7 and GPIO12 */
	outl((1<<7) | (1<<12), gpio_base+0x4c);

	/* FIXME:  Clear the posiitive status as well, just to be sure */
	outl((1<<7) | (1<<12), gpio_base+0x48);

	/* Enable events for GPIO7 (DCONIRQ) and GPIO12 (DCONBLANK) */
	outl((1<<(7))|(1<<12), gpio_base + GPIOx_EVNT_EN);

	/* Assert DCONLOAD - this asserts that the CPU is still in control */
	outl(1<<11, gpio_base + GPIOx_OUT_VAL);

	/* Attach the I2C driver */
	i2c_add_driver(&dcon_driver);

	return 0;
}

void __exit gxfb_dcon_exit(void)
{
	free_irq(DCON_IRQ, &dcon_driver);
	i2c_del_driver(&dcon_driver);
}

module_init(gxfb_dcon_init);
module_exit(gxfb_dcon_exit);

MODULE_LICENSE("GPL");

