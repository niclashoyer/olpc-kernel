/*
 * drivers/uio/uio_vmeta.c
 *
 * Marvell multi-format video decoder engine UIO driver.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 *
 * Based on an earlier version by Peter Liao.
 */

#include <linux/uio_driver.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/io.h>
#include <linux/dma-mapping.h>
#include <linux/uio_vmeta.h>
#include <linux/semaphore.h>
#include <linux/security.h>
#include <linux/slab.h>
#include <linux/clk.h>
#include <mach/regs-apmu.h>
#include <mach/regs-mpmu.h>
#include <mach/cputype.h>

#define CONFIG_MEM_FOR_MULTIPROCESS
#define VMETA_HW_CONTEXT_SIZE		SZ_512K
#define VMETA_OBJ_SIZE			SZ_64K
#define KERNEL_SHARE_SIZE		SZ_4K

/* public */
#define UIO_VMETA_NAME		"mmp2-vmeta"
#define UIO_VMETA_VERSION	"build-005"

/* private */
struct vmeta_instance {
	void			*reg_base;
	struct uio_info		uio_info;
	struct timer_list	irq_poll_timer;
	spinlock_t lock;
	unsigned long flags;
	struct semaphore *sema;
	struct semaphore *priv_sema;
	struct rw_semaphore	sem;
	int power_status;	/* 0-off 1-on */
	int clk_status;		/* 0-off 1-on */
};

#ifdef CONFIG_DVFM
#include <mach/dvfm.h>

static int dvfm_dev_idx;

static void set_dvfm_constraint(void)
{
	// Disable un-safe op for vmeta
	dvfm_disable(dvfm_dev_idx);
}

static void unset_dvfm_constraint(void)
{
	dvfm_enable(dvfm_dev_idx);
}

#else
static void set_dvfm_constraint(void) {}
static void unset_dvfm_constraint(void) {}
#endif

#ifndef VMETA_USE_PLL2
static int vmeta_usb_phy_clk_enable;
#endif

void vmeta_lock_init(struct vmeta_instance *vi)
{
	sema_init(vi->sema, 1);
	sema_init(vi->priv_sema, 1);
}

int vmeta_lock(unsigned long ms, struct vmeta_instance *vi)
{
	int ret;

	ret = down_timeout(vi->sema,msecs_to_jiffies(ms));

	return ret;
}

int vmeta_unlock(struct vmeta_instance *vi)
{
	if (vi->sema->count == 0) {
		up(vi->sema);
		return 0;
	} else if (vi->sema->count == 1) {
		return 0;
	} else {
		return -1;
	}
}

int vmeta_priv_lock(unsigned long ms, struct vmeta_instance *vi)
{
	int ret;

	ret = down_timeout(vi->priv_sema, msecs_to_jiffies(ms));

	return ret;
}

int vmeta_priv_unlock(struct vmeta_instance *vi)
{
	if (vi->priv_sema->count == 0) {
		up(vi->priv_sema);
		return 0;
	} else if (vi->priv_sema->count == 1) {
		return 0;
	} else {
		return -1;
	}
}

int vmeta_power_on(struct vmeta_instance *vi)
{
	int reg;

	pr_info("VMETA: vmeta_power_on enter\n");

	down_read(&vi->sem);
	if (vi->power_status == 1) {
		up_read(&vi->sem);
		return 0;
	}

	reg = readl(APMU_VMETA_CLK_RES_CTRL);
	/* enable Hardware power mode */
	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_PWR_CTRL;
	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_PWRUP;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_INP_ISB;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_ISB;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	vi->power_status = 1;
	up_read(&vi->sem);

	pr_info("VMETA: vmeta_power_on exit\n");
	return 0;
}

int vmeta_clk_on(struct vmeta_instance *vi)
{
	int reg;

	pr_info("VMETA: vmeta_clk_on enter\n");

	down_read(&vi->sem);
	if (vi->clk_status != 0) {
		up_read(&vi->sem);
		return 0;
	}

	set_dvfm_constraint();

#ifndef VMETA_USE_PLL2
	if (!vmeta_usb_phy_clk_enable) {
		pr_info("VMETA: vmeta_clk_on vmeta_usb_phy_clk_enable\n");
		clk_enable(clk_get(NULL, "USBPHYCLK"));
		vmeta_usb_phy_clk_enable = 1;
	}
#endif

	reg = readl(APMU_VMETA_CLK_RES_CTRL);
#ifdef VMETA_USE_PLL2
	u32 pll2_speed;

	pll2_speed = __raw_readl(MPMU_PLL2_CTRL1);
	pll2_speed = (pll2_speed >> 6) & 0x1f;

	reg &= ~ APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_SEL;
	reg &= ~ APMU_VMETA_CLK_RES_CTRL_VMETA_ACLK_SEL_MSK;
	if((pll2_speed <= 0x18) && (pll2_speed >= 0x14)) /*PLL2: 811MHz~1011MHz */
		reg |= (3<<5) | (4<<12); /*Both PLL2/2*/
	else if((pll2_speed <= 0xc) && (pll2_speed >= 0xa)) /*PLL2: 403MHz~528MHz */
		reg |= (2<<5) | (3<<12); /*Both PLL2*/
	else
		reg |= (0<<5) | (5<<12); /*Both PLL1/2*/
#else
	reg &= ~ APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_SEL;
	reg &= ~ APMU_VMETA_CLK_RES_CTRL_VMETA_ACLK_SEL_MSK;
	reg |= (5<<5) | (6<<12); /*USB PLL 480MHz*/
#endif
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_EN;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_AXICLK_EN;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg &= ~ APMU_VMETA_CLK_RES_CTRL_VMETA_RST1;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);
	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_RST1;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_AXI_RST;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	vi->clk_status = 1;
	up_read(&vi->sem);
	pr_info("VMETA: vmeta_clk_on exit\n");

	return 0;
}

int vmeta_clk_enable(struct vmeta_instance *vi)
{
	int reg;

	pr_info("VMETA: vmeta_clk_enable enter\n");
	down_read(&vi->sem);
	if (vi->clk_status != 0) {
		pr_info("VMETA: vmeta_clk_enable enter\n");
		up_read(&vi->sem);
		return 0;
	}

	pr_info("VMETA: vmeta_clk_enable enter\n");
	/* FIXME enable OTG PHY clock to feed vmeta */
#ifndef VMETA_USE_PLL2
	if (!vmeta_usb_phy_clk_enable) {
		clk_enable(clk_get(NULL, "USBPHYCLK"));
		vmeta_usb_phy_clk_enable = 1;
	}
#endif

	reg = readl(APMU_VMETA_CLK_RES_CTRL);

	reg &= ~ APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_SEL;
	reg &= ~ APMU_VMETA_CLK_RES_CTRL_VMETA_ACLK_SEL_MSK;
	reg |= (5<<5) | (6<<12); /*USB PLL 480MHz*/

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_EN;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_AXICLK_EN;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_RST1;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_AXI_RST;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);


	vi->clk_status = 1;
	up_read(&vi->sem);
	pr_info("VMETA: vmeta_clk_enable exit\n");

	return 0;
}

int vmeta_turn_on(struct vmeta_instance *vi)
{
	int ret;
	pr_info("VMETA: vmeta_turn_on enter\n");

	ret = vmeta_power_on(vi);
	if(ret) {
		return -1;
	}

	ret = vmeta_clk_on(vi);
	if(ret) {
		return -1;
	}

	pr_info("VMETA: vmeta_turn_on exit\n");
	return 0;
}

int vmeta_open(struct uio_info *info, struct inode *inode)
{
	struct vmeta_instance *vi;

	vi = (struct vmeta_instance *)info->priv;

	printk(KERN_INFO "power on vmeta\n");
	vmeta_turn_on(vi);

	return 0;
}

int vmeta_power_off(struct vmeta_instance *vi)
{
	int reg;

	down_read(&vi->sem);
	if (vi->power_status == 0) {
		up_read(&vi->sem);
		return 0;
	}

	reg = readl(APMU_VMETA_CLK_RES_CTRL);

	reg &= ~APMU_VMETA_CLK_RES_CTRL_VMETA_RST1;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg = readl(APMU_VMETA_CLK_RES_CTRL);

	reg &= ~APMU_VMETA_CLK_RES_CTRL_VMETA_ISB;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg &= ~APMU_VMETA_CLK_RES_CTRL_VMETA_INP_ISB;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg &= ~APMU_VMETA_CLK_RES_CTRL_VMETA_PWRUP;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	unset_dvfm_constraint();

	vi->power_status = 0;
	up_read(&vi->sem);

	return 0;
}

int vmeta_clk_disable(struct vmeta_instance *vi)
{
	int reg;

	down_read(&vi->sem);
	if (vi->clk_status == 0) {
		up_read(&vi->sem);
		return 0;
	}

	reg = readl(APMU_VMETA_CLK_RES_CTRL);
	reg &= ~APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_EN;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	reg &= ~APMU_VMETA_CLK_RES_CTRL_VMETA_AXICLK_EN;
	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	vi->clk_status = 0;
	up_read(&vi->sem);

	/* FIXME disable OTG PHY clock */
#ifndef VMETA_USE_PLL2
	if (vmeta_usb_phy_clk_enable) {
		clk_disable(clk_get(NULL, "USBPHYCLK"));
		vmeta_usb_phy_clk_enable = 0;
	}
#endif

	return 0;
}

int vmeta_turn_off(struct vmeta_instance *vi)
{
	int ret;

	ret = vmeta_clk_disable(vi);
	if(ret) {
		return -1;
	}

	ret = vmeta_power_off(vi);
	if(ret) {
		return -1;
	}

	return 0;
}

int vmeta_clk_switch(struct vmeta_instance *vi, unsigned long clk_flag)
{
	int reg;

	down_read(&vi->sem);

	/* TODO
	 * Z1 supports PLL1/2 and PLL1/4
	 * May need to extend this function for A0.
	 */
	reg = readl(APMU_VMETA_CLK_RES_CTRL);

	switch(clk_flag)
	{
		case 1:
			reg &= ~APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_SEL;	/* set VMeta as PLL1/2 */
			break;
		case 0:
			reg |= APMU_VMETA_CLK_RES_CTRL_VMETA_CLK_SEL;	/* set VMeta as PLL1/4 */
			break;
		default:
			return -1;
	}

	writel(reg, APMU_VMETA_CLK_RES_CTRL);

	up_read(&vi->sem);

	return 0;
}

static ssize_t vmeta_power_on_show(struct device *dev,
        struct device_attribute *attr, char *buf)
{

        struct vmeta_instance *vi = dev_get_drvdata(dev);
        return sprintf(buf, "%d\n", vi->power_status);
}

static ssize_t vmeta_power_on_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
        struct vmeta_instance *vi = dev_get_drvdata(dev);
	unsigned long value;
	int err;

	pr_info("vmeta_power_on_store\n");

	err = strict_strtoul(buf, 10, &value);

	if (err)
		return err;

	if (value == 1)
		vmeta_power_on(vi);
	else if (value == 0)
		vmeta_power_off(vi);

        return count;
}

static ssize_t vmeta_clk_enable_show(struct device *dev,
        struct device_attribute *attr, char *buf)
{

        struct vmeta_instance *vi = dev_get_drvdata(dev);
        return sprintf(buf, "%d\n", vi->clk_status);
}

static ssize_t vmeta_clk_enable_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
        struct vmeta_instance *vi = dev_get_drvdata(dev);
	unsigned long value;
	int err;

	pr_info("vmeta_clk_enable_store\n");

	err = strict_strtoul(buf, 10, &value);

	pr_info("vmeta_clk_enable_store got value %lu\n", value);

	if (err)
		return err;

	if (value > 0)
		vmeta_clk_enable(vi);
	else if (value == 0)
		vmeta_clk_disable(vi);

        return count;
}

static ssize_t vmeta_lock_show(struct device *dev,
        struct device_attribute *attr, char *buf)
{

        struct vmeta_instance *vi = dev_get_drvdata(dev);
        return sprintf(buf, "%d\n", vi->sema->count);
}

static ssize_t vmeta_lock_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
        struct vmeta_instance *vi = dev_get_drvdata(dev);
	unsigned long value;
	int err;

	pr_info("vmeta_lock_store\n");

	err = strict_strtoul(buf, 10, &value);

	if (err)
		return err;

	if (value > 0)
		vmeta_lock(value, vi);
	else
		vmeta_unlock(vi);

        return count;
}

static ssize_t vmeta_priv_lock_show(struct device *dev,
        struct device_attribute *attr, char *buf)
{

        struct vmeta_instance *vi = dev_get_drvdata(dev);
        return sprintf(buf, "%d\n", vi->priv_sema->count);
}

static ssize_t vmeta_priv_lock_store(struct device *dev,
        struct device_attribute *attr, const char *buf, size_t count)
{
        struct vmeta_instance *vi = dev_get_drvdata(dev);
	unsigned long value;
	int err;

	pr_info("vmeta_priv_lock_store\n");

	err = strict_strtoul(buf, 10, &value);

	if (err)
		return err;

	if (value > 0)
		vmeta_priv_lock(value, vi);
	else
		vmeta_priv_unlock(vi);

        return count;
}

int vmeta_release(struct uio_info *info, struct inode *inode)
{
	struct vmeta_instance *vi;
	kernel_share *ks;
	int current_id;

	vi = (struct vmeta_instance *)info->priv;
	ks = (kernel_share *)vi->uio_info.mem[3].internal_addr;

	for (current_id = 0; current_id < MAX_VMETA_INSTANCE; current_id++) {
		if (current->tgid == ks->user_id_list[current_id].pid) {
			printk(KERN_INFO "vmeta release current tgid(%d) pid(%d), instance id=%d, active id=%d\n", \
				current->tgid, current->pid, current_id, ks->active_user_id);

			down_read(&vi->sem);

			/* in case, current instance have been locked */
			if (ks->active_user_id == current_id) {
				ks->active_user_id = MAX_VMETA_INSTANCE;
				if (ks->lock_flag == VMETA_LOCK_ON) {
					printk(KERN_ERR "vmeta error , instance id(%d) holds the lock and exit abnormally\n", current_id);
					ks->lock_flag = VMETA_LOCK_FORCE_INIT;
					vmeta_unlock(vi);
				}
			}

			/* in case, it's an abnormal exit, we should clear the instance */
			if (ks->user_id_list[current_id].status != 0) {
				printk(KERN_ERR "vmeta error, clear instance[%d], previous status=0x%x\n", \
					current_id, ks->user_id_list[current_id].status);
				ks->ref_count--;
				memset(&(ks->user_id_list[current_id]), 0x0, sizeof(id_instance));
				printk("ref_count=%d, lock flag=%d, active_user_id=%d\n", ks->ref_count, ks->lock_flag, current_id);
			}

			if (ks->ref_count == 0)
				vmeta_turn_off(vi);

			up_read(&vi->sem);
		}
	}

	return 0;
}

#ifdef CONFIG_UIO_VMETA_POLLING_MODE
static void vmeta_irq_poll_timer_handler(unsigned long data)
{
	struct vmeta_instance *vi = (struct vmeta_instance *)data;

	uio_event_notify(&vi->uio_info);
	mod_timer(&vi->irq_poll_timer, jiffies + HZ/100);/*10ms timer*/
}
#endif

static irqreturn_t
vmeta_irq_handler(int irq, struct uio_info *dev_info)
{
	struct vmeta_instance *priv = dev_info->priv;

	/* Just disable the interrupt in the interrupt controller, and
	 * remember the state so we can allow user space to enable it later.
	 */

	if (!test_and_set_bit(0, &priv->flags))
		disable_irq_nosync(irq);

	return IRQ_HANDLED;
}

static int vmeta_irqcontrol(struct uio_info *dev_info, s32 irq_on)
{
	struct vmeta_instance *priv = dev_info->priv;
	unsigned long flags;
	pr_info("VMETA: vmeta_irqcontrol enter\n");

	/* Allow user space to enable and disable the interrupt
	 * in the interrupt controller, but keep track of the
	 * state to prevent per-irq depth damage.
	 *
	 * Serialize this operation to support multiple tasks.
	 */

	spin_lock_irqsave(&priv->lock, flags);
	if (irq_on) {
		pr_info("VMETA: vmeta_irqcontrol irq_on\n");
		if (test_and_clear_bit(0, &priv->flags))
			enable_irq(dev_info->irq);
	} else {
		pr_info("VMETA: vmeta_irqcontrol else\n");
		if (!test_and_set_bit(0, &priv->flags))
			disable_irq(dev_info->irq);
	}
	spin_unlock_irqrestore(&priv->lock, flags);

	return 0;
}

static struct device_attribute vmeta_device_attrs[] = {
        __ATTR(power_on, 0644, vmeta_power_on_show, vmeta_power_on_store),
        __ATTR(clk_enable, 0644, vmeta_clk_enable_show, vmeta_clk_enable_store),
        __ATTR(lock, 0644, vmeta_lock_show, vmeta_lock_store),
        __ATTR(priv_lock, 0644, vmeta_priv_lock_show, vmeta_priv_lock_store),
};

static int vmeta_create_sysfs_files(struct platform_device *pdev)
{
	int err, i;

	for (i = 0; i < ARRAY_SIZE(vmeta_device_attrs); i++) {
		err = device_create_file(&pdev->dev, &vmeta_device_attrs[i]);
		if (err)
			return err;
	}
	return 0;
}

static int vmeta_probe(struct platform_device *pdev)
{
	struct resource *res;
	struct vmeta_instance *vi;
	int ret;
	int irq;
#ifdef CONFIG_MEM_FOR_MULTIPROCESS
	dma_addr_t mem_dma_addr;
	void *mem_vir_addr;
	kernel_share* p_ks;
#endif

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (res == NULL) {
		printk(KERN_ERR "vmeta_probe: no memory resources given\n");
		return -ENODEV;
	}
	
#ifndef CONFIG_UIO_VMETA_POLLING_MODE
	irq = platform_get_irq(pdev,0);
	if(irq < 0){
		printk(KERN_ERR "vmeta_probe: no irq resources given in interrupt mode\n");
		return -ENODEV;
	}
#endif

	vi = kzalloc(sizeof(*vi), GFP_KERNEL);
	if (vi == NULL) {
		printk(KERN_ERR "vmeta_probe: out of memory\n");
		return -ENOMEM;
	}

	vi->reg_base = ioremap(res->start, res->end - res->start + 1);
	if (vi->reg_base == NULL) {
		printk(KERN_ERR "vmeta_probe: can't remap register area\n");
		ret = -ENOMEM;
		goto out_free;
	}

	platform_set_drvdata(pdev, vi);

	if (vmeta_create_sysfs_files(pdev)) {
		ret = -ENOMEM;
		goto out_free;
	}

	spin_lock_init(&vi->lock);
	vi->flags = 0; /* interrupt is enabled to begin with */

	vi->uio_info.name = UIO_VMETA_NAME;
	vi->uio_info.version = UIO_VMETA_VERSION;
	vi->uio_info.mem[0].internal_addr = vi->reg_base;
	vi->uio_info.mem[0].addr = res->start;
	vi->uio_info.mem[0].memtype = UIO_MEM_PHYS;
	vi->uio_info.mem[0].size = res->end - res->start + 1;

#ifdef CONFIG_MEM_FOR_MULTIPROCESS
	mem_vir_addr = dma_alloc_coherent(&pdev->dev, VMETA_HW_CONTEXT_SIZE, 
			&mem_dma_addr, GFP_KERNEL);
	if (!mem_vir_addr) {
		ret = -ENOMEM;
		goto out_free;
	}
	vi->uio_info.mem[1].internal_addr = mem_vir_addr;
	vi->uio_info.mem[1].addr = mem_dma_addr;
	vi->uio_info.mem[1].memtype = UIO_MEM_PHYS;
	vi->uio_info.mem[1].size = VMETA_HW_CONTEXT_SIZE;

	mem_vir_addr = dma_alloc_coherent(&pdev->dev, VMETA_OBJ_SIZE,
			&mem_dma_addr, GFP_KERNEL);
	if (!mem_vir_addr) {
		ret = -ENOMEM;
		goto out_free;
	}
	vi->uio_info.mem[2].internal_addr = mem_vir_addr;
	vi->uio_info.mem[2].addr = mem_dma_addr;
	vi->uio_info.mem[2].memtype = UIO_MEM_PHYS;
	vi->uio_info.mem[2].size = VMETA_OBJ_SIZE;

	/* for vmeta driver internally and shared between user space and kernel space*/
	mem_vir_addr = dma_alloc_coherent(&pdev->dev, KERNEL_SHARE_SIZE,
			&mem_dma_addr, GFP_KERNEL);
	if (!mem_vir_addr) {
		ret = -ENOMEM;
		goto out_free;
	}

	memset(mem_vir_addr, 0, KERNEL_SHARE_SIZE);

	vi->uio_info.mem[3].internal_addr = mem_vir_addr;
	vi->uio_info.mem[3].addr = mem_dma_addr;
	vi->uio_info.mem[3].memtype = UIO_MEM_PHYS;
	vi->uio_info.mem[3].size = KERNEL_SHARE_SIZE;

	p_ks = (kernel_share*) mem_vir_addr;
	p_ks->active_user_id = MAX_VMETA_INSTANCE;
#endif

#ifdef CONFIG_UIO_VMETA_POLLING_MODE
	vi->uio_info.irq = UIO_IRQ_CUSTOM;
	init_timer(&vi->irq_poll_timer);
	vi->irq_poll_timer.data = (unsigned long)vi;
	vi->irq_poll_timer.function = vmeta_irq_poll_timer_handler;
#else
	vi->uio_info.irq_flags = IRQF_DISABLED;
  	vi->uio_info.irq = irq;	
	vi->uio_info.handler = vmeta_irq_handler; 
	vi->uio_info.irqcontrol = vmeta_irqcontrol;
#endif
	vi->uio_info.priv = vi;

	vi->uio_info.open = vmeta_open;
	vi->uio_info.release = vmeta_release;
	ret = uio_register_device(&pdev->dev, &vi->uio_info);
	if (ret)
		goto out_free;

	vi->sema = kzalloc(sizeof(struct semaphore), GFP_KERNEL);
	vi->priv_sema = kzalloc(sizeof(struct semaphore), GFP_KERNEL);

	if (vi->sema == NULL || vi->priv_sema == NULL) {
		printk(KERN_ERR "vmeta->sema: out of memory\n");
		return -ENOMEM;
	}

	init_rwsem(&(vi->sem));
	vmeta_lock_init(vi);

#ifdef CONFIG_UIO_VMETA_POLLING_MODE
	mod_timer(&vi->irq_poll_timer, jiffies + HZ/100);
#endif

	return 0;

out_free:
	kfree(vi->sema);
	kfree(vi->priv_sema);
	kfree(vi);

	return ret;
}

static int vmeta_remove(struct platform_device *pdev)
{
	struct vmeta_instance *vi = platform_get_drvdata(pdev);
#ifdef CONFIG_UIO_VMETA_POLLING_MODE
	del_timer_sync(&vi->irq_poll_timer);
#endif
#ifdef CONFIG_MEM_FOR_MULTIPROCESS
	dma_free_coherent(&pdev->dev, VMETA_HW_CONTEXT_SIZE, 
		vi->uio_info.mem[1].internal_addr, vi->uio_info.mem[1].addr);
	dma_free_coherent(&pdev->dev, VMETA_OBJ_SIZE, 
		vi->uio_info.mem[2].internal_addr, vi->uio_info.mem[2].addr);
	dma_free_coherent(&pdev->dev, KERNEL_SHARE_SIZE, 
		vi->uio_info.mem[3].internal_addr, vi->uio_info.mem[3].addr);
#endif
	uio_unregister_device(&vi->uio_info);

	iounmap(vi->reg_base);

	kfree(vi->sema);
	kfree(vi->priv_sema);
	kfree(vi);

	return 0;
}

static void vmeta_shutdown(struct platform_device *dev)
{
}

#ifdef CONFIG_PM
static int vmeta_suspend(struct platform_device *dev, pm_message_t state)
{
#ifndef VMETA_USE_PLL2
	if (vmeta_usb_phy_clk_enable)
		clk_disable(clk_get(NULL, "USBPHYCLK"));
#endif
	return 0;
}

static int vmeta_resume(struct platform_device *dev)
{
#ifndef VMETA_USE_PLL2
	if (vmeta_usb_phy_clk_enable)
		clk_enable(clk_get(NULL, "USBPHYCLK"));
#endif
	return 0;
}
#endif

static struct platform_driver vmeta_driver = {
	.probe		= vmeta_probe,
	.remove		= vmeta_remove,
	.shutdown	= vmeta_shutdown,
#ifdef CONFIG_PM
	.suspend	= vmeta_suspend,
	.resume		= vmeta_resume,
#endif
	.driver = {
		.name	= "mmp2-vmeta",
		.owner	= THIS_MODULE,
	},
};

static int __init vmeta_init(void)
{
#ifdef CONFIG_DVFM
	dvfm_register("mmp2-vmeta", &dvfm_dev_idx);
#endif

	return platform_driver_register(&vmeta_driver);
}

static void __exit vmeta_exit(void)
{
#ifdef CONFIG_DVFM
	dvfm_unregister("mmp2-vmeta", &dvfm_dev_idx);
#endif
	platform_driver_unregister(&vmeta_driver);
}

module_init(vmeta_init);
module_exit(vmeta_exit);

MODULE_DESCRIPTION("UIO driver for Marvell multi-format video codec engine");
MODULE_LICENSE("GPL");
