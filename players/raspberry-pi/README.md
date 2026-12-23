# DisplaySK player: Raspberry Pi 4 and Raspberry Pi 5

Pi 4 and Pi 5 have two micro-HDMI outputs, and you can run the player in one of six set-ups:

| Set-up | Config (`conf/`) | What you get |
|---|---|---|
| console, one screen | `console-single.conf` | as on [`raspberry-pi-lite`](../raspberry-pi-lite/): full screen through DRM, `/dev/input`, Wi-Fi on the Settings screen |
| console, two screens mirrored | `console-mirror.conf` | one DisplaySK, the same picture on HDMI-A-1 and HDMI-A-2 |
| console, two independent screens | `console-independent.conf` | two DisplaySKs (e.g. `cockpit` and `helm`), each with its own layout, page and Settings; each HDMI output is leased (DRM lease) to its own player process |
| desktop, one screen | `desktop.conf` | a full-screen window, started with the desktop |
| desktop, mirrored | `desktop-mirror.conf` | one window per monitor, the same picture (or use the desktop's own mirroring) |
| desktop, independent | `desktop-independent.conf` | two full-screen windows, one DisplaySK each |

## Install

**Ready-built (64-bit Raspberry Pi OS):** download `displaysk-player-raspberry-pi-arm64.tar.gz` from the [releases](https://github.com/OpenFairWind/DisplaySK/releases), unpack it, `cd displaysk-player-raspberry-pi-arm64/raspberry-pi` and run `install.sh` as below (skip `./build.sh`). You still need `libsdl2-2.0-0` (`sudo apt install libsdl2-2.0-0`; the desktop image has it).

**From source:**

```sh
sudo apt install build-essential cmake ninja-build pkg-config libdrm-dev libsdl2-dev git
git clone https://github.com/OpenFairWind/DisplaySK.git && cd DisplaySK/players/raspberry-pi
./build.sh
# console (Raspberry Pi OS Lite, or the desktop image set to boot to the console):
sudo ./install.sh console conf/console-independent.conf
sudo systemctl start displaysk-player
# or desktop (logged-in user):
./install.sh desktop conf/desktop.conf
```

## A small display (DSI, 800×480), or no `sudo`

Keep `size = 1280x720` in the desktop set-up: the window is scaled to the screen. With
`size = 800x480`, Settings and the 1280×720 layouts do not fit. The console (DRM) back-end
does not scale: use the desktop for such a display. This also suits a Raspberry Pi 3 with
the desktop image.

`install.sh desktop` needs `sudo` only to copy the player to `/usr/local/bin`. Without it,
from this folder:

```sh
mkdir -p ~/.local/bin ~/.config/displaysk ~/.config/autostart
install -m 755 build/displaysk-player ~/.local/bin/
install -m 600 conf/desktop.conf ~/.config/displaysk/player.conf
sed "s|^Exec=.*|Exec=/usr/bin/lwrespawn $HOME/.local/bin/displaysk-player|" displaysk-player.desktop > ~/.config/autostart/displaysk-player.desktop
```

`lwrespawn` (part of the Raspberry Pi OS desktop) starts the player again if it stops. To stop
the player for good, stop `lwrespawn` first. The log is in `~/.xsession-errors`.

## Two independent screens

* Each display has its own id (`id`, `id2`) and data folder: its token, the server chosen on its Settings screen, a display id set there or by Rename in the editor (used instead of `id`/`id2` until **Firmware's**) and any pending access request. In the plugin they are two displays.
* Touchscreens and keyboards: with `input = …` and `input2 = …` (parts of the device name, or of the path in `/dev/input/by-path/`), each player takes only its own devices. Without them, the first player grabs every device.
* On the desktop, the window under the mouse or touch receives the input, as with any application.
* If one player stops, the supervisor starts it again after 2 s. The other keeps running.

## Notes

* Pi 5: `/dev/dri/card0` is the 3D unit and the display is `card1`. The player picks the card with a connected output (or set `card`).
* HDMI-A-1 is the port next to the USB-C power socket.
* Tested on a real Pi 3 B+ (desktop, one 800×480 DSI display, 2026-12-23), touch not tried. Not yet tested on a real Pi 4/5: the console, DRM leases and mirror mode are built but unverified. See `players/README.md`.
