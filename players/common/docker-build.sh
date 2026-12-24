#!/bin/sh
# Build a Linux player in a Debian bookworm container (= Raspberry Pi OS bookworm).
#   docker-build.sh <arm64|armhf|amd64> <build dir, relative to the repository> [cmake -D options]
set -e
PLAYERS=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$PLAYERS/.." && pwd)
ARCH=$1; BDIR=$2; shift 2
DOCKERFILE=Dockerfile.linux; IMAGE=displaysk-build:$ARCH
case "$ARCH" in
  arm64) PLAT=linux/arm64 ;; amd64) PLAT=linux/amd64 ;;
  armhf)   # cross-compiled in a native container (no emulation): DRM and fbdev only, no SDL
    PLAT=; DOCKERFILE=Dockerfile.armhf; IMAGE=displaysk-build:armhf-cross
    set -- "$@" -DCMAKE_TOOLCHAIN_FILE=/src/players/common/docker/arm-linux-gnueabihf.cmake ;;
  *) echo "arch: arm64, armhf or amd64"; exit 2 ;;
esac
docker build -q ${PLAT:+--platform "$PLAT"} -t "$IMAGE" -f "$PLAYERS/common/docker/$DOCKERFILE" "$PLAYERS/common/docker" >/dev/null
docker run --rm -e PLAYER_SOURCE="${PLAYER_SOURCE:-players/common}" ${PLAT:+--platform "$PLAT"} -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$ROOT:/src" "$IMAGE" sh -c '
  set -e
  B=/src/$0   # sh -c: $0 is the build dir, "$@" the CMake options
  EXTRA=""
  [ -d /src/host-test/sim/.build/lvgl/src ] && EXTRA="-DLVGL_DIR=/src/host-test/sim/.build/lvgl -DCJSON_DIR=/src/host-test/sim/.build/cJSON"
  cmake -S "/src/$PLAYER_SOURCE" -B "$B" -G Ninja $EXTRA "$@"
  cmake --build "$B" --parallel
  echo "built: $B/displaysk-player"' "$BDIR" "$@"
