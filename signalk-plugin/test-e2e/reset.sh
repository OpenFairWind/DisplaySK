#!/bin/sh
# Start a throw-away Signal K server with sample data, the plugin, the remote, a pretend autopilot and three fake displays.
#   SK=/path/to/signalk-server  CONF=/tmp/skconf  WS_MODULE=/path/to/node_modules/ws  [SK_PORT=3000]  ./reset.sh
# then: CHROME=/path/to/chrome python3 e2e.py          editor     (pip install playwright pillow)
#       CHROME=/path/to/chrome python3 e2e_remote.py   DisplaySK Remote (run after a fresh reset)
#       ... SECURITY=1 python3 e2e_security.py     who may do what (SECURITY=1 only, after a fresh reset)
# SECURITY=1: security on, with test users and device tokens (secure.js). TLS=1: https and wss on
# SK_PORT, the redirect on SK_PORT + 1. Both: a CONF of their own, and the same values for the e2e scripts.
# READONLY=1 (with SECURITY=1): "Allow Readonly Access", nobody needs a login to read.
# SAMPLE=0: without the sample NMEA data (for boat.js alone).
# Pass the same SK_PORT and CONF to the e2e scripts. It stops only the server and the fake displays
# that use this CONF, then starts fresh ones.
SK=${SK:-signalk-server}
CONF=${CONF:-/tmp/skconf}
SK_PORT=${SK_PORT:-3000}
SECURITY=${SECURITY:-0}
TLS=${TLS:-0}
READONLY=${READONLY:-0}
SAMPLE_ARGS="--sample-nmea0183-data --override-timestamps"; [ "${SAMPLE:-1}" = 0 ] && SAMPLE_ARGS=
export SK_PORT CONF SECURITY TLS READONLY
HERE=$(cd "$(dirname "$0")" && pwd)
pkill -f "node fake_display.js [a-z]* $CONF\$"; pkill -f "signalk-server -c $CONF"; sleep 1
mkdir -p "$CONF/plugin-config-data"
[ -f "$CONF/package.json" ] || {
  echo "{\"name\":\"skconf\",\"version\":\"1.0.0\",\"dependencies\":{\"displaysk-editor\":\"file:$HERE/..\",\"displaysk-fake-pilot\":\"file:$HERE/fake-pilot\",\"displaysk-remote\":\"file:$HERE/../../signalk-remote\"}}" > "$CONF/package.json"
  (cd "$CONF" && npm i --no-audit --no-fund)
}
echo '{"enabled":true,"configuration":{}}' > "$CONF/plugin-config-data/displaysk-editor.json"
echo '{"enabled":true,"configuration":{}}' > "$CONF/plugin-config-data/displaysk-fake-pilot.json"   # a pretend autopilot
rm -rf "$CONF/plugin-config-data/displaysk-editor"   # the plugin's data (splash image)
URL="http://localhost:$SK_PORT"
HTTP_PORT=$SK_PORT
unset SSLPORT                 # the server turns TLS on when it is set
if [ "$SECURITY$TLS" != 00 ]; then
  node "$HERE/secure.js" "$(command -v "$SK")" "$CONF" "$SECURITY" "$TLS" || exit 1
fi
if [ "$TLS" = 1 ]; then URL="https://localhost:$SK_PORT"; HTTP_PORT=$((SK_PORT + 1)); export SSLPORT=$SK_PORT; fi
(cd "$CONF" && PORT=$HTTP_PORT nohup "$SK" -c "$CONF" $SAMPLE_ARGS > "$CONF/sk.log" 2>&1 &)
# wait until the server answers (up to 60 s), instead of a fixed sleep
i=0
until curl -sfk "$URL/signalk" > /dev/null; do
  i=$((i + 1)); [ $i -gt 60 ] && { echo "Signal K did not start, see $CONF/sk.log"; exit 1; }
  sleep 1
done
(cd "$HERE" && nohup node fake_display.js mast "$CONF" > mast.log 2>&1 &)
(cd "$HERE" && nohup node fake_display.js cockpit "$CONF" > cockpit.log 2>&1 &)
(cd "$HERE" && nohup node fake_display.js helm "$CONF" > helm.log 2>&1 &)
sleep 3
echo "Signal K at $URL (security $SECURITY), 3 fake displays"
