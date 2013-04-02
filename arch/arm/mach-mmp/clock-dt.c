/*
 * Copyright 2012 One Laptop Per Child
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/clk.h>
#include <linux/clkdev.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/bootmem.h>
#include <linux/clk-provider.h>
#include <linux/delay.h>
#include <mach/addr-map.h>

/*
 * This file implements the Linux clock API, via the COMMON_CLK framework,
 * for Marvell PXA-derived silicon, using the device tree to populate the
 * list of clock providers.
 *
 * In PXA silicon, clocks are controlled via the main power management unit
 * clock controller (APMU) and another clock controller in the ARM
 * Peripheral Bus unit (APBC).  There is a separate register for each
 * individual clock, with various enable and reset bits, and often with
 * bits to select one of several sources for the clock.
 *
 * The device tree must have nodes for the APMU (compatible=mrvl,pxa-apmu)
 * and the APBC (compatible=mrvl,pxa-apbc).  Each of those nodes must have
 * a standard "reg" property to declare the base address of the register
 * block and a "clock-enable-registers" property to define the individual
 * clock enable registers within that block.
 *
 * This file's init function searches for those nodes and uses them to
 * add clock providers for each entry in the clock-enable-registers
 * property.  "clock-enable-registers" is a cell array of 4-tuples
 * (offset, clr_mask, value, rate), one tuple for each clock output:
 *   offset   - The offset of the enable register within the device's space
 *   clr_mask - The register bits to clear when enabling or disabling
 *   value    - The register bits to set when enabling or clear when disabling
 *   rate     - The clock rate in Hz.
 * The index within the array corresponds to the clock specifier in the
 * clock consumer's "clocks" property - see
 * Documentation/devicetree/bindings/clock/clock-bindings.txt
 */

struct clk_mmp {
	struct clk_hw	hw;
	void __iomem	*clk_rst;	/* clock reset control register */
	uint32_t	enable_val;	/* value for clock enable */
	uint32_t	mask_val;	/* mask value for clock enable */
	unsigned long	rate;
	int		enabled;
};

#define to_clk_mmp(_hw)  container_of(_hw, struct clk_mmp, hw)

static void __iomem *apmu_base;
static int apmu_is_mmp2 = 0;		/* Enables special behavior for some power islands */
static int apmu_is_mmp3 = 0;		/* Enables special behavior for some power islands */

static void __iomem *apbc_base;
static int apbc_is_mmp2 = 0;		/* Currently unused but provided for symmetry */
static int apbc_is_mmp3 = 0;		/* Currently unused but provided for symmetry */

static DEFINE_SPINLOCK(clocks_lock);

static void mmp3_audio_island_on(void)
{
	void __iomem *clock_reg = apmu_base + 0x10c;

	void __iomem *dsa_reg = apmu_base + 0x164;
	void __iomem *sram_reg = apmu_base + 0x240;
	void __iomem *dspa_reg = apmu_base + 0x1e4;
	uint32_t regval;

	__raw_writel(0x200, clock_reg);		/* Power partially on */
	udelay(10);
	__raw_writel(0x600, clock_reg);		/* Power fully on */
	udelay(10);
	__raw_writel(0x1, sram_reg);		/* SRAM partially on */
	udelay(10);
	__raw_writel(0x3, sram_reg);		/* SRAM fully on */
	udelay(10);
	__raw_writel(0x7, sram_reg);		/* Core partially on */
	udelay(10);
	__raw_writel(0xf, sram_reg);		/* Core fully on */
	udelay(10);
	__raw_writel(0x700, clock_reg);		/* Disable isolation */

	__raw_writel(0x704, clock_reg);		/* Start redundancy repair */
	do {
	} while (__raw_readl(clock_reg) & 4);	/* and wait until done */

	__raw_writel(0x1, dsa_reg);		/* Unreset AXI */
	__raw_writel(0x5, dsa_reg);		/* Unreset APB */

	regval = __raw_readl(dspa_reg);
	regval |= 0x10;
	__raw_writel(regval | 0x10, dspa_reg);	/* Enable dummy clocks to SRAMs */
	udelay(250);
	__raw_writel(regval & ~0x10, dspa_reg);	/* Disable dummy clocks to SRAMs */

	__raw_writel(0x7, dsa_reg);		/* Enable AXI clock */
	__raw_writel(0xf, dsa_reg);		/* Enable APB clock */
}

static void mmp3_audio_island_off(void)
{
	void __iomem *clock_reg = apmu_base + 0x10c;
	void __iomem *dsa_reg = apmu_base + 0x164;
	void __iomem *sram_reg = apmu_base + 0x240;

	__raw_writel(0x5, dsa_reg);		/* Disable AXI and APB clocks */
	__raw_writel(0x0, dsa_reg);		/* Reset AXI and APB clocks */
	__raw_writel(0x600, clock_reg);		/* Disable isolation */
	__raw_writel(0x3, sram_reg);		/* Core off */
	__raw_writel(0x0, sram_reg);		/* SRAM off */
	__raw_writel(0x000, clock_reg);		/* Power switch off */
}

static void mmp2_audio_island_on(void)
{
	void __iomem *clock_reg = apmu_base + 0x10c;

	__raw_writel(0x600, clock_reg);		/* Island power fully on */
	__raw_writel(0x610, clock_reg);		/* Enable clock */
	__raw_writel(0x710, clock_reg);		/* Disable isolation */
	__raw_writel(0x712, clock_reg);		/* Release reset */
}

static void mmp2_audio_island_off(void)
{
	void __iomem *clock_reg = apmu_base + 0x10c;
	__raw_writel(0x710, clock_reg);		/* Set peripheral reset */
	__raw_writel(0x610, clock_reg);		/* Enable isolation */
	__raw_writel(0x600, clock_reg);		/* Disable clock */
	__raw_writel(0x000, clock_reg);		/* Power off */
}

static void clk_mmp_enable_audio(void __iomem *clk_reg)
{
	if (apmu_is_mmp3)
		mmp3_audio_island_on();
	if (apmu_is_mmp2)
		mmp2_audio_island_on();
}

static void clk_mmp_disable_audio(void __iomem *clk_reg)
{
	if (apmu_is_mmp3)
		mmp3_audio_island_off();
	if (apmu_is_mmp2)
		mmp2_audio_island_off();
}


static void mmp3_camera_island_on(void)
{
	void __iomem *island_ctl = apmu_base + 0x1fc;

	/* The MMP3 docs suggest sleeping for 10us below.
	 * However, a sample XDB script from Marvell used 10ms, and we also
	 * found that sleeping for only 10us sometimes hangs the system
	 * while executing this function. So we use 10ms too. */

	__raw_writel(0, island_ctl);		/* Island power off */
	__raw_writel(0x200, island_ctl);	/* Island power partially on */
	mdelay(10);
	__raw_writel(0x400, island_ctl);	/* Island power fully on */
	mdelay(10);
	__raw_writel(0x700, island_ctl);	/* Island un-isolated */
}

static void mmp3_camera_island_off(void)
{
	void __iomem *island_ctl = apmu_base + 0x1fc;

	__raw_writel(0, island_ctl);		/* Island power off */
}

#define GC2D_CLK_DIV(n)         ((n & 0xF) << 28)
#define GC2D_CLK_DIV_MSK        GC2D_CLK_DIV(0xF)
#define GC2D_CLK_SRC_SEL(n)     ((n & 3) << 12)
#define GC2D_CLK_SRC_SEL_MSK    GC2D_CLK_SRC_SEL(3)
#define GC2D_AXICLK_EN          (1u << 19)
#define GC2D_AXI_RST_N          (1u << 18)

#define GC3D_CLK_DIV(n)         ((n & 0xF) << 24)
#define GC3D_CLK_DIV_MSK        GC3D_CLK_DIV(0xF)
#define GC3D_CLK_SRC_SEL(n)     ((n & 3) << 6)
#define GC3D_CLK_SRC_SEL_MSK    GC3D_CLK_SRC_SEL(3)
#define GC3D_ACLK_SEL(n)        ((n & 3) << 4)
#define GC3D_ACLK_SEL_MSK       GC3D_ACLK_SEL(3)
#define GC3D_AXICLK_EN          (1u << 2)
#define GC3D_AXI_RST_N          (1u << 0)

#define GC2D3D_CLK_EN           (1u << 3)
#define GC2D_CLK_EN             (1u << 20)
#define GC2D3D_RST_N            (1u << 1)

#define GC_PWRUP(n)             ((n & 3) << 9)
#define GC_PWRUP_MSK            GC_PWRUP(3)
#define GC_ISB                  (1u << 8)

#define GC_CLK_RATE(div2d, div3d, src, aclk)                             \
        (GC2D_CLK_DIV(div2d) | GC2D_CLK_SRC_SEL(src)              \
        | GC3D_CLK_DIV(div3d) | GC3D_CLK_SRC_SEL(src)             \
        | GC3D_ACLK_SEL(aclk))

#define GC_CLK_RATE_MSK                                         \
        (GC2D_CLK_DIV_MSK | GC2D_CLK_SRC_SEL_MSK                \
        | GC3D_CLK_DIV_MSK | GC3D_CLK_SRC_SEL_MSK               \
        | GC3D_ACLK_SEL_MSK)

#define GC_SET_BITS(set, clear) {\
        unsigned long tmp;\
        tmp = __raw_readl(apmu_base + 0xcc);\
        tmp &= ~(clear);\
        tmp |= set;\
        __raw_writel(tmp, apmu_base + 0xcc);\
}

static void mmp3_gc_island_on(void)
{
	void __iomem *island_ctl = apmu_base + 0x1f4;
	void __iomem *clk_reg = apmu_base + 0x0cc;
	unsigned long gc_rate_cfg;

        unsigned long regval;
        regval = __raw_readl(clk_reg);

	if (regval & (GC_PWRUP_MSK | GC_ISB))
		goto enable_clock; /*Pwr is already on*/

        /* 0, set to boot default value, source on PLL1*/
        writel(GC_CLK_RATE(3, 3, 0, 0), clk_reg);

        /* 1. Turn on power switches */
        regval = __raw_readl(clk_reg);
	regval = readl(clk_reg);
	regval &= ~GC_PWRUP_MSK;
	regval |= GC_PWRUP(1);
	writel(regval, clk_reg);
	udelay(10);
	regval |= GC_PWRUP(3);
	writel(regval, clk_reg);
	udelay(10);

	/* 2. disable isolation*/
	regval = readl(clk_reg);
	regval |= GC_ISB;
	writel(regval, clk_reg);

	/* 3. enable SRAM dummy clock*/
	regval = readl(island_ctl);
	regval |= (1u << 4);
	writel(regval, island_ctl);
	udelay(250);
	regval = readl(island_ctl);
	regval &= ~(1u << 4);
	writel(regval, island_ctl);

	/* 4. enable AXI clocks*/
	regval = readl(clk_reg);
	regval |= (GC3D_AXICLK_EN | GC2D_AXICLK_EN);
	writel(regval, clk_reg);

	/* 5. change source if necessary*/

	/* 6. enable GC clock */
	regval = readl(clk_reg);
	regval |= GC2D3D_CLK_EN | GC2D_CLK_EN;
	writel(regval, clk_reg);

	/* 7. deassert resets*/
	/* GC300 requires AXI reset first, not align with B0 datasheet*/
	regval = readl(clk_reg);
	regval |= (1u << 1);
	writel(regval, clk_reg);
	udelay(100);
	regval = readl(clk_reg);
	regval |= ((1u << 18) | (1u << 0));
	writel(regval, clk_reg);

	/* 8 gate clock */
	regval = readl(clk_reg);
	regval &= ~(GC2D_AXICLK_EN | GC3D_AXICLK_EN | GC2D3D_CLK_EN
			| GC2D_CLK_EN);
	writel(regval, clk_reg);

enable_clock:
        gc_rate_cfg = GC_CLK_RATE(2, 8, 0, 0); //400Mhz
        gc_rate_cfg &= GC_CLK_RATE_MSK;

        GC_SET_BITS(gc_rate_cfg, GC_CLK_RATE_MSK);
        GC_SET_BITS(GC2D_CLK_EN | GC2D3D_CLK_EN | GC2D_AXICLK_EN\
                        | GC3D_AXICLK_EN, 0);
}

static void mmp3_gc_island_off(void)
{
	void __iomem *clk_reg = apmu_base + 0x0cc;

        unsigned long regval;
        regval = __raw_readl(clk_reg);

	if ((regval & (GC_PWRUP_MSK | GC_ISB)) == 0)
		goto disable_clock; /*Pwr is already off*/

	/* 1. isolation */
	regval = readl(clk_reg);
	regval &= ~GC_ISB;
	writel(regval, clk_reg);

	/* 2. reset*/
	regval = readl(clk_reg);
	regval &= ~(GC2D_AXI_RST_N | GC3D_AXI_RST_N | GC2D3D_RST_N);
	writel(regval, clk_reg);

	/* 3. make sure clock disabled*/
	regval = readl(clk_reg);
	regval &= ~(GC2D_AXICLK_EN | GC3D_AXICLK_EN | GC2D3D_CLK_EN | GC2D_CLK_EN);
	writel(regval, clk_reg);

	/* 4. turn off power */
	regval = readl(clk_reg);
	regval &= ~GC_PWRUP_MSK;
	writel(regval, clk_reg);

disable_clock:
        GC_SET_BITS(0, GC2D_AXICLK_EN | GC3D_AXICLK_EN | GC2D3D_CLK_EN\
                        | GC2D_CLK_EN);
}

static void clk_mmp_enable_gc(void __iomem *clk_reg)
{
	if (apmu_is_mmp3) {
		mmp3_gc_island_on();
	}
}

static void clk_mmp_disable_gc(void __iomem *clk_reg)
{
	if (apmu_is_mmp3)
		mmp3_gc_island_off();
}

/* VMeta Technology Power Mode */
#define APMU_VMETA_CLK_DIV_MASK                 (0xF << 16)
#define APMU_VMETA_CLK_DIV_1                    (0x1 << 16)
#define APMU_VMETA_CLK_DIV_2                    (0x2 << 16)
#define APMU_VMETA_CLK_DIV_4                    (0x4 << 16)
#define APMU_VMETA_CLK_DIV_8                    (0x8 << 16)
#define APMU_VMETA_CLK_DIV_SHIFT                16
#define APMU_VMETA_CLK_PLL2                     (0x1 << 6)
#define APMU_VMETA_CLK_SEL_SHIFT                6
#define APMU_VMETA_ACLK_MASK                    (0x3 << 11)
#define APMU_VMETA_ACLK_SEL_SHIFT               11
/* VMeta Technology Power Up */
#define APMU_VMETA_PWRUP_ON                     (3 << 9)
#define APMU_VMETA_PWRUP_SLOW_RAMP              (1 << 9)
#define APMU_VMETA_PWRUP_MASK                   (3 << 9)
/* VMeta Technology Isolation Enable */
#define APMU_VMETA_ISB                          (1 << 8)
/* VMeta Technology Clock Select */
#define APMU_VMETA_CLK_SEL_MASK                 (3 << 6)
/* VMeta Technology Peripheral Clock Enable */
#define APMU_VMETA_CLK_EN                       (1 << 4)
/* VMeta Technology AXI Clock Enable */
#define APMU_VMETA_AXICLK_EN                    (1 << 3)
/* VMeta Technology Memory Redundancy Repair Start */
#define APMU_VMETA_REDUN_START                  (1 << 2)
/* VMeta Technology Peripheral Reset 1 */
#define APMU_VMETA_RST                          (1 << 1)
/* VMeta Technology AXI Reset */
#define APMU_VMETA_AXI_RST                      (1 << 0)
#define APMU_VMETA_CLK_RES_CTRL_DFT             (APMU_VMETA_CLK_DIV_4)

#define APMU_ISLD_CMEM_DMMYCLK_EN		(1u << 4)


static void mmp3_vmeta_island_on(void)
{
	void __iomem *island_ctl = apmu_base + 0x1f0;
	void __iomem *clk_reg = apmu_base + 0x0a4;
	unsigned int timeout;

        unsigned long regval;
        regval = readl(clk_reg);

	if (regval & (APMU_VMETA_PWRUP_ON | APMU_VMETA_ISB))
	{
		goto enable_clock; /* Pwr is already on */
	}

        /* 0, set to boot default value, source on PLL1 */
        writel(APMU_VMETA_CLK_RES_CTRL_DFT, clk_reg);

        /* 1. Turn on power switches */
        regval = __raw_readl(clk_reg);
	regval |= APMU_VMETA_PWRUP_SLOW_RAMP;
	writel(regval, clk_reg);
	udelay(10);
        regval = __raw_readl(clk_reg);
	regval |= APMU_VMETA_PWRUP_ON;
	writel(regval, clk_reg);
	udelay(10);

	/* 2. disable isolation */
	regval = readl(clk_reg);
	regval |= APMU_VMETA_ISB;
	writel(regval, clk_reg);

	/* 3. assert the redundancy repair signal */
	regval = readl(clk_reg);
	regval |= APMU_VMETA_REDUN_START;
	writel(regval, clk_reg);
	timeout = 1000;
	do {
		if (--timeout == 0) {
			WARN(1, "vmeta: REDUN_START timeout!\n");
			return;
		}
		udelay(10);
		regval = readl(clk_reg);
	} while (regval & APMU_VMETA_REDUN_START);

	/* 4. enable SRAM dummy clock */
	regval = readl(island_ctl);
	regval |= APMU_ISLD_CMEM_DMMYCLK_EN;
	writel(regval, island_ctl);
	udelay(250);
	regval = readl(island_ctl);
	regval &= ~APMU_ISLD_CMEM_DMMYCLK_EN;
	writel(regval, island_ctl);

	/* 5. enable AXI clocks */
	regval = readl(clk_reg);
	regval |= APMU_VMETA_AXICLK_EN;
	writel(regval, clk_reg);

	/* 6. enable vMeta clock */
	regval = readl(clk_reg);
	regval |= APMU_VMETA_CLK_EN;
	writel(regval, clk_reg);

	/* 7. deassert resets*/
	regval = readl(clk_reg);
	regval |= APMU_VMETA_AXI_RST;
	writel(regval, clk_reg);

	regval = readl(clk_reg);
	regval |= APMU_VMETA_RST;
	writel(regval, clk_reg);
	udelay(10);

	/* 8 gate clock */
	regval = readl(clk_reg);
	regval &= ~APMU_VMETA_CLK_EN;
	writel(regval, clk_reg);
	regval = readl(clk_reg);
	regval &= ~APMU_VMETA_AXICLK_EN;
	writel(regval, clk_reg);

enable_clock:
	regval = readl(clk_reg);
	/* vMeta clock setting */
	regval &= ~APMU_VMETA_CLK_SEL_MASK;
	regval &= ~APMU_VMETA_CLK_DIV_MASK;
	/* Until we implement clock frequency shifting we default to 400Mhz */
	regval |= (2 << APMU_VMETA_CLK_SEL_SHIFT);
	regval |= (2 << APMU_VMETA_CLK_DIV_SHIFT);
	/* vMeta bus clock setting */
	regval &= ~APMU_VMETA_ACLK_MASK;
	regval |= (2 << APMU_VMETA_ACLK_SEL_SHIFT);
	writel(regval, clk_reg);

	regval = readl(clk_reg);
	regval |= (APMU_VMETA_AXICLK_EN | APMU_VMETA_CLK_EN);
	writel(regval, clk_reg);
}

static void mmp3_vmeta_island_off(void)
{
	void __iomem *clk_reg = apmu_base + 0x0a4;

        unsigned long regval;
        regval = readl(clk_reg);

	if ((regval & (APMU_VMETA_PWRUP_ON | APMU_VMETA_ISB)) == 0)
		goto disable_clock; /*Pwr is already off*/

	/* 1. isolation */
	regval = readl(clk_reg);
	regval &= ~APMU_VMETA_ISB;
	writel(regval, clk_reg);

	/* 2. reset*/
	regval = readl(clk_reg);
	regval &= ~(APMU_VMETA_AXI_RST | APMU_VMETA_RST);
	writel(regval, clk_reg);

	/* 3. make sure clock disabled*/
	regval = readl(clk_reg);
	regval &= ~(APMU_VMETA_CLK_EN | APMU_VMETA_AXICLK_EN);
	writel(regval, clk_reg);

	/* 4. turn off power */
	regval = readl(clk_reg);
	regval &= ~APMU_VMETA_PWRUP_ON;
	writel(regval, clk_reg);

disable_clock:
	regval = readl(clk_reg);
	regval &= ~(APMU_VMETA_CLK_EN | APMU_VMETA_AXICLK_EN);
	writel(regval, clk_reg);
}

static void clk_mmp_enable_vmeta(void __iomem *clk_reg)
{
	if (apmu_is_mmp3) {
		mmp3_vmeta_island_on();
	}
}

static void clk_mmp_disable_vmeta(void __iomem *clk_reg)
{
	if (apmu_is_mmp3)
		mmp3_vmeta_island_off();
}

static void clk_mmp_enable_ccic(void __iomem *clk_reg)
{
	if (apmu_is_mmp3) {
		mmp3_camera_island_on();

		__raw_writel(0x08238, clk_reg);	/* Enable CCIC clocks */
		__raw_writel(0x1833f, clk_reg);	/* Deassert CCIC resets */
	}

	if (apmu_is_mmp2) {
		__raw_writel(0x3805b, clk_reg);	/* Deassert CCIC resets */
	}
}

static void clk_mmp_disable_ccic(void __iomem *clk_reg)
{
	__raw_writel(0, clk_reg);		/* Turn off and reset CCIC clocks */

	if (apmu_is_mmp3)
		mmp3_camera_island_off();
}

int mmp2_u2o_phy_deinit(u32 base);
int mmp2_u2o_phy_init(u32 base);
int mmp3_pxa_usb_phy_init(unsigned int base);
void mmp3_pxa_usb_phy_deinit(unsigned int base);
static void clk_mmp_enable_usb(void __iomem *clk_reg)
{
	if (apmu_is_mmp3) {
		__raw_writel(__raw_readl(clk_reg) | 0x09, clk_reg);
		mmp3_pxa_usb_phy_init((unsigned int)(AXI_VIRT_BASE + 0x07000));
	}

	if (apmu_is_mmp2) {
		// lower-level code handles clk_u2o ?
		mmp2_u2o_phy_init((unsigned int)(AXI_VIRT_BASE + 0x07000));
	}
}

static void clk_mmp_disable_usb(void __iomem *clk_reg)
{
	__raw_writel(0, clk_reg);		/* Turn off and reset CCIC clocks */

	if (apmu_is_mmp3) {
		mmp3_pxa_usb_phy_deinit((unsigned int)(AXI_VIRT_BASE + 0x07000));
		__raw_writel(__raw_readl(clk_reg) & ~0x09, clk_reg);
	}

	if (apmu_is_mmp2) {
		mmp2_u2o_phy_deinit((unsigned int)(AXI_VIRT_BASE + 0x07000));
		// lower-level code handles clk_u2o ?
	}
}

int clk_mmp_enable(struct clk_hw *hw)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);
	void __iomem *clk_reg = clk_mmp->clk_rst;
	uint32_t clk_val;

	/* XXX: Other arches disable interrupts here; do we need to? */
	spin_lock(&clocks_lock);
	if (clk_mmp->enabled++ == 0) {
		switch (clk_reg - apmu_base)
		{
		case 0x50:	/* CCIC */
			//pr_info("calling clk_mmp_enable_ccic\n");
			clk_mmp_enable_ccic(clk_reg);
			break;
		case 0x5c:	/* USB */
			clk_mmp_enable_usb(clk_reg);
			break;
		case 0xa4:	/* VMETA */
			clk_mmp_enable_vmeta(clk_reg);
			break;
		case 0xcc:	/* GC */
			clk_mmp_enable_gc(clk_reg);
			break;
		case 0xf4:	/* CCIC2 */
			clk_mmp_enable_ccic(clk_reg);
			break;
		case 0x10c:	/* AUDIO */
			//pr_info("calling clk_mmp_enable_audio\n");
			clk_mmp_enable_audio(clk_reg);
			break;
		default:
			clk_val  =  __raw_readl(clk_reg);
			clk_val &= ~clk_mmp->mask_val;
			clk_val |= clk_mmp->enable_val;
			__raw_writel(clk_val, clk_reg);
		}
        }
	spin_unlock(&clocks_lock);

	return 0;
}

void clk_mmp_disable(struct clk_hw *hw)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);
	void __iomem *clk_reg = clk_mmp->clk_rst;
	uint32_t clk_val;

	WARN_ON(clk_mmp->enabled == 0);

	/* XXX: Other arches disable interrupts here; do we need to? */
	spin_lock(&clocks_lock);
	if (--clk_mmp->enabled == 0) {
		switch (clk_reg - apmu_base)
		{
		case 0x50:	/* CCIC */
			//pr_info("calling clk_mmp_disable_ccic\n");
			clk_mmp_disable_ccic(clk_reg);
			break;
		case 0x5c:	/* USB */
			clk_mmp_disable_usb(clk_reg);
			break;
		case 0xa4:	/* VMETA */
			clk_mmp_disable_vmeta(clk_reg);
			break;
		case 0xcc:	/* GC */
			clk_mmp_disable_gc(clk_reg);
			break;
		case 0xf4:	/* CCIC2 */
			clk_mmp_disable_ccic(clk_reg);
			break;
		case 0x10c:	/* AUDIO */
			//pr_info("calling clk_mmp_disable_audio\n");
			clk_mmp_disable_audio(clk_reg);
			break;
		default:
			clk_val  =  __raw_readl(clk_reg);
			clk_val &= ~clk_mmp->mask_val;
			__raw_writel(clk_val, clk_reg);
		}
	}
	spin_unlock(&clocks_lock);
}

int clk_mmp_is_enabled(struct clk_hw *hw)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);

	return !!clk_mmp->enabled;
}

unsigned long clk_mmp_recalc_rate(struct clk_hw *hw, unsigned long parent_rate)
{
	struct clk_mmp *clk_mmp = to_clk_mmp(hw);

	return clk_mmp->rate;
}
const struct clk_ops clk_mmp_ops = {
	.enable = clk_mmp_enable,
	.disable = clk_mmp_disable,
	.is_enabled = clk_mmp_is_enabled,
	.recalc_rate = clk_mmp_recalc_rate,
};


/*
 * Each dynamically-allocated instance of clk_array contains an
 * array of clk_mmp structures specifying the set of clock enable registers
 * within a clock controllers.  The MMP2, for example, has 2 clock
 * controllers - APMU and APBC - each of which will have a clk_array.
 * The array index is the second cell of the clock consumer's
 * clock specifier <phandle, index>.  Phandle is used to locate the
 * clk_array instance, while index selects a "struct clk" therein.
 */
struct clk_array {
	int		num_clocks;
	struct clk_mmp	clks[];
};

static struct clk *pxa_of_clk_get(struct of_phandle_args *clkspec,
				     void *data)
{
	struct clk_array *clk_array = data;
	int clock_num = clkspec->args[0];

	if (clock_num >= clk_array->num_clocks) {
		pr_err("%s: clock_num %d too large for num_clocks %d\n", __func__, clock_num, clk_array->num_clocks);
		return NULL;
	}

	return (clk_array->clks[clock_num]).hw.clk;
}

static __init void pxa_of_clk_setup(struct device_node *node, void __iomem **outbase)
{
        const __be32 *enable_regs;
	struct clk *clk;
	struct clk_mmp *clk_mmp;
	int rc;
	int len;
	int num_clocks;
	int clock_num;
	struct resource res;
	void __iomem *baseaddr;
	struct clk_array *clk_array;
	struct clk_init_data init;
	const char *clockname;

	if (of_address_to_resource(node, 0, &res) != 0) {
		pr_err("%s: problem with reg property\n", __func__);
		return;
	}

	baseaddr = ioremap(res.start, resource_size(&res));
	*outbase = baseaddr;

	enable_regs = of_get_property(node, "clock-enable-registers", &len);
	if (!enable_regs || (len % (4 * sizeof(__be32)) != 0)) {
		pr_err("%s: problem with clock-enable-registers property\n", __func__);
		return;
	}
	num_clocks = len / (4 * sizeof(__be32));

	clk_array = kzalloc(sizeof(struct clk_array) + num_clocks * sizeof(struct clk_mmp), GFP_KERNEL);
	if (!clk_array) {
		pr_err("%s: kzalloc() failed\n", __func__);
		return;
	}
	clockname = of_get_property(node, "clock-output-names", NULL);
	init.ops = &clk_mmp_ops;
	init.flags = CLK_IS_ROOT;
	init.parent_names = NULL;
	init.num_parents = 0;
				  
	clk_array->num_clocks = num_clocks;
	for (clock_num = 0; clock_num < num_clocks; clock_num++) {
		clk_mmp = &(clk_array->clks[clock_num]);
		init.name = clockname;
		clockname += strlen(clockname) + 1;
		clk_mmp->hw.init = &init;
		clk_mmp->clk_rst = baseaddr + be32_to_cpup(enable_regs++);
		clk_mmp->mask_val = be32_to_cpup(enable_regs++);
		clk_mmp->enable_val = be32_to_cpup(enable_regs++);
		clk_mmp->rate = be32_to_cpup(enable_regs++);
		clk = clk_register(NULL, &clk_mmp->hw);
		if (IS_ERR(clk)) {
			pr_err("%s: clk_register() failed\n", __func__);
			return;
		}
		clk_prepare(clk);
	}

	rc = of_clk_add_provider(node, pxa_of_clk_get, clk_array);
	if (rc) {
		pr_err("%s: of_clk_add_provider() failed\n", __func__);
		return;
	}
	return;
}

static __init void pxa_of_clk_apmu_setup(struct device_node *node)
{
	//pr_info("matched_pxa_of_clk_apmu_setup\n");
	apmu_is_mmp3 = 1;			/* XXX temporary compatibility - remove before upstreaming */
	pxa_of_clk_setup(node, &apmu_base);
}

static __init void pxa_of_clk_apbc_setup(struct device_node *node)
{
	//pr_info("matched_pxa_of_clk_apbc_setup\n");
	pxa_of_clk_setup(node, &apbc_base);
}

static __init void mmp2_of_clk_apmu_setup(struct device_node *node)
{
	//pr_info("matched_mmp2_of_clk_apmu_setup\n");
	apmu_is_mmp2 = 1;
	pxa_of_clk_setup(node, &apmu_base);
}

static __init void mmp2_of_clk_apbc_setup(struct device_node *node)
{
	//pr_info("matched_mmp2_of_clk_apbc_setup\n");
	apbc_is_mmp2 = 1;
	pxa_of_clk_setup(node, &apbc_base);
}

static __init void mmp3_of_clk_apmu_setup(struct device_node *node)
{
	//pr_info("matched_mmp3_of_clk_apmu_setup\n");
	apmu_is_mmp3 = 1;
	pxa_of_clk_setup(node, &apmu_base);
}

static __init void mmp3_of_clk_apbc_setup(struct device_node *node)
{
	//pr_info("matched_mmp3_of_clk_apbc_setup\n");
	apbc_is_mmp3 = 1;
	pxa_of_clk_setup(node, &apbc_base);
}

static const __initconst struct of_device_id clk_match[] = {
	{ .compatible = "marvell,mmp3-apmu", .data = mmp3_of_clk_apmu_setup, },
	{ .compatible = "marvell,mmp3-apbc", .data = mmp3_of_clk_apbc_setup, },
	{ .compatible = "marvell,mmp2-apmu", .data = mmp2_of_clk_apmu_setup, },
	{ .compatible = "marvell,mmp2-apbc", .data = mmp2_of_clk_apbc_setup, },
	{ .compatible = "mrvl,pxa-apmu", .data = pxa_of_clk_apmu_setup, },
	{ .compatible = "mrvl,pxa-apbc", .data = pxa_of_clk_apbc_setup, },
	{}
};

void __init pxa_clocks_init(void)
{
	of_clk_init(clk_match);
}
EXPORT_SYMBOL(pxa_clocks_init);
