#ifndef __ASM_MACH_MMP2_H
#define __ASM_MACH_MMP2_H

#include <linux/irq.h>
#include <plat/sdhci.h>

extern unsigned int jump_to_lp_sram(void *addr, void *stack, void *va_dmcu);
extern void do_lp(void);
extern unsigned long do_lp_sz;

struct sys_timer;

extern struct sys_timer mmp2_timer;
typedef int (*set_wake)(struct irq_data *, unsigned int);
extern void __init mmp2_init_icu(set_wake fn);
extern void __init mmp2_init_irq(void);
extern void mmp2_clear_pmic_int(void);

#ifdef CONFIG_FIQ
extern void icu_fiq_enable(unsigned int irq);
extern void icu_fiq_disable(unsigned int irq);
#endif

#include <linux/i2c.h>
#include <linux/i2c/pxa-i2c.h>
#include <mach/devices.h>
#include <linux/clk.h>

#ifdef CONFIG_MMP2_FIQ_DEBUGGER
extern int __init mmp2_fiq_debug_init(unsigned int base, struct clk *clk,
				       int irq, int signal_irq, int wakeup_irq);
#else
static inline int __init mmp_fiq_debug_init(unsigned int base, struct clk *clk,
					    int irq, int signal_irq, int wakeup_irq)
{
	return -ENODEV;
}
#endif

extern struct pxa_device_desc mmp2_device_uart1;
extern struct pxa_device_desc mmp2_device_uart2;
extern struct pxa_device_desc mmp2_device_uart3;
extern struct pxa_device_desc mmp2_device_uart4;
extern struct pxa_device_desc mmp2_device_twsi1;
extern struct pxa_device_desc mmp2_device_twsi2;
extern struct pxa_device_desc mmp2_device_twsi3;
extern struct pxa_device_desc mmp2_device_twsi4;
extern struct pxa_device_desc mmp2_device_twsi5;
extern struct pxa_device_desc mmp2_device_twsi6;
extern struct platform_device mmp2_device_rtc;
extern struct pxa_device_desc mmp2_device_sdh0;
extern struct pxa_device_desc mmp2_device_sdh1;
extern struct pxa_device_desc mmp2_device_sdh2;
extern struct pxa_device_desc mmp2_device_sdh3;
extern struct pxa_device_desc mmp2_device_vsram;
extern struct pxa_device_desc mmp2_device_fb;
extern struct pxa_device_desc mmp2_device_i2s0;
extern struct pxa_device_desc mmp2_device_i2s1;
extern struct pxa_device_desc mmp2_device_pcmaudio0;
extern struct pxa_device_desc mmp2_device_pcmaudio1;

static inline int mmp2_add_uart(int id)
{
	struct pxa_device_desc *d = NULL;

	switch (id) {
	case 1: d = &mmp2_device_uart1; break;
	case 2: d = &mmp2_device_uart2; break;
	case 3: d = &mmp2_device_uart3; break;
	case 4: d = &mmp2_device_uart4; break;
	default:
		return -EINVAL;
	}

	return pxa_register_device(d, NULL, 0);
}

static inline int mmp2_add_twsi(int id, struct i2c_pxa_platform_data *data,
				  struct i2c_board_info *info, unsigned size)
{
	struct pxa_device_desc *d = NULL;
	int ret;

	switch (id) {
	case 1: d = &mmp2_device_twsi1; break;
	case 2: d = &mmp2_device_twsi2; break;
	case 3: d = &mmp2_device_twsi3; break;
	case 4: d = &mmp2_device_twsi4; break;
	case 5: d = &mmp2_device_twsi5; break;
	case 6: d = &mmp2_device_twsi6; break;
	default:
		return -EINVAL;
	}

	ret = i2c_register_board_info(id - 1, info, size);
	if (ret)
		return ret;

	return pxa_register_device(d, data, sizeof(*data));
}

static inline int mmp2_add_sdhost(int id, struct sdhci_pxa_platdata *data)
{
	struct pxa_device_desc *d = NULL;

	switch (id) {
	case 0: d = &mmp2_device_sdh0; break;
	case 1: d = &mmp2_device_sdh1; break;
	case 2: d = &mmp2_device_sdh2; break;
	case 3: d = &mmp2_device_sdh3; break;
	default:
		return -EINVAL;
	}

	return pxa_register_device(d, data, sizeof(*data));
}

#endif /* __ASM_MACH_MMP2_H */

