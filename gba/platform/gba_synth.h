/* GBA Doom AI Edition: GUS music synthesiser (a fixed-point port of the SDL_mixer Timidity that Chocolate
   Doom's GUS mode plays through) and the shared voice mixer. Portable C: the host test tool
   (tools/synthtest) builds it too. */
#ifndef GBA_SYNTH_H
#define GBA_SYNTH_H
#include <stdint.h>

/* The "GBAS" blob written by tools/mkaudio */
typedef struct {
    uint32_t magic, version, samples_per_frame, rate;
    uint32_t numsfx, sfx_table, nummus, mus_table;
    uint32_t numinst, inst_table, prog_map, sine_table;
    uint32_t vol_table, bend_fine, bend_coarse, reserved;
} gbas_header_t;

typedef struct {
    char name[8];
    uint32_t offset, length;
} gbas_entry_t;

/* Mixer accumulator: one 32-bit word per output sample holding left in the low and right in the high 16 bits
   (signed digits), in units of 1/4 of a 16-bit output step: 8-bit output = word >> 6 per half. */
#define SYNTH_ACC_SHIFT 6

/* acc[i] += data[pos >> 12] * vol for n samples, pos += inc each sample; returns the new pos.
   vol = (right << 16) + left, data signed 8-bit. ARM version in gba_mix.S on the GBA. */
uint32_t gba_mix_run(int32_t *acc, int n, const int8_t *data, uint32_t pos, uint32_t inc, uint32_t vol);

void synth_init(const uint8_t *blob);
const gbas_entry_t *synth_find(uint32_t table, uint32_t count, const char *name);
void synth_play(const uint8_t *mus, uint32_t len, int looping);
void synth_stop(void);
int synth_playing(void);
void synth_set_volume(int amplification);   /* Timidity amplification (SDL_mixer music volume, 0-128) */
/* advances the song by one control block of n = samples_per_frame / 4 samples, mixing into acc */
void synth_render(int32_t *acc, int n);
int synth_active_voices(void);

extern const uint8_t *synth_blob;
#endif
