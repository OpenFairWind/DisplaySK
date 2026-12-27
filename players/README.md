# DisplaySK players

A player is a DisplaySK display that runs on a computer, a phone or a tablet
instead of the ESP32-P4 board. Each player runs the firmware's own code, unchanged:

* `firmware/main/ui.c`: pages, widgets, swipes, the focus frame for keyboards
* `firmware/main/settings_ui.c`: the Settings screen
* `firmware/main/layout.c`: the layout model and unit formatting
* `firmware/main/sk_client.c`: the Signal K client (announce, subscriptions, PUTs, access request, server chosen on the screen or found by mDNS)

So a player looks and behaves like the board. It announces itself on
`displays.announce`, gets its layout and page from the DisplaySK Editor plugin,
appears in DisplaySK Remote, and sends touch events back. Each player is one
DisplaySK with one display id. A machine with two independent HDMI outputs runs
two players.

The design (shim, threads, two outputs, NetworkManager, packaging) is in
[docs/players.md](../docs/players.md). Ready-built packages for every target are
attached to each [release](https://github.com/OpenFairWind/DisplaySK/releases).

<p>
<img src="../docs/players/player-page2.png" width="180" alt="Wind page">
<img src="../docs/players/player-instruments.png" width="320" alt="Drawn widgets: the Wind page">
<img src="../docs/players/player-settings-system.png" width="180" alt="Settings, network set by the OS">
<img src="../docs/players/player-settings-wifi.png" width="180" alt="Settings, Wi-Fi through NetworkManager">
</p>

<p>
<img src="../docs/players/player-iphone-wind.png" width="130" alt="The Wind page on an iPhone">
<img src="../docs/players/player-android-sail.png" width="126" alt="The Sail page on an Android phone">
<img src="../docs/players/player-ipad-nav.png" width="195" alt="The Nav page on an iPad">
<img src="../docs/players/player-tablet-instruments.png" width="400" alt="The drawn widgets on an Android tablet">
</p>

*Top: computers and a Raspberry Pi. Bottom: an iPhone, an Android phone, an iPad and an Android tablet, in simulators
and emulators ([all their pages](../docs/players.md#4-phones-and-tablets)).*

| Folder | Hardware / OS | Screen | Input | Wi-Fi on the Settings screen |
|---|---|---|---|---|
| [`raspberry-pi-lite/`](raspberry-pi-lite/) | Pi Zero 2 W, Pi 3; Raspberry Pi OS Lite 64-bit or 32-bit, no window manager | HDMI through DRM/KMS (framebuffer as a fallback) | USB/HDMI touchscreens, mice, keyboards (`/dev/input`) | yes, through NetworkManager: scan, join, forget, as on the board |
| [`raspberry-pi/`](raspberry-pi/) | Pi 4, Pi 5 | console (DRM) or desktop (SDL); 1 or 2 HDMI outputs, mirrored or independent | `/dev/input` (console), the desktop's input (desktop) | NetworkManager when present |
| [`linux/`](linux/) | any Linux PC (x86_64, arm64) | a window or full screen (Qt), or the console (DRM, framebuffer) | the desktop's input, or `/dev/input` | NetworkManager when present, otherwise shown only |
| [`windows/`](windows/) | Windows 11 and 10, x86_64 | a window or full screen | mouse, touch, keyboard | managed by Windows (shown only) |
| [`macos-arm64/`](macos-arm64/) | Macs with Apple silicon, macOS 12+ | a window or full screen | mouse, trackpad, keyboard | managed by macOS (shown only) |
| [`macos-intel/`](macos-intel/) | Intel Macs, macOS 12+ | a window or full screen | mouse, trackpad, keyboard | managed by macOS (shown only) |
| [`android/`](android/) | phones and tablets, Android 9+, arm64 | full screen | touch, keyboard | managed by Android (shown only) |
| [`ios/`](ios/) | iPhone and iPad, iOS / iPadOS 16+ (you sign the app) | full screen | touch, keyboard | managed by iOS (shown only) |

## How it is built

Linux, Windows, macOS, Android, iOS and iPadOS are one Qt C++ application, [`qt/`](qt/README.md). The
Raspberry Pi players draw through DRM, the framebuffer or SDL, in C. All of them share `common/`:

```
players/common/
  core.cmake  the sources below, LVGL, cJSON, mbedTLS and the version, for both CMake projects
              (CMakeLists.txt here: Raspberry Pi; ../qt/CMakeLists.txt: the Qt application)
  src/        player_app.c (start-up as firmware/main/main.c), main.c (Raspberry Pi),
              player_config.c (settings),
              net_player.c (net.h: addresses, route changes, NetworkManager Wi-Fi),
              backend_sdl.c, backend_drm.c, backend_fbdev.c, input_evdev.c (Linux input),
              blit.c (rotation in software, as esp_lvgl_port), supervisor.c (dual independent),
              test_hook.c (--test-stdin, --test-file: scripted input + snapshots)
  shim/       the ESP-IDF calls the firmware sources use, on POSIX and Windows:
              FreeRTOS (threads, mutexes, queues), esp_log, esp_timer, NVS (a JSON file),
              esp_websocket_client (ping/pong, reconnect), esp_http_client, both plain or TLS
              (shim_conn.c, mbedTLS), mdns (PTR browse; on macOS and iOS through Bonjour),
              and sdkconfig.h, which maps CONFIG_MAST_* to the run-time settings
  docker/     build containers: Debian bookworm (= Raspberry Pi OS), its armhf cross compiler
              (32-bit Raspberry Pi OS) and Fedora's MinGW-w64 Qt for Windows
  test/       test_player.c (host tests), fake-nmcli (NetworkManager stand-in), run.sh,
              smoke.sh (headless run of a build), page-jump.js (the page chosen stays), quick-change.js (the last of two quick changes stays), tls.js (wss:// with its own server),
              mdns.py (which server is chosen; in a container), screenshots.sh (docs/players/;
              phones and tablets: ../qt/test/screenshots-mobile.sh)
  package.sh  release packages (tar.gz for Linux, zip for Windows and macOS, apk, ipa)
```

LVGL 9.6 is configured as in the host simulator (`host-test/sim/run.sh`), but
with 32-bit colour. The build scripts reuse the simulator's LVGL and cJSON
trees when they are there. Otherwise CMake downloads LVGL v9.6.0 and
cJSON v1.7.19. TLS is mbedTLS 3.6.8 (the LTS branch in ESP-IDF 5.5), always
downloaded and linked statically (`-DMBEDTLS_DIR=` for a local copy). The macOS, Windows and mobile packages have Qt inside; the
Linux one uses the distribution's.

The board's ESP-IDF build is not affected: `players/` is a separate CMake
project. The firmware has two small additions for the players. In `net.h` it
has `NET_WIFI_SYSTEM`, the state for a network that the operating system
manages. `settings_ui.c` shows that state, hides the Wi-Fi list for it, and
uses `MAST_FIXED_SERVER_TEXT`.

## Settings

Settings are read in this order: the defaults, then the config file, then the
command line. Each setting works as `name = value` in the file or as
`--name value` on the command line.

The default config file:

* Linux: `/etc/displaysk/player.conf` if it exists, otherwise `~/.config/displaysk/player.conf`
* macOS: `~/Library/Application Support/DisplaySK/player.conf`
* Windows: `%APPDATA%\DisplaySK\player.conf`
* Android, iOS, iPadOS: none; use the Settings screen ([`qt/README.md`](qt/README.md#phones-and-tablets))

Use `--config FILE` to read a different file.

| Setting | Board equivalent | Meaning |
|---|---|---|
| `id` | `MAST_DISPLAY_ID` | display id, `^[a-z0-9_]{1,15}$`; default: from the host name (phones and tablets: made up at the first start). It also names the data folder. An id set later on the Settings screen or by Rename in the editor is saved in that folder and used instead (the start-up line still shows this one) |
| `server` (`host[:port]`, or `wss://host[:port]` with SSL on: [docs/tls.md](../docs/tls.md)), `token` | `MAST_SK_HOST/PORT/TLS`, `MAST_SK_TOKEN` | a fixed server and token; default: the Settings screen, then mDNS, then the device access request |
| `rotation-offset` | `MAST_ROTATION_OFFSET` | for panels whose native orientation is portrait |
| `touch-swap-xy`, `touch-invert-x`, `touch-invert-y` | the same | touchscreen mapping (`/dev/input`) |
| `swipe-min-px`, `long-press-ms` | `MAST_TOUCH_SWIPE_MIN_PX`, `MAST_TOUCH_LONG_MS` | gestures |
| `backend` | | `qt` (Linux, Windows, macOS), `sdl` (Raspberry Pi desktop), `drm` or `fbdev`. In a Qt player `sdl` also means `qt` |
| `size` | (HDMI mode) | panel size, default `1280x720`; DRM picks this mode and centres the layout if the screen cannot show it |
| `output`, `output2` | | display index (`0`, `1`; in a Qt player also its name) or DRM connector (`HDMI-A-1`); `fbdev`: `/dev/fbN` in dual mode |
| `dual` | | `off`, `mirror` (the same picture on two outputs, one DisplaySK) or `independent` (one DisplaySK per output) |
| `id2`, `input2` | | the second display of `dual = independent` (default id: `<id>_2`) |
| `input`, `input-exclude` | | `/dev/input` devices to use: parts of a name or path, comma separated |
| `fullscreen`, `turn-window`, `window-frame`, `hide-cursor` | | the window. With `turn-window = yes`, a portrait layout turns the window instead of the picture. F11 toggles full screen |
| `network` | | `auto`, `networkmanager` or `system` (the Settings screen shows the OS's address, with no Wi-Fi list) |
| `card`, `fbdev` | | DRM device (default: the first with a connected output), framebuffer device |
| `data-dir` | NVS | the stored token, the server chosen on the screen, its TLS certificate's fingerprint and a pending access request, kept in `<data-dir>/<id>/nvs.json`; the splash screen image from the editor in `<data-dir>/<id>/splash.bin` (the board's `splash` partition) |
| `verbose`, `test-stdin`, `test-file` | | debug log; scripted tests (see below) |

## Two HDMI outputs (Raspberry Pi 4/5, PCs)

* `dual = mirror`: one DisplaySK, the same picture on both outputs. With DRM, each output gets its own buffer, and the picture is centred if the modes differ. On a desktop, there is one window per monitor.
* `dual = independent`: two DisplaySKs with their own ids, layouts, pages and Settings screens. The firmware UI keeps its state in statics, so the player runs a small supervisor that starts one player process per output and restarts either one if it stops. With DRM, the supervisor holds the card and leases each output (connector, CRTC and primary plane) to its own process, using DRM leases. On a desktop, each process opens a full-screen window on its own monitor. Use `input` and `input2` to say which touchscreen and keyboard belong to which screen.

## Tests

```sh
players/common/test/run.sh --docker      # host tests: nmcli parsing, Linux keys -> firmware key logic, settings
players/common/test/smoke.sh BIN OUT [host:port]   # headless run: page snapshot, F2 -> Settings, quit (CI runs it on every target)
node players/common/test/tls.js BIN SIGNALK_SERVER OUT   # wss://, access request, changed certificate, refused token, with its own server
players/common/test/instruments.sh BIN OUT host:port     # the drawn widgets and the autopilot (needs a test server and boat.js)
players/common/test/x362.sh BIN OUT host:port            # switches, dimmers, tabs and the boat's drawings (needs demo/run.sh); BIN can be a debug .apk
players/qt/test/smoke-ios.sh, smoke-android.sh           # the smoke test in a simulator, an emulator or on a device
players/qt/test/mdns-android.sh APK OUT PORT             # Android emulator: the app as installed finds the server by mDNS
players/common/test/mdns-apple.py BIN OUT PORT           # the same with Bonjour, on this Mac only
APP=app-or-apk players/qt/test/app-player.py OPTIONS     # an app with a desktop player's command line: use it as BIN above
players/qt/test/sideways-android.py                      # Android emulator: opened with the phone on its side
players/qt/test/screenshots-mobile.sh                    # the phones' and tablets' pictures in docs/players/
```

`--test-stdin yes` (or `--test-file FILE`) drives a real build from a script on stdin:

* `tap X Y [MS]`, `press X Y`, `move X Y`, `release`: touch input at screen coordinates
* `key CODE` (`hid_boot.h` codes, for example 258 = F2, 27 = Esc), `text STRING`: keyboard input
* `wait MS`
* `snap FILE.ppm`: save a snapshot of the screen
* `quit`

`QT_QPA_PLATFORM=offscreen` runs a Qt player without a screen, `SDL_VIDEODRIVER=dummy` the SDL back-end.

CI builds every target on every push, in Debian bookworm for Linux (x86_64,
arm64, and armhf cross-compiled and started under `qemu-arm`), on real Windows and
macOS (arm64 and Intel) runners, and runs `smoke.sh` on each: on Linux x86_64
against signalk-server 2.38.0 with the plugin, and there `tls.js` and `x362.sh` too. The Android app runs its smoke
test in an emulator, the iOS app in an iPhone and an iPad simulator. The Mac and iOS jobs can run on our own
Mac ([docs/reproducibility.md §3.7](../docs/reproducibility.md#37-everything-at-once)); the Intel build is then tested under Rosetta.

The **Qt application** (2026-12-23, signalk-server 2.38.0, 0 warnings in our sources):

* **macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64 (Docker)**, headless: `smoke.sh` with a server, `tls.js`, `instruments.sh`. Linux arm64 also as a full-screen X11 window under Xvfb, `mdns.py`, and the Wi-Fi flow with the fake `nmcli`.
* **Windows** (cross-built, under Wine 8), headless: `smoke.sh` over `ws://` and `wss://`, `instruments.sh`.
* **Android** (emulator, Android 15 arm64): `smoke-android.sh`; then taps, swipes, Settings by a tap on the title, Back, rotation, background and return, on the emulator's screen. Two faults found there and fixed: a very quick tap was lost, and parts of older pages stayed on the screen.
* **iPhone 16 Pro and iPad Pro 11" simulators** (iOS 18.4): `smoke-ios.sh`, and their screens looked at. The simulator runs came before the quick-tap fix, which is in the code all the Qt players share.
* **Phones and tablets again** (2026-12-26): iPhone 16 Pro and iPad Pro 11" simulators (iOS 18.4), Pixel 9a and Pixel Tablet emulators (Android 15). The default layout's four pages, Settings, and the drawn widgets in landscape, changed by scripted keys; the pictures in the documentation come from these runs.
* **Switch panel widgets and boat drawings** (0.6.0, 2026-12-27): `x362.sh` against the [demo](../demo/README.md) on macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64 and the Raspberry Pi build (Docker) and Windows (Wine): the pages by their tabs, lights switched and dimmed, the shore limit and the inverter, all carried out by the demo boat. `smoke-ios.sh` with the same pages in iPhone 16 Pro and iPad Pro 11" simulators (iOS 18.4). `smoke.sh` and `instruments.sh` again on the same builds (Windows: `instruments.sh` only), `tls.js` on macOS arm64. The Lite builds only with `--help`. Android: next point.
* **Android 0.6.0** (2026-12-27, Pixel 9a and Pixel Tablet emulators, Android 15): `smoke-android.sh`, `x362.sh` with the demo, and Android's own touch events: tabs, a switch, a dragged dimmer, a swipe, Home and back. Fixed there: opened with the phone held sideways, the picture stayed in a corner, cut off, until the phone was turned (`sideways-android.py`). The release APK was only started, without a server.
* **What had not been tested** (2026-12-27, 0.6.0, after the page-swipe and Settings changes of that day, 0 warnings): `x362.sh` on macOS arm64 (security on) and Intel, Linux arm64 and x86_64, the Raspberry Pi build and Windows (Wine); `tls.js`, now with an expired token too, on macOS arm64, the Raspberry Pi build (Docker), Windows (Wine) and, through `app-player.py`, Android and the iPhone. Android: the release APK found a server by mDNS and showed its layout; the `armeabi-v7a` APK was only built. iPhone simulator (iOS 18.4): mDNS, taps, a dragged dimmer, swipes, rotation, opened sideways (right, 3 times of 3), Home and back; iPad simulator: `x362.sh`. Found on the iPhone and fixed for every display: one long swipe turned two pages.
* **Raspberry Pi 3 B+, 0.6.0** (2026-12-27, the `raspberry-pi` arm64 build, Wi-Fi, the demo on another computer): `smoke.sh` and `x362.sh` on the Pi itself, SDL without a screen; the fbdev back-end started on its 16-bit framebuffer. A quick tap during a repaint was lost by the SDL and evdev input: fixed. DRM now scales the picture to small screens: on its 800×480 DSI screen without a desktop, 1280×768 scaled to 800×480, and a tab, a swipe and a switch worked through `/dev/input` (touches made by a script; the DRM picture was not looked at). The same demo with SDL on that screen: picture and finger confirmed by the user. With the SD card protected (`common/protect-sd.sh`), a player updated and the plug pulled: back by itself with its settings.
* **Raspberry Pi builds** (still C and SDL/DRM, rebuilt after the shared code was split): `smoke.sh` over `wss://` and `instruments.sh` on the Pi 4/5 build in Docker; the Lite builds only compiled (arm64 also `--help`).

The **earlier desktop players**, SDL instead of Qt, same firmware sources, tested by hand (2026-12-20, unless another date is given) against signalk-server 2.38.2 (Docker, security
off, sample NMEA data, this repository's plugin):

* **macOS arm64**: announce, layout (4 pages, 19 widgets, 16 paths), live values, swipe, tap on the title → Settings, F2 → Settings, arrows → focus frame (it starts on Server, as there is no Wi-Fi list), Esc, → = next page. `turn-window` shows a portrait window. The Settings screen shows the OS network with no Wi-Fi list.
* **macOS Intel**: the x86_64 build (bundled SDL) runs under Rosetta. Same announce, layout and snapshot.
* **Linux arm64** (Debian bookworm container, the Pi build): the same through SDL. With the fake `nmcli`, the Settings screen goes through the whole Wi-Fi flow: scan list (duplicates merged, hidden networks left out, escaped `:`), password typed on the keyboard, a wrong password shown as "wrong password?", the right one joins and Forget appears. The exact `nmcli` calls were checked.
* **Windows x86_64** (MinGW build, run under Wine 8 in an amd64 container): announce, layout, Settings, data folder.
* **Drawn widgets** (0.5.0, 2026-12-22, signalk-server 2.38.0, SDL dummy driver, `common/test/instruments.sh`): on macOS arm64, macOS Intel (Rosetta), Linux arm64 and x86_64, the Raspberry Pi build (both Docker) and Windows (Wine), the six pages of `examples/instruments.mdl`, a tap on the charger selector that changes the mode on the server, the timer, and the autopilot controls against a pretend autopilot (STANDBY, a mode with its second tap, +10°, a refused tack). The Raspberry Pi Lite builds were compiled; without a screen they cannot show a page.
* **Display id** (2026-12-20, signalk-server 2.38.0 with this repository's plugin, SDL dummy driver): on macOS arm64, macOS Intel (Rosetta), Windows (Wine), Linux x86_64 and the Raspberry Pi build (arm64, Docker), the same scripted run: Rename from the editor's REST route while the player runs (`display id: x -> x_2 (saved on this display)`, reconnected), the saved id used at the next start, Settings → Display id → **Firmware's** back to `--id`; the Settings header shows `Firmware 0.4.0 - <target>`. The Raspberry Pi Lite builds (arm64, and armhf under `qemu-arm`) have no SDL back-end and start Signal K only with a screen: they were checked to read a saved id at start.
* **TLS** (2026-12-23, signalk-server 2.38.0 with a self-signed certificate): with security on, `common/test/tls.js` on macOS arm64, macOS Intel (Rosetta), Linux arm64 and the Raspberry Pi build (both Docker): access request over https, approval, layout over `wss://`, restart, a changed certificate refused and then trusted by keyboard, a revoked token dropped and asked for again. With security off, `smoke.sh` over `wss://` on macOS arm64, Linux arm64 and x86_64, the Raspberry Pi build (Docker) and Windows (Wine). The Raspberry Pi Lite builds were compiled and started with `--help` only.
* **Security on** (2026-12-23, signalk-server 2.38.0, macOS arm64, SDL dummy driver): access requested and approved, the stored token used at the next start, a revoked token asked for again, a read-only one shown as "READ-ONLY ACCESS".
* **Every target with the current firmware** (2026-12-23, `main` at `2b5adbd`, after the TLS and refused-token changes; signalk-server 2.38.0): all eight builds have 0 warnings in our sources. `smoke.sh` over `ws://` and `instruments.sh` pass on macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64, the Raspberry Pi build (Docker) and Windows (Wine); `smoke.sh` over `wss://` on Linux x86_64, the Raspberry Pi build and Windows; `mdns.py` on Linux arm64. The Raspberry Pi Lite builds were only started with `--help` (armhf under `qemu-arm`).
* **Raspberry Pi 3 B+** (2026-12-23, the `raspberry-pi` arm64 build, 0.5.0 then 0.5.1; Raspberry Pi OS trixie 64-bit with its labwc desktop, 800×480 DSI display, Wi-Fi; signalk-server 2.31.1 in Docker with security on): full-screen window scaled from 1280×720, access requested and approved, layout (4 pages, 19 widgets, 16 paths) and live values, Settings with the Wi-Fi list from NetworkManager, about 10 % CPU. 0.5.0 started by itself after a reboot, and a stopped player was started again by `lwrespawn`. Seen in screenshots taken on the Pi. Then without the desktop, SDL on the console (`SDL_VIDEODRIVER=kmsdrm`, a systemd service): starts at boot (43.9 s instead of 52.9 s, 221 MB of memory used instead of 377 MB), the picture scaled to the display, touch confirmed by hand with the fix made after 0.5.1 (0.5.1 ignores touches there: SDL gives them no window and makes no mouse events from them).

Not tested (Docker has no vkms, framebuffer or uinput):

* the Qt players by hand in a real window on macOS, Windows or a Linux desktop (Wayland included), and on two monitors
* a real iPhone, iPad or Android device; iOS 26 or later; the 32-bit Android app (only built)
* mDNS on macOS: the player needs the Local Network permission, which only a person can give
* the DRM back-end on HDMI, and for long; fbdev on a screen
* DRM leases for two independent HDMI outputs
* a touchscreen on a real Raspberry Pi
* joining a Wi-Fi network through NetworkManager with a real Wi-Fi chip
* TLS on a real Raspberry Pi
