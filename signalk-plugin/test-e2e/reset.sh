#!/bin/sh
# Start a throw-away Signal K server with sample data, the plugin, the remote, a pretend autopilot and three fake displays.
#   SK=/path/to/signalk-server  CONF=/tmp/skconf  WS_MODULE=/path/to/node_modules/ws  [SK_PORT=3000]  ./reset.sh
# then: CHROME=/path/to/chrome python3 e2e.py          editor     (pip install playwright pillow)
#       CHROME=/path/to/chrome python3 e2e_remote.py   DisplaySK Remote (run after a fresh reset)
# Pass the same SK_PORT to the e2e scripts. It stops only the server that uses this CONF
# and the fake displays started from this folder, then starts fresh ones.
SK=${SK:-signalk-server}
CONF=${CONF:-/tmp/skconf}
SK_PORT=${SK_PORT:-3000}
export SK_PORT
HERE=$(cd "$(dirname "$0")" && pwd)
pkill -f 'node fake_display.js'; pkill -f "signalk-server -c $CONF"; sleep 1
mkdir -p "$CONF/plugin-config-data"
[ -f "$CONF/package.json" ] || {
  echo "{\"name\":\"skconf\",\"version\":\"1.0.0\",\"dependencies\":{\"displaysk-editor\":\"file:$HERE/..\",\"displaysk-fake-pilot\":\"file:$HERE/fake-pilot\",\"displaysk-remote\":\"file:$HERE/../../signalk-remote\"}}" > "$CONF/package.json"
  (cd "$CONF" && npm i --no-audit --no-fund)
}
echo '{"enabled":true,"configuration":{}}' > "$CONF/plugin-config-data/displaysk-editor.json"
echo '{"enabled":true,"configuration":{}}' > "$CONF/plugin-config-data/displaysk-fake-pilot.json"   # a pretend autopilot
rm -rf "$CONF/plugin-config-data/displaysk-editor"   # the plugin's data (splash image)
(cd "$CONF" && PORT=$SK_PORT nohup "$SK" -c "$CONF" --sample-nmea0183-data --override-timestamps > "$CONF/sk.log" 2>&1 &)
# wait until the server answers (up to 60 s), instead of a fixed sleep
i=0
until curl -sf "http://localhost:$SK_PORT/signalk" > /dev/null; do
  i=$((i + 1)); [ $i -gt 60 ] && { echo "Signal K did not start, see $CONF/sk.log"; exit 1; }
  sleep 1
done
(cd "$HERE" && nohup node fake_display.js mast > mast.log 2>&1 &)
(cd "$HERE" && nohup node fake_display.js cockpit > cockpit.log 2>&1 &)
(cd "$HERE" && nohup node fake_display.js helm > helm.log 2>&1 &)
sleep 3
echo "Signal K on port $SK_PORT, 3 fake displays"
