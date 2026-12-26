#!/usr/bin/env bash
# build_tzlauncher_a64.sh — 起動役 tzlauncher（静的リンクの小さな C プログラム）を作る
set -eu
cd "$(dirname "$0")/.."
CC="${MUSL_GCC:-toolchain/musl-a64/bin/musl-gcc}"
mkdir -p toolchain/qthome-a64
"$CC" -O2 -Wall -static -o /tmp/tzlauncher.elf tools/tzlauncher/tzlauncher.c
aarch64-linux-gnu-strip -o toolchain/qthome-a64/tzlauncher.elf /tmp/tzlauncher.elf
"$CC" -O2 -Wall -static -o /tmp/tzalarm.elf tools/tzalarm/tzalarm.c
aarch64-linux-gnu-strip -o toolchain/qthome-a64/tzalarm.elf /tmp/tzalarm.elf
ls -l toolchain/qthome-a64/tzlauncher.elf toolchain/qthome-a64/tzalarm.elf
