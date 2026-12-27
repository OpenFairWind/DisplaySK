# DisplaySK player: Raspberry Pi 4 and Raspberry Pi 5

Pi 4 and Pi 5 have two micro-HDMI outputs, and you can run the player in one of seven set-ups:

| Set-up | Config (`conf/`) | What you get |
|---|---|---|
| console, one screen | `console-single.conf` | as on [`raspberry-pi-lite`](../raspberry-pi-lite/): full screen through DRM, `/dev/input`, Wi-Fi on the Settings screen |
| console, one small touchscreen (800×480) | `console-small.conf` | the same, on a 1280×768 panel scaled to the screen |
| console, two screens mirrored | `console-mirror.conf` | one DisplaySK, the same picture on HDMI-A-1 and HDMI-A-2 |
| console, two independent screens | `console-independent.conf` | two DisplaySKs (e.g. `cockpit` and `helm`), each with its own layout, page and Settings; each HDMI output is leased (DRM lease) to its own player process |
| desktop, one screen | `desktop.conf` | a full-screen window, started with the desktop |
| desktop, mirrored | `desktop-mirror.conf` | one window per monitor, the same picture (or use the desktop's own mirroring) |
| desktop, independent | `desktop-independent.conf` | two full-screen windows, one DisplaySK each |

For a console player from an empty SD card, follow [the guide](../../docs/raspberry-pi-image.md) with this folder's player.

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

Every set-up scales the picture to the screen. Keep `size = 1280x720`, or use `1280x768`, which has
the shape of an 800×480 display and leaves no black borders. With `size = 800x480`, Settings and the
usual layouts do not fit. The [demo](../../demo/README.md#on-a-small-touchscreen) has pages made for such a
display, with large targets. All this also suits a Raspberry Pi 3.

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

### Without the desktop

Use `conf/console-small.conf` (DRM). SDL can draw on the console too, also scaled. Compared with the desktop, a
Pi 3 B+ booted in 44 s instead of 53 s and used 221 MB of memory instead of 377 MB. It is the
console set-up (`displaysk-player.service`) with two changes:

* in the player's configuration: `backend = sdl`, `fullscreen = yes`, `size = 1280x720`;
* in the service: `Environment=SDL_VIDEODRIVER=kmsdrm`.

The Pi must start without the desktop, which otherwise holds the screen:
`sudo systemctl set-default multi-user.target`. Touch needs a player newer than 0.5.1, which
ignores the touchscreen in this mode.

## Switching off by cutting the power

On a boat the display usually loses its power with the breaker, and a write cut short can damage the SD card's file
system. Once everything is installed and working (console set-up; with the desktop, the player's own settings in the home folder are not kept):

```sh
sudo sh ../common/protect-sd.sh on      # restarts the Pi
```

* The card becomes read-only (`overlayroot`, as raspi-config's *Overlay File System*, and `/boot/firmware`). The system runs on a copy in memory.
* What you change on the display is kept: its settings, the Signal K token and the Wi-Fi network. They are written to the card within about 10 seconds, and at a proper shutdown; only then is it writable. **Wait half a minute after changing a setting** before you cut the power.
* Any other change on the Pi is gone at the next start, and automatic update checks are off. To update the player, unpack the new release and run `sudo displaysk-protect-sd update` with its `raspberry-pi…` folder: it tries the new player on the screen, goes back if it does not keep running, and then writes it to the card. No restart of the Pi. `sudo displaysk-protect-sd update back` returns to the one before.
* For system updates: `sudo displaysk-protect-sd off` (restarts), update, then `sudo displaysk-protect-sd on`.
* `displaysk-protect-sd status` shows the state. A Pi has no clock: without a network it starts at the time of the last saved change.
* If it does not start any more: put the card in a computer and delete `overlayroot=tmpfs ` from `cmdline.txt`.

This lowers the risk, but nothing protects a poor card or a weak supply: `vcgencmd get_throttled` should say `0x0`.

## Two independent screens

* Each display has its own id (`id`, `id2`) and data folder: its token, the server chosen on its Settings screen, a display id set there or by Rename in the editor (used instead of `id`/`id2` until **Firmware's**) and any pending access request. In the plugin they are two displays.
* Touchscreens and keyboards: with `input = …` and `input2 = …` (parts of the device name, or of the path in `/dev/input/by-path/`), each player takes only its own devices. Without them, the first player grabs every device.
* On the desktop, the window under the mouse or touch receives the input, as with any application.
* If one player stops, the supervisor starts it again after 2 s. The other keeps running.

## Notes

* Pi 5: `/dev/dri/card0` is the 3D unit and the display is `card1`. The player picks the card with a connected output (or set `card`).
* HDMI-A-1 is the port next to the USB-C power socket.
* Tested on a real Pi 3 B+ (one 800×480 DSI display, 2026-12-23), on the desktop and, with touch, with SDL on the console. Not yet tested on a real Pi 4/5; the DRM back-end, DRM leases and mirror mode are built but unverified. See `players/README.md`.
