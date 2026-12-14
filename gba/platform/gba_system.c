/* System services for the GBA: memory, errors, debug output, misc stubs. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pico.h"
#include "gba_hw.h"
#include "doomtype.h"
#include "i_system.h"
#include "i_video.h"
#include "z_zone.h"
#include "m_config.h"
#include "d_iwad.h"

/* ---- mGBA debug log (ignored on real hardware) ---- */
#define MGBA_DEBUG_ENABLE REG16(0x04FFF780)
#define MGBA_DEBUG_FLAGS  REG16(0x04FFF700)
#define MGBA_DEBUG_STRING ((volatile char *)0x04FFF600)
static int mgba_debug_ok = -1;

static void mgba_log_line(const char *s, int len, int level) {
    if (mgba_debug_ok < 0) {
        MGBA_DEBUG_ENABLE = 0xC0DE;
        mgba_debug_ok = MGBA_DEBUG_ENABLE == 0x1DEA;
    }
    if (!mgba_debug_ok) return;
    if (len > 255) len = 255;
    for (int i = 0; i < len; i++) MGBA_DEBUG_STRING[i] = s[i];
    MGBA_DEBUG_STRING[len] = 0;
    MGBA_DEBUG_FLAGS = (uint16_t)(level | 0x100);
}

/* newlib stdout/stderr: buffer to lines and send to the mGBA log (level 3 = info). */
static char line_buf[256];
static int line_len;
int _write(int fd, const char *buf, int len) {
    (void)fd;
    for (int i = 0; i < len; i++) {
        char c = buf[i];
        if (c == '\n' || line_len == (int)sizeof(line_buf) - 1) {
            mgba_log_line(line_buf, line_len, 3);
            line_len = 0;
            if (c == '\n') continue;
        }
        line_buf[line_len++] = c;
    }
    return len;
}
/* devkitARM's newlib goes through libsysbase's _write_r (devoptab), not _write: route it here too. */
struct _reent;
int _write_r(struct _reent *r, int fd, const void *buf, size_t len) { (void)r; return _write(fd, buf, (int)len); }

/* ---- fatal errors: log, then show a red screen and halt ---- */
#include "gba_font.h"
static void gba_fatal_text(const char *s) {
    int x = 4, y = 4;
    for (; *s && y + 11 <= 160; s++) {
        int c = (unsigned char)*s;
        if (c == '\n' || x + 7 > 236) { x = 4; y += 12; if (c == '\n') continue; }
        if (c < 32 || c > 127) c = '?';
        const unsigned char *g = gba_font7x11[c - 32];
        for (int r = 0; r < 11; r++)
            for (int b = 0; b < 7; b++)
                if (g[r] >> b & 1) VRAM[(y + r) * 240 + x + b] = 0x7FFF;
        x += 7;
    }
}

static void __attribute__((noreturn)) gba_fatal(const char *fmt, va_list ap) {
    static char msg[400];
    vsnprintf(msg, sizeof(msg), fmt, ap);
    /* show the message on screen first (real hardware has no log), then log it for mGBA */
    REG_IME = 0;
    REG_DISPCNT = DCNT_MODE3 | DCNT_BG2;
    for (int i = 0; i < 240 * 160; i++) VRAM[i] = 0x0010;
    gba_fatal_text(msg);
    mgba_log_line(msg, (int)strlen(msg), 1 /* error */);
    /* crude backtrace: ROM code addresses found on the stack (resolve with addr2line) */
    {
        extern char __text_end[];
        uint32_t *sp = (uint32_t *)__builtin_frame_address(0);
        int n = snprintf(msg, sizeof(msg), "stack:");
        for (int i = 0; i < 256 && n < (int)sizeof(msg) - 10; i++) {
            uint32_t v = sp[i];
            if (sp + i >= (uint32_t *)0x03008000) break;
            if (v >= 0x08000000u && v < (uint32_t)__text_end && (v & 1))
                n += snprintf(msg + n, sizeof(msg) - n, " %lx", (unsigned long)(v - 1));
        }
        mgba_log_line(msg, n, 1);
    }
    for (;;) {}
}

void panic(const char *fmt, ...) { va_list ap; va_start(ap, fmt); gba_fatal(fmt, ap); }
void panic_unsupported(void) { panic("unsupported"); }
void I_Error(const char *error, ...) { va_list ap; va_start(ap, error); gba_fatal(error, ap); }
void __attribute__((noreturn)) I_Quit(void) { panic("I_Quit"); }
void __assert_func(const char *file, int line, const char *func, const char *expr) {
    panic("assert %s:%d %s: %s", file, line, func ? func : "", expr);
}
void abort(void) { panic("abort"); }

/* ---- memory: one zone heap from the end of static data to the end of EWRAM ----
   rp2040-doom routes malloc/calloc/free into the zone (USE_ZONE_FOR_MALLOC). Short pointers
   cover exactly the 256K of EWRAM, so everything the game allocates stays reachable. */
extern char __heap_start[], __heap_end[];
byte *I_ZoneBase(int *size) {
    uintptr_t start = ((uintptr_t)__heap_start + 3) & ~3u;
    *size = (int)((uintptr_t)__heap_end - start);
    printf("zone memory: %p, %x bytes\n", (void *)start, *size);
    return (byte *)start;
}
void *__wrap_malloc(size_t size) { return Z_MallocNoUser((int)size, PU_STATIC); }
void *__wrap_calloc(size_t count, size_t size) {
    void *p = Z_MallocNoUser((int)(count * size), PU_STATIC);
    memset(p, 0, count * size);
    return p;
}
void __wrap_free(void *mem) { if (mem) Z_Free(mem); }
void *__wrap_realloc(void *ptr, size_t size) { (void)ptr; (void)size; panic("realloc unsupported"); }
void *I_Realloc(void *ptr, size_t size) { (void)ptr; (void)size; panic("I_Realloc unsupported"); }
boolean I_GetMemoryValue(unsigned int offset, void *value, int size) { (void)offset; (void)value; (void)size; return false; }

/* ---- misc system hooks ---- */
void I_AtExit(atexit_func_t func, boolean run_on_error) { (void)func; (void)run_on_error; }
void I_Tactile(int on, int off, int total) { (void)on; (void)off; (void)total; }
void I_PrintBanner(const char *msg) { printf("%s\n", msg); }
void I_PrintDivider(void) {}
void I_PrintStartupBanner(const char *gamedescription) { printf("%s\n", gamedescription); }
void I_BindVariables(void) {}
const char *D_SaveGameIWADName(GameMission_t gamemission) { (void)gamemission; return "doom"; }
char *M_GetSaveGameDir(const char *iwadname) { (void)iwadname; return ""; }
void StatCopy(void *stats) { (void)stats; }
