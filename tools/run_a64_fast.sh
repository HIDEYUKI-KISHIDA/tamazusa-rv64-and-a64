#!/usr/bin/env bash
# AArch64 版 Tamazusa を、スマホ画面で素早く起動する(QEMU virt)。
#
# /mnt/c(Windows 側のフォルダ)からディスクを読むと遅いので、
# build-a64 のイメージを Linux 側(~/a64run)にコピーして、そこから起動する。
# 2026-12-21 の測定で、ホーム画面が出るまで約 42 秒 → 約 18.5 秒(各 1 回の目安)。
#
# 使い方(WSL で):
#   bash tools/run_a64_fast.sh              … make でビルドして、コピーして、起動
#   SKIP_MAKE=1 bash tools/run_a64_fast.sh  … make を飛ばす(ビルド済みのとき)
#   QDISPLAY=sdl bash tools/run_a64_fast.sh … 窓が出ないとき
#
# 注意:
#   - ESC で終わる。ログは ~/a64run/last.log と build-a64/last_run.log に残る(時刻付き)。
#   - ssh の転送(2222)は有効。Firmata の模擬は起動しない(Makefile の run との違い)。
#   - ~/a64run の data.img / usb.img は、コピー先の方が新しければ上書きしない(中身を残す)。
#     最初からにしたいときは、~/a64run を消してから実行する。
set -eu
cd "$(dirname "$0")/.."

if [ "${SKIP_MAKE:-0}" != "1" ]; then
  make -f Makefile.a64 PHONE=1
fi

B=build-a64
D="${A64RUN_DIR:-$HOME/a64run}"
mkdir -p "$D"
for f in tamazusa-a64.elf disk.img data.img usb.img; do
  if [ ! -f "$B/$f" ]; then
    echo "$B/$f がありません。先に make -f Makefile.a64 PHONE=1 を実行してください。" >&2
    exit 1
  fi
  cp -u "$B/$f" "$D/$f"
done

ROOT="$(pwd)"
cd "$D"
# ログ: 各行に時刻を付けて、画面と ~/a64run/last.log に出す。終わったら、
# プロジェクトの build-a64/last_run.log にもコピーする(Windows 側から開ける)。
qemu-system-aarch64 \
  -machine virt,gic-version=3,highmem-ecam=off,virtualization=off \
  -cpu cortex-a76 -m 512M -nographic -kernel tamazusa-a64.elf \
  -global virtio-mmio.force-legacy=false \
  -drive file=disk.img,if=none,format=raw,id=hd0,readonly=on \
  -device virtio-blk-device,drive=hd0 \
  -netdev user,id=n0,hostfwd=tcp:127.0.0.1:2222-:22 -device virtio-net-device,netdev=n0 \
  -audiodev "${QEMU_AUDIO:-none}",id=snd0 -device virtio-sound-device,audiodev=snd0 \
  -device virtio-gpu-device -display "${QDISPLAY:-gtk,zoom-to-fit=on}" \
  -drive file=data.img,if=none,format=raw,id=data0 -device virtio-blk-device,drive=data0 \
  -device qemu-xhci,id=xhci,p2=8,p3=4 -device usb-kbd,bus=xhci.0 -device usb-tablet,bus=xhci.0 \
  -drive file=usb.img,if=none,format=raw,id=usb0 -device usb-storage,bus=xhci.0,drive=usb0 2>&1 \
  | while IFS= read -r l; do printf '%s %s\n' "$(date +%T.%N | cut -c1-12)" "$l"; done | tee last.log || true
cp -f last.log "$ROOT/$B/last_run.log" 2>/dev/null || true
echo "ログ: $D/last.log (コピー: $B/last_run.log)"
