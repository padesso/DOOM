#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
make -C linuxdoom-1.10 -j4
set --
for file in linuxdoom-1.10/macos/*.o; do
    case "$file" in
        */i_main.o|*/macos_smoke.o) continue ;;
    esac
    set -- "$@" "$file"
done
mkdir -p .doomlab
clang -g -std=gnu11 -DNORMALUNIX -DUSE_SDL2 -Ilinuxdoom-1.10 tests/probe.c "$@" $(sdl2-config --cflags --libs) -o .doomlab/probe
