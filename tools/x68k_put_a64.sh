#!/bin/sh
# x68k_put_a64.sh — あなたの手元の ROM とディスクを、A64 の /data(build-a64/data.img)の /x68k に入れる(自作の手順。debugfs を使う)
#   入れるもの: iplromxv.dat cgrom.dat(config sram.dat があれば)と human302.xdf。ROM はあなたのもので、配らない。
#   元: 既定は RISC-V 側の build/data.img の /x68k (tools/px68k/put_on_rv64.sh で入れたもの)。FROM=ディレクトリ で、別の置き場も選べる
#        (その下に keropi/iplromxv.dat keropi/cgrom.dat human302.xdf)。
#   使い方: sh tools/x68k_put_a64.sh     (先に make -f Makefile.a64 run で build-a64/data.img を作っておく)
set -e
cd "$(dirname "$0")/.."
export PATH="$PATH:/sbin:/usr/sbin"
IMG=${B:-build-a64}/data.img
RV=${RV:-../bfree_rv64/build/data.img}
T=$(mktemp -d)
if [ -n "$FROM" ]; then cp -r "$FROM"/. "$T"/
else
  [ -f "$RV" ] || { echo "no $RV (FROM=... で置き場を選べます)"; exit 1; }
  mkdir -p "$T/keropi"
  for f in iplromxv.dat cgrom.dat config sram.dat; do debugfs -R "dump /x68k/keropi/$f $T/keropi/$f" "$RV" 2>/dev/null || true; done
  debugfs -R "dump /x68k/human302.xdf $T/human302.xdf" "$RV" 2>/dev/null || true
fi
for f in keropi/iplromxv.dat keropi/cgrom.dat human302.xdf; do [ -s "$T/$f" ] || { echo "missing: $f"; exit 1; }; done
[ -f "$IMG" ] || { echo "no $IMG (先に make -f Makefile.a64 run)"; exit 1; }
{
  echo "mkdir x68k"; echo "mkdir x68k/keropi"; echo "cd x68k"
  echo "rm human302.xdf"; echo "write $T/human302.xdf human302.xdf"; echo "cd keropi"
  for f in iplromxv.dat cgrom.dat config sram.dat; do [ -s "$T/keropi/$f" ] && { echo "rm $f"; echo "write $T/keropi/$f $f"; }; done
} > "$T/put.dbg"
debugfs -w -f "$T/put.dbg" "$IMG" >/dev/null 2>&1
for f in /x68k/keropi/iplromxv.dat /x68k/keropi/cgrom.dat /x68k/keropi/config /x68k/keropi/sram.dat /x68k/human302.xdf; do debugfs -w -R "sif $f mode 0100666" "$IMG" >/dev/null 2>&1 || true; done
for d in /x68k /x68k/keropi; do debugfs -w -R "sif $d mode 040777" "$IMG" >/dev/null 2>&1; done
rm -rf "$T"
debugfs -R "ls -l /x68k" "$IMG" 2>/dev/null | head
echo "OK: build-a64/data.img の /x68k に入れました"
