/* Hand-written ARM versions of the two pixel loops that take most of the frame: the wall/sprite
 * column drawer and the floor/ceiling span drawer. They run from IWRAM and give exactly the same
 * pixels as vanilla's R_DrawColumn / R_DrawSpan (and the C versions in gba_draw.c).
 *
 * Column: vanilla reads src[(frac >> 16) & 127]. Keeping frac shifted left by 9 instead puts those
 * 7 bits at the top of the register, so "ldrb [src, frac, lsr #25]" does the shift and the mask.
 * Span: the packed 16.16 x / y position of Chocolate's R_DrawSpan, pixels packed into word writes. */
    .section .iwram.draw, "ax", %progbits
    .arm
    .align 2

#define SCREEN_W 240

@ ---------------------------------------------------------------------------------------------
    .global gba_DrawColumn
    .type gba_DrawColumn, %function
gba_DrawColumn:
    ldr     r12, =dc_yl
    ldr     r0, [r12]                   @ r0 = yl
    ldr     r12, =dc_yh
    ldr     r1, [r12]
    subs    r1, r1, r0                  @ r1 = count - 1
    bxmi    lr
    stmfd   sp!, {r4-r6, lr}
    ldr     r12, =centery
    ldr     r2, [r12]
    sub     r2, r0, r2                  @ yl - centery
    ldr     r12, =dc_iscale
    ldr     r3, [r12]                   @ r3 = step
    ldr     r12, =dc_texturemid
    ldr     r4, [r12]
    mla     r2, r3, r2, r4              @ r2 = frac
    mov     r2, r2, lsl #9
    mov     r3, r3, lsl #9
    rsb     r0, r0, r0, lsl #4          @ yl * 15
    ldr     r12, =gba_frame_target
    ldr     r12, [r12]
    add     r12, r12, r0, lsl #4        @ + yl * 240
    ldr     r0, =dc_x
    ldr     r0, [r0]
    add     r0, r12, r0                 @ r0 = dest
    ldr     r12, =dc_source
    ldr     r4, [r12]                   @ r4 = src
    ldr     r12, =dc_colormap
    ldr     r5, [r12]                   @ r5 = colormap
    add     r1, r1, #1                  @ r1 = pixel count
    mov     r12, r2
    mov     r2, r3
    mov     r3, r12
    b       column_loop
    .ltorg

@ void gba_DrawColumnRaw(uint8_t *dest, int count, uint32_t step, uint32_t frac,
@                        const uint8_t *src, const uint8_t *colormap)
@ count > 0 pixels; frac and step are vanilla's dc_ values shifted left by 9.
    .global gba_DrawColumnRaw
    .type gba_DrawColumnRaw, %function
gba_DrawColumnRaw:
    stmfd   sp!, {r4-r6, lr}
    ldr     r4, [sp, #16]
    ldr     r5, [sp, #20]
column_loop:                            @ r0 dest, r1 count, r2 step, r3 frac, r4 src, r5 cmap
    ands    r12, r1, #3                 @ do count % 4 pixels first, then groups of 4
    beq     2f
1:  ldrb    r6, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r6, [r5, r6]
    strb    r6, [r0], #SCREEN_W
    subs    r12, r12, #1
    bne     1b
2:  movs    r1, r1, lsr #2
    beq     4f
3:  ldrb    r6, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r12, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r6, [r5, r6]
    ldrb    r12, [r5, r12]
    strb    r6, [r0], #SCREEN_W
    strb    r12, [r0], #SCREEN_W
    ldrb    r6, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r12, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r6, [r5, r6]
    ldrb    r12, [r5, r12]
    strb    r6, [r0], #SCREEN_W
    strb    r12, [r0], #SCREEN_W
    subs    r1, r1, #1
    bne     3b
4:  ldmfd   sp!, {r4-r6, lr}
    bx      lr
    .size gba_DrawColumnRaw, . - gba_DrawColumnRaw
    .ltorg

@ ---------------------------------------------------------------------------------------------
@ One span pixel into \out: spot = ((pos >> 4) & 0xfc0) | (pos >> 26); out = cmap[src[spot]]
.macro SPAN_PIXEL out
    and     \out, r7, r2, lsr #4
    add     \out, \out, r2, lsr #26
    ldrb    \out, [r4, \out]
    add     r2, r2, r3
    ldrb    \out, [r5, \out]
.endm

    .global gba_DrawSpan
    .type gba_DrawSpan, %function
gba_DrawSpan:
    stmfd   sp!, {r4-r9, lr}
    ldr     r12, =ds_xfrac
    ldr     r0, [r12]
    ldr     r12, =ds_yfrac
    ldr     r1, [r12]
    mov     r0, r0, lsl #10
    mov     r0, r0, lsr #16
    mov     r1, r1, lsl #10
    mov     r1, r1, lsr #16
    orr     r2, r1, r0, lsl #16         @ r2 = position = (xfrac<<10 & ~0xffff) | (yfrac>>6 & 0xffff)
    ldr     r12, =ds_xstep
    ldr     r0, [r12]
    ldr     r12, =ds_ystep
    ldr     r1, [r12]
    mov     r0, r0, lsl #10
    mov     r0, r0, lsr #16
    mov     r1, r1, lsl #10
    mov     r1, r1, lsr #16
    orr     r3, r1, r0, lsl #16         @ r3 = step
    ldr     r12, =ds_y
    ldr     r0, [r12]
    rsb     r0, r0, r0, lsl #4
    ldr     r12, =gba_frame_target
    ldr     r12, [r12]
    add     r12, r12, r0, lsl #4
    ldr     r0, =ds_x1
    ldr     r0, [r0]
    ldr     r1, =ds_x2
    ldr     r1, [r1]
    sub     r1, r1, r0
    adds    r1, r1, #1                  @ r1 = count
    ble     9f
    add     r0, r12, r0                 @ r0 = dest
    ldr     r12, =ds_source
    ldr     r4, [r12]
    ldr     r12, =ds_colormap
    ldr     r5, [r12]
    mov     r7, #0xfc0
    @ align dest to a word, one pixel at a time
1:  tst     r0, #3
    beq     2f
    SPAN_PIXEL r6
    strb    r6, [r0], #1
    subs    r1, r1, #1
    bne     1b
    b       9f
2:  subs    r1, r1, #8              @ eight pixels (two words) per iteration
    bmi     6f
3:  SPAN_PIXEL r6
    SPAN_PIXEL r8
    orr     r6, r6, r8, lsl #8
    SPAN_PIXEL r8
    orr     r6, r6, r8, lsl #16
    SPAN_PIXEL r8
    orr     r6, r6, r8, lsl #24
    SPAN_PIXEL r9
    SPAN_PIXEL r8
    orr     r9, r9, r8, lsl #8
    SPAN_PIXEL r8
    orr     r9, r9, r8, lsl #16
    SPAN_PIXEL r8
    orr     r9, r9, r8, lsl #24
    stmia   r0!, {r6, r9}
    subs    r1, r1, #8
    bpl     3b
6:  adds    r1, r1, #8              @ 0-7 left
    beq     9f
    cmp     r1, #4
    blo     5f
    SPAN_PIXEL r6
    SPAN_PIXEL r8
    orr     r6, r6, r8, lsl #8
    SPAN_PIXEL r8
    orr     r6, r6, r8, lsl #16
    SPAN_PIXEL r8
    orr     r6, r6, r8, lsl #24
    str     r6, [r0], #4
    subs    r1, r1, #4
    beq     9f
5:  SPAN_PIXEL r6
    strb    r6, [r0], #1
    subs    r1, r1, #1
    bne     5b
9:  ldmfd   sp!, {r4-r9, lr}
    bx      lr
    .size gba_DrawSpan, . - gba_DrawSpan
    .ltorg

@ ---------------------------------------------------------------------------------------------
@ Low detail (vanilla's detailLevel 1): every view column is two screen pixels wide, so each
@ pixel is written as a halfword. dc_x and ds_x1/ds_x2 count view columns (half the screen width).

@ void gba_DrawColumnLowRaw(uint16_t *dest, int count, uint32_t step, uint32_t frac,
@                           const uint8_t *src, const uint8_t *colormap)
    .global gba_DrawColumnLowRaw
    .type gba_DrawColumnLowRaw, %function
gba_DrawColumnLowRaw:
    stmfd   sp!, {r4-r6, lr}
    ldr     r4, [sp, #16]
    ldr     r5, [sp, #20]
column_low_loop:                        @ r0 dest, r1 count, r2 step, r3 frac, r4 src, r5 cmap
    ands    r12, r1, #1
    beq     2f
    ldrb    r6, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r6, [r5, r6]
    orr     r6, r6, r6, lsl #8
    strh    r6, [r0], #SCREEN_W
2:  tst     r1, #2
    beq     3f
    ldrb    r6, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r12, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r6, [r5, r6]
    ldrb    r12, [r5, r12]
    orr     r6, r6, r6, lsl #8
    orr     r12, r12, r12, lsl #8
    strh    r6, [r0], #SCREEN_W
    strh    r12, [r0], #SCREEN_W
3:  movs    r1, r1, lsr #2              @ four pixels per iteration
    beq     4f
    stmfd   sp!, {r7, r8}
5:  ldrb    r6, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r12, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r7, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r8, [r4, r3, lsr #25]
    add     r3, r3, r2
    ldrb    r6, [r5, r6]
    ldrb    r12, [r5, r12]
    ldrb    r7, [r5, r7]
    ldrb    r8, [r5, r8]
    orr     r6, r6, r6, lsl #8
    orr     r12, r12, r12, lsl #8
    orr     r7, r7, r7, lsl #8
    orr     r8, r8, r8, lsl #8
    strh    r6, [r0], #SCREEN_W
    strh    r12, [r0], #SCREEN_W
    strh    r7, [r0], #SCREEN_W
    strh    r8, [r0], #SCREEN_W
    subs    r1, r1, #1
    bne     5b
    ldmfd   sp!, {r7, r8}
4:  ldmfd   sp!, {r4-r6, lr}
    bx      lr
    .size gba_DrawColumnLowRaw, . - gba_DrawColumnLowRaw

    .global gba_DrawColumnLow
    .type gba_DrawColumnLow, %function
gba_DrawColumnLow:
    ldr     r12, =dc_yl
    ldr     r0, [r12]
    ldr     r12, =dc_yh
    ldr     r1, [r12]
    subs    r1, r1, r0
    bxmi    lr
    stmfd   sp!, {r4-r6, lr}
    ldr     r12, =centery
    ldr     r2, [r12]
    sub     r2, r0, r2
    ldr     r12, =dc_iscale
    ldr     r3, [r12]
    ldr     r12, =dc_texturemid
    ldr     r4, [r12]
    mla     r12, r3, r2, r4             @ frac
    mov     r2, r3, lsl #9              @ step
    mov     r3, r12, lsl #9
    rsb     r0, r0, r0, lsl #4
    ldr     r12, =gba_frame_target
    ldr     r12, [r12]
    add     r12, r12, r0, lsl #4
    ldr     r0, =dc_x
    ldr     r0, [r0]
    add     r0, r12, r0, lsl #1         @ dest = row + 2 * dc_x
    ldr     r12, =dc_source
    ldr     r4, [r12]
    ldr     r12, =dc_colormap
    ldr     r5, [r12]
    add     r1, r1, #1
    b       column_low_loop
    .size gba_DrawColumnLow, . - gba_DrawColumnLow
    .ltorg

    .global gba_DrawSpanLow
    .type gba_DrawSpanLow, %function
gba_DrawSpanLow:
    stmfd   sp!, {r4-r9, lr}
    ldr     r12, =ds_xfrac
    ldr     r0, [r12]
    ldr     r12, =ds_yfrac
    ldr     r1, [r12]
    mov     r0, r0, lsl #10
    mov     r0, r0, lsr #16
    mov     r1, r1, lsl #10
    mov     r1, r1, lsr #16
    orr     r2, r1, r0, lsl #16
    ldr     r12, =ds_xstep
    ldr     r0, [r12]
    ldr     r12, =ds_ystep
    ldr     r1, [r12]
    mov     r0, r0, lsl #10
    mov     r0, r0, lsr #16
    mov     r1, r1, lsl #10
    mov     r1, r1, lsr #16
    orr     r3, r1, r0, lsl #16
    ldr     r12, =ds_y
    ldr     r0, [r12]
    rsb     r0, r0, r0, lsl #4
    ldr     r12, =gba_frame_target
    ldr     r12, [r12]
    add     r12, r12, r0, lsl #4
    ldr     r0, =ds_x1
    ldr     r0, [r0]
    ldr     r1, =ds_x2
    ldr     r1, [r1]
    sub     r1, r1, r0
    adds    r1, r1, #1                  @ r1 = count (view columns)
    ble     9f
    add     r0, r12, r0, lsl #1         @ dest, halfword aligned
    ldr     r12, =ds_source
    ldr     r4, [r12]
    ldr     r12, =ds_colormap
    ldr     r5, [r12]
    mov     r7, #0xfc0
    tst     r0, #2                      @ one halfword to reach word alignment
    beq     2f
    SPAN_PIXEL r6
    orr     r6, r6, r6, lsl #8
    strh    r6, [r0], #2
    subs    r1, r1, #1
    beq     9f
2:  subs    r1, r1, #4              @ four texels (two words) per iteration
    bmi     4f
3:  SPAN_PIXEL r6
    SPAN_PIXEL r8
    SPAN_PIXEL r9
    SPAN_PIXEL r12
    orr     r6, r6, r8, lsl #16     @ a | b<<16, then | itself<<8 = a a b b
    orr     r9, r9, r12, lsl #16
    orr     r6, r6, r6, lsl #8
    orr     r9, r9, r9, lsl #8
    stmia   r0!, {r6, r9}
    subs    r1, r1, #4
    bpl     3b
4:  adds    r1, r1, #4              @ 0-3 left
    beq     9f
    cmp     r1, #2
    blo     5f
    SPAN_PIXEL r6
    SPAN_PIXEL r8
    orr     r6, r6, r8, lsl #16
    orr     r6, r6, r6, lsl #8
    str     r6, [r0], #4
    subs    r1, r1, #2
    beq     9f
5:  SPAN_PIXEL r6
    orr     r6, r6, r6, lsl #8
    strh    r6, [r0], #2
9:  ldmfd   sp!, {r4-r9, lr}
    bx      lr
    .size gba_DrawSpanLow, . - gba_DrawSpanLow
    .ltorg
