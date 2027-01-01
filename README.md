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

Current version: **1.1.0** (1.0.0, which plays from start to credits, and the Randomizer).

## Installing

The installers compile the game on your computer from your own ROM, without
any tools to install first: `alisa3-1.1.0-windows-setup.exe` (Windows 10 or
newer, 64-bit), or on Linux (x86-64, glibc 2.34 or newer)
`sh alisa3-1.1.0-linux-installer.run`. To rebuild the installers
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

Saved games are kept in the folder `save` next to the program (gitignored). Runs
scripted with `--press` / `--hold` start with no saves and never write it,
unless `--save PATH` names a save file to use instead.

Controls: arrow keys = D-pad, A/S/D (or Z/X/C) = A/B/C, Enter = Start,
F1 or Esc = options menu (Esc can't be rebound; quit from the menu
or by closing the window). A connected gamepad also works.

The ROM is searched for in `./rom/` under the current folder, then next to
the executable and up to three folders above it, so running from `build/`
works too. No absolute paths, user-profile or AppData folders are used.

Saved games go in the folder `save` next to the program, each in a file of its
own named as the game's file list shows it: `File 1 - Rhys - Lv 5 - Landen.srm`.
The name follows the game as you save. Only the start, up to the number, says
which file it is, so a save can be copied, moved to another number or given to
someone by its file alone. With two for the same number, the newest counts.

Each is also an emulator's save file (`.srm`) with the game as its file 1, so
they can go to an emulator; coming from one, its file 1 is read. The first time,
while there is no `save` folder, all the games in the files earlier versions
kept next to the ROM (`<rom name>.srm`) are copied in, and those files are left
as they are. With the Seven save files option (QoL), the port has seven files
where the game has two.

With the Auto-save option (QoL, off at first), entering another map saves the
game in a file of its own, `Auto-save - ...` or `Randomizer auto-save - ...`.
The file screen lists it last, as `Auto:`. Each mode has one, the next auto-save
replaces it, and the numbered files are never touched. An event that begins on
the way in is waited out first.

## The Randomizer

This is a fork of the port with a second mode. On the title screen, press
Start and choose Randomizer, below Start / Continue. Its saved games are
separate from the normal game's: in the same folder, they are named
`Randomizer 1 - Rhys - Lv 5 - Landen.srm`.

A new game takes the seed shown on that page: type digits to change it, or
confirm it for another random one. The same seed with the same options always
gives the same game. While playing, F1 > Options shows the seed. Two options
below the seed apply to new games, and are kept in each saved game:

- **Shuffled Shops.** Every weapon and armour for sale is a find. Off, shops
  sell what they always did.
- **Shuffled Party Members.** The heroes and companions are finds. Off, a hero
  joins when their generation is first visited, and companions when the story
  has them join.

The seven generations are played side by side. Rhys's is open from the start.
The keys to the other six are finds like any other. F1 > Options > Generations
lists them and travels between those you have the key to, while the party is on
foot with nothing going on. In Rhys's generation that is after the escape from
Landen's dungeon.

- Each generation keeps its own story and place.
- There is one party for all of them, with its bags and gear. Rhys is in it
  from the start. Chests, Meseta, the bank and the finale are shared too.
- Everyone joins with nothing: no gear and an empty bag.
- A wedding gives a gift and doesn't end the generation. The boss before it
  doesn't come back.
- 79 ordinary treasure chests are shuffled.
- So are eight key items: the Sapphire, Twins Ruby, Dragon Tear, Mystery Star,
  Laya's Pendant and Wren's Aqua, Sub and Aero Parts. They can be in any
  chest, come with a wedding, or be brought by Thea or Ryan, and by Laya. The
  caves, palaces and Wren look for the item itself. It is never in a bag or the
  bank: the tracker lists those found, and every generation shares them.
- Every seed can be finished: no key item or generation key is where only itself
  could lead.
- The five legendary weapons are shuffled too: Orakio's Sword, Miun's Claw, the
  Siren Shot, Laya's Bow and Lune's Slicer can be in any chest outside LaShute,
  where the sword was in the Sunken Palace, or in a shop.
- So are the Nei word, Megido and Grantz, which can also come with a wedding or
  a companion. Once all five weapons are found, the elders of Sage
  Isle give a third-generation hero whatever they hold instead of the word.
- Skyhaven turns the five weapons into Nei's weapons once they and the word are
  found. Dark Force's chest stays sealed until Megido and Grantz are.
- Six bosses give something when beaten: Lyle, the King of Cille, Sari, Siren,
  Lune and Rulakir.
- Each of the 144 things the weapon and armour shops sell is replaced by a find,
  sold once: the shelf then stays empty. A find costs twice what
  it sells for; one that can't be sold costs 50 Meseta in the shops that can be
  got to at once, and twice as much for each step of finds needed to get there.
- The seven heroes and ten companions are shuffled. They can be anywhere but in
  a shop, and one of them is always within Rhys's first reach. Each of the 16
  meetings where the story has someone join gives something instead, once, and
  the story goes on as if they had joined. Whoever is found joins the party, or
  waits on the bench when it is full. Wren's parts need Wren found.

Four more options on the Randomizer page, all off at first:

- **Random Starter Character.** The seed chooses who begins the game, out of all
  seventeen, and Rhys is a find like the others. Needs Shuffled Party Members.
- **Guaranteed Early Weapon.** One of the three chests in the first cell, in
  Landen's dungeon, has a weapon that whoever begins the game can use.
- **XP Bundles.** Ten of the chests and bosses give experience on top of their
  find: as much for each of the party still standing, and for the bench what
  Bench XP says (none, half or all). The further into the seed, the bigger the
  bundle. The finds themselves are the same with and without.
- **Spoiler Log.** Starting a game writes `Randomizer spoiler - seed N.txt` in the
  folder `save`: what opens the way, in the order it can be found, then what
  every place holds.

F1 > Options > Bank and bench:

- **Bench.** Anyone found can take any place in the party, the first included. The
  face of whoever is under the cursor is shown beside the list.
  Those on the bench keep their level, bag and gear. With Bench XP (Quality of
  Life > Battles) they gain as much experience as each of the party, or half.
  In shops, Left and Right in the list of people show those on the bench, to buy
  for them or sell what they carry.
- **Bank.** What is found with every bag full goes there. Items can be put in
  and taken out anywhere but in dungeons.

F1 > Options > Tracker shows the generations, keys, Wren's parts, weapons and people found, and each area with
the checks open now and those left. An area's page lists its checks and what
the ones done held; a shop's find is named once seen for sale, and greyed out
once bought. Confirm on a find seen for sale to junk it: it then counts as done in
the tracker, but stays on sale. Confirm again to take that back. Places that can't be reached yet are greyed out. "Open" means a
check can be reached with the generations and key items you have; the line at the bottom says with whom, or what is missing.

In the mode, things are named in the colour of their worth wherever they are
listed or found: gold for what the game can't be finished without, and everyone
who can join; blue for the two best of each kind of gear someone can wear, and
the Monitor; white for the rest.

Games started with earlier builds, in `<rom name> - Randomizer Generations.srm`, `<rom name> - Randomizer People.srm`,
`- Randomizer Checks.srm`, `- Randomizer Words.srm`, `- Randomizer Weapons.srm`, `- Randomizer Party.srm`, `- Randomizer Keys.srm`,
`- Randomizer Eras.srm` or `- Randomizer.srm`, are carried over the first time
(from the newest of them) and keep the rules they were started with. The old files are left as they are.

`src/game/rando.c` does all this and `src/game/rando_logic.h` says which
chests each generation can reach. `src/game/roster.c` is the bench and the bank. The
normal game is not changed.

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
- [x] Milestone 5: played all the way through, from the start to the credits, by a human player in a natural playthrough.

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
