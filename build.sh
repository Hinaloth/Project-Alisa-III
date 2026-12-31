#!/bin/sh
# Builds Project Alisa III on Linux (or macOS) into ./build.
# Needs CMake 3.20+, a C compiler and git; SDL 3 is used if installed,
# otherwise downloaded and built with the game. See README.md.
set -e
cd "$(dirname "$0")"
if command -v ninja >/dev/null 2>&1; then
    set -- -G Ninja "$@"
fi
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build build --parallel
echo
echo "Done: build/alisa3 (put your ROM in ./rom/ first)"
