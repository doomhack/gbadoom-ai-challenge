@ GBA Doom AI Edition: the sound mixer's inner loop, and a way for the VBlank interrupt to mix on the
@ main stack.
    .section .iwram, "ax"
    .arm
    .align 2

@ uint32_t gba_mix_run(int32_t *acc, int n, const int8_t *data, uint32_t pos, uint32_t inc, uint32_t vol)
@ acc[i] += data[pos >> 12] * vol; pos += inc. vol packs right << 16 + left, so one multiply mixes both sides
@ (see gba_synth.h). Returns pos. About 13 cycles a sample, most of it the ROM read.
    .global gba_mix_run
gba_mix_run:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]           @ inc
    ldr     r5, [sp, #40]           @ vol
    subs    r1, r1, #4
    blt     2f
    cmp     r4, #0x1000             @ one input sample per output sample from a word boundary (sound
    moveq   r10, r3, lsl #18        @ effects, resampled offline): read 4 samples at a time
    cmpeq   r10, #0
    beq     5f
1:  ldmia   r0, {r6-r9}
    mov     r10, r3, lsr #12
    ldrsb   r10, [r2, r10]
    add     r3, r3, r4
    mov     r11, r3, lsr #12
    ldrsb   r11, [r2, r11]
    add     r3, r3, r4
    mla     r6, r5, r10, r6         @ the sample in Rs: the multiply ends after one cycle
    mla     r7, r5, r11, r7
    mov     r10, r3, lsr #12
    ldrsb   r10, [r2, r10]
    add     r3, r3, r4
    mov     r11, r3, lsr #12
    ldrsb   r11, [r2, r11]
    add     r3, r3, r4
    mla     r8, r5, r10, r8
    mla     r9, r5, r11, r9
    stmia   r0!, {r6-r9}
    subs    r1, r1, #4
    bge     1b
2:  adds    r1, r1, #4
    beq     4f
3:  ldr     r6, [r0]
    mov     r10, r3, lsr #12
    ldrsb   r10, [r2, r10]
    add     r3, r3, r4
    mla     r6, r5, r10, r6
    str     r6, [r0], #4
    subs    r1, r1, #1
    bne     3b
4:  mov     r0, r3
    pop     {r4-r11, lr}
    bx      lr
5:  ldmia   r0, {r6-r9}
    ldr     r10, [r2, r3, lsr #12]
    mov     r11, r10, lsl #24
    mov     r11, r11, asr #24
    mla     r6, r5, r11, r6
    mov     r11, r10, lsl #16
    mov     r11, r11, asr #24
    mla     r7, r5, r11, r7
    mov     r11, r10, lsl #8
    mov     r11, r11, asr #24
    mla     r8, r5, r11, r8
    mov     r11, r10, asr #24
    mla     r9, r5, r11, r9
    add     r3, r3, #0x4000
    stmia   r0!, {r6-r9}
    subs    r1, r1, #4
    bge     5b
    b       2b

@ void gba_mix_out(int32_t *acc, int8_t *left, int8_t *right, int n)
@ Unpacks n (a multiple of 4) accumulator words to 8-bit samples with saturation, and clears them.
@ left = (int16)w >> 6, right = (w + 0x8000) >> 22 (the low half's sign borrows from the high half).
    .macro OUTSAMPLE w, shift
    mov     r8, \w, lsl #16
    mov     r8, r8, asr #22
    add     r9, \w, #0x8000
    mov     r9, r9, asr #22
    add     r8, r8, #128            @ 0..255 when in range
    add     r9, r9, #128
    orr     r10, r8, r9
    bics    r10, r10, #255
    blne    clip
    eor     r8, r8, #128
    eor     r9, r9, #128
    .if \shift == 0
    mov     r11, r8
    mov     r12, r9
    .else
    orr     r11, r11, r8, lsl #\shift
    orr     r12, r12, r9, lsl #\shift
    .endif
    .endm
    .global gba_mix_out
gba_mix_out:
    push    {r4-r11, lr}
1:  ldmia   r0, {r4-r7}
    OUTSAMPLE r4, 0
    OUTSAMPLE r5, 8
    OUTSAMPLE r6, 16
    OUTSAMPLE r7, 24
    mov     r4, #0
    mov     r5, #0
    mov     r6, #0
    mov     r7, #0
    stmia   r0!, {r4-r7}
    str     r11, [r1], #4
    str     r12, [r2], #4
    subs    r3, r3, #4
    bgt     1b
    pop     {r4-r11, lr}
    bx      lr
clip:                               @ clamp r8, r9 to 0..255 (lr is the return address here)
    cmp     r8, #0
    movlt   r8, #0
    cmp     r8, #255
    movgt   r8, #255
    cmp     r9, #0
    movlt   r9, #0
    cmp     r9, #255
    movgt   r9, #255
    bx      lr

@ void gba_call_on_sys_stack(void (*fn)(void))
@ Called from the IRQ handler (IRQ mode, interrupts off): runs fn in System mode on the main stack, with
@ interrupts still off, because the IRQ stack is only 160 bytes.
    .global gba_call_on_sys_stack
gba_call_on_sys_stack:
    mrs     r2, cpsr
    push    {r2, lr}                @ on the IRQ stack
    mov     r1, #0x9f               @ System mode, IRQ disabled
    msr     cpsr_c, r1
    mov     r3, sp
    bic     sp, sp, #7              @ AAPCS stack alignment for the C code
    push    {r3, lr}                @ the interrupted code's sp and lr
    mov     lr, pc
    bx      r0
    pop     {r3, lr}
    mov     sp, r3
    mov     r1, #0x92               @ back to IRQ mode
    msr     cpsr_c, r1
    pop     {r2, lr}
    msr     cpsr_c, r2
    bx      lr
