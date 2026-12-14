/* Headless mGBA runner: runs a ROM for N frames and writes the last frame as a PPM.
   Usage: mgba_harness rom.gba frames out.ppm
   Later milestones add input scripts, per-frame timing and audio capture. */
#include <mgba/core/core.h>
#include <mgba/core/config.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s rom frames out.ppm\n", argv[0]); return 2; }
    struct mCore *core = mCoreFind(argv[1]);
    if (!core || !core->init(core)) { fprintf(stderr, "no core\n"); return 1; }
    mCoreInitConfig(core, NULL);
    unsigned w, h;
    core->desiredVideoDimensions(core, &w, &h);
    color_t *buf = calloc((size_t)w * h, sizeof(color_t));
    core->setVideoBuffer(core, buf, w);
    if (!mCoreLoadFile(core, argv[1])) { fprintf(stderr, "load failed\n"); return 1; }
    core->reset(core);
    int frames = atoi(argv[2]);
    for (int i = 0; i < frames; i++) core->runFrame(core);
    FILE *f = fopen(argv[3], "wb");
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (unsigned i = 0; i < w * h; i++) {
        uint32_t c = buf[i]; /* mGBA 32-bit colour: 0xXXBBGGRR */
        unsigned char px[3] = { c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF };
        fwrite(px, 1, 3, f);
    }
    fclose(f);
    printf("ran %d frames, %ux%u written to %s\n", frames, w, h, argv[3]);
    core->deinit(core);
    return 0;
}
