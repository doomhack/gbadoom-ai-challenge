/* Entry point: hardware init, then Doom's main loop (never returns). */
#include "pico.h"
#include "gba_hw.h"
#include <stdio.h>
void I_Error(const char *error, ...);

void D_DoomMain(void);

void gba_timer_init(void);

extern uint32_t __vram_bss_start[], __vram_bss_end[], __vgap0_bss_start[], __vgap0_bss_end[],
                __vgap1_bss_start[], __vgap1_bss_end[];

int main(void) {
    /* renderer arrays kept in spare VRAM (see gba.ld): zero them like .bss */
    for (uint32_t *p = __vram_bss_start; p < __vram_bss_end; p++) *p = 0;
    for (uint32_t *p = __vgap0_bss_start; p < __vgap0_bss_end; p++) *p = 0;
    for (uint32_t *p = __vgap1_bss_start; p < __vgap1_bss_end; p++) *p = 0;
    /* ROM waitstates 3/1 with prefetch are set in crt0. */
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    {
        /* the last word of the ROM: catches flashcarts that do not map all of a large ROM */
        extern const volatile uint32_t gba_data_trailer;
        if (gba_data_trailer != 0x444e4547)
            I_Error("ROM end at %p unreadable (%08lx)", (const void *)&gba_data_trailer, (unsigned long)gba_data_trailer);
    }
    gba_timer_init();
    D_DoomMain();
    return 0;
}
