# GBA platform layer

An AI-built Doom port for the Game Boy Advance. Plan: https://claude.ai/artifact/PM7yskUDXp3tNhWEGbMMVA

## Status: M1, shareware Doom boots
- `make doom WHD=path/to/doom1.whd` builds `build/doom.gba`: the full rp2040-doom game code plus the
  shareware WHD (made offline with `whd_gen doom1.wad doom1.whd -no-super-tiny`) embedded in ROM.
  The default WHD path is `../wads/doom1.whd` (WADs and WHDs are git-ignored).
- Title screen, screen wipe, attract demos and the status bar run in mGBA. All three shareware demos end in
  exactly the same state (position, kills, items, secrets, P_Random index) as upstream Chocolate Doom.
- It is slow (about 1-6 fps): the rp2040 renderer Huffman-decodes every texture column every frame, and the
  320x200 to 240x160 scaler runs in Thumb from ROM. M2 replaces both.
- No sound, saves, link cable or command line yet.
- `make` alone still builds the M0 test pattern (`build/aidoom.gba`).

### Layout
- `shim/`: just enough of the Pico SDK API (single core) for the shared code to compile unchanged.
- `platform/`: GBA versions of the `src/pico` platform files (video, input, timer, system, stubs).
- `game.mk`, `game_defs.mk`: which `../src` files and defines make up the game. Changes to shared code are
  guarded with `GBA_DOOM`.
- Memory: `.data`/`.bss` and the zone heap live in EWRAM so 16-bit short pointers (base 0x02000000) reach
  everything; IWRAM holds hot ARM code and the stacks.

### Controls
A fire/use-in-menus, B use, D-pad move/turn, L/R strafe, Start menu, Select automap.

## Headless harness
`tools/harness/mgba_harness.c` links against libmgba (built from mGBA 0.10.5 source with
`-DBUILD_QT=OFF -DBUILD_SDL=OFF -DBUILD_PERF=ON`) and runs a ROM headless:

    gcc -O2 -DM_CORE_GBA tools/harness/mgba_harness.c -I$MGBA/include -I$MGBA/build/include -L$MGBA/build -lmgba -o mgba_harness
    ./mgba_harness build/doom.gba 2000 out -q -s 600     # screenshots out_600.ppm and out_last.ppm
    ./mgba_harness build/doom.gba 6000 out -q -p prof.bin && tools/harness/profile.py prof.bin build/doom.elf

The game's `printf` goes to mGBA's debug log and is printed by the harness, including an `FPS` line every
64 frames and a `DEMOEND` line (player state at the end of each demo) for sync checks. `-k` holds keys,
and the run stops shortly after an `I_Error`, `panic` or failed assert, which also prints a stack scan to
feed to `arm-none-eabi-addr2line`.
