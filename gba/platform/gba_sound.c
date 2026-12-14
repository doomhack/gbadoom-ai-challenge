/* M1 placeholder: silent sound and music modules. The DirectSound mixer and
   music player replace these in milestone M4. */
#include "pico.h"
#include "doomtype.h"
#include "i_sound.h"

static snddevice_t gba_sound_devices[] = { SNDDEVICE_SB, SNDDEVICE_GENMIDI };

static boolean snd_init(boolean use_sfx_prefix) { (void)use_sfx_prefix; return false; }
static void snd_nop(void) {}
static int snd_lump(should_be_const sfxinfo_t *s) { (void)s; return -1; }
static void snd_params(int c, int v, int s) { (void)c; (void)v; (void)s; }
static int snd_start(should_be_const sfxinfo_t *x, int c, int v, int s, int p) { (void)x; (void)v; (void)s; (void)p; return c; }
static void snd_stop(int c) { (void)c; }
static boolean snd_playing(int c) { (void)c; return false; }
static void snd_cache(should_be_const sfxinfo_t *s, int n) { (void)s; (void)n; }

sound_module_t sound_pico_module = {
    gba_sound_devices, (int)count_of(gba_sound_devices),
    snd_init, snd_nop, snd_lump, snd_nop, snd_params, snd_start, snd_stop, snd_playing, snd_cache,
};

static boolean mus_init(void) { return false; }
static void mus_vol(int v) { (void)v; }
static void *mus_reg(should_be_const void *d, int l) { (void)d; (void)l; return NULL; }
static void mus_unreg(void *h) { (void)h; }
static void mus_play(void *h, boolean l) { (void)h; (void)l; }
static boolean mus_playing(void) { return false; }

const music_module_t music_opl_module = {
    gba_sound_devices, (int)count_of(gba_sound_devices),
    mus_init, snd_nop, mus_vol, snd_nop, snd_nop, mus_reg, mus_unreg, mus_play, snd_nop, mus_playing, snd_nop,
};

void I_SetOPLDriverVer(opl_driver_ver_t ver) { (void)ver; }
uint8_t restart_song_state; /* pd_render guards music restarts with this; meaningful once audio exists */
