/* GBA video output and frame management (GBA_RENDER).
 *
 * Everything is drawn into gba_screen, an 8-bit 240x160 frame in EWRAM: the classic renderer draws the
 * 3D view natively at 240x134 and the 2D code (status bar, menus, HUD, full-screen pictures) draws
 * vanilla patches scaled from 320x200 (v_video.c). Like vanilla's screen buffer it persists between
 * frames, so the status bar is only redrawn where it changes.
 *
 * Mode 4 VRAM cannot take byte writes, which is why drawing goes to EWRAM first. At the end of each
 * frame the buffer is DMA-copied to the hidden Mode 4 page, and the VBlank interrupt flips pages and
 * loads the palette, so the game never waits for VBlank unless it is faster than the display.
 *
 * This file also provides the rp2040 pd_* frame hooks that D_Display calls (pd_render.cpp is not used).
 */
#include <stdio.h>
#include <string.h>
#include "pico.h"
#include "gba_hw.h"
#include "config.h"
#include "doomtype.h"
#include "doomstat.h"
#include "i_input.h"
#include "i_system.h"
#include "i_timer.h"
#include "i_video.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"
#include "tiny_huff.h"
#include "doom/r_data.h"
#include "doom/f_wipe.h"
#include "doom/hu_stuff.h"
#include "doom/m_menu.h"
#include "doom/r_state.h"
#include "doom/r_main.h"
#include "m_random.h"
#include "picodoom.h"

#define REG_DMA3SAD   REG32(0x040000D4)
#define REG_DMA3DAD   REG32(0x040000D8)
#define REG_DMA3CNT   REG32(0x040000DC)
#define DMA_ENABLE    0x80000000u
#define DMA_32        0x04000000u
#define DCNT_MODE4    0x0004
#define DCNT_PAGE     0x0010
#define DSTAT_VBL_IRQ 0x0008
#define IRQ_VBLANK    0x0001
#define BG_PALETTE    ((volatile uint16_t *)0x05000000)
#define IRQ_HANDLER   (*(void (*volatile *)(void))0x03007FFC)
#define BIOS_IF       (*(volatile uint16_t *)0x03007FF8)
#define MODE4_PAGE(n) ((volatile uint32_t *)(0x06000000 + (n) * 0xA000))

#define GBA_RGB8(r, g, b) ((uint16_t)(((r) >> 3) | (((g) >> 3) << 5) | (((b) >> 3) << 10)))

uint8_t __aligned(4) gba_screen[GBA_SCREEN_W * GBA_SCREEN_H];
pixel_t *I_VideoBuffer = gba_screen;
boolean screenvisible = true;
boolean screensaver_mode = false;
isb_int8_t usegamma = 0;
static boolean initialized;

/* rp2040 globals that the shared code still refers to */
wipestate_t wipestate = WIPESTATE_NONE;
pre_wipe_state_t pre_wipe_state = PRE_WIPE_NONE;
int pd_flag;
volatile uint8_t interp_in_use;

/* ---- page flipping and palette, applied in VBlank ---- */
static uint16_t palette[256];
static volatile uint8_t shown_page;       // page currently displayed
static volatile uint8_t flip_pending;     // a finished page waits for VBlank
static volatile uint8_t palette_pending;
static int8_t next_pal = 0;
volatile uint32_t gba_vblank_count;
void gba_input_vblank(void);
void gba_sound_vblank(void);

GBA_IWRAM_CODE static void vblank_isr(void) {
    uint16_t flags = REG_IF;
    if (flags & IRQ_VBLANK) {
        gba_vblank_count++;
        gba_input_vblank();
        if (flip_pending) {
            shown_page ^= 1;
            REG_DISPCNT = DCNT_MODE4 | DCNT_BG2 | (shown_page ? DCNT_PAGE : 0);
            flip_pending = 0;
        }
        if (palette_pending) {
            volatile uint32_t *dst = (volatile uint32_t *)BG_PALETTE;
            const uint32_t *src = (const uint32_t *)palette;
            for (int i = 0; i < 128; i++) dst[i] = src[i];
            palette_pending = 0;
        }
        REG_IF = IRQ_VBLANK;
        BIOS_IF |= IRQ_VBLANK;
        gba_sound_vblank();
    }
    REG_IF = flags;
    BIOS_IF |= flags;
}

static void build_palette(int pal) {
    static const uint8_t *playpal;
    static bool calculate_palettes;
    if (!playpal) {
        lumpindex_t l = W_GetNumForName("PLAYPAL");
        playpal = W_CacheLumpNum(l, PU_STATIC);
        calculate_palettes = W_LumpLength(l) == 768; // whd_gen keeps only palette 0 when the rest are standard
    }
    if (!calculate_palettes || !pal) {
        const uint8_t *p = playpal + pal * 768;
        for (int i = 0; i < 256; i++, p += 3) {
            int r = p[0], g = p[1], b = p[2];
            if (usegamma) {
                r = gammatable[usegamma - 1][r];
                g = gammatable[usegamma - 1][g];
                b = gammatable[usegamma - 1][b];
            }
            palette[i] = GBA_RGB8(r, g, b);
        }
    } else {
        /* the same colour shift Doom's palettes were made with (as in rp2040-doom) */
        int mul, r0, g0, b0;
        if (pal < 9) {
            mul = pal * 65536 / 9; r0 = 255; g0 = b0 = 0;
        } else if (pal < 13) {
            mul = (pal - 8) * 65536 / 8; r0 = 215; g0 = 186; b0 = 69;
        } else {
            mul = 65536 / 8; r0 = b0 = 0; g0 = 256;
        }
        const uint8_t *p = playpal;
        for (int i = 0; i < 256; i++, p += 3) {
            int r = p[0] + (((r0 - p[0]) * mul) >> 16);
            int g = p[1] + (((g0 - p[1]) * mul) >> 16);
            int b = p[2] + (((b0 - p[2]) * mul) >> 16);
            palette[i] = GBA_RGB8(r, g, b);
        }
    }
}

/* ---- frame-rate log for the test harness: one line every 64 presented frames ---- */
static uint32_t stat_frames, stat_start_us, stat_present_us, stat_draw_us, draw_start_us;
static void frame_stats(uint32_t present_us) {
    uint32_t now = (uint32_t)time_us_64();
    stat_present_us += present_us;
    stat_draw_us += now - draw_start_us;
    if (++stat_frames == 64) {
        uint32_t dt = now - stat_start_us;
        extern volatile uint32_t gba_sound_mix_ticks;   /* 262144 Hz ticks spent mixing audio */
        uint32_t audio_ticks = gba_sound_mix_ticks;
        gba_sound_mix_ticks = 0;
        printf("FPS %lu.%02lu tic=%d draw=%lums present=%lums per frame audio=%lu.%lu%%\n", (unsigned long)(6400000000ull / dt / 100),
               (unsigned long)(6400000000ull / dt % 100), gametic, (unsigned long)(stat_draw_us / 64000),
               (unsigned long)(stat_present_us / 64000), (unsigned long)(audio_ticks * 3815ull / dt / 10),
               (unsigned long)(audio_ticks * 3815ull / dt % 10));
        stat_frames = 0;
        stat_present_us = 0;
        stat_draw_us = 0;
        stat_start_us = now;
    }
}

uint8_t *gba_frame_target GBA_FAST_DATA = gba_screen;
static int page_bar_version[2] = { -1, -1 };   // status bar version each page holds

/* Called just before the 3D view is drawn. In low detail every renderer write is 16 or 32 bits wide,
 * so the view (and the HUD text drawn over it) can go straight into the hidden page, which saves
 * the copy from EWRAM and makes every store cheaper. That page is only free once the last frame
 * has been flipped to; if it hasn't yet, the frame is drawn in gba_screen as usual rather than
 * waiting. Menus, the automap and wipes always use gba_screen. */
void gba_begin_view(int wipe) {
    if (detailshift && !wipe && gamestate == GS_LEVEL && !automapactive && !menuactive && !flip_pending) {
        gba_frame_target = (uint8_t *)MODE4_PAGE(shown_page ^ 1);
    } else {
        gba_frame_target = gba_screen;
    }
}

static void present_frame(void) {
    uint32_t t0 = (uint32_t)time_us_64();
    /* the hidden page may still be waiting to be shown: wait for that VBlank */
    while (flip_pending) {}
    uint8_t *page = (uint8_t *)MODE4_PAGE(shown_page ^ 1);
    int bar = V_GbaBarVersion() != page_bar_version[shown_page ^ 1];
    int first = gba_frame_target == page ? GBA_ST_ROW0 : 0;   // the view is already in the page
    int last = bar ? GBA_SCREEN_H : GBA_ST_ROW0;
    /* copied in 16-row pieces: interrupts wait while a DMA runs, and the sound restart in
     * VBlank only has about a millisecond of slack */
    for (int row = first; row < last; row += 16) {
        int n = last - row < 16 ? last - row : 16;
        REG_DMA3SAD = (uint32_t)(gba_screen + row * GBA_SCREEN_W);
        REG_DMA3DAD = (uint32_t)(page + row * GBA_SCREEN_W);
        REG_DMA3CNT = DMA_ENABLE | DMA_32 | (GBA_SCREEN_W * n / 4);
    }
    page_bar_version[shown_page ^ 1] = V_GbaBarVersion();
    gba_frame_target = gba_screen;
#if GBA_TEST_LOCKSTEP
    {
        extern int gba_lockstep_tic;
        uint32_t h = 2166136261u, hv;
        for (unsigned i = 0; i < sizeof(gba_screen); i++) {
            if (i == GBA_ST_ROW0 * GBA_SCREEN_W) hv = h;
            h = (h ^ page[i]) * 16777619u;
        }
        printf("FRAMESUM %d %08lx view=%08lx\n", gametic, (unsigned long)h, (unsigned long)hv);
        gba_lockstep_tic++;
    }
#endif
    if (next_pal >= 0) {
        build_palette(next_pal);
        next_pal = -1;
        palette_pending = 1;
    }
    flip_pending = 1;
    frame_stats((uint32_t)time_us_64() - t0);
}

/* ---- rp2040 frame hooks called by D_Display ---- */
void pd_init(void) {}

void pd_begin_frame(void) {
    draw_start_us = (uint32_t)time_us_64();
    reset_framedrawables();
}

void pd_end_frame(int wipe) {
    if (gamestate == GS_LEVEL && gametic) HU_Drawer();
    M_Drawer();
    // anything that may have drawn over the status bar rows: the bar must be copied in again
    if (wipe || gamestate != GS_LEVEL || menuactive || viewheight > GBA_SCREEN_H * 168 / 200)
        V_GbaBarDamaged();
    if (pre_wipe_state == PRE_WIPE_EXTRA_FRAME_NEEDED) pre_wipe_state = PRE_WIPE_EXTRA_FRAME_DONE;
    if (!wipe) present_frame();   // a wipe keeps showing the old frame: gba_wipe_start() takes over
}

/* ---- vanilla's screen melt (f_wipe.c wipe_initMelt / wipe_doMelt) ----
 * The start screen is the frame still on display, the end screen the new frame in gba_screen. Each
 * step composes the melted picture straight into the hidden VRAM page, two pixels per halfword write.
 * The melt runs in vanilla's 320x200 coordinates (160 two-pixel columns, the same M_Random offsets)
 * and is scaled to 240x160 as it is drawn. The start screen is kept in the visplane array, which the
 * renderer does not use while a wipe runs (it is rebuilt each frame). */
static int16_t melt_y[SCREENWIDTH];
#define MELT_START ((uint8_t *)visplanes)

void gba_wipe_start(void) {
    _Static_assert(sizeof(visplane_t) * MAXVISPLANES >= GBA_SCREEN_W * GBA_SCREEN_H, "melt buffer");
    while (flip_pending) {}
    REG_DMA3SAD = (uint32_t)MODE4_PAGE(shown_page);
    REG_DMA3DAD = (uint32_t)MELT_START;
    REG_DMA3CNT = DMA_ENABLE | DMA_32 | (GBA_SCREEN_W * GBA_SCREEN_H / 4);
    melt_y[0] = -(M_Random() % 16);
    for (int i = 1; i < SCREENWIDTH; i++) {
        int r = (M_Random() % 3) - 1;
        int y = melt_y[i - 1] + r;
        if (y > 0) y = 0;
        else if (y == -16) y = -15;
        melt_y[i] = (int16_t)y;
    }
}

GBA_IWRAM_CODE static void melt_compose(volatile uint16_t *dst, const uint8_t *rows) {
    for (int p = 0; p < GBA_SCREEN_W / 2; p++, dst++) {
        int ya = rows[2 * p], yb = rows[2 * p + 1];
        const uint8_t *end = gba_screen + 2 * p, *start = MELT_START + 2 * p;
        volatile uint16_t *d = dst;
        for (int y = 0; y < GBA_SCREEN_H; y++, d += GBA_SCREEN_W / 2) {
            int a = y < ya ? end[y * GBA_SCREEN_W] : start[(y - ya) * GBA_SCREEN_W];
            int b = y < yb ? end[y * GBA_SCREEN_W + 1] : start[(y - yb) * GBA_SCREEN_W + 1];
            *d = (uint16_t)(a | (b << 8));
        }
    }
}

/* Advances the melt by ticks and shows it. Returns true when it is finished. */
boolean gba_wipe_melt(int ticks) {
    boolean done = true;
    const int width = SCREENWIDTH / 2, height = SCREENHEIGHT;
    while (ticks--) {
        for (int i = 0; i < width; i++) {
            if (melt_y[i] < 0) {
                melt_y[i]++;
                done = false;
            } else if (melt_y[i] < height) {
                int dy = melt_y[i] < 16 ? melt_y[i] + 1 : 8;
                if (melt_y[i] + dy >= height) dy = height - melt_y[i];
                melt_y[i] += dy;
                done = false;
            }
        }
    }
    /* per GBA column: how many rows of the new frame show at its top */
    uint8_t rows[GBA_SCREEN_W];
    for (int x = 0; x < GBA_SCREEN_W; x++) {
        int y = melt_y[(x * 4 / 3) / 2];
        rows[x] = (uint8_t)(y <= 0 ? 0 : (y * GBA_SCREEN_H + SCREENHEIGHT - 1) / SCREENHEIGHT);
    }
    while (flip_pending) {}
    melt_compose((volatile uint16_t *)MODE4_PAGE(shown_page ^ 1), rows);
    page_bar_version[shown_page ^ 1] = -1;
    if (next_pal >= 0) {
        build_palette(next_pal);
        next_pal = -1;
        palette_pending = 1;
    }
    flip_pending = 1;
    if (done) {
        /* The renderer reads visplane bottoms of unused columns (top 0xff) without setting them, which is
         * harmless while they hold old plane rows (< 0xff), as in vanilla. Pixel bytes of 0xff left there would
         * make R_MakeSpans draw a span on row 255, far past the screen buffer, so clear the melt's copy. */
        memset(visplanes, 0, sizeof(visplane_t) * MAXVISPLANES);
    }
    return done;
}

void pd_end_save_pause(void) {}

/* scratch memory for saving and loading games: the screen, which is redrawn afterwards */
uint8_t *pd_get_work_area(uint32_t *size) {
    *size = sizeof(gba_screen);
    return gba_screen;
}

void th_bit_overrun(th_bit_input *bi) {
    (void)bi;
    I_Error("th_bit_overrun");
}

/* ---- i_video API ---- */
void I_InitGraphics(void) {
    REG_DISPCNT = DCNT_MODE4 | DCNT_BG2;
    shown_page = 0;
    memset(gba_screen, 0, sizeof(gba_screen));
    build_palette(0);
    for (int i = 0; i < 256; i++) BG_PALETTE[i] = palette[i];
    next_pal = -1;
    IRQ_HANDLER = vblank_isr;
    REG_DISPSTAT |= DSTAT_VBL_IRQ;
    REG_IE |= IRQ_VBLANK;
    REG_IME = 1;
    initialized = true;
}

void I_ShutdownGraphics(void) {}
void I_StartFrame(void) {}
void I_SetWindowTitle(const char *title) { (void)title; }
void I_SetPaletteNum(int doompalette) { next_pal = (int8_t)doompalette; }
void I_FinishUpdate(void) {}
void I_UpdateNoBlit(void) {}
void I_ReadScreen(pixel_t *scr) { memcpy(scr, gba_screen, sizeof(gba_screen)); }
void I_BindVideoVariables(void) {}
void I_GraphicsCheckCommandLine(void) {}
void I_CheckIsScreensaver(void) {}
void I_DisplayFPSDots(boolean dots_on) { (void)dots_on; }
int I_GetPaletteIndex(int r, int g, int b) { (void)r; (void)g; (void)b; return 0; }
void I_StartTic(void) { if (initialized) I_GetEvent(); }
