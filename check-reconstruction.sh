#!/bin/sh
set -eu
cd "$(dirname "$0")"
make -C linuxdoom-1.10 -j4 -f Makefile -f ../tests/probe.mk all lab-probe room-probe
exec .venv/bin/python -m tests.reconstruction "${1:-fast}"
