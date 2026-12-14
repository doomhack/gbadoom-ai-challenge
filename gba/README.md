# GBA platform layer

An AI-built Doom port for the Game Boy Advance. Plan: https://claude.ai/artifact/PM7yskUDXp3tNhWEGbMMVA

## Status: M0 skeleton
- `make` builds `build/aidoom.gba` with arm-none-eabi-gcc (Ubuntu 13.2 or devkitARM).
- The ROM shows a page-flipped Mode 4 test pattern drawn by an ARM routine in IWRAM.
- `tools/gbafix.py` fixes the header checksum only. For real hardware, run devkitPro's `gbafix` to add the logo.

## Headless harness
`tools/harness/mgba_harness.c` links against libmgba (built from mGBA 0.10.5 source with
`-DBUILD_QT=OFF -DBUILD_SDL=OFF -DBUILD_PERF=ON`) and dumps a frame after N frames:

    gcc -O2 tools/harness/mgba_harness.c -I$MGBA/include -I$MGBA/build/include -L$MGBA/build -lmgba -o mgba_harness
    ./mgba_harness build/aidoom.gba 30 frame.ppm
