/*
 * GBA Doom AI Edition: sound effects and GUS music.
 *
 * Output: DirectSound A (left) and B (right), 8-bit, fed by DMA1/DMA2 from two 2-frame buffers at
 * samples_per_frame * 59.73 Hz (13379 Hz by default, set by tools/mkaudio). Timer 0 clocks the FIFOs; it
 * runs exactly samples_per_frame samples per video frame, so the VBlank interrupt restarts the DMAs at the
 * start of each 2-frame buffer and mixes the next frame into the half that just finished. Mixing happens in
 * the interrupt (on the main stack, see gba_call_on_sys_stack), so audio never stalls while a frame renders.
 *
 * Sound effects follow Chocolate Doom's SDL path: 8 channels, panning gains left = (254 - sep) * vol / 127,
 * right = sep * vol / 127 out of 255, no pitch shifting (Chocolate's default for Doom). The samples were
 * resampled offline to the output rate. Music is the GUS synthesiser in gba_synth.c at Chocolate's music
 * volume mapping (volume * 128 / 127 as Timidity's amplification); pausing mutes it as Chocolate does.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include "pico.h"
#include <string.h>
#include "doomtype.h"
#include "i_sound.h"
#include "sounds.h"
#include "gba_hw.h"
#include "gba_synth.h"

#define REG_SOUNDCNT_L REG16(0x04000080)
#define REG_SOUNDCNT_H REG16(0x04000082)
#define REG_SOUNDCNT_X REG16(0x04000084)
#define REG_DMA1SAD    REG32(0x040000BC)
#define REG_DMA1DAD    REG32(0x040000C0)
#define REG_DMA1CNT_H  REG16(0x040000C6)
#define REG_DMA2SAD    REG32(0x040000C8)
#define REG_DMA2DAD    REG32(0x040000CC)
#define REG_DMA2CNT_H  REG16(0x040000D2)
#define FIFO_A         0x040000A0
#define FIFO_B         0x040000A4
#define DMA_SOUND      0xB640   /* enable, FIFO timing, 32-bit, repeat, fixed destination */

#define MAX_SPF 352
#define MAX_BLOCK (MAX_SPF / 4)  /* samples mixed at a time: a quarter frame (accumulator in IWRAM) */
#define NUM_CHANNELS 8

extern const uint8_t gba_snd_data[];
void gba_call_on_sys_stack(void (*fn)(void));
void gba_mix_out(int32_t *acc, int8_t *left, int8_t *right, int n);

typedef struct {
    const int8_t *data;
    uint32_t pos, end;          /* 20.12 */
    uint32_t vol;               /* packed (right << 16) + left */
} sfx_channel_t;

static int8_t __aligned(4) buf_l[2 * MAX_SPF], buf_r[2 * MAX_SPF];
static GBA_IWRAM_BSS int32_t mix_acc[MAX_BLOCK];
static sfx_channel_t channels[NUM_CHANNELS];
static int spf, block;
static volatile uint8_t sound_on, dma_started, playing_half;
/* GBA_TEST_NOMIX=1: run the sound interrupt without mixing, to measure the mixer's cost */
#ifndef GBA_TEST_NOMIX
#define GBA_TEST_NOMIX 0
#endif
static const int gba_test_nomix = GBA_TEST_NOMIX;
static const gbas_header_t *snd;
static const gbas_entry_t *sfx_entry[NUMSFX];
static int music_volume = 127, music_paused;
volatile uint32_t gba_sound_mix_ticks;    /* time spent mixing, in 262144 Hz timer ticks (for the FPS log) */

/* ---------------------------------------------------------------- mixing (VBlank interrupt) */

static void sfx_render(int32_t *acc, int n) {
    for (int c = 0; c < NUM_CHANNELS; c++) {
        sfx_channel_t *ch = &channels[c];
        if (!ch->data) continue;
        uint32_t left = (ch->end - ch->pos) >> 12;
        int k = (uint32_t)n < left ? n : (int)left;
        if (ch->vol) ch->pos = gba_mix_run(acc, k, ch->data, ch->pos, 1 << 12, ch->vol);
        else ch->pos += (uint32_t)k << 12;
        if (ch->pos >= ch->end) ch->data = NULL;
    }
}

static void sound_mix(void) {
    int8_t *l = buf_l + (playing_half ^ 1) * spf, *r = buf_r + (playing_half ^ 1) * spf;
    for (int done = 0; done < spf; done += block) {
        synth_render(mix_acc, block);
        sfx_render(mix_acc, block);
        gba_mix_out(mix_acc, l + done, r + done, block);
    }
}

GBA_IWRAM_CODE void gba_sound_vblank(void) {
    if (!sound_on) return;
    if (!dma_started) {
        /* First start. The FIFO DMAs fetch 16 bytes every 16 samples, and each restart must fall
         * between the last fetch of a buffer and the next one, or that fetch reads past the end.
         * Starting with empty FIFOs about 13 samples into VBlank puts that fetch just before each
         * later VBlank, so the restart has ~13 samples (~1 ms) of slack for interrupt latency. */
        uint32_t line = 160 + 13 * (280896 / spf) / 1232;
        if (REG_VCOUNT >= line - 1) return;     /* too late in this VBlank: try the next one */
        while (REG_VCOUNT < line) {}
        REG_SOUNDCNT_H = 0x9A0C;                /* reset FIFOs */
    }
    if (!dma_started || playing_half) {
        REG_DMA1CNT_H = 0;
        REG_DMA2CNT_H = 0;
        REG_DMA1SAD = (uint32_t)buf_l;
        REG_DMA2SAD = (uint32_t)buf_r;
        REG_DMA1CNT_H = DMA_SOUND;
        REG_DMA2CNT_H = DMA_SOUND;
        dma_started = 1;
        playing_half = 0;
    } else playing_half = 1;
    uint16_t t0 = REG_TM2CNT_L;
    if (!gba_test_nomix) gba_call_on_sys_stack(sound_mix);
    gba_sound_mix_ticks += (uint16_t)(REG_TM2CNT_L - t0);
}

/* ---------------------------------------------------------------- sound effects module */

static boolean snd_init(boolean use_sfx_prefix) {
    (void)use_sfx_prefix;
    snd = (const gbas_header_t *)gba_snd_data;
    if (snd->magic != 0x53414247 || snd->version != 1) return false;
    spf = (int)snd->samples_per_frame;
    block = spf / 4;
    if (spf > MAX_SPF || spf % 16) return false;
    synth_init(gba_snd_data);
    for (int i = 0; i < NUMSFX; i++) {
        should_be_const sfxinfo_t *s = &S_sfx[i];
        if (s->link) s = s->link;
        sfx_entry[i] = s->name[0] ? synth_find(snd->sfx_table, snd->numsfx, s->name) : NULL;
    }
    memset(buf_l, 0, sizeof buf_l);
    memset(buf_r, 0, sizeof buf_r);
    REG_SOUNDCNT_X = 0x0080;                    /* master enable */
    REG_SOUNDCNT_L = 0;
    REG_SOUNDCNT_H = 0x9A0C;                    /* A, B at 100%; A left, B right; timer 0; reset FIFOs */
    REG_DMA1DAD = FIFO_A;
    REG_DMA2DAD = FIFO_B;
    REG_TM0CNT_H = 0;
    REG_TM0CNT_L = (uint16_t)(65536 - 280896 / spf);
    REG_TM0CNT_H = TM_ENABLE;
    sound_on = 1;                               /* the next VBlank starts the DMAs */
    return true;
}

static void snd_shutdown(void) {}
static void snd_update(void) {}

static int snd_lump(should_be_const sfxinfo_t *s) { return (int)(s - S_sfx); }

static uint32_t sfx_volume(int vol, int sep) {
    int left = ((254 - sep) * vol) / 127, right = (sep * vol) / 127;
    if (left < 0) left = 0; else if (left > 255) left = 255;
    if (right < 0) right = 0; else if (right > 255) right = 255;
    /* SDL_mixer: 16-bit sample (s8 << 8) * gain / 255; accumulator units are a quarter of that */
    return ((uint32_t)((right * 64 + 127) / 255) << 16) + (uint32_t)((left * 64 + 127) / 255);
}

static void snd_params(int c, int vol, int sep) {
    if (c < 0 || c >= NUM_CHANNELS) return;
    channels[c].vol = sfx_volume(vol, sep);
}

static int snd_start(should_be_const sfxinfo_t *sfx, int c, int vol, int sep, int pitch) {
    (void)pitch;
    if (c < 0 || c >= NUM_CHANNELS) return -1;
    const gbas_entry_t *e = sfx_entry[sfx - S_sfx];
    uint16_t ime = REG_IME;
    REG_IME = 0;
    channels[c].data = NULL;
    REG_IME = ime;
    if (!e) return -1;
    sfx_channel_t ch = { (const int8_t *)(gba_snd_data + e->offset), 0, e->length << 12, sfx_volume(vol, sep) };
    REG_IME = 0;
    channels[c] = ch;
    REG_IME = ime;
    return c;
}

static void snd_stop(int c) {
    if (c >= 0 && c < NUM_CHANNELS) channels[c].data = NULL;
}

static boolean snd_playing(int c) {
    return c >= 0 && c < NUM_CHANNELS && channels[c].data != NULL;
}

static void snd_cache(should_be_const sfxinfo_t *s, int n) { (void)s; (void)n; }

static snddevice_t gba_sound_devices[] = { SNDDEVICE_SB };

sound_module_t sound_pico_module = {
    gba_sound_devices, (int)count_of(gba_sound_devices),
    snd_init, snd_shutdown, snd_lump, snd_update, snd_params, snd_start, snd_stop, snd_playing, snd_cache,
};

/* ---------------------------------------------------------------- music module */

const char *gba_music_name;   /* set by S_ChangeMusic: the lump name without its D_ prefix */

static void apply_music_volume(void) {
    uint16_t ime = REG_IME;
    REG_IME = 0;
    synth_set_volume(music_paused ? 0 : (music_volume * 128) / 127);
    REG_IME = ime;
}

static boolean mus_init(void) { return snd != NULL; }
static void mus_shutdown(void) {}
static void mus_vol(int v) { music_volume = v; apply_music_volume(); }
static void mus_pause(void) { music_paused = 1; apply_music_volume(); }
static void mus_resume(void) { music_paused = 0; apply_music_volume(); }

static void *mus_reg(should_be_const void *data, int len) {
    (void)data; (void)len;
    if (!snd || !gba_music_name) return NULL;
    return (void *)synth_find(snd->mus_table, snd->nummus, gba_music_name);
}

static void mus_unreg(void *h) { (void)h; }

static void mus_play(void *h, boolean looping) {
    const gbas_entry_t *e = h;
    if (!e) return;
    uint16_t ime = REG_IME;
    REG_IME = 0;
    synth_play(gba_snd_data + e->offset, e->length, looping);
    REG_IME = ime;
}

static void mus_stop(void) {
    uint16_t ime = REG_IME;
    REG_IME = 0;
    synth_stop();
    REG_IME = ime;
}

static boolean mus_playing(void) { return synth_playing(); }

static const snddevice_t gba_music_devices[] = { SNDDEVICE_GUS };

const music_module_t music_opl_module = {
    gba_music_devices, (int)count_of(gba_music_devices),
    mus_init, mus_shutdown, mus_vol, mus_pause, mus_resume, mus_reg, mus_unreg, mus_play, mus_stop, mus_playing, NULL,
};

void I_SetOPLDriverVer(opl_driver_ver_t ver) { (void)ver; }
uint8_t restart_song_state; /* pd_render guards music restarts with this */
