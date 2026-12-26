cmake_minimum_required(VERSION 3.16)
project(tamazusa-clock CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
# include_directories(${CMAKE_CURRENT_SOURCE_DIR})
add_executable(clock main.cpp)
target_link_libraries(clock PRIVATE Qt6::Widgets)
# アラームの読み書きの試験(Qt なし)。  ./clock_test
add_executable(clock_test tests/clock_test.cpp)
option(TAMAZUSA_FB "Tamazusa linuxfb build" OFF)
if(TAMAZUSA_FB)
  target_compile_definitions(clock PRIVATE TAMAZUSA_FB)
  qt_import_plugins(clock INCLUDE Qt6::QLinuxFbIntegrationPlugin)
endif()

# Wayland(合成役 tzcomp の上の 1 枚の窓として動かす)。TAMAZUSA_WL=ON のとき、linuxfb の代わりに Qt の Wayland クライアントを組み込む
option(TAMAZUSA_WL "Tamazusa Wayland client build" OFF)
if(TAMAZUSA_WL)
  target_compile_definitions(clock PRIVATE TAMAZUSA_FB TAMAZUSA_WL)
  find_package(Qt6 REQUIRED COMPONENTS WaylandClient)
  qt_import_plugins(clock INCLUDE Qt6::QLinuxFbIntegrationPlugin Qt6::QWaylandIntegrationPlugin Qt6::QWaylandXdgShellIntegrationPlugin)   # 画面直接(linuxfb)も残す。使うほうは QT_QPA_PLATFORM で選ぶ
  set(WL_PREFIX "/tmp/wl/prefix" CACHE PATH "libwayland/xkbcommon prefix")
  target_link_libraries(clock PRIVATE Qt6::WaylandClient ${WL_PREFIX}/lib/libwayland-client.a ${WL_PREFIX}/lib/libffi.a ${WL_PREFIX}/lib/libxkbcommon.a)
endif()

# 日本語入力(Anthy)。ANTHY_BUILD(Anthy を AArch64 用に作った場所: src-util・src-main・src-worddic の下に .a がある)と
# ANTHY_SRC(anthy/input.h のある所)の両方を指定したときだけ組み込む。無ければ英数だけ(パソコンでの確認用)
set(ANTHY_BUILD "" CACHE PATH "anthy build dir (libanthyinput-unicode.a etc.)")
set(ANTHY_SRC "" CACHE PATH "anthy source dir (anthy/input.h)")
if(ANTHY_BUILD AND ANTHY_SRC)
  target_compile_definitions(clock PRIVATE TZ_IME)
  target_include_directories(clock PRIVATE ${ANTHY_SRC})
  target_link_libraries(clock PRIVATE -Wl,--start-group
    ${ANTHY_BUILD}/src-util/libanthyinput-unicode.a ${ANTHY_BUILD}/src-main/libanthy-unicode.a ${ANTHY_BUILD}/src-worddic/libanthydic-unicode.a
    -Wl,--end-group)
endif()
