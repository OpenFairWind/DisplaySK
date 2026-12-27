#!/bin/sh
# Regenerate the player screenshots in docs/players/ from a real build, headless:
#   screenshots.sh desktop <player binary> <host:port> <out dir>
#       pages and the Settings screen of a desktop player (network set by the OS)
#   screenshots.sh nm <player binary> <host:port> <out dir>     (Linux only)
#       the Settings Wi-Fi flow of a Raspberry Pi player, NetworkManager played
#       by test/fake-nmcli: network list, a wrong password, joined
#   screenshots.sh instruments <player binary> <host:port> <out dir>
#       the drawn widgets (instruments.sh; needs signalk-plugin/test-e2e/boat.js inst)
#   screenshots.sh x362 <player binary> <host:port> <out dir>
#       the switch panel and the boat's drawings (x362.sh; needs demo/run.sh)
# The server must run the displaysk-editor plugin (signalk-plugin/test-e2e/reset.sh
# starts one). Needs Python with Pillow to write PNG. docs/reproducibility.md §3.9.
set -eu
MODE=$1; BIN=$2; SERVER=$3; OUT=$4
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
WORK=$(mktemp -d)

run() {   # run <id> <script> [extra options]: the player with --test-stdin, 90 s at most
  id=$1; script=$2; shift 2
  QT_QPA_PLATFORM=offscreen SDL_VIDEODRIVER=dummy "$BIN" --config /dev/null --backend sdl --server "$SERVER" --id "$id" \
    --data-dir "$WORK/data" --test-stdin yes "$@" < "$script" > "$WORK/$id.log" 2>&1 &
  pid=$!; i=0
  while kill -0 $pid 2>/dev/null; do
    i=$((i + 1)); [ $i -gt 90 ] && { kill $pid; cat "$WORK/$id.log"; echo "timeout"; exit 1; }
    sleep 1
  done
  grep -q 'new layout: ' "$WORK/$id.log" || { cat "$WORK/$id.log"; echo "no layout from $SERVER"; exit 1; }
  if grep -q 'snapshot .*FAILED' "$WORK/$id.log"; then cat "$WORK/$id.log"; exit 1; fi
}

case "$MODE" in
desktop)
  cat > "$WORK/s" <<EOF
wait 7000
snap $WORK/player-page1.ppm
press 600 640
move 450 640
move 300 640
move 150 640
release
wait 900
snap $WORK/player-page2.ppm
key 19
wait 900
snap $WORK/player-page3.ppm
tap 360 18
wait 900
snap $WORK/player-settings-system.ppm
key 27
quit
EOF
  run saloon "$WORK/s" --network system ;;
nm)
  mkdir -p "$WORK/bin"; cp "$HERE/fake-nmcli" "$WORK/bin/nmcli"; chmod +x "$WORK/bin/nmcli"
  PATH=$WORK/bin:$PATH; FAKE_NM=$WORK/nm; export PATH FAKE_NM
  cat > "$WORK/s" <<EOF
wait 5000
key 258
wait 2500
snap $WORK/player-settings-wifi.ppm
key 18
wait 200
key 18
wait 200
key 10
wait 700
text wrongpass
key 10
wait 3000
snap $WORK/player-wifi-wrong.ppm
key 258
wait 500
key 258
wait 2500
key 18
key 18
wait 200
key 10
wait 600
text sailfast
key 10
wait 4000
snap $WORK/player-wifi-joined.ppm
quit
EOF
  run pilite "$WORK/s" --network networkmanager ;;
instruments)
  sh "$HERE/instruments.sh" "$BIN" "$WORK/i" "$SERVER"
  cp "$WORK/i/wind.ppm" "$WORK/player-instruments.ppm"
  cp "$WORK/i/power_eco.ppm" "$WORK/player-instruments-power.ppm"
  cp "$WORK/i/pilot_refused.ppm" "$WORK/player-autopilot.ppm" ;;
x362)
  sh "$HERE/x362.sh" "$BIN" "$WORK/x" "$SERVER"
  cp "$WORK/x/overview.ppm" "$WORK/player-x362.ppm"
  cp "$WORK/x/lights.ppm" "$WORK/player-x362-lights.ppm"
  cp "$WORK/x/power2.ppm" "$WORK/player-x362-power.ppm" ;;
*) echo "mode: desktop, nm, instruments or x362"; exit 2 ;;
esac
python3 - "$WORK" "$OUT" <<'EOF'
import glob, os, sys
from PIL import Image
for f in sorted(glob.glob(os.path.join(sys.argv[1], '*.ppm'))):
    png = os.path.join(sys.argv[2], os.path.basename(f)[:-4] + '.png')
    Image.open(f).save(png, optimize=True)
    print(png)
EOF
rm -rf "$WORK"
