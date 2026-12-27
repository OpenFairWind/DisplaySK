#!/bin/sh
# The switch panel widgets and the boat's drawings on a built player, headless, against the demo
# (demo/run.sh, at the quay: a TEST server, never a real boat's):
#   x362.sh <player binary> <out dir> <host:port>
#   API_SERVER=localhost:3400 x362.sh <debug .apk> <out dir> 10.0.2.2:3400     on an Android emulator
# Goes through the four pages by the tabs, switches lights, drags a dimmer, changes the shore
# limit and sets the inverter to charge only: the demo boat must have done it all. Snapshots (.ppm) of every page are left in <out dir>.
# Android: ADB= names another adb, ANDROID_SERIAL the device. The app is installed again, with its data
# removed, and the device is held in landscape (screen.png: its own screen, the last page).
set -u
BIN=$1; OUT=$2; SERVER=$3
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
command -v cygpath >/dev/null 2>&1 && OUT=$(cygpath -m "$OUT")
LOG="$OUT/player.log"
ID=org.openfairwind.displaysk.player
ADB=${ADB:-adb}
case "$BIN" in *.apk) ANDROID=1; D=/data/data/$ID/files ;; *) ANDROID=0; D=$OUT ;; esac
SNAPS="overview lights0 lights power power2 hydraulics"
API="http://${API_SERVER:-$SERVER}/signalk/v1/api/vessels/self"   # API_SERVER: the server as this shell sees it (containers)
AUTH="Authorization: Bearer ${API_TOKEN:-}"      # API_TOKEN: of a user who may write, on a server with security on
put() { curl -s -H "$AUTH" -X PUT -H 'Content-Type: application/json' -d "{\"value\":$2}" "$API/$1" >/dev/null; }
get() { curl -s -H "$AUTH" "$API/$1/value"; }
S=electrical/switches
put displays/x362/page 0; put $S/navigation/state false; put $S/deck/state false; put $S/saloon/color '"white"'
put $S/forecabin/state false; put $S/forecabin/dimmingLevel 0.2; put electrical/ac/shore/currentLimit 10
put electrical/inverters/main/mode '"on"'
if [ $ANDROID = 1 ]; then LAST=4000; else LAST=0; fi      # time to copy the screen
cat > "$OUT/script" <<END
wait 9000
snap $D/overview.ppm
tap 480 33
wait 1200
snap $D/lights0.ppm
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
snap $D/lights.ppm
tap 800 33
wait 1200
snap $D/power.ppm
tap 266 430
wait 200
tap 266 430
wait 300
tap 640 345
wait 2500
snap $D/power2.ppm
tap 1120 33
wait 1200
snap $D/hydraulics.ppm
wait $LAST
quit
END
RC=0
if [ $ANDROID = 1 ]; then
  log() { $ADB logcat -d -s displaysk:V libc:F DEBUG:F AndroidRuntime:E 2>/dev/null; }
  $ADB uninstall $ID >/dev/null 2>&1
  $ADB install -r "$BIN" || exit 1
  $ADB shell "run-as $ID sh -c 'mkdir -p files; cat > files/script'" < "$OUT/script"
  SIZE=$($ADB shell wm size | sed -n 's/^Physical size: *//p' | tr -d '\r')
  if [ "${SIZE%x*}" -gt "${SIZE#*x}" ]; then TURN=0; else TURN=1; fi     # a tablet is landscape by nature
  $ADB shell settings put secure immersive_mode_confirmations confirmed      # no "Viewing full screen" over the app
  $ADB logcat -c
  $ADB shell "am start -W -n $ID/$ID.PlayerActivity -e applicationArguments '--server $SERVER --id x362 --test-file $D/script'"
  $ADB shell cmd window user-rotation lock $TURN
  i=0; SHOT=0
  until log | grep -q 'qt: stopping'; do
    i=$((i + 1))
    if [ $i -gt 90 ]; then log > "$LOG"; echo "FAIL: the player did not quit within 90 s"; tail -30 "$LOG"; exit 1; fi
    if [ $SHOT = 0 ] && log | grep -q 'hydraulics.ppm: ok'; then sleep 1; $ADB exec-out screencap -p > "$OUT/screen.png"; SHOT=1; fi
    sleep 1
  done
  log > "$LOG"
  for p in $SNAPS; do $ADB exec-out run-as $ID cat files/$p.ppm > "$OUT/$p.ppm"; done
else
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
fi
fail() { echo "FAIL: $1"; tail -30 "$LOG"; exit 1; }
want() { V=$(get "$1"); [ "$V" = "$2" ] || fail "$1 is $V, not $2"; }
[ $RC -eq 0 ] || fail "exit code $RC"
grep -q 'new layout: 4 pages, 54 widgets' "$LOG" || fail "the demo's layout did not arrive (is demo/run.sh running?)"
grep -qiE 'PUT refused|assert|Sanitizer' "$LOG" && fail "errors in the log"
for p in $SNAPS; do [ -s "$OUT/$p.ppm" ] || fail "no snapshot $p"; done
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
