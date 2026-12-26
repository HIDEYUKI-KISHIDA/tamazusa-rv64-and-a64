cmake_minimum_required(VERSION 3.16)
project(tamazusa-dialer CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
# include_directories(${CMAKE_CURRENT_SOURCE_DIR})
add_executable(dialer main.cpp)
target_link_libraries(dialer PRIVATE Qt6::Widgets)
option(TAMAZUSA_FB "Tamazusa linuxfb build" OFF)
if(TAMAZUSA_FB)
  target_compile_definitions(dialer PRIVATE TAMAZUSA_FB)
  qt_import_plugins(dialer INCLUDE Qt6::QLinuxFbIntegrationPlugin)
endif()

# Wayland(合成役 tzcomp の上の 1 枚の窓として動かす)。TAMAZUSA_WL=ON のとき、linuxfb の代わりに Qt の Wayland クライアントを組み込む
option(TAMAZUSA_WL "Tamazusa Wayland client build" OFF)
if(TAMAZUSA_WL)
  target_compile_definitions(dialer PRIVATE TAMAZUSA_FB TAMAZUSA_WL)
  find_package(Qt6 REQUIRED COMPONENTS WaylandClient)
  qt_import_plugins(dialer INCLUDE Qt6::QLinuxFbIntegrationPlugin Qt6::QWaylandIntegrationPlugin Qt6::QWaylandXdgShellIntegrationPlugin)   # 画面直接(linuxfb)も残す。使うほうは QT_QPA_PLATFORM で選ぶ
  set(WL_PREFIX "/tmp/wl/prefix" CACHE PATH "libwayland/xkbcommon prefix")
  target_link_libraries(dialer PRIVATE Qt6::WaylandClient ${WL_PREFIX}/lib/libwayland-client.a ${WL_PREFIX}/lib/libffi.a ${WL_PREFIX}/lib/libxkbcommon.a)
endif()

