# DisplaySK player: Raspberry Pi Zero 2 W and Raspberry Pi 3 (no window manager)

This player turns a Pi into a DisplaySK display that works like the ESP32-P4 board:

* the same pages, swipes and touch events
* the same Settings screen, opened by a tap on the page title, a 3 s hold or F2: firmware version, Wi-Fi scan and join, the Signal K server, the display id (also renamable from the editor), access status
* the same keyboard use

The player draws straight on the HDMI output (DRM/KMS). It reads touchscreens,
mice and keyboards from `/dev/input`, and it joins Wi-Fi through NetworkManager.

**Starting from an empty SD card?** Follow [A Raspberry Pi Lite player, from an empty card to the boat](../../docs/raspberry-pi-image.md).

## Install

**Ready-built:** download the package for your Raspberry Pi OS from the [releases](https://github.com/OpenFairWind/DisplaySK/releases):
`displaysk-player-raspberry-pi-lite-arm64.tar.gz` for 64-bit, `-armhf.tar.gz` for 32-bit
(`uname -m` says `aarch64` or `armv7l`). Then, for example on 32-bit:
```sh
tar xzf displaysk-player-raspberry-pi-lite-armhf.tar.gz
cd displaysk-player-raspberry-pi-lite-armhf/raspberry-pi-lite
sudo ./install.sh && sudo systemctl start displaysk-player
```
The 32-bit build is ARMv7: it runs on the Pi Zero 2 W and the Pi 3 (and later), not on
the original Pi Zero W or Pi 1.

**From source:**

1. Write **Raspberry Pi OS Lite** (bookworm or later), 64-bit (or 32-bit), with Raspberry Pi Imager. You can set Wi-Fi there, or later on the display's Settings screen.
2. On the Pi:
   ```sh
   sudo apt install build-essential cmake ninja-build pkg-config libdrm-dev git
   git clone https://github.com/OpenFairWind/DisplaySK.git && cd DisplaySK/players/raspberry-pi-lite
   ./build.sh            # ~10 min on a Zero 2 W (LVGL is downloaded on the first build)
   sudo ./install.sh     # service "displaysk-player", user "displaysk", /etc/displaysk/player.conf
   sudo systemctl start displaysk-player
   ```
   To build on another machine with Docker instead, run `./build.sh --docker arm64` (or `armhf` for 32-bit, cross-compiled, no emulation) and copy `build-arm64/displaysk-player` (or `build-armhf/`) to the Pi, into `build/` next to `install.sh`.
3. Edit `/etc/displaysk/player.conf` if you need to (display id, a fixed server, touch mapping), then run `sudo systemctl restart displaysk-player`.

You don't need to type the server or the Wi-Fi password on the Pi. Tap the page
title and use the Settings screen, as on the board.

## Switching off by cutting the power

On a boat the display usually loses its power with the breaker, and a write cut short can damage the SD card's file
system. Once everything is installed and working:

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

## Notes

* The service stops the login prompt on tty1 (`Conflicts=getty@tty1.service`). The player grabs the keyboard, so keys don't reach the console. To get a shell, use SSH, or stop the service.
* The panel is 1280×720 by default (`size`), as on the board. A screen that can't show that mode gets its preferred mode, and the display hardware scales the picture to fit (centred, not scaled, where the hardware can't). For an 800×480 screen use `size = 1280x768`: the same shape, so no black borders.
* Wi-Fi chosen on the screen becomes the NetworkManager connection **DisplaySK**, with priority 100. Forget deletes it. A network set up by Raspberry Pi Imager (`preconfigured`) is kept and used when DisplaySK's network is gone.
* The polkit rule in `/etc/polkit-1/rules.d/50-displaysk-networkmanager.rules` lets the `displaysk` user manage NetworkManager.
* Pi Zero 2 W: the CPU is slow, so the software rotation for portrait layouts costs frame rate. It's fine for instruments; swipes are less smooth than on the P4.
* Log: `journalctl -u displaysk-player -f`. Lines have the same format as the board's serial log (`I (1234) sk: connected`).
* A Pi 3 with the Raspberry Pi OS desktop: use the [`raspberry-pi`](../raspberry-pi/README.md) player, which also runs in a window.
* This build is not yet tested on a real Pi; the same DRM and touch code ran in the `raspberry-pi` build on a Pi 3 B+ (built and tested in a Debian bookworm arm64 container; see `players/README.md`).
