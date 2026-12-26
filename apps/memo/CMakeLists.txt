cmake_minimum_required(VERSION 3.16)
project(tamazusa-memo CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_executable(memo main.cpp)
target_link_libraries(memo PRIVATE Qt6::Widgets)
# 文字コード判定の試験(Qt なし)。  ./enc_test
add_executable(enc_test tests/enc_test.cpp)
# Tamazusa(linuxfb・静的 Qt)用: -DTAMAZUSA_FB=ON で、フォント読み込み・全画面・試験用の出力が入る
option(TAMAZUSA_FB "Tamazusa linuxfb build" OFF)
if(TAMAZUSA_FB)
  target_compile_definitions(memo PRIVATE TAMAZUSA_FB)
  qt_import_plugins(memo INCLUDE Qt6::QLinuxFbIntegrationPlugin)
endif()

# 日本語入力(Anthy)。ANTHY_BUILD(Anthy を AArch64 用に作った場所: src-util・src-main・src-worddic の下に .a がある)と
# ANTHY_SRC(anthy/input.h のある所)の両方を指定したときだけ組み込む。無ければ英数だけ(パソコンでの確認用)
set(ANTHY_BUILD "" CACHE PATH "anthy build dir (libanthyinput-unicode.a etc.)")
set(ANTHY_SRC "" CACHE PATH "anthy source dir (anthy/input.h)")
if(ANTHY_BUILD AND ANTHY_SRC)
  target_compile_definitions(memo PRIVATE TZ_IME)
  target_include_directories(memo PRIVATE ${ANTHY_SRC})
  target_link_libraries(memo PRIVATE -Wl,--start-group
    ${ANTHY_BUILD}/src-util/libanthyinput-unicode.a ${ANTHY_BUILD}/src-main/libanthy-unicode.a ${ANTHY_BUILD}/src-worddic/libanthydic-unicode.a
    -Wl,--end-group)
endif()

# Wayland(合成役 tzcomp の上の 1 枚の窓として動かす)。TAMAZUSA_WL=ON のとき、linuxfb のほかに Qt の Wayland クライアントを組み込む
option(TAMAZUSA_WL "Tamazusa Wayland client build" OFF)
if(TAMAZUSA_WL)
  find_package(Qt6 REQUIRED COMPONENTS WaylandClient)
  qt_import_plugins(memo INCLUDE Qt6::QLinuxFbIntegrationPlugin Qt6::QWaylandIntegrationPlugin Qt6::QWaylandXdgShellIntegrationPlugin)   # 使うほうは QT_QPA_PLATFORM で選ぶ
  set(WL_PREFIX "/tmp/wl/prefix" CACHE PATH "libwayland/xkbcommon prefix")
  target_link_libraries(memo PRIVATE Qt6::WaylandClient ${WL_PREFIX}/lib/libwayland-client.a ${WL_PREFIX}/lib/libffi.a ${WL_PREFIX}/lib/libxkbcommon.a)
endif()
