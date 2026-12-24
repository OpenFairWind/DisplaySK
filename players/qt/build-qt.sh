# Shared by the build.sh of every Qt player: find Qt, configure and build players/qt.
#   . build-qt.sh;  QT=$(find_qt macos);  build_qt <qt-cmake> <build dir> [cmake -D options ...]
# Qt: $QT_ROOT_DIR (the kit's own folder, for example ~/Qt/6.8.3/macos), else the newest
# ~/Qt/6.x/<kit>, else (desktop kits) qt-cmake or qt6 in the PATH. QT_ROOT_DIR is also what
# the install-qt-action of the CI sets.
# Reuses the LVGL and cJSON trees of the host simulator (host-test/sim/.build) when they are there.
set -e
PLAYERS=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$PLAYERS/.." && pwd)

find_qt() {   # find_qt <kit>: prints the kit's folder
  if [ -n "$QT_ROOT_DIR" ] && [ -x "$QT_ROOT_DIR/bin/qt-cmake" ]; then echo "$QT_ROOT_DIR"; return; fi
  for q in $(ls -d "$HOME"/Qt/6.*/"$1" 2>/dev/null | sort -t. -k2,2n -k3,3n -r); do
    [ -x "$q/bin/qt-cmake" ] && { echo "$q"; return; }
  done
  case "$1" in macos|gcc_64|linux_gcc_arm64)
    for c in qt-cmake qt-cmake6; do
      q=$(command -v $c 2>/dev/null) && { (cd "$(dirname "$q")/.." && pwd); return; }
    done
    [ -x /usr/lib/qt6/bin/qt-cmake ] && { echo /usr/lib/qt6; return; } ;;
  esac
  echo "Qt 6 for $1 not found: install it (https://www.qt.io/download-open-source, or aqtinstall) or set QT_ROOT_DIR" >&2
  exit 1
}

build_qt() {
  QTC=$1; BDIR=$2; shift 2
  EXTRA=""
  [ -d "$ROOT/host-test/sim/.build/lvgl/src" ] && EXTRA="-DLVGL_DIR=$ROOT/host-test/sim/.build/lvgl"
  [ -f "$ROOT/host-test/sim/.build/cJSON/cJSON.c" ] && EXTRA="$EXTRA -DCJSON_DIR=$ROOT/host-test/sim/.build/cJSON"
  "$QTC" -S "$PLAYERS/qt" -B "$BDIR" $EXTRA "$@"
}
