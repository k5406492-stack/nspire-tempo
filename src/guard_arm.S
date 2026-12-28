@ Where a program's calls to the OS (swi) arrive while Tempo's guard is on. Ndless's own handler
@ still makes every call; guard_c_before says whether to come back here after it.
@ That handler takes the call's number from the word before the return address, so to return here
@ it is given a return address inside guard_stubs: one swi (never run) and one branch per number.
@ The caller's stack holds the call's further arguments: nothing of ours may lie on it meanwhile.
        .syntax unified
        .arm
        .cpu    arm926ej-s
        .section .text.guard_swi, "ax", %progbits
        .align  2
        .global guard_swi
        .global guard_back
        .global guard_next
        .global guard_descriptor
        .type   guard_swi, %function
        .type   guard_back, %function
        .word   0x4E455854              @ the "N-ext" mark and descriptor, as before Ndless's handler
guard_descriptor: .word 0
guard_swi:
        push    {r0-r3, r12, lr}
        mov     r0, lr
        mrs     r1, spsr
        push    {r1, r2}
        ldr     r2, [sp, #8]            @ the call's first argument
        bl      guard_c_before          @ the return address to give, 0: the caller's own
        pop     {r1, r2}
        cmp     r0, #0
        strne   r0, [sp, #20]
        bicne   r1, r1, #0x20           @ (guard_stubs is ARM code)
        msr     spsr_cxsf, r1
        pop     {r0-r3, r12, lr}
        ldr     pc, guard_next
guard_next: .word 0                     @ Ndless's handler
guard_back:
        push    {r0-r3, r12, lr}
        mrs     r0, cpsr
        push    {r0, r1}
        bl      guard_c_after           @ the caller's return address
        pop     {r1, r2}
        str     r0, [sp, #20]
        msr     cpsr_f, r1              @ (compilers count on the flags surviving a call)
        pop     {r0-r3, r12, lr}
        bx      lr
