#!/bin/sh
# Compiles the game from the unpacked installer files.
#   build_game.sh WORK_DIR
# Makes WORK_DIR/alisa3. WORK_DIR holds game/ (the source, with game/src/rom.bin already put in
# place), zig/ and sdl/. Prints "PROGRESS n" (0-100) as it goes.
set -eu
# Only relative paths from here on: the linker trips over a % in a folder name.
cd "$1"
mkdir -p obj cache
ZIG_GLOBAL_CACHE_DIR=$PWD/cache
ZIG_LOCAL_CACHE_DIR=$PWD/cache
export ZIG_GLOBAL_CACHE_DIR ZIG_LOCAL_CACHE_DIR

# glibc 2.34 (2021): what the bundled SDL needs. Works on Ubuntu 22.04, Debian 12,
# Fedora 35, SteamOS 3 and anything newer.
target="-target x86_64-linux-gnu.2.34"

echo "PROGRESS 2"
echo 'int main(void) { return 0; }' > obj/warm.c
zig/zig cc $target -O2 -s obj/warm.c -lm -lpthread -o obj/warm.out
echo "PROGRESS 40"

cat > obj/one.sh <<'X'
#!/bin/sh
# compiles one source file: one.sh "flags" file.c
name=$(echo "${2%.c}" | tr / _)
exec zig/zig cc $1 -c "$2" -o "obj/$name.o"
X
flags="$target -std=c11 -O2 -DNDEBUG -fno-sanitize=undefined -include game/alisa3_config.h
 -Igame/runtime -Igame/src -Igame/src/game -Igame/src/data -Isdl/include"
jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)
find game/src game/runtime -name '*.c' ! -name rom_image.c -print0 |
    xargs -0 -n 1 -P "$jobs" sh obj/one.sh "$flags"
echo "PROGRESS 85"
zig/zig cc $target -std=c23 -O2 -include game/alisa3_config.h -c game/src/rom_image.c -o obj/rom_image.o
zig/zig cc $target -O2 -s obj/*.o sdl/libSDL3.so.0 -lm -lpthread '-Wl,-rpath,$ORIGIN' -o alisa3
echo "PROGRESS 100"
