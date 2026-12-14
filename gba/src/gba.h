#ifndef GBA_H
#define GBA_H
#include <stdint.h>
#define REG_DISPCNT  (*(volatile uint16_t *)0x04000000)
#define REG_VCOUNT   (*(volatile uint16_t *)0x04000006)
#define REG_KEYINPUT (*(volatile uint16_t *)0x04000130)
#define PAL_BG       ((volatile uint16_t *)0x05000000)
#define VRAM_PAGE0   ((volatile uint16_t *)0x06000000)
#define VRAM_PAGE1   ((volatile uint16_t *)0x0600A000)
#define DCNT_MODE4   0x0004
#define DCNT_PAGE    0x0010
#define DCNT_BG2     0x0400
#define IWRAM_CODE   __attribute__((section(".iwram"), long_call, noinline, target("arm")))
#define EWRAM_BSS    __attribute__((section(".sbss")))
#define IWRAM_BSS    __attribute__((section(".iwram_bss")))
#define SCREEN_W 240
#define SCREEN_H 160
#endif
