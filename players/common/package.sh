#!/bin/sh
# Package a built player for a release (after its build.sh):
#   package.sh <target> <arch> <out dir>      (arch: x86_64, arm64, armhf; ignored for macOS)
#   target: linux | raspberry-pi-lite | raspberry-pi | windows | macos-arm64 | macos-intel
# Linux targets -> displaysk-player-<target>-<arch>.tar.gz with <target>/ (binary in
#   build/, install.sh, configs, README) and common/ (install-linux.sh, service, polkit
#   rule), so "sudo ./install.sh" works after unpacking, as after build.sh.
# windows -> .zip with the .exe, README.md and player.conf.example.
# macos-* -> .zip with "DisplaySK Player.app" and README.md.
set -e
TARGET=$1; ARCH=$2; OUT=$3
PLAYERS=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
NAME=displaysk-player-$TARGET-$ARCH
case "$TARGET" in macos-*) NAME=displaysk-player-$TARGET ;; esac   # the target names the CPU
STAGE=$(mktemp -d)/$NAME
mkdir -p "$STAGE"
case "$TARGET" in
  linux|raspberry-pi-lite|raspberry-pi)
    BIN=$PLAYERS/$TARGET/build-$ARCH/displaysk-player        # cross or Docker build (build.sh --cross/--docker)
    [ -x "$BIN" ] || BIN=$PLAYERS/$TARGET/build/displaysk-player
    [ -x "$BIN" ] || { echo "no build: $BIN"; exit 1; }
    mkdir -p "$STAGE/common" "$STAGE/$TARGET/build"
    for f in install-linux.sh displaysk-player.service 50-displaysk-networkmanager.rules; do
      cp "$PLAYERS/common/$f" "$STAGE/common/"
    done
    (cd "$PLAYERS/$TARGET" && for f in *; do
       case "$f" in build|build-*|build.sh) ;; *) cp -R "$f" "$STAGE/$TARGET/" ;; esac
     done)
    cp "$BIN" "$STAGE/$TARGET/build/"
    (cd "$(dirname "$STAGE")" && tar -czf "$OUT/$NAME.tar.gz" "$NAME")
    echo "$OUT/$NAME.tar.gz" ;;
  windows)
    cp "$PLAYERS/windows/build/displaysk-player.exe" "$PLAYERS/windows/README.md" "$PLAYERS/windows/player.conf.example" "$STAGE/"
    (cd "$(dirname "$STAGE")" && zip -qr "$OUT/$NAME.zip" "$NAME")
    echo "$OUT/$NAME.zip" ;;
  macos-arm64|macos-intel)
    ditto "$PLAYERS/$TARGET/build/DisplaySK Player.app" "$STAGE/DisplaySK Player.app"
    cp "$PLAYERS/$TARGET/README.md" "$STAGE/"
    (cd "$(dirname "$STAGE")" && ditto -c -k --sequesterRsrc --keepParent "$NAME" "$OUT/$NAME.zip")
    echo "$OUT/$NAME.zip" ;;
  *) echo "unknown target: $TARGET"; exit 2 ;;
esac
rm -rf "$(dirname "$STAGE")"
