#!/bin/sh
# Build a Linux player in a Debian bookworm container (= Raspberry Pi OS bookworm).
#   docker-build.sh <arm64|armhf|amd64> <build dir, relative to the repository> [cmake -D options]
set -e
PLAYERS=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$PLAYERS/.." && pwd)
ARCH=$1; BDIR=$2; shift 2
case "$ARCH" in
  arm64) PLAT=linux/arm64 ;; armhf) PLAT=linux/arm/v7 ;; amd64) PLAT=linux/amd64 ;;
  *) echo "arch: arm64, armhf or amd64"; exit 2 ;;
esac
docker build -q --platform "$PLAT" -t "displaysk-build:$ARCH" -f "$PLAYERS/common/docker/Dockerfile.linux" "$PLAYERS/common/docker" >/dev/null
docker run --rm --platform "$PLAT" -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$ROOT:/src" "displaysk-build:$ARCH" sh -c '
  set -e
  B=/src/$0; shift
  EXTRA=""
  [ -d /src/host-test/sim/.build/lvgl/src ] && EXTRA="-DLVGL_DIR=/src/host-test/sim/.build/lvgl -DCJSON_DIR=/src/host-test/sim/.build/cJSON"
  cmake -S /src/players/common -B "$B" -G Ninja $EXTRA "$@"
  cmake --build "$B" --parallel
  echo "built: $B/displaysk-player"' "$BDIR" "$@"
