#!/usr/bin/env bash
# host_ui.sh — Ubuntu(など Linux のパソコン)で、Tamazusa のアプリの見た目を確かめる(自設計)。
#   使い方:  tools/host_ui.sh <アプリ名>        例: tools/host_ui.sh clock
#   アプリ名: home contacts calculator calendar todo memo clock
#   初めに必要なもの(Ubuntu):  sudo apt install qt6-base-dev cmake ninja-build g++ fonts-ipafont
#   画面は 640×400 の窓で出る(実機と同じ大きさ)。日本語入力(Anthy)は付かない(英数だけ)。画面キーボードは「鍵盤」ボタンで出せる。
#   保存先は ~/.tamazusa-host/<アプリ名>/(実機とは別。消しても実機のデータには関係しない)。
set -eu
cd "$(dirname "$0")/.."
app="${1:-}"
case "$app" in home|contacts|calculator|calendar|todo|memo|clock) ;; *) sed -n '2,8p' "$0"; exit 1;; esac
for c in cmake ninja g++; do command -v "$c" >/dev/null || { echo "$c が見つかりません: sudo apt install qt6-base-dev cmake ninja-build g++ fonts-ipafont"; exit 1; }; done
out="build-host/$app"
# 新しい Qt(6.10 など)は、新しい g++ の部品が要る。入っている中でいちばん新しい g++ を使う(CXX を決めておけばそれを使う)
cxx="${CXX:-}"
if [ -z "$cxx" ]; then for v in 16 15 14 13; do command -v "g++-$v" >/dev/null && { cxx="g++-$v"; break; }; done; fi
cxxopt=""; [ -n "$cxx" ] && cxxopt="-DCMAKE_CXX_COMPILER=$cxx"
[ -f "build-host/$app/.cxx" ] && [ "$(cat build-host/$app/.cxx)" != "$cxx" ] && rm -rf "build-host/$app"
mkdir -p "$out"; echo "$cxx" > "$out/.cxx"
log="$out/build.log"
echo "ビルド中(初回は数分かかる)。記録: $log"
if ! { cmake -G Ninja -S "apps/$app" -B "$out" -DCMAKE_BUILD_TYPE=Release $cxxopt && ninja -C "$out" "$app"; } >"$log" 2>&1; then
  echo "ビルドに失敗しました。最後の 25 行:"; tail -25 "$log"
  echo "(Qt6 の開発用の部品が無いときは: sudo apt install qt6-base-dev。
 "CXXABI" のエラーのときは新しい g++ を入れる: sudo apt install g++-14  → もう一度実行)"; exit 1
fi
data="$HOME/.tamazusa-host/$app"; mkdir -p "$data"
export MEMO_DIR="$data" CAL_DIR="$data" TODO_DIR="$data" CLOCK_DIR="$data" CONTACTS_FILE="$data/contacts.vcf"
echo "起動: $out/$app(保存先 $data)"
if [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then echo "画面(DISPLAY / WAYLAND_DISPLAY)が設定されていません。WSL では WSLg(Windows 11)か X サーバーが必要です"; fi
exec "$out/$app"
