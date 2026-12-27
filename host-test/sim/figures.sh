#!/bin/sh
# Regenerate the display figures in docs/ from the real firmware UI code.
#
#   ./figures.sh            writes docs/display-{portrait,landscape}{,-night}.png, docs/display-boat.png,
#                           docs/display-instruments{,-night}.png (the drawn widgets),
#                           docs/display-x362{,-night}.png (the demo: switches, tanks, the boat's drawings),
#                           docs/pages/<layout>/<page>{,_night}.png (full size)
#                           (docs/pages/kip/: the sample KIP configuration as the editor imports it)
#                           docs/settings/*.png (the on-screen settings, from run.sh test)
#                           and docs/splash/*.png (the splash screen at start, from run.sh test)
#
# Every image is rendered by ui.c + layout.c + LVGL 9.6 in the host simulator
# (run.sh preview) from the example layouts in signalk-plugin/examples/, with
# demo values (middle of each range, switches on). Needs what run.sh needs, plus
# Python with Pillow.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$HERE/../..
DOCS=$ROOT/docs
TMP=$HERE/.build/figures
rm -rf "$TMP"
mkdir -p "$TMP"

render() {   # $1 = example name, $2 = MDL file
  rm -f "$HERE"/page*.png
  "$HERE/run.sh" preview "$2" > /dev/null
  mkdir -p "$TMP/$1" "$DOCS/pages/$1"
  mv "$HERE"/page*.png "$TMP/$1/"
  cp "$TMP/$1"/*.png "$DOCS/pages/$1/"
}

render portrait "$ROOT/signalk-plugin/examples/default.mdl"
render landscape "$ROOT/signalk-plugin/examples/landscape.mdl"
render instruments "$ROOT/signalk-plugin/examples/instruments.mdl"
render boat "$ROOT/signalk-plugin/examples/boat-data.mdl"
render x362 "$ROOT/signalk-plugin/examples/x362.mdl"
# the sample KIP configuration, imported as the editor does (KIP's places, landscape)
node -e "const m=require('$ROOT/signalk-plugin/public/mdl.js');process.stdout.write(m.print(m.importKip(require('fs').readFileSync('$ROOT/signalk-plugin/examples/kip-config.json','utf8')).doc))" > "$TMP/kip.mdl"
render kip "$TMP/kip.mdl"

python3 "$HERE/contact_sheet.py" "$DOCS/display-portrait.png" 640 "$TMP/portrait" day
python3 "$HERE/contact_sheet.py" "$DOCS/display-portrait-night.png" 640 "$TMP/portrait" night
python3 "$HERE/contact_sheet.py" "$DOCS/display-landscape.png" 360 "$TMP/landscape" day
python3 "$HERE/contact_sheet.py" "$DOCS/display-landscape-night.png" 360 "$TMP/landscape" night
python3 "$HERE/contact_sheet.py" "$DOCS/display-instruments.png" 360 "$TMP/instruments" day
python3 "$HERE/contact_sheet.py" "$DOCS/display-instruments-night.png" 360 "$TMP/instruments" night
python3 "$HERE/contact_sheet.py" "$DOCS/display-boat.png" 480 "$TMP/boat" day
python3 "$HERE/contact_sheet.py" "$DOCS/display-x362.png" 360 "$TMP/x362" day
python3 "$HERE/contact_sheet.py" "$DOCS/display-x362-night.png" 360 "$TMP/x362" night

# the settings screen, as the scripted test leaves it at each step
rm -f "$HERE"/*.png
"$HERE/run.sh" test > /dev/null
mkdir -p "$DOCS/settings"
for f in settings settings_dhcp settings_static settings_land_static settings_join settings_joined settings_land settings_land_other settings_denied settings_server settings_cert cert_banner settings_display_id settings_land_id access_pending \
         settings_turned keys_focus keys_slide keys_timer; do
  cp "$HERE/$f.png" "$DOCS/settings/$f.png"
done

# the splash screen at start: the built-in logo, and a BMP from the editor (dark background, shrunk to fit)
mkdir -p "$DOCS/splash"
for f in splash splash_bmp; do
  cp "$HERE/$f.png" "$DOCS/splash/$f.png"
done
