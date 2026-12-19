#!/bin/sh
# Start a throw-away Signal K server with sample data, the plugin, and two fake displays.
#   SK=/path/to/signalk-server  CONF=/tmp/skconf  WS_MODULE=/path/to/node_modules/ws  ./reset.sh
# then: CHROME=/path/to/chrome python3 e2e.py          editor     (pip install playwright)
#       CHROME=/path/to/chrome python3 e2e_remote.py   Display Remote (run after a fresh reset)
# Run it from its own shell: it stops any running signalk-server and fake displays.
SK=${SK:-signalk-server}
CONF=${CONF:-/tmp/skconf}
HERE=$(cd "$(dirname "$0")" && pwd)
pkill -f 'node fake_display.js'; pkill -f 'signalk-server -c'; sleep 1
mkdir -p "$CONF/plugin-config-data"
[ -f "$CONF/package.json" ] || {
  echo "{\"name\":\"skconf\",\"version\":\"1.0.0\",\"dependencies\":{\"signalk-mast-display\":\"file:$HERE/..\",\"signalk-mast-display-remote\":\"file:$HERE/../../signalk-remote\"}}" > "$CONF/package.json"
  (cd "$CONF" && npm i --no-audit --no-fund)
}
echo '{"enabled":true,"configuration":{}}' > "$CONF/plugin-config-data/signalk-mast-display.json"
(cd "$CONF" && nohup "$SK" -c "$CONF" --sample-nmea0183-data --override-timestamps > /tmp/sk.log 2>&1 &)
sleep 10
(cd "$HERE" && nohup node fake_display.js mast > mast.log 2>&1 &)
(cd "$HERE" && nohup node fake_display.js cockpit > cockpit.log 2>&1 &)
(cd "$HERE" && nohup node fake_display.js helm > helm.log 2>&1 &)
sleep 2
