@ The part of a clock change that runs while main memory sleeps (order: docs/HOW_IT_WORKS.md; written for
@ Tempo from the hardware facts there). uint32_t tempo_switch(unsigned target): r0 = the
@ M to reach, one step at a time; returns the steps made plus the SW_ bits of clock.h.
@
@ It is copied to on-chip memory and run there with interrupts off. From "memory to sleep" to
@ "memory is awake" it must touch nothing in main memory: no stack, no call, no constant from
@ outside. Its only stores to memory are the notes at its own end. It works wherever it is put. sim/arm.c runs these very bytes and holds it to that.
        .syntax unified
        .arm
        .cpu    arm926ej-s
        .section .text.tempo_switch, "ax", %progbits
        .align  5
        .global tempo_switch
        .global tempo_switch_end
        .type   tempo_switch, %function

        .equ    SPINS, 0x10000          @ reads of a register before giving up (5 ms or more)
        .equ    STEP_TICKS, 1092        @ 1/30 s for a step that takes about 0.15 ms
        .equ    LATE_TICKS, 1000        @ by the free timer: less than this and the way out came early
        .equ    SETTLE_TICKS, 21        @ 610-640 us: the OS waits 550
        .equ    INT_POWER, 0x8000
        .equ    INT_BOTH, 0x88000       @ the power controller and the OS's tick timer

@ r4 power, r5 memory, r6 interrupts, r7 timers; r8 r9 r10 r11 as found: interrupts enabled,
@ timing 1C, tick control, tick load; lr the result
tempo_switch:
        push    {r4-r11, lr}
        ldr     r4, =0x90140000
        ldr     r5, =0x90120000
        ldr     r6, =0xDC000000
        ldr     r7, =0x900D0000
        mov     lr, #0
        ldr     r8, [r6, #0x10]
        ldr     r9, [r5, #0x1C]
        ldr     r10, [r7, #0x08]
        ldr     r11, [r7, #0x00]

        @ nothing may be left in the data cache that could be written out while memory sleeps
1:      mrc     p15, 0, apsr_nzcv, c7, c10, 3
        bne     1b
        @ only the power controller, or the timer if that never comes, can end a halt
        mvn     r1, #0
        str     r1, [r6, #0x14]
        mov     r1, #INT_BOTH
        str     r1, [r6, #0x10]
        mov     r1, #0
        mcr     p15, 0, r1, c7, c10, 4  @ write buffer empty

        @ ---- memory to sleep
        mov     r1, #4
        str     r1, [r5, #0x04]
        mov     r2, #SPINS
2:      ldr     r1, [r5, #0x04]
        tst     r1, #4
        beq     .Lstep
        subs    r2, r2, #1
        bne     2b
        orr     lr, lr, #0x100          @ it won't sleep: nothing is switched
        b       .Lwake

.Lstep:   ldr     r3, [r4, #0x30]         @ r3: the clock register before this step
        mov     r1, r3, lsr #24
        and     r1, r1, #0x3F
        cmp     r1, r0
        beq     .Ltimings
        ldr     r2, [r4, #0x24]         @ clear what the last step left
        str     r2, [r4, #0x24]
        mov     r2, #SPINS
3:      ldr     r12, [r6, #0x08]
        tst     r12, #INT_POWER
        beq     4f
        subs    r2, r2, #1
        bne     3b
        orr     lr, lr, #0x800
        b       .Ltimings
4:      cmp     r1, r0
        addlo   r12, r3, #0x01000000
        subhi   r12, r3, #0x01000000
        str     r12, [r4, #0x30]
        ldr     r2, [r7, #0x24]         @ r2: when this step began
        mov     r12, #0                 @ the tick timer, once, as the way out
        str     r12, [r7, #0x08]
        mov     r12, #1
        str     r12, [r7, #0x0C]
        ldr     r12, =STEP_TICKS
        str     r12, [r7, #0x00]
        mov     r12, #0xE3
        str     r12, [r7, #0x08]
        ldr     r12, =0x10000100
        str     r12, [r4, #0x20]        @ do it
5:      mov     r12, #0
        mcr     p15, 0, r12, c7, c0, 4  @ halt until one of the two
        ldr     r12, [r6, #0x08]
        tst     r12, #INT_POWER
        bne     6f
        ldr     r12, [r4, #0x24]
        tst     r12, #0x100
        bne     6f
        ldr     r12, [r7, #0x10]
        tst     r12, #1
        beq     5b
        @ the way out has come. Is the step really late?
        ldr     r12, [r7, #0x24]
        sub     r12, r2, r12
        mov     r12, r12, lsl #16
        mov     r12, r12, lsr #16
        ldr     r1, =LATE_TICKS
        cmp     r12, r1
        bhs     8f
        ldr     r1, .Learly             @ no: note it, set the way out again, go on waiting
        add     r1, r1, #1
        str     r1, .Learly
        cmp     r1, #0x100
        bhs     8f
        str     r12, .Learly_at         @ and what there is to see: when, which step, the timer
        str     lr, .Learly_step
        ldr     r1, [r7, #0x04]
        str     r1, .Learly_value
        ldr     r1, [r7, #0x08]
        str     r1, .Learly_control
        mov     r1, #0
        str     r1, [r7, #0x08]
        mov     r1, #1
        str     r1, [r7, #0x0C]
        ldr     r1, =STEP_TICKS
        str     r1, [r7, #0x00]
        mov     r1, #0xE3
        str     r1, [r7, #0x08]
        b       5b
8:      str     r12, .Lwaited           @ yes: note what there is to see
        ldr     r12, [r6, #0x08]
        str     r12, .Lraw
        ldr     r12, [r4, #0x24]
        str     r12, .Lflags
        ldr     r12, [r4, #0x20]
        str     r12, .Lcontrol
        str     r3, [r4, #0x30]         @ the register tells the truth again
        tst     r12, #0x100             @ the command still going? then never a second one
        bne     9f
        ldr     r1, .Ltries
        subs    r1, r1, #1
        str     r1, .Ltries
        beq     9f
        ldr     r1, .Llost              @ it was never carried out: once more
        add     r1, r1, #1
        str     r1, .Llost
        b       .Lstep
9:      orr     lr, lr, #0x200
        b       .Ltimings

6:      ldr     r12, [r7, #0x24]        @ done; how long did it take?
        sub     r12, r2, r12
        mov     r12, r12, lsl #16
        mov     r12, r12, lsr #16
        ldr     r1, .Llongest
        cmp     r12, r1
        strhi   r12, .Llongest
        mov     r1, #3
        str     r1, .Ltries
        ldr     r12, [r4, #0x24]
        str     r12, [r4, #0x24]
        add     lr, lr, #1
        b       .Lstep

        @ the timings for the speed reached, then time to settle. (By the register: if the power
        @ controller ever said "done" without changing the speed, 288's could land on a faster
        @ clock. So a trial goes down to 288 only after seeing the speed follow.)
.Ltimings: ldr    r1, [r4, #0x30]
        mov     r1, r1, lsr #24
        and     r1, r1, #0x3F
        cmp     r1, #24
        movls   r1, #0x44
        movhi   r1, #0x55
        str     r1, [r5, #0x74]
        str     r9, [r5, #0x1C]
        ldr     r1, [r7, #0x24]
        mov     r3, #SPINS              @ (in case that timer stands still)
7:      ldr     r2, [r7, #0x24]
        sub     r2, r1, r2              @ it counts down, 16 bits
        mov     r2, r2, lsl #16
        cmp     r2, #SETTLE_TICKS << 16
        bhs     .Lwake
        subs    r3, r3, #1
        bne     7b

.Lwake:   ldr     r1, [r5, #0x04]
        tst     r1, #0x400
        tsteq   r1, #4
        beq     .Lawake
        mov     r1, #8
        str     r1, [r5, #0x04]
        mov     r2, #SPINS
8:      ldr     r1, [r5, #0x04]
        tst     r1, #8
        beq     9f
        subs    r2, r2, #1
        bne     8b
        orr     lr, lr, #0x400          @ ask again, for ever: there is no way back without memory
        b       .Lwake
9:      .rept   16                      @ as the OS does (8 there) before it uses memory
        nop
        .endr
        @ ---- memory is awake

.Lawake:  mov     r1, #0                  @ the tick and the interrupts as they were
        str     r1, [r7, #0x08]
        mov     r1, #1
        str     r1, [r7, #0x0C]
        str     r11, [r7, #0x00]
        str     r10, [r7, #0x08]
        mvn     r1, #0
        str     r1, [r6, #0x14]
        str     r8, [r6, #0x10]
        mov     r0, lr
        pop     {r4-r11, pc}
        .ltorg
        .align  5
@ SwitchNotes in clock.h: the last 12 words
.Llost:    .word 0                      @ commands given again
.Learly:   .word 0                      @ times the way out came early
.Llongest: .word 0                      @ the longest step, in 1/32768 s
.Learly_at: .word 0                     @ of the last early one
.Learly_step: .word 0
.Learly_value: .word 0
.Learly_control: .word 0
.Lwaited:  .word 0                      @ of the last late step: how long, and three registers
.Lraw:     .word 0
.Lflags:   .word 0
.Lcontrol: .word 0
.Ltries:   .word 3
tempo_switch_end:
