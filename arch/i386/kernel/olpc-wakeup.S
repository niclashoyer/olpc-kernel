.text
#include <linux/linkage.h>
#include <asm/segment.h>
#include <asm/page.h>

# OFW will remember most of the protected mode settings - we just need
# to worry about saving the current state, and then pass control to
# OFW.  The very last C setup we do will be done by olpc_setup_sleep_state()
# which will configure the wakeup events

save_registers:
        leal (%esp), %eax
        movl %eax, saved_context_esp
        movl %ebx, saved_context_ebx
        movl %ebp, saved_context_ebp
        movl %esi, saved_context_esi
        movl %edi, saved_context_edi
        pushfl ; popl saved_context_eflags
        ret


restore_registers:
        movl saved_context_ebp, %ebp
        movl saved_context_ebx, %ebx
        movl saved_context_esi, %esi
        movl saved_context_edi, %edi
        pushl saved_context_eflags ; popfl
        ret

	
ENTRY(do_olpc_suspend_lowlevel)
	call	save_processor_state
	call	save_registers
	pushl	$3
	call	olpc_setup_sleep_state
	addl	$4, %esp

#	We're ready to sleep - go, go, gadget sleep
	mov     $0xf0000,%eax
	lcall   *(%eax)
	
#	We are back - restore the stack
	movl    saved_context_esp, %esp
		
#	Jump to the return point and restore our state
	jmp	ret_point
	.p2align 4,,7
ret_point:
	call	restore_registers
	call	restore_processor_state
	ret
