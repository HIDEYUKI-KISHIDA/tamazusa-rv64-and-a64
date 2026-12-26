#!/usr/bin/env bash
# build_anthy_a64.sh — かな漢字変換エンジン Anthy(anthy-unicode)を Tamazusa 用に作る(基盤 F1。一度だけ)
#
#   先に musl を用意する:  bash tools/build_musl_a64.sh
#   パソコン側に必要:      meson ninja gcc git(sudo apt install meson ninja-build gcc git)
#   この台本:              bash tools/build_anthy_a64.sh
#   できるもの(toolchain/anthy-a64/ の下):
#     usr/bin/anthy-agent-unicode             変換の窓口(標準入出力で話す。端末での試験用)
#     usr/bin/anthy-dic-tool-unicode          辞書の道具
#     usr/share/anthy-unicode/anthy.dic       辞書(パソコン側で作る。下の「注意」)
#     usr/share/anthy-unicode/typetab         入力の表
#     etc/anthy-unicode.conf                  設定(辞書の場所は /usr/share/anthy-unicode/)
#     lib/libanthy-unicode.a                  ライブラリ(静的)
#
#   注意(この台本は、まだ一度も動かしていない。確かめたのは、ソースの構成を読んだことだけ)
#   - 辞書 anthy.dic は、ビルドの途中で mkfiledic というプログラムが作る。交差ビルドでは、
#     そのプログラムを AArch64 用に作っても動かせないので、まずパソコン用に全体をビルドして
#     辞書を得て、AArch64 用はライブラリと窓口だけを作る。
#     辞書が CPU によらず同じ形かは、未確認(どちらも小さい端の並びのはずだが、読んでいない)。
#   - meson の交差ビルドの設定が通るかも未確認。通らなければ、止まった行を教えてほしい。
#   - ライセンスは LGPL 2.1 以上。静的に結合して配る場合は、利用者が差し替えて作り直せるように、
#     ソースと作り方を添える決まりがある。NOTICE への追記は、配る前に決める。
set -eu
cd "$(dirname "$0")/.."
TOP=$(pwd)
ANTHY_TAG=1.0.0.20260213
MUSL_GCC="$TOP/toolchain/musl-a64/bin/musl-gcc"
SRC="$TOP/toolchain/anthy-src"
HOST_BUILD="$TOP/toolchain/anthy-build-host"
A64_BUILD="$TOP/toolchain/anthy-build-a64"
OUT="$TOP/toolchain/anthy-a64"

[ -x "$MUSL_GCC" ] || { echo "musl がありません: bash tools/build_musl_a64.sh"; exit 1; }
for c in meson ninja git aarch64-linux-gnu-ar aarch64-linux-gnu-strip qemu-aarch64; do
    command -v "$c" >/dev/null || { echo "$c がありません(meson ninja-build gcc-aarch64-linux-gnu を入れる)"; exit 1; }
done

mkdir -p toolchain
if [ ! -d "$SRC" ]; then
    git clone --depth 1 --branch "$ANTHY_TAG" https://github.com/fujiwarat/anthy-unicode.git "$SRC"
fi

# 1. パソコン用に全体を作る(辞書 anthy.dic を得るため)
[ -n "$(find "$HOST_BUILD" -name anthy.dic 2>/dev/null)" ] || rm -rf "$HOST_BUILD"
[ -d "$HOST_BUILD" ] || meson setup "$HOST_BUILD" "$SRC" -Demacs=disabled --buildtype=release --prefix=/usr --sysconfdir=/etc
ninja -C "$HOST_BUILD"
DIC=$(find "$HOST_BUILD" -name anthy.dic | head -1)
[ -n "$DIC" ] || { echo "anthy.dic ができませんでした"; exit 1; }

# 2. AArch64 用(musl、静的)。ライブラリと窓口だけを作る
cat > "$TOP/toolchain/anthy-a64-cross.ini" <<EOF
[binaries]
c = '$MUSL_GCC'
ar = 'aarch64-linux-gnu-ar'
strip = 'aarch64-linux-gnu-strip'
exe_wrapper = 'qemu-aarch64'

[host_machine]
system = 'linux'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'

[built-in options]
c_args = ['-Os']
c_link_args = ['-static']
default_library = 'static'
EOF
rm -rf "$A64_BUILD"
meson setup "$A64_BUILD" "$SRC" --cross-file "$TOP/toolchain/anthy-a64-cross.ini" \
    -Demacs=disabled --buildtype=release --prefix=/usr --sysconfdir=/etc
# 作る対象を名前で絞る(辞書を作る段は、AArch64 用の実行ファイルを動かそうとするので避ける)
ninja -C "$A64_BUILD" src-util/anthy-agent-unicode src-util/anthy-dic-tool-unicode src-main/libanthy-unicode.a

# 3. 集める
rm -rf "$OUT" && mkdir -p "$OUT/usr/bin" "$OUT/usr/share/anthy-unicode" "$OUT/etc" "$OUT/lib"
for t in anthy-agent-unicode anthy-dic-tool-unicode; do
    f=$(find "$A64_BUILD" -type f -name "$t" | head -1)
    [ -n "$f" ] || { echo "$t ができていません"; exit 1; }
    aarch64-linux-gnu-strip -o "$OUT/usr/bin/$t" "$f"
done
cp "$DIC" "$OUT/usr/share/anthy-unicode/anthy.dic"
cp "$SRC/src-util/typetab" "$OUT/usr/share/anthy-unicode/typetab"
sed -e 's|@prefix@|/usr|; s|@datadir@|/usr/share|g; s|@PACKAGE@|anthy-unicode|g' \
    "$SRC/anthy-unicode.conf.in" > "$OUT/etc/anthy-unicode.conf"
find "$A64_BUILD" -name 'libanthy-unicode.a' -exec cp {} "$OUT/lib/" \;
file "$OUT/usr/bin/anthy-agent-unicode" 2>/dev/null || true
ls -l "$OUT/usr/share/anthy-unicode/anthy.dic"
echo "OK: $OUT(辞書の大きさは上の行。ディスクとメモリに入るかは別に確かめる)"
