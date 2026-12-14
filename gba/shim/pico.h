/*
 * Minimal stand-in for the Raspberry Pi Pico SDK so rp2040-doom's game code
 * builds for the GBA. Only what the shared game code uses is provided; the
 * RP2040-specific platform code (src/pico) is replaced by gba/platform.
 */
#ifndef GBA_PICO_SHIM_H
#define GBA_PICO_SHIM_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <assert.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int uint;

#define count_of(a) (sizeof(a) / sizeof((a)[0]))
#ifndef __aligned
#define __aligned(x) __attribute__((aligned(x)))
#endif
#ifndef __packed
#define __packed __attribute__((packed))
#endif
#define __noinline __attribute__((noinline))
#define __force_inline inline __attribute__((always_inline))
#define __not_in_flash(group)
#define __not_in_flash_func(f) f
#define __no_inline_not_in_flash_func(f) __noinline f
#define __time_critical_func(f) f
#define __scratch_x(group)
#define __scratch_y(group)
#define __in_flash(group)
#define __compiler_memory_barrier() __asm volatile ("" : : : "memory")
#define tight_loop_contents() do {} while (0)
#define hard_assert(x) assert(x)
#define invalid_params_if(x, test) ((void)0)
#define valid_params_if(x, test) ((void)0)
#define __mul_instruction(a, b) ((a) * (b))
#define __fast_mul(a, b) ((a) * (b))

/* binary_info: build metadata for picotool; meaningless here. */
#define bi_decl(x)
#define bi_decl_if_func_used(x)
#define bi_program_feature(x)

#define __breakpoint() panic("breakpoint")

/* The WHD game data appended to the ROM (see gba/platform/gba_whd.s). */
extern const uint8_t gba_whd_data[];

void panic(const char *fmt, ...) __attribute__((noreturn));
void panic_unsupported(void) __attribute__((noreturn));

/* Microsecond clock driven by GBA timers (gba/platform/gba_timer.c). */
uint32_t time_us_32(void);
uint64_t time_us_64(void);
typedef uint64_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) { return time_us_64(); }
static inline absolute_time_t make_timeout_time_ms(uint32_t ms) { return time_us_64() + (uint64_t)ms * 1000u; }
static inline uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)(t / 1000u); }
void sleep_ms(uint32_t ms);

/* Debug GPIO pins: no-ops. */
#define gpio_put(pin, v) ((void)0)
#define gpio_init(pin) ((void)0)
#define gpio_set_dir(pin, out) ((void)0)
#define gpio_set_mask(m) ((void)0)
#define gpio_clr_mask(m) ((void)0)
#define gpio_set_function(pin, f) ((void)0)
#define gpio_pull_up(pin) ((void)0)
#define gpio_set_drive_strength(pin, s) ((void)0)
#define DEBUG_PINS_ENABLED(p) 0
#define CU_REGISTER_DEBUG_PINS(...)
#define CU_SELECT_DEBUG_PINS(x)
#define DEBUG_PINS_SET(p, v) ((void)0)
#define DEBUG_PINS_CLR(p, v) ((void)0)
#define DEBUG_PINS_XOR(p, v) ((void)0)

/* Single-core cooperative semaphores. The GBA build runs render and display
   sequentially, so a blocking acquire on an empty semaphore is a logic error. */
typedef struct { int16_t permits; int16_t max_permits; } semaphore_t;
static inline void sem_init(semaphore_t *s, int16_t initial, int16_t max) { s->permits = initial; s->max_permits = max; }
static inline bool sem_available(semaphore_t *s) { return s->permits > 0; }
static inline bool sem_release(semaphore_t *s) { if (s->permits < s->max_permits) { s->permits++; return true; } return false; }
static inline bool sem_try_acquire(semaphore_t *s) { if (s->permits > 0) { s->permits--; return true; } return false; }
static inline void sem_acquire_blocking(semaphore_t *s) { if (!sem_try_acquire(s)) panic("sem deadlock"); }
static inline bool sem_acquire_timeout_ms(semaphore_t *s, uint32_t ms) { (void)ms; return sem_try_acquire(s); }

typedef struct { int owner; } mutex_t;
#define mutex_init(m) ((void)0)
#define mutex_enter_blocking(m) ((void)0)
#define mutex_exit(m) ((void)0)

static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t s) { (void)s; }

#ifdef __cplusplus
}
#endif
#endif

/* Multicore and spinlocks: the GBA has one core. */
#ifndef GBA_PICO_SHIM_MC
#define GBA_PICO_SHIM_MC
static inline unsigned get_core_num(void) { return 0; }
typedef int spin_lock_t;
#define spin_lock_instance(n) ((spin_lock_t *)0)
static inline uint32_t spin_lock_blocking(spin_lock_t *l) { (void)l; return 0; }
static inline void spin_unlock(spin_lock_t *l, uint32_t s) { (void)l; (void)s; }
/* Hardware divider: plain C division for now (ARM7 has no divide instruction). */
static inline uint32_t hw_divider_u32_quotient_inlined(uint32_t a, uint32_t b) { return a / b; }
static inline int32_t hw_divider_s32_quotient_inlined(int32_t a, int32_t b) { return a / b; }
#endif
