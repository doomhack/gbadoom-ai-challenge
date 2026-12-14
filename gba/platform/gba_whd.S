/* Game data in ROM: the rp2040 WHD (levels, sounds, music; made by whd_gen) and the GBA graphics blob
   (plain textures, flats, sprites and 2D patches; made by whd_gen -gba-gfx). */
    .section .rodata.gba_whd, "a"
    .balign 4
    .global gba_whd_data
gba_whd_data:
    .incbin WHD_FILE
    .balign 4
    .global gba_gfx_data
gba_gfx_data:
    .incbin GFX_FILE
