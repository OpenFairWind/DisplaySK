#!/bin/sh
# The drawn widgets on a built player, headless, against a TEST Signal K server with the
# plugin and signalk-plugin/test-e2e/boat.js running for the display id "inst":
#   instruments.sh <player binary> <out dir> <host:port>
# Goes through the five pages, taps Eco on the CHARGER select (boat.js is the charger: the
# mode must change on the server), starts the timer, and checks what the player logged.
# Restart boat.js between runs: it starts with the charger on. Snapshots (.ppm) of every page are left in <out dir>.
set -u
BIN=$1; OUT=$2; SERVER=$3
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
command -v cygpath >/dev/null 2>&1 && OUT=$(cygpath -m "$OUT")
LOG="$OUT/player.log"
API="http://${API_SERVER:-$SERVER}/signalk/v1/api/vessels/self"   # API_SERVER: the server as this shell sees it (containers)
curl -s -X PUT -H 'Content-Type: application/json' -d '{"value":0}' "$API/displays/inst/page" >/dev/null   # the plugin remembers the page
cat > "$OUT/script" <<EOF
wait 9000
snap $OUT/wind.ppm
key 19
wait 1200
snap $OUT/nav.ppm
key 19
wait 1200
snap $OUT/trim.ppm
key 19
wait 1200
snap $OUT/power.ppm
tap 1158 625
wait 1500
snap $OUT/power_eco.ppm
key 19
wait 1200
tap 128 631
wait 2500
snap $OUT/start.ppm
quit
EOF
SDL_VIDEODRIVER=dummy ${RUN:-} "$BIN" --backend sdl --server "$SERVER" --id inst --data-dir "$OUT/data" \
  --test-stdin yes < "$OUT/script" > "$LOG" 2>&1 &
PID=$!
i=0
while kill -0 $PID 2>/dev/null; do
  i=$((i + 1))
  if [ $i -gt 90 ]; then kill $PID; echo "FAIL: the player did not quit within 90 s"; tail -30 "$LOG"; exit 1; fi
  sleep 1
done
wait $PID; RC=$?
fail() { echo "FAIL: $1"; tail -30 "$LOG"; exit 1; }
[ $RC -eq 0 ] || fail "exit code $RC"
grep -q 'new layout: 5 pages, 18 widgets' "$LOG" || fail "the instruments layout did not arrive (is boat.js running for \"inst\"?)"
grep -qiE 'refused|assert|Sanitizer' "$LOG" && fail "errors in the log"
for p in wind nav trim power power_eco start; do [ -s "$OUT/$p.ppm" ] || fail "no snapshot $p"; done
MODE=$(curl -s "$API/electrical/chargers/main/mode/value")
[ "$MODE" = '"eco"' ] || fail "the tap on CHARGER did not set eco: $MODE"
cmp -s "$OUT/power.ppm" "$OUT/power_eco.ppm" && fail "the select did not change"
grep 'new layout' "$LOG"
echo "instruments OK"
