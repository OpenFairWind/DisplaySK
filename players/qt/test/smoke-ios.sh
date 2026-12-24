#!/bin/sh
# Smoke test of the iOS/iPadOS player in a booted simulator, the same steps as
# players/common/test/smoke.sh:
#   smoke-ios.sh <DisplaySK.app> <simulator name or UDID, or booted> <out dir> [host:port of a server with the plugin]
# The app is installed again, with its data removed. Also leaves screen.png, the simulator's screen.
set -u
APP=$1; DEV=$2; OUT=$3; SERVER=${4:-}
ID=org.openfairwind.displaysk.player
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
LOG="$OUT/player.log"
if [ -n "$SERVER" ]; then WAIT=9000; else WAIT=4000; SERVER=127.0.0.1:9; fi
cat > "$OUT/script" <<EOF
wait 800
snap $OUT/splash.ppm
key 27
wait $WAIT
snap $OUT/page.ppm
wait 4000
key 258
wait 1000
snap $OUT/settings.ppm
key 27
wait 500
quit
EOF
fail() { echo "FAIL: $1"; cat "$LOG"; exit 1; }
xcrun simctl terminate "$DEV" $ID 2>/dev/null
xcrun simctl uninstall "$DEV" $ID 2>/dev/null
xcrun simctl install "$DEV" "$APP" || exit 1
xcrun simctl launch --console-pty "$DEV" $ID --server "$SERVER" --test-file "$OUT/script" < /dev/null > "$LOG" 2>&1 &
PID=$!
i=0
SHOT=0
while kill -0 $PID 2>/dev/null; do
  i=$((i + 1))
  [ $i -gt 120 ] && { kill $PID; xcrun simctl terminate "$DEV" $ID; fail "the player did not quit within 120 s"; }
  if [ $SHOT = 0 ] && grep -q 'page.ppm: ok' "$LOG"; then xcrun simctl io "$DEV" screenshot "$OUT/screen.png" >/dev/null 2>&1; SHOT=1; fi
  sleep 1
done
grep -q 'qt: stopping' "$LOG" || fail "the player did not stop by itself"
[ "$(grep -c 'snapshot .*: ok' "$LOG")" -eq 3 ] || fail "snapshots"
grep -q 'splash: built-in logo' "$LOG" || fail "no splash screen at start"
cmp -s "$OUT/page.ppm" "$OUT/settings.ppm" && fail "F2 did not change the screen (no Settings)"
[ "$SERVER" = 127.0.0.1:9 ] || grep -q 'new layout: ' "$LOG" || fail "no layout from the plugin"
cat "$LOG"
echo "smoke test passed"
