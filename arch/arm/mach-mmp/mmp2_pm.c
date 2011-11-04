/*
 * This software program is licensed subject to the GNU General
 * Public License (GPL).
 * Version 2,June 1991, available at http://www.fsf.org/copyleft/gpl.html
 *
 * (C) Copyright 2009 Marvell International Ltd.
 * All Rights Reserved
 */

#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/suspend.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/err.h>
#include <linux/spinlock.h>
#include <asm/sizes.h>
#include <asm/io.h>
#include <asm/fncpy.h>
#include <asm/olpc_ofw.h>
#include <mach/sram.h>
#include <mach/mmp2.h>
#include <mach/regs-mpmu.h>
#include <mach/regs-apmu.h>
#include <mach/regs-apbc.h>
#include <mach/regs-icu.h>
#include <mach/regs-scu.h>
#include <mach/regs-timers.h>
#include <mach/mmp2_dvfm.h>

#define DDR_MEM_CTRL_BASE       0xd0000000 /* this comes from mach/pxa168fb.h */

#define WAIT while ((*(volatile unsigned long *)0xfe018014 & 0x40) == 0) {}
#define EMIT(c) *(volatile unsigned long *)0xfe018000 = (unsigned long)(c); WAIT

//#define DEBUG_MMP2_PM

#ifdef DEBUG_MMP2_PM
static void real_raw_writel(unsigned int v, unsigned int a, const char *str)
{
        pr_err("%s: %x\n", str, v);
        __raw_writel(v,a);
}
#undef __raw_writel
#define __raw_writel(v,a) real_raw_writel(v,a,#a)
#endif

static unsigned long sram_addr;
static void *va_dmcu;

static int __init map_sram(void)
{
	struct gen_pool *p;
	phys_addr_t paddr;

	p = sram_get_gpool("vsram");
	if (!p)
		return -EIO;

	sram_addr = gen_pool_alloc(p, SZ_4K);
	if (!sram_addr)
		return -ENOMEM;

	paddr = gen_pool_virt_to_phys(p, sram_addr);
	pr_info("sram: allocated 4k from %x\n", paddr);

	return 0;
}

static int mmp2_pm_valid(suspend_state_t state)
{
	/* suspend-to-RAM only */
	return state == PM_SUSPEND_MEM;
}

static u32 mpmu_apcr, idle_cfg;

static void mmp2_cpu_do_idle(void)
{
	__raw_writel(0x1, MMP2_ICU_PJ4_IRQ_GLOBAL_MASK);	/* 0x110 */
//	__raw_writel(0x1, ICU_REG(0x10c));      /* MMP2_ICU_SP_IRQ_GLOBAL_MASK */

//	EMIT('A');
	jump_to_lp_sram((void *)(sram_addr + 0xc00), (void *)(sram_addr + 0xe00), va_dmcu);
	EMIT('B');
	__raw_writel(mpmu_apcr, MPMU_APCR);		/* 0x1000 */
	__raw_writel(idle_cfg, APMU_IDLE_CFG);		/* 0x18 */
	EMIT('b');
}

static void setup_wakeup_sources(void)
{
        uint32_t awucrm;

        awucrm = 0x0;
        //awucrm |= PMUM_GSM_WAKEUPWMX;
        //awucrm |= PMUM_WCDMA_WAKEUPX;
        //awucrm |= PMUM_GSM_WAKEUPWM;
        //awucrm |= PMUM_WCDMA_WAKEUPWM;
        //awucrm |= PMUM_AP_ASYNC_INT;
        //awucrm |= PMUM_AP_FULL_IDLE;
        //awucrm |= PMUM_SDH1;
        //awucrm |= PMUM_SDH2;
        awucrm |= PMUM_KEYPRESS;
        //awucrm |= PMUM_TRACKBALL;
        //awucrm |= PMUM_NEWROTARY;
        //awucrm |= PMUM_WDT;
        awucrm |= PMUM_RTC_ALARM;
        //awucrm |= PMUM_CP_TIMER_3;
        //awucrm |= PMUM_CP_TIMER_2;
        //awucrm |= PMUM_CP_TIMER_1;
        //awucrm |= PMUM_AP2_TIMER_3;
        //awucrm |= PMUM_AP2_TIMER_2;
        //awucrm |= PMUM_AP2_TIMER_1;
        //awucrm |= PMUM_AP1_TIMER_3;
        //awucrm |= PMUM_AP1_TIMER_2;
        //awucrm |= PMUM_AP1_TIMER_1;
        awucrm |= PMUM_WAKEUP7;
        //awucrm |= PMUM_WAKEUP6;
        //awucrm |= PMUM_WAKEUP5;
        awucrm |= PMUM_WAKEUP4;
        //awucrm |= PMUM_WAKEUP3;
        awucrm |= PMUM_WAKEUP2;
        //awucrm |= PMUM_WAKEUP1;
        //awucrm |= PMUM_WAKEUP0;
//        if (state == POWER_MODE_CHIP_SLEEP) {
                awucrm |= PMUM_AP_ASYNC_INT;
                awucrm |= PMUM_AP_FULL_IDLE;
                awucrm |= PMUM_AP2_TIMER_3;
                awucrm |= PMUM_AP2_TIMER_2;
                awucrm |= PMUM_AP2_TIMER_1;
                awucrm |= PMUM_AP1_TIMER_3;
                awucrm |= PMUM_AP1_TIMER_2;
                awucrm |= PMUM_AP1_TIMER_1;
//        }

	__raw_writel(awucrm, MPMU_AWUCRM);	/* 0x104c */
}

static void mmp2_pm_enter_lowpower_mode(void)
{
	u32 val;

	__raw_writel(0xfe086000, PMUM_PCR_SP);		/* 0x0 */
	__raw_writel(0x80200020, PMUA_SP_IDLE_CFG);	/* 0x14 */

	idle_cfg = __raw_readl(APMU_IDLE_CFG);		/* 0x18 */
	val = __raw_readl(MPMU_APCR);			/* 0x1000 */
	val &= ~(0x1fff);
        mpmu_apcr = val | 0x6000;

	/* android code sets idle from f000.0300 (pre-suspend) to 
	 * f200.0300 (post-resume). */

	setup_wakeup_sources();

	/* self-refresh power down */
	__raw_writel(0x0, APMU_MC_HW_SLP_TYPE);		/* 0xb0 */

        /*
         * memory controller software sleep
         * __raw_writel(0x0, APMU_MC_SW_SLP_TYPE);
         * __raw_writel(0x1, APMU_MC_SLP_REQ);
         */

	val = idle_cfg | PMUA_MOH_PWRDWN | PMUA_MOH_IDLE | 0x000a0000;
	val &= ~(0x3 << 28);	/* enable isolation controlled by processor */
	val |= PMUA_MOH_DIS_MC_SW_REQ | PMUA_MOH_MC_WAKE_EN;	/* MC hw sleep type/auto wakeup */
	__raw_writel(val, APMU_IDLE_CFG);			/* 0x18 */

	__raw_writel(0xfe086000, MPMU_APCR);		/* 0x18 */
}

static void apbc_set_rst(unsigned int addr, bool enable_reset)
{
        unsigned int clkreg;

        clkreg = __raw_readl(addr);
        if (enable_reset)
                clkreg |= 1<<2;
        else
                clkreg &= ~(1<<2);
        __raw_writel(clkreg, addr);
}

static void pm_twsi_clk_disable(void)
{
	/* set RST in APBC_TWSIx_CLK_RST registers */
	/* just disable TWSI1 clk rather than reset it since it's needed to access PMIC onkey
	 * when system is waken up from low power mode */
#if 0
	__raw_writel(0x0, APBC_MMP2_TWSI1);
#else
	apbc_set_rst(APBC_MMP2_TWSI1, 1);
#endif
	apbc_set_rst(APBC_MMP2_TWSI2, 1);
	apbc_set_rst(APBC_MMP2_TWSI3, 1);
	apbc_set_rst(APBC_MMP2_TWSI4, 1);
	apbc_set_rst(APBC_MMP2_TWSI5, 1);
	apbc_set_rst(APBC_MMP2_TWSI6, 1);
}

static void pm_twsi_clk_enable(void)
{
	/* clear RST in APBC_TWSIx_CLK_RST registers */
#if 0
	__raw_writel(0x3, APBC_MMP2_TWSI1);     /* enable TWSI1 clk */
#else
	apbc_set_rst(APBC_MMP2_TWSI1, 0);
#endif
	apbc_set_rst(APBC_MMP2_TWSI2, 0);
	apbc_set_rst(APBC_MMP2_TWSI3, 0);
	apbc_set_rst(APBC_MMP2_TWSI4, 0);
	apbc_set_rst(APBC_MMP2_TWSI5, 0);
	apbc_set_rst(APBC_MMP2_TWSI6, 0);
}

static u32 clk_mpmu, clk_ipc, clk_thsens1;

static void pm_apbc_clk_disable(void)
{
        unsigned int clkreg;
        unsigned int rst_msk;

        rst_msk = 0x03;
/*      clkreg = __raw_readl(APBC_MMP2_GPIO);
        clkreg &= ~rst_msk;
        __raw_writel(clkreg, APBC_MMP2_GPIO); */
	clk_mpmu = __raw_readl(APBC_MMP2_MPMU);		/* 0x74 */
	clkreg  = clk_mpmu & ~rst_msk;
        __raw_writel(clkreg, APBC_MMP2_MPMU);
	clk_ipc = __raw_readl(APBC_MMP2_IPC);		/* 0x78 */
	clkreg = clk_ipc & ~rst_msk;
        __raw_writel(clkreg, APBC_MMP2_IPC);
	clk_thsens1 = __raw_readl(APBC_MMP2_THSENS1);	/* 0x90 */
	clkreg = clk_thsens1 & ~rst_msk;
        __raw_writel(clkreg, APBC_MMP2_THSENS1);

//      apbc_set_rst(APBC_MMP2_GPIO, 1);
#if 0
	apbc_set_rst(APBC_MMP2_MPMU, 1);	/* in theory, enabling reset messes w/ timer2 (used by SP PS/2) */
	clk_mpmu |= 1<<2;
#endif
        apbc_set_rst(APBC_MMP2_IPC, 1);
	clk_ipc |= 1<<2;
        apbc_set_rst(APBC_MMP2_THSENS1, 1);
	clk_thsens1 |= 1<<2;
}

static void pm_apbc_clk_enable(void)
{
 /*     clkreg = __raw_readl(APBC_MMP2_GPIO);
        clkreg |= rst_msk;
        __raw_writel(clkreg, APBC_MMP2_GPIO);*/
	__raw_writel(clk_mpmu, APBC_MMP2_MPMU);
	__raw_writel(clk_ipc, APBC_MMP2_IPC);
	__raw_writel(clk_thsens1, APBC_MMP2_THSENS1);

//      apbc_set_rst(APBC_MMP2_GPIO, 0);
        apbc_set_rst(APBC_MMP2_MPMU, 0);
        apbc_set_rst(APBC_MMP2_IPC, 0);
        apbc_set_rst(APBC_MMP2_THSENS1, 0);
}

static u32 scu_mcb;

static void pm_scu_clk_disable(void)
{
	/* close AXI fabric clock gate */
	__raw_writel(0x0, SCU_AXIFAB_CKGT_CTRL0);	/* 0x64 */
	__raw_writel(0x0, SCU_AXIFAB_CKGT_CTRL1);	/* 0x68 */

	scu_mcb = __raw_readl(SCU_MCB_CONF);		/* 0x1c */
	__raw_writel(scu_mcb | 0xf0, SCU_MCB_CONF);
}

static void pm_scu_clk_enable(void)
{
	/* open AXI fabric clock gate */
	__raw_writel(0x03003003, SCU_AXIFAB_CKGT_CTRL0);
	__raw_writel(0x00303030, SCU_AXIFAB_CKGT_CTRL1);

	__raw_writel(scu_mcb, SCU_MCB_CONF);
}

static unsigned int display1;
static u32 sdh0_clk, sdh1_clk, sdh2_clk, smc_clk, nf_clk, mspro_clk;
static u32 audio_clk, glb_clk, usb_clk, wtm_clk;
static struct clk *gc_clk;

int u2o_phy_init(u32 base);
int u2o_phy_deinit(u32 base);

static void pm_apmu_clk_disable(void)
{
        unsigned int val;

	sdh0_clk = __raw_readl(APMU_REG(0x0054));
	val = sdh0_clk & ~(0x1b);
	__raw_writel(val, APMU_REG(0x0054));

        sdh1_clk = __raw_readl(APMU_REG(0x0058));
	val = sdh1_clk & ~(0x1b);
	__raw_writel(val, APMU_REG(0x0058));

        sdh2_clk = __raw_readl(APMU_REG(0x00e8));
	val = sdh2_clk & ~(0x1b);
	__raw_writel(val, APMU_REG(0x00e8));

        smc_clk = __raw_readl(APMU_REG(0x00d4));
        val = smc_clk & ~(0x1b);
	__raw_writel(val, APMU_REG(0x00d4));

        nf_clk = __raw_readl(APMU_REG(0x0060));
        val = nf_clk & ~(0x3f);
	__raw_writel(val, APMU_REG(0x0060));

#if 0
	wtm_clk = __raw_readl(APMU_REG(0x0068));
        val = wtm_clk & ~(0x1b);
pr_err("PMUA_WTM_CLK_RES_CTRL: %x\n", val);
	__raw_writel(val, APMU_REG(0x0068));
#endif

#if 1
	if (gc_clk)
		clk_disable(gc_clk);
//	gc_clk = __raw_readl(APMU_REG(0x00cc));
//        val = gc_clk & ~(0x860f);
//pr_err("PMUA_GC_CLK_RES_CTRL: %x\n", val);
//	__raw_writel(val, APMU_REG(0x00cc));
#endif

        mspro_clk = __raw_readl(APMU_REG(0x00d8));  /* PMUA_MSPRO_CLK_RES_CTRL */
        val = mspro_clk & ~(0x3f);
        __raw_writel(val, APMU_REG(0x00d8));

	audio_clk = __raw_readl(APMU_REG(0x010c));
        val = audio_clk & ~(0x12);
	__raw_writel(val, APMU_REG(0x010c));

#if 0
	/* disable SMC */
	/* disable FSIC3 */
pr_err("PMUA_FSIC3_CLK_RES_CTRL: %x\n", 0x0);
	__raw_writel(0x0, 0xfe282900);

	/* disable audio bus clk */
pr_err("PMUA_AUDIO_CLK_RES_CTRL: %x\n", 0x0);
	__raw_writel(0x0, 0xfe28290c);

	/* disable display1 bus clk */
	val = __raw_readl(0xfe28284c);
	val &= ~(0x38);
pr_err("PMUA_DISPLAY1_CLK_RES_CTRL: %x\n", val);
	__raw_writel(val, 0xfe28284c);

	/* disable nand flash clk */
	__raw_writel(0x0, 0xfe282860);

	/* disable SMC clk */
//	val = __raw_readl(0xfe2828d4);
//	val &= ~(0x18);
//pr_err("PMUA_SMC_CLK_RES_CTRL: %x\n", val);
//	__raw_writel(0x0, 0xfe2828d4);

#if 0

	/* disable DMA clk */
pr_err("PMUA_DMA_CLK_RES_CTRL: %x\n", 0x0);
	__raw_writel(0x0, 0xfe282864);
#endif
#endif

        glb_clk = __raw_readl(APMU_REG(0x00dc));  /* PMUA_GLB_CLK_RES_CTRL */
        val = glb_clk & ~(0x1fffd);
        __raw_writel(val, APMU_REG(0x00dc));

        //__raw_writel(0x0, 0xfe282868);        /* PMUA_WTM_CLK_RES_CTRL */

	u2o_phy_deinit(AXI_VIRT_BASE + 0x07000);
	usb_clk = __raw_readl(APMU_REG(0x005c));          /* PMUA_USB_CLK_RES_CTRL */
        val = usb_clk & ~(0x9);
        __raw_writel(val, APMU_REG(0x005c));
}

static void pm_apmu_clk_enable(void)
{
        unsigned int val;

/*
13:11 < MitchBradley> jnettlet: I found that, to reenable USB after wake, I had to (a) enable clock to the USB block 
                      by writing 9 to APMU register 0x5c
13:11 < MitchBradley> (b) reset the USB hub by pulsing GPIO 146 low
13:11 < MitchBradley> (c) reinit the USB PHY (sequence of operations)
13:24 < MitchBradley> oh, there is also (d) repeat the standard platform-independent USB host controller init
*/
        val = usb_clk & ~8;
        __raw_writel(val, APMU_REG(0x005c));
	udelay(1);
	val = usb_clk;
        __raw_writel(val, APMU_REG(0x005c));
	udelay(1);
	u2o_phy_init(AXI_VIRT_BASE + 0x07000); /* XXX: move this to later in boot? */


        val = sdh0_clk;
	__raw_writel(val, APMU_REG(0x0054));

        val = sdh1_clk;
	__raw_writel(val, APMU_REG(0x0058));

        val = sdh2_clk;
	__raw_writel(val, APMU_REG(0x00e8));

        val = smc_clk;
	__raw_writel(val, APMU_REG(0x00d4));

	/* TODO: MSPro and NF should be disabled for XO */
        val = nf_clk;
	__raw_writel(val, APMU_REG(0x0060));

#if 0
        val = wtm_clk;
pr_err("PMUA_WTM_CLK_RES_CTRL: %x\n", val);
	__raw_writel(val, APMU_REG(0x0068));
#endif

#if 1
	if (gc_clk)
		clk_enable(gc_clk);
//        val = gc_clk;
//pr_err("PMUA_GC_CLK_RES_CTRL: %x\n", val);
//	__raw_writel(val, APMU_REG(0x00cc));
#endif

#if 0
        val = mspro_clk;
pr_err("PMUA_MSPRO_CLK_RES_CTRL: %x\n", val);
        __raw_writel(val, 0xfe2828d8);
#endif

        val = audio_clk;
	__raw_writel(val, APMU_REG(0x010c));

#if 0
	/* enable SMC */
pr_err("PMUA_SMC_CLK_RES_CTRL: %x\n", 0x9b);
	__raw_writel(0x9b, 0xfe2828d4);

	/* enable FSIC3 */
pr_err("PMUA_FSIC3_CLK_RES_CTRL: %x\n", 0x1b);
	__raw_writel(0x1b, 0xfe282900);

	/* enable audio bus clk */
pr_err("PMUA_AUDIO_CLK_RES_CTRL: %x\n", 0x712);
	__raw_writel(0x712, 0xfe28290c);

	/* enable display1 bus clk */
	val = __raw_readl(0xfe28284c);
	val |= 0x38;
pr_err("PMUA_DISPLAY1_CLK_RES_CTRL: %x\n", val);
	__raw_writel(val, 0xfe28284c);

	/* enable DMA clk */
pr_err("PMUA_DMA_CLK_RES_CTRL: %x\n", 0x9);
	__raw_writel(0x9, 0xfe282864);
#endif

#if 0
	/* enable nand flash clk */
pr_err("PMUA_NF_CLK_RES_CTRL: %x\n", 0xbf);
	__raw_writel(0xbf, 0xfe282860);
#endif



        val = glb_clk;
        __raw_writel(val, APMU_REG(0x00dc));

        //__raw_writel(0x1b, 0xfe282868);

}

static u32 cgr_pj, cgr_sp, isccr1, isccr2;

static void pm_mpmu_clk_disable(void)
{
        unsigned int val;

        /* disable clocks in MPMU_CGR_PJ register, except clock for APMU_PLL1, APMU_PLL1_2 and AP_26M*/
	cgr_pj = __raw_readl(MPMU_ACGR);		/* 0x1024 */
	__raw_writel(0x0000a010, MPMU_ACGR);

	cgr_sp = __raw_readl(MPMU_REG(0x0024));
	__raw_writel(0x0000a010, MPMU_REG(0x0024));	/* MPMU_CGR_SP ??? */

#if 0
        /* set PLL2 in reset status */
        val = __raw_readl(MPMU_PLL2_CTRL1);
        val &= ~(1 <<29);
        __raw_writel(val, MPMU_PLL2_CTRL1);
pr_err("PMUM_PLL2_CTRL1: %x\n", val);
#endif
        /* disable I2S clock input/output to SYSCLKx */
//pr_err("TODO: fondle PLL2 inappropriately\n");
	isccr1 = __raw_readl(MPMU_ISCCR1);				/* 0x40 */
	val = isccr1 & ~(1 << 31);
        __raw_writel(val, MPMU_ISCCR1);

	isccr2 = __raw_readl(MPMU_ISCCR2);				/* 0x44 */
	val = isccr2 & ~(1 << 31);
        __raw_writel(val, MPMU_ISCCR2);
}

static void pm_mpmu_clk_enable(void)
{
        __raw_writel(cgr_pj, MPMU_ACGR);	/* olpc: 0x818f33c.  android: 0xdffefffe */
	__raw_writel(cgr_sp, MPMU_REG(0x0024));	/* android does not reset this! */

#if 0
        val = __raw_readl(MPMU_PLL2_CTRL1);
        val |= (1 << 29);
        __raw_writel(val, MPMU_PLL2_CTRL1);
#endif

	__raw_writel(isccr1, MPMU_ISCCR1);
	__raw_writel(isccr2, MPMU_ISCCR2);
}

static void enter_ofw(void)
{
	const void *args[] = { };
	void *res[] = { };

	olpc_ofw("enter", args, res);
}

static int mmp2_pm_enter(suspend_state_t state)
{
        unsigned int temp;

//	enter_ofw();
        temp = __raw_readl(ICU_INT_CONF(IRQ_MMP2_PMIC_MUX));
        if (!(temp & ICU_INT_ROUTE_PJ4_IRQ)) {
                printk("############# %s: PMIC interrupt is handling ##############\n", __func__);
                return -EAGAIN;
        }

	/* turn off timers */
        __raw_writel(0x00, TIMERS1_VIRT_BASE + TMR_IER(0));
	__raw_writel(0x01, TIMERS1_VIRT_BASE + TMR_ICR(0));


#if 0
	/* why is this required?  who the hell knows.. */
//	__raw_writel(0x71f, APMU_REG(0x004c));	
	display1 = __raw_readl(APMU_REG(0x004c));
	temp = 0x1d0286;
//	temp = 0x0;
pr_err("PMUA_DISPLAY1_CLK_RES_CTRL: %x\n", temp);	/* 0x1fd0286 on brownstone */
	__raw_writel(temp, APMU_REG(0x004c));
#endif



        /*
         * Setting PCR_SP and SP_IDLE_CFG for dragonite.
         * May need to be moved to Wtm.
         */
	mmp2_pm_enter_lowpower_mode();

        /* 
         * PJ SRAM power down (sram power off when core issue idle)
         * idle_cfg |= PMUA_MOH_SRAM_PWRDWN;
         */

        temp = __raw_readl(APMU_SRAM_PWR_DWN);
        temp |= ((1 << 19) | (1 << 18));
        __raw_writel(temp, APMU_SRAM_PWR_DWN);

        /* 
         * TODO - need to power down sram/l2$
         * mmp2_cpu_disable_l2(0);
         * outer_cache.flush_range(0, -1ul);
         */

        /* TODO - whether need to handle low power island? */
	/* disable audio island */
	temp = 0x0;
	__raw_writel(temp, APMU_REG(0x010c));

	__raw_writel(temp, APMU_REG(0x004c));

	/* disable clocks */
	pm_twsi_clk_disable();
	pm_apbc_clk_disable();
	pm_scu_clk_disable();
	pm_apmu_clk_disable();
	pm_mpmu_clk_disable();

        mmp2_cpu_do_idle();
	EMIT('c');

	/* enable clocks */
	pm_mpmu_clk_enable();
	EMIT('C');
	pm_apmu_clk_enable();
	EMIT('D');
	pm_scu_clk_enable();
	EMIT('E');
	pm_apbc_clk_enable();
	EMIT('F');
	pm_twsi_clk_enable();

	EMIT('G');
	/* enable audio island */
	temp = 0x712;
	__raw_writel(temp, APMU_REG(0x010c));

        /*
         * mmp2_cpu_enable_l2(0);
         */

        /*
         * idle_cfg &= (~PMUA_MOH_SRAM_PWRDWN);
         */

	temp = 0x71b;
	__raw_writel(temp, APMU_REG(0x004c));

	/* turn on timers & clear irq */
        __raw_writel(0x01, TIMERS1_VIRT_BASE + TMR_IER(0));
	__raw_writel(0x01, TIMERS1_VIRT_BASE + TMR_ICR(0));
	EMIT('H');

	return 0;
}

/*
 * Called after devices are re-setup, but before processes are thawed.
 */
static void mmp2_pm_finish(void)
{
//	pm_state = PM_SUSPEND_ON;
	/*
	 * system will enable all irqs in resume_device_irqs.
 	 * so no need to enable irqs manually here.
	 * mmp2_pm_irq(1);
	 */
pr_err("%s\n", __func__);
	__raw_writel(0x1, MPMU_VRCR);
}

static struct platform_suspend_ops mmp2_pm_ops = {
	.valid		= mmp2_pm_valid,
	.enter		= mmp2_pm_enter,
	.finish		= mmp2_pm_finish,
};

static int __init mmp2_pm_init(void)
{
	unsigned long lp;

	/* XXX: verify CPU */

	suspend_set_ops(&mmp2_pm_ops);

	if (map_sram()) {
		pr_err("failed to map sram!\n");
		return -EIO;
	}
	lp = sram_addr + 0xc00;
	fncpy((void *)lp, &do_lp, do_lp_sz);
	va_dmcu = ioremap(DDR_MEM_CTRL_BASE, 0xfff);
	if (!va_dmcu) {
		pr_err("failed to ioremap DDR_MEM_CTRL base!\n");
		/* TODO: don't leak sram */
		return -EIO;

	}

	gc_clk = clk_get(NULL, "GCCLK");
	if (IS_ERR(gc_clk)) {
		pr_err("failed to get GCCLK\n");
		gc_clk = NULL;
	}

	/* use 32kHz clock instead of VCXO for slow clock */
	__raw_writel(0x5, MPMU_REG(0x0038));

	/* disable nand flash clk */
//pr_err("PMUA_NF_CLK_RES_CTRL: %x\n", 0x0);
//	__raw_writel(0x0, 0xfe282860);

	return 0;
}

late_initcall(mmp2_pm_init);
