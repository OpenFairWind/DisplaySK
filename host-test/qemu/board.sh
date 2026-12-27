#!/bin/sh
# What only a board does, on the emulated one (see run.sh):
#   board.sh <player.py> <out dir> <host:port of demo/run.sh>
# The touchscreen and the keyboard pulled out and plugged back in, the mouse, and a restart, after which the saved
# server and display id are used again and touch works. player.py fails when the firmware
# crashes or restarts by itself, and checks the heap at the end.
set -u
BIN=$1; OUT=$2; SERVER=$3
mkdir -p "$OUT"
API="http://$SERVER/signalk/v1/api/vessels/self"
put() { curl -s -X PUT -H 'Content-Type: application/json' -d "{\"value\":$2}" "$API/$1" > /dev/null; }
page() { curl -s "$API/displays/board/page/value"; }
fail() { echo "FAIL: $1"; tail -40 "$OUT/player.log"; exit 1; }
{
  echo 'wait 8000'
  echo 'tap 480 33';  echo 'wait 1500'; echo "snap $OUT/lights.ppm"          # page 1
  echo 'unplug 0';    echo 'wait 500'
  echo 'tap 1120 33'; echo 'wait 1500'; echo "snap $OUT/unplugged.ppm"       # no touchscreen: nothing
  echo 'unplug 0';    echo 'wait 500'
  echo 'tap 800 33';  echo 'wait 1500'; echo "snap $OUT/power.ppm"           # page 2
  echo 'unplug 2';    echo 'wait 500';  echo 'unplug 2'; echo 'wait 500'
  echo 'key 19';      echo 'wait 1500'; echo "snap $OUT/hydraulics.ppm"      # page 3, by keyboard
  echo 'mouse 40 40 0'; echo 'wait 500'; echo "snap $OUT/mouse.ppm"          # the cursor
  echo 'restart';     echo 'wait 8000'
  echo 'tap 160 33';  echo 'wait 1500'; echo "snap $OUT/overview.ppm"        # page 0
  echo quit
} > "$OUT/script"
put displays/board/page 0
"$BIN" --server "$SERVER" --id board --data-dir "$OUT/data" --test-stdin yes < "$OUT/script" > "$OUT/player.log" 2>&1 || fail "exit status $?"
[ "$(grep -c 'new layout: 4 pages, 54 widgets' "$OUT/player.log")" = 2 ] || fail "the layout must arrive before and after the restart"
[ "$(grep -c 'display id "board" (saved on this display)' "$OUT/player.log")" = 2 ] || fail "the display id was not kept"
[ "$(grep -c 'touch: HID iface 0: touch tip switch' "$OUT/player.log")" = 3 ] || fail "the touchscreen must be found three times"
[ "$(grep -c 'touch: HID iface 2: keyboard' "$OUT/player.log")" = 3 ] || fail "the keyboard must be found three times"
[ "$(page)" = 0 ] || fail "the last tap did not open the first page: $(page)"
cmp -s "$OUT/hydraulics.ppm" "$OUT/mouse.ppm" && fail "no mouse cursor"
python3 - "$OUT" <<'PY' || fail "the wrong tab is marked"
import sys
def tab(name):                                   # the line under the current tab is blue
    b = open('%s/%s.ppm' % (sys.argv[1], name), 'rb').read()[-1280 * 720 * 3:]
    return [i for i in range(4) if any(b[(y * 1280 + 160 + 320 * i) * 3 + 2] > 200 and b[(y * 1280 + 160 + 320 * i) * 3] < 60 for y in range(48, 62))]
got = [tab(n) for n in ('lights', 'unplugged', 'power', 'hydraulics', 'overview')]
print('tabs', got)
sys.exit(got != [[1], [1], [2], [3], [0]])
PY
echo "board OK"
