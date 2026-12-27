#!/bin/sh
# The switch panel widgets and the boat's drawings on a built player, headless, against the demo
# (demo/run.sh, at the quay: a TEST server, never a real boat's):
#   x362.sh <player binary> <out dir> <host:port>
# Goes through the four pages by the tabs, switches lights, drags a dimmer, changes the shore
# limit and sets the inverter to charge only: the demo boat must have done it all. Snapshots (.ppm) of every page are left in <out dir>.
set -u
BIN=$1; OUT=$2; SERVER=$3
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
command -v cygpath >/dev/null 2>&1 && OUT=$(cygpath -m "$OUT")
LOG="$OUT/player.log"
API="http://${API_SERVER:-$SERVER}/signalk/v1/api/vessels/self"   # API_SERVER: the server as this shell sees it (containers)
put() { curl -s -X PUT -H 'Content-Type: application/json' -d "{\"value\":$2}" "$API/$1" >/dev/null; }
get() { curl -s "$API/$1/value"; }
S=electrical/switches
put displays/x362/page 0; put $S/navigation/state false; put $S/deck/state false; put $S/saloon/color '"white"'
put $S/forecabin/state false; put $S/forecabin/dimmingLevel 0.2; put electrical/ac/shore/currentLimit 10
put electrical/inverters/main/mode '"on"'
cat > "$OUT/script" <<END
wait 9000
snap $OUT/overview.ppm
tap 480 33
wait 1200
snap $OUT/lights0.ppm
tap 106 640
wait 300
tap 713 640
wait 300
tap 713 480
wait 300
press 987 480
move 987 440
move 987 400
move 987 360
move 987 320
move 987 280
move 987 240
move 987 200
release
wait 1500
snap $OUT/lights.ppm
tap 800 33
wait 1200
snap $OUT/power.ppm
tap 266 430
wait 200
tap 266 430
wait 300
tap 640 345
wait 2500
snap $OUT/power2.ppm
tap 1120 33
wait 1200
snap $OUT/hydraulics.ppm
quit
END
QT_QPA_PLATFORM=offscreen SDL_VIDEODRIVER=dummy ${RUN:-} "$BIN" --backend sdl --server "$SERVER" --id x362 --data-dir "$OUT/data" \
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
want() { V=$(get "$1"); [ "$V" = "$2" ] || fail "$1 is $V, not $2"; }
[ $RC -eq 0 ] || fail "exit code $RC"
grep -q 'new layout: 4 pages, 54 widgets' "$LOG" || fail "the demo's layout did not arrive (is demo/run.sh running?)"
grep -qiE 'PUT refused|assert|Sanitizer' "$LOG" && fail "errors in the log"
for p in overview lights0 lights power power2 hydraulics; do [ -s "$OUT/$p.ppm" ] || fail "no snapshot $p"; done
want $S/navigation/state true
want $S/deck/state true
want $S/saloon/color '"red"'
want electrical/ac/shore/currentLimit 12
want electrical/inverters/main/mode '"charge"'
case $(get $S/forecabin/dimmingLevel) in 0.[89]*|1) ;; *) fail "the dimmer did not follow the finger: $(get $S/forecabin/dimmingLevel)";; esac
cmp -s "$OUT/lights0.ppm" "$OUT/lights.ppm" && fail "the lights did not change on the screen"
[ "$(get displays/x362/page)" = 3 ] || fail "the tabs did not end on the last page"
grep 'new layout' "$LOG"
echo "x362 OK"
