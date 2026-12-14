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

## Audio (M4): GUS music and sound effects
Audio is scored against Chocolate Doom with GUS music, so the GBA plays the same thing Chocolate's GUS mode
does: the MUS lumps converted as mus2mid.c does, played by a fixed-point port of SDL_mixer's Timidity
(`platform/gba_synth.c`) with the GUS patches in `../music/dgguspat`, mapped by the WAD's DMXGUS lump as
Chocolate's gusconf.c does. Sound effects use Chocolate's SDL mixing (8 channels, same pan/volume law, no
pitch shift). Output is 8-bit stereo DirectSound at 13379 Hz, mixed in the VBlank interrupt
(`platform/gba_sound.c`, ARM mixer in `platform/gba_mix.S`); it costs about 11% of the CPU (demo1 busy
stretch 10.2 -> 8.9 fps).

Each ROM needs a `.snd` blob next to its WHD (`SND ?= $(WHD:.whd=.snd)`), made offline:

    g++ -O2 tools/mkaudio/mkaudio.cpp -o mkaudio
    ./mkaudio ../wads/doom1.snd ../music/dgguspat ../wads/doom1.wad      # [pwad.wad ...] [-spf N] [-all]
    make doom WHD=../wads/doom1.whd

Checking against the reference: `tools/synthtest` renders a song from a blob on the host (same synth code),
and `mgba_harness -a out.raw` records the ROM's audio (16-bit stereo, 44100 Hz). The music matches a
Timidity render to within a few percent in level and spectrum; the remaining differences are the 6-bit
per-voice volume steps and the lower output rate.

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
