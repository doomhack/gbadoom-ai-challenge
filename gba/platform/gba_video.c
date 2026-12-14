/* GBA video output for rp2040-doom's renderer.
 *
 * pd_render draws the 3D view into frame_buffer (320 wide, 8bpp). On the RP2040 a second core
 * then streams scanlines to VGA, compositing the status bar, menus and HUD ("vpatch" overlays)
 * on the fly. Here that display step runs synchronously after each rendered frame:
 * every 320-pixel source scanline is composed in 15-bit colour exactly as on the RP2040,
 * then scaled to the GBA's 240x160 Mode 3 bitmap (4:3 horizontally, 5:4 vertically).
 *
 * This is the M1 "make it work" path. M2 replaces it with a native 240x160 renderer.
 */
#include <stdio.h>
#include <string.h>
#include "pico.h"
#include "gba_hw.h"
#include "config.h"
#include "doomtype.h"
#include "i_input.h"
#include "i_system.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_argv.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"
#include "doom/r_data.h"
#include "doom/f_wipe.h"
#include "picodoom.h"

#define USE_INTERP 0
#define GBA_RGB8(r, g, b) ((uint16_t)(((r) >> 3) | (((g) >> 3) << 5) | (((b) >> 3) << 10)))

static const patch_t *stbar;
volatile uint8_t interp_in_use;
static boolean initialized;
boolean screenvisible = true;
boolean screensaver_mode = false;
isb_int8_t usegamma = 0;
pixel_t *I_VideoBuffer;

uint8_t __aligned(4) frame_buffer[2][SCREENWIDTH * MAIN_VIEWHEIGHT];
static uint16_t palette[256];
static uint16_t shared_pal[NUM_SHARED_PALETTES][16];
static int8_t next_pal = -1;
semaphore_t render_frame_ready, display_frame_freed;

uint8_t display_frame_index;
uint8_t display_overlay_index;
uint8_t display_video_type;

#include "gba_video_rp2040.inc"

static void scanline_func_none(uint32_t *dest, int scanline) {
    (void)scanline;
    memset(dest, 0, SCREENWIDTH * 2);
}

typedef void (*scanline_func)(uint32_t *dest, int scanline);
static const scanline_func scanline_funcs[] = {
        scanline_func_none,     // VIDEO_TYPE_NONE
        scanline_func_none,     // VIDEO_TYPE_TEXT (text screens are not supported yet)
        scanline_func_single,   // VIDEO_TYPE_SAVING
        scanline_func_double,   // VIDEO_TYPE_DOUBLE
        scanline_func_single,   // VIDEO_TYPE_SINGLE
        scanline_func_wipe,     // VIDEO_TYPE_WIPE
};

/* One composed 320-pixel scanline (plus slack for overlay overruns). */
static uint32_t line_buf[SCREENWIDTH / 2 + 8];
static uint16_t x_src[240];        /* output x -> source x */
static uint8_t row_out[SCREENHEIGHT]; /* source scanline -> output row + 1 (0 = dropped) */

/* Scale one 320-pixel 15-bit line to a 240-pixel VRAM row. */
GBA_IWRAM_CODE static void scale_line(volatile uint16_t *dst, const uint16_t *src, const uint16_t *xs) {
    for (int x = 0; x < 240; x += 2) {
        uint32_t a = src[xs[x]], b = src[xs[x + 1]];
        *(volatile uint32_t *)(dst + x) = a | (b << 16);
    }
}

static void compose_overlays(int scanline) {
    if (display_video_type < FIRST_VIDEO_TYPE_WITH_OVERLAYS) return;
    int prev = 0;
    for (int vp = vpatchlists->vpatch_starters[scanline]; vp;) {
        int next = vpatchlists->vpatch_next[vp];
        while (vpatchlists->vpatch_next[prev] && vpatchlists->vpatch_next[prev] < vp) {
            prev = vpatchlists->vpatch_next[prev];
        }
        vpatchlists->vpatch_next[vp] = vpatchlists->vpatch_next[prev];
        vpatchlists->vpatch_next[prev] = vp;
        prev = vp;
        vp = next;
    }
    vpatchlist_t *overlays = vpatchlists->overlays[display_overlay_index];
    prev = 0;
    for (int vp = vpatchlists->vpatch_next[prev]; vp; vp = vpatchlists->vpatch_next[prev]) {
        patch_t *patch = resolve_vpatch_handle(overlays[vp].entry.patch_handle);
        int yoff = scanline - overlays[vp].entry.y;
        if (yoff < vpatch_height(patch)) {
            vpatchlists->vpatch_doff[vp] = draw_vpatch((uint16_t *)line_buf, patch, &overlays[vp],
                                                       vpatchlists->vpatch_doff[vp]);
            prev = vp;
        } else {
            vpatchlists->vpatch_next[prev] = vpatchlists->vpatch_next[vp];
        }
    }
}

/* Frame-rate log for the test harness: one line every 64 presented frames. */
static uint32_t stat_frames, stat_start_us, stat_present_us;
static void frame_stats(uint32_t present_us) {
    extern int gametic;
    uint32_t now = (uint32_t)time_us_64();
    stat_present_us += present_us;
    if (++stat_frames == 64) {
        uint32_t dt = now - stat_start_us;
        printf("FPS %lu.%02lu tic=%d present=%lums/frame\n", (unsigned long)(6400000000ull / dt / 100),
               (unsigned long)(6400000000ull / dt % 100), gametic, (unsigned long)(stat_present_us / 64000));
        stat_frames = 0;
        stat_present_us = 0;
        stat_start_us = now;
    }
}

/* Called once per rendered frame, right after the renderer hands the frame over. */
void gba_present_frame(void) {
    uint32_t t0 = (uint32_t)time_us_64();
    if (sem_available(&render_frame_ready)) {
        sem_acquire_blocking(&render_frame_ready);
        display_video_type = next_video_type;
        display_frame_index = next_frame_index;
        display_overlay_index = next_overlay_index;
#if !DEMO1_ONLY
        video_scroll = next_video_scroll;
#endif
        sem_release(&display_frame_freed);
    } else {
#if !DEMO1_ONLY
        video_scroll = NULL;
#endif
    }
    if (display_video_type != VIDEO_TYPE_SAVING) {
        new_frame_init_overlays_palette_and_wipe();
    }
    for (int scanline = 0; scanline < SCREENHEIGHT; scanline++) {
        scanline_funcs[display_video_type](line_buf, scanline);
        /* Overlays must be walked on every scanline: each vpatch keeps a running data offset. */
        compose_overlays(scanline);
        if (row_out[scanline]) {
            scale_line(VRAM + (row_out[scanline] - 1) * 240, (const uint16_t *)line_buf, x_src);
        }
    }
    frame_stats((uint32_t)time_us_64() - t0);
}

void I_InitGraphics(void) {
    for (int x = 0; x < 240; x++) x_src[x] = (uint16_t)((x * SCREENWIDTH) / 240);
    memset(row_out, 0, sizeof(row_out));
    for (int y = 0; y < 160; y++) row_out[(y * SCREENHEIGHT) / 160] = (uint8_t)(y + 1);
    REG_DISPCNT = DCNT_MODE3 | DCNT_BG2;
    stbar = resolve_vpatch_handle(VPATCH_STBAR);
    sem_init(&render_frame_ready, 0, 2);
    sem_init(&display_frame_freed, 1, 2);
    pd_init();
    initialized = true;
}

void I_ShutdownGraphics(void) {}
void I_StartFrame(void) {}
void I_SetWindowTitle(const char *title) { (void)title; }
void I_SetPaletteNum(int doompalette) { next_pal = (int8_t)doompalette; }
void I_FinishUpdate(void) {}
void I_UpdateNoBlit(void) {}
void I_BindVideoVariables(void) {}
void I_GraphicsCheckCommandLine(void) {}
void I_CheckIsScreensaver(void) {}
void I_DisplayFPSDots(boolean dots_on) { (void)dots_on; }
int I_GetPaletteIndex(int r, int g, int b) { (void)r; (void)g; (void)b; return 0; }
void I_StartTic(void) { if (initialized) I_GetEvent(); }
