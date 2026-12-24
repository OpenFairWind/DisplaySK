#!/bin/sh
# DisplaySK player for Windows 11 (and 10) x86_64, the Qt application (players/qt), cross-built
# with MinGW-w64 in a Fedora container (needs Docker) -> build/dist/displaysk-player.exe with its DLLs.
# To build on Windows itself, see README.md (MSYS2); the releases are built that way.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
docker build -q -t displaysk-build:windows-qt -f "$ROOT/players/common/docker/Dockerfile.windows" "$ROOT/players/common/docker" >/dev/null
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$ROOT:/src" displaysk-build:windows-qt sh -c '
  set -e
  B=/src/players/windows/build
  EXTRA=""
  [ -d /src/host-test/sim/.build/lvgl/src ] && EXTRA="-DLVGL_DIR=/src/host-test/sim/.build/lvgl -DCJSON_DIR=/src/host-test/sim/.build/cJSON"
  mingw64-cmake -S /src/players/qt -B $B -G Ninja $EXTRA -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DPLAYER_BOARD=windows -DPLAYER_DEFAULT_TURN_WINDOW=1
  cmake --build $B --parallel
  sh /src/players/windows/dist.sh $B/displaysk-player.exe $B/dist /usr/x86_64-w64-mingw32/sys-root/mingw x86_64-w64-mingw32-objdump'
echo "built: $HERE/build/dist/displaysk-player.exe"
