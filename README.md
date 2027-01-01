# Project Alisa III

Project Alisa III is a from-scratch C port of *Phantasy Star III: Generations
of Doom* (Sega Mega Drive / Genesis, 1991). The game logic is rewritten as readable, structured C
using a community disassembly as the reference, on top of a small Mega Drive
hardware layer. It is not an emulator and not a mechanical recompilation.

## You must supply your own ROM

**This repository contains no game code, graphics, music, text or any other
copyrighted material from Phantasy Star III, and neither do the installers or
a program built from it as described below.** Every original asset is read at
runtime from a ROM image that you provide. (The one exception is made on your
own computer: the installers put your ROM inside your copy of the program, so
never share an installed copy.) You must own a legal copy of the game and make your own ROM image
from it. Do not ask for ROMs, and do not share them or any data extracted from
them.

Put the ROM in the `rom/` folder. Any file ending in `.bin`, `.md`, `.gen` or
`.smd` is detected automatically (interleaved `.smd` files are handled). The
port targets the **USA/Europe release** (`GM 1303-01`, CRC32 `C6B42B0F`);
other releases are refused because their code and data layout differ.

Current version: **1.0.0** (the first complete release: the whole game plays from start to credits).

## Installing

The installers compile the game on your computer from your own ROM, without
any tools to install first: `alisa3-1.0.0-windows-setup.exe` (Windows 10 or
newer, 64-bit), or on Linux (x86-64, glibc 2.34 or newer)
`sh alisa3-1.0.0-linux-installer.run`. To rebuild the installers
yourself, see `installer/README.md`.

## Building

Requirements: CMake 3.20+, Ninja (or another generator), a C11 compiler and
SDL 3.

**Windows (MSYS2 clang64 shell)**

    pacman -S mingw-w64-clang-x86_64-{clang,cmake,ninja,SDL3}
    cmake -S . -B build -G Ninja
    cmake --build build

**Linux**

    ./build.sh

That makes `build/alisa3`. If SDL 3 is installed (for example `libsdl3-dev`
on Debian/Ubuntu, `SDL3-devel` on Fedora, `sdl3` on Arch), it is used.
Otherwise the build downloads SDL 3 (release 3.4.20) and builds it along
with the game, putting `libSDL3.so.0` next to `alisa3`; that takes git and
SDL's own build packages, such as on Debian/Ubuntu:

    sudo apt install build-essential cmake ninja-build git pkg-config \
        libasound2-dev libpulse-dev libpipewire-0.3-dev \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev \
        libxi-dev libxss-dev libxtst-dev libxkbcommon-dev \
        libwayland-dev libdecor-0-dev libegl1-mesa-dev libgl1-mesa-dev \
        libdrm-dev libgbm-dev libdbus-1-dev libudev-dev

(`-DALISA3_FETCH_SDL=OFF` refuses the download; `FORCE` always uses it.)

**macOS**: install SDL 3 (`brew install sdl3`), then `./build.sh`.

## Running

    build/alisa3              # finds ./rom/ automatically
    build/alisa3 --info       # print which ROM was found and exit
    build/alisa3 --rom PATH   # use a specific file
    build/alisa3 --frames N   # quit after N frames (smoke test)
    build/alisa3 --scale N    # window size multiplier (default 3)
    build/alisa3 --fast --frames 600 --shot 120 logo.bmp   # test run, saves frame 120
    build/alisa3 --fast --frames 700 --press 450           # also holds Start at frame 450
    build/alisa3 --fast --press 450 --press 1150 DD --press 1190 A   # buttons: UDLRABCS
    build/alisa3 --fast --press 450 --press 1240 A --hold 5900 6060 U  # hold Up for 160 frames
    build/alisa3 --fast --keyhold 5900 6060 "Left Shift"  # hold a PC key (here the Fast button)
    build/alisa3 --mute       # no sound (--fast runs are always silent)
    build/alisa3 --fast --title-box --press 450 ...   # keep the title box (--press runs skip it)
    build/alisa3 --fast --frames 1200 --wav out.wav   # record the sound to a file

Saved games are kept next to the ROM in a `.srm` file (gitignored). Runs
scripted with `--press` / `--hold` start with no saves and never write it,
unless `--save PATH` names a save file to use instead.

Controls: arrow keys = D-pad, A/S/D (or Z/X/C) = A/B/C, Enter = Start,
Esc = quit. A connected gamepad also works.

The ROM is searched for in `./rom/` under the current folder, then next to
the executable and up to three folders above it, so running from `build/`
works too. No absolute paths, user-profile or AppData folders are used.

Saved games go next to the ROM, as `<rom name>.srm` (the usual emulator
format). With the Seven save files option (QoL), the port has seven files where
the game has two: files 1 and 2
are where the game keeps them, so those move between the port and an
emulator; files 3 to 7 follow them in the same `.srm`, which only the port
reads. They are ignored by git.

F1 > PC Settings > Display > Battle parallax makes the ground of the battle
backgrounds scroll too, as in the Japanese release. It is off by default and
needs no patch file.

## Layout

    src/main.c  host: window, frame loop, ROM detection
    src/game/   the game, ported to C routine by routine from the disasm
    src/data/   ROM addresses the game needs (numbers only, no game data)
    runtime/    Mega Drive hardware layer: ROM loading, 68000 bus and work
                RAM, save RAM, VDP, pads, coroutine. Knows nothing about the game.
    installer/  the Windows and Linux installers and the script that makes them
    rom/        your ROM (git-ignored)
    disasm/     reference disassembly, cloned locally (git-ignored, see below)

## Reference disassembly

Development follows [brecert/ps3disasm](https://github.com/brecert/ps3disasm)
(by lory90 and contributors). Clone it into `disasm/` if you want to work on
the port. It is not part of this repository and is not needed to build or play.

## How the port is organised

- **Work RAM is kept byte-for-byte.** `g_work_ram` holds the original 64 KiB
  layout, so every `$FFFFxxxx` address in the disassembly means the same thing
  in C (`src/game/ram_map.h` names them). Saves, tables and odd direct
  accesses keep working while the code is rewritten.
- **Code pointers stay ROM addresses.** Objects and story events store the
  address of the code to run next, and so do many ROM tables. The port keeps
  those values and `src/game/routines.c` maps each address to its C function.
  Anything not ported yet is reported once on the console and skipped.
- **The game runs as a coroutine.** Original routines often wait for VBlank
  in the middle (fades, animations). `WaitVBlankAndGamePause()` simply hands
  one frame back to the host, so the C code reads like the original routine
  instead of being split into state machines.
- **Sound is the game's own driver.** The original plays music on the
  console's Z80 with a sound program stored in the cartridge. The port
  emulates the Z80, the YM2612 FM chip and the PSG (`runtime/`), copies that
  program out of your ROM at start-up, and the game code only drops music
  and effect numbers into its mailbox, as the original does.
- **Assets are read from your ROM.** `src/data/rom_symbols.h` lists where
  disassembly labels sit in the USA/Europe ROM. It holds
  addresses only, and building never needs the disassembly.

## Status

- [x] Milestone 1: project layout, CMake build, automatic ROM detection and
      validation, blank 320x224 frame in a window
- [x] Milestone 2: work RAM, VDP (planes, window, sprites, scroll, DMA),
      pads, VBlank, main loop, object runners, palettes and fades,
      Nemesis decompression; the SEGA logo screen runs from your ROM
- [x] Milestone 3: title screen reachable: scene loader (art, palettes,
      chunks, layouts, plane maps), logo scroll, "Generations of Doom"
      reveal, texts, palette cycling and the credits that follow; Start
      leaves for the game select screen
- [x] Milestone 4: the whole game is ported: game select and save RAM,
      the openings, the field, menus, shops, treasure chests, battles,
      sound, all three generations and their weddings, Wren's forms,
      shuttles, the space scenes, the Dark Force, the four endings and the
      staff roll, and the intro after the title screen.
- [x] Milestone 5: played all the way through, from the start to the
      credits, by a human player in a natural playthrough.

## Credits

- **Hinaloth**: Project Alisa III, the port
- **lory90 and contributors**: the
  [ps3disasm](https://github.com/brecert/ps3disasm) disassembly the port was
  written from (not included here)

## Copyright

- **Phantasy Star III: Generations of Doom** is © 1990, 1991 SEGA. The game,
  its story, characters, art, music and text belong to SEGA, and *Phantasy
  Star*, *Mega Drive* and *Genesis* are SEGA's trademarks. Project Alisa III is
  an unofficial fan project, not made, approved or supported by SEGA.

No copyright is claimed in the port itself. The licence in `LICENSE`
(GNU General Public License v3.0) does not cover anything that belongs to SEGA.

The installers also carry these, each under its own licence, copied into the
`licences` folder of an installed game:

- **SDL 3**: © 1997-2026 Sam Lantinga (zlib licence)
- **Zig**, the compiler: © Zig contributors (MIT licence)
- **MinGW-w64**, Windows only: © 2009-2013 the mingw-w64 project (Zope Public
  License 2.1 and others)
