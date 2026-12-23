#!/bin/sh
# DisplaySK player for Linux PCs (x86_64 or arm64), the Qt application (players/qt): a window on
# the desktop, or the whole screen from a text console (DRM/KMS, or the framebuffer).
#   ./build.sh                          native build -> build/displaysk-player
#   ./build.sh --docker [arm64|amd64]   build in a Debian bookworm container -> build-<arch>/
# Native build needs a C++ compiler, cmake, ninja, pkg-config, Qt 6.4 or later and libdrm:
#   Debian/Ubuntu: sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev libgl-dev libdrm-dev
#   Fedora:        sudo dnf install gcc-c++ cmake ninja-build pkgconf qt6-qtbase-devel libdrm-devel
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OPTS="-DPLAYER_BOARD=linux -DPLAYER_CONSOLE=drm;fbdev -DPLAYER_DEFAULT_TURN_WINDOW=1"
if [ "$1" = "--docker" ]; then
  ARCH=${2:-$(uname -m | sed -e s/x86_64/amd64/ -e s/aarch64/arm64/)}
  PLAYER_SOURCE=players/qt sh "$HERE/../common/docker-build.sh" "$ARCH" "players/linux/build-$ARCH" $OPTS
else
  . "$HERE/../qt/build-qt.sh"
  # the distribution's own Qt (plain cmake finds it), or the kit in QT_ROOT_DIR
  C=cmake
  [ -n "$QT_ROOT_DIR" ] && C=$QT_ROOT_DIR/bin/qt-cmake
  build_qt "$C" "$HERE/build" -G Ninja -DCMAKE_BUILD_TYPE=Release $OPTS
  cmake --build "$HERE/build" --parallel
  echo "built: $HERE/build/displaysk-player"
fi
