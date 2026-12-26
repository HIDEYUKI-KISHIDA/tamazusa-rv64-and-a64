#!/usr/bin/env bash
# build_thrtest_a64.sh — スレッドの試験用プログラム thrtest.elf（musl・静的）を作る。M42 が使う。
#   先に musl を用意する:  bash tools/build_musl_a64.sh
#   できる場所: toolchain/thrtest-a64/thrtest.elf
set -eu
cd "$(dirname "$0")/.."
TOP="$PWD"
MUSL_GCC="$TOP/toolchain/musl-a64/bin/musl-gcc"
OUT="$TOP/toolchain/thrtest-a64"
[ -x "$MUSL_GCC" ] || { echo "musl がありません: bash tools/build_musl_a64.sh"; exit 1; }
mkdir -p "$OUT"
"$MUSL_GCC" -O2 -Wall -static -o "$OUT/thrtest.elf" "$TOP/tools/thrtest/thrtest.c"
aarch64-linux-gnu-strip "$OUT/thrtest.elf"
ls -l "$OUT/thrtest.elf"
