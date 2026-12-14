/* Time base: TM2 at 16.78MHz/64 = 262,144 Hz cascading into TM3 (TM0 clocks the sound DMA), giving a 32-bit tick count
   that wraps after ~4.5 hours. Microseconds = ticks * 15625 / 4096. */
#include "pico.h"
#include "gba_hw.h"
#include "i_timer.h"
#include "doomtype.h"

static uint32_t high_ticks;  /* extends the 32-bit counter past wrap */
static uint32_t last_ticks;

void gba_timer_init(void) {
    REG_TM2CNT_H = 0; REG_TM3CNT_H = 0;
    REG_TM2CNT_L = 0; REG_TM3CNT_L = 0;
    REG_TM3CNT_H = TM_ENABLE | TM_CASCADE;
    REG_TM2CNT_H = TM_ENABLE | TM_FREQ_64;
}

static uint32_t read_ticks(void) {
    uint16_t hi, lo, hi2;
    do {
        hi = REG_TM3CNT_L;
        lo = REG_TM2CNT_L;
        hi2 = REG_TM3CNT_L;
    } while (hi != hi2);
    return ((uint32_t)hi << 16) | lo;
}

static uint64_t ticks_64(void) {
    uint32_t t = read_ticks();
    if (t < last_ticks) high_ticks++;
    last_ticks = t;
    return ((uint64_t)high_ticks << 32) | t;
}

uint64_t time_us_64(void) { return (ticks_64() * 15625u) >> 12; }

uint32_t time_us_32(void) { return (uint32_t)time_us_64(); }

void sleep_ms(uint32_t ms) {
    uint64_t end = time_us_64() + (uint64_t)ms * 1000u;
    while (time_us_64() < end) {}
}

#if GBA_TEST_LOCKSTEP
/* Test builds (TEST_LOCKSTEP=1): game time advances one tic per presented frame (and per sleep, so
   wipes still run), so two builds render the same game states and their FRAMESUM lines compare. */
int gba_lockstep_tic;
int I_GetTime(void) { return gba_lockstep_tic; }
void I_Sleep(int ms) { (void)ms; gba_lockstep_tic++; }
#else
int I_GetTime(void) { return (int)((ticks_64() * TICRATE) >> 18); }   /* 262144 ticks a second */
void I_Sleep(int ms) { if (ms > 0) sleep_ms((uint32_t)ms); }
#endif
int I_GetTimeMS(void) { return (int)((ticks_64() * 125u) >> 15); }
void I_WaitVBL(int count) { I_Sleep((count * 1000) / 70); }
void I_InitTimer(void) { gba_timer_init(); }
