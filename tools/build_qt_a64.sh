#!/usr/bin/env bash
# build_qt_a64.sh — Qt 6.4.2（qtbase。静的・linuxfb・evdev）と試験アプリ qttest.elf を AArch64 musl 用に作る。M44 が使う。
#   手順（自前の組み合わせ。参考: Qt の公式のクロスコンパイル手順、LLVM の runtimes のビルド手順）:
#     1. musl（tools/build_musl_a64.sh）。C++ は musl 用の libc++ が要る（apt の libstdc++ は glibc 用で使えない）
#     2. LLVM 18 の libc++ / libc++abi / libunwind を musl 用に静的に作る
#     3. Qt 6.4.2 の qtbase を、host の Qt 6.4.2（apt の qt6-base-dev）を QT_HOST_PATH にしてクロスコンパイル
#     4. 試験アプリを作って strip し、toolchain/qttest-a64/qttest.elf に置く
#   必要なもの: clang・lld・llvm・cmake・ninja・qt6-base-dev・qt6-base-dev-tools・git（GitHub へ届くこと）
#   作業場所 WORK（既定 /tmp/qtb）に約 2GB。2 コアで、libc++ が数分、qtbase が数十分
set -eu
cd "$(dirname "$0")/.."
TOP="$PWD"
WORK="${WORK:-/tmp/qtb}"
M="$TOP/toolchain/musl-a64"
mkdir -p "$WORK/bin"
sed "s|/tmp/qtb|$WORK|g; s|/tmp/t/toolchain/musl-a64|$M|g" tools/qt/a64-clang   > "$WORK/bin/a64-clang"
sed "s|/tmp/qtb|$WORK|g; s|/tmp/t/toolchain/musl-a64|$M|g" tools/qt/a64-clang++ > "$WORK/bin/a64-clang++"
sed "s|/tmp/qtb|$WORK|g; s|/tmp/t/toolchain/musl-a64|$M|g" tools/qt/a64.cmake   > "$WORK/a64.cmake"
chmod +x "$WORK/bin/"*
cd "$WORK"
[ -d src ]  || git clone --depth 1 --branch v6.4.2 https://github.com/qt/qtbase.git src
[ -d llvm ] || { git clone --depth 1 --branch llvmorg-18.1.3 --filter=blob:none --sparse https://github.com/llvm/llvm-project llvm
                 (cd llvm && git sparse-checkout set runtimes libcxx libcxxabi libunwind cmake llvm/cmake llvm/utils/llvm-lit third-party); }
if [ ! -f cxx-a64/lib/libc++.a ]; then
  F="--target=aarch64-linux-musl -isystem $M/include -fPIC"
  cmake -G Ninja -S llvm/runtimes -B rt-b -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_ASM_COMPILER=clang -DCMAKE_AR=/usr/bin/llvm-ar -DCMAKE_RANLIB=/usr/bin/llvm-ranlib \
    -DCMAKE_C_COMPILER_TARGET=aarch64-linux-musl -DCMAKE_CXX_COMPILER_TARGET=aarch64-linux-musl -DCMAKE_ASM_COMPILER_TARGET=aarch64-linux-musl \
    "-DCMAKE_C_FLAGS=$F" "-DCMAKE_CXX_FLAGS=$F" "-DCMAKE_ASM_FLAGS=$F" \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_BUILD_TYPE=Release \
    -DLLVM_ENABLE_RUNTIMES="libunwind;libcxxabi;libcxx" -DLLVM_DEFAULT_TARGET_TRIPLE=aarch64-linux-musl -DLLVM_INCLUDE_TESTS=OFF \
    -DLIBCXX_HAS_MUSL_LIBC=ON -DLIBCXX_ENABLE_SHARED=OFF -DLIBCXXABI_ENABLE_SHARED=OFF -DLIBUNWIND_ENABLE_SHARED=OFF \
    -DLIBCXXABI_USE_LLVM_UNWINDER=ON -DLIBCXXABI_ENABLE_STATIC_UNWINDER=ON -DLIBCXX_ENABLE_STATIC_ABI_LIBRARY=ON \
    -DLIBCXXABI_HAS_CXA_THREAD_ATEXIT_IMPL=OFF \
    -DLIBCXX_INCLUDE_BENCHMARKS=OFF -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXXABI_INCLUDE_TESTS=OFF -DLIBUNWIND_INCLUDE_TESTS=OFF \
    -DCMAKE_INSTALL_PREFIX="$WORK/cxx-a64" -DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=OFF
  ninja -C rt-b install-cxx install-cxxabi install-unwind
fi
if [ ! -f qt-a64/lib/libQt6Widgets.a ]; then
  mkdir -p qb && cd qb
  ../src/configure -prefix "$WORK/qt-a64" -static -release -nomake examples -nomake tests -qt-host-path /usr \
    -no-opengl -no-dbus -no-icu -no-glib -no-fontconfig -no-xcb -no-eglfs -no-kms -no-gbm -no-sql-sqlite \
    -qt-freetype -qt-harfbuzz -qt-libpng -qt-zlib -qt-pcre -no-libjpeg -no-gif -no-cups \
    -no-feature-network -no-feature-sql -no-feature-testlib -no-feature-printsupport -no-feature-concurrent -no-feature-xml \
    -qpa linuxfb -evdev -- -DCMAKE_C_FLAGS=-DPCRE2_DISABLE_JIT -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DQT_HOST_PATH_CMAKE_DIR=/usr/lib/x86_64-linux-gnu/cmake
  cmake -DCMAKE_C_FLAGS=-DPCRE2_DISABLE_JIT . >/dev/null   # pcre2 の JIT は実行できるメモリ(PROT_EXEC)を前提にするので切る
  ninja && ninja install
  cd ..
fi
mkdir -p app && cp "$TOP/tools/qt/qttest_main.cpp" app/main.cpp && cp "$TOP/tools/qt/qtinput_main.cpp" app/input.cpp && cp "$TOP/tools/qt/qtwidgets_main.cpp" app/widgets.cpp && cp "$TOP/tools/qt/qttest_CMakeLists.txt" app/CMakeLists.txt
cmake -G Ninja -S app -B app/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release
ninja -C app/b
# 共通の部品（ホームへ戻る操作）。各アプリが ../common/tz_home.h として読む
mkdir -p common && cp "$TOP"/apps/common/* common/
# 日本語入力(Anthy)。tools/build_anthy_a64.sh で作ったものがあれば、メモ・カレンダー・ToDo に組み込む(無ければ英数だけ)
ANTHY_OPTS=""
if [ -f "$TOP/toolchain/anthy-build-a64/src-util/libanthyinput-unicode.a" ] && [ -f "$TOP/toolchain/anthy-src/anthy/input.h" ]; then
  ANTHY_OPTS="-DANTHY_BUILD=$TOP/toolchain/anthy-build-a64 -DANTHY_SRC=$TOP/toolchain/anthy-src"
fi
# 電卓(apps/calculator。OPIE 電卓の移植、GPL v2)
mkdir -p calc && cp "$TOP"/apps/calculator/*.cpp "$TOP"/apps/calculator/*.h "$TOP"/apps/calculator/CMakeLists.txt calc/
cmake -G Ninja -S calc -B calc/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix
ninja -C calc/b calculator
mkdir -p "$TOP/toolchain/qtcalc-a64"
llvm-strip -o "$TOP/toolchain/qtcalc-a64/calculator.elf" calc/b/calculator

# 連絡先(apps/contacts。vCard。iPhone・Android 互換)
mkdir -p contacts && cp -r "$TOP"/apps/contacts/* contacts/
cmake -G Ninja -S contacts -B contacts/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix
ninja -C contacts/b contacts
mkdir -p "$TOP/toolchain/qtcontacts-a64"
llvm-strip -o "$TOP/toolchain/qtcontacts-a64/contacts.elf" contacts/b/contacts
# メモ(apps/memo。1 メモ 1 ファイルの UTF-8 平文。JIS・EUC・Shift_JIS も読める)
mkdir -p memo && cp -r "$TOP"/apps/memo/* memo/
cmake -G Ninja -S memo -B memo/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix $ANTHY_OPTS
ninja -C memo/b memo
mkdir -p "$TOP/toolchain/qtmemo-a64"
llvm-strip -o "$TOP/toolchain/qtmemo-a64/memo.elf" memo/b/memo
printf '日本語のメモ\n二行目\n' | iconv -f UTF-8 -t SHIFT_JIS > "$TOP/toolchain/qtmemo-a64/seed-sjis.txt"

# カレンダー(apps/calendar。予定は iCalendar、1 予定 1 ファイル)
mkdir -p calendar && cp -r "$TOP"/apps/calendar/* calendar/
cmake -G Ninja -S calendar -B calendar/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix $ANTHY_OPTS
ninja -C calendar/b calendar
mkdir -p "$TOP/toolchain/qtcal-a64"
llvm-strip -o "$TOP/toolchain/qtcal-a64/calendar.elf" calendar/b/calendar
# 試験用の予定(世界時 01:00 = 日本時間 10:00 の「会議」。世界時から日本時間への変換も確かめる)
printf 'BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Seed//EN\r\nBEGIN:VEVENT\r\nUID:seed-1@example\r\nDTSTAMP:20261201T000000Z\r\nDTSTART:20261211T010000Z\r\nDTEND:20261211T020000Z\r\nSUMMARY:会議\r\nLOCATION:Nara\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n' > "$TOP/toolchain/qtcal-a64/seed-cal.ics"
# ToDo(apps/todo。やることは iCalendar の VTODO、1 件 1 ファイル。日付の計算はカレンダーの caldate.h を使う)
mkdir -p todo && cp -r "$TOP"/apps/todo/* todo/ && cp "$TOP"/apps/calendar/caldate.h todo/
cmake -G Ninja -S todo -B todo/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix $ANTHY_OPTS
ninja -C todo/b todo
mkdir -p "$TOP/toolchain/qttodo-a64"
llvm-strip -o "$TOP/toolchain/qttodo-a64/todo.elf" todo/b/todo
# 試験用のやること(期限 2026-12-20、優先度 高)
printf 'BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Seed//EN\r\nBEGIN:VTODO\r\nUID:seed-t1@example\r\nDTSTAMP:20261201T000000Z\r\nSUMMARY:買い物\r\nDUE;VALUE=DATE:20261220\r\nPRIORITY:1\r\nEND:VTODO\r\nEND:VCALENDAR\r\n' > "$TOP/toolchain/qttodo-a64/seed-todo.ics"
# 時計(apps/clock。アラームは iCalendar の VEVENT + VALARM、1 件 1 ファイル)
mkdir -p clock && cp -r "$TOP"/apps/clock/* clock/
cmake -G Ninja -S clock -B clock/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix -DWayland_Client_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-client.a -DWayland_Client_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Server_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-server.a -DWayland_Server_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Cursor_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-cursor.a -DWayland_Cursor_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Egl_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-egl.a -DWayland_Egl_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include $ANTHY_OPTS
ninja -C clock/b clock
mkdir -p "$TOP/toolchain/qtclock-a64"
llvm-strip -o "$TOP/toolchain/qtclock-a64/clock.elf" clock/b/clock
# 試験用のアラーム(07:00、1 回だけ、名前「起床」)
printf 'BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Seed//EN\r\nBEGIN:VEVENT\r\nUID:seed-a1@example\r\nDTSTAMP:20261201T000000Z\r\nDTSTART:20000101T070000\r\nSUMMARY:起床\r\nX-TZ-ENABLED:TRUE\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT0S\r\nEND:VALARM\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n' > "$TOP/toolchain/qtclock-a64/seed-clock.ics"
# 電話(apps/dialer。数字キー・発信・緊急通報の表示。モデムにはまだつなげていない)
mkdir -p dialer && cp -r "$TOP"/apps/dialer/* dialer/
cmake -G Ninja -S dialer -B dialer/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix -DWayland_Client_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-client.a -DWayland_Client_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Server_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-server.a -DWayland_Server_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Cursor_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-cursor.a -DWayland_Cursor_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Egl_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-egl.a -DWayland_Egl_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include
ninja -C dialer/b dialer
mkdir -p "$TOP/toolchain/qtdialer-a64"
llvm-strip -o "$TOP/toolchain/qtdialer-a64/dialer.elf" dialer/b/dialer
# 設定(apps/settings。11 カテゴリ(アイコンつき)の一覧と、一般の日付と時刻・端末情報、言語と地域の表示言語)
mkdir -p settings && cp -r "$TOP"/apps/settings/* settings/
cmake -G Ninja -S settings -B settings/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix -DWayland_Client_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-client.a -DWayland_Client_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Server_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-server.a -DWayland_Server_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Cursor_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-cursor.a -DWayland_Cursor_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Egl_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-egl.a -DWayland_Egl_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include
ninja -C settings/b settings
mkdir -p "$TOP/toolchain/qtsettings-a64"
llvm-strip -o "$TOP/toolchain/qtsettings-a64/settings.elf" settings/b/settings
# T88-BASIC(apps/t88basic。BASIC を疑似端末につなぐ 80x25 の端末。文字だけ)
mkdir -p t88basic && cp -r "$TOP"/apps/t88basic/* t88basic/
cmake -G Ninja -S t88basic -B t88basic/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix -DWayland_Client_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-client.a -DWayland_Client_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Server_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-server.a -DWayland_Server_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Cursor_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-cursor.a -DWayland_Cursor_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Egl_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-egl.a -DWayland_Egl_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include
ninja -C t88basic/b t88basic
mkdir -p "$TOP/toolchain/qtt88basic-a64"
llvm-strip -o "$TOP/toolchain/qtt88basic-a64/t88basic.elf" t88basic/b/t88basic
[ -f "$TOP/toolchain/px68k-a64/libpx68k_core.a" ] && {
# Human68k(apps/x68k。X68000 エミュレータ px68k の核(toolchain/px68k-a64、GPL2)を Qt の窓に乗せる)
mkdir -p x68k && cp -r "$TOP"/apps/x68k/* x68k/
cmake -G Ninja -S x68k -B x68k/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DPX68K_CORE="$TOP/toolchain/px68k-a64/libpx68k_core.a" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix -DWayland_Client_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-client.a -DWayland_Client_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Server_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-server.a -DWayland_Server_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Cursor_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-cursor.a -DWayland_Cursor_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include -DWayland_Egl_LIBRARY=${WL:-/tmp/wl}/prefix/lib/libwayland-egl.a -DWayland_Egl_INCLUDE_DIR=${WL:-/tmp/wl}/prefix/include
ninja -C x68k/b x68k
mkdir -p "$TOP/toolchain/qtx68k-a64"
llvm-strip -o "$TOP/toolchain/qtx68k-a64/x68k.elf" x68k/b/x68k
}
# ホーム画面（apps/home）と起動役（tools/tzlauncher）
mkdir -p home && cp -r "$TOP"/apps/home/* home/
cmake -G Ninja -S home -B home/b -DCMAKE_TOOLCHAIN_FILE="$WORK/a64.cmake" -DCMAKE_PREFIX_PATH="$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DTAMAZUSA_FB=ON -DTAMAZUSA_WL=ON -DCMAKE_MODULE_PATH=${WL:-/tmp/wl}/cmake -DWL_PREFIX=${WL:-/tmp/wl}/prefix
ninja -C home/b home
mkdir -p "$TOP/toolchain/qthome-a64"
llvm-strip -o "$TOP/toolchain/qthome-a64/home.elf" home/b/home
"$TOP/tools/build_tzlauncher_a64.sh"
cat "$TOP"/apps/contacts/samples/{iphone30,android30,docomo21,v40,vobject_made}.vcf > "$TOP/toolchain/qtcontacts-a64/seed.vcf"
mkdir -p "$TOP/toolchain/qttest-a64"
llvm-strip -o "$TOP/toolchain/qttest-a64/qttest.elf" app/b/qttest
llvm-strip -o "$TOP/toolchain/qttest-a64/qtinput.elf" app/b/qtinput
llvm-strip -o "$TOP/toolchain/qttest-a64/qtwidgets.elf" app/b/qtwidgets
cp /usr/share/fonts/opentype/ipafont-gothic/ipag.ttf "$TOP/toolchain/qttest-a64/ipag.ttf"   # IPAex ではなく IPA ゴシック(fonts-ipafont-gothic)。IPA フォントライセンス
ls -l "$TOP/toolchain/qttest-a64/"
