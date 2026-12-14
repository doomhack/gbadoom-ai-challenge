//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 1993-2008 Raven Software
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2021-2022 Graham Sanderson
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	Gamma correction LUT stuff.
//	Functions to draw patches (by post) directly to screen.
//	Functions to blit a block to the screen.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "i_system.h"

#include "doomtype.h"

#include "deh_str.h"
#include "i_input.h"
#include "i_swap.h"
#include "i_video.h"
#include "m_bbox.h"
#include "m_misc.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"

#if USE_WHD

#include "doom/r_data.h"

static_assert(VPATCH_NAME_INVALID == 0, "");
//static_assert(NUM_VPATCHES < 256, "");
// ^ note we have relaxed this because we are close... to allowing for sequential patches (just added to the base) to extend beyond our vpatch_small_t size which is one byte
static_assert(VPATCH_STCFN033 < 256, "");
#endif

#include "config.h"

#ifdef HAVE_LIBPNG
#include <png.h>
#endif

#ifndef NDEBUG
// TODO: There are separate RANGECHECK defines for different games, but this
// is common code. Fix this.
#define RANGECHECK
#endif

// Blending table used for fuzzpatch, etc.
// Only used in Heretic/Hexen
#if !DOOM_ONLY
should_be_const byte *tinttable = NULL;
#endif

#if USE_WHD
const uint8_t vpatch_for_shared_palette[NUM_SHARED_PALETTES] = {VPATCH_STBAR, VPATCH_STCFN033, VPATCH_WIBP1};
static const uint8_t *shared_palette8[NUM_SHARED_PALETTES];
#endif
// villsa [STRIFE] Blending table used for Strife
byte *xlatab = NULL;

// The screen buffer that the v_video.c code draws to.

static pixel_t *dest_screen = NULL;
uint8_t vpatch_clip_top, vpatch_clip_bottom = SCREENHEIGHT;

#if USE_WHD
vpatchlist_t *vpatchlist;
#else
int dirtybox[4];
#endif

#if !DOOM_ONLY
// haleyjd 08/28/10: clipping callback function for patches.
// This is needed for Chocolate Strife, which clips patches to the screen.
static vpatchclipfunc_t patchclip_callback = NULL;
#endif

//
// V_MarkRect 
// 
#if !USE_WHD
void V_MarkRect(int x, int y, int width, int height)
{
    // If we are temporarily using an alternate screen, do not
    // affect the update box.

    if (dest_screen == I_VideoBuffer)
    {
        M_AddToBox (dirtybox, x, y); 
        M_AddToBox (dirtybox, x + width-1, y + height-1); 
    }
}
#endif

//
// V_CopyRect 
// 
void V_CopyRect(int srcx, int srcy, pixel_t *source,
                int width, int height,
                int destx, int desty) {
    pixel_t *src;
    pixel_t *dest;

#ifdef RANGECHECK
    if (srcx < 0
        || srcx + width > SCREENWIDTH
        || srcy < 0
        || srcy + height > SCREENHEIGHT
        || destx < 0
        || destx + width > SCREENWIDTH
        || desty < 0
        || desty + height > SCREENHEIGHT) {
        I_Error("Bad V_CopyRect");
    }
#endif

    V_MarkRect(destx, desty, width, height);

    src = source + SCREENWIDTH * srcy + srcx;
    dest = dest_screen + SCREENWIDTH * desty + destx;

    for (; height > 0; height--) {
        memcpy(dest, src, width * sizeof(*dest));
        src += SCREENWIDTH;
        dest += SCREENWIDTH;
    }
}

#if !DOOM_ONLY
//
// V_SetPatchClipCallback
//
// haleyjd 08/28/10: Added for Strife support.
// By calling this function, you can setup runtime error checking for patch 
// clipping. Strife never caused errors by drawing patches partway off-screen.
// Some versions of vanilla DOOM also behaved differently than the default
// implementation, so this could possibly be extended to those as well for
// accurate emulation.
//
void V_SetPatchClipCallback(vpatchclipfunc_t func)
{
    patchclip_callback = func;
}
#endif
//
// V_DrawPatch
// Masks a column based masked pic to the screen. 
//

#if USE_WHD

void V_BeginPatchList(vpatchlist_t *patchlist) {
    vpatchlist = patchlist;
    vpatchlist->header.size = 1;
}

void V_EndPatchList(void) {
    vpatchlist = 0;
}

#pragma GCC push_options
#if PICO_ON_DEVICE
#pragma GCC optimize("O3")
#endif

void V_DrawPatchList(const vpatchlist_t *patchlist) {
    if (!shared_palette8[0]) {
        for (int i = 0; i < NUM_SHARED_PALETTES; i++) {
            patch_t *patch = resolve_vpatch_handle(vpatch_for_shared_palette[i]);
            assert(patch);
            assert(vpatch_has_shared_palette(patch));
            assert(vpatch_colorcount(patch));
            shared_palette8[i] = vpatch_palette(patch);
        }
    }
    for (int l = 1; l < patchlist[0].header.size; l++) {
        uint8_t *orig = dest_screen + (patchlist[l].entry.y) * SCREENWIDTH + patchlist[l].entry.x;
        const patch_t *patch = resolve_vpatch_handle(patchlist[l].entry.patch_handle);
        const uint8_t *pal;
        if (!vpatch_has_shared_palette(patch)) {
            pal = vpatch_palette(patch);
        } else {
            assert(vpatch_shared_palette(patch) < NUM_SHARED_PALETTES);
            pal = shared_palette8[vpatch_shared_palette(patch)];
        }
        int repeat = patchlist[l].entry.repeat;
        int w = vpatch_width(patch);
        int h0 = vpatch_height(patch);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
        int skip_top;
#pragma GCC diagnostic pop
        int type = vpatch_type(patch);
        if (patchlist[l].entry.y + h0 > vpatch_clip_bottom) {
            // clipping bottom which is trivial
            h0 = vpatch_clip_bottom - patchlist[l].entry.y;
            if (h0 <= 0) continue;
        }
        if (patchlist[l].entry.y < vpatch_clip_top) {
            skip_top = vpatch_clip_top - patchlist[l].entry.y;
            if (skip_top >= h0) continue;
            h0 -= skip_top;
            type += vp4_runs_clipped - vp4_runs;
        }
        const uint8_t *data = vpatch_data(patch);
        uint8_t *desttop = orig;
        int h = h0;
        switch (type) {
            case vp4_runs_clipped:
                for(;skip_top--; desttop += SCREENWIDTH) {
                    uint8_t gap;
                    int p = 0;
                    while (0xff != (gap = *data++)) {
                        p += gap;
                        int len = *data++;
                        for (int i = 1; i < len; i += 2) {
                            p += 2;
                            data++;
                        }
                        if (len & 1) {
                            p++;
                            data++;
                        }
                        assert(p <= w);
                        if (p == w) break;
                    }
                }
                // fall thru
            case vp4_runs:
                for (; h > 0; h--, desttop += SCREENWIDTH) {
                    uint8_t *p = desttop;
                    uint8_t *pend = desttop + w;
                    uint8_t gap;
                    while (0xff != (gap = *data++)) {
                        p += gap;
                        int len = *data++;
                        for (int i = 1; i < len; i += 2) {
                            uint v = *data++;
                            *p++ = pal[v & 0xf];
                            *p++ = pal[v >> 4];
                        }
                        if (len & 1) {
                            *p++ = pal[(*data++) & 0xf];
                        }
                        assert(p <= pend);
                        if (p == pend) break;
                    }
                }
                break;
            case vp4_alpha_clipped:
                data += ((w + 1) / 2) * skip_top;
                desttop += SCREENWIDTH * skip_top;
                // fallthru
            case vp4_alpha:
                for (; h > 0; h--, desttop += SCREENWIDTH) {
                    uint8_t *p = desttop;
                    for (int i = 0; i < w / 2; i++) {
                        uint v = *data++;
                        if (v & 0xf) p[0] = pal[v & 0xf];
                        if (v >> 4) p[1] = pal[v >> 4];
                        p += 2;
                    }
                    if (w & 1) {
                        uint v = *data++;
                        if (v & 0xf) p[0] = pal[v & 0xf];
                    }
                }
                break;
            case vp4_solid:
                for (; h > 0; h--, desttop += SCREENWIDTH) {
                    uint8_t *p = desttop;
                    for (int i = 0; i < w / 2; i++) {
                        uint v = *data++;
                        p[0] = pal[v & 0xf];
                        p[1] = pal[v >> 4];
                        p += 2;
                    }
                    if (w & 1) {
                        uint v = *data++;
                        p[0] = pal[v & 0xf];
                    }
                }
                break;
            case vp6_runs_clipped:
                // todo implement this (perhaps needed for multi player?)
                continue;
            case vp6_runs:
                for (; h > 0; h--, desttop += SCREENWIDTH) {
                    uint8_t *p = desttop;
                    uint8_t *pend = desttop + w;
                    uint8_t gap;
                    while (0xff != (gap = *data++)) {
                        p += gap;
                        int len = *data++;
                        for (int i = 3; i < len; i += 4) {
                            uint v = *data++;
                            v |= (*data++) << 8;
                            v |= (*data++) << 16;
                            *p++ = pal[v & 0x3f];
                            *p++ = pal[(v >> 6) & 0x3f];
                            *p++ = pal[(v >> 12) & 0x3f];
                            *p++ = pal[(v >> 18) & 0x3f];
                        }
                        len &= 3;
                        if (len--) {
                            uint v = *data++;
                            *p++ = pal[v & 0x3f];
                            if (len--) {
                                v >>= 6;
                                v |= (*data++) << 2;
                                *p++ = pal[v & 0x3f];
                                if (len--) {
                                    v >>= 6;
                                    v |= (*data++) << 4;
                                    *p++ = pal[v & 0x3f];
                                    assert(!len);
                                }
                            }
                        }
                        assert(p <= pend);
                        if (p == pend) break;
                    }
                }
                break;
            case vp8_runs:
                for (; h > 0; h--, desttop += SCREENWIDTH) {
                    uint8_t *p = desttop;
                    uint8_t *pend = desttop + w;
                    uint8_t gap;
                    while (0xff != (gap = *data++)) {
                        p += gap;
                        int len = *data++;
                        for (int i = 0; i < len; i++) {
                            *p++ = pal[*data++];
                        }
                        assert(p <= pend);
                        if (p == pend) break;
                    }
                }
                break;
            case vp_border_clipped:
                data += 3 * skip_top;
                // fall thru
            case vp_border: {
                for (; h > 0; h--, desttop += SCREENWIDTH) {
                    desttop[0] = data[0];
                    for (int i = 1; i < w - 1; i++) desttop[i] = data[1];
                    desttop[w - 1] = data[2];
                    data += 3;
                }
                break;
            }
            default:
                // these two we ignore for now
                assert(type == vp8_runs_clipped || type == vp4_solid_clipped);
                continue;
        }
        if (repeat) {
            // we need them to be solid... which they are, but if not you'll just get some visual funk
            //assert(vpatch_type(patch) == vp4_solid);
            h = h0;
            if (patchlist[l].entry.patch_handle == VPATCH_M_THERMM) w--; // hackity hack
            uint8_t *desttop = orig;
            for(;h>0;h--) {
                for (int i = 0; i < repeat * w; i++) {
                    desttop[w + i] = desttop[i];
                }
                desttop += SCREENWIDTH;
            }
        }
    }
}

#pragma GCC pop_options
#endif

void V_DrawPatch(int x, int y, vpatch_handle_large_t patch) {
    V_DrawPatchN(x, y, patch, 0);
}

void V_DrawPatchN(int x, int y, vpatch_handle_large_t patch_handle, int repeat) {
#if GBA_RENDER
    V_DrawLumpPatchFlags(x, y, check_vpatch_handle(patch_handle), repeat, 0);
    return;
#endif
    int count;
    int col;
    column_t *column;
    pixel_t *desttop;
    pixel_t *dest;
    byte *source;
    int w;

#if !USE_WHD
    const patch_t *patch = patch_handle;
#else
    const patch_t *patch = resolve_vpatch_handle(patch_handle);
#endif
    y -= vpatch_topoffset(patch);
    x -= vpatch_leftoffset(patch);

#if !DOOM_ONLY
    // haleyjd 08/28/10: Strife needs silent error checking here.
    if(patchclip_callback)
    {
        if(!patchclip_callback(patch, x, y))
            return;
    }
#endif

#ifdef RANGECHECK
    if (x < 0
        || x + vpatch_width(patch) > SCREENWIDTH
        || y < 0
        || y + vpatch_height(patch) > SCREENHEIGHT) {
        I_Error("Bad V_DrawPatch");
    }
#endif

#if !PICO_DOOM
        V_MarkRect(x, y, vpatch_width(patch), vpatch_height(patch));
#endif

#if !USE_WHD
        desttop = dest_screen + y * SCREENWIDTH + x;
        w = vpatch_width(patch);
        do {
            col = 0;
            for (; col < w; x++, col++, desttop++) {
                column = (column_t *) ((byte *) patch + patch_columnofs(patch, col));

                // step through the posts in a column
                while (column->topdelta != 0xff) {
                    source = (byte *) column + 3;
                    dest = desttop + column->topdelta * SCREENWIDTH;
                    count = column->length;

                    while (count--) {
                        *dest = *source++;
                        dest += SCREENWIDTH;
                    }
                    column = (column_t *) ((byte *) column + column->length + 4);
                }
            }
        } while (repeat--);
#else
    assert(vpatchlist);
    if (vpatchlist[0].header.size <= vpatchlist[0].header.max) {
        vpatchlist[vpatchlist[0].header.size].entry.patch_handle = patch_handle;
        vpatchlist[vpatchlist[0].header.size].entry.x = x;
        vpatchlist[vpatchlist[0].header.size].entry.y = y;
        vpatchlist[vpatchlist[0].header.size].entry.repeat = repeat;
        vpatchlist[0].header.size++;
    }
#endif
}

//
// V_DrawPatchFlipped
// Masks a column based masked pic to the screen.
// Flips horizontally, e.g. to mirror face.
//

void V_DrawPatchFlipped(int x, int y, vpatch_handle_large_t patch_handle) {
#if GBA_RENDER
    V_DrawLumpPatchFlags(x, y, check_vpatch_handle(patch_handle), 0, 1);
    return;
#endif
#if !USE_WHD
    const patch_t *patch = patch_handle;
#else
    const patch_t *patch = resolve_vpatch_handle(patch_handle);
#endif
#if USE_WHD
    panic_unsupported();
#endif
    int count;
    int col;
    column_t *column;
    pixel_t *desttop;
    pixel_t *dest;
    byte *source;
    int w;

    y -= vpatch_topoffset(patch);
    x -= vpatch_leftoffset(patch);

#if !DOOM_ONLY
    // haleyjd 08/28/10: Strife needs silent error checking here.
    if(patchclip_callback)
    {
        if(!patchclip_callback(patch, x, y))
            return;
    }
#endif

#ifdef RANGECHECK
    if (x < 0
        || x + vpatch_width(patch) > SCREENWIDTH
        || y < 0
        || y + vpatch_height(patch) > SCREENHEIGHT) {
        I_Error("Bad V_DrawPatchFlipped");
    }
#endif

    V_MarkRect (x, y, vpatch_width(patch), vpatch_height(patch));

    col = 0;
    desttop = dest_screen + y * SCREENWIDTH + x;

    w = vpatch_width(patch);

    for (; col < w; x++, col++, desttop++) {
        column = (column_t *) ((byte *) patch + patch_columnofs(patch, w - 1 - col));

        // step through the posts in a column
        while (column->topdelta != 0xff) {
            source = (byte *) column + 3;
            dest = desttop + column->topdelta * SCREENWIDTH;
            count = column->length;

            while (count--) {
                *dest = *source++;
                dest += SCREENWIDTH;
            }
            column = (column_t *) ((byte *) column + column->length + 4);
        }
    }
}



//
// V_DrawPatchDirect
// Draws directly to the screen on the pc. 
//

void V_DrawPatchDirect(int x, int y, vpatch_handle_large_t patch) {
    V_DrawPatch(x, y, patch);
}

void V_DrawPatchDirectN(int x, int y, vpatch_handle_large_t patch, int repeat) {
    V_DrawPatchN(x, y, patch, repeat);
}

//
// V_DrawTLPatch
//
// Masks a column based translucent masked pic to the screen.
//
#if !DOOM_ONLY
void V_DrawTLPatch(int x, int y, patch_t * patch)
{
    int count, col;
    column_t *column;
    pixel_t *desttop, *dest;
    byte *source;
    int w;

    y -= patch_topoffset(patch);
    x -= patch_leftoffset(patch);

    if (x < 0
     || x + patch_width(patch) > SCREENWIDTH
     || y < 0
     || y + patch_height(patch) > SCREENHEIGHT)
    {
        I_Error("Bad V_DrawTLPatch");
    }

    col = 0;
    desttop = dest_screen + y * SCREENWIDTH + x;

    w = patch_width(patch);
    for (; col < w; x++, col++, desttop++)
    {
        column = (column_t *) ((byte *) patch + LONG(patch->columnofs[col]));

        // step through the posts in a column

        while (column->topdelta != 0xff)
        {
            source = (byte *) column + 3;
            dest = desttop + column->topdelta * SCREENWIDTH;
            count = column->length;

            while (count--)
            {
                *dest = tinttable[((*dest) << 8) + *source++];
                dest += SCREENWIDTH;
            }
            column = (column_t *) ((byte *) column + column->length + 4);
        }
    }
}

//
// V_DrawXlaPatch
//
// villsa [STRIFE] Masks a column based translucent masked pic to the screen.
//

void V_DrawXlaPatch(int x, int y, patch_t * patch)
{
    int count, col;
    column_t *column;
    pixel_t *desttop, *dest;
    byte *source;
    int w;

    y -= patch_topoffset(patch);
    x -= patch_leftoffset(patch);

    if(patchclip_callback)
    {
        if(!patchclip_callback(patch, x, y))
            return;
    }

    col = 0;
    desttop = dest_screen + y * SCREENWIDTH + x;

    w = patch_width(patch);
    for(; col < w; x++, col++, desttop++)
    {
        column = (column_t *) ((byte *) patch + LONG(patch->columnofs[col]));

        // step through the posts in a column

        while(column->topdelta != 0xff)
        {
            source = (byte *) column + 3;
            dest = desttop + column->topdelta * SCREENWIDTH;
            count = column->length;

            while(count--)
            {
                *dest = xlatab[*dest + ((*source) << 8)];
                source++;
                dest += SCREENWIDTH;
            }
            column = (column_t *) ((byte *) column + column->length + 4);
        }
    }
}

//
// V_DrawAltTLPatch
//
// Masks a column based translucent masked pic to the screen.
//

void V_DrawAltTLPatch(int x, int y, patch_t * patch)
{
    int count, col;
    column_t *column;
    pixel_t *desttop, *dest;
    byte *source;
    int w;

    y -= patch_topoffset(patch);
    x -= patch_leftoffset(patch);

    if (x < 0
     || x + patch_width(patch) > SCREENWIDTH
     || y < 0
     || y + patch_height(patch) > SCREENHEIGHT)
    {
        I_Error("Bad V_DrawAltTLPatch");
    }

    col = 0;
    desttop = dest_screen + y * SCREENWIDTH + x;

    w = patch_width(patch);
    for (; col < w; x++, col++, desttop++)
    {
        column = (column_t *) ((byte *) patch + LONG(patch->columnofs[col]));

        // step through the posts in a column

        while (column->topdelta != 0xff)
        {
            source = (byte *) column + 3;
            dest = desttop + column->topdelta * SCREENWIDTH;
            count = column->length;

            while (count--)
            {
                *dest = tinttable[((*dest) << 8) + *source++];
                dest += SCREENWIDTH;
            }
            column = (column_t *) ((byte *) column + column->length + 4);
        }
    }
}

//
// V_DrawShadowedPatch
//
// Masks a column based masked pic to the screen.
//

void V_DrawShadowedPatch(int x, int y, patch_t *patch)
{
    int count, col;
    column_t *column;
    pixel_t *desttop, *dest;
    byte *source;
    pixel_t *desttop2, *dest2;
    int w;

    y -= patch_topoffset(patch);
    x -= patch_leftoffset(patch);

    if (x < 0
     || x + patch_width(patch) > SCREENWIDTH
     || y < 0
     || y + patch_height(patch) > SCREENHEIGHT)
    {
        I_Error("Bad V_DrawShadowedPatch");
    }

    col = 0;
    desttop = dest_screen + y * SCREENWIDTH + x;
    desttop2 = dest_screen + (y + 2) * SCREENWIDTH + x + 2;

    w = patch_width(patch);
    for (; col < w; x++, col++, desttop++, desttop2++)
    {
        column = (column_t *) ((byte *) patch + LONG(patch->columnofs[col]));

        // step through the posts in a column

        while (column->topdelta != 0xff)
        {
            source = (byte *) column + 3;
            dest = desttop + column->topdelta * SCREENWIDTH;
            dest2 = desttop2 + column->topdelta * SCREENWIDTH;
            count = column->length;

            while (count--)
            {
                *dest2 = tinttable[((*dest2) << 8)];
                dest2 += SCREENWIDTH;
                *dest = *source++;
                dest += SCREENWIDTH;

            }
            column = (column_t *) ((byte *) column + column->length + 4);
        }
    }
}

//
// Load tint table from TINTTAB lump.
//

void V_LoadTintTable(void)
{
    tinttable = W_CacheLumpName("TINTTAB", PU_STATIC);
}

//
// V_LoadXlaTable
//
// villsa [STRIFE] Load xla table from XLATAB lump.
//

void V_LoadXlaTable(void)
{
    xlatab = W_CacheLumpName("XLATAB", PU_STATIC);
}
#endif

//
// V_DrawBlock
// Draw a linear block of pixels into the view buffer.
//


#if GBA_RENDER
// ---- GBA 2D drawing ----
// The game draws in vanilla's 320x200 coordinates; each pixel lands on the 240x160 screen at
// (x * 3 / 4, y * 4 / 5). A source pixel that lands on the same screen pixel as its left/upper
// neighbour is skipped, so every screen pixel shows the first source pixel that maps to it.
#include "r_data.h"

static inline int gba_sx(int x) { return (x * 3) >> 2; }
static inline int gba_sy(int y) { return (y * 4) / 5; }
static inline int gba_x_kept(int x) { return (x & 3) != 1; }       // x*3/4 repeats for x = 4k+1
static inline int gba_y_kept(int y) { return (y % 5) != 1; }       // y*4/5 repeats for y = 5k+1

// screen row offset for each source row, or GBA_ROW_DROPPED where the row is dropped
#define GBA_ROW_DROPPED 0xffff
static uint16_t gba_row_ofs[SCREENHEIGHT];   // in spare VRAM (gba.ld)

static void gba_init_rows(void) {
    for (int y = 0; y < SCREENHEIGHT; y++)
        gba_row_ofs[y] = gba_y_kept(y) ? gba_sy(y) * GBA_SCREEN_W : GBA_ROW_DROPPED;
}

// The status bar background is redrawn every frame, so keep its scaled rows: a full-width patch no
// taller than the status bar is drawn once, then copied.
#define GBA_BAR_ROWS 28
static uint8_t gba_bar_cache[GBA_SCREEN_W * GBA_BAR_ROWS];
static int gba_bar_lump = -1, gba_bar_y;

// The status bar is redrawn by the game every frame, but rarely changes: its draw calls are recorded,
// and when they are the same as last frame the finished bar is copied from a cache instead.
#define GBA_ST_MAXCALLS 96
typedef struct { int16_t x, y, lump; uint8_t repeat, flipped; } gba_draw_call_t;
static gba_draw_call_t gba_st_calls[2][GBA_ST_MAXCALLS];
static int gba_st_ncalls[2], gba_st_cur, gba_st_recording, gba_st_overflow, gba_st_cache_valid;
// gba_st_intact: the bar rows of gba_screen still hold gba_st_cache.
// gba_st_version: bumped whenever those rows change, so the video code knows which page is stale.
static int gba_st_intact, gba_st_version;
static uint8_t gba_st_cache[GBA_SCREEN_W * (GBA_SCREEN_H - GBA_ST_ROW0)];

void V_GbaStatusBarBegin(void) {
    gba_st_recording = 1;
    gba_st_overflow = 0;
    gba_st_ncalls[gba_st_cur] = 0;
}

void V_GbaStatusBarEnd(void) {
    gba_st_recording = 0;
    int n = gba_st_ncalls[gba_st_cur], prev = gba_st_cur ^ 1;
    uint8_t *bar = gba_screen + GBA_ST_ROW0 * GBA_SCREEN_W;
    if (gba_st_overflow) {
        gba_st_cache_valid = 0;     // already drawn directly
        gba_st_intact = 0;
        gba_st_version++;
    } else if (gba_st_cache_valid && n == gba_st_ncalls[prev] &&
               !memcmp(gba_st_calls[gba_st_cur], gba_st_calls[prev], n * sizeof(gba_draw_call_t))) {
        if (!gba_st_intact) {
            memcpy(bar, gba_st_cache, sizeof(gba_st_cache));
            gba_st_intact = 1;
            gba_st_version++;
        }
    } else {
        gba_st_version++;
        for (int i = 0; i < n; i++) {
            gba_draw_call_t *c = &gba_st_calls[gba_st_cur][i];
            V_DrawLumpPatchFlags(c->x, c->y, c->lump, c->repeat, c->flipped);
        }
        memcpy(gba_st_cache, bar, sizeof(gba_st_cache));
        gba_st_cache_valid = 1;
        gba_st_intact = 1;
    }
    gba_st_cur ^= 1;
}

void V_GbaBarDamaged(void) {
    gba_st_intact = 0;
    gba_st_version++;
}

int V_GbaBarVersion(void) {
    return gba_st_version;
}

// V_DrawLumpPatchFlags into gba_screen (status bar, HUD text, menus): ARM code in IWRAM
GBA_HOT static void gba_draw_patch_ewram(uint8_t *target, const gba_patch_t *patch, int x, int y, int w,
                                         int flipped) {
    const uint16_t *rows = gba_row_ofs;
    for (int col = 0; col < w; col++, x++) {
        if ((unsigned)x >= SCREENWIDTH || !gba_x_kept(x)) continue;
        uint8_t *dest_col = target + gba_sx(x);
        const column_t *column = R_GetPatchColumn(patch, flipped ? w - 1 - col : col);
        while (column->topdelta != 0xff) {
            const byte *source = (const byte *)column + 3;
            int sy = y + column->topdelta;
            int n = column->length;
            int i = 0;
            if (sy < 0) { i = -sy; }
            if (sy + n > SCREENHEIGHT) n = SCREENHEIGHT - sy;
            for (; i < n; i++) {
                int ofs = rows[sy + i];
                if (ofs != GBA_ROW_DROPPED) dest_col[ofs] = source[i];
            }
            column = (const column_t *)((const byte *)column + column->length + 4);
        }
    }
}

// V_DrawLumpPatchFlags into a VRAM page: each byte is merged into its halfword
GBA_HOT static void gba_draw_patch_vram(uint8_t *target, const gba_patch_t *patch, int x, int y, int w, int repeat,
                                int flipped) {
    const uint16_t *rows = gba_row_ofs;
    do {
        for (int col = 0; col < w; col++, x++) {
            if ((unsigned)x >= SCREENWIDTH || !gba_x_kept(x)) continue;
            uint8_t *dest_col = target + gba_sx(x);
            const column_t *column = R_GetPatchColumn(patch, flipped ? w - 1 - col : col);
            while (column->topdelta != 0xff) {
                const byte *source = (const byte *)column + 3;
                int sy = y + column->topdelta;
                int n = column->length;
                int i = 0;
                if (sy < 0) { i = -sy; }
                if (sy + n > SCREENHEIGHT) n = SCREENHEIGHT - sy;
                for (; i < n; i++) {
                    int ofs = rows[sy + i];
                    if (ofs == GBA_ROW_DROPPED) continue;
                    uintptr_t a = (uintptr_t)(dest_col + ofs);
                    volatile uint16_t *h = (volatile uint16_t *)(a & ~(uintptr_t)1);
                    *h = (a & 1) ? (uint16_t)((*h & 0x00ff) | (source[i] << 8)) : (uint16_t)((*h & 0xff00) | source[i]);
                }
                column = (const column_t *)((const byte *)column + column->length + 4);
            }
        }
    } while (repeat--);
}

void V_DrawLumpPatchFlags(int x, int y, int lumpnum, int repeat, int flipped) {
    if (gba_st_recording) {
        int n = gba_st_ncalls[gba_st_cur];
        if (n < GBA_ST_MAXCALLS && !gba_st_overflow) {
            gba_draw_call_t c = { (int16_t)x, (int16_t)y, (int16_t)lumpnum, (uint8_t)repeat, (uint8_t)flipped };
            gba_st_calls[gba_st_cur][n] = c;
            gba_st_ncalls[gba_st_cur] = n + 1;
            return;
        }
        if (!gba_st_overflow) {     // too many calls: draw what was recorded, then the rest directly
            gba_st_overflow = 1;
            gba_st_recording = 0;
            for (int i = 0; i < n; i++) {
                gba_draw_call_t *c = &gba_st_calls[gba_st_cur][i];
                V_DrawLumpPatchFlags(c->x, c->y, c->lump, c->repeat, c->flipped);
            }
            gba_st_recording = 1;
        }
        gba_st_recording = 0;
        V_DrawLumpPatchFlags(x, y, lumpnum, repeat, flipped);
        gba_st_recording = 1;
        return;
    }
    const gba_patch_t *patch = gba_lump_patch(lumpnum);
    if (!patch) return;
    if (!gba_row_ofs[SCREENHEIGHT - 1]) gba_init_rows();
    int w = patch->width;
    y -= patch->topoffset;
    x -= patch->leftoffset;
    int cacheable = !repeat && !flipped && x == 0 && w == SCREENWIDTH && y >= 0 &&
                    y + patch->height <= SCREENHEIGHT && gba_sy(y + patch->height - 1) - gba_sy(y) < GBA_BAR_ROWS;
    int row0 = gba_sy(y), rows = gba_sy(y + patch->height - 1) - row0 + 1;
    if (cacheable && lumpnum == gba_bar_lump && y == gba_bar_y) {
        memcpy(gba_screen + row0 * GBA_SCREEN_W, gba_bar_cache, rows * GBA_SCREEN_W);
        return;
    }
    // over the 3D view this frame's target may be the VRAM page, which takes no byte writes
    uint8_t *target = gba_st_recording || row0 >= GBA_ST_ROW0 ? gba_screen : gba_frame_target;
    if (gba_target_is_vram(target)) {
        gba_draw_patch_vram(target, patch, x, y, w, repeat, flipped);
        return;
    }
    do {
        gba_draw_patch_ewram(target, patch, x, y, w, flipped);
        x += w;
    } while (repeat--);
    if (cacheable) {
        memcpy(gba_bar_cache, gba_screen + row0 * GBA_SCREEN_W, rows * GBA_SCREEN_W);
        gba_bar_lump = lumpnum;
        gba_bar_y = y;
    }
}

void V_DrawLumpPatch(int x, int y, int lumpnum) {
    V_DrawLumpPatchFlags(x, y, lumpnum, 0, 0);
}

// source pixel shown at each screen column / row (the inverse of the mapping above)
static inline int gba_src_x(int sx) { static const uint8_t f[3] = { 0, 2, 3 }; return (sx / 3) * 4 + f[sx % 3]; }
static inline int gba_src_y(int sy) { static const uint8_t f[4] = { 0, 2, 3, 4 }; return (sy / 4) * 5 + f[sy % 4]; }

// The whole screen tiled with a 64x64 flat (finale text background), as vanilla tiles 320x200.
void V_DrawTiledFlat(const byte *flat) {
    uint8_t *dest = gba_screen;
    for (int sy = 0; sy < GBA_SCREEN_H; sy++) {
        const byte *row = flat + ((gba_src_y(sy) & 63) << 6);
        for (int sx = 0; sx < GBA_SCREEN_W; sx++)
            *dest++ = row[gba_src_x(sx) & 63];
    }
}

static void gba_fill(int x, int y, int w, int h, int c) {
    int x0 = gba_sx(x), x1 = gba_sx(x + w), y0 = gba_sy(y), y1 = gba_sy(y + h);
    if (x1 == x0 && w > 0) x1++;
    if (y1 == y0 && h > 0) y1++;
    for (int yy = y0; yy < y1 && yy < GBA_SCREEN_H; yy++)
        for (int xx = x0; xx < x1 && xx < GBA_SCREEN_W; xx++)
            gba_screen[yy * GBA_SCREEN_W + xx] = (uint8_t)c;
}

void V_DrawBlock(int x, int y, int width, int height, pixel_t *src) {
    for (int j = 0; j < height; j++) {
        if (!gba_y_kept(y + j)) continue;
        uint8_t *dest = gba_screen + gba_sy(y + j) * GBA_SCREEN_W;
        for (int i = 0; i < width; i++)
            if (gba_x_kept(x + i)) dest[gba_sx(x + i)] = src[j * width + i];
    }
}
void V_DrawFilledBox(int x, int y, int w, int h, int c) { gba_fill(x, y, w, h, c); }
void V_DrawHorizLine(int x, int y, int w, int c) { gba_fill(x, y, w, 1, c); }
void V_DrawVertLine(int x, int y, int h, int c) { gba_fill(x, y, 1, h, c); }
void V_DrawRawScreen(pixel_t *raw) { V_DrawBlock(0, 0, SCREENWIDTH, SCREENHEIGHT, raw); }
void V_DrawBox(int x, int y, int w, int h, int c) {
    V_DrawHorizLine(x, y, w, c);
    V_DrawHorizLine(x, y + h - 1, w, c);
    V_DrawVertLine(x, y, h, c);
    V_DrawVertLine(x + w - 1, y, h, c);
}
#else
void V_DrawBlock(int x, int y, int width, int height, pixel_t *src) {
    pixel_t *dest;

#ifdef RANGECHECK
    if (x < 0
        || x + width > SCREENWIDTH
        || y < 0
        || y + height > SCREENHEIGHT) {
        I_Error("Bad V_DrawBlock");
    }
#endif

    V_MarkRect (x, y, width, height);

    dest = dest_screen + y * SCREENWIDTH + x;

    while (height--) {
        memcpy(dest, src, width * sizeof(*dest));
        src += width;
        dest += SCREENWIDTH;
    }
}

void V_DrawFilledBox(int x, int y, int w, int h, int c) {
    pixel_t *buf, *buf1;
    int x1, y1;

    buf = I_VideoBuffer + SCREENWIDTH * y + x;

    for (y1 = 0; y1 < h; ++y1) {
        buf1 = buf;

        for (x1 = 0; x1 < w; ++x1) {
            *buf1++ = c;
        }

        buf += SCREENWIDTH;
    }
}

void V_DrawHorizLine(int x, int y, int w, int c) {
    pixel_t *buf;
    int x1;

    buf = I_VideoBuffer + SCREENWIDTH * y + x;

    for (x1 = 0; x1 < w; ++x1) {
        *buf++ = c;
    }
}

void V_DrawVertLine(int x, int y, int h, int c) {
    pixel_t *buf;
    int y1;

    buf = I_VideoBuffer + SCREENWIDTH * y + x;

    for (y1 = 0; y1 < h; ++y1) {
        *buf = c;
        buf += SCREENWIDTH;
    }
}

void V_DrawBox(int x, int y, int w, int h, int c) {
    V_DrawHorizLine(x, y, w, c);
    V_DrawHorizLine(x, y + h - 1, w, c);
    V_DrawVertLine(x, y, h, c);
    V_DrawVertLine(x + w - 1, y, h, c);
}

//
// Draw a "raw" screen (lump containing raw data to blit directly
// to the screen)
//

void V_DrawRawScreen(pixel_t *raw) {
    memcpy(dest_screen, raw, SCREENWIDTH * SCREENHEIGHT * sizeof(*dest_screen));
}
#endif // GBA_RENDER

//
// V_Init
// 
void V_Init(void) {
    // no-op!
    // There used to be separate screens that could be drawn to; these are
    // now handled in the upper layers.
}

// Set the buffer that the code draws to.

void V_UseBuffer(pixel_t *buffer) {
    dest_screen = buffer;
}

// Restore screen buffer to the i_video screen buffer.

void V_RestoreBuffer(void) {
    dest_screen = I_VideoBuffer;
}

//
// SCREEN SHOTS
//

typedef PACKED_STRUCT (
        {
            char manufacturer;
            char version;
            char encoding;
            char bits_per_pixel;

            unsigned short xmin;
            unsigned short ymin;
            unsigned short xmax;
            unsigned short ymax;

            unsigned short hres;
            unsigned short vres;

            unsigned char palette[48];

            char reserved;
            char color_planes;
            unsigned short bytes_per_line;
            unsigned short palette_type;

            char filler[58];
            unsigned char data;                // unbounded
        }) pcx_t;


//
// WritePCXfile
//

#if !NO_FILE_ACCESS
void WritePCXfile(char *filename, pixel_t *data,
                  int width, int height,
                  byte *palette)
{
    int		i;
    int		length;
    pcx_t*	pcx;
    byte*	pack;

    pcx = Z_Malloc (width*height*2+1000, PU_STATIC, 0);

    pcx->manufacturer = 0x0a;		// PCX id
    pcx->version = 5;			// 256 color
    pcx->encoding = 1;			// uncompressed
    pcx->bits_per_pixel = 8;		// 256 color
    pcx->xmin = 0;
    pcx->ymin = 0;
    pcx->xmax = SHORT(width-1);
    pcx->ymax = SHORT(height-1);
    pcx->hres = SHORT(1);
    pcx->vres = SHORT(1);
    memset (pcx->palette,0,sizeof(pcx->palette));
    pcx->reserved = 0;                  // PCX spec: reserved byte must be zero
    pcx->color_planes = 1;		// chunky image
    pcx->bytes_per_line = SHORT(width);
    pcx->palette_type = SHORT(2);	// not a grey scale
    memset (pcx->filler,0,sizeof(pcx->filler));

    // pack the image
    pack = &pcx->data;

    for (i=0 ; i<width*height ; i++)
    {
        if ( (*data & 0xc0) != 0xc0)
            *pack++ = *data++;
        else
        {
            *pack++ = 0xc1;
            *pack++ = *data++;
        }
    }

    // write the palette
    *pack++ = 0x0c;	// palette ID byte
    for (i=0 ; i<768 ; i++)
        *pack++ = *palette++;
    
    // write output file
    length = pack - (byte *)pcx;
    M_WriteFile (filename, pcx, length);

    Z_Free (pcx);
}
#endif

#ifdef HAVE_LIBPNG
//
// WritePNGfile
//

static void error_fn(png_structp p, png_const_charp s)
{
    printf("libpng error: %s\n", s);
}

static void warning_fn(png_structp p, png_const_charp s)
{
    printf("libpng warning: %s\n", s);
}

void WritePNGfile(char *filename, pixel_t *data,
                  int width, int height,
                  byte *palette)
{
    png_structp ppng;
    png_infop pinfo;
    png_colorp pcolor;
    FILE *handle;
    int i, j;
    int w_factor, h_factor;
    byte *rowbuf;

    if (aspect_ratio_correct == 1)
    {
        // scale up to accommodate aspect ratio correction
        w_factor = 5;
        h_factor = 6;

        width *= w_factor;
        height *= h_factor;
    }
    else
    {
        w_factor = 1;
        h_factor = 1;
    }

    handle = fopen(filename, "wb");
    if (!handle)
    {
        return;
    }

    ppng = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL,
                                   error_fn, warning_fn);
    if (!ppng)
    {
        fclose(handle);
        return;
    }

    pinfo = png_create_info_struct(ppng);
    if (!pinfo)
    {
        fclose(handle);
        png_destroy_write_struct(&ppng, NULL);
        return;
    }

    png_init_io(ppng, handle);

    png_set_IHDR(ppng, pinfo, width, height,
                 8, PNG_COLOR_TYPE_PALETTE, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);

    pcolor = malloc(sizeof(*pcolor) * 256);
    if (!pcolor)
    {
        fclose(handle);
        png_destroy_write_struct(&ppng, &pinfo);
        return;
    }

    for (i = 0; i < 256; i++)
    {
        pcolor[i].red   = *(palette + 3 * i);
        pcolor[i].green = *(palette + 3 * i + 1);
        pcolor[i].blue  = *(palette + 3 * i + 2);
    }

    png_set_PLTE(ppng, pinfo, pcolor, 256);
    free(pcolor);

    png_write_info(ppng, pinfo);

    rowbuf = malloc(width);

    if (rowbuf)
    {
        for (i = 0; i < SCREENHEIGHT; i++)
        {
            // expand the row 5x
            for (j = 0; j < SCREENWIDTH; j++)
            {
                memset(rowbuf + j * w_factor, *(data + i*SCREENWIDTH + j), w_factor);
            }

            // write the row 6 times
            for (j = 0; j < h_factor; j++)
            {
                png_write_row(ppng, rowbuf);
            }
        }

        free(rowbuf);
    }

    png_write_end(ppng, pinfo);
    png_destroy_write_struct(&ppng, &pinfo);
    fclose(handle);
}
#endif

//
// V_ScreenShot
//

#if !NO_SCREENSHOT
void V_ScreenShot(const char *format)
{
    int i;
    char lbmname[16]; // haleyjd 20110213: BUG FIX - 12 is too small!
    const char *ext;
    
    // find a file name to save it to

#ifdef HAVE_LIBPNG
    extern int png_screenshots;
    if (png_screenshots)
    {
        ext = "png";
    }
    else
#endif
    {
        ext = "pcx";
    }

    for (i=0; i<=99; i++)
    {
        M_snprintf(lbmname, sizeof(lbmname), format, i, ext);

        if (!M_FileExists(lbmname))
        {
            break;      // file doesn't exist
        }
    }

    if (i == 100)
    {
#ifdef HAVE_LIBPNG
        if (png_screenshots)
        {
            I_Error ("V_ScreenShot: Couldn't create a PNG");
        }
        else
#endif
        {
            I_Error ("V_ScreenShot: Couldn't create a PCX");
        }
    }

#ifdef HAVE_LIBPNG
    if (png_screenshots)
    {
    WritePNGfile(lbmname, I_VideoBuffer,
                 SCREENWIDTH, SCREENHEIGHT,
                 (byte *)W_CacheLumpName (DEH_String("PLAYPAL"), PU_CACHE));
    }
    else
#endif
    {
    // save the pcx file
    WritePCXfile(lbmname, I_VideoBuffer,
                 SCREENWIDTH, SCREENHEIGHT,
                 (byte *)W_CacheLumpName (DEH_String("PLAYPAL"), PU_CACHE));
    }
}
#endif

#if !NO_USE_MOUSE
#define MOUSE_SPEED_BOX_WIDTH  120
#define MOUSE_SPEED_BOX_HEIGHT 9

//
// V_DrawMouseSpeedBox
//

// If box is only to calibrate speed, testing relative speed (as a measure
// of game pixels to movement units) is important whether physical mouse DPI
// is high or low. Line resolution starts at 1 pixel per 1 move-unit: if
// line maxes out, resolution becomes 1 pixel per 2 move-units, then per
// 3 move-units, etc.

static int linelen_multiplier = 1;

void V_DrawMouseSpeedBox(int speed)
{
    extern int usemouse;
    int bgcolor, bordercolor, red, black, white, yellow;
    int box_x, box_y;
    int original_speed;
    int redline_x;
    int linelen;
    int i;
    boolean draw_acceleration = false;

    // Get palette indices for colors for widget. These depend on the
    // palette of the game being played.

    bgcolor = I_GetPaletteIndex(0x77, 0x77, 0x77);
    bordercolor = I_GetPaletteIndex(0x55, 0x55, 0x55);
    red = I_GetPaletteIndex(0xff, 0x00, 0x00);
    black = I_GetPaletteIndex(0x00, 0x00, 0x00);
    yellow = I_GetPaletteIndex(0xff, 0xff, 0x00);
    white = I_GetPaletteIndex(0xff, 0xff, 0xff);

    // If the mouse is turned off, don't draw the box at all.
    if (!usemouse)
    {
        return;
    }

    // If acceleration is used, draw a box that helps to calibrate the
    // threshold point.
    if (mouse_threshold > 0 && fabs(mouse_acceleration - 1) > 0.01)
    {
        draw_acceleration = true;
    }

    // Calculate box position

    box_x = SCREENWIDTH - MOUSE_SPEED_BOX_WIDTH - 10;
    box_y = 15;

    V_DrawFilledBox(box_x, box_y,
                    MOUSE_SPEED_BOX_WIDTH, MOUSE_SPEED_BOX_HEIGHT, bgcolor);
    V_DrawBox(box_x, box_y,
              MOUSE_SPEED_BOX_WIDTH, MOUSE_SPEED_BOX_HEIGHT, bordercolor);

    // Calculate the position of the red threshold line when calibrating
    // acceleration.  This is 1/3 of the way along the box.

    redline_x = MOUSE_SPEED_BOX_WIDTH / 3;

    // Calculate line length

    if (draw_acceleration && speed >= mouse_threshold)
    {
        // Undo acceleration and get back the original mouse speed
        original_speed = speed - mouse_threshold;
        original_speed = (int) (original_speed / mouse_acceleration);
        original_speed += mouse_threshold;

        linelen = (original_speed * redline_x) / mouse_threshold;
    }
    else
    {
        linelen = speed / linelen_multiplier;
    }

    // Draw horizontal "thermometer" 

    if (linelen > MOUSE_SPEED_BOX_WIDTH - 1)
    {
        linelen = MOUSE_SPEED_BOX_WIDTH - 1;
        if (!draw_acceleration)
        {
            linelen_multiplier++;
        }
    }

    V_DrawHorizLine(box_x + 1, box_y + 4, MOUSE_SPEED_BOX_WIDTH - 2, black);

    if (!draw_acceleration || linelen < redline_x)
    {
        V_DrawHorizLine(box_x + 1, box_y + MOUSE_SPEED_BOX_HEIGHT / 2,
                        linelen, white);
    }
    else
    {
        V_DrawHorizLine(box_x + 1, box_y + MOUSE_SPEED_BOX_HEIGHT / 2,
                        redline_x, white);
        V_DrawHorizLine(box_x + redline_x, box_y + MOUSE_SPEED_BOX_HEIGHT / 2,
                        linelen - redline_x, yellow);
    }

    if (draw_acceleration)
    {
        // Draw acceleration threshold line
        V_DrawVertLine(box_x + redline_x, box_y + 1,
                       MOUSE_SPEED_BOX_HEIGHT - 2, red);
    }
    else
    {
        // Draw multiplier lines to indicate current resolution
        for (i = 1; i < linelen_multiplier; i++)
        {
            V_DrawVertLine(
                box_x + (i * MOUSE_SPEED_BOX_WIDTH / linelen_multiplier),
                box_y + 1, MOUSE_SPEED_BOX_HEIGHT - 2, yellow);
        }
    }
}
#endif
