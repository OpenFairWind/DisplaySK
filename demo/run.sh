#!/bin/sh
# The DisplaySK demo: a throw-away Signal K server with a pretend X-Yachts X-362 Sport
# (demo/boat) and its layout (signalk-plugin/examples/x362.mdl). Ctrl-C stops it.
#
#   demo/run.sh                     at the quay, on shore power
#   SCENE=sailing demo/run.sh       under sail
#
#   SK_PORT=3400   the server's port
#   SK=signalk-server   the server; without one, npm installs signalk-server in CONF (needs internet)
#   CONF=...       its folder (settings, plugins), default: displaysk-demo in the temporary folder
#   MDNS=1         announce it on the network. Off by default: the displays of a real boat
#                  that look for their server would find this one.
HERE=$(cd "$(dirname "$0")" && pwd)
SK_PORT=${SK_PORT:-3400}
CONF=${CONF:-${TMPDIR:-/tmp}/displaysk-demo}
CONF=${CONF%/}
SCENE=${SCENE:-quay}
[ "$SCENE" = quay ] || [ "$SCENE" = sailing ] || { echo "SCENE is quay or sailing"; exit 1; }
command -v node > /dev/null || { echo "Node.js 18 or later is needed: https://nodejs.org"; exit 1; }
if curl -s "http://localhost:$SK_PORT/signalk" > /dev/null; then echo "Port $SK_PORT is taken: choose another, SK_PORT=3401 $0"; exit 1; fi
mkdir -p "$CONF/plugin-config-data" || exit 1

SK=${SK:-signalk-server}
SK=$(command -v "$SK") || SK="$CONF/node_modules/.bin/signalk-server"
if [ ! -f "$CONF/package.json" ]; then
  echo "{\"name\":\"displaysk-demo\",\"version\":\"1.0.0\",\"private\":true,\"dependencies\":{\"displaysk-editor\":\"file:$HERE/../signalk-plugin\",\"displaysk-remote\":\"file:$HERE/../signalk-remote\",\"displaysk-demo-boat\":\"file:$HERE/boat\"}}" > "$CONF/package.json"
  (cd "$CONF" && npm i --no-audit --no-fund) || { rm -f "$CONF/package.json"; exit 1; }
fi
[ -x "$SK" ] || (cd "$CONF" && echo "Installing signalk-server, a few minutes…" && npm i --no-audit --no-fund signalk-server@2.38.0) || exit 1

node -e '
  const fs = require("fs"), [, conf, here, mdns] = process.argv
  const mdl = f => fs.readFileSync(here + "/../signalk-plugin/examples/" + f + ".mdl", "utf8")
  const w = (f, o) => fs.writeFileSync(conf + "/" + f, JSON.stringify(o, null, 2))
  w("settings.json", { interfaces: {}, pipedProviders: [], mdns: mdns === "1" })
  w("defaults.json", { vessels: { self: { name: "X-362 Sport demo", uuid: "urn:mrn:signalk:uuid:5b0f2f6e-1c5d-4b6a-9f0e-3620362036ab", design: { length: { value: { overall: 10.73, waterline: 9.27 } }, beam: { value: 3.48 } } } } })
  w("plugin-config-data/displaysk-demo-boat.json", { enabled: true, configuration: {} })
  if (!fs.existsSync(conf + "/plugin-config-data/displaysk-editor.json")) {   // later runs keep your changes
    w("plugin-config-data/displaysk-editor.json", { enabled: true, configuration: { layouts: [{ id: "x362", name: "X-362 Sport", mdl: mdl("x362") }, { id: "x362small", name: "X-362 Sport, small screen", mdl: mdl("x362-small") }],
      displays: [{ id: "mast", name: "Mast", layout: "x362" }, { id: "small", name: "Small screen", layout: "x362small" }] } })
  }' "$CONF" "$HERE" "${MDNS:-0}" || exit 1

cat <<END
DisplaySK demo: X-362 Sport ($SCENE)
  Editor    http://localhost:$SK_PORT/displaysk-editor/
  Remote    http://localhost:$SK_PORT/displaysk-remote/
  A player  displaysk-player --server localhost:$SK_PORT --id demo
  800x480   displaysk-player --server localhost:$SK_PORT --id small --size 1280x768
  A board   Settings > Server: this computer's address, port $SK_PORT
Every display that connects shows the demo's pages. The server has no password: for demos only.
Your changes are kept in $CONF; delete that folder to start afresh. Ctrl-C stops the demo.
END
cd "$CONF" && SCENE=$SCENE PORT=$SK_PORT exec "$SK" -c "$CONF" > "$CONF/sk.log" 2>&1
