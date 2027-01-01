#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ ! -x .venv/bin/python ] || [ ! -x .doomlab/build/zdbsp ]; then
    ./setup-lab.sh
fi
mode=${1:-hybrid}
seed=${2:-1993}
.venv/bin/python -m doomlab generate --mode "$mode" --seed "$seed" --probe
exec .venv/bin/python -m doomlab play "generated/wads/$mode.wad"
