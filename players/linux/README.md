# DisplaySK player: Linux PCs

A DisplaySK display on any Linux machine, in one of three forms:

* on the desktop, with Qt ([`players/qt`](../qt/README.md)): a window, or full screen with `fullscreen = yes` (F11 toggles it)
* full screen from a text console, through DRM/KMS
* full screen through the framebuffer (`backend = fbdev`)

Ready-built: `displaysk-player-linux-x86_64.tar.gz` and `-arm64.tar.gz` in the [releases](https://github.com/OpenFairWind/DisplaySK/releases) (built on Debian bookworm: they run on Debian 12, Raspberry Pi OS bookworm, Ubuntu 23.04 and newer). They use the distribution's own Qt 6 (6.4 or later) and libdrm:

```sh
sudo apt install libqt6gui6 libqt6dbus6 qt6-qpa-plugins qt6-wayland libdrm2     # Debian/Ubuntu
```

Or build it:

```sh
sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev libgl-dev libdrm-dev   # Debian/Ubuntu
./build.sh                                  # -> build/displaysk-player
./build/displaysk-player --server 192.168.1.10:3000 --id cabin
```

On a machine without the build tools, use `./build.sh --docker amd64` (or `arm64`).

* Desktop autostart: copy `displaysk-player.desktop` to `~/.config/autostart/` and put the settings in `~/.config/displaysk/player.conf`. For its icon, copy `displaysk-player.png` to `~/.local/share/icons/`.
* A `player.conf` with `backend = sdl`, written for 0.5.1 or earlier, still works: here `sdl` means the Qt window.
* Console service: `sudo sh ../common/install-linux.sh build/displaysk-player <your.conf>`, with `backend = drm` in the conf.
* `turn-window = yes` (the default here) makes a portrait layout open a portrait window.
* With NetworkManager running and a Wi-Fi device, the Settings screen scans and joins networks as on the board (`network = networkmanager`, or `auto`). Without them, it shows the system's address only (`network = system`).
* For two monitors, see `dual` in `players/README.md`.
