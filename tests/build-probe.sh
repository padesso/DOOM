#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .doomlab
make -C linuxdoom-1.10 -j4 -f Makefile -f ../tests/probe.mk all lab-probe
