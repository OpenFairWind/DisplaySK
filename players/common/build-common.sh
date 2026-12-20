# Shared by players/*/build.sh: configure and build players/common with CMake.
#   build_player <build dir> [cmake -D options ...]
# Reuses the LVGL and cJSON trees of the host simulator (host-test/sim/.build)
# when they are there; otherwise CMake downloads LVGL v9.6.0 and cJSON v1.7.19.
set -e
PLAYERS=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$PLAYERS/.." && pwd)
build_player() {
  B=$1; shift
  EXTRA=""
  [ -d "$ROOT/host-test/sim/.build/lvgl/src" ] && EXTRA="-DLVGL_DIR=$ROOT/host-test/sim/.build/lvgl"
  [ -f "$ROOT/host-test/sim/.build/cJSON/cJSON.c" ] && EXTRA="$EXTRA -DCJSON_DIR=$ROOT/host-test/sim/.build/cJSON"
  GEN=""
  command -v ninja >/dev/null 2>&1 && GEN="-G Ninja"
  cmake -S "$PLAYERS/common" -B "$B" $GEN $EXTRA "$@"
  cmake --build "$B" --parallel
  echo "built: $B/displaysk-player"
}
