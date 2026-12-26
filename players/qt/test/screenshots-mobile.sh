#!/bin/sh
# Pictures of the player on a phone's or tablet's own screen, for docs/players/:
#   screenshots-mobile.sh ios     <DisplaySK.app> <simulator UDID>  <name> <out dir> <host:port> [pages|instruments]
#   screenshots-mobile.sh android <debug .apk>    <emulator serial> <name> <out dir> <host:port> [pages|instruments]
# <name> is a display id too: a-z, 0-9 and _, up to 13 characters.
# pages: the default layout's four pages and Settings (player-<name>-sail.png, -wind, -nav, -boat, -settings).
# instruments: three pages of the drawn widgets (-instruments, -power, -autopilot), a landscape layout: on
# the server, signalk-plugin/test-e2e/boat.js must run for the display id <name>_i. Android is turned here;
# turn an iOS simulator first (Simulator: Device > Rotate Left), simctl cannot.
# The server is a test server (signalk-plugin/test-e2e/reset.sh); from the Android emulator the computer is
# 10.0.2.2. The app is installed again, with its data removed. Needs Python with Pillow. ADB= names another adb.
set -eu
case "$4" in *[!a-z0-9_]*|??????????????*) echo "name: a-z, 0-9 and _, up to 13 characters"; exit 2 ;; esac
OS=$1; APP=$2; DEV=$3; NAME=$4; OUT=$5; SERVER=$6; MODE=${7:-pages}
ID=org.openfairwind.displaysk.player
ADB="${ADB:-adb} -s $DEV"
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
WORK=$(mktemp -d)
LOG=$WORK/log
PID=""
cleanup() { [ -z "$PID" ] || kill "$PID" 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
fail() { echo "FAIL: $1"; tail -30 "$LOG"; exit 1; }
if [ "$OS" = android ]; then DIR=/data/data/$ID/files; else DIR=$WORK; fi

# each "shot": the app writes a snapshot (its log line says when), then waits while the screen is copied
shot() { echo "snap $DIR/$1.ppm"; echo "wait 3500"; }
case "$MODE" in
pages)
  DISPLAY_ID=$NAME; TURN=0; SHOTS="sail wind nav boat settings"
  { echo "wait 9000"; shot sail; echo "key 19"; echo "wait 1200"; shot wind; echo "key 19"; echo "wait 1200"; shot nav
    echo "key 19"; echo "wait 1200"; shot boat; echo "tap 360 18"; echo "wait 1500"; shot settings; echo "quit"; } > "$WORK/script" ;;
instruments)
  DISPLAY_ID=${NAME}_i; TURN=1; SHOTS="instruments power autopilot"
  { echo "wait 9000"; shot instruments; for i in 1 2 3; do echo "key 19"; echo "wait 1000"; done; shot power
    for i in 1 2; do echo "key 19"; echo "wait 1000"; done; shot autopilot; echo "quit"; } > "$WORK/script" ;;
*) echo "mode: pages or instruments"; exit 2 ;;
esac

# the plugin remembers the page of a display: start at the first one
curl -s -X PUT -H 'Content-Type: application/json' -d '{"value":0}' \
  "http://$(echo "$SERVER" | sed 's/^10\.0\.2\.2/127.0.0.1/')/signalk/v1/api/vessels/self/displays/$DISPLAY_ID/page" >/dev/null

case "$OS" in
ios)
  xcrun simctl uninstall "$DEV" $ID 2>/dev/null || true
  xcrun simctl install "$DEV" "$APP"
  xcrun simctl launch --console-pty "$DEV" $ID --server "$SERVER" --id "$DISPLAY_ID" --test-file "$WORK/script" < /dev/null > "$LOG" 2>&1 &
  PID=$! ;;
android)
  $ADB uninstall $ID >/dev/null 2>&1 || true
  $ADB install -r "$APP" >/dev/null
  $ADB shell "run-as $ID sh -c 'mkdir -p files; cat > files/script'" < "$WORK/script"
  $ADB shell settings put secure immersive_mode_confirmations confirmed      # no "Viewing full screen" over the app
  # a tablet's natural orientation is landscape, a phone's portrait
  SIZE=$($ADB shell wm size | sed -n 's/^Physical size: *//p' | tr -d '\r')
  if [ "${SIZE%x*}" -gt "${SIZE#*x}" ]; then TURN=$((1 - TURN)); fi
  $ADB logcat -c
  $ADB shell "am start -W -n $ID/$ID.PlayerActivity -e applicationArguments '--server $SERVER --id $DISPLAY_ID --test-file $DIR/script'" >/dev/null
  $ADB shell cmd window user-rotation lock $TURN      # now: a phone's home screen turns it back
  $ADB logcat -s displaysk:V libc:F DEBUG:F AndroidRuntime:E > "$LOG" 2>&1 &
  PID=$! ;;
*) echo "ios or android"; exit 2 ;;
esac

for s in $SHOTS; do
  i=0
  until grep -q "snapshot .*/$s.ppm: " "$LOG"; do
    i=$((i + 1)); [ $i -le 120 ] || fail "no snapshot $s"
    sleep 0.5
  done
  grep -q "snapshot .*/$s.ppm: ok" "$LOG" || fail "snapshot $s"
  sleep 0.7      # the picture reaches the screen
  if [ "$OS" = ios ]; then xcrun simctl io "$DEV" screenshot "$WORK/$s.png" >/dev/null 2>&1
  else $ADB exec-out screencap -p > "$WORK/$s.png"; fi
done
grep -q 'new layout: ' "$LOG" || fail "no layout from $SERVER"
[ "$MODE" = pages ] || grep -q 'new layout: 6 pages' "$LOG" || fail "not the instruments layout (is boat.js running for $DISPLAY_ID?)"
python3 - "$WORK" "$OUT" "$NAME" "$MODE" $SHOTS <<'PY'
import os, sys
from PIL import Image
work, out, name, mode = sys.argv[1:5]
for s in sys.argv[5:]:
    im = Image.open(os.path.join(work, s + '.png')).convert('RGB')
    im.thumbnail((1100, 1100), Image.LANCZOS)          # enough for the documentation
    f = os.path.join(out, 'player-%s-%s.png' % (name, s))
    im.save(f, optimize=True)
    print(f, im.size)
PY
