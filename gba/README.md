# GBA platform layer

An AI-built Doom port for the Game Boy Advance. Plan: https://claude.ai/artifact/PM7yskUDXp3tNhWEGbMMVA

## Status: M0 skeleton
- `make` builds `build/aidoom.gba`. With `DEVKITPRO`/`DEVKITARM` set it uses devkitARM and devkitPro's `gbafix` (needed for real hardware); otherwise plain arm-none-eabi-gcc.
- The ROM shows a page-flipped Mode 4 test pattern drawn by an ARM routine in IWRAM.
- Without devkitPro, `tools/gbafix.py` fixes only the header checksum, so the ROM runs in mGBA but not on hardware.
- In a cloud container, devkitPro can be taken from the official `devkitpro/devkitarm` Docker image (`docker cp` `/opt/devkitpro` out of it).

## Headless harness
`tools/harness/mgba_harness.c` links against libmgba (built from mGBA 0.10.5 source with
`-DBUILD_QT=OFF -DBUILD_SDL=OFF -DBUILD_PERF=ON`) and dumps a frame after N frames:

    gcc -O2 tools/harness/mgba_harness.c -I$MGBA/include -I$MGBA/build/include -L$MGBA/build -lmgba -o mgba_harness
    ./mgba_harness build/aidoom.gba 30 frame.ppm
