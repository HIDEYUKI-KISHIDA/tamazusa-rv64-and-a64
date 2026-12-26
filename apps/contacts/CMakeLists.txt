cmake_minimum_required(VERSION 3.16)
project(tamazusa-contacts CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_library(vcard STATIC vcard.cpp)
add_executable(contacts main.cpp)
target_link_libraries(contacts PRIVATE vcard Qt6::Widgets)
# vCard の読み書きだけの試験(Qt なし)。  ./vcard_test samples
add_executable(vcard_test vcard.cpp tests/vcard_test.cpp)
# Tamazusa(linuxfb・静的 Qt)用: -DTAMAZUSA_FB=ON で、フォント読み込み・全画面・試験用の出力が入る
option(TAMAZUSA_FB "Tamazusa linuxfb build" OFF)
if(TAMAZUSA_FB)
  target_compile_definitions(contacts PRIVATE TAMAZUSA_FB)
  qt_import_plugins(contacts INCLUDE Qt6::QLinuxFbIntegrationPlugin)
endif()

# Wayland(合成役 tzcomp の上の 1 枚の窓として動かす)。TAMAZUSA_WL=ON のとき、linuxfb のほかに Qt の Wayland クライアントを組み込む
option(TAMAZUSA_WL "Tamazusa Wayland client build" OFF)
if(TAMAZUSA_WL)
  find_package(Qt6 REQUIRED COMPONENTS WaylandClient)
  qt_import_plugins(contacts INCLUDE Qt6::QLinuxFbIntegrationPlugin Qt6::QWaylandIntegrationPlugin Qt6::QWaylandXdgShellIntegrationPlugin)   # 使うほうは QT_QPA_PLATFORM で選ぶ
  set(WL_PREFIX "/tmp/wl/prefix" CACHE PATH "libwayland/xkbcommon prefix")
  target_link_libraries(contacts PRIVATE Qt6::WaylandClient ${WL_PREFIX}/lib/libwayland-client.a ${WL_PREFIX}/lib/libffi.a ${WL_PREFIX}/lib/libxkbcommon.a)
endif()
