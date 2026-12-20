#!/bin/sh
# DisplaySK player for Raspberry Pi Zero 2 W and Raspberry Pi 3 on Raspberry Pi OS
# Lite (bookworm), no window manager: draws on the HDMI output (DRM/KMS), reads
# touch, mouse and keyboard from /dev/input, Wi-Fi through NetworkManager.
#   On the Pi:   sudo apt install build-essential cmake ninja-build pkg-config libdrm-dev git
#                ./build.sh                       -> build/displaysk-player
#   Elsewhere:   ./build.sh --docker [arm64|armhf]  (64-bit or 32-bit Raspberry Pi OS)
. "$(dirname "$0")/../common/build-common.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
OPTS="-DPLAYER_BOARD=raspberry-pi-lite -DPLAYER_BACKENDS=drm;fbdev -DPLAYER_DEFAULT_NET=networkmanager"
if [ "$1" = "--docker" ]; then
  sh "$PLAYERS/common/docker-build.sh" "${2:-arm64}" "players/raspberry-pi-lite/build-${2:-arm64}" $OPTS
else
  build_player "$HERE/build" $OPTS
fi
