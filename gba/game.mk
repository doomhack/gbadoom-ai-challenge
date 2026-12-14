# Build the Doom game code (from ../src) for the GBA. Included by Makefile.
SRC := ../src
include game_defs.mk

GAME_C := tiny_huff.c musx_decoder.c image_decoder.c d_event.c d_iwad.c d_loop.c d_mode.c deh_str.c \
	m_bbox.c m_cheat.c m_config.c m_controls.c m_fixed.c memio.c tables.c v_video.c \
	w_main.c w_wad.c w_file.c w_file_memory.c w_merge.c z_zone.c i_sound.c m_argv.c m_misc.c \
	$(addprefix doom/,am_map.c d_items.c d_main.c d_net.c doomdef.c doomstat.c dstrings.c f_finale.c f_wipe.c \
	g_game.c hu_lib.c hu_stuff.c info.c m_menu.c m_random.c p_ceilng.c p_doors.c p_enemy.c p_floor.c p_inter.c \
	p_lights.c p_map.c p_maputl.c p_mobj.c p_plats.c p_pspr.c p_saveg.c p_setup.c p_sight.c p_spec.c p_switch.c \
	p_telept.c p_tick.c p_user.c r_bsp.c r_data_whd.c r_data.c r_draw.c r_main.c r_plane.c r_segs.c r_sky.c \
	r_things.c s_sound.c sounds.c st_lib.c st_stuff.c wi_stuff.c) adpcm-xq/adpcm-lib.c
GAME_CXX :=

GAME_INC := -Ishim -Iplatform -I$(SRC) -I$(SRC)/doom -I$(SRC)/adpcm-xq -I$(SRC)/pico -include pico.h
GAME_OBJS := $(GAME_C:%.c=$(BUILD)/game/%.o) $(GAME_CXX:%.cpp=$(BUILD)/game/%.o)
GAME_CFLAGS := $(ARCH) -O2 -DNDEBUG -MMD -MP -ffunction-sections -fdata-sections -fno-common $(GAME_INC) $(GAME_DEFS) \
	-Wno-unused-function -Wno-unused-but-set-variable -Wno-unused-variable

$(BUILD)/game/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(GAME_CFLAGS) -std=gnu11 -c $< -o $@
$(BUILD)/game/%.o: $(SRC)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(GAME_CFLAGS) -std=gnu++17 -fno-exceptions -fno-rtti -c $< -o $@

# test builds: make BUILD=build-test TEST_MAP=11 TEST_EXIT=70 (see d_main.c / g_game.c)
ifdef TEST_MAP
GAME_CFLAGS += -DGBA_TEST_MAP=$(TEST_MAP)
endif
ifdef TEST_EXIT
GAME_CFLAGS += -DGBA_TEST_EXIT=$(TEST_EXIT)
endif
ifdef TEST_NODRAW
GAME_CFLAGS += -DGBA_TEST_NODRAW=1
endif
ifdef TEST_LOW
GAME_CFLAGS += -DGBA_TEST_LOW=1
endif
ifdef TEST_LOCKSTEP
GAME_CFLAGS += -DGBA_TEST_LOCKSTEP=1
endif
# extra compiler flags for experiments, e.g. EXTRA_CFLAGS=-g for profile.py line attribution
GAME_CFLAGS += $(EXTRA_CFLAGS)
