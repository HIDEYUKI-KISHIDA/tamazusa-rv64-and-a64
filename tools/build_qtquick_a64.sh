#!/usr/bin/env bash
# build_qtquick_a64.sh — Qt Quick（QML）と QtNetwork（TLS は OpenSSL）を、AArch64 musl 用の Qt に足す。
#   共通シェル（B-Free-master/Program/tamazusa-shell）と、試験アプリ qmltest.elf・qtnet.elf を作る。M70〜M73 が使う。
#   前に済ませておくもの: tools/build_qt_a64.sh（qtbase）と tools/build_wayland_a64.sh（QtWayland）
#   手順（Qt の公式のクロスコンパイル手順に沿った自前の組み合わせ）:
#     1. OpenSSL 3.0 を静的に作る（TLS）
#     2. qtbase を、QtNetwork あり・OpenSSL につなぐ・brotli なしに設定し直して作り、$WORK/qt-a64q に入れる
#        （qt-a64 を写した上に重ねる。もとの qt-a64 は変えない）
#     3. qtshadertools と qtdeclarative（Qt Quick。ソフトウェア描画だけ・JIT なし）を作って $WORK/qt-a64q に入れる
#     4. 共通シェル tzshell.elf、QML の試験 qmltest.elf、https の試験 qtnet.elf を作って toolchain/ に置く
#   必要なもの: build_qt_a64.sh と同じ + qt6-declarative-dev qt6-declarative-dev-tools qt6-shader-baker qt6-shadertools-dev
#   作業場所 WORK（既定 /tmp/qtb）。2 コアで、qtbase の再ビルドと qtdeclarative が各数十分
#   ※ この手順は、作業環境で一つずつ確かめた内容を 1 本にまとめたもの。最初から通しで流した確認は、まだない
set -eu
cd "$(dirname "$0")/.."
TOP="$PWD"
WORK="${WORK:-/tmp/qtb}"
WL="${WL:-/tmp/wl}"
SHELL_SRC="${SHELL_SRC:-$TOP/../tamazusa-shell}"
OSSL_VER="${OSSL_VER:-3.0.15}"
Q="$WORK/qt-a64q"
OSSL="$WORK/ossl/prefix"
export PATH="$WORK/bin:$PATH"
[ -f "$WORK/qt-a64/lib/libQt6Widgets.a" ] || { echo "先に tools/build_qt_a64.sh を流してください"; exit 1; }
[ -f "$WORK/a64.cmake" ] || { echo "$WORK/a64.cmake がありません（build_qt_a64.sh が作ります）"; exit 1; }

# 1. OpenSSL（静的）
if [ ! -f "$OSSL/lib/libssl.a" ]; then
  mkdir -p "$WORK/ossl" && cd "$WORK/ossl"
  [ -d "openssl-$OSSL_VER" ] || { curl -sL -o o.tgz "https://github.com/openssl/openssl/releases/download/openssl-$OSSL_VER/openssl-$OSSL_VER.tar.gz"; tar xzf o.tgz; }
  cd "openssl-$OSSL_VER"
  ./Configure linux-aarch64 no-shared no-tests no-asm no-dso no-engine no-afalgeng no-async no-ui-console \
    --prefix="$OSSL" --openssldir=/etc/ssl CC=a64-clang AR=llvm-ar RANLIB=llvm-ranlib
  make -j2 build_libs
  mkdir -p "$OSSL/lib" "$OSSL/include"
  cp libssl.a libcrypto.a "$OSSL/lib/" && cp -r include/openssl "$OSSL/include/"
  cd "$TOP"
fi

# 2. qtbase を QtNetwork あり・OpenSSL ありにして、qt-a64q に入れる
cd "$WORK"
if [ ! -f "$Q/lib/libQt6Network.a" ]; then
  [ -d "$Q" ] || cp -a qt-a64 "$Q"
  cd qb
  cmake . -DFEATURE_network=ON -DFEATURE_ssl=ON -DFEATURE_openssl=ON -DFEATURE_openssl_linked=ON \
    -DFEATURE_dtls=OFF -DFEATURE_sctp=OFF -DFEATURE_libproxy=OFF -DFEATURE_gssapi=OFF -DFEATURE_dnslookup=ON -DFEATURE_brotli=OFF \
    -DOPENSSL_ROOT_DIR="$OSSL" -DOPENSSL_INCLUDE_DIR="$OSSL/include" \
    -DOPENSSL_CRYPTO_LIBRARY="$OSSL/lib/libcrypto.a" -DOPENSSL_SSL_LIBRARY="$OSSL/lib/libssl.a"
  ninja
  cmake --install . --prefix "$Q"
  cd ..
fi

# 3. Qt Quick（qtshadertools → qtdeclarative）。ソフトウェア描画だけ。JIT・QML のネットワーク・デバッガは切る
QTCMAKE="-DCMAKE_TOOLCHAIN_FILE=$WORK/a64.cmake -DCMAKE_PREFIX_PATH=$Q -DQT_HOST_PATH=/usr -DQT_HOST_PATH_CMAKE_DIR=/usr/lib/x86_64-linux-gnu/cmake -DCMAKE_INSTALL_PREFIX=$Q -DBUILD_SHARED_LIBS=OFF -DCMAKE_BUILD_TYPE=Release -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF"
if [ ! -f "$Q/lib/libQt6ShaderTools.a" ]; then
  [ -d qtsh ] || git clone --depth 1 --branch v6.4.2 https://github.com/qt/qtshadertools.git qtsh
  cmake -G Ninja -S qtsh -B qshb $QTCMAKE
  ninja -C qshb && ninja -C qshb install
fi
if [ ! -f "$Q/lib/libQt6Quick.a" ]; then
  [ -d qtdecl ] || git clone --depth 1 --branch v6.4.2 https://github.com/qt/qtdeclarative.git qtdecl
  cmake -G Ninja -S qtdecl -B qdb2 $QTCMAKE -DFEATURE_qml_network=OFF -DFEATURE_qml_debug=OFF -DFEATURE_qml_jit=OFF
  ninja -C qdb2 && ninja -C qdb2 install
fi

# 4. アプリ。QtQuick のアプリは、Qt Quick と Wayland の部品を静的に結ぶ（WL_PREFIX は build_wayland_a64.sh の出力）
APPCMAKE="-DCMAKE_TOOLCHAIN_FILE=$WORK/a64.cmake -DCMAKE_PREFIX_PATH=$Q;$OSSL -DQT_HOST_PATH=/usr -DQT_HOST_PATH_CMAKE_DIR=/usr/lib/x86_64-linux-gnu/cmake -DCMAKE_BUILD_TYPE=Release"
mkdir -p "$TOP/toolchain/qtqml-a64" "$TOP/toolchain/qtnet-a64" "$TOP/toolchain/qtshell-a64"
# QML の試験
mkdir -p qmltest && cp "$TOP"/tools/qt/qmltest/* qmltest/
cmake -G Ninja -S qmltest -B qmltest/b $APPCMAKE -DWL_PREFIX="$WL/prefix"
ninja -C qmltest/b && llvm-strip -o "$TOP/toolchain/qtqml-a64/qmltest.elf" qmltest/b/qmltest
# https の試験（OpenSSL の探し先を渡す）
mkdir -p nettest && cp "$TOP"/tools/qt/qtnet/* nettest/
cmake -G Ninja -S nettest -B nettest/b $APPCMAKE -DOSSL_PREFIX="$OSSL" -DOPENSSL_ROOT_DIR="$OSSL" -DOPENSSL_INCLUDE_DIR="$OSSL/include" \
  -DOPENSSL_CRYPTO_LIBRARY="$OSSL/lib/libcrypto.a" -DOPENSSL_SSL_LIBRARY="$OSSL/lib/libssl.a" -DCMAKE_FIND_ROOT_PATH="$TOP/toolchain/musl-a64;$OSSL"
ninja -C nettest/b && llvm-strip -o "$TOP/toolchain/qtnet-a64/qtnet.elf" nettest/b/nettest
# 共通シェル
if [ -f "$SHELL_SRC/Main.qml" ]; then
  mkdir -p tzshell && cp "$SHELL_SRC"/*.qml "$SHELL_SRC"/main.cpp "$SHELL_SRC"/CMakeLists.txt tzshell/
  rm -rf tzshell/icons; cp -r "$SHELL_SRC"/icons tzshell/   # アプリの絵(PNG。Tabler Icons、MIT)
  cmake -G Ninja -S tzshell -B tzshell/b $APPCMAKE -DWL_PREFIX="$WL/prefix"
  ninja -C tzshell/b && llvm-strip -o "$TOP/toolchain/qtshell-a64/tzshell.elf" tzshell/b/tzshell
else
  echo "共通シェルの置き場 $SHELL_SRC が見つかりません（SHELL_SRC で指定してください）。tzshell.elf は作りません"
fi
ls -l "$TOP"/toolchain/qtqml-a64/qmltest.elf "$TOP"/toolchain/qtnet-a64/qtnet.elf "$TOP"/toolchain/qtshell-a64/tzshell.elf 2>/dev/null
