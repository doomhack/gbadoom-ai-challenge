/* The renderer's inner loops for the GBA: ARM code in IWRAM (single-cycle fetch, 32-bit) instead of
 * Thumb code in ROM. They do exactly what vanilla's R_DrawColumn / R_DrawSpan do, drawing into the
 * 240-wide gba_screen. The light tables (COLORMAP) are copied to IWRAM too, because every pixel
 * looks one up. */
#include <string.h>
#include "pico.h"
#include "gba_hw.h"
#include "doomtype.h"
#include "i_video.h"
#include "doom/r_local.h"

static uint8_t __aligned(4) iwram_colormaps[34 * 256] GBA_IWRAM_BSS;

/* Called with the COLORMAP lump; returns the copy the renderer should use. */
const lighttable_t *gba_colormaps_to_iwram(const lighttable_t *src, int size) {
    if (size > (int)sizeof(iwram_colormaps)) size = sizeof(iwram_colormaps);
    memcpy(iwram_colormaps, src, size);
    return iwram_colormaps;
}

/* gba_DrawColumn and gba_DrawSpan are hand-written ARM in gba_draw_asm.S. */

GBA_IWRAM_CODE void gba_DrawTranslatedColumn(void) {
    int count = dc_yh - dc_yl;
    if (count < 0) return;
    uint8_t *dest = gba_screen + dc_yl * GBA_SCREEN_W + dc_x;
    fixed_t fracstep = dc_iscale;
    fixed_t frac = dc_texturemid + (dc_yl - centery) * fracstep;
    const uint8_t *src = dc_source, *cmap = dc_colormap, *trans = dc_translation;
    do {
        *dest = cmap[trans[src[frac >> FRACBITS]]];
        dest += GBA_SCREEN_W;
        frac += fracstep;
    } while (count--);
}
