/* Host test for the GBA music synthesiser: renders a song from a GBAS blob to raw 16-bit stereo PCM, so it can
   be compared with the Timidity reference (Chocolate Doom's GUS output).
   cc -O2 -I../../platform synthtest.c ../../platform/gba_synth.c -o synthtest
   ./synthtest doom1.snd E1M1 seconds out.raw [amplification] */
#include <stdio.h>
#include <stdlib.h>
#include "gba_synth.h"

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "synthtest blob.snd SONG seconds out.raw [amp]\n"); return 1; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *blob = malloc(n);
    if (fread(blob, 1, n, f) != (size_t)n) return 1;
    fclose(f);
    synth_init(blob);
    const gbas_header_t *h = (const gbas_header_t *)blob;
    synth_set_volume(argc > 5 ? atoi(argv[5]) : 64);
    const gbas_entry_t *e = synth_find(h->mus_table, h->nummus, argv[2]);
    if (e) synth_play(blob + e->offset, e->length, 1);
    else {   /* a MUS file */
        FILE *m = fopen(argv[2], "rb");
        if (!m) { fprintf(stderr, "no song %s\n", argv[2]); return 1; }
        static uint8_t mus[65536];
        size_t len = fread(mus, 1, sizeof mus, m);
        fclose(m);
        synth_play(mus, (uint32_t)len, 1);
    }
    FILE *o = fopen(argv[4], "wb");
    long total = (long)(atof(argv[3]) * h->rate);
    long vsum = 0, vcount = 0; int vmax = 0;
    while (total > 0) {
        int32_t acc[88] = {0};
        int chunk = (int)h->samples_per_frame / 4;
        synth_render(acc, chunk);
        int nv = synth_active_voices(); vsum += nv; vcount++; if (nv > vmax) vmax = nv;
        for (int i = 0; i < chunk; i++) {
            int32_t l = (int16_t)acc[i], r = (acc[i] - l) >> 16;
            l *= 4; r *= 4;
            int16_t s[2] = {(int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l), (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r)};
            fwrite(s, 2, 2, o);
        }
        total -= chunk;
    }
    fclose(o);
    fprintf(stderr, "voices avg %.1f max %d\n", (double)vsum / vcount, vmax);
    return 0;
}
