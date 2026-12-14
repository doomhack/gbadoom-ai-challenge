@ The game data (a WHD file produced by whd_gen) is linked into ROM here.
    .section .rodata.gba_whd, "a"
    .balign 4
    .global gba_whd_data
gba_whd_data:
    .incbin WHD_FILE
    .balign 4
