#!/usr/bin/env bash
# build_wayland_a64.sh — Qt の Wayland クライアント(QtWayland 6.4.2)と、その下の部品(libffi・libwayland・libxkbcommon)を
#   AArch64 musl 用に静的に作る(案)。 build_qt_a64.sh で qtbase(WORK/qt-a64)を作ったあとに実行する。
#   ソースの入手: wayland は gitlab.freedesktop.org に届かないことがあるので、Ubuntu のソースパッケージ(apt-get source)を使う。
#   前提(Ubuntu): meson ninja bison pkg-config libwayland-bin wayland-protocols qt6-wayland-dev-tools、/etc/apt の deb-src を有効に。
#   できるもの: $WL/prefix/{lib,include}(libffi.a libwayland-client.a libwayland-server.a libxkbcommon.a)、$WORK/qt-a64 に QtWayland
#   自設計の点: Qt の cmake に Wayland の探し役が無いので、FindWayland.cmake・FindWaylandScanner.cmake を $WL/cmake に自作して渡す。
set -eu
WORK="${WORK:-/tmp/qtb}"; WL="${WL:-/tmp/wl}"
CC="$WORK/bin/a64-clang"; AR=/usr/bin/llvm-ar; RANLIB=/usr/bin/llvm-ranlib
mkdir -p "$WL/src" "$WL/prefix" "$WL/cmake"; cd "$WL/src"
[ -f wayland_1.22.0.orig.tar.gz ] || apt-get source --download-only wayland libxkbcommon qt6-wayland
[ -f libffi.tgz ] || curl -sL -o libffi.tgz https://github.com/libffi/libffi/releases/download/v3.4.4/libffi-3.4.4.tar.gz
cat > "$WL/cross.txt" <<X
[binaries]
c = '$CC'
ar = '$AR'
strip = '/usr/bin/llvm-strip'
pkgconfig = '/usr/bin/pkg-config'
[built-in options]
pkg_config_path = ['$WL/prefix/lib/pkgconfig']
[host_machine]
system = 'linux'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
X
if [ ! -f "$WL/prefix/lib/libffi.a" ]; then
  tar xf libffi.tgz; ( cd libffi-3.4.4
  CC=$CC AR=$AR RANLIB=$RANLIB ./configure --host=aarch64-linux-musl --prefix="$WL/prefix" --disable-shared --enable-static --disable-docs --disable-exec-static-tramp CFLAGS="-O2 -fPIC" >/dev/null
  make -j4 >/dev/null && make install >/dev/null ); fi
if [ ! -f "$WL/prefix/lib/libwayland-server.a" ]; then
  tar xf wayland_1.22.0.orig.tar.gz
  meson setup "$WL/bw" wayland-1.22.0 --cross-file "$WL/cross.txt" --prefix="$WL/prefix" --default-library=static -Dscanner=false -Dtests=false -Ddocumentation=false -Ddtd_validation=false >/dev/null
  ninja -C "$WL/bw" install >/dev/null; fi
if [ ! -f "$WL/prefix/lib/libxkbcommon.a" ]; then
  tar xf libxkbcommon_1.6.0.orig.tar.xz
  meson setup "$WL/bx" libxkbcommon-1.6.0 --cross-file "$WL/cross.txt" --prefix="$WL/prefix" --default-library=static -Denable-x11=false -Denable-wayland=false -Denable-docs=false -Denable-tools=false -Denable-xkbregistry=false >/dev/null
  ninja -C "$WL/bx" install >/dev/null; fi
cat > "$WL/cmake/FindWayland.cmake" <<'X'
set(P $ENV{WL_PREFIX})
foreach(c Client Server Cursor Egl)
  string(TOLOWER ${c} l)
  if(NOT TARGET Wayland::${c})
    add_library(Wayland::${c} STATIC IMPORTED GLOBAL)
    set_target_properties(Wayland::${c} PROPERTIES IMPORTED_LOCATION ${P}/lib/libwayland-${l}.a
      INTERFACE_INCLUDE_DIRECTORIES ${P}/include INTERFACE_LINK_LIBRARIES "${P}/lib/libffi.a")
  endif()
endforeach()
set(Wayland_FOUND TRUE)
set(Wayland_VERSION 1.22.0)
X
cat > "$WL/cmake/FindWaylandScanner.cmake" <<'X'
if(NOT TARGET Wayland::Scanner)
add_executable(Wayland::Scanner IMPORTED GLOBAL)
set_target_properties(Wayland::Scanner PROPERTIES IMPORTED_LOCATION /usr/bin/wayland-scanner)
endif()
set(WaylandScanner_FOUND TRUE)
set(WaylandScanner_EXECUTABLE /usr/bin/wayland-scanner)
X
if [ ! -f "$WORK/qt-a64/lib/libQt6WaylandClient.a" ]; then
  tar xf qt6-wayland_6.4.2.orig.tar.xz
  WL_PREFIX="$WL/prefix" "$WORK/qt-a64/bin/qt-cmake" -G Ninja -S qtwayland-everywhere-src-6.4.2 -B "$WL/bq" -DCMAKE_MODULE_PATH="$WL/cmake" \
    -DCMAKE_PREFIX_PATH="$WL/prefix;$WORK/qt-a64" -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release -DFEATURE_wayland_server=OFF >/dev/null
  ninja -C "$WL/bq" >/dev/null && ninja -C "$WL/bq" install >/dev/null; fi
ls -l "$WORK/qt-a64/lib/libQt6WaylandClient.a" "$WL/prefix/lib/"*.a
