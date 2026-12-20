#!/bin/sh
# Smoke test of a built player, headless (SDL dummy video driver):
#   smoke.sh <player binary> <out dir> [host:port of a Signal K server with the plugin]
# Starts the player with --test-stdin, takes a snapshot of the page, opens Settings
# with F2, takes a second snapshot, closes Settings and quits. Fails when the player
# does not quit by itself within 90 s, a snapshot fails, Settings shows nothing new,
# or (with a server) no layout arrives from the plugin.
set -u
BIN=$1; OUT=$2; SERVER=${3:-}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
command -v cygpath >/dev/null 2>&1 && OUT=$(cygpath -m "$OUT")   # MSYS2: C:/... for the Windows player
LOG="$OUT/player.log"
if [ -n "$SERVER" ]; then WAIT=8000; else WAIT=2000; SERVER=127.0.0.1:9; fi   # port 9: refused at once, no mDNS
cat > "$OUT/script" <<EOF
wait $WAIT
snap $OUT/page.ppm
key 258
wait 1000
snap $OUT/settings.ppm
key 27
wait 500
quit
EOF
SDL_VIDEODRIVER=dummy "$BIN" --backend sdl --server "$SERVER" --id smoke --data-dir "$OUT/data" \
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
[ "$(grep -c 'snapshot .*: ok' "$LOG")" -eq 2 ] || fail "snapshots"
cmp -s "$OUT/page.ppm" "$OUT/settings.ppm" && fail "F2 did not change the screen (no Settings)"
if [ "$SERVER" != 127.0.0.1:9 ]; then
  grep -q 'new layout: ' "$LOG" || fail "no layout from the plugin"
fi
echo "smoke test passed"
