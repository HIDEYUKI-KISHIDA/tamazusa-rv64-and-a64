#!/usr/bin/env bash
# build_fbtest_a64.sh — 画面 (/dev/fb0) の mmap の試験用プログラム fbtest.elf（musl・静的）を作る。M43 が使う。
#   先に musl を用意する:  bash tools/build_musl_a64.sh
#   できる場所: toolchain/fbtest-a64/fbtest.elf
set -eu
cd "$(dirname "$0")/.."
TOP="$PWD"
MUSL_GCC="$TOP/toolchain/musl-a64/bin/musl-gcc"
OUT="$TOP/toolchain/fbtest-a64"
[ -x "$MUSL_GCC" ] || { echo "musl がありません: bash tools/build_musl_a64.sh"; exit 1; }
mkdir -p "$OUT"
"$MUSL_GCC" -O2 -Wall -static -o "$OUT/fbtest.elf" "$TOP/tools/fbtest/fbtest.c"
aarch64-linux-gnu-strip "$OUT/fbtest.elf"
ls -l "$OUT/fbtest.elf"
