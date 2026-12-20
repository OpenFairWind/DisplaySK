# DisplaySK player: Linux PCs

A DisplaySK display on any Linux machine, in one of three forms:

* on the desktop: a window, or full screen with `fullscreen = yes` (F11 toggles it)
* full screen from a text console, through DRM/KMS
* full screen through the framebuffer (`backend = fbdev`)

Ready-built: `displaysk-player-linux-x86_64.tar.gz` and `-arm64.tar.gz` in the [releases](https://github.com/OpenFairWind/DisplaySK/releases) (built on Debian bookworm: they run on Debian 12, Raspberry Pi OS bookworm, Ubuntu 23.04 and newer; they need SDL2 and libdrm). Or build it:

```sh
sudo apt install build-essential cmake ninja-build pkg-config libsdl2-dev libdrm-dev   # Debian/Ubuntu
./build.sh                                  # -> build/displaysk-player
./build/displaysk-player --server 192.168.1.10:3000 --id cabin
```

On a machine without the build tools, use `./build.sh --docker amd64` (or `arm64`).

* Desktop autostart: copy `displaysk-player.desktop` to `~/.config/autostart/` and put the settings in `~/.config/displaysk/player.conf`.
* Console service: `sudo sh ../common/install-linux.sh build/displaysk-player <your.conf>`, with `backend = drm` in the conf.
* `turn-window = yes` (the default here) makes a portrait layout open a portrait window.
* With NetworkManager running and a Wi-Fi device, the Settings screen scans and joins networks as on the board (`network = networkmanager`, or `auto`). Without them, it shows the system's address only (`network = system`).
* For two monitors, see `dual` in `players/README.md`.
