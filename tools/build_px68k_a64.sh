#!/bin/sh
# build_px68k_a64.sh — X68000 エミュレータ px68k-libretro の核を、Tamazusa(A64)用の静的ライブラリにする(自作の手順)
#   できるもの: toolchain/px68k-a64/libpx68k_core.a (Human68k アプリ apps/x68k が使う)
#   元: https://github.com/libretro/px68k-libretro (GPL2。版は下の COMMIT。もとのソースは作り直すときに取ってくる)
#   要るもの: tools/build_qt_a64.sh が作る WORK(a64-clang など)。 使い方: WORK=/tmp/qtb sh tools/build_px68k_a64.sh
set -e
cd "$(dirname "$0")/.."
TOP=$(pwd); WORK="${WORK:-/tmp/qtb}"
COMMIT=d61c37ba7d744137642d0f871fd2296ac3337527
SRC="${PX68K_SRC:-$WORK/px68k-libretro}"
[ -d "$SRC" ] || { git clone https://github.com/libretro/px68k-libretro.git "$SRC"; }
( cd "$SRC" && git checkout -q "$COMMIT" && find . -name '*.o' -delete && \
  make -f Makefile.libretro platform=unix STATIC_LINKING=1 CC="$WORK/bin/a64-clang" CXX="$WORK/bin/a64-clang++" AR=llvm-ar -j2 )
mkdir -p toolchain/px68k-a64
cp "$SRC/px68k_libretro.so" toolchain/px68k-a64/libpx68k_core.a      # Makefile が .so と呼ぶが、中身は静的ライブラリ(ar)
echo "OK: toolchain/px68k-a64/libpx68k_core.a"
