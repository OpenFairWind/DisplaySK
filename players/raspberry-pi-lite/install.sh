#!/bin/sh
# Install the player as a service that starts full screen on HDMI at boot.
#   sudo ./install.sh            (after ./build.sh)
HERE=$(cd "$(dirname "$0")" && pwd)
exec sh "$HERE/../common/install-linux.sh" "${1:-$HERE/build/displaysk-player}" "${2:-$HERE/displaysk-player.conf}"
