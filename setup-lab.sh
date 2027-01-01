#!/bin/sh
set -eu
cd "$(dirname "$0")"
python3 -m venv .venv
.venv/bin/python -m pip install --only-binary=:all: -r requirements.txt
rev=f324e34c8bdbf9800d53b18ebd578a51fd7f9998
src=.doomlab/zdbsp
if [ ! -d "$src" ]; then
    git clone --no-checkout https://github.com/rheit/zdbsp.git "$src"
    git -C "$src" checkout --detach "$rev"
fi
test "$(git -C "$src" rev-parse HEAD)" = "$rev"
# ZDBSP's bundled getopt.c uses getenv without including stdlib on Darwin.
cmake -S "$src" -B .doomlab/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-include stdlib.h"
cmake --build .doomlab/build -j4
make -C linuxdoom-1.10 -j4
