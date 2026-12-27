#!/bin/sh
# Install the player as a system service that starts on the console at boot.
#   sudo sh install-linux.sh <path/to/displaysk-player> <config file>
# (players/raspberry-pi-lite/install.sh and players/raspberry-pi/install.sh call it)
# Creates the user "displaysk" (groups video, render, input, netdev), installs
# /usr/local/bin/displaysk-player, /etc/displaysk/player.conf (kept if it exists),
# the NetworkManager permission for the Settings screen, and enables the service.
set -e
COMMON=$(cd "$(dirname "$0")" && pwd)
BIN=$1
CONF=$2
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
[ "$(findmnt -no FSTYPE / 2>/dev/null | tail -1)" != overlay ] || { echo "The SD card is protected: use  sudo displaysk-protect-sd update $BIN"; exit 1; }
[ -x "$BIN" ] || { echo "no player at $BIN: run ./build.sh first"; exit 1; }
id displaysk >/dev/null 2>&1 || useradd --system --home-dir /var/lib/displaysk --create-home --shell /usr/sbin/nologin displaysk
for g in video render input netdev; do getent group $g >/dev/null && usermod -aG $g displaysk; done
install -m 755 "$BIN" /usr/local/bin/displaysk-player
mkdir -p /etc/displaysk /var/lib/displaysk
chown displaysk /var/lib/displaysk
# readable by the player only: it may hold a Signal K token
[ -f /etc/displaysk/player.conf ] || install -m 640 -g displaysk "$CONF" /etc/displaysk/player.conf
if [ -d /etc/polkit-1/rules.d ]; then
  install -m 644 "$COMMON/50-displaysk-networkmanager.rules" /etc/polkit-1/rules.d/
fi
install -m 644 "$COMMON/displaysk-player.service" /etc/systemd/system/displaysk-player.service
systemctl daemon-reload
systemctl enable displaysk-player.service
echo "Installed. Start now with:  sudo systemctl start displaysk-player"
echo "Log:                        journalctl -u displaysk-player -f"
echo "Settings:                   /etc/displaysk/player.conf (then sudo systemctl restart displaysk-player)"
