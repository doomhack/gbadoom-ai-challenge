/*
 * GBA Doom AI Edition: GUS music.
 *
 * Chocolate Doom's GUS music mode converts MUS to MIDI (mus2mid.c) and plays it through SDL_mixer's built-in
 * Timidity with the GUS patches named by the DMXGUS lump. This file is a fixed-point port of that pipeline,
 * built to sound the same:
 *   - MUS is read directly, with mus2mid's quirks: MIDI channels allocated in order of first use (MUS 15 is
 *     the drum channel 9), note velocities remembered per MIDI channel across songs, controller values over
 *     127 clamped
 *   - Timidity's event timing (silence before the first note dropped, 16.16 sample counting, the song ending
 *     at its last event, voices cut when a looping song restarts), controllers, voice allocation, sample
 *     choice by key range, envelopes (FAST_DECAY), tremolo, vibrato, pitch bend, panning (centre / hard / the
 *     linear "mystery" pan), sustain pedal and amplification
 *   - patches are loaded offline by tools/mkaudio with Timidity's rules (loop/envelope stripping, drums at
 *     fixed notes, per-sample volume normalisation), stored 8-bit in ROM
 * Differences: no linear interpolation between samples, amplitudes in 1/4-step integer precision, control
 * updates (envelope, tremolo, vibrato) once per mixing block of a quarter frame (4.2 ms; Timidity uses 1 ms).
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <stddef.h>
#include <string.h>
#include "gba_synth.h"

#ifdef GBA_DOOM
/* hot code runs from IWRAM as ARM (one cycle an instruction, long multiplies); ROM code it calls must be
   reachable with long calls */
#define SYNTH_FAST __attribute__((section(".iwram"), long_call, noinline, target("arm")))
#define SYNTH_COLD __attribute__((long_call, noinline))
#else
#define SYNTH_FAST
#define SYNTH_COLD
#endif

#define FRACTION_BITS 12
#define MAX_VOICES 32
#define MAXCHAN 16
#define DRUM_CHANNEL 9
#define SWEEP_TUNING 38
#define VIBRATO_RATE_TUNING 38
#define TREMOLO_RATE_TUNING 38
#define SWEEP_SHIFT 16
#define RATE_SHIFT 5
#define VIBRATO_SAMPLE_INCREMENTS 32
#define SINE_CYCLE_LENGTH 1024
#define NO_PANNING -1
#define MAX_DIE_SAMPLES 8

enum { MODES_16BIT = 1, MODES_UNSIGNED = 2, MODES_LOOPING = 4, MODES_PINGPONG = 8, MODES_REVERSE = 16,
       MODES_SUSTAIN = 32, MODES_ENVELOPE = 64 };
enum { VOICE_FREE, VOICE_ON, VOICE_SUSTAINED, VOICE_OFF, VOICE_DIE };
enum { PANNED_MYSTERY, PANNED_LEFT, PANNED_RIGHT, PANNED_CENTER };

typedef struct {
    uint32_t data, data_length, loop_start, loop_end;
    int32_t low_freq, high_freq, root_freq;
    uint16_t sample_rate;
    uint8_t panning, modes;
    uint8_t env_rate[6], env_offset[6];
    uint8_t trem_sweep, trem_rate, trem_depth, vib_sweep, vib_rate, vib_depth;
    uint16_t pad;
} gbas_sample_t;

typedef struct {
    uint8_t numsamples, drum, note_to_use, pad;
    gbas_sample_t sample[];
} gbas_inst_t;

typedef struct {
    /* mixing */
    const int8_t *data;
    uint32_t pos;
    int32_t inc;                 /* current increment (with vibrato) */
    uint32_t vol;                /* packed (right << 16) + left */
    const gbas_sample_t *sample;
    uint8_t status, channel, note, velocity;
    uint8_t panning, panned, envelope_stage, die_left;
    uint8_t fixed_pitch;         /* drums: Timidity pre-resamples them to their note, so no bend or vibrato */
    /* amplitude */
    int32_t left_amp, right_amp;     /* 24.8 multiples of one accumulator step per sample unit */
    int32_t envelope_volume, envelope_target, envelope_increment;
    int32_t tremolo_phase, tremolo_phase_increment, tremolo_sweep, tremolo_sweep_position;
    int32_t tremolo_volume;          /* 1.15 */
    /* pitch */
    int32_t orig_frequency, frequency;
    int32_t base_inc;                /* increment without vibrato */
    int32_t vibrato_control_ratio, vibrato_counter, vibrato_phase, vibrato_sweep, vibrato_sweep_position;
} voice_t;

typedef struct {
    int8_t panning;      /* -1 = none */
    uint8_t program, volume, expression, sustain, pitchsens;
    int16_t pitchbend;
    int32_t pitchfactor; /* 2.30, 0 = recompute */
} channel_t;

const uint8_t *synth_blob;
static const gbas_header_t *hdr;
static const int16_t *prog_map, *sine_table;
static const uint32_t *vol_table, *bend_fine, *bend_coarse, *inst_table;
static uint32_t out_rate;
static int32_t control_ratio;     /* samples per control update = synth_render's block */
static uint32_t env_rate_scale;   /* 44100 / out_rate in 20.12 */

static voice_t voices[MAX_VOICES];
static channel_t channels[MAXCHAN];
static int amplification = 70;

/* song */
static const uint8_t *song_start, *song_ptr, *song_end;
static int song_looping, playing;
static int counting_time;        /* Timidity strips the silence before the first note */
static int32_t samples_to_next;  /* output samples until the next MUS event group */
static uint32_t sample_cum;      /* 16.16 remainder of Timidity's event timing */
static int32_t tick_inc, tick_corr;
static int8_t channel_map[16];
static uint8_t channel_velocity[16] = {127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127};

static const int32_t freq_table[128] = {
    8176, 8662, 9177, 9723, 10301, 10913, 11562, 12250, 12978, 13750, 14568, 15434,
    16352, 17324, 18354, 19445, 20602, 21827, 23125, 24500, 25957, 27500, 29135, 30868,
    32703, 34648, 36708, 38891, 41203, 43654, 46249, 48999, 51913, 55000, 58270, 61735,
    65406, 69296, 73416, 77782, 82407, 87307, 92499, 97999, 103826, 110000, 116541, 123471,
    130813, 138591, 146832, 155563, 164814, 174614, 184997, 195998, 207652, 220000, 233082, 246942,
    261626, 277183, 293665, 311127, 329628, 349228, 369994, 391995, 415305, 440000, 466164, 493883,
    523251, 554365, 587330, 622254, 659255, 698456, 739989, 783991, 830609, 880000, 932328, 987767,
    1046502, 1108731, 1174659, 1244508, 1318510, 1396913, 1479978, 1567982, 1661219, 1760000, 1864655, 1975533,
    2093005, 2217461, 2349318, 2489016, 2637020, 2793826, 2959955, 3135963, 3322438, 3520000, 3729310, 3951066,
    4186009, 4434922, 4698636, 4978032, 5274041, 5587652, 5919911, 6271927, 6644875, 7040000, 7458620, 7902133,
    8372018, 8869844, 9397273, 9956063, 10548082, 11175303, 11839822, 12543854
};

#ifndef GBA_DOOM
uint32_t gba_mix_run(int32_t *acc, int n, const int8_t *data, uint32_t pos, uint32_t inc, uint32_t vol) {
    while (n--) {
        *acc++ += (int32_t)data[pos >> FRACTION_BITS] * (int32_t)vol;
        pos += inc;
    }
    return pos;
}
#endif

const gbas_entry_t *synth_find(uint32_t table, uint32_t count, const char *name) {
    const gbas_entry_t *e = (const gbas_entry_t *)(synth_blob + table);
    for (uint32_t i = 0; i < count; i++, e++) {
        int k;
        for (k = 0; k < 8; k++) {
            char a = e->name[k], b = name[k];
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) break;
            if (!a) { k = 8; break; }
        }
        if (k == 8) return e;
    }
    return NULL;
}

/* 2^(i / 8192 semitones) for i >= 0, as Timidity's bend_fine[(i >> 5) & 0xFF] * bend_coarse[i >> 13], in 2.30 */
static inline uint32_t bend_factor(int32_t i) {
    uint64_t f = (uint64_t)bend_fine[(i >> 5) & 0xff] * bend_coarse[(i >> 13) & 0x7f];   /* 2.30 * 16.16 */
    return (uint32_t)(f >> 16);
}

static inline int32_t sine(int32_t x) { return sine_table[x & (SINE_CYCLE_LENGTH - 1)]; }

/* ---------------------------------------------------------------- amplitude */

static void recompute_amp(voice_t *v) {
    channel_t *c = &channels[v->channel];
    int32_t tempamp = v->velocity * c->volume * c->expression;   /* 21 bits */
    /* Timidity: amp = tempamp * 2^-21 (centre) * master; accumulator units per sample unit = amp * 32,
       kept in 24.8: tempamp * amplification / 100 / 256 */
    int32_t a = (int32_t)(((int64_t)tempamp * amplification) / 25600);
    if (v->panning > 60 && v->panning < 68) {
        v->panned = PANNED_CENTER;
        v->left_amp = v->right_amp = a;
    } else if (v->panning < 5) {
        v->panned = PANNED_LEFT;
        v->left_amp = a * 2; v->right_amp = 0;
    } else if (v->panning > 123) {
        v->panned = PANNED_RIGHT;
        v->left_amp = 0; v->right_amp = a * 2;
    } else {
        v->panned = PANNED_MYSTERY;
        v->left_amp = (a * (127 - v->panning)) >> 6;
        v->right_amp = (a * v->panning) >> 6;
    }
}

SYNTH_FAST static void apply_envelope_to_amp(voice_t *v) {
    int32_t l = v->left_amp, r = v->right_amp;   /* at most 2^15 */
    if (v->tremolo_phase_increment) { l = (l * v->tremolo_volume) >> 15; r = (r * v->tremolo_volume) >> 15; }
    if (v->sample->modes & MODES_ENVELOPE) {
        int32_t e = (int32_t)vol_table[v->envelope_volume >> 23];
        l = (int32_t)(((uint32_t)l * (uint32_t)e) >> 16);
        r = (int32_t)(((uint32_t)r * (uint32_t)e) >> 16);
    }
    l = (l + 128) >> 8;
    r = (r + 128) >> 8;
    if (l > 63) l = 63;   /* Timidity's MAX_AMP_VALUE */
    if (r > 63) r = 63;
    v->vol = ((uint32_t)r << 16) + (uint32_t)l;
}

/* Returns 1 if the envelope ran out */
SYNTH_FAST static int recompute_envelope(voice_t *v) {
    for (;;) {
        int stage = v->envelope_stage;
        if (stage > 5) { v->status = VOICE_FREE; return 1; }
        if ((v->sample->modes & MODES_ENVELOPE) && (v->status == VOICE_ON || v->status == VOICE_SUSTAINED) && stage > 2) {
            v->envelope_increment = 0;   /* freeze until note off */
            return 0;
        }
        v->envelope_stage = stage + 1;
        int32_t offset = (int32_t)v->sample->env_offset[stage] << (7 + 15);
        if (v->envelope_volume == offset || (stage > 2 && v->envelope_volume < offset)) continue;
        /* convert_envelope_rate with control_ratio = control_ratio at our output rate, FAST_DECAY */
        uint8_t rate = v->sample->env_rate[stage];
        int32_t r = (rate & 0x3f) << ((3 - ((rate >> 6) & 3)) * 3);
        uint32_t inc = ((uint32_t)r * env_rate_scale >> 12) * control_ratio;   /* r * 44100 / rate */
        inc = inc >= (0x40000000 >> 10) ? 0x40000000 : inc << 10;
        v->envelope_target = offset;
        v->envelope_increment = offset < v->envelope_volume ? -(int32_t)inc : (int32_t)inc;
        return 0;
    }
}

SYNTH_FAST static int update_envelope(voice_t *v) {
    v->envelope_volume += v->envelope_increment;
    if ((v->envelope_increment < 0 && v->envelope_volume <= v->envelope_target) ||
        (v->envelope_increment > 0 && v->envelope_volume >= v->envelope_target)) {
        v->envelope_volume = v->envelope_target;
        if (recompute_envelope(v)) return 1;
    }
    return 0;
}

SYNTH_FAST static void update_tremolo(voice_t *v) {
    int32_t depth = v->sample->trem_depth << 7;
    if (v->tremolo_sweep) {
        v->tremolo_sweep_position += v->tremolo_sweep;
        if (v->tremolo_sweep_position >= (1 << SWEEP_SHIFT)) v->tremolo_sweep = 0;
        else depth = (depth * v->tremolo_sweep_position) >> SWEEP_SHIFT;
    }
    v->tremolo_phase += v->tremolo_phase_increment;
    /* 1 - (sin + 1) * depth / 2^17 */
    v->tremolo_volume = 32768 - (int32_t)(((uint32_t)(sine(v->tremolo_phase >> RATE_SHIFT) + 32768) * (uint32_t)depth) >> 17);
}

/* ---------------------------------------------------------------- pitch */

static int32_t increment_for(const voice_t *v, int32_t frequency) {
    const gbas_sample_t *s = v->sample;
    if (!s->root_freq) return 1 << FRACTION_BITS;
    return (int32_t)(((uint64_t)s->sample_rate * (uint32_t)frequency << FRACTION_BITS) /
                     ((uint64_t)(uint32_t)s->root_freq * out_rate));
}

SYNTH_FAST static void update_vibrato(voice_t *v) {
    int32_t depth = v->sample->vib_depth << 7;
    if (v->vibrato_sweep) {
        v->vibrato_sweep_position += v->vibrato_sweep;
        if (v->vibrato_sweep_position >= (1 << SWEEP_SHIFT)) v->vibrato_sweep = 0;
        else depth = (depth * v->vibrato_sweep_position) >> SWEEP_SHIFT;
    }
    int32_t pb = (sine(v->vibrato_phase * (SINE_CYCLE_LENGTH / (2 * VIBRATO_SAMPLE_INCREMENTS))) * depth) / 32767;
    /* Timidity divides by f(-pb) for negative pb: 1 / 2^(x/12) = 2^((12 - x)/12) / 2 */
    uint32_t f = pb < 0 ? bend_factor(12 * 8192 + pb) >> 1 : bend_factor(pb);
    v->inc = (int32_t)(((uint64_t)(uint32_t)v->base_inc * f) >> 30);
}

static void recompute_freq(voice_t *v) {
    channel_t *c = &channels[v->channel];
    int pb = c->pitchbend;
    if (v->fixed_pitch) return;
    if (pb == 0x2000 || pb < 0 || pb > 0x3fff) v->frequency = v->orig_frequency;
    else {
        pb -= 0x2000;
        if (!c->pitchfactor) {
            int32_t i = pb * c->pitchsens;
            if (pb < 0) i = -i;
            c->pitchfactor = (int32_t)bend_factor(i);
        }
        if (pb > 0) v->frequency = (int32_t)(((int64_t)c->pitchfactor * v->orig_frequency) >> 30);
        else v->frequency = (int32_t)(((int64_t)v->orig_frequency << 30) / (uint32_t)c->pitchfactor);
    }
    v->base_inc = increment_for(v, v->frequency);
    if (!v->vibrato_control_ratio) v->inc = v->base_inc;   /* vibrato voices pick it up at their next update */
}

/* ---------------------------------------------------------------- notes */

static int find_voice(int ch, int note) {
    int lowest = -1;
    for (int i = MAX_VOICES - 1; i >= 0; i--) {
        voice_t *v = &voices[i];
        if (v->status == VOICE_FREE) lowest = i;
        else if (v->channel == ch && v->note == note && v->status != VOICE_DIE) {
            v->status = VOICE_DIE;
            v->die_left = MAX_DIE_SAMPLES;
        }
    }
    if (lowest >= 0) return lowest;
    int32_t lv = 0x7fffffff;
    for (int i = MAX_VOICES - 1; i >= 0; i--) {
        voice_t *v = &voices[i];
        if (v->status != VOICE_ON && v->status != VOICE_DIE) {
            int32_t m = (int32_t)(v->vol & 0xffff);
            if (v->panned == PANNED_MYSTERY && (int32_t)(v->vol >> 16) > m) m = (int32_t)(v->vol >> 16);
            if (m < lv) { lv = m; lowest = i; }
        }
    }
    if (lowest >= 0) { voices[lowest].status = VOICE_FREE; return lowest; }
    return 0;   /* Timidity reuses voice 0 when every voice is busy */
}

SYNTH_FAST static int voice_control(voice_t *v);

static void start_note(int ch, int note, int vel) {
    const gbas_inst_t *ip;
    int idx = prog_map[ch == DRUM_CHANNEL ? 128 + note : channels[ch].program];
    if (idx < 0) return;
    ip = (const gbas_inst_t *)(synth_blob + inst_table[idx]);
    int key = ip->note_to_use ? ip->note_to_use : note;
    int32_t f = freq_table[key & 0x7f];
    const gbas_sample_t *sp = NULL;
    for (int i = 0; i < ip->numsamples; i++)
        if (ip->sample[i].low_freq <= f && ip->sample[i].high_freq >= f) { sp = &ip->sample[i]; break; }
    if (!sp) {
        int32_t cdiff = 0x7fffffff;
        for (int i = 0; i < ip->numsamples; i++) {
            int32_t d = ip->sample[i].root_freq - f;
            if (d < 0) d = -d;
            if (d < cdiff) { cdiff = d; sp = &ip->sample[i]; }
        }
    }
    voice_t *v = &voices[find_voice(ch, note)];
    v->orig_frequency = f;
    v->sample = sp;
    v->data = (const int8_t *)(synth_blob + sp->data);
    v->status = VOICE_ON;
    v->channel = (uint8_t)ch;
    v->note = (uint8_t)note;
    v->velocity = (uint8_t)vel;
    v->pos = 0;
    v->tremolo_phase = 0;
    v->tremolo_volume = 32768;
    if (sp->trem_rate && sp->trem_depth) {
        v->tremolo_phase_increment = (int32_t)(((int64_t)SINE_CYCLE_LENGTH * control_ratio * sp->trem_rate << RATE_SHIFT) /
                                               ((int64_t)TREMOLO_RATE_TUNING * out_rate));
        v->tremolo_sweep = sp->trem_sweep ? (int32_t)(((int64_t)control_ratio * SWEEP_TUNING << SWEEP_SHIFT) / ((int64_t)out_rate * sp->trem_sweep)) : 0;
    } else v->tremolo_phase_increment = v->tremolo_sweep = 0;
    v->tremolo_sweep_position = 0;
    if (sp->vib_rate && sp->vib_depth) {
        v->vibrato_control_ratio = (int32_t)((VIBRATO_RATE_TUNING * out_rate) / (sp->vib_rate * 2 * VIBRATO_SAMPLE_INCREMENTS));
        if (v->vibrato_control_ratio < 1) v->vibrato_control_ratio = 1;
        v->vibrato_sweep = sp->vib_sweep ? (int32_t)(((int64_t)v->vibrato_control_ratio * SWEEP_TUNING << SWEEP_SHIFT) / ((int64_t)out_rate * sp->vib_sweep)) : 0;
    } else v->vibrato_control_ratio = v->vibrato_sweep = 0;
    v->vibrato_sweep_position = v->vibrato_counter = v->vibrato_phase = 0;
    v->panning = channels[ch].panning != NO_PANNING ? (uint8_t)channels[ch].panning : sp->panning;
    v->fixed_pitch = ip->note_to_use != 0 && !(sp->modes & MODES_LOOPING);
    if (v->fixed_pitch) {
        v->vibrato_control_ratio = 0;
        v->inc = v->base_inc = increment_for(v, f);
    } else recompute_freq(v);
    recompute_amp(v);
    if (sp->modes & MODES_ENVELOPE) {
        v->envelope_stage = 0;
        v->envelope_volume = 0;
        recompute_envelope(v);
    } else v->envelope_increment = 0;
    apply_envelope_to_amp(v);
    if (!voice_control(v)) v->status = VOICE_FREE;   /* Timidity updates the signal before the first sample */
}

static void finish_note(voice_t *v) {
    if (v->sample->modes & MODES_ENVELOPE) {
        v->envelope_stage = 3;
        v->status = VOICE_OFF;
        recompute_envelope(v);
        apply_envelope_to_amp(v);
    } else v->status = VOICE_OFF;
}

static void note_off(int ch, int note) {
    for (int i = MAX_VOICES - 1; i >= 0; i--) {
        voice_t *v = &voices[i];
        if (v->status == VOICE_ON && v->channel == ch && v->note == note) {
            if (channels[ch].sustain) v->status = VOICE_SUSTAINED;
            else finish_note(v);
        }
    }
}

static void reset_controllers(int c) {
    channels[c].volume = 90;
    channels[c].expression = 127;
    channels[c].sustain = 0;
    channels[c].pitchbend = 0x2000;
    channels[c].pitchfactor = 0;
}

static void reset_midi(void) {
    for (int i = 0; i < MAXCHAN; i++) {
        reset_controllers(i);
        channels[i].program = 0;
        channels[i].panning = NO_PANNING;
        channels[i].pitchsens = 2;
    }
    for (int i = 0; i < MAX_VOICES; i++) voices[i].status = VOICE_FREE;
}

static void adjust_volume(int c) {
    for (int i = MAX_VOICES - 1; i >= 0; i--) {
        voice_t *v = &voices[i];
        if (v->channel == c && (v->status == VOICE_ON || v->status == VOICE_SUSTAINED)) {
            recompute_amp(v);
            apply_envelope_to_amp(v);
        }
    }
}

/* ---------------------------------------------------------------- MUS sequencing (mus2mid semantics) */

static int midi_channel(int mus_ch) {
    if (mus_ch == 15) return DRUM_CHANNEL;
    if (channel_map[mus_ch] < 0) {
        int max = -1;
        for (int i = 0; i < 16; i++) if (channel_map[i] > max) max = channel_map[i];
        int r = max + 1;
        if (r == DRUM_CHANNEL) r++;
        channel_map[mus_ch] = (int8_t)r;
        /* mus2mid sends "all notes off" when a channel is first used: nothing is playing on it yet */
    }
    return channel_map[mus_ch];
}

static void controller(int ch, int num, int val) {
    channel_t *c = &channels[ch];
    if (val & 0x80) val = 0x7f;
    switch (num) {
    case 3: c->volume = (uint8_t)val; adjust_volume(ch); break;                 /* MIDI 7 */
    case 4: c->panning = (int8_t)val; break;                                     /* MIDI 10 */
    case 5: c->expression = (uint8_t)val; adjust_volume(ch); break;              /* MIDI 11 */
    case 8:                                                                      /* MIDI 64 */
        c->sustain = val >= 64;
        if (!c->sustain)
            for (int i = MAX_VOICES - 1; i >= 0; i--)
                if (voices[i].status == VOICE_SUSTAINED && voices[i].channel == ch) finish_note(&voices[i]);
        break;
    default: break;   /* bank select LSB, modulation, reverb, chorus, soft pedal: Timidity ignores them */
    }
}

static void system_event(int ch, int num) {
    switch (num) {
    case 10:   /* all sounds off */
        for (int i = MAX_VOICES - 1; i >= 0; i--) {
            voice_t *v = &voices[i];
            if (v->channel == ch && v->status != VOICE_FREE && v->status != VOICE_DIE) {
                v->status = VOICE_DIE; v->die_left = MAX_DIE_SAMPLES;
            }
        }
        break;
    case 11:   /* all notes off */
        for (int i = MAX_VOICES - 1; i >= 0; i--) {
            voice_t *v = &voices[i];
            if (v->status == VOICE_ON && v->channel == ch) {
                if (channels[ch].sustain) v->status = VOICE_SUSTAINED;
                else finish_note(v);
            }
        }
        break;
    case 14: reset_controllers(ch); break;
    default: break;   /* mono / poly: ignored */
    }
}

SYNTH_COLD static void song_restart(void) {
    song_ptr = song_start;
    counting_time = 1;
    samples_to_next = 0;
    sample_cum = 0;
    for (int i = 0; i < 16; i++) channel_map[i] = -1;
    reset_midi();
}

/* Plays the next MUS event group. Returns 0 at the end of the song. */
SYNTH_COLD static int song_group(void) {
    for (;;) {
        if (song_ptr >= song_end) return 0;
        int ev = *song_ptr++, type = (ev >> 4) & 7;
        int ch = midi_channel(ev & 15);
        if (song_ptr >= song_end && type != 6) return 0;
        switch (type) {
        case 0: note_off(ch, *song_ptr++ & 0x7f); break;
        case 1: {
            int key = *song_ptr++;
            if (key & 0x80) channel_velocity[ch] = *song_ptr++ & 0x7f;
            int vel = channel_velocity[ch];
            counting_time = 0;
            if (vel) start_note(ch, key & 0x7f, vel);
            else note_off(ch, key & 0x7f);
            break;
        }
        case 2: {
            channel_t *c = &channels[ch];
            c->pitchbend = (int16_t)(*song_ptr++ * 64);
            c->pitchfactor = 0;
            for (int i = MAX_VOICES - 1; i >= 0; i--)
                if (voices[i].status != VOICE_FREE && voices[i].channel == ch) recompute_freq(&voices[i]);
            break;
        }
        case 3: {
            int num = *song_ptr++;
            if (num < 10 || num > 14) return 0;
            system_event(ch, num);
            break;
        }
        case 4: {
            int num = *song_ptr++, val = *song_ptr++;
            if (num == 0) {
                if (ch != DRUM_CHANNEL) channels[ch].program = (uint8_t)(val & 0x7f);
            } else if (num > 9) return 0;
            else controller(ch, num, val);
            break;
        }
        case 6: return 0;
        default: return 0;
        }
        if (ev & 0x80) break;
    }
    /* delay to the next group */
    uint32_t delay = 0;
    int b;
    do {
        if (song_ptr >= song_end) return 0;
        b = *song_ptr++;
        delay = delay * 128 + (b & 0x7f);
    } while (b & 0x80);
    /* the song ends at its last event: the delay before a group holding only the score end is dropped */
    if (song_ptr < song_end && ((*song_ptr >> 4) & 7) == 6) return 0;
    if (!counting_time) {
        samples_to_next = tick_inc * (int32_t)delay;
        sample_cum += (uint32_t)tick_corr * delay;
        if (sample_cum & 0xffff0000u) {
            samples_to_next += (sample_cum >> 16) & 0xffff;
            sample_cum &= 0xffff;
        }
    }
    return 1;
}

/* ---------------------------------------------------------------- mixing */

/* ceil(span / inc), known to be under one block: no division on the GBA */
static inline uint32_t samples_before(uint32_t span, uint32_t inc) {
    uint32_t k = 1, a = inc;
    while (a < span) { a += inc; k++; }
    return k;
}

/* Timidity's update_signal (every control_ratio samples) and rs_vib_* increments. Returns 0 if the voice ended. */
SYNTH_FAST static int voice_control(voice_t *v) {
    if (v->status == VOICE_DIE) return 1;
    if (v->envelope_increment || v->tremolo_phase_increment) {
        if (v->envelope_increment && update_envelope(v)) return 0;
        if (v->tremolo_phase_increment) update_tremolo(v);
        apply_envelope_to_amp(v);
    }
    if (v->vibrato_control_ratio) {
        int changed = v->vibrato_counter == 0;
        v->vibrato_counter += control_ratio;
        while (v->vibrato_counter >= v->vibrato_control_ratio) {
            v->vibrato_counter -= v->vibrato_control_ratio;
            if (v->vibrato_phase++ >= 2 * VIBRATO_SAMPLE_INCREMENTS - 1) v->vibrato_phase = 0;
            changed = 1;
        }
        if (changed) update_vibrato(v);
    }
    return 1;
}

SYNTH_FAST static void mix_voice(voice_t *v, int32_t *acc, int n) {
    const gbas_sample_t *s = v->sample;
    uint32_t pos = v->pos, inc = v->inc > 0 ? (uint32_t)v->inc : 1;
    if (v->status == VOICE_DIE) {
        /* Timidity ramps a killed note out over 20 samples at 44.1 kHz */
        uint32_t end = s->data_length;
        int c = n < v->die_left ? n : v->die_left;
        if (pos >= end) c = 0;
        else if (inc * (uint32_t)c > end - pos) c = (int)samples_before(end - pos, inc);
        if (c > 0) gba_mix_run(acc, c, v->data, pos, inc, (v->vol >> 1) & 0x7fff7fffu);
        v->status = VOICE_FREE;
        return;
    }
    while (n > 0) {
        int looping = (s->modes & MODES_LOOPING) && s->loop_end > s->loop_start &&
                      ((s->modes & MODES_ENVELOPE) || v->status == VOICE_ON || v->status == VOICE_SUSTAINED);
        uint32_t end = looping ? s->loop_end : s->data_length;
        if (looping) while (pos >= end) pos -= end - s->loop_start;
        if (pos >= end) { v->status = VOICE_FREE; break; }
        int k = n;
        if (inc * (uint32_t)k > end - pos) k = (int)samples_before(end - pos, inc);
        /* below one unit on both sides (a peak of 2/256 of full scale) the voice is not worth mixing */
        if (v->vol & 0xfffefffeu) pos = gba_mix_run(acc, k, v->data, pos, inc, v->vol);
        else pos += inc * (uint32_t)k;
        acc += k; n -= k;
        if (!looping && pos >= end) { v->status = VOICE_FREE; break; }
    }
    v->pos = pos;
}

/* Mixes one control block (control_ratio samples) */
SYNTH_FAST void synth_render(int32_t *acc, int n) {
    voice_t *act[MAX_VOICES];
    int na = 0;
    if (!playing) return;
    for (voice_t *v = voices; v < voices + MAX_VOICES; v++)
        if (v->status != VOICE_FREE) {
            if (voice_control(v)) act[na++] = v;
            else v->status = VOICE_FREE;
        }
    while (n > 0) {
        if (playing && samples_to_next <= 0) {
            while (playing && samples_to_next <= 0) {
                if (!song_group()) {
                    if (song_looping) song_restart();
                    else { playing = 0; for (int i = 0; i < MAX_VOICES; i++) voices[i].status = VOICE_FREE; }
                }
            }
            na = 0;   /* notes started or stopped */
            for (voice_t *v = voices; v < voices + MAX_VOICES; v++)
                if (v->status != VOICE_FREE) act[na++] = v;
        }
        if (!playing) return;
        int seg = n < samples_to_next ? n : samples_to_next;
        for (int i = 0; i < na; i++)
            if (act[i]->status != VOICE_FREE) mix_voice(act[i], acc, seg);
        acc += seg; n -= seg;
        samples_to_next -= seg;
    }
}

/* ---------------------------------------------------------------- API */

void synth_init(const uint8_t *blob) {
    synth_blob = blob;
    hdr = (const gbas_header_t *)blob;
    prog_map = (const int16_t *)(blob + hdr->prog_map);
    sine_table = (const int16_t *)(blob + hdr->sine_table);
    vol_table = (const uint32_t *)(blob + hdr->vol_table);
    bend_fine = (const uint32_t *)(blob + hdr->bend_fine);
    bend_coarse = (const uint32_t *)(blob + hdr->bend_coarse);
    inst_table = (const uint32_t *)(blob + hdr->inst_table);
    out_rate = hdr->rate;
    control_ratio = (int32_t)hdr->samples_per_frame / 4;
    env_rate_scale = (44100u << 12) / out_rate;
    /* Timidity compute_sample_increment: tempo 500000 us per quarter note, 70 ticks per quarter (mus2mid) */
    uint32_t a = (uint32_t)(((uint64_t)500000 * out_rate * 65536) / 1000000 / 70);
    tick_corr = (int32_t)(a & 0xffff);
    tick_inc = (int32_t)(a >> 16);
    playing = 0;
}

void synth_play(const uint8_t *mus, uint32_t len, int looping) {
    playing = 0;
    if (len < 16 || mus[0] != 'M' || mus[1] != 'U' || mus[2] != 'S' || mus[3] != 0x1a) return;
    uint32_t start = mus[6] | mus[7] << 8;
    song_start = mus + start;
    song_end = mus + len;
    song_looping = looping;
    song_restart();
    playing = 1;
}

void synth_stop(void) {
    playing = 0;
    for (int i = 0; i < MAX_VOICES; i++) voices[i].status = VOICE_FREE;
}

int synth_playing(void) { return playing; }

void synth_set_volume(int amp) {
    if (amp < 0) amp = 0;
    if (amp > 800) amp = 800;
    amplification = amp;
    for (int i = 0; i < MAX_VOICES; i++)
        if (voices[i].status != VOICE_FREE) { recompute_amp(&voices[i]); apply_envelope_to_amp(&voices[i]); }
}

int synth_active_voices(void) {
    int n = 0;
    for (int i = 0; i < MAX_VOICES; i++) n += voices[i].status != VOICE_FREE;
    return n;
}
