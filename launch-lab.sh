#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ ! -x .doomlab/build/zdbsp ] || ! .venv/bin/python -c 'import sys; sys.exit(sys.version_info[:2] != (3,14))' 2>/dev/null; then
    ./setup-lab.sh
fi
mode=${1:-hybrid}
seed=${2:-1993}
.venv/bin/python -m doomlab generate --mode "$mode" --seed "$seed" --probe
exec .venv/bin/python -m doomlab play "generated/wads/$mode.wad"
