#!/bin/sh
# Smoke test of the Android player on a connected emulator or device, the same steps as
# players/common/test/smoke.sh. Needs a debug APK (players/android/build.sh <abi> --debug): only
# that one takes test arguments.
#   smoke-android.sh <apk> <out dir> [host:port of a server with the plugin]
# (from the emulator the computer is 10.0.2.2). ADB= names another adb, ANDROID_SERIAL the device.
# The app is installed again, with its data removed. Also leaves screen.png, the device's screen.
set -u
APK=$1; OUT=$2; SERVER=${3:-}
ID=org.openfairwind.displaysk.player
ADB=${ADB:-adb}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
LOG="$OUT/player.log"
if [ -n "$SERVER" ]; then WAIT=9000; else WAIT=4000; SERVER=127.0.0.1:9; fi
D=/data/data/$ID/files
cat > "$OUT/script" <<EOF
wait 800
snap $D/splash.ppm
key 27
wait $WAIT
snap $D/page.ppm
wait 4000
key 258
wait 1000
snap $D/settings.ppm
key 27
wait 500
quit
EOF
log() { $ADB logcat -d -s displaysk:V libc:F DEBUG:F AndroidRuntime:E 2>/dev/null; }
fail() { echo "FAIL: $1"; log; exit 1; }
$ADB uninstall $ID >/dev/null 2>&1
$ADB install -r "$APK" || exit 1
$ADB shell "run-as $ID sh -c 'mkdir -p files; cat > files/script'" < "$OUT/script"
START=0
start() {
  START=$((START + 1)); i=0; SHOT=0
  $ADB shell am force-stop $ID
  $ADB logcat -c
  $ADB shell "am start -W -n $ID/org.qtproject.qt.android.bindings.QtActivity -e applicationArguments '--server $SERVER --test-file $D/script'"
}
start
until log | grep -q 'qt: stopping'; do
  # When Android recreates the window during the start (a system setting changed, as can happen soon after
  # it boots), Qt starts the app again without its arguments: it then looks for a server by mDNS.
  if log | grep -q 'by mDNS'; then
    [ $START -lt 3 ] || fail "the player started $START times without its arguments"
    echo "start $START: the player came up without its arguments, starting it again"
    start
  fi
  i=$((i + 1))
  if [ $i -gt 120 ]; then
    log | grep -q 'DisplaySK player' || fail "the app started but the player in it did not (window recreated during the start?)"
    fail "the player did not quit within 120 s"
  fi
  if [ $SHOT = 0 ] && log | grep -q 'page.ppm: ok'; then $ADB exec-out screencap -p > "$OUT/screen.png"; SHOT=1; fi
  sleep 1
done
log > "$LOG"
for f in splash page settings; do $ADB exec-out run-as $ID cat files/$f.ppm > "$OUT/$f.ppm"; done
[ "$(grep -c 'snapshot .*: ok' "$LOG")" -eq 3 ] || fail "snapshots"
grep -q 'splash: built-in logo' "$LOG" || fail "no splash screen at start"
cmp -s "$OUT/page.ppm" "$OUT/settings.ppm" && fail "F2 did not change the screen (no Settings)"
[ "$SERVER" = 127.0.0.1:9 ] || grep -q 'new layout: ' "$LOG" || fail "no layout from the plugin"
cat "$LOG"
echo "smoke test passed"
