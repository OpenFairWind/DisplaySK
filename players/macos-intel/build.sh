#!/bin/sh
# DisplaySK player for macOS on Intel (x86_64).
#   ./build.sh            -> build/displaysk-player and build/DisplaySK Player.app
# Needs Xcode command line tools and CMake (brew install cmake ninja).
# SDL2 is built from source and linked statically, so the app runs on any Mac
# with macOS 11 or later without Homebrew. It builds on an Apple-silicon Mac too (and runs there under Rosetta).
. "$(dirname "$0")/../common/build-common.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
build_player "$HERE/build" -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  -DPLAYER_BOARD=macos-intel -DPLAYER_BACKENDS=sdl -DPLAYER_BUNDLE_SDL=ON -DPLAYER_DEFAULT_TURN_WINDOW=1
sh "$PLAYERS/common/macos-app.sh" "$HERE/build/displaysk-player" "$HERE/build"
