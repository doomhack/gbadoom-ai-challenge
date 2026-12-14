/* Entry point: hardware init, then Doom's main loop (never returns). */
#include "pico.h"
#include "gba_hw.h"
#include <stdio.h>

void D_DoomMain(void);

void gba_timer_init(void);

int main(void) {
    /* ROM waitstates 3/1 with prefetch are set in crt0. */
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    gba_timer_init();
    D_DoomMain();
    return 0;
}
