@ Low-level code, executed from SRAM, for deep sleep.
@
@ It is possible to put the chip into deep sleep state by executing
@ WFI directly from DRAM, because the hardware can automatically
@ invoke the self-refresh enter and exit processes while the CPU
@ is blocked inside the WFI instruction.  However, the memory address
@ and command drivers remain on during that mode, wasting power that
@ is dissipated in those drivers and their termination resistors.
@
@ To avoid that power loss (without using external hardware to put
@ the termination nets into a high-impedance state), we use software
@ to put the DRAM into self-refresh, then turn off the drivers prior
@ to executing the WFI instruction.  After the WFI returns, we turn
@ the drivers back on and take the DRAM out of self-refresh.
@
@ This software must execute from SRAM (alternatively, it could be locked
@ into L1 cache) to avoid DRAM accesses while the DRAM is in self-refresh.
@ The SRAM must be mapped non-cached.  Otherwise, a cache line refill
@ inside the code could displace a dirty L2 cache line, causing a
@ writeback to DRAM while DRAM is inaccessible.
@
@ One additional benefit of this SRAM/software strategy, compared to
@ to the WFI-from-DRAM/hardware-termination-disable strategy, is that
@ it permits us to update the memory controller's DLL upon wakeup.
@ It's possible that the hardware auto-wakeup might update the DLL
@ automatically, but the manual is unclear on that point, so it
@ seems prudent to do it explicitly.

#include <linux/linkage.h>
#include <asm/assembler.h>

#define SDRAM_CTRL1			0x80
#define		APS_EN			1<<31

#define USER_INITIATED_COMMAND0		0x120
#define		USER_SR_REQ_ENTER	1<<6	
#define		USER_SR_REQ_EXIT	1<<7

#define PHY_CTRL8			0x1e0
#define		PHY_ADCM_ZNDRV_0_3	1<<20
#define		PHY_ADCM_ZNDRV_4_5	1<<21
#define		PHY_ADCM_ZNDRV_6	1<<22
#define		PHY_ADCM_ZNDRV_7	1<<23
#define		PHY_ADCM_ZPDRV_0_3	1<<24
#define		PHY_ADCM_ZPDRV_4_5	1<<25
#define		PHY_ADCM_ZPDRV_6	1<<26
#define		PHY_ADCM_ZPDRV_7	1<<27

#define PHY_CTRL14			0x240
#define		DLL_UPDATE_EN		1<<30

#define SDRAM_CTRL14			0x7e0
#define		BLOCK_ALL_DATA_REQUESTS	1<<0


.global jump_to_lp_sram

@******************************************************************
@
@ jump_to_lp_sram
@	This wrapper executes from DRAM and calls the SRAM-resident
@	code.  This wrapper is not entirely necessary, since the
@	SRAM code (do_lp) needs no stack storage, using only
@	r0-r3, which need not be saved according to the ARM ABI.
@	do_lp could thus be called directly from C.  We retain
@	this wrapper in case do_lp should change and need additional
@	registers that would have to be saved on the stack.
@
@ Inputs:
@	r0 = start address of relocated program
@	r1 = start address of stack (unused)
@	r2 = va of dmcu
@
@ Outputs:
@	None
@

jump_to_lp_sram:
	stmfd	sp!, {lr}	@ Save registers on the DRAM stack
	
	mov	lr, pc		@ Get the return address into LR
	mov	pc, r0		@ Jump to the SRAM code

	ldmfd	sp!, {pc}	@ Restore registers and return to C code

@******************************************************************
@
@ do_lp - SRAM-resident code to perform low-level suspend/resume
@
@ Inputs:
@	r2 - va of dmcu
@ Outputs:
@	None
@ Kills:
@	r0, r1, r3
@

.global do_lp
.align  3
ENTRY(do_lp)
	@ Block external access to memory controller
	@ This is mainly precautionary, as all DMA devices should be
	@ turned off prior to the execution of this code.  If the CPU
	@ instigates any DRAM accesses (e.g. L2 cache writebacks as
	@ described above) while access is blocked, the system will hang.
	@ So it's important to get the external code right, ensuring
	@ that no accesses are attempted.
	mov	r0, #BLOCK_ALL_DATA_REQUESTS
	str	r0, [r2, #SDRAM_CTRL14]

	@ Ensure that auto-power-saving is off, as it breaks self-refresh
	ldr	r3, [r2, #SDRAM_CTRL1]	@ R3 saves old value for later
	bic	r0, r3, #APS_EN		@ Auto power saving enable off
	str	r0, [r2, #SDRAM_CTRL1]

	@ Enter self-refresh mode
	mov	r0, #USER_SR_REQ_ENTER
	str	r0, [r2, #USER_INITIATED_COMMAND0]

	@ Turn off ADCMD drivers to save power
	ldr	r1, [r2, #PHY_CTRL8]	@ R1 saves old value for later
	bic	r0, r1, #(PHY_ADCM_ZNDRV_0_3 \
			| PHY_ADCM_ZNDRV_4_5 \
			| PHY_ADCM_ZNDRV_6   \
			| PHY_ADCM_ZNDRV_7   \
			| PHY_ADCM_ZPDRV_0_3 \
			| PHY_ADCM_ZPDRV_4_5 \
			| PHY_ADCM_ZPDRV_6   \
			| PHY_ADCM_ZPDRV_7)
	str	r0, [r2, #PHY_CTRL8]

	dsb				@ data synchronization barrier
	wfi				@ wait for interrupt

	@ Restore ADCMD driver settings
	str	r1, [r2, #PHY_CTRL8]
	dsb

	@ Update the DLL delay in the SoC PHY
	mov	r0, #DLL_UPDATE_EN
	str	r0, [r2, #PHY_CTRL14]

	@ Exit self-refresh mode
	mov	r0, #USER_SR_REQ_EXIT
	str	r0, [r2, #USER_INITIATED_COMMAND0]

	@ Restore auto-power-saving bit
	str	r3, [r2, #SDRAM_CTRL1]

	@ Unblock external access to memory controller
	mov	r0, #0x0
	str	r0, [r2, #SDRAM_CTRL14]

	mov	pc, lr

ENTRY(do_lp_sz)
	.word	. - do_lp
