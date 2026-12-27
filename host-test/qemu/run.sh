#!/bin/sh
# The board's firmware in Espressif's QEMU (an emulated ESP32-P4):
#   run.sh build              the emulator (downloaded once, checksum checked) and the firmware
#   run.sh test [out dir]     the tests, against servers it starts itself and stops again
#   run.sh player OPTIONS     player.py: the firmware with the command line of a player
# Needs ESP-IDF v5.5 (export.sh sourced) and OLIMEX/ESP32-P4-PC next to the project; the tests also
# Node.js, signalk-server and ws: SK=/path/to/signalk-server  WS_MODULE=/path/to/node_modules/ws
# QEMU=... another emulator. SK_PORT=3420: the first of the ports used (3420-3423).
# Emulated: the chip (v3 silicon, two cores), PSRAM, flash, Ethernet, timers, AES/SHA/RSA. Not: HDMI and
# USB (stand-ins, see components/), Wi-Fi, I2C, v1 silicon, and the speed of the real thing.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
VER=esp-develop-9.2.2-20261109           # the first release with a machine esp32p4

get_qemu() {
  [ -n "${QEMU:-}" ] && return
  QEMU="$HERE/.build/qemu/bin/qemu-system-riscv32"; export QEMU
  [ -x "$QEMU" ] && return
  case "$(uname -sm)" in
    'Linux x86_64')  P=x86_64-linux-gnu;     SUM=afa59465495295b8aa4f804768983fa30b0bbf33d0f68a047f9caa436b9164c0 ;;
    'Linux aarch64') P=aarch64-linux-gnu;    SUM=4038e03d6e312b2372106516855a2c72eda02b49f6480917c55e56e04d958781 ;;
    'Darwin arm64')  P=aarch64-apple-darwin; SUM=18b6b9dc75463abce3a2f4c41feb93cc3c400938ced7d60e2cd7634622e250d7 ;;
    'Darwin x86_64') P=x86_64-apple-darwin;  SUM=9c5b23881f68b74138a40e687e3d1acb31f7907e5ff9b2f2ee28e5e3f963ef9e ;;
    *) echo "no QEMU for $(uname -sm): set QEMU"; exit 1 ;;
  esac
  mkdir -p "$HERE/.build" && cd "$HERE/.build" || exit 1
  curl -fsSL -o qemu.tar.xz "https://github.com/espressif/qemu/releases/download/$VER/qemu-riscv32-softmmu-esp_develop_9.2.2_20261109-$P.tar.xz" || exit 1
  python3 -c 'import hashlib,sys; sys.exit(hashlib.sha256(open("qemu.tar.xz","rb").read()).hexdigest() != sys.argv[1])' $SUM || { echo "QEMU: wrong checksum"; rm -f qemu.tar.xz; exit 1; }
  tar xf qemu.tar.xz && rm qemu.tar.xz
}

build() {
  get_qemu
  cd "$HERE" || exit 1
  [ -f build/sdkconfig ] || idf.py -B build set-target esp32p4 || exit 1
  idf.py -B build build || exit 1
}

tests() {
  : "${SK:?set SK=/path/to/signalk-server}" "${WS_MODULE:?set WS_MODULE=/path/to/node_modules/ws}"
  get_qemu
  OUT=${1:-$HERE/.build/out}
  rm -rf "$OUT"; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
  P0=${SK_PORT:-3420}
  T="$ROOT/players/common/test"; B="$HERE/player.py"
  CONF="$OUT/demo" SK_PORT=$P0 sh "$ROOT/demo/run.sh" > "$OUT/demo.log" 2>&1 & D=$!
  (cd "$ROOT/signalk-plugin/test-e2e" && CONF="$OUT/e2e" SK_PORT=$((P0 + 1)) sh reset.sh) > "$OUT/reset.log" 2>&1 < /dev/null
  (cd "$ROOT/signalk-plugin/test-e2e" && SK_PORT=$((P0 + 1)) exec node boat.js inst) > "$OUT/boat.log" 2>&1 & I=$!
  trap 'kill $D $I 2>/dev/null; pkill -f "signalk-server -c $OUT/"; pkill -f "node fake_display.js [a-z]* $OUT/"' EXIT
  n=0; until curl -sf "http://localhost:$P0/signalk" > /dev/null; do n=$((n + 1)); [ $n -gt 60 ] && { cat "$OUT/demo.log"; exit 1; }; sleep 1; done
  sleep 2
  # two at a time: a slow computer (GitHub's have few cores) would only get later answers
  one() { n=$1; shift; if "$@" > "$OUT/$n.txt" 2>&1; then echo "ok    $n"; else echo "FAIL  $n"; tail -60 "$OUT/$n.txt"; echo x >> "$OUT/failed"; fi; }
  one smoke sh "$T/smoke.sh" "$B" "$OUT/smoke" &  a=$!
  one x362 sh "$T/x362.sh" "$B" "$OUT/x362" "localhost:$P0" & wait $a $!
  one board sh "$HERE/board.sh" "$B" "$OUT/board" "localhost:$P0" & a=$!
  one instruments sh "$T/instruments.sh" "$B" "$OUT/instruments" "localhost:$((P0 + 1))" & wait $a $!
  one address sh "$HERE/address.sh" "$B" "$OUT/address" "localhost:$P0" & a=$!
  one tls env BY_ADDRESS=1 HTTP_PORT=$((P0 + 2)) SSL_PORT=$((P0 + 3)) node "$T/tls.js" "$B" "$SK" "$OUT/tls" & wait $a $!
  one page_jump env PORT=$((P0 + 2)) SETTLE=2000 node "$T/page-jump.js" "$B" "$OUT/page_jump"
  one quick_change node "$T/quick-change.js" "$B" "$OUT/quick_change" "localhost:$((P0 + 1))"      # last: it restarts the plugin
  grep -h "heap internal\|stack sk_tx\|stack taskLVGL\|stack websocket" "$OUT"/*/player.log | sed 's/.*qemu: //' | sort | uniq | head -40 > "$OUT/memory.txt"
  [ ! -f "$OUT/failed" ] || exit 1
  echo "QEMU tests passed"
}

case "${1:-}" in
  build) build ;;
  test) shift; tests "$@" ;;
  player) shift; get_qemu; exec python3 "$HERE/player.py" "$@" ;;
  *) sed -n '2,12p' "$0"; exit 2 ;;
esac
