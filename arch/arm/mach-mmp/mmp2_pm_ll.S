#include <linux/linkage.h>
#include <asm/assembler.h>

#define SDRAM_CTRL1			0x80
#define		DLL_RESET		1<<6

#define USER_INITIATED_COMMAND0		0x120
#define		USER_SR_REQ_ENTER	1<<6	
#define		USER_SR_REQ_EXIT	1<<7
#define		USER_LMR0_REQ		1<<8
#define		CHIP_SELECT_0		1<<24
#define		CHIP_SELECT_1		1<<25

#define PHY_CTRL8			0x1e0
#define		PHY_ADCM_ZNDRV_0_3	1<<20
#define		PHY_ADCM_ZNDRV_4_5	1<<21
#define		PHY_ADCM_ZNDRV_6	1<<22
#define		PHY_ADCM_ZNDRV_7	1<<23
#define		PHY_ADCM_ZPDRV_0_3	1<<24
#define		PHY_ADCM_ZPDRV_4_5	1<<25
#define		PHY_ADCM_ZPDRV_6	1<<26
#define		PHY_ADCM_ZPDRV_7	1<<27

#define	PHY_CTRL13			0x230
#define		DLL_RESET_TIMER(x)	(x)<<28

#define PHY_CTRL14			0x240
#define		PHY_PLL_RST		1<<28
#define		PHY_DLL_RST		1<<29
#define		DLL_UPDATE_EN		1<<30
#define		PHY_SYNC_EN		1<<31


#define SDRAM_CTRL14			0x7e0
#define		BLOCK_ALL_DATA_REQUESTS	1<<0


	.global do_lp, jump_to_lp_sram

@******************************************************************
@
@ jump_to_lp_sram
@
@ Inputs:
@	r0 = start address of relocated program
@	r1 = start address of stack
@	r2 = va of dmcu
@
@ Outputs:
@	None
@

jump_to_lp_sram:
	stmfd	sp!, {r1 - r12, lr}

	mov	r12, r0		@ r12 = va of do_lp
	mov	r11, r2		@ r11 = va of dmcu
	mov	r10, sp
	@ TODO: stack is unused, can nuke this arg later
	mov	sp, r1		@ r1 = stack

	@ force various translations into the TLB
	ldr	r0, [r12]
	ldr	r1, [r11, #0x110]

	@ jump into do_lp
	mov	lr, pc
	mov	pc, r12

	@ return to C code
	mov	sp, r10
	ldmfd	sp!, {r1 - r12, pc}

	.align  3
ENTRY(do_lp)
	mov	r1, #BLOCK_ALL_DATA_REQUESTS
	str	r1, [r11, #SDRAM_CTRL14]

	@ Enter self-refresh mode
	mov	r1, #USER_SR_REQ_ENTER
	str	r1, [r11, #USER_INITIATED_COMMAND0]

	ldr	r3, [r11, #PHY_CTRL8]
	bic	r1, r3, #(PHY_ADCM_ZNDRV_0_3 | PHY_ADCM_ZNDRV_4_5 | \
			PHY_ADCM_ZNDRV_6 | PHY_ADCM_ZPDRV_0_3 | \
			PHY_ADCM_ZPDRV_4_5 | PHY_ADCM_ZPDRV_6)
	str	r1, [r11, #PHY_CTRL8]

	dsb				@ data synchronization barrier
	wfi				@ wait for interrupt

	str	r3, [r11, #PHY_CTRL8]

@ The most recent init sequence that the memory controller designers gave us
@ omits PHY_SYNC_EN
@	mov	r1, #PHY_SYNC_EN
@	str	r1, [r11, #PHY_CTRL14]

	@ Maximize the DLL reset delay
	@ XXX: this will be included in newer OFWs - remove at that point.
	ldr	r1, [r11, #PHY_CTRL13]
	orr	r1, r1, #DLL_RESET_TIMER(0xf)
	str	r1, [r11, #PHY_CTRL13]

	mov	r1, #PHY_DLL_RST
	str	r1, [r11, #PHY_CTRL14]
	mov	r1, #DLL_UPDATE_EN
	str	r1, [r11, #PHY_CTRL14]

	@ Exit self-refresh mode
	mov	r1, #USER_SR_REQ_EXIT
	str	r1, [r11, #USER_INITIATED_COMMAND0]

	@ Issue a DLL reset request
	ldr	r1, [r11, #SDRAM_CTRL1]
	orr	r1, r1, #DLL_RESET
	str	r1, [r11, #SDRAM_CTRL1]
	@ Do this in two steps so as to not fill literal pool!
	ldr	r1, =USER_LMR0_REQ
	orr	r1, r1, #CHIP_SELECT_0
	str	r1, [r11, #USER_INITIATED_COMMAND0]

	@ This delay gives the DLLs in both the memory controller and the DRAM
	@ time to recalibrate themselves.  512 memory clocks is the spec for both.
	@ Empirically, 0x180 spins from uncached SRAM seems to be enough -
	@ using 0x300 for safety
	mov	r1, #0x300
1:	subs	r1, r1, #1
	bne	1b

	@ unblock data requests
	mov	r1, #0x0
	str	r1, [r11, #SDRAM_CTRL14]

	mov	pc, lr

ENTRY(do_lp_sz)
	.word	. - do_lp
