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

GBA_IWRAM_CODE void gba_DrawColumn(void) {
    int count = dc_yh - dc_yl;
    if (count < 0) return;
    uint8_t *dest = gba_screen + dc_yl * GBA_SCREEN_W + dc_x;
    fixed_t fracstep = dc_iscale;
    fixed_t frac = dc_texturemid + (dc_yl - centery) * fracstep;
    const uint8_t *src = dc_source;
    const uint8_t *cmap = dc_colormap;
    count++;
    while (count >= 4) {
        dest[0] = cmap[src[(frac >> FRACBITS) & 127]]; frac += fracstep;
        dest[GBA_SCREEN_W] = cmap[src[(frac >> FRACBITS) & 127]]; frac += fracstep;
        dest[GBA_SCREEN_W * 2] = cmap[src[(frac >> FRACBITS) & 127]]; frac += fracstep;
        dest[GBA_SCREEN_W * 3] = cmap[src[(frac >> FRACBITS) & 127]]; frac += fracstep;
        dest += GBA_SCREEN_W * 4;
        count -= 4;
    }
    while (count--) {
        *dest = cmap[src[(frac >> FRACBITS) & 127]];
        dest += GBA_SCREEN_W;
        frac += fracstep;
    }
}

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

GBA_IWRAM_CODE void gba_DrawSpan(void) {
    uint32_t position = ((ds_xfrac << 10) & 0xffff0000) | ((ds_yfrac >> 6) & 0x0000ffff);
    uint32_t step = ((ds_xstep << 10) & 0xffff0000) | ((ds_ystep >> 6) & 0x0000ffff);
    uint8_t *dest = gba_screen + ds_y * GBA_SCREEN_W + ds_x1;
    const uint8_t *src = ds_source, *cmap = ds_colormap;
    int count = ds_x2 - ds_x1 + 1;
#define SPAN_PIXEL() ({ uint32_t spot = ((position >> 4) & 0x0fc0) | (position >> 26); position += step; cmap[src[spot]]; })
    /* byte writes to EWRAM cost as much as word writes: pack pixels into aligned halfwords/words */
    if (count > 0 && ((uintptr_t)dest & 1)) { *dest++ = SPAN_PIXEL(); count--; }
    if (count >= 2 && ((uintptr_t)dest & 2)) {
        uint32_t a = SPAN_PIXEL(), b = SPAN_PIXEL();
        *(uint16_t *)dest = (uint16_t)(a | (b << 8));
        dest += 2; count -= 2;
    }
    while (count >= 4) {
        uint32_t a = SPAN_PIXEL(), b = SPAN_PIXEL(), c = SPAN_PIXEL(), d = SPAN_PIXEL();
        *(uint32_t *)dest = a | (b << 8) | (c << 16) | (d << 24);
        dest += 4; count -= 4;
    }
    while (count-- > 0) *dest++ = SPAN_PIXEL();
#undef SPAN_PIXEL
}
