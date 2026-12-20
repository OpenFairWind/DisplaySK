#!/bin/sh
# Raspberry Pi 4/5:
#   sudo ./install.sh console [config]   service on the console (Raspberry Pi OS Lite,
#                                        or a desktop image booted to the console)
#   ./install.sh desktop [config]        start with the desktop session of this user
# config: one of the conf/*.conf files (default: conf/console-single.conf or conf/desktop.conf)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
MODE=${1:-console}
BIN=$HERE/build/displaysk-player
case "$MODE" in
  console)
    exec sh "$HERE/../common/install-linux.sh" "$BIN" "${2:-$HERE/conf/console-single.conf}" ;;
  desktop)
    [ -x "$BIN" ] || { echo "no player at $BIN: run ./build.sh first"; exit 1; }
    sudo install -m 755 "$BIN" /usr/local/bin/displaysk-player
    mkdir -p "$HOME/.config/displaysk" "$HOME/.config/autostart"
    [ -f "$HOME/.config/displaysk/player.conf" ] || install -m 600 "${2:-$HERE/conf/desktop.conf}" "$HOME/.config/displaysk/player.conf"
    install -m 644 "$HERE/displaysk-player.desktop" "$HOME/.config/autostart/displaysk-player.desktop"
    echo "Installed: starts with your next desktop login (or run: displaysk-player)."
    echo "Settings: $HOME/.config/displaysk/player.conf" ;;
  *) echo "usage: $0 console|desktop [config]"; exit 2 ;;
esac
