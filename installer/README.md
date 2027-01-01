# The installers

`make_installers.sh` makes `alisa3-VERSION-windows-setup.exe` and
`alisa3-VERSION-linux-installer.run` in `out/`. The version comes from
`CMakeLists.txt`.

## Rebuilding them

On 64-bit Linux, from the top folder of the repository. It downloads about
225 MB the first time (Zig and SDL 3, fixed versions, checked against the
SHA-256 sums in the script) and keeps them in `out/cache`. No ROM is needed.

**Linux installer:** needs bash, curl, xz, python3, awk and a running Docker,
which builds SDL 3 on Ubuntu 22.04 so that it works on older systems too.

    bash installer/make_installers.sh linux

**Windows installer:** needs the same without Docker, plus Wine and
[Inno Setup](https://jrsoftware.org/isdl.php) 6.5 or newer (tested with 6.7.1
and Wine 9). Inno Setup's installer needs a display, or Xvfb.

    wine innosetup-6.7.1.exe /VERYSILENT /CURRENTUSER '/DIR=C:\Inno'
    ISCC='wine C:\Inno\ISCC.exe' bash installer/make_installers.sh windows

## What they do

Neither holds a game program, a ROM or anything taken from one. They hold the
C source (`src/`, `runtime/`), the Zig C compiler cut down to one target
(`zig_kit.py`) and SDL 3. On the player's computer they:

1. check the player's ROM (USA/Europe release only, `.smd` copies too);
2. compile the source with `alisa3_config.h`, which turns on
   `ALISA3_INSTALLED`, and `src/rom_image.c`, which puts the player's ROM
   inside their program;
3. install the program, SDL 3 and the licences, and add shortcuts.

The compiler and everything temporary is deleted afterwards. An installed
copy keeps the `save` folder and `settings.cfg` next to the program; installing
again over it updates the game and leaves both alone. Uninstalling removes
`settings.cfg` and keeps the saves.

    romcheck.c              checks and de-interleaves the ROM (Linux)
    linux/install.sh        the installer; its files are appended to it
    linux/build_game.sh     compiles the game
    linux/build_sdl.sh      builds the bundled SDL 3 on Ubuntu 22.04
    linux/uninstall.sh      installed with the game
    windows/alisa3.iss      the installer (Inno Setup); checks the ROM itself
    windows/step.cmd        compiles the game
    windows/alisa3.rc       icon and version number
