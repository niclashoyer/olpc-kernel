#ifndef _VX855_H
#define _VX855_H

struct vx855 {
	spinlock_t lock;
	struct pci_dev *pdev;
	struct platform_device *gpio_pdev;
	struct platform_device *spi_pdev;
	struct platform_device *i2c_pdev;
};

struct vx855_subdev_pdata {
	struct vx855 *vx855;
};

#endif /* _VX855_H */
