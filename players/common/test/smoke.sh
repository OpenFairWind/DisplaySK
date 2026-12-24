#!/bin/sh
# Smoke test of a built player, headless (Qt offscreen or SDL dummy video):
#   smoke.sh <player binary> <out dir> [host:port of a Signal K server with the plugin]
# Starts the player with --test-stdin, takes a snapshot of the splash screen, skips it
# with Esc, takes a snapshot of the page, opens Settings with F2, takes a third
# snapshot, closes Settings and quits. Fails when the player does not quit by itself
# within 90 s, a snapshot fails, the splash screen or Settings shows nothing new, or
# (with a server) no layout arrives from the plugin.
set -u
BIN=$1; OUT=$2; SERVER=${3:-}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
command -v cygpath >/dev/null 2>&1 && OUT=$(cygpath -m "$OUT")   # MSYS2: C:/... for the Windows player
LOG="$OUT/player.log"
if [ -n "$SERVER" ]; then WAIT=8000; else WAIT=2000; SERVER=127.0.0.1:9; fi   # port 9: refused at once, no mDNS
cat > "$OUT/script" <<EOF
wait 800
snap $OUT/splash.ppm
key 27
wait $WAIT
snap $OUT/page.ppm
key 258
wait 1000
snap $OUT/settings.ppm
key 27
wait 500
quit
EOF
QT_QPA_PLATFORM=offscreen SDL_VIDEODRIVER=dummy "$BIN" --backend sdl --server "$SERVER" --id smoke --data-dir "$OUT/data" \
  --test-stdin yes < "$OUT/script" > "$LOG" 2>&1 &
PID=$!
i=0
while kill -0 $PID 2>/dev/null; do
  i=$((i + 1))
  if [ $i -gt 90 ]; then kill $PID; echo "FAIL: the player did not quit within 90 s"; cat "$LOG"; exit 1; fi
  sleep 1
done
wait $PID; RC=$?
cat "$LOG"
fail() { echo "FAIL: $1"; exit 1; }
[ $RC -eq 0 ] || fail "exit status $RC"
[ "$(grep -c 'snapshot .*: ok' "$LOG")" -eq 3 ] || fail "snapshots"
grep -q 'splash: built-in logo' "$LOG" || fail "no splash screen at start"
cmp -s "$OUT/page.ppm" "$OUT/settings.ppm" && fail "F2 did not change the screen (no Settings)"
if [ "$SERVER" = 127.0.0.1:9 ]; then   # with a server, its first value may close the splash screen before 0.8 s
  cmp -s "$OUT/splash.ppm" "$OUT/page.ppm" && fail "Esc did not skip the splash screen"
else
  grep -q 'new layout: ' "$LOG" || fail "no layout from the plugin"
fi
echo "smoke test passed"
