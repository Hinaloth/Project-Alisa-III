#!/bin/bash
# Builds SDL 3 inside an Ubuntu 22.04 container, for make_installers.sh.
# /w holds sdl-src.tar.gz and gets libSDL3-VERSION.so.0.   build_sdl.sh VERSION
set -e
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential cmake ninja-build pkg-config \
    libasound2-dev libpulse-dev libpipewire-0.3-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev libdecor-0-dev \
    libegl1-mesa-dev libgl1-mesa-dev libgles2-mesa-dev libdrm-dev libgbm-dev libdbus-1-dev libudev-dev \
    libibus-1.0-dev > /dev/null
mkdir /src
tar -xzf /w/sdl-src.tar.gz -C /src
cmake -S "/src/SDL3-$1" -B /b -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=ON -DSDL_STATIC=OFF \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_DEPS_SHARED=ON > /dev/null
ninja -C /b > /dev/null
strip --strip-unneeded -o "/w/libSDL3-$1.so.0" /b/libSDL3.so.0
