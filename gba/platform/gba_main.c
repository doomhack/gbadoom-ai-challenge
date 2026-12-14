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
        if (gba_data_trailer != 0x444e4547) {
            const volatile uint32_t *end = &gba_data_trailer;
            I_Error("This cart does not map the whole ROM.\nROM end %p reads %08lx (want 444e4547).\n"
                    "end-16MB: %08lx\n9000000: %08lx\n8000000: %08lx\n9800000: %08lx\n8800000: %08lx",
                    (const void *)end, (unsigned long)*end,
                    (unsigned long)*(const volatile uint32_t *)((uintptr_t)end - 0x1000000),
                    (unsigned long)*(const volatile uint32_t *)0x09000000, (unsigned long)*(const volatile uint32_t *)0x08000000,
                    (unsigned long)*(const volatile uint32_t *)0x09800000, (unsigned long)*(const volatile uint32_t *)0x08800000);
        }
    }
    gba_timer_init();
    D_DoomMain();
    return 0;
}
