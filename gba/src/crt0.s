@ GBA cartridge header and startup. The Nintendo logo is left zero here;
@ tools/gbafix.py fills the header checksum (real hardware also needs the logo: run devkitPro gbafix).
    .section .crt0, "ax"
    .arm
    .global _start
_start:
    b       reset
    .fill   156, 1, 0           @ logo (filled by gbafix)
    .ascii  "AIDOOM\0\0\0\0\0\0"    @ title, 12 bytes
    @ game code: flashcart loaders look it up in save-type tables keyed by commercial codes ("AIDE" is
    @ Space Invaders there, which made the EZ-Flash Omega give us EEPROM and map only 16 MB). Commercial
    @ codes start with a letter, so a leading digit cannot collide.
    .ascii  "0AID"
    .ascii  "00"                @ maker code
    .byte   0x96, 0, 0          @ fixed value, unit code, device type
    .fill   7, 1, 0
    .byte   0                   @ version
    .byte   0                   @ complement checksum (gbafix)
    .fill   2, 1, 0
reset:
    mov     r0, #0x12           @ IRQ mode stack
    msr     cpsr_c, r0
    ldr     sp, =0x03007FA0
    mov     r0, #0x1F           @ System mode stack
    msr     cpsr_c, r0
    ldr     sp, =0x03007F00
    @ ROM waitstates: SRAM 4, WS0 3/1, prefetch on
    ldr     r0, =0x04000204
    ldr     r1, =0x4317
    strh    r1, [r0]
    ldr     r0, =__iwram_lma
    ldr     r1, =__iwram_start
    ldr     r2, =__iwram_end
    bl      copy
    ldr     r0, =__ewram_lma
    ldr     r1, =__ewram_start
    ldr     r2, =__ewram_end
    bl      copy
    mov     r3, #0
    ldr     r1, =__bss_start
    ldr     r2, =__bss_end
    bl      zero
    ldr     r1, =__sbss_start
    ldr     r2, =__sbss_end
    bl      zero
    ldr     r0, =main
    mov     lr, pc
    bx      r0
1:  b       1b
copy:                           @ r0 src, r1 dst, r2 end
    cmp     r1, r2
    ldrlt   r3, [r0], #4
    strlt   r3, [r1], #4
    blt     copy
    bx      lr
zero:                           @ r1 dst, r2 end, r3 = 0
    cmp     r1, r2
    strlt   r3, [r1], #4
    blt     zero
    bx      lr
    .pool
