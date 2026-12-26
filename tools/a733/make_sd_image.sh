#!/bin/sh
# Orange Pi 4 Pro 用の SD カードのイメージを作る（以前の方法と同じ形。disk.uimg は無くてもよい）
#   使い方: sh tools/a733/make_sd_image.sh <Orange Pi の配布 Linux の .img> [出力名]
#   先に: make -f Makefile.a64 BOARD=a733 all   （build-a733/tamazusa.uimg・boot.scr・disk.uimg ができる）
#   必要: debugfs（e2fsprogs）、mkfs.vfat（dosfstools）、mcopy（mtools）、mkimage（u-boot-tools）
#   起動プログラム（8KiB〜32MiB の範囲）とデバイスツリーは配布イメージから取り出す（このソースには含めない）
set -eu
VENDOR=$1
OUT=${2:-build-a733/tamazusa-orangepi4pro.img}
B=build-a733
DTB=/boot/dtb-6.6.98-sun60iw2/allwinner/sun60i-a733-orangepi-4-pro.dtb
PATH="$PATH:/sbin:/usr/sbin"
test -f "$B/Image" || { echo "先に make -f Makefile.a64 BOARD=a733 all"; exit 1; }
# 配布イメージの形を確かめる（区画 1 が 32MiB から、起動プログラムの目印）
test "$(od -A n -t u4 -j 454 -N 4 "$VENDOR" | tr -d ' ')" = 65536 || { echo "区画の位置が想定と違う"; exit 1; }
test "$(dd if="$VENDOR" bs=1 skip=8196 count=8 2>/dev/null)" = "eGON.BT0" || { echo "boot0 がない"; exit 1; }
test "$(dd if="$VENDOR" bs=1 skip=16793600 count=13 2>/dev/null)" = "sunxi-package" || { echo "U-Boot の包みがない"; exit 1; }

W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
debugfs -R "dump $DTB $W/a733.dtb" "$VENDOR?offset=33554432" 2>/dev/null
test -s "$W/a733.dtb" || { echo "デバイスツリーが取り出せない"; exit 1; }
# カーネルは U-Boot（32 ビット）が読む uImage の形（arch は arm。Makefile.a64 が作る）
for f in tamazusa.uimg boot.scr; do test -f "$B/$f" || { echo "$B/$f がない（make BOARD=a733 all）"; exit 1; }; done
SZ=0
for f in "$B/tamazusa.uimg" "$B/boot.scr" "$B/disk.uimg" "$W/a733.dtb"; do
    test -f "$f" && SZ=$((SZ + $(wc -c < "$f")))
done
# FAT32 の区画の大きさ（MiB）: 中身 + 余裕 16MiB。FAT32 は 33MiB 以上にする
FAT=$(( SZ / 1048576 + 16 ))
test "$FAT" -ge 40 || FAT=40
truncate -s ${FAT}M "$W/fat.img"
mkfs.vfat -F 32 -n TAMAZUSA "$W/fat.img" >/dev/null
cp tools/a733/sd-readme.txt "$W/README.txt"
mcopy -i "$W/fat.img" "$B/tamazusa.uimg" "$B/boot.scr" "$W/a733.dtb" "$W/README.txt" LICENSE NOTICE ::/
if test -f "$B/disk.uimg"; then mcopy -i "$W/fat.img" "$B/disk.uimg" ::/; fi

# 全体: 0〜32MiB に起動プログラム、32MiB から FAT の区画
rm -f "$OUT"
truncate -s $((32 + FAT))M "$OUT"
dd if="$VENDOR" of="$OUT" bs=512 skip=16 seek=16 count=$((65536 - 16)) conv=notrunc status=none
# 区画表（MBR）: 区画 1、種類 0x0C（FAT32 LBA）、開始 65536、大きさ FAT MiB
NSEC=$((FAT * 2048))
LE=$(printf '\\%03o\\%03o\\%03o\\%03o' $((NSEC & 255)) $(((NSEC >> 8) & 255)) $(((NSEC >> 16) & 255)) $(((NSEC >> 24) & 255)))
printf '\000\376\377\377\014\376\377\377\000\000\001\000'"$LE" | dd of="$OUT" bs=1 seek=446 conv=notrunc status=none
printf '\125\252' | dd of="$OUT" bs=1 seek=510 conv=notrunc status=none
dd if="$W/fat.img" of="$OUT" bs=1M seek=32 conv=notrunc status=none
echo "作成: $OUT"
