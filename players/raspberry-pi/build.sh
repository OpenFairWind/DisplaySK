#!/bin/sh
# DisplaySK player for Raspberry Pi 4 and 5 (Raspberry Pi OS bookworm, 64-bit):
# full screen from the console (DRM/KMS) or on the desktop (SDL), one or two HDMI
# outputs (mirrored, or one DisplaySK each).
#   On the Pi:   sudo apt install build-essential cmake ninja-build pkg-config libdrm-dev libsdl2-dev git
#                ./build.sh                 -> build/displaysk-player
#   Elsewhere:   ./build.sh --docker        (linux/arm64 container)
. "$(dirname "$0")/../common/build-common.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
OPTS="-DPLAYER_BOARD=raspberry-pi -DPLAYER_BACKENDS=drm;sdl;fbdev -DPLAYER_DEFAULT_NET=auto -DPLAYER_DEFAULT_FULLSCREEN=1"
if [ "$1" = "--docker" ]; then
  sh "$PLAYERS/common/docker-build.sh" arm64 players/raspberry-pi/build-arm64 $OPTS
else
  build_player "$HERE/build" $OPTS
fi
