#!/bin/sh
set -eu
cd "$(dirname "$0")"
case "${1:-fast}" in
    fast|full|asan) ;;
    *) echo "Usage: $0 [fast|full|asan]" >&2; exit 2 ;;
esac
make -C linuxdoom-1.10 -j4 -f Makefile -f ../tests/probe.mk all lab-probe room-probe
if [ "${1:-}" = asan ]; then
    make -C linuxdoom-1.10 -j4 -f Makefile -f ../tests/probe.mk \
        O=../.doomlab/asan ROOM_PROBE=../.doomlab/rooms-asan \
        CFLAGS='-O1 -fsanitize=address -g -Wall -Wno-unused-const-variable -std=gnu11 -fwrapv -fno-strict-aliasing -DNORMALUNIX -DUSE_SDL2' room-probe
fi
exec .venv/bin/python -m tests.reconstruction "${1:-fast}"
