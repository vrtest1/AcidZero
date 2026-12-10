#!/bin/sh
# Cross-build for the CardputerZero on the Mac with zig (no Docker, never compile on the device).
# $1 = folder with x/ (unpacked libsdl2-dev + libasound2-dev debs) and lib/ (libSDL2.so, libasound.so from the device)
set -e
cd "$(dirname "$0")/.."
B=$1; S=third_party/open303/Source/DSPCode
mkdir -p out
zig c++ -target aarch64-linux-gnu.2.36 -mcpu=cortex_a53 -O2 -std=c++17 -w -include tools/mac_shim.h \
  -I$S -I$B/x/usr/include -I$B/x/usr/include/aarch64-linux-gnu -I$B/x/usr/include/SDL2 -D_REENTRANT \
  src/main_fb.cpp $S/rosic_*.cpp -L$B/lib -lSDL2 -lasound -lpthread -Wl,--allow-shlib-undefined -s -o out/acidzero_arm64
