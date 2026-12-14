/* 32-bit integer division in ARM code in IWRAM, replacing libgcc's Thumb routines in ROM.
 * The renderer divides per column (dc_iscale = 0xffffffff / scale), so this matters.
 * Shift-and-subtract with the divisor aligned to the numerator first: one loop pass per quotient bit.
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
    mov     r3, r1                  @ r3 = divisor, shifted up below
    cmp     r3, r0, lsr #1
1:  movls   r3, r3, lsl #1
    cmpls   r3, r0, lsr #1
    bls     1b
    mov     r2, #0                  @ quotient
2:  cmp     r0, r3
    subcs   r0, r0, r3
    adc     r2, r2, r2
    mov     r3, r3, lsr #1
    cmp     r3, r1
    bhs     2b
    mov     r1, r0
    mov     r0, r2
    bx      lr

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
