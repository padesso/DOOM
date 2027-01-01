#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ "${1:-fast}" = full ]; then
    make -C linuxdoom-1.10 check
    tests/build-probe.sh
    export DOOMLAB_FULL=1
fi
.venv/bin/python -m unittest discover -s tests -v
if [ "${1:-fast}" = full ]; then
    .venv/bin/python -m doomlab suite --probe
    .venv/bin/python -m doomlab suite --policy static --probe
fi
