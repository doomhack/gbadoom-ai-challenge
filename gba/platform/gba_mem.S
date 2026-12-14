/* memcpy and memset in ARM code in IWRAM, moving 16 bytes per ldm/stm, replacing newlib's Thumb
 * versions in ROM. The renderer copies clip arrays (drawsegs) and clears visplanes every frame. */
    .section .iwram.mem, "ax", %progbits
    .arm
    .align 2

@ void *memcpy(void *dst, const void *src, size_t n)
    .global memcpy
    .type memcpy, %function
memcpy:
    mov     r12, r0                     @ return value
    cmp     r2, #16
    blo     8f
    eor     r3, r0, r1
    tst     r3, #1
    bne     8f                          @ src and dst can't both be halfword aligned: bytes
    tst     r3, #2
    bne     6f                          @ halfword aligned only: halfwords
1:  tst     r0, #3                      @ align both to a word
    beq     2f
    ldrb    r3, [r1], #1
    strb    r3, [r0], #1
    sub     r2, r2, #1
    b       1b
2:  stmfd   sp!, {r4-r6}
    subs    r2, r2, #16
    blo     4f
3:  ldmia   r1!, {r3-r6}
    stmia   r0!, {r3-r6}
    subs    r2, r2, #16
    bhs     3b
4:  add     r2, r2, #16
    ldmfd   sp!, {r4-r6}
5:  subs    r2, r2, #4
    ldrhs   r3, [r1], #4
    strhs   r3, [r0], #4
    bhs     5b
    add     r2, r2, #4
    b       8f
6:  tst     r0, #1                      @ halfword copy
    ldrneb  r3, [r1], #1
    strneb  r3, [r0], #1
    subne   r2, r2, #1
7:  subs    r2, r2, #2
    ldrhsh  r3, [r1], #2
    strhsh  r3, [r0], #2
    bhs     7b
    add     r2, r2, #2
8:  subs    r2, r2, #1                  @ remaining bytes
    ldrhsb  r3, [r1], #1
    strhsb  r3, [r0], #1
    bhs     8b
    mov     r0, r12
    bx      lr
    .size memcpy, . - memcpy

@ void *memset(void *dst, int c, size_t n)
    .global memset
    .type memset, %function
memset:
    stmfd   sp!, {r0, r4}               @ keep dst to return it
    and     r1, r1, #0xff
    cmp     r2, #16
    blo     8f
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
1:  tst     r0, #3
    beq     2f
    strb    r1, [r0], #1
    sub     r2, r2, #1
    b       1b
2:  mov     r3, r1
    mov     r4, r1
    mov     r12, r1
    subs    r2, r2, #16
    blo     4f
3:  stmia   r0!, {r1, r3, r4, r12}
    subs    r2, r2, #16
    bhs     3b
4:  add     r2, r2, #16
5:  subs    r2, r2, #4
    strhs   r1, [r0], #4
    bhs     5b
    add     r2, r2, #4
8:  subs    r2, r2, #1
    strhsb  r1, [r0], #1
    bhs     8b
    ldmfd   sp!, {r0, r4}
    bx      lr
    .size memset, . - memset
