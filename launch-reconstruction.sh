#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ ! -x .doomlab/build/zdbsp ] || ! .venv/bin/python -c 'import sys; sys.exit(sys.version_info[:2] != (3,14))' 2>/dev/null; then
    ./setup-lab.sh
fi
make -C linuxdoom-1.10 -j4
exec .venv/bin/python -m doomlab.reconstruct --play "$@"
