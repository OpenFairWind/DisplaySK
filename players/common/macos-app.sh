#!/bin/sh
# Wrap the player in a minimal app bundle: double-click to start, or add it to
# System Settings > General > Login Items.   macos-app.sh <binary> <out dir>
set -e
BIN=$1; OUT=$2
APP="$OUT/DisplaySK Player.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS"
cp "$BIN" "$APP/Contents/MacOS/displaysk-player"
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>DisplaySK Player</string>
  <key>CFBundleIdentifier</key><string>org.openfairwind.displaysk.player</string>
  <key>CFBundleExecutable</key><string>displaysk-player</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.1.0</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSLocalNetworkUsageDescription</key><string>DisplaySK finds and talks to your Signal K server on the local network.</string>
  <key>NSBonjourServices</key><array><string>_signalk-ws._tcp</string></array>
</dict></plist>
PLIST
codesign --force -s - "$APP" 2>/dev/null || true   # ad-hoc signature (local use)
echo "app: $APP"
