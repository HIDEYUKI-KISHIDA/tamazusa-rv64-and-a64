#!/usr/bin/env bash
# build_tzcomp_a64.sh — 合成役 tzcomp とホーム画面 tzhome を AArch64 musl（静的）で作る。
#   前提: tools/build_wayland_a64.sh を実行済み（$WL/prefix に libwayland-server.a など）。
#   作りの元: bfree_rv64 の user/linux/{tzcomp,tzhome,wlclient}.c（RISC-V は動的リンク、こちらは静的）。
#   できるもの: toolchain/tzcomp-a64/{tzcomp.elf,tzhome.elf}
set -eu
cd "$(dirname "$0")/.."
TOP=$(pwd); WORK="${WORK:-/tmp/qtb}"; WL="${WL:-/tmp/wl}"
CC="$WORK/bin/a64-clang"; OUT="$TOP/toolchain/tzcomp-a64"; G="$OUT/gen"
mkdir -p "$G"
XML=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
[ -f "$XML" ] || { echo "wayland-protocols が要ります（apt install wayland-protocols）"; exit 1; }
wayland-scanner server-header "$XML" "$G/xdg-shell-server-protocol.h"
wayland-scanner client-header "$XML" "$G/xdg-shell-client-protocol.h"
wayland-scanner private-code  "$XML" "$G/xdg-shell-protocol.c"
P="$WL/prefix"
LIBS=("$P/lib/libwayland-server.a" "$P/lib/libwayland-client.a" "$P/lib/libffi.a")
FL=(-O2 -Wall -static -I"$P/include" -Iuser/linux -I"$G")
"$CC" "${FL[@]}" -o "$OUT/tzcomp.elf" user/linux/tzcomp.c "$G/xdg-shell-protocol.c" "${LIBS[@]}"
"$CC" "${FL[@]}" -Ithird_party/font8x8 -o "$OUT/tzhome.elf" user/linux/tzhome.c "$G/xdg-shell-protocol.c" "${LIBS[1]}" "${LIBS[2]}"
ls -l "$OUT/tzcomp.elf" "$OUT/tzhome.elf"
