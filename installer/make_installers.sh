#!/bin/bash
# Makes the Windows and Linux installers from this source tree.
#   installer/make_installers.sh [linux] [windows]     (default: both)
# Run it on Linux. Results go to out/ (ignored by git). Needs curl, xz,
# python3 and awk; for Linux also Docker, used once to build SDL 3 on Ubuntu
# 22.04 so that it runs on older systems too; for Windows also Inno Setup 6.5
# or newer under Wine. ISCC is the command that runs its compiler, such as
#   ISCC='wine C:\Inno\ISCC.exe'
#
# The installers hold no game program, no ROM and nothing taken from one.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$root/out
cache=${CACHE:-$out/cache}
version=$(sed -n 's/^project(alisa3 VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
[ -n "$version" ] || { echo "no version in CMakeLists.txt" >&2; exit 1; }
want=" ${*:-linux windows} "
mkdir -p "$cache" "$out"
stage=$(mktemp -d "$out/stage-XXXXXX")
trap 'case $stage in "$out"/stage-??????) rm -rf "$stage" ;; esac' EXIT

SDL_VERSION=3.4.20
SDL=https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION
# Zig 0.17.1, as published on PyPI
ZIG_LINUX=https://files.pythonhosted.org/packages/59/e3/2a34676370a11c36b7cd04ffb2439c1089c0530cf4b01408c77cf7f8d9c3/ziglang-0.17.1-py3-none-manylinux_2_12_x86_64.manylinux2010_x86_64.musllinux_1_1_x86_64.whl
ZIG_WINDOWS=https://files.pythonhosted.org/packages/c8/6c/2013114fa780f0cf490cdc98bdd5bf7dce706a5dbd86e50ec4132cf7d4b1/ziglang-0.17.1-py3-none-win_amd64.whl

get() {   # url file sha256
    [ -f "$cache/$2" ] || { curl -fsSL -o "$cache/$2.part" "$1"; mv "$cache/$2.part" "$cache/$2"; }
    echo "$3  $cache/$2" | sha256sum -c --quiet
}

fill() { sed "s/@VERSION@/$version/g; s/@VERSION_COMMAS@/${version//./,},0/g" "$1" > "$2"; }

# The files both installers share. $1: folder
common() {
    mkdir -p "$1/game/installer" "$1/sdl" "$1/licences"
    cp -r "$root/src" "$root/runtime" "$1/game/"
    fill "$root/installer/alisa3_config.h" "$1/game/alisa3_config.h"
    fill "$root/installer/READ ME.txt" "$1/game/installer/READ ME.txt"
    # Nothing but source may go in: stop if a ROM, a save or a program did.
    stray=$(find "$1/game" -type f ! -name '*.c' ! -name '*.h' ! -name 'READ ME.txt')
    [ -z "$stray" ] || { echo "unexpected files: $stray" >&2; exit 1; }
}

sdl_for_linux() {
    get $SDL/SDL3-$SDL_VERSION.tar.gz sdl-src.tar.gz f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f
    [ -f "$cache/libSDL3-$SDL_VERSION.so.0" ] && return
    cp "$root/installer/linux/build_sdl.sh" "$cache/"
    docker run --rm --network host -e http_proxy -e https_proxy -v "$cache:/w" ubuntu:22.04 \
        bash /w/build_sdl.sh $SDL_VERSION
}

if [[ $want == *" linux "* ]]; then
    get $ZIG_LINUX zig-linux.whl ea6cc5d87b033cf0aedfbc8f9549a908cae6c50ac31f1698188fa48a74524b54
    sdl_for_linux
    s=$stage/linux
    common "$s"
    mkdir -p "$s/game/installer/linux" "$s/sdl/include"
    cp "$root/installer/romcheck.c" "$root/installer/alisa3.png" "$s/game/installer/"
    cp "$root/installer/linux/build_game.sh" "$root/installer/linux/uninstall.sh" "$s/game/installer/linux/"
    python3 -I "$root/installer/zig_kit.py" "$cache/zig-linux.whl" "$s/zig" linux
    tar -xzf "$cache/sdl-src.tar.gz" -C "$stage" "SDL3-$SDL_VERSION/include/SDL3" "SDL3-$SDL_VERSION/LICENSE.txt"
    cp -r "$stage/SDL3-$SDL_VERSION/include/SDL3" "$s/sdl/include/"
    cp "$cache/libSDL3-$SDL_VERSION.so.0" "$s/sdl/libSDL3.so.0"
    cp "$stage/SDL3-$SDL_VERSION/LICENSE.txt" "$s/licences/SDL3.txt"
    cp "$s/zig/LICENSE" "$s/licences/Zig.txt"
    tar -cf - --owner=0 --group=0 --numeric-owner --sort=name -C "$s" game licences sdl zig |
        xz -T0 -6e > "$stage/payload.tar.xz"
    need_mb=$(( $(du -sm "$s" | cut -f1) + $(du -sm "$stage/payload.tar.xz" | cut -f1) + 150 ))
    fill "$root/installer/linux/install.sh" "$stage/head"
    sed -i "s/@PAYLOAD_SHA256@/$(sha256sum < "$stage/payload.tar.xz" | cut -d' ' -f1)/
            s/@NEED_MB@/$need_mb/; s/@NEED_KB@/$((need_mb * 1024))/
            s/@PAYLOAD_LINE@/$(( $(wc -l < "$root/installer/linux/install.sh") + 1 ))/" "$stage/head"
    cat "$stage/head" "$stage/payload.tar.xz" > "$out/alisa3-$version-linux-installer.run"
    chmod 755 "$out/alisa3-$version-linux-installer.run"
    ls -l "$out/alisa3-$version-linux-installer.run"
fi

if [[ $want == *" windows "* ]]; then
    : "${ISCC:?set ISCC to the command that runs the Inno Setup compiler}"
    get $ZIG_WINDOWS zig-windows.whl 69c3dfc3aff6a297ec4017aa904782c0e450eb988982d7f675d83edce27526fb
    get $SDL/SDL3-devel-$SDL_VERSION-mingw.tar.gz sdl-mingw.tar.gz d2d3bf3fb97a90b22e908a306d7362631ef1bab229d988fe6669595dc29cd9ed
    s=$stage/windows
    common "$s"
    mkdir -p "$s/game/installer/windows" "$s/sdl/include"
    cp "$root/installer/alisa3.ico" "$s/game/installer/"
    # The icon and version number, as a compiled resource: only data, and
    # compiling it on the player's computer would double the time it takes.
    get $ZIG_LINUX zig-linux.whl ea6cc5d87b033cf0aedfbc8f9549a908cae6c50ac31f1698188fa48a74524b54
    [ -x "$stage/linux/zig/zig" ] || python3 -I "$root/installer/zig_kit.py" "$cache/zig-linux.whl" "$stage/linux/zig" linux
    mkdir -p "$stage/rc/windows"
    cp "$root/installer/alisa3.ico" "$stage/rc/"
    fill "$root/installer/windows/alisa3.rc" "$stage/rc/windows/alisa3.rc"
    ( cd "$stage/rc/windows" && export ZIG_GLOBAL_CACHE_DIR=$cache/zig ZIG_LOCAL_CACHE_DIR=$cache/zig &&
      "$stage/linux/zig/zig" rc /fo alisa3.res alisa3.rc )
    cp "$stage/rc/windows/alisa3.res" "$s/game/installer/windows/"
    sed 's/$/\r/' "$root/installer/windows/step.cmd" > "$s/game/installer/windows/step.cmd"
    sed -i 's/$/\r/' "$s/game/installer/READ ME.txt"
    python3 -I "$root/installer/zig_kit.py" "$cache/zig-windows.whl" "$s/zig" windows
    d=SDL3-$SDL_VERSION
    tar -xzf "$cache/sdl-mingw.tar.gz" -C "$stage" $d/LICENSE.txt $d/x86_64-w64-mingw32/{include,bin/SDL3.dll,lib/libSDL3.dll.a}
    cp -r "$stage/$d/x86_64-w64-mingw32/include/SDL3" "$s/sdl/include/"
    cp "$stage/$d/x86_64-w64-mingw32/bin/SDL3.dll" "$stage/$d/x86_64-w64-mingw32/lib/libSDL3.dll.a" "$s/sdl/"
    cp "$stage/$d/LICENSE.txt" "$s/licences/SDL3.txt"
    cp "$s/zig/LICENSE" "$s/licences/Zig.txt"
    cp "$s/zig/lib/libc/mingw/COPYING" "$s/licences/MinGW-w64.txt"

    # Four lists of about the same size, compiled side by side
    ( cd "$s" && find game/src game/runtime -name '*.c' ! -name rom_image.c -printf '%s %p\n' | sort -rn |
      while read -r _ f; do o=${f#game/}; o=${o%.c}; echo "$f ${o//\//_}"; done > "$stage/all.txt"
      awk '{ printf "%s\r\n", $0 > ("job" (NR - 1) % 4 + 1 ".txt"); printf "obj/%s.o\r\n", $2 > "objects.txt" }' "$stage/all.txt" )
    cp "$root/installer/windows/alisa3.iss" "$stage/alisa3.iss"
    ( cd "$stage" && $ISCC /Q "/DVersion=$version" "/DStage=windows" /Ooutput alisa3.iss )
    cp "$stage/output/alisa3-$version-windows-setup.exe" "$out/"
    ls -l "$out/alisa3-$version-windows-setup.exe"
fi
