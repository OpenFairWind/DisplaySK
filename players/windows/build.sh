#!/bin/sh
# DisplaySK player for Windows 10/11 (x86_64), cross-built with MinGW-w64 in a
# Debian container (needs Docker): -> build/displaysk-player.exe, one static file.
# To build on Windows itself, see README.md (MSYS2).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
docker build -q -t displaysk-build:windows -f "$ROOT/players/common/docker/Dockerfile.windows" "$ROOT/players/common/docker" >/dev/null
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$ROOT:/src" displaysk-build:windows sh -c '
  set -e
  EXTRA=""
  [ -d /src/host-test/sim/.build/lvgl/src ] && EXTRA="-DLVGL_DIR=/src/host-test/sim/.build/lvgl -DCJSON_DIR=/src/host-test/sim/.build/cJSON"
  cmake -S /src/players/common -B /src/players/windows/build -G Ninja $EXTRA \
    -DCMAKE_TOOLCHAIN_FILE=/src/players/common/docker/mingw-w64-x86_64.cmake \
    -DPLAYER_BOARD=windows -DPLAYER_BACKENDS=sdl -DPLAYER_BUNDLE_SDL=ON -DPLAYER_DEFAULT_TURN_WINDOW=1
  cmake --build /src/players/windows/build --parallel'
echo "built: $HERE/build/displaysk-player.exe"
