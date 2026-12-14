# GBA Doom AI Edition: build with arm-none-eabi-gcc (Ubuntu) or devkitARM.
ifdef DEVKITARM
PREFIX  ?= $(DEVKITARM)/bin/arm-none-eabi-
else
PREFIX  ?= arm-none-eabi-
endif
# devkitARM ships full newlib with no nano/nosys specs.
ifdef DEVKITARM
SPECS   :=
else
SPECS   := -specs=nano.specs -specs=nosys.specs
endif
# devkitPro's gbafix writes the boot logo real hardware checks; fall back to checksum-only fixer.
GBAFIX  ?= $(if $(wildcard $(DEVKITPRO)/tools/bin/gbafix),$(DEVKITPRO)/tools/bin/gbafix,python3 tools/gbafix.py)
CC      := $(PREFIX)gcc
CXX     := $(PREFIX)g++
OBJCOPY := $(PREFIX)objcopy
ARCH    := -mcpu=arm7tdmi -mtune=arm7tdmi -mthumb -mthumb-interwork
CFLAGS  := $(ARCH) -O2 -Wall -Wextra -ffreestanding -fno-strict-aliasing -std=gnu11
LDFLAGS := $(ARCH) -nostartfiles -T gba.ld -Wl,--gc-sections $(SPECS)
BUILD   ?= build
SRCS    := $(wildcard src/*.c)
OBJS    := $(BUILD)/crt0.o $(SRCS:src/%.c=$(BUILD)/%.o)

all: $(BUILD)/aidoom.gba

# ---- Doom game ROM: make doom WHD=path/to/file.whd GFX=path/to/file.gfx ----
# (both from: whd_gen file.wad file.whd -no-super-tiny -gba-gfx file.gfx)
WHD     ?= ../wads/doom1.whd
GFX     ?= $(WHD:.whd=.gfx)
# audio: mkaudio file.snd ../music/dgguspat file.wad (see tools/mkaudio)
SND     ?= $(WHD:.whd=.snd)
include game.mk
PLAT_C  := $(wildcard platform/*.c)
PLAT_ASM := $(filter-out platform/gba_whd.S,$(wildcard platform/*.S))
PLAT_OBJS := $(PLAT_C:platform/%.c=$(BUILD)/plat/%.o) $(PLAT_ASM:platform/%.S=$(BUILD)/plat/%.o) $(BUILD)/plat/gba_whd.o
WRAP    := -Wl,--wrap=malloc,--wrap=calloc,--wrap=free,--wrap=realloc
doom: $(BUILD)/doom.gba
# the build flags live in these files: rebuild everything when they change
$(GAME_OBJS) $(PLAT_OBJS): game_defs.mk game.mk
$(BUILD)/plat/%.o: platform/%.c $(wildcard platform/*.h platform/*.inc)
	@mkdir -p $(dir $@)
	$(CC) $(GAME_CFLAGS) -std=gnu11 -c $< -o $@
$(BUILD)/plat/%.o: platform/%.S
	@mkdir -p $(dir $@)
	$(CC) $(ARCH) -c $< -o $@
$(BUILD)/plat/gba_whd.o: platform/gba_whd.S $(WHD) $(GFX) $(SND)
	@mkdir -p $(dir $@)
	$(CC) $(ARCH) -DWHD_FILE='"$(abspath $(WHD))"' -DGFX_FILE='"$(abspath $(GFX))"' -DSND_FILE='"$(abspath $(SND))"' -c $< -o $@
$(BUILD)/doom.elf: $(BUILD)/crt0.o $(GAME_OBJS) $(PLAT_OBJS) gba.ld
	$(CXX) $(LDFLAGS) $(WRAP) -Wl,-Map,$(BUILD)/doom.map $(BUILD)/crt0.o $(GAME_OBJS) $(PLAT_OBJS) -o $@
$(BUILD)/doom.gba: $(BUILD)/doom.elf
	$(OBJCOPY) -O binary $< $@
	$(GBAFIX) $@

$(BUILD)/%.o: src/%.c src/gba.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/crt0.o: src/crt0.s | $(BUILD)
	$(CC) $(ARCH) -marm -c $< -o $@
$(BUILD)/aidoom.elf: $(OBJS) gba.ld
	$(CC) $(LDFLAGS) $(OBJS) -o $@
$(BUILD)/aidoom.gba: $(BUILD)/aidoom.elf
	$(OBJCOPY) -O binary $< $@
	$(GBAFIX) $@
$(BUILD):
	mkdir -p $@
clean:
	rm -rf $(BUILD)
.PHONY: all clean doom

# header dependencies written by -MMD
-include $(GAME_OBJS:.o=.d) $(PLAT_OBJS:.o=.d)
