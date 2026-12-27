#!/bin/sh
# Host simulator for the mast display UI (real ui.c/layout.c + LVGL 9.6 on your PC).
#
#   ./run.sh test                  scripted swipes/taps against the example layout
#   ./run.sh preview my.mdl        render every page of your layout (day + night) to images
#
# Needs: gcc, git, node; python3 + Pillow (optional) to convert the .ppm images to .png.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$HERE/../..
WORK=$HERE/.build
mkdir -p "$WORK"
[ -d "$WORK/lvgl" ] || git clone -q --depth 1 --branch v9.6.0 https://github.com/lvgl/lvgl.git "$WORK/lvgl"
[ -d "$WORK/cJSON" ] || git clone -q --depth 1 --branch v1.7.19 https://github.com/DaveGamble/cJSON.git "$WORK/cJSON"

# The checks make LVGL stop (LV_ASSERT_HANDLER) when the UI passes it a NULL object,
# instead of quietly ignoring the call: sim.c reports it as a failure.
DEFS="-DLV_CONF_SKIP -DLV_USE_STDLIB_MALLOC=LV_STDLIB_CLIB -DLV_COLOR_DEPTH=24 -DLV_USE_FONT_COMPRESSED=1 \
 -DLV_FONT_MONTSERRAT_20=1 -DLV_FONT_MONTSERRAT_28=1 -DLV_FONT_MONTSERRAT_40=1 -DLV_FONT_MONTSERRAT_48=1 \
 -DLV_USE_CHECK_ARG=1 -DLV_CHECK_ARG_ASSERT_ON_FAIL=1 \
 -DLV_USE_LODEPNG=1 -DLV_USE_BMP=1 -DLV_USE_GIF=1 -DLV_GIF_MAX_WIDTH=1920 -DLV_USE_FS_MEMFS=1 -DLV_FS_MEMFS_LETTER=77"
# rebuild LVGL when the defines change
if [ -f "$WORK/liblvgl.a" ] && [ "$(cat "$WORK/defs" 2>/dev/null)" != "$DEFS" ]; then rm -rf "$WORK/liblvgl.a" "$WORK/obj"; fi
if [ ! -f "$WORK/liblvgl.a" ]; then
  echo "building LVGL (once)..."
  mkdir -p "$WORK/obj"
  # no drivers or third-party libs, except the PNG and GIF decoders of the splash screen
  { find "$WORK/lvgl/src" -name '*.c' | grep -v -E "/drivers/|/libs/|/draw/(nxp|renesas|sdl|vg_lite|opengles|dave2d|espressif|eve|nema|dma2d|ppa)/|/osal/lv_(pthread|freertos|rtthread|windows|cmsis|sdl2|mqx|linux)"
    ls "$WORK"/lvgl/src/libs/lodepng/*.c "$WORK"/lvgl/src/libs/gif/*.c; } \
    | while read f; do gcc -O1 -Wno-cpp $DEFS -I"$WORK/lvgl" -c "$f" -o "$WORK/obj/$(echo "$f" | md5sum | cut -c1-12).o"; done
  ar rcs "$WORK/liblvgl.a" "$WORK"/obj/*.o
  echo "$DEFS" > "$WORK/defs"
fi
M=$ROOT/firmware/main
# the firmware's own version, so the Settings figures in docs/ show the real one
FW=$(sed -n 's/^#define FW_VERSION *"\(.*\)".*/\1/p' "$M/sk_client.c")
gcc -O1 -Wno-cpp $DEFS -DSIM_FW_VERSION="\"$FW\"" -DLV_LVGL_H_INCLUDE_SIMPLE -I"$WORK/lvgl" -I"$HERE/stub" -I"$WORK/cJSON" -I"$M" \
  "$HERE/sim.c" "$M/ui.c" "$M/widgets.c" "$M/plan.c" "$M/settings_ui.c" "$M/keynav.c" "$M/sk_access.c" "$M/sk_url.c" "$M/sk_pin.c" "$M/net_ip.c" "$M/layout.c" \
  "$M/splash.c" "$M/splash_img.c" "$M/splash_store.c" "$M/splash_logo.c" "$WORK/cJSON/cJSON.c" "$M"/fonts/*.c "$WORK/liblvgl.a" -lm -o "$WORK/sim"

MDL=${2:-$ROOT/signalk-plugin/examples/default.mdl}
node -e "const m=require('$ROOT/signalk-plugin/public/mdl.js');const fs=require('fs');
try { fs.writeFileSync('$WORK/layout.json', JSON.stringify(m.compile(fs.readFileSync('$MDL','utf8')).layout)) }
catch (e) { console.error('MDL error: ' + e.message); process.exit(1) }"

node -e "const m=require('$ROOT/signalk-plugin/public/mdl.js');const fs=require('fs');
fs.writeFileSync('$WORK/landscape.json', JSON.stringify(m.compile(fs.readFileSync('$ROOT/signalk-plugin/examples/landscape.mdl','utf8')).layout))"

node -e "const m=require('$ROOT/signalk-plugin/public/mdl.js');const fs=require('fs');
fs.writeFileSync('$WORK/instruments.json', JSON.stringify(m.compile(fs.readFileSync('$ROOT/signalk-plugin/examples/instruments.mdl','utf8')).layout))"

node -e "const m=require('$ROOT/signalk-plugin/public/mdl.js');const fs=require('fs');
fs.writeFileSync('$WORK/x362.json', JSON.stringify(m.compile(fs.readFileSync('$ROOT/signalk-plugin/examples/x362.mdl','utf8')).layout))"

cd "$HERE"
if [ "$1" = "preview" ]; then "$WORK/sim" "$WORK/layout.json" preview; else "$WORK/sim" "$WORK/layout.json" "$WORK/landscape.json" "$WORK/instruments.json" "$WORK/x362.json"; fi
python3 -c "
import glob
from PIL import Image
for f in glob.glob('*.ppm'):
    Image.open(f).save(f[:-4] + '.png')
" 2>/dev/null && rm -f ./*.ppm || true
