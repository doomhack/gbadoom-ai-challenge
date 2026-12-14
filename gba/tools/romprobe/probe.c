/* ROM mapping probe: the ROM is padded with a known pattern (word at ROM offset o = o * 2654435761u ^ 0x5eed1234)
   and this checks every 256 KB of it under several ROM wait-state settings, showing the result on screen.
   Build: see Makefile here. */
#include <stdint.h>
#include <stdio.h>
#include "../../platform/gba_font.h"

#define REG_DISPCNT (*(volatile uint16_t *)0x04000000)
#define REG_WAITCNT (*(volatile uint16_t *)0x04000204)
#define VRAM ((volatile uint16_t *)0x06000000)

/* filled in by mkprobe.py: marker, pattern start offset, ROM size */
const volatile uint32_t probe_info[3] = {0x42524f50, 0, 0};
static int tx = 2, ty = 2;
static void put(const char *s, uint16_t col) {
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c == '\n') { tx = 2; ty += 11; continue; }
        if (tx + 6 > 238) { tx = 2; ty += 11; }
        if (ty + 11 > 160) return;
        const unsigned char *g = gba_font7x11[(c < 32 || c > 127 ? '?' : c) - 32];
        for (int r = 0; r < 11; r++)
            for (int b = 0; b < 7; b++)
                if (g[r] >> b & 1) VRAM[(ty + r) * 240 + tx + b] = col;
        tx += 6;
    }
}
static uint32_t expect(uint32_t o) { return o * 2654435761u ^ 0x5eed1234u; }

int main(void) {
    REG_DISPCNT = 3 | 0x400;
    for (int i = 0; i < 240 * 160; i++) VRAM[i] = 0;
    uint32_t start = probe_info[1], size = probe_info[2];
    static const struct { uint16_t w; const char *name; } ws[] = {
        {0x0000, "4/2 nopf"}, {0x4000, "4/2 pf  "}, {0x0014, "3/1 nopf"}, {0x4317, "3/1 pf  "}, {0x4014, "3/1 pf2 "},
    };
    char line[64];
    snprintf(line, sizeof line, "ROM probe %luK, data from %luK\n", (unsigned long)(size >> 10), (unsigned long)(start >> 10));
    put(line, 0x7fff);
    for (unsigned w = 0; w < sizeof ws / sizeof ws[0]; w++) {
        REG_WAITCNT = ws[w].w;
        uint32_t first_bad = 0, nbad = 0, badval = 0, last_ok = 0;
        for (uint32_t o = start; o + 4 <= size; o += 0x40000) {
            uint32_t v = *(volatile uint32_t *)(0x08000000 + o);
            if (v == expect(o)) last_ok = o;
            else { if (!nbad++) { first_bad = o; badval = v; } }
        }
        snprintf(line, sizeof line, "%s ok..%luK bad %lu\n first %luK=%08lx\n", ws[w].name,
                 (unsigned long)(last_ok >> 10), (unsigned long)nbad, (unsigned long)(first_bad >> 10), (unsigned long)badval);
        put(line, nbad ? 0x001f : 0x03e0);
    }
    REG_WAITCNT = 0x4317;
    for (;;) {}
}
