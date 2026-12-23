# Shared by players/macos-arm64 and macos-intel:  build_macos <arch> <board>
# -> build/DisplaySK Player.app (Qt inside, only this CPU's code) and build/displaysk-player,
# which starts it from a terminal.
build_macos() {
  QT=$(find_qt macos)
  B=$HERE/build
  APP="$B/DisplaySK Player.app"
  build_qt "$QT/bin/qt-cmake" "$B/qt" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$1" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DPLAYER_BOARD="$2" -DPLAYER_DEFAULT_TURN_WINDOW=1
  cmake --build "$B/qt" --parallel
  rm -rf "$APP"
  cp -R "$B/qt/displaysk-player.app" "$APP"
  # the offscreen platform too: headless tests of the app as it is shipped
  mkdir -p "$APP/Contents/PlugIns/platforms"
  OFFSCREEN=$(find -L "$QT/plugins" "$QT/share/qt/plugins" -name libqoffscreen.dylib 2>/dev/null | head -1)
  cp "$OFFSCREEN" "$APP/Contents/PlugIns/platforms/"
  "$QT/bin/macdeployqt" "$APP" -verbose=1
  find "$APP/Contents" -type f \( -name '*.dylib' -o -perm -u+x \) | while read -r f; do
    if lipo -archs "$f" 2>/dev/null | grep -q ' '; then lipo -thin "$1" "$f" -output "$f.thin" && mv "$f.thin" "$f"; chmod 755 "$f"; fi
  done
  codesign --force --deep -s - "$APP"        # ad-hoc signature (local use)
  codesign --verify --deep --strict "$APP"
  rm -f "$B/displaysk-player"
  printf '#!/bin/sh\nexec "$(dirname "$0")/DisplaySK Player.app/Contents/MacOS/displaysk-player" "$@"\n' > "$B/displaysk-player"
  chmod +x "$B/displaysk-player"
  echo "built: $APP"
}
