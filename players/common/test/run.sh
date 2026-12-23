#!/bin/sh
# Host tests of the players' pure parts (Linux; elsewhere: ./run.sh --docker).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
if [ "$1" = "--docker" ]; then
  docker build -q --platform linux/arm64 -t displaysk-build:arm64 -f "$HERE/../docker/Dockerfile.linux" "$HERE/../docker" >/dev/null
  exec docker run --rm --platform linux/arm64 -v "$ROOT:/src:ro" displaysk-build:arm64 sh /src/players/common/test/run.sh
fi
if [ "$(uname -s)" != Linux ]; then
  echo "these tests need Linux headers (linux/input.h): run $0 --docker" >&2
  exit 2
fi
C=$HERE/..
OUT=${TMPDIR:-/tmp}/dsk-test-player
gcc -Wall -Wextra -Wno-unused-parameter -I"$C/src" -I"$C/shim/include" -I"$ROOT/firmware/main" \
  "$HERE/test_player.c" "$C/src/nm_parse.c" "$C/src/evdev_keys.c" "$C/src/player_config.c" "$ROOT/firmware/main/hid_boot.c" "$ROOT/firmware/main/sk_url.c" -o "$OUT"
"$OUT"
