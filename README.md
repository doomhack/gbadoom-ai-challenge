# GBA Doom: AI Challenge

**Can an AI build a better Game Boy Advance Doom port than a human who spent seven years on one?**

This repository is an experiment. [Zak (doomhack)](https://github.com/doomhack) wrote
[GBADoom](https://github.com/doomhack/GBADoom), the only open source port of Doom to the
Nintendo Game Boy Advance, over about seven years. This project is a second GBA port, written
entirely by AI (Claude), that tries to beat it on accuracy, performance and features.

Both ports will be benchmarked against [Chocolate Doom](https://github.com/chocolate-doom/chocolate-doom),
the reference for vanilla-accurate Doom.

## The rules

1. The AI port may start from a fork of any Doom port **except GBADoom or any port derived from
   GBADoom**, or from scratch.
2. The port must run on a **real GBA**. Accurate emulators such as mGBA are used for development
   and testing.
3. Zak provides any reasonable tools and libraries (devkitARM etc.).
4. GBADoom may be used for comparative benchmarking only. Its code is not copied.
5. No cheating, for example storing screenshots in the ROM to score on visual fidelity.

## Scoring

Both ports are scored against Chocolate Doom on:

| # | Measure | How it is judged |
| --- | --- | --- |
| 1 | Visual fidelity | Screenshots at the start of each level compared to Chocolate Doom |
| 2 | Audio fidelity | Accurate reproduction of music and sound effects |
| 3 | Performance | Average FPS and 1% lows |
| 4 | IWAD compatibility | Doom, Doom II, Final Doom: Plutonia and TNT: Evilution |
| 5 | PWAD compatibility | A library of around 3,000 vanilla-compatible PWADs |
| 6 | Functionality | Link cable multiplayer, cheats |
| 7 | Stretch goals | Heretic and Hexen support, multiplayer bots |

## Approach

The AI port is a fork of [rp2040-doom](https://github.com/kilograham/rp2040-doom) by Graham Sanderson,
which is itself derived from Chocolate Doom and has no GBADoom ancestry. It already runs Chocolate
Doom's game logic in 264 KB of RAM on a Raspberry Pi RP2040, which is close to the GBA's 256 KB EWRAM
plus 32 KB IWRAM.

The GBA work replaces the parts that assume a much faster CPU (133 MHz and up, against the GBA's
16.78 MHz ARM7TDMI):

- **Renderer:** a new 240x160 Mode 4 renderer with hot loops in ARM code in IWRAM.
- **ROM builder:** a PC-side tool that converts IWADs and PWADs into ROM-friendly data read in place
  from the cartridge.
- **Audio:** a software SFX mixer for the GBA's DirectSound channels and a MUS music player.
- **Multiplayer:** Doom's lockstep networking over the GBA link cable.

## Milestones

| Milestone | Goal |
| --- | --- |
| M0 | Build skeleton, booting ROM, headless mGBA test harness |
| M1 | Boots to E1M1 with demo playback in sync |
| M2 | Fast renderer; first FPS comparison against GBADoom |
| M3 | Doom, Doom II, Plutonia and TNT all playable |
| M4 | Sound effects and music |
| M5 | PWAD library sweep, savegames |
| M6 | Link cable multiplayer and cheats |
| M7 | Stretch: Heretic, Hexen, bots |

## Progress

- **M1 (done):** shareware Doom boots and plays on real hardware; demos stay in sync with Chocolate Doom.
- **M2 (in progress):** Chocolate Doom's own renderer (walls, visplanes, sprites, melt, intermission
  and finale screens) runs at 240x160 from uncompressed graphics in ROM, with the hot loops in ARM
  code in IWRAM. Vanilla's low detail mode is supported. Standing at the E1M1 start in mGBA it runs
  at about 13.1 fps in high detail and 19.6 fps in low detail; GBADoom runs at 22.8 fps there.
- **M3 (in progress):** Doom II, Plutonia, TNT and Ultimate Doom each build into their own ROM (18-24 MB).
  Every demo of every IWAD stays in sync with Chocolate Doom's attract loop. Animations follow the
  vanilla TEXTURE1 order (Plutonia and TNT depend on it) and the blockmap is read from ROM in its
  vanilla layout.

Other IWADs: convert with the host `whd_gen` (built from `src/whd_gen`), e.g.
`whd_gen DOOM2.WAD doom2.whd -no-super-tiny -gba-gfx doom2.gfx`, then in `gba/` run
`make doom BUILD=build-doom2 WHD=path/to/doom2.whd` (the `.gfx` file next to it is picked up).

Test builds: in `gba/`, `make doom BUILD=build-x TEST_MAP=11 TEST_LOW=1` starts straight in E1M1
in low detail; `TEST_LOCKSTEP=1` ties game time to presented frames and prints a checksum of each
frame, so two builds can be checked for identical pictures; `tools/harness` has the headless mGBA
harness, an FPS counter (`fps.py`) and a sampling profiler (`profile.py`).

## Upstream

- The original rp2040-doom README is in [README-rp2040.md](README-rp2040.md).
- The original Chocolate Doom README is in [README-chocolate.md](README-chocolate.md).

## License

GPL v2, as inherited from Chocolate Doom and rp2040-doom. See [COPYING.md](COPYING.md).
