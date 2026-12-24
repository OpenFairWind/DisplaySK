#!/bin/sh
# Put the player and the DLLs it needs in one folder, as windeployqt does (which knows only the
# official Qt):   dist.sh <displaysk-player.exe> <out dir> <MinGW prefix with bin/*.dll> [objdump]
set -e
EXE=$1; OUT=$2; PREFIX=$3; OBJDUMP=${4:-objdump}
PLUGINS=$(find "$PREFIX" -type d -path '*qt6/plugins' 2>/dev/null | head -1)
[ -n "$PLUGINS" ] || { echo "no Qt plugins under $PREFIX"; exit 1; }
rm -rf "$OUT"
mkdir -p "$OUT/platforms"
cp "$EXE" "$OUT/"
cp "$PLUGINS/platforms/qwindows.dll" "$PLUGINS/platforms/qoffscreen.dll" "$OUT/platforms/"   # offscreen: headless tests
printf '[Paths]\nPlugins = .\n' > "$OUT/qt.conf"
copy_deps() {   # DLLs that are not Windows' own, and theirs
  "$OBJDUMP" -p "$1" | sed -n 's/^[[:space:]]*DLL Name: //p' | tr -d '\r' | while read -r d; do
    if [ -f "$PREFIX/bin/$d" ] && [ ! -f "$OUT/$d" ]; then
      cp "$PREFIX/bin/$d" "$OUT/"
      copy_deps "$PREFIX/bin/$d"
    fi
  done
}
for f in "$OUT"/*.exe "$OUT"/platforms/*.dll; do copy_deps "$f"; done
ls "$OUT"
