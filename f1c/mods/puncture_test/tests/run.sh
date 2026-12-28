#!/bin/sh
# Usage: tests/run.sh PATH_TO_F1.exe   (never while the game is running)
cd "$(dirname "$0")/.." || exit 1
PATH=/c/msys64/mingw32/bin:$PATH; O="$(cygpath "$TEMP")/f1c-puncture-test"; S=../../sdk; mkdir -p "$O"
gcc -O1 -g -static -Wall -Wextra -Wno-unknown-pragmas -Wno-array-bounds -Wno-stringop-overflow -Wno-stringop-overread -std=gnu11 \
  -fno-strict-aliasing -I$S/tools/sdk -I$S/mods/sdk -Wl,--image-base,0x1000000 -Wl,--stack,0x4000000 -Wl,--disable-dynamicbase \
  -o "$O/test.exe" tests/test_real_code.c -luser32 || exit 1
cd "$O" && ./test.exe "$1"
