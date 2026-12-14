/* The renderer's inner loops for the GBA: ARM code in IWRAM (single-cycle fetch, 32-bit) instead of
 * Thumb code in ROM. They do exactly what vanilla's R_DrawColumn / R_DrawSpan do, drawing into the
 * 240-wide gba_screen. The light tables (COLORMAP) are copied into VRAM that Mode 4 leaves unused
 * (the sprite tile area): every pixel looks one up, and VRAM reads take one cycle like IWRAM, without
 * using up IWRAM. */
#include <string.h>
#include "pico.h"
#include "gba_hw.h"
#include "doomtype.h"
#include "i_video.h"
#include "doom/r_local.h"

#define VRAM_COLORMAPS ((uint8_t *)0x06014000)   // OBJ tile VRAM, unused in Mode 4: 16 KB
#define COLORMAPS_SIZE (34 * 256)

/* Called with the COLORMAP lump; returns the copy the renderer should use. VRAM takes no byte
 * writes, so copy halfwords. */
const lighttable_t *gba_colormaps_to_iwram(const lighttable_t *src, int size) {
    if (size > COLORMAPS_SIZE) size = COLORMAPS_SIZE;
    volatile uint16_t *d = (volatile uint16_t *)VRAM_COLORMAPS;
    for (int i = 0; i < size; i += 2) d[i / 2] = (uint16_t)(src[i] | (src[i + 1] << 8));
    return VRAM_COLORMAPS;
}

/* gba_DrawColumn and gba_DrawSpan are hand-written ARM in gba_draw_asm.S. */

GBA_IWRAM_CODE void gba_DrawTranslatedColumn(void) {
    int count = dc_yh - dc_yl;
    if (count < 0) return;
    uint8_t *dest = gba_frame_target + dc_yl * GBA_SCREEN_W + dc_x;
    fixed_t fracstep = dc_iscale;
    fixed_t frac = dc_texturemid + (dc_yl - centery) * fracstep;
    const uint8_t *src = dc_source, *cmap = dc_colormap, *trans = dc_translation;
    do {
        *dest = cmap[trans[src[frac >> FRACBITS]]];
        dest += GBA_SCREEN_W;
        frac += fracstep;
    } while (count--);
}
