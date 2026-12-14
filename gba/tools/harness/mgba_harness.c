/* Headless mGBA runner for automated testing.
   Usage: mgba_harness rom.gba frames out_prefix [options]
     -s N          save a screenshot of frame N as out_prefix_N.ppm (repeatable; the last frame is always saved)
     -k F:MASK:D   hold keys MASK (GBA KEYINPUT bits, hex: A=1 B=2 Select=4 Start=8 Right=10 Left=20 Up=40 Down=80 R=100 L=200;
                   OR them together) from frame F for D frames (repeatable)
     -p FILE       sample the CPU program counter every 1024 cycles and write the raw samples
                   (uint32 little-endian) to FILE, for tools/harness/profile.py
     -l FILE       with -p: also write the link register of each sample (profile.py -c FUNC shows callers)
     -P N          start sampling at frame N
     -c FILE       log presented frames: "F n" for a Mode 4/5 page flip at frame n, "C n" when the
                   picture changed (tools/harness/fps.py turns this into FPS and 1% lows)
     -q            hide mGBA log output below warning level, except the game's debug printf
     -a FILE       record the audio output as raw 16-bit stereo PCM at 44100 Hz to FILE
   The run stops early, two frames after the game logs an error (I_Error, panic, assert).
   Build: gcc -O2 <mgba C_DEFINES from build/CMakeFiles/mgba.dir/flags.make> mgba_harness.c -I<mgba>/include
   -I<mgba>/build/include -I<mgba>/src -L<mgba>/build -lmgba (the defines must match libmgba).
   The game's printf output (mGBA debug registers) is printed to stdout with a frame number. */
#include <mgba/core/core.h>
#include <mgba/core/blip_buf.h>
#include <mgba/core/config.h>
#include <mgba/core/log.h>
#include <mgba/core/timing.h>
#include <mgba/internal/arm/arm.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_frame;
static FILE *g_prof_lr;   // -l file: the link register at each profile sample (callers of leaf functions)
static FILE *g_changes;   // -c file: page flips and picture changes
static int g_quiet;
static FILE *g_audio;   // -a file: raw 16-bit stereo audio at 44100 Hz
static int g_fatal_frames = -1; /* frames left to run after the game logs an error */

static void log_cb(struct mLogger *logger, int category, enum mLogLevel level, const char *fmt, va_list args) {
    (void)logger;
    const char *cat = mLogCategoryName(category);
    int is_debug = cat && strcmp(cat, "GBA Debug") == 0;
    if (g_quiet && !is_debug && !(level & (mLOG_FATAL | mLOG_ERROR | mLOG_WARN))) return;
    if (!is_debug && (level & (mLOG_DEBUG | mLOG_STUB | mLOG_GAME_ERROR)) && g_quiet) return;
    if (is_debug && (level & (mLOG_FATAL | mLOG_ERROR)) && g_fatal_frames < 0) g_fatal_frames = 2;
    printf("[%6d] %s: ", g_frame, cat ? cat : "?");
    vprintf(fmt, args);
    putchar('\n');
}

static void save_ppm(const char *path, const color_t *buf, unsigned w, unsigned h) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (unsigned i = 0; i < w * h; i++) {
        uint32_t c = buf[i]; /* mGBA 32-bit colour: 0xXXBBGGRR */
        unsigned char px[3] = { c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF };
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}

struct keyev { int frame, mask, dur; };

/* PC sampler: an mTiming event that re-arms itself every PROF_PERIOD cycles. */
#define PROF_PERIOD 1024
static FILE *g_prof;
static int g_prof_start; /* first frame to sample (-P) */
static struct mCore *g_core;
static void prof_cb(struct mTiming *timing, void *ctx, uint32_t late) {
    (void)ctx;
    struct ARMCore *cpu = g_core->cpu;
    uint32_t pc = (uint32_t)cpu->gprs[ARM_PC] - (cpu->executionMode == MODE_THUMB ? 4 : 8);
    if (g_frame >= g_prof_start) {
        fwrite(&pc, 4, 1, g_prof);
        if (g_prof_lr) { uint32_t lr = (uint32_t)cpu->gprs[ARM_LR]; fwrite(&lr, 4, 1, g_prof_lr); }
    }
    mTimingSchedule(timing, (struct mTimingEvent *)ctx, PROF_PERIOD - (int32_t)late);
}
static struct mTimingEvent prof_event = { .name = "harness profiler", .callback = prof_cb };

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s rom frames out_prefix [-s N]... [-k F:MASK:D]... [-q]\n", argv[0]); return 2; }
    int shots[256], nshots = 0;
    struct keyev keys[256]; int nkeys = 0;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc && nshots < 256) shots[nshots++] = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-k") && i + 1 < argc && nkeys < 256) {
            struct keyev *k = &keys[nkeys++];
            if (sscanf(argv[++i], "%d:%x:%d", &k->frame, &k->mask, &k->dur) != 3) { fprintf(stderr, "bad -k\n"); return 2; }
        } else if (!strcmp(argv[i], "-p") && i + 1 < argc) {
            g_prof = fopen(argv[++i], "wb");
            if (!g_prof) { perror(argv[i]); return 2; }
        } else if (!strcmp(argv[i], "-l") && i + 1 < argc) {
            g_prof_lr = fopen(argv[++i], "wb");
            if (!g_prof_lr) { perror(argv[i]); return 2; }
        } else if (!strcmp(argv[i], "-P") && i + 1 < argc) {
            g_prof_start = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-c") && i + 1 < argc) {
            g_changes = fopen(argv[++i], "w");
            if (!g_changes) { perror(argv[i]); return 2; }
        } else if (!strcmp(argv[i], "-a") && i + 1 < argc) {
            g_audio = fopen(argv[++i], "wb");
            if (!g_audio) { perror(argv[i]); return 2; }
        } else if (!strcmp(argv[i], "-q")) g_quiet = 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    static struct mLogger logger = { .log = log_cb };
    mLogSetDefaultLogger(&logger);

    struct mCore *core = mCoreFind(argv[1]);
    if (!core || !core->init(core)) { fprintf(stderr, "no core\n"); return 1; }
    mCoreInitConfig(core, NULL);
    unsigned w, h;
    core->desiredVideoDimensions(core, &w, &h);
    color_t *buf = calloc((size_t)w * h, sizeof(color_t));
    core->setVideoBuffer(core, buf, w);
    if (!mCoreLoadFile(core, argv[1])) { fprintf(stderr, "load failed\n"); return 1; }
    core->reset(core);
    g_core = core;
    if (g_audio) {
        core->setAudioBufferSize(core, 4096);
        blip_set_rates(core->getAudioChannel(core, 0), core->frequency(core), 44100);
        blip_set_rates(core->getAudioChannel(core, 1), core->frequency(core), 44100);
    }
    if (g_prof) {
        prof_event.context = &prof_event;
        mTimingSchedule(core->timing, &prof_event, PROF_PERIOD);
    }
    int frames = atoi(argv[2]);
    char path[512];
    for (g_frame = 0; g_frame < frames; g_frame++) {
        int held = 0;
        for (int k = 0; k < nkeys; k++)
            if (g_frame >= keys[k].frame && g_frame < keys[k].frame + keys[k].dur) held |= keys[k].mask;
        core->setKeys(core, held);
        core->runFrame(core);
        if (g_audio) {
            static int16_t abuf[4096 * 2];
            blip_t *l = core->getAudioChannel(core, 0), *r = core->getAudioChannel(core, 1);
            int avail;
            while ((avail = blip_samples_avail(l)) > 0) {
                if (avail > 4096) avail = 4096;
                int got = blip_read_samples(l, abuf, avail, true);
                blip_read_samples(r, abuf + 1, avail, true);
                fwrite(abuf, 4, (size_t)got, g_audio);
            }
        }
        if (g_fatal_frames >= 0 && g_fatal_frames-- == 0) { g_frame++; break; }
        if (g_changes) {
            /* like Zak's mgba-profiler: a Mode 4/5 page flip counts as a presented frame; for games
               that don't page flip, a change of the picture does. "F n" / "C n" lines. */
            static color_t *prev;
            static uint16_t last_dispcnt;
            uint16_t dispcnt = ((struct GBA *)core->board)->memory.io[REG_DISPCNT >> 1];
            int mode = dispcnt & 7, lmode = last_dispcnt & 7;
            if (g_frame > 0 && (mode == 4 || mode == 5) && (lmode == 4 || lmode == 5) &&
                ((dispcnt ^ last_dispcnt) & 0x10))
                fprintf(g_changes, "F %d\n", g_frame);
            last_dispcnt = dispcnt;
            if (!prev) prev = calloc((size_t)w * h, sizeof(color_t));
            if (memcmp(prev, buf, (size_t)w * h * sizeof(color_t))) {
                fprintf(g_changes, "C %d\n", g_frame);
                memcpy(prev, buf, (size_t)w * h * sizeof(color_t));
            }
        }
        for (int s = 0; s < nshots; s++)
            if (shots[s] == g_frame) {
                snprintf(path, sizeof path, "%s_%d.ppm", argv[3], g_frame);
                save_ppm(path, buf, w, h);
            }
    }
    snprintf(path, sizeof path, "%s_last.ppm", argv[3]);
    save_ppm(path, buf, w, h);
    fprintf(stderr, "ran %d frames, %ux%u, last frame in %s\n", frames, w, h, path);
    if (g_prof) fclose(g_prof);
    if (g_changes) fclose(g_changes);
    core->deinit(core);
    return 0;
}
