/*
 * linux/arch/arm/mach-mmp/pm-mmp3.c
 *
 *
 * Copyright (C) 2011 Marvell International Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/suspend.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/mutex.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/pm.h>
#include <linux/sched.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/clocksource.h>
#include <linux/time.h>
#include <linux/cpu.h>
//#include <plat/clock.h>
#include <asm/mach/map.h>
#include <asm/proc-fns.h>
#include <asm/cacheflush.h>
#include <mach/hardware.h>
#include <mach/addr-map.h>
#include <mach/regs-apmu.h>
//#include <mach/regs-mpmu.h>
//#include <mach/regs-ciu.h>
#include <mach/regs-icu.h>
//#include <mach/system.h>
#ifdef CONFIG_TRACEPOINTS
#define CREATE_TRACE_POINTS
#endif
//#include <mach/mmp3_pm.h>
#include <mach/pm-mmp3.h>
//#include <mach/smp.h>
//#include <mach/mmp_cm.h>
#include <mach/irqs.h>

#define UART2REG ((unsigned int volatile *)0xfe017000)
#define UART1REG ((unsigned int volatile *)0xfe030000)  
void txdbg(char c)
{
#if 0
    /* minimal tracing support.  one of these is the linux
     * console, and will require no_console_suspend to work.  the
     * other is the cforth serial port
     */
    __raw_writel(c, UART2REG);
    __raw_writel(c, UART1REG);
#endif
}

#define hard_smp_processor_id()                 \
        ({                                              \
                unsigned int cpunum;                    \
                __asm__("mrc p15, 0, %0, c0, c0, 5"     \
                        : "=r" (cpunum));               \
                cpunum &= 0x0F;                         \
        })

static inline int mmp3_smpid(void)
{
#ifdef CONFIG_CORE_MORPHING
	/*
	 * after set morph bit, mm core will return back core id
	 * is 0 from CP15 CPUID register; so need check core
	 * morphing's module and get the active id number.
	 *
	 * if core is mm core, the need force to return core id = 2.
	 * so idle functions can set idle_cfg and cc4 registers for
	 * mm core correctly.
	 */
	if (cm_get_active_core_id() == MMP_CM_CPU_ID_MM)
		return 2;
#endif

	return hard_smp_processor_id();
}

#ifdef CONFIG_SMP
enum ipi_msg_type {
	IPI_TIMER = 2,
	IPI_RESCHEDULE,
	IPI_CALL_FUNC,
	IPI_CALL_FUNC_SINGLE,
	IPI_CPU_STOP,
	IPI_CPU_BACKTRACE,
	IPI_CPU_SYNC_COHERENCY,
};

#define MP1_COHT_STATE_OFFSET	0x0
#define MP2_COHT_STATE_OFFSET	0x4
#define MP1_HANDSHAKE_OFFSET	0x8
#define MP2_HANDSHAKE_OFFSET	0xc

#define SEM4_OFFSET		0x20

#define MP1_C1_CFG_OFFSET	0x100
#define MP1_C2_CFG_OFFSET	0x104
#define MP2_C1_CFG_OFFSET	0x108
#define MP2_C2_CFG_OFFSET	0x10c
#define MM_C1_CFG_OFFSET	0x110
#define MM_C2_CFG_OFFSET	0x114
#define CM_CID_OFFSET		0x118

#define INT_STATUS_ADDR_OFFSET	0x200
#define WAKE_STATUS_ADDR_OFFSET	0x204
#define SGIR_ADDR_OFFSET	0x208
#define APMU_BASE_ADDR_OFFSET	0x20c

static u32 num_cpus;
static char *sync_buf;
static volatile int *coherent_state;
static DEFINE_SPINLOCK(dfcsch_lock);

extern int mmp3_coherent_handler(u32 buf_base);
extern int mmp3_enter_c2(u32 buf_base);

static inline u32 cyc2us(u32 cycle)
{
	return (cycle >> 2) + (cycle >> 5) + (cycle >> 6)
		+ (cycle >> 7) + (cycle >> 9) + (cycle >> 10);
}

static inline u32 read_timestamp(void)
{
	unsigned long r1, r2;
	__asm__ __volatile__ ("mrrc p15, 0, %0, %1, c14"
		: "=r" (r1), "=r" (r2) : : "cc");
	return r1;
}

static void set_sync_buf(u32 offset, u32 val)
{
	u32 *data;

	data = (u32 *)(sync_buf + offset);
	*data = val;
	return;
}

void handle_coherency_maint_req(void *p)
{
	mmp3_coherent_handler((u32)sync_buf);
}

static void do_nothing(void *unused)
{
	int cpu = smp_processor_id();
	printk(KERN_INFO "%s: cpu %d\n", __func__, cpu);
}

static atomic_t glb_hp_lock = ATOMIC_INIT(0);

static int __cpuinit mmp3_pm_cpu_callback(struct notifier_block *nfb,
				     unsigned long action, void *hcpu)
{
	int err = 0;

	spin_lock(&dfcsch_lock);
	switch (action) {
	case CPU_UP_PREPARE:
	case CPU_UP_PREPARE_FROZEN:
		atomic_inc(&glb_hp_lock);
		smp_mb();
		break;
	case CPU_ONLINE:
	case CPU_ONLINE_FROZEN:
		while(!(readl(APMU_CORE_STATUS) & 0x200))
			nop();
		atomic_dec(&glb_hp_lock);
		smp_mb();
		break;
	case CPU_UP_CANCELED:
	case CPU_UP_CANCELED_FROZEN:
		atomic_dec(&glb_hp_lock);
		break;
#ifdef CONFIG_HOTPLUG_CPU
	case CPU_DOWN_PREPARE:
	case CPU_DOWN_PREPARE_FROZEN:
		atomic_inc(&glb_hp_lock);
		smp_mb();
		/* kick all the CPUs so that they exit out of pm_idle */
		smp_call_function(do_nothing, NULL, 1);
		break;
	case CPU_DOWN_FAILED:
	case CPU_DOWN_FAILED_FROZEN:
		atomic_dec(&glb_hp_lock);
		break;
	case CPU_DEAD:
	case CPU_DEAD_FROZEN:
		while(readl(APMU_CORE_STATUS) & 0x200)
			nop();
		atomic_dec(&glb_hp_lock);
		smp_mb();
		break;
#endif
	}
	spin_unlock(&dfcsch_lock);
	return notifier_from_errno(err);
}

static struct notifier_block __cpuinitdata mmp3_pm_cpu_notifier = {
	&mmp3_pm_cpu_callback, NULL, 0
};
#endif

static u32 apcr_wakeups = (0xf << 20) | (0xf << 15);

static void mmp3_set_wakeup(enum mmp3_wakeup_src_t wakeup, bool enable)
{
	u32 val, pcr;

	val = 1 << wakeup;
	pcr = 0;

	switch (wakeup) {
	/* WU2 */
	case MMP_WAKEUP_GPIO:
		pcr = 1 << 21;
		break;
	/* WU0 */
	case MMP_WAKEUP_SSP3:
	case MMP_WAKEUP_SSP1:
	case MMP_WAKEUP_MIPI_HSI:
		val |= 1 << 0;
		pcr = 1 << 23;
		break;
	/* WU3 */
	case MMP_WAKEUP_ROTARY:
	case MMP_WAKEUP_TRACKBALL:
	case MMP_WAKEUP_KEYPRESS:
		val |= 1 << 3;
		pcr = 1 << 20;
		break;
	/* WU4 */
	case MMP_WAKEUP_TIMER1_1:
	case MMP_WAKEUP_TIMER1_2:
	case MMP_WAKEUP_TIMER1_3:
	case MMP_WAKEUP_TIMER2_1:
	case MMP_WAKEUP_TIMER2_2:
	case MMP_WAKEUP_TIMER2_3:
	case MMP_WAKEUP_WDT1:
	case MMP_WAKEUP_WDT2:
	case MMP_WAKEUP_RTC:
		val |= 1 << 4;
		pcr = 1 << 18;
		break;
	/* WU6 */
	case MMP_WAKEUP_SDH3:
	case MMP_WAKEUP_SDH1:
		val |= 1 << 6;
		pcr = 1 << 16;
		break;
	/* WU1 */
	case MMP_WAKEUP_AUDIO:
		pcr = 1 << 22;
		break;
	/* WU5 */
	case MMP_WAKEUP_USB_PHY:
		pcr = 1 << 17;
		break;
	/* WU7 */
	case MMP_WAKEUP_PMIC:
		pcr = 1 << 15;
	}

	/* keep both PJ4 and SP wakeup masks consistent */
	if (enable) {
		val |= __raw_readl(MPMU_AWUCRM);
		__raw_writel(val, MPMU_AWUCRM); /* WUCRM_PJ */
		__raw_writel(val, MPMU_REG(0x4c)); /* WUCRM_SP */
		apcr_wakeups &= ~pcr;
	} else {
		val = ~val & __raw_readl(MPMU_AWUCRM);
		__raw_writel(val, MPMU_AWUCRM); /* WUCRM_PJ */
		__raw_writel(val, MPMU_REG(0x4c)); /* WUCRM_SP */
		apcr_wakeups |= pcr;
	}
}

/* secondary interrupt of INT #5 */
#define IRQ_MMP3_RTC_BASE               (IRQ_MMP2_MUX_BASE + 4)
#define IRQ_MMP3_RTC_ALARM              (IRQ_MMP3_RTC_BASE + 0)
#define IRQ_MMP3_RTC                    (IRQ_MMP3_RTC_BASE + 1)

int mmp2_set_wake(struct irq_data *d, unsigned int on)
{
	int irq = d->irq;
	struct irq_desc *desc = irq_to_desc(irq);

	if (unlikely(irq >= nr_irqs)) {
		pr_err("IRQ #%d is too high (%d max IRQs)!\n", irq, nr_irqs);
		return -EINVAL;
	}

	if (desc->action) {
		if (on)
			desc->action->flags |= IRQF_NO_SUSPEND;
		else
			desc->action->flags &= ~IRQF_NO_SUSPEND;
	}

	/* Enable the IRQ as a wakeup source */
	switch (irq) {
	case IRQ_MMP3_RTC:
	case IRQ_MMP3_RTC_ALARM:
		mmp3_set_wakeup(MMP_WAKEUP_RTC, on);
		break;
	case IRQ_MMP2_PMIC:
		mmp3_set_wakeup(MMP_WAKEUP_PMIC, on);
		break;
	case IRQ_MMP2_MMC2:
	case IRQ_MMP2_GPIO:
		/* mmc use WAKEUP2, same as GPIO wakeup source */
		mmp3_set_wakeup(MMP_WAKEUP_GPIO, on);
		break;
	}
	return 0;
}

#define pm_print(args...) printk(args)

#define MMP3_TEST_PP 0
#define MMP3_PP_TABLE_DIFF_BYIDX 0

/* low power mode Part */
struct mmp3_cpu_idle_config {
	u32 idle_config_valid_mask;
	u32 idle_config_keep_mask;
	u32 *idle_config;
	u32 *wake_status;
	u32 *intr_status;
	u32 *freq_status;
};
#define INTR_STAT ((u32 *)(GIC_CPU_VIRT_BASE + 0x18))
#define WAKE_STAT ((u32 *)(MPMU_AWUCRS))
#define MK_APMU_REG_VADDR(x) ((u32 *)APMU_REG(x))
static struct mmp3_percpu_config {
	struct mmp3_cpu_idle_config cic;
} mmp3_percpu[] = {
	[0] = {
		.cic = {
			.idle_config_valid_mask = 0x000000e2,
			.idle_config_keep_mask = 0x0deffc1d,
			.idle_config = MK_APMU_REG_VADDR(0x18),
			.wake_status = WAKE_STAT,
//			.intr_status = INTR_STAT,
//			.freq_status = &(mmp3_pmu_config.swstat_store),
		},
	},
	[1] = {
		.cic = {
			.idle_config_valid_mask = 0x00000062,
			.idle_config_keep_mask = 0x0deffc1d,
			.idle_config = MK_APMU_REG_VADDR(0x200),
			.wake_status = WAKE_STAT,
//			.intr_status = INTR_STAT,
//			.freq_status = &(mmp3_pmu_config.swstat_store),
		},
	},
	[2] = {
		.cic = {
			.idle_config_valid_mask = 0x00000062,
			.idle_config_keep_mask = 0x0deffc1d,
			.idle_config = MK_APMU_REG_VADDR(0x204),
			.wake_status = WAKE_STAT,
//			.intr_status = INTR_STAT,
//			.freq_status = &(mmp3_pmu_config.swstat_store),
		},
	},
};

struct mmp3_dmcu {
	u32 base;
	u32 table;
	int entry;
	int cs_map;
};

#define DMCU_REG(dmcu, reg) ((dmcu)->base + (reg))

static int dmcu_transact(struct mmp3_dmcu *dmcu, u32 val, int reg)
{
	if (dmcu->entry >= 32) {
		pr_err("DRAM init table overflow!\n");
		return -EIO;
	}

	__raw_writel(val, DMCU_REG(dmcu, 0x1c8));
	__raw_writel(reg, DMCU_REG(dmcu, 0x1cc));
	__raw_writel((dmcu->table << 5) | dmcu->entry | (1 << 31),
			DMCU_REG(dmcu, 0x1c0));

	dmcu->entry++;
	return 0;
}

static void mmp3_ddr3_recal_table(int mc_nr)
{
	u32 tmp;
	struct mmp3_dmcu dmcu = {
		.base = DMCU_VIRT_BASE + (mc_nr * 0x10000),
//		0,
//	};
		.table = 0,
		.entry = 0,
		.cs_map = 0,
	};

	if (__raw_readl(DMCU_REG(&dmcu, 0x10)) & 1)
		dmcu.cs_map |= (1 << 28);
	if (__raw_readl(DMCU_REG(&dmcu, 0x14)) & 1)
		dmcu.cs_map |= (1 << 29);

	/* SDRAM_CTRL14 - Halt scheduler */
	dmcu_transact(&dmcu, 2, 0x68);
	/* PHY_CTRL14 - PHY DLL reset */
	dmcu_transact(&dmcu, 1<<29, 0x24c);
	/* PHY_CTRL14 - PHY DLL update */
	dmcu_transact(&dmcu, 1<<30, 0x24c);
	/* PHY_CTRL14 - Sync 2x clock */
	dmcu_transact(&dmcu, 1<<31, 0x10000 | 0x24c);

	/* SDRAM_CTRL1 - set DLL_RESET bit */
	tmp = __raw_readl(DMCU_REG(&dmcu, 0x50)) | 0x40;
	dmcu_transact(&dmcu, tmp, 0x50);

	/* USER_COMMAND0 - Send LMR0 DLL */
	dmcu_transact(&dmcu, dmcu.cs_map | 1<<8, 0x160);
	/* USER_COMMAND0 - Send LMR2 DLL */
	dmcu_transact(&dmcu, dmcu.cs_map | 1<<10, 0x160);
	/* USER_COMMAND0 - ZQ Calibration */
	dmcu_transact(&dmcu, dmcu.cs_map | 1<<12, 0x160);
	
	/* SDRAM_CTRL14 - Resume scheduler */
	dmcu_transact(&dmcu, 0, 0x20000 | 0x68);

	/* PMUA_MC_PAR_CTRL */
	dmcu.table <<= 5;
	if (mc_nr) {
		dmcu.table <<= 3;
		tmp = 0x700;
	} else {
		tmp = 0xe0;
	}
	dmcu.table |= (__raw_readl(APMU_REG(0x11c)) & ~tmp);
	__raw_writel(dmcu.table, APMU_REG(0x11c));
}

static void mmp3_ddr3_recal_tables(void)
{
	mmp3_ddr3_recal_table(0);
	if (true /*mc2-enabled?*/)
		mmp3_ddr3_recal_table(1);
	else
		/*2 h# 190 pmua-set*/;
}

/* Low Power IDLE related function */
static inline void mmp3_mod_idle_config(struct mmp3_cpu_idle_config *cic,
			u32 target_value) {
	u32 the_value;
	the_value = readl(cic->idle_config);
	the_value &= cic->idle_config_keep_mask;
	the_value |= (target_value & cic->idle_config_valid_mask);
	writel(the_value, cic->idle_config);
}

/*#define MMP3_WAKE_ON_DVM*/
#define MMP3_PM_C1_INCG 0x0
#define MMP3_PM_C1_EXCG 0x2
#define MMP3_PM_C2_LPPD 0x62
#define MMP3_PM_C2_L1_L2_PWD 0x820004e2
#define MMP3_PM_C2_L1_PWD 0x82000462
#define MMP3_PM_C2_L1_RETENT_L2_PWD 0x800004a2
#define MMP3_PM_C2_MPPD 0x72
#define MMP3_PM_D2_L2_PWD 0x00000462

void mmp3_pm_enter_idle(int cpu)
{
	register u32 reg;
	u32 state = MMP3_PM_C1_INCG;
	struct mmp3_cpu_idle_config *cic;

	cic = &(mmp3_percpu[mmp3_smpid()].cic);

	mmp3_mod_idle_config(cic, state);
	/* no DFC in process*/
//	trace_idle_entry(state);

	/* need to make sure this configuration is on every core */
	__asm__ volatile ("mrc p15, 1, %0, c15, c1, 0" : "=r" (reg));
#if defined(MMP3_WAKE_ON_DVM)
	/* enable DVM wake up for software check */
	reg &= ~(1 << 22);
#else
	/* disable DVM wake up for software check */
	reg |= (1 << 22);
#endif
	__asm__ volatile ("mcr p15, 1, %0, c15, c1, 0" : : "r" (reg));

#if defined(CONFIG_SMP) && defined(MMP3_WAKE_ON_DVM) && defined(CONFIG_ARM_GIC)
	while (1) {
		__asm__ __volatile__ ("wfi");
		if ((__raw_readl(cic->intr_status) & 0x3ff) != 1023)
			break; /* real wake up, break loop to handle*/
	}
#else
	cpu_do_idle();
	//arch_idle();
#endif

//	trace_idle_exit(__raw_readl(cic->wake_status));
}

static void mmp3_do_idle(void)
{
	if (!need_resched())
		mmp3_pm_enter_idle(smp_processor_id());
	local_irq_enable();
}

static u32 ccic, gc, vmeta, audio_clk, audio_dsa, isld, apcr;

static void d2(void)
{
	u32 reg;

	ccic = __raw_readl(APMU_CCIC_RST);
	gc = __raw_readl(APMU_GC);
	vmeta = __raw_readl(APMU_VMETA);
	/* Disable power to other power islands: ISP, GC and VMeta */
	__raw_writel(0x00, APMU_CCIC_RST);
	__raw_writel(0x00, APMU_GC);
	__raw_writel(0x00, APMU_VMETA);

	/* Disable power to Audio island */
	audio_clk = __raw_readl(APMU_AUDIO_CLK_RES_CTRL);
	audio_dsa = __raw_readl(APMU_AUDIO_DSA);
	isld = __raw_readl(APMU_ISLD_DSPA_CTRL);
	__raw_writel(0x00, APMU_AUDIO_CLK_RES_CTRL);
	__raw_writel(0x00, APMU_AUDIO_DSA);
	__raw_writel(0x00, APMU_ISLD_DSPA_CTRL);

	reg = __raw_readl(APMU_AUDIO_SRAM_PWR);
	reg |= (0x3 << 6);
	reg |= (0x3 << 8);
	reg |= (0x3 << 10);
	__raw_writel(reg, APMU_AUDIO_SRAM_PWR);

	mmp3_ddr3_recal_tables();

	/* PJ & SP power control, wake up ports are set via apcr_wakeups */
	__raw_writel(0xbe086000 | apcr_wakeups, MPMU_CPCR);
	apcr = __raw_readl(MPMU_APCR);
	__raw_writel(0xbe086000 | apcr_wakeups, MPMU_APCR);
}

void mmp3_pm_enter_d2(void)
{
	struct mmp3_cpu_idle_config *cic;
	int core_id = mmp3_smpid();
	u32 the_value;
	u32 wake_status;

pr_err("%s\n", __func__);
	cic = &(mmp3_percpu[core_id].cic);

	d2();
	mmp3_mod_idle_config(cic, MMP3_PM_D2_L2_PWD);

	/* d2 workaround: shut down AT clock by setting bit [31]
	 * of PMUA_PJ_IDLE_CONFIG */
	the_value = readl(cic->idle_config);
	the_value &= ~(1 << 31);
	writel(the_value, cic->idle_config);

        /* workaround: keep SL2 power off */
        __raw_writel(__raw_readl(0xfe282a48) & ~(1 << 15), 0xfe282a48);
        __raw_writel(__raw_readl(0xfe282a4c) & ~(1 << 15), 0xfe282a4c);
        __raw_writel(__raw_readl(0xfe282a50) & ~(1 << 15), 0xfe282a50);

	printk("before suspend\n");
	txdbg('B');

	flush_cache_all();
	dsb();
	/* flush outer cache */
	outer_flush_all();
	dsb();
        outer_disable();

	wake_status = 0;
	if (__raw_readl(cic->wake_status) & 0x40000000) {
		wake_status = __raw_readl(cic->wake_status);
		txdbg('R');
		goto recover;
	}

	__asm__ __volatile__ ("wfi");
recover:

	/* disable irqs we still want off -- they're automatically
	 * enabled on resume.  */
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ2_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ3_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ4_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ5_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ6_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_FIQ_MSK);

	txdbg('A');

	outer_inv_all();
	dsb();
	outer_resume();
	dsb();

	printk("after resume\n");
	if (wake_status) {
		printk("suspend avoided, wake_status 0x%08x\n", wake_status);
	}

	__raw_writel(apcr, MPMU_APCR);

	/* resotre audio clocks otherwise will hang later */
	__raw_writel(audio_clk, APMU_AUDIO_CLK_RES_CTRL);
	__raw_writel(audio_dsa, APMU_AUDIO_DSA);
	__raw_writel(isld, APMU_ISLD_DSPA_CTRL);

	__raw_writel(ccic, APMU_CCIC_RST);
	__raw_writel(gc, APMU_GC);
	__raw_writel(vmeta, APMU_VMETA);

	/* re-enable AT clock */
	the_value = readl(cic->idle_config);
	the_value |= (1 << 31);
	writel(the_value, cic->idle_config);

	mmp3_mod_idle_config(cic, MMP3_PM_C1_INCG);
}

#ifdef CONFIG_SMP

void mmp3_pm_enter_c2(int cpu, int hpg)
{
	u32 state = MMP3_PM_C2_L1_PWD;
	struct mmp3_cpu_idle_config *cic;
	int core_id = mmp3_smpid();
	u32 c1_cfg, c2_cfg;

	if (atomic_read(&glb_hp_lock) && !hpg)
		return;

	cic = &(mmp3_percpu[core_id].cic);

	c2_cfg  = readl(cic->idle_config);
	c2_cfg &= cic->idle_config_keep_mask;
	c2_cfg |= (MMP3_PM_C2_L1_PWD & cic->idle_config_valid_mask);

	c1_cfg  = readl(cic->idle_config);
	c1_cfg &= cic->idle_config_keep_mask;
	c1_cfg |= (MMP3_PM_C1_INCG & cic->idle_config_valid_mask);

	/*if (core_id == 0 || core_id == 2)
		set_sync_buf(CM_CID_OFFSET, core_id);

	if (core_id == 0) {
		set_sync_buf(MP1_C1_CFG_OFFSET, c1_cfg);
		set_sync_buf(MP1_C2_CFG_OFFSET, c2_cfg);
	} else if (core_id == 1) {
		set_sync_buf(MP2_C1_CFG_OFFSET, c1_cfg);
		set_sync_buf(MP2_C2_CFG_OFFSET, c2_cfg);
	} else if (core_id == 2) {
		set_sync_buf(MM_C1_CFG_OFFSET, c1_cfg);
		set_sync_buf(MM_C2_CFG_OFFSET, c2_cfg);
	}*/

	//mmp3_enter_c2((u32)sync_buf);

	/* disable global irq of ICU for MP1, MP2, MM*/
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ1_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ2_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ3_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ4_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ5_MSK);
	__raw_writel(0x1, MMP3_ICU_GBL_IRQ6_MSK);
}

extern unsigned long c2_reserve_pa;
#define C2_RESERVE_SIZE	(1024 * 1024)
#endif

static int __init mmp3_pm_init(void)
{
//	int i, j;
	u32 ddrt;
//	struct mmp3_pmu *pmu = &mmp3_pmu_config;

#ifdef CONFIG_SMP
	/* FIXME: Here we assume all cores will be on before here! */
	num_cpus = num_online_cpus();
#endif

#if 0
	pmu->swstat_store = 0;
	pmu->swstat = &(pmu->swstat_store);
	spin_lock_init(&(pmu->mmp3_fc_spin));
	mutex_init(&(pmu->mmp3_fc_lock));
#endif

#ifdef CONFIG_MMP3
	sync_buf = __arm_ioremap(c2_reserve_pa, PAGE_SIZE, MT_UNCACHED);
	if (sync_buf == NULL) {
		pr_err("%s: failed to remap memory for C2\n", __func__);
		BUG();
	}

	memset(sync_buf, 0x0, PAGE_SIZE);

	set_sync_buf(INT_STATUS_ADDR_OFFSET, (u32)INTR_STAT);
	set_sync_buf(WAKE_STATUS_ADDR_OFFSET, (u32)WAKE_STAT);
	set_sync_buf(SGIR_ADDR_OFFSET, (u32)(GIC_DIST_VIRT_BASE + GIC_DIST_SOFTINT));
	set_sync_buf(APMU_BASE_ADDR_OFFSET, APMU_VIRT_BASE);

	coherent_state = (unsigned int *)sync_buf;
	/* we are at coherent state */
	for (i = 0; i < num_cpus; i++)
		coherent_state[i] = 1;
#endif

#if 0
	for (j = 0; j < ARRAY_SIZE(mmp3_fccs); j++) {
		mmp3_fccs[j].source =
			clk_get(NULL, mmp3_fccs[j].name);
		if (mmp3_fccs[j].source != NULL) {
			mmp3_fccs[j].frequency =
				clk_get_rate(mmp3_fccs[j].source) / 1000;
		} else {
			panic("mmp3_pm_init: invalid source %s\n",
				mmp3_fccs[j].name);
			return -1;
		}
	}
#endif

	/* 1. set bit[0] to ignore SP idle status for DFC
	 * 2. set bit[1] to mask the Moltres halt ack to DFC state machine
	 */
	__raw_writel(0x00000001, APMU_DEBUG);
	__raw_writel(0x0, APMU_DEBUG2);

	/* unmask and clear all dfc irqs */
	writel(0x0, APMU_IRWC);
	writel(0x0, APMU_IMR);

	pm_idle = mmp3_do_idle;

	/* vote SPSD*/
	__raw_writel(__raw_readl(MPMU_APCR) | (1u << 28), MPMU_APCR);

	/* fix DDR settings according to DDR module */
//	ddrt = (__raw_readl(pmu->mc_interleave) & (0x7f << 0));
	ddrt = (__raw_readl(CIU_REG(0xa0)) & (0x7f << 0));
	if (ddrt == 0) {
//		pmu->ddrdfc_trigger = MMP3_FREQCH_DRAM_CH1;
		printk(KERN_INFO "Dual MC disabled\n");
	} else {
//		pmu->ddrdfc_trigger = MMP3_FREQCH_DRAM;
		printk(KERN_INFO "Dual MC enabled, config 0x%x\n", ddrt);
	}

#if 0
	for (i = 0; i < pmu->ppscnt; i++)
		mmp3_freq_plan_cal(pmu, &(pmu->pps[i]));
#endif

#if MMP3_PP_TABLE_DIFF_BYIDX
	/* process same speed, assume khz goes up only and real diff is big */
	for (j = 0; j < ARRAY_SIZE(pmu->pps[0].khz); j++) {
		u32 curkhz = pmu->pps[0].khz[j];
		for (i = 1; i < pmu->ppscnt; i++) {
			if (curkhz == pmu->pps[i].khz[j])
				pmu->pps[i].khz[j] += i;
			else
				curkhz = pmu->pps[i].khz[j];
		}
	}
#endif

#if 0
	if (0)
		pmu->setrate = mmp3_clk_setrate_lowbar;
	else
		pmu->setrate = mmp3_clk_setrate_localized;

	mmp3_get_freq_plan(pmu, &pmu->pl_curr, true);
	pmu->pl_curr.core.op = MMP3_FREQ_OP_SHOW;
	pmu->pl_curr.dram.op = MMP3_FREQ_OP_SHOW;
	pmu->pl_curr.axi.op = MMP3_FREQ_OP_SHOW;
	mmp3_freq_plan_print_info(pmu, &pmu->pl_curr, 0);

	/* set default ddr table */
	for (j = 0; j < pmu->ppscnt; j++) {
		pmu->pps[j].dram.op = MMP3_FREQ_OP_GET;
		pmu->pps[j].dram.dsrc = pmu->pl_curr.dram.dsrc;
		pmu->pps[j].dram.pre_d = pmu->pl_curr.dram.pre_d;
		pmu->pps[j].dram.mode4x = pmu->pl_curr.dram.mode4x;
	}

	/* now let's hold source reference */
	mmp3_fccs_enable(pmu->pl_curr.core.psrc);
	mmp3_fccs_enable(pmu->pl_curr.dram.dsrc);
	mmp3_fccs_enable(pmu->pl_curr.axi.asrc);

	dfcsch = NULL;
	dfcsch_active = 0;
#endif

#if 0
	register_cpu_notifier(&mmp3_pm_cpu_notifier);

	mmp3_setfreq(MMP3_CLK_AXI_1, 250000); /* lower default fabric speed*/
#endif
	return 0;
}

postcore_initcall(mmp3_pm_init);

static int mmp3_pm_enter(suspend_state_t state)
{
	/*
	 * TODO: If any wakeup source uses thread to handle its interrupt,
	 * make sure the interrupt is enabled here.
	 */
	enable_irq_wake(IRQ_MMP2_GPIO);
	mmp3_pm_enter_d2();
	disable_irq_wake(IRQ_MMP2_GPIO);

	return 0;
}

static int mmp3_pm_valid(suspend_state_t state)
{
	return ((state == PM_SUSPEND_STANDBY) || (state == PM_SUSPEND_MEM));
}

static struct platform_suspend_ops mmp3_pm_ops = {
	.valid          = mmp3_pm_valid,
//	.prepare        = mmp3_pm_prepare,
	.enter          = mmp3_pm_enter,
//	.finish         = mmp3_pm_finish,
//	.wake           = mmp3_pm_wake,
};

static int __init mmp3_suspend_init(void)
{
	/* if (!cpu_is_mmp3()) return -EIO; */

	suspend_set_ops(&mmp3_pm_ops);

	return 0;
}
late_initcall(mmp3_suspend_init);
