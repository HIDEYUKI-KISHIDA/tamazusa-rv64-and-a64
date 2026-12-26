#!/usr/bin/env bash
# build_guitest_a64.sh — B-Free の gui_server(Wayland の合成役)と確認クライアントを、
# 1つの試験用プログラム guitest.elf(musl・静的)にまとめる。M41 が使う。
#   先に musl を用意する:  bash tools/build_musl_a64.sh
#   できる場所: toolchain/guitest-a64/guitest.elf
# ソースは ../bfree_x86_64/gui_server(B-Free 側。ここへは写さない)と tools/guitest/guitest.c
set -eu
cd "$(dirname "$0")/.."
TOP="$PWD"
SRC="${GUI_SERVER_SRC:-$TOP/../bfree_x86_64/gui_server}"
MUSL_GCC="$TOP/toolchain/musl-a64/bin/musl-gcc"
OUT="$TOP/toolchain/guitest-a64"
[ -x "$MUSL_GCC" ] || { echo "musl がありません: bash tools/build_musl_a64.sh"; exit 1; }
[ -f "$SRC/gui_server_main.c" ] || { echo "gui_server のソースがありません: $SRC"; exit 1; }
mkdir -p "$OUT/o"
cc() { "$MUSL_GCC" -O2 -Wall -I"$SRC" "$@"; }
# gui_server の main は別名にして、guitest.c から呼ぶ(fork した子で動かす)
cc -Dmain=gui_server_entry -c "$SRC/gui_server_main.c" -o "$OUT/o/gui_server_main.o"
for f in fbdev input input_subsystem surface surface_ops wayland_server_runtime; do
    cc -c "$SRC/$f.c" -o "$OUT/o/$f.o"
done
cc -Dmain=wlc_entry -c "$SRC/wl_conformance_client.c" -o "$OUT/o/wlc.o"
cc -c "$TOP/tools/guitest/guitest.c" -o "$OUT/o/guitest.o"
cc -c "$TOP/tools/guitest/shmclient.c" -o "$OUT/o/shmclient.o"
"$MUSL_GCC" -static -o "$OUT/guitest.elf" "$OUT"/o/*.o
aarch64-linux-gnu-strip "$OUT/guitest.elf"
ls -l "$OUT/guitest.elf"
