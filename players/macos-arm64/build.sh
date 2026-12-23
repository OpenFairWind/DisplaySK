#!/bin/sh
# DisplaySK player for macOS on Apple silicon (arm64), the Qt application (players/qt).
#   ./build.sh            -> build/DisplaySK Player.app, and build/displaysk-player to start it from a terminal
# Needs the Xcode command line tools, CMake and Ninja (brew install cmake ninja) and Qt 6.8 for
# macOS (~/Qt/6.8.3/macos, or QT_ROOT_DIR). Qt goes into the app: it runs on any Mac with macOS 12 or later.
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../qt/build-qt.sh"
. "$HERE/../qt/build-macos.sh"
build_macos arm64 macos-arm64
