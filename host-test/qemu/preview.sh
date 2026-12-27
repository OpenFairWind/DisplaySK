#!/bin/sh
# docs/preview.mp4: 90 seconds of the firmware on the emulated ESP32-P4, about 4 minutes to make:
#   preview.sh OUT [FILE.mp4]     recordings and servers in OUT; the film: docs/preview.mp4
#   preview.sh cut OUT [FILE.mp4]     only the cut again: the captions and the frame
# After "run.sh build", with ESP-IDF sourced; SK=, WS_MODULE= as for "run.sh test". Also ffmpeg with x264, a Python
# with Pillow (PYTHON=, default python3 outside ESP-IDF's), and host-test/sim built once (the captions' font).
# Two servers of its own, ports 3430 and 3431 (SK_PORT=), without mDNS; stopped again at the end.
set -u
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../.." && pwd)
CUT=0; [ "${1:-}" = cut ] && { CUT=1; shift; }
[ $# -ge 1 ] || { sed -n '2,8p' "$0"; exit 2; }
mkdir -p "$1"; OUT=$(cd "$1" && pwd); FILM=${2:-$ROOT/docs/preview.mp4}
FONT=$(find "$HERE/../sim/.build" -name 'Montserrat-Medium.ttf' | head -1)
[ -n "$FONT" ] || { echo "no Montserrat-Medium.ttf: run host-test/sim/run.sh test once"; exit 1; }
export FONT
if [ $CUT = 0 ]; then
  : "${SK:?set SK=/path/to/signalk-server}" "${WS_MODULE:?set WS_MODULE=/path/to/node_modules/ws}" "${IDF_PATH:?source the ESP-IDF export.sh first}"
  export WS_MODULE
  P0=${SK_PORT:-3430}; P1=$((P0 + 1))
  rm -rf "$OUT/data-a" "$OUT/data-b" "$OUT/demo" "$OUT/e2e"
  # the instruments, their graphs over one minute, and a page with what no other example shows
  sed 's/minutes=5 minmax/minutes=1 minmax/; s/minutes=10/minutes=1/' "$ROOT/signalk-plugin/examples/instruments.mdl" > "$OUT/preview.mdl"
  cat >> "$OUT/preview.mdl" <<'MDL'

page own "Your own"
  layout free
  text    hello x=20 y=70 w=560 h=80 "Any page, any widget" font=40 align=center
  dial    awa   x=60 y=170 w=480 h=480 label=AWA path=environment.wind.angleApparent unit=angle dec=0 min=-180 max=180 sweep=360 rotation=90 ticks=37 major=3
  button  horn  "HORN" x=660 y=170 w=600 h=200 font=48 emit=preview.horn value.press=true value.release=false
  led     lamp  x=660 y=390 w=600 h=120 label="HORN IS ON" path=preview.horn oncolor=port
  slider  vol   x=660 y=530 w=600 h=170 label=VOLUME path=preview.volume emit=preview.volume unit=% dec=0 min=0 max=100
MDL
  CONF="$OUT/demo" SK_PORT=$P0 sh "$ROOT/demo/run.sh" > "$OUT/demo.log" 2>&1 & D=$!
  (cd "$ROOT/signalk-plugin/test-e2e" && CONF="$OUT/e2e" SK_PORT=$P1 SAMPLE=0 sh reset.sh) > "$OUT/reset.log" 2>&1 < /dev/null
  (cd "$ROOT/signalk-plugin/test-e2e" && SK_PORT=$P1 exec node boat.js preview "$OUT/preview.mdl") > "$OUT/boat.log" 2>&1 & I=$!
  trap 'kill $D $I 2>/dev/null; pkill -f "signalk-server -c $OUT/"; pkill -f "node fake_display.js [a-z]* $OUT/"' EXIT
  n=0; until curl -sf "http://localhost:$P0/signalk" > /dev/null; do n=$((n + 1)); [ $n -gt 60 ] && { cat "$OUT/demo.log"; exit 1; }; sleep 1; done
  sleep 2
  QEMU=${QEMU:-$HERE/.build/qemu/bin/qemu-system-riscv32}; export QEMU
  python "$HERE/preview.py" record a "$OUT" "localhost:$P0" > "$OUT/a.log" 2>&1 & A=$!
  python "$HERE/preview.py" record b "$OUT" "localhost:$P1" > "$OUT/b.log" 2>&1 & wait $!; RB=$?
  wait $A; RA=$?
  tail -1 "$OUT/a.log"; tail -1 "$OUT/b.log"
  [ $RA = 0 ] && [ $RB = 0 ] || exit 1
fi
"${PYTHON:-python3}" "$HERE/preview.py" cut "$OUT" "$FILM" || exit 1
ffmpeg -v error -y -ss 5.5 -i "$FILM" -frames:v 1 -vf scale=1200:-1 "${FILM%.mp4}.png"     # the picture that links to it
