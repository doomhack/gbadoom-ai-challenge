/* GBA hardware registers used by the platform layer. */
#ifndef GBA_HW_H
#define GBA_HW_H
#include <stdint.h>
#define REG16(a) (*(volatile uint16_t *)(a))
#define REG32(a) (*(volatile uint32_t *)(a))
#define REG_DISPCNT   REG16(0x04000000)
#define REG_DISPSTAT  REG16(0x04000004)
#define REG_VCOUNT    REG16(0x04000006)
#define REG_TM0CNT_L  REG16(0x04000100)
#define REG_TM0CNT_H  REG16(0x04000102)
#define REG_TM1CNT_L  REG16(0x04000104)
#define REG_TM1CNT_H  REG16(0x04000106)
#define REG_TM2CNT_L  REG16(0x04000108)
#define REG_TM2CNT_H  REG16(0x0400010A)
#define REG_TM3CNT_L  REG16(0x0400010C)
#define REG_TM3CNT_H  REG16(0x0400010E)
#define REG_KEYINPUT  REG16(0x04000130)
#define REG_IE        REG16(0x04000200)
#define REG_IF        REG16(0x04000202)
#define REG_IME       REG16(0x04000208)
#define VRAM          ((volatile uint16_t *)0x06000000)
#define DCNT_MODE3    0x0003
#define DCNT_BG2      0x0400
#define TM_ENABLE     0x0080
#define TM_CASCADE    0x0004
#define TM_FREQ_64    0x0001
#define TM_FREQ_256   0x0002
#define TM_FREQ_1024  0x0003
#define GBA_IWRAM_CODE __attribute__((section(".iwram"), long_call, noinline, target("arm")))
#define GBA_IWRAM_DATA __attribute__((section(".iwram.data")))
#define GBA_IWRAM_BSS  __attribute__((section(".iwram_bss")))  /* zeroed at boot */
#endif
