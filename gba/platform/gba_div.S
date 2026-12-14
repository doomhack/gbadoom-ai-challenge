/* 32-bit integer division in ARM code in IWRAM, replacing libgcc's Thumb routines in ROM.
 * The renderer divides per column (dc_iscale = 0xffffffff / scale), so this matters.
 * Shift-and-subtract, unrolled: a binary search finds the top quotient bit, then one 3-instruction
 * step per quotient bit.
 * Results match C's truncating division; division by zero returns 0. */
    .section .iwram.div, "ax", %progbits
    .arm
    .align 2

@ r0 = n / d, r1 = n % d (unsigned)
    .global __aeabi_uidivmod
    .global __aeabi_uidiv
    .global __udivsi3
    .type __aeabi_uidivmod, %function
    .type __aeabi_uidiv, %function
    .type __udivsi3, %function
__aeabi_uidivmod:
__aeabi_uidiv:
__udivsi3:
    cmp     r1, #0
    moveq   r0, #0
    bxeq    lr
    @ find the largest s with (d << s) <= n by binary search on n >> s (no overflow)
    mov     r12, r0
    mov     r3, #0
    cmp     r1, r12, lsr #16
    movls   r12, r12, lsr #16
    addls   r3, r3, #16
    cmp     r1, r12, lsr #8
    movls   r12, r12, lsr #8
    addls   r3, r3, #8
    cmp     r1, r12, lsr #4
    movls   r12, r12, lsr #4
    addls   r3, r3, #4
    cmp     r1, r12, lsr #2
    movls   r12, r12, lsr #2
    addls   r3, r3, #2
    cmp     r1, r12, lsr #1
    addls   r3, r3, #1
    @ jump into the unrolled steps at the one for bit s: each step is 3 instructions
    rsb     r3, r3, #31
    add     r3, r3, r3, lsl #1
    mov     r2, #0                  @ quotient
    add     pc, pc, r3, lsl #2
    nop
    cmp     r0, r1, lsl #31
    subcs   r0, r0, r1, lsl #31
    adc     r2, r2, r2
    cmp     r0, r1, lsl #30
    subcs   r0, r0, r1, lsl #30
    adc     r2, r2, r2
    cmp     r0, r1, lsl #29
    subcs   r0, r0, r1, lsl #29
    adc     r2, r2, r2
    cmp     r0, r1, lsl #28
    subcs   r0, r0, r1, lsl #28
    adc     r2, r2, r2
    cmp     r0, r1, lsl #27
    subcs   r0, r0, r1, lsl #27
    adc     r2, r2, r2
    cmp     r0, r1, lsl #26
    subcs   r0, r0, r1, lsl #26
    adc     r2, r2, r2
    cmp     r0, r1, lsl #25
    subcs   r0, r0, r1, lsl #25
    adc     r2, r2, r2
    cmp     r0, r1, lsl #24
    subcs   r0, r0, r1, lsl #24
    adc     r2, r2, r2
    cmp     r0, r1, lsl #23
    subcs   r0, r0, r1, lsl #23
    adc     r2, r2, r2
    cmp     r0, r1, lsl #22
    subcs   r0, r0, r1, lsl #22
    adc     r2, r2, r2
    cmp     r0, r1, lsl #21
    subcs   r0, r0, r1, lsl #21
    adc     r2, r2, r2
    cmp     r0, r1, lsl #20
    subcs   r0, r0, r1, lsl #20
    adc     r2, r2, r2
    cmp     r0, r1, lsl #19
    subcs   r0, r0, r1, lsl #19
    adc     r2, r2, r2
    cmp     r0, r1, lsl #18
    subcs   r0, r0, r1, lsl #18
    adc     r2, r2, r2
    cmp     r0, r1, lsl #17
    subcs   r0, r0, r1, lsl #17
    adc     r2, r2, r2
    cmp     r0, r1, lsl #16
    subcs   r0, r0, r1, lsl #16
    adc     r2, r2, r2
    cmp     r0, r1, lsl #15
    subcs   r0, r0, r1, lsl #15
    adc     r2, r2, r2
    cmp     r0, r1, lsl #14
    subcs   r0, r0, r1, lsl #14
    adc     r2, r2, r2
    cmp     r0, r1, lsl #13
    subcs   r0, r0, r1, lsl #13
    adc     r2, r2, r2
    cmp     r0, r1, lsl #12
    subcs   r0, r0, r1, lsl #12
    adc     r2, r2, r2
    cmp     r0, r1, lsl #11
    subcs   r0, r0, r1, lsl #11
    adc     r2, r2, r2
    cmp     r0, r1, lsl #10
    subcs   r0, r0, r1, lsl #10
    adc     r2, r2, r2
    cmp     r0, r1, lsl #9
    subcs   r0, r0, r1, lsl #9
    adc     r2, r2, r2
    cmp     r0, r1, lsl #8
    subcs   r0, r0, r1, lsl #8
    adc     r2, r2, r2
    cmp     r0, r1, lsl #7
    subcs   r0, r0, r1, lsl #7
    adc     r2, r2, r2
    cmp     r0, r1, lsl #6
    subcs   r0, r0, r1, lsl #6
    adc     r2, r2, r2
    cmp     r0, r1, lsl #5
    subcs   r0, r0, r1, lsl #5
    adc     r2, r2, r2
    cmp     r0, r1, lsl #4
    subcs   r0, r0, r1, lsl #4
    adc     r2, r2, r2
    cmp     r0, r1, lsl #3
    subcs   r0, r0, r1, lsl #3
    adc     r2, r2, r2
    cmp     r0, r1, lsl #2
    subcs   r0, r0, r1, lsl #2
    adc     r2, r2, r2
    cmp     r0, r1, lsl #1
    subcs   r0, r0, r1, lsl #1
    adc     r2, r2, r2
    cmp     r0, r1, lsl #0
    subcs   r0, r0, r1, lsl #0
    adc     r2, r2, r2
    mov     r1, r0
    mov     r0, r2
    bx      lr
    .size __aeabi_uidivmod, . - __aeabi_uidivmod

@ r0 = n / d, r1 = n % d (signed, truncating)
    .global __aeabi_idivmod
    .global __aeabi_idiv
    .global __divsi3
    .type __aeabi_idivmod, %function
    .type __aeabi_idiv, %function
    .type __divsi3, %function
__aeabi_idivmod:
__aeabi_idiv:
__divsi3:
    stmfd   sp!, {r4, lr}
    eor     r4, r0, r1              @ bit 31: quotient sign
    and     r4, r4, #0x80000000
    orr     r4, r4, r0, lsr #31     @ bit 0: remainder sign (= numerator sign)
    cmp     r0, #0
    rsblt   r0, r0, #0
    cmp     r1, #0
    rsblt   r1, r1, #0
    bl      __aeabi_uidivmod
    tst     r4, #0x80000000
    rsbne   r0, r0, #0
    tst     r4, #1
    rsbne   r1, r1, #0
    ldmfd   sp!, {r4, lr}
    bx      lr

@ uint32_t gba_fixdiv_core(uint32_t a, uint32_t b): (a << 16) / b, for FixedDiv, given (a >> 16) < b.
@ 64/32 shift-and-subtract, 5 instructions per quotient bit. The steps whose quotient bits must be 0
@ (from the bit lengths of a and b) are skipped by pre-shifting the dividend.
    .global gba_fixdiv_core
    .type gba_fixdiv_core, %function
gba_fixdiv_core:
    cmp     r0, #0
    bxeq    lr
    stmfd   sp!, {r0}
    mov     r2, #16                 @ s = 16 + log2(a) - log2(b): the quotient is < 2^(s+1)
    cmp     r0, #0x10000
    movhs   r0, r0, lsr #16
    addhs   r2, r2, #16
    cmp     r0, #0x100
    movhs   r0, r0, lsr #8
    addhs   r2, r2, #8
    cmp     r0, #0x10
    movhs   r0, r0, lsr #4
    addhs   r2, r2, #4
    cmp     r0, #0x4
    movhs   r0, r0, lsr #2
    addhs   r2, r2, #2
    cmp     r0, #2
    addhs   r2, r2, #1
    mov     r0, r1
    cmp     r0, #0x10000
    movhs   r0, r0, lsr #16
    subhs   r2, r2, #16
    cmp     r0, #0x100
    movhs   r0, r0, lsr #8
    subhs   r2, r2, #8
    cmp     r0, #0x10
    movhs   r0, r0, lsr #4
    subhs   r2, r2, #4
    cmp     r0, #0x4
    movhs   r0, r0, lsr #2
    subhs   r2, r2, #2
    cmp     r0, #2
    subhs   r2, r2, #1
    ldmfd   sp!, {r0}
    cmp     r2, #0
    movlt   r0, #0
    bxlt    lr
    cmp     r2, #31
    movgt   r2, #31
    rsb     r2, r2, #31             @ K = 31 - s steps skipped
    mov     r3, r0, lsl #16         @ r12:r3 = (a << 16) << K
    mov     r12, r0, lsr #16
    rsb     r0, r2, #32
    mov     r12, r12, lsl r2
    orr     r12, r12, r3, lsr r0
    mov     r3, r3, lsl r2
    add     r2, r2, r2, lsl #2      @ 5 instructions per step
    add     pc, pc, r2, lsl #2
    nop
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    adds    r3, r3, r3
    adcs    r12, r12, r12
    cmpcc   r12, r1
    subcs   r12, r12, r1
    orrcs   r3, r3, #1
    mov     r0, r3
    bx      lr
    .size gba_fixdiv_core, . - gba_fixdiv_core
