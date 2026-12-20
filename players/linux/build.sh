#!/bin/sh
# DisplaySK player for Linux PCs (x86_64 or arm64): a window on the desktop (SDL),
# or the whole screen from a text console (DRM/KMS, or the framebuffer).
#   ./build.sh                     native build -> build/displaysk-player
#   ./build.sh --docker [arm64|amd64]   build in a Debian bookworm container
# Native build needs: cmake, a C compiler, pkg-config, libsdl2-dev, libdrm-dev
#   Debian/Ubuntu: sudo apt install build-essential cmake ninja-build pkg-config libsdl2-dev libdrm-dev
#   Fedora:        sudo dnf install gcc cmake ninja-build pkgconf SDL2-devel libdrm-devel
. "$(dirname "$0")/../common/build-common.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
OPTS="-DPLAYER_BOARD=linux -DPLAYER_BACKENDS=sdl;drm;fbdev -DPLAYER_DEFAULT_TURN_WINDOW=1"
if [ "$1" = "--docker" ]; then
  ARCH=${2:-$(uname -m | sed -e s/x86_64/amd64/ -e s/aarch64/arm64/)}
  sh "$PLAYERS/common/docker-build.sh" "$ARCH" "players/linux/build-$ARCH" $OPTS
else
  build_player "$HERE/build" $OPTS
fi
