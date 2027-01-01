#!/bin/sh
set -eu
cd "$(dirname "$0")"
command -v python3.14 >/dev/null || {
    echo "Python 3.14 is required. Run brew install python@3.14" >&2
    exit 1
}
if [ -e .venv ] && ! .venv/bin/python -c 'import sys; sys.exit(sys.version_info[:2] != (3,14))' 2>/dev/null; then
    # Keep a recoverable copy, including any packages installed by the user.
    mkdir -p .doomlab
    backup=$(mktemp -d .doomlab/previous-env.XXXXXXXX)
    mv .venv "$backup/"
    echo "Preserved incompatible environment in $backup/.venv"
fi
if [ ! -x .venv/bin/python ]; then
    python3.14 -m venv .venv
fi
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
