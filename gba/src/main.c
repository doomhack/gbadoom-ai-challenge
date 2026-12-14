/* M0 skeleton: Mode 4 page-flipped test pattern drawn by an ARM routine in IWRAM.
   Proves the toolchain, linker sections, IWRAM code, and pixel-pair VRAM writes. */
#include "gba.h"

static void vsync(void) {
    while (REG_VCOUNT >= 160) {}
    while (REG_VCOUNT < 160) {}
}

/* Writes two pixels per 16-bit store, the way the real column drawers will. */
IWRAM_CODE void draw_pattern(volatile uint16_t *page, unsigned frame) {
    for (unsigned y = 0; y < SCREEN_H; y++) {
        volatile uint16_t *row = page + y * (SCREEN_W / 2);
        for (unsigned x = 0; x < SCREEN_W / 2; x++) {
            uint8_t c0 = (uint8_t)((x * 2 + y + frame) & 0xFF);
            uint8_t c1 = (uint8_t)((x * 2 + 1 + y + frame) & 0xFF);
            row[x] = (uint16_t)(c0 | (c1 << 8));
        }
    }
}

int main(void) {
    for (int i = 0; i < 256; i++) {
        int r = (i >> 3) & 31, g = (i * 3 >> 3) & 31, b = (255 - i) >> 3;
        PAL_BG[i] = (uint16_t)(r | (g << 5) | (b << 10));
    }
    unsigned frame = 0;
    int back = 1;
    REG_DISPCNT = DCNT_MODE4 | DCNT_BG2;
    for (;;) {
        draw_pattern(back ? VRAM_PAGE1 : VRAM_PAGE0, frame++);
        vsync();
        REG_DISPCNT = DCNT_MODE4 | DCNT_BG2 | (back ? DCNT_PAGE : 0);
        back ^= 1;
    }
}
