# DisplaySK player, the Qt application: one C++ source for macOS (Intel, Apple silicon), Linux,
# Windows, Android, iOS and iPadOS. It shows the picture and takes touch, mouse and keys; the
# firmware's UI, Settings screen and Signal K client are the same C sources as on the board and
# on the Raspberry Pi players (players/common/core.cmake).
#
#   <Qt>/bin/qt-cmake -S players/qt -B build -DPLAYER_BOARD=linux
#
# players/<target>/build.sh sets the options for each target. Qt 6.4 or later; only Qt Core, Gui
# (and D-Bus on Linux).
cmake_minimum_required(VERSION 3.21)
project(displaysk_player_qt C CXX)
if(APPLE)
  enable_language(OBJCXX)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(IOS)
  add_compile_options(-Wno-shorten-64-to-32)   # Xcode's own default; no other target has it
endif()

set(PLAYER_CONSOLE "" CACHE STRING "Linux: back-ends for the text console, built in as well: drm;fbdev")
include(${CMAKE_CURRENT_LIST_DIR}/../common/core.cmake)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui)
if(APPLE AND NOT IOS AND TARGET WrapOpenGL::WrapOpenGL)
  # Qt 6.8 still links AGL, which the macOS 26 SDK no longer has and nothing here uses
  get_target_property(_gl WrapOpenGL::WrapOpenGL INTERFACE_LINK_LIBRARIES)
  list(FILTER _gl EXCLUDE REGEX "AGL")
  set_target_properties(WrapOpenGL::WrapOpenGL PROPERTIES INTERFACE_LINK_LIBRARIES "${_gl}")
endif()

qt_add_executable(displaysk-player src/main.cpp src/panel.cpp src/panel.h src/panel_window.cpp src/panel_window.h src/platform.h)
set_target_properties(displaysk-player PROPERTIES AUTOMOC ON)
player_add_core(displaysk-player qt)
player_add_console(displaysk-player "${PLAYER_CONSOLE}")
target_compile_definitions(displaysk-player PRIVATE PLAYER_HAS_QT)
target_link_libraries(displaysk-player PRIVATE Qt6::Core Qt6::Gui)
set(ASSETS ${CMAKE_CURRENT_LIST_DIR}/assets)

if(ANDROID)
  target_sources(displaysk-player PRIVATE src/platform_android.cpp)
  string(REPLACE "." ";" _v ${PLAYER_VERSION})
  list(GET _v 0 _a)
  list(GET _v 1 _b)
  list(GET _v 2 _c)
  math(EXPR _code "${_a} * 10000 + ${_b} * 100 + ${_c}")
  set_target_properties(displaysk-player PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR}/android
    QT_ANDROID_MIN_SDK_VERSION 28
    QT_ANDROID_TARGET_SDK_VERSION 35
    QT_ANDROID_VERSION_NAME ${PLAYER_VERSION}
    QT_ANDROID_VERSION_CODE ${_code})
elseif(IOS)
  target_sources(displaysk-player PRIVATE src/platform_apple.mm ios/Assets.xcassets)
  set_source_files_properties(ios/Assets.xcassets PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  target_link_libraries(displaysk-player PRIVATE "-framework UIKit")
  set_target_properties(displaysk-player PROPERTIES
    OUTPUT_NAME "DisplaySK"
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_LIST_DIR}/ios/Info.plist.in
    MACOSX_BUNDLE_GUI_IDENTIFIER org.openfairwind.displaysk.player
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PLAYER_VERSION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PLAYER_VERSION}
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER org.openfairwind.displaysk.player
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"          # iPhone and iPad
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon)
elseif(APPLE)
  target_sources(displaysk-player PRIVATE src/platform_apple.mm ${ASSETS}/displaysk.icns)
  set_source_files_properties(${ASSETS}/displaysk.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  target_link_libraries(displaysk-player PRIVATE "-framework Foundation")
  set_target_properties(displaysk-player PROPERTIES
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_LIST_DIR}/macos/Info.plist.in
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PLAYER_VERSION})
elseif(WIN32)
  # a console program, as before: its window shows the log
  target_sources(displaysk-player PRIVATE src/platform_windows.cpp assets/displaysk.rc)
else()
  target_sources(displaysk-player PRIVATE src/platform_linux.cpp)
  find_package(Qt6 6.4 REQUIRED COMPONENTS DBus)
  target_link_libraries(displaysk-player PRIVATE Qt6::DBus)
endif()

if(NOT ANDROID AND NOT IOS)
  install(TARGETS displaysk-player RUNTIME DESTINATION bin BUNDLE DESTINATION .)
endif()
