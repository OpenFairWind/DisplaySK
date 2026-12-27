# Players: DisplaySK on computers, phones and tablets

A **player** is a DisplaySK display that runs on a computer, a phone or a tablet instead of the ESP32-P4:
a Raspberry Pi behind the chart table, a PC at the nav station, a Mac in the saloon, an iPad in the cockpit.
The plugin, the editor and the remote can't tell a player from a board. Each player
announces itself, receives a layout, sends touch events and appears in the Displays tab.

This document covers the players' architecture, process model, data flow, configuration
schema and packaging. The user guide for each target is the README in its folder under
[`players/`](../players/). For the protocol all displays share, see
[data-flow.md](data-flow.md); for the firmware design the players reuse, see
[architecture.md](architecture.md).

| Target | Runs on | Screen | Network on the Settings screen |
|---|---|---|---|
| [`raspberry-pi-lite`](../players/raspberry-pi-lite/) | Pi Zero 2 W, Pi 3: Raspberry Pi OS Lite, 64- or 32-bit | DRM/KMS full screen, no window manager | Wi-Fi scan and join (NetworkManager) |
| [`raspberry-pi`](../players/raspberry-pi/) | Pi 4, Pi 5 | console (DRM) or desktop (SDL); one HDMI output, two mirrored, or two independent | NetworkManager, or the desktop's |
| [`linux`](../players/linux/) | Linux PCs, x86_64 or arm64 | Qt window or full screen; DRM; fbdev | NetworkManager when present |
| [`windows`](../players/windows/) | Windows 11 and 10, x86_64 | Qt window or full screen | set in Windows |
| [`macos-arm64`](../players/macos-arm64/), [`macos-intel`](../players/macos-intel/) | macOS 12+ | Qt window or full screen (`.app`) | set in macOS |
| [`android`](../players/android/) | Android 9+, arm64 | Qt, full screen (`.apk`) | set in Android |
| [`ios`](../players/ios/) | iPhone and iPad, iOS / iPadOS 16+ | Qt, full screen (one app for both) | set in iOS |

All but the two Raspberry Pi targets are **one Qt C++ application**, [`players/qt`](../players/qt/README.md).

<p>
<img src="players/player-page1.png" width="200" alt="Sail page on a player">
<img src="players/player-page2.png" width="200" alt="Wind page on a player">
<img src="players/player-page3.png" width="200" alt="Nav page on a player">
<img src="players/player-settings-system.png" width="200" alt="Settings on a desktop player">
</p>

<p>
<img src="players/player-instruments.png" width="405" alt="The Wind page with drawn widgets on a player">
<img src="players/player-instruments-power.png" width="405" alt="The Power page: batteries, tanks and a charger selector">
</p>

*The macOS player against signalk-server 2.38.0 with sample NMEA data and the default
layout: the Sail, Wind and Nav pages, and the Settings screen, where the network is set by
the operating system and the server by the player's settings. Below, the drawn widgets. Phones and tablets: [§4](#4-phones-and-tablets).*

## 1. Design goal: the same display, not a look-alike

Two implementations of one display would drift apart: a fix to the swipe logic, a new
widget, a change in the access-request flow would have to be made twice. So a player
compiles the **firmware's own sources, unchanged**:

| From `firmware/main/` | What it does in a player |
|---|---|
| `ui.c` | pages, widgets, swipes, taps, sliders, page indicator, night palette, rotation, keyboard navigation |
| `settings_ui.c` | the Settings screen: network, Wi-Fi scan and join, Signal K server, access status, Portrait/Landscape |
| `layout.c` | layout JSON v2, unit conversion and formatting, commands |
| `sk_client.c`, `sk_access.c`, `sk_url.c`, `sk_pin.c`, `sk_tls.c` | WebSocket, announce, subscriptions, PUT, server choice (screen > config > mDNS), device access request |
| `keynav.c`, `hid_boot.c` | arrow-key navigation; keyboard keys (evdev keys are turned into USB boot reports first) |
| `fonts/` | the digit fonts |

What differs from the board is underneath: the RTOS, the network stack, the display and
input drivers. The firmware reaches all of those through a small set of ESP-IDF APIs, and
[`players/common/shim/`](../players/common/shim/) provides them on POSIX and Windows.

```mermaid
flowchart TB
  subgraph FW["firmware/main (unchanged)"]
    UI[ui.c / settings_ui.c / keynav.c]
    SKC[sk_client.c / sk_access.c / sk_url.c]
    LM[layout.c]
  end
  subgraph SHIM["players/common/shim: ESP-IDF on threads"]
    RT[FreeRTOS tasks, queues, semaphores<br/>esp_timer, esp_log<br/>shim_rtos.c, plat.c]
    NVS[nvs_* : data-dir/id/nvs.json<br/>shim_nvs.c]
    WS[esp_websocket_client: ws://, wss://, ping/pong, reconnect<br/>shim_ws.c, shim_conn.c]
    HTTP[esp_http_client<br/>shim_http.c]
    MD["mdns_query_async: _signalk-wss._tcp, _signalk-ws._tcp<br/>shim_mdns.c, shim_mdns_apple.c (Bonjour)"]
    CFG[sdkconfig.h: CONFIG_MAST_* from the player's config]
  end
  subgraph SRC["players/common/src"]
    NET[net_player.c: net.h<br/>routes, NetworkManager via nmcli]
    BE[backend_drm.c / backend_fbdev.c / backend_sdl.c<br/>blit.c: rotation, letterbox]
    IN[input_evdev.c / SDL events]
    QT["players/qt: main, Panel, PanelWindow<br/>picture, touch, mouse, keys (C++)"]
    SUP[supervisor.c: two outputs]
    MAIN[player_app.c / player_config.c / test_hook.c]
  end
  OS[(Linux / Windows / macOS / Android / iOS<br/>Qt 6, SDL2, libdrm, sockets)]
  UI --> LM
  SKC --> LM
  SKC --> WS & HTTP & MD & NVS
  UI --> NET
  FW -. "CONFIG_MAST_*" .-> CFG
  FW --> RT
  MAIN --> UI & BE & IN
  QT --> MAIN & OS
  BE --> OS
  IN --> OS
  NET --> OS
  SHIM --> OS
```

`sdkconfig.h` is force-included into every firmware source (`-include sdkconfig.h`), as
ESP-IDF does. It maps the menuconfig options to the player's run-time settings: for example
`CONFIG_MAST_DISPLAY_ID` becomes `g_cfg.id`, and `CONFIG_MAST_SK_HOST` becomes the `server`
setting. The firmware labels a fixed server `MAST_FIXED_SERVER_TEXT`: "firmware setting" on
the board, "player setting" in a player.

## 2. Process and thread model

The firmware is a set of FreeRTOS tasks; in a player, every task is a thread. The LVGL
task becomes the main thread's loop, so the rule from CLAUDE.md §6.5 holds unchanged:
LVGL objects are touched only on that thread, and `g_layout` only under `g_layout_mtx`.

```mermaid
flowchart LR
  subgraph P["displaysk-player (one process = one DisplaySK)"]
    M["main thread<br/>lv_timer_handler + back-end events<br/>(a timer in Qt's event loop, or SDL events, or evdev polling)<br/>ui.c, settings_ui.c"]
    T["sk_tx thread (xTaskCreate)<br/>sk_client.c client_task:<br/>connect, announce, PUTs, page"]
    W["WebSocket thread (shim_ws.c)<br/>reads frames, ping/pong,<br/>calls the firmware's handler"]
    TM["timer thread (esp_timer)"]
    N["nmcli child processes<br/>(fork/exec, no shell)"]
  end
  M -- "g_layout_mtx" --- T
  W -- "deltas -> g_layout" --> T
  M -- "scan / join" --> N
```

* A **missing screen is not fatal** on the console back-ends: DRM and fbdev retry every 5 s,
  so an HDMI cable plugged in after boot, or a monitor switched on late, still gets the
  display. The systemd unit restarts a player that stops (`Restart=always`).
* LVGL's assert handler is `player_assert.h`: it logs and exits with status 4, and the
  service restarts the player. This mirrors a watchdog reset on the board.
* `esp_restart()` exits with status 3, for the same reason.
* On **iOS and Android** the system suspends an app that leaves the screen. The LVGL timer stops then; when the app
  is back, `net_player_resumed()` counts a route change, so `sk_client.c` opens a new connection
  instead of waiting for the dead one to time out.

### Two independent outputs

LVGL and `ui.c` keep their state in globals, so one process can drive only one DisplaySK.
With `dual = independent`, `supervisor.c` starts two copies of the player, one per output.
Each copy is a separate display with its own id (`id`, `id2`, default `<id>_2`), its own
`nvs.json` and its own input devices. On the console the supervisor holds DRM master and
gives each child a **DRM lease** for one connector. The child receives the lease's file
descriptor (`--drm-fd`) and cannot touch the other output.

```mermaid
sequenceDiagram
  participant S as supervisor (instance 0)
  participant K as kernel DRM
  participant A as player 1 (id cockpit)
  participant B as player 2 (id helm)
  S->>K: open /dev/dri/cardN, find HDMI-A-1 and HDMI-A-2
  S->>K: drmModeCreateLease(connector 1 + CRTC + primary plane) = F1
  S->>K: drmModeCreateLease(connector 2 + CRTC + primary plane) = F2
  S->>A: fork/exec --instance 1 --drm-fd F1 --id cockpit --input touch1
  S->>B: fork/exec --instance 2 --drm-fd F2 --id helm --input touch2
  A-->>S: exits (crash, assert)
  S->>A: restart after 2 s, 30 s after a config error (helm keeps running)
```

On the desktop, the two copies each open a full-screen window on their own monitor.
`dual = mirror` needs no second process: the DRM back-end copies each frame into a buffer per
connector, and the desktop back-ends draw the same frame into two windows. Windows and the mobile systems have no
supervisor.

## 3. Rendering and input

| Back-end | Output | Buffer | Rotation |
|---|---|---|---|
| `qt` (all but the Raspberry Pi) | a `QRasterWindow`, one per output | a `QImage`, XRGB8888, scaled by `QPainter` to whole pixels, letterboxed; only the changed part is painted (on Android the whole picture: partial updates left parts of older frames) | as `sdl` |
| `sdl` (Raspberry Pi) | window or full screen, one per output | SDL texture, XRGB8888, letterboxed to keep 1280×720 square pixels | software (`lv_draw_sw_rotate`, as the board), or with `turn-window` the window itself turns portrait |
| `drm` | the connector's mode closest to `size` | a dumb buffer per output, XRGB8888; when the mode is not the panel's size, a plane scales it, letterboxed (centred, not scaled, where the hardware cannot) | software |
| `fbdev` | `/dev/fbN`, 32 or 16 bpp | the framebuffer itself | software |

LVGL always renders the layout's logical size (1280×720, or 720×1280 for portrait), so a
player shows the same picture as the board on any screen.

* **Touch** (evdev absolute axes) is scaled to the panel, wherever the panel is on the screen, and then goes through
  `hid_screen_to_panel()`, the same rotation mapping the board uses for USB touch.
  `touch-swap-xy` and `touch-invert-x`/`-y` correct panels that need it.
* **Quick taps**: like the board, evdev and SDL touches wait in `touch_queue_t` (`hid_touch_desc.c`) until LVGL has painted: press, newest
  position, release. A contact shorter than 30 ms that nobody read is taken for spray.
* **Mouse**: a cursor, with clicks as touch.
* **Keyboard**: Linux key codes are turned into a USB HID boot report and passed to
  `hid_kbd_new_keys()`, so key repeat, F2 and the US keymap behave as on the board.
  Players grab their input devices (`EVIOCGRAB`), so keys don't also reach the console.
* **Qt**: touch and mouse go into a short queue that LVGL reads, so a tap shorter than its 33 ms period still counts.
  On an iPad the picture stays 24 points below the top edge, where the system draws its window controls.
* With SDL and Qt, the same key map is built from the key events, and text comes from them too (`SDL_TEXTINPUT`, `QKeyEvent::text()`).

## 4. Phones and tablets

One Qt application covers iPhone, iPad and Android. What a phone changes is around the picture, not in it:

* **Start**: no command line. A display id is made up at the first start and kept (`iphone_3f9a`, `ipad_3f9a`, `android_3f9a`).
* **Shape**: the picture keeps the board's 16:9, as large as fits, with black around it. The app is always full screen.
* **Orientation**: the layout decides, as on the board. Hold the phone the way the layout is drawn, or give it a layout of
  the other orientation: a landscape layout on a phone held upright is small.
* **Away and back**: the system suspends the app; back on the screen, it reconnects at once.

```mermaid
stateDiagram-v2
  [*] --> Splash: start
  Splash --> Pages: first Signal K value, timeout, tap or key
  Pages --> Settings: tap on the title, F2
  Settings --> Pages: Close, Back (Android), 2 minutes
  Pages --> Suspended: the app leaves the screen
  Suspended --> Pages: back on the screen, net_player_resumed(), new connection
  Pages --> [*]: Back (Android), or the system ends the app
```

**The default layout** (portrait), sample NMEA data:

| | Sail | Wind | Nav | Boat |
|---|---|---|---|---|
| iPhone | <img src="players/player-iphone-sail.png" width="120" alt="Sail page, iPhone"> | <img src="players/player-iphone-wind.png" width="120" alt="Wind page, iPhone"> | <img src="players/player-iphone-nav.png" width="120" alt="Nav page, iPhone"> | <img src="players/player-iphone-boat.png" width="120" alt="Boat page, iPhone"> |
| iPad | <img src="players/player-ipad-sail.png" width="150" alt="Sail page, iPad"> | <img src="players/player-ipad-wind.png" width="150" alt="Wind page, iPad"> | <img src="players/player-ipad-nav.png" width="150" alt="Nav page, iPad"> | <img src="players/player-ipad-boat.png" width="150" alt="Boat page, iPad"> |
| Android phone | <img src="players/player-android-sail.png" width="120" alt="Sail page, Android phone"> | <img src="players/player-android-wind.png" width="120" alt="Wind page, Android phone"> | <img src="players/player-android-nav.png" width="120" alt="Nav page, Android phone"> | <img src="players/player-android-boat.png" width="120" alt="Boat page, Android phone"> |
| Android tablet | <img src="players/player-tablet-sail.png" width="150" alt="Sail page, Android tablet"> | <img src="players/player-tablet-wind.png" width="150" alt="Wind page, Android tablet"> | <img src="players/player-tablet-nav.png" width="150" alt="Nav page, Android tablet"> | <img src="players/player-tablet-boat.png" width="150" alt="Boat page, Android tablet"> |

**The drawn widgets** (`examples/instruments.mdl`, landscape), a pretend boat and autopilot:

| | Wind | Power | Autopilot |
|---|---|---|---|
| iPhone | <img src="players/player-iphone-instruments.png" width="230" alt="Wind, iPhone"> | <img src="players/player-iphone-power.png" width="230" alt="Power, iPhone"> | <img src="players/player-iphone-autopilot.png" width="230" alt="Autopilot, iPhone"> |
| iPad | <img src="players/player-ipad-instruments.png" width="230" alt="Wind, iPad"> | <img src="players/player-ipad-power.png" width="230" alt="Power, iPad"> | <img src="players/player-ipad-autopilot.png" width="230" alt="Autopilot, iPad"> |
| Android phone | <img src="players/player-android-instruments.png" width="230" alt="Wind, Android phone"> | <img src="players/player-android-power.png" width="230" alt="Power, Android phone"> | <img src="players/player-android-autopilot.png" width="230" alt="Autopilot, Android phone"> |
| Android tablet | <img src="players/player-tablet-instruments.png" width="230" alt="Wind, Android tablet"> | <img src="players/player-tablet-power.png" width="230" alt="Power, Android tablet"> | <img src="players/player-tablet-autopilot.png" width="230" alt="Autopilot, Android tablet"> |

*2026-12-26, signalk-server 2.38.0: iPhone 16 Pro and iPad Pro 11" simulators (iOS 18.4), Pixel 9a and Pixel Tablet
emulators (Android 15). The pages were changed by scripted keys, not by a finger. Values differ between the
pictures because the data moves. The Settings screens are in [settings.md](settings.md#on-a-phone-or-a-tablet).*

## 5. Data flow

A player speaks exactly the protocol in [data-flow.md](data-flow.md). The announce carries
the player's target as `board` and the interface that carries the traffic as `net`:

```json
{ "id": "saloon", "fw": "0.6.0", "w": 1280, "h": 720, "touch": true, "board": "macos-arm64", "net": "wifi", "rename": true }
```

`net` is found the way the board does it: `net_player.c` looks up which local address
routes to the Internet, then checks whether that interface is Wi-Fi or wired. Its
`net_route_changes()` counter makes `sk_client.c` reconnect when that route moves, for
example when a cable is pulled. This is the same mechanism the board uses for its
Ethernet-to-Wi-Fi failover.

### Settings and configuration

```mermaid
flowchart LR
  D[built-in defaults<br/>per target] --> F[player.conf<br/>name = value] --> C[command line<br/>--name value] --> G((g_cfg))
  G -- "sdkconfig.h<br/>CONFIG_MAST_*" --> FW[firmware sources]
  S[Settings screen] -- "sk_server, sk_token, sk_href, sk_pin" --> N[(data-dir/&lt;id&gt;/nvs.json)]
  N --> FW
```

* **`player.conf`** is the player's equivalent of menuconfig: id, a fixed server, back-end,
  outputs, touch corrections. Every key is described by
  [`schemas/player-config.schema.json`](schemas/player-config.schema.json), and
  `schemas/validate.py` checks every config file shipped in `players/` against it.
  Default locations: `/etc/displaysk/player.conf` (service), `~/.config/displaysk/`,
  `%APPDATA%\DisplaySK\`, `~/Library/Application Support/DisplaySK/`.
* **`nvs.json`** replaces the board's NVS: the server set on the Settings screen
  (`sk_server`), its TLS certificate's fingerprint (`sk_pin`), the device token (`sk_token`) and a pending access request (`sk_href`).
  It is written atomically (temporary file, then rename), so a power cut never leaves half a file.
* **An SD card that survives power cuts** (Raspberry Pi): [`protect-sd.sh`](../players/common/protect-sd.sh) mounts the card
  read-only under an overlay in memory (`overlayroot`). A timer compares the settings every 10 s and opens the card only to write a
  change; `update` tries a new player on the screen before it writes it. For a whole card, see
  [raspberry-pi-image.md](raspberry-pi-image.md).
* **`splash.bin`**, next to it, replaces the board's 1 MB `splash` flash partition
  (`shim_partition.c`): the splash screen image the editor sent, with its header. Like flash,
  bytes never written read as 0xFF; a damaged file only brings back the built-in logo.
* The server is chosen in the same order as on the board: one set on the Settings screen,
  then a fixed one from the config, then mDNS.

### Wi-Fi on the Settings screen

With `network = networkmanager` (the Pi targets), the Settings screen behaves as on the
P4 + C6: Scan, a list of networks, a password typed with the keyboard, Forget. Behind it,
`net_player.c` runs `nmcli` without a shell. A network chosen on the screen becomes the
NetworkManager connection **DisplaySK**, with autoconnect priority 100. Forget deletes it.
At power-up the player is often there first, so it keeps looking for NetworkManager and the Wi-Fi device: every 3 s for a minute, then every 30 s.
Connections made by Raspberry Pi Imager are left alone and used when DisplaySK's is gone.

```mermaid
sequenceDiagram
  participant U as Settings screen (settings_ui.c)
  participant N as net_player.c
  participant M as NetworkManager (nmcli)
  U->>N: net_wifi_scan()
  N->>M: nmcli -t -f SSID,SIGNAL,SECURITY device wifi list --rescan yes
  M-->>N: networks (escaped ':' handled, duplicates merged, hidden left out)
  U->>N: net_wifi_set(ssid, password)
  N->>M: nmcli connection delete DisplaySK
  N->>M: nmcli connection add type wifi ... ssid ... wifi-sec.psk ...
  N->>M: nmcli -w 45 connection up DisplaySK
  M-->>N: ok / "Secrets were required"
  N-->>U: NET_WIFI_CONNECTED, or "wrong password?" / "not found"
```

<p>
<img src="players/player-settings-wifi.png" width="250" alt="Wi-Fi networks on the Settings screen of a Raspberry Pi player">
<img src="players/player-wifi-wrong.png" width="250" alt="A wrong password">
<img src="players/player-wifi-joined.png" width="250" alt="Joined">
</p>

*A Raspberry Pi player's Settings screen, with NetworkManager played by
`players/common/test/fake-nmcli`: the scan list, a wrong password, then the right one.*

On Windows, macOS, Android, iOS and desktop Linux without NetworkManager, the operating system manages
the network (`NET_WIFI_SYSTEM`). Settings then shows the address only, with no Wi-Fi list,
and the keyboard frame starts on Server.

## 6. Build, packaging and release

Two CMake projects share [`players/common/core.cmake`](../players/common/core.cmake) (the firmware sources, the
shim, LVGL, cJSON, mbedTLS and the version number): [`players/qt/CMakeLists.txt`](../players/qt/CMakeLists.txt) for
the Qt application and [`players/common/CMakeLists.txt`](../players/common/CMakeLists.txt) for the Raspberry Pi. Each target's `build.sh`
selects the back-ends, the default network mode and the board name. LVGL 9.6.0 and cJSON
1.7.19 are the versions the simulator uses. The Qt application needs Qt 6.4 or later,
Core and Gui only.

| Package (GitHub release) | Built by CI on | Contents |
|---|---|---|
| `displaysk-player-linux-x86_64.tar.gz`, `-arm64.tar.gz` | `debian:bookworm` (x86_64, arm64 runners) | `linux/` + `common/` (installer, systemd unit, polkit rule) |
| `displaysk-player-raspberry-pi-lite-arm64.tar.gz` | `debian:bookworm`, arm64 | as above; `sudo ./install.sh` |
| `displaysk-player-raspberry-pi-lite-armhf.tar.gz` | `debian:bookworm`, cross-compiled (`crossbuild-essential-armhf`), checked under `qemu-arm` | 32-bit Raspberry Pi OS; ARMv7, so Pi Zero 2 W and later, not the ARMv6 Pi Zero W / Pi 1 |
| `displaysk-player-raspberry-pi-arm64.tar.gz` | `debian:bookworm`, arm64 | console and desktop configs |
| `displaysk-player-windows-x86_64.zip` | `windows-latest`, MSYS2 UCRT64 | `.exe` with Qt and its other DLLs, README, sample config |
| `displaysk-player-macos-arm64.zip`, `-macos-intel.zip` | `macos-15`, `macos-15-intel` or our own Mac ([reproducibility.md §3.7](reproducibility.md#37-everything-at-once)), Qt 6.8.3 | `DisplaySK Player.app` with Qt inside (ad-hoc signed) |
| `displaysk-player-android-arm64.apk` | `ubuntu-24.04`, Qt 6.8.3, NDK 26.1 | the app, signed with the repository's key if it has one |
| `displaysk-player-ios.ipa` | `macos-15` or our own Mac, Qt 6.8.3 | iPhone and iPad, **unsigned**: sign it before installing |

The Linux binaries are built on Debian bookworm, so they need glibc 2.36, and the desktop one the distribution's Qt 6: they run on
Raspberry Pi OS bookworm, Debian 12 and newer distributions.
[`players/common/package.sh`](../players/common/package.sh) packs each build.

## 7. Testing

| Test | What it checks | Where it runs |
|---|---|---|
| `players/common/test/run.sh` | config parsing and id rules, Linux keys → firmware key logic, `nmcli` output parsing | CI (Linux), or `--docker` |
| `players/common/test/protect-sd.sh` | the read-only SD card on a pretend Pi: settings saved, nothing else written, `off`, `update` and its way back | by hand (Docker, privileged container) |
| `players/common/test/smoke.sh` | a real build, headless: page snapshot, F2 → Settings, clean exit; with a server, a layout must arrive | CI on every target (with signalk-server 2.38.0 on Linux x86_64) |
| `players/qt/test/smoke-ios.sh`, `smoke-android.sh` | the same steps inside the app, in a simulator or emulator, and a picture of its screen; `smoke-ios-temp.sh` does it in a new iPhone and a new iPad simulator | CI (offline) |
| `players/common/test/tls.js` | a real build against its own signalk-server with SSL and security on: certificate remembered, access request, changed certificate refused then trusted, a deleted device or an expired token asks again | CI (Linux x86_64), by hand on the others |
| `players/common/test/page-jump.js` | the page the user chose stays when the server answers late or closes the link; needs only `ws` | CI (Linux x86_64, QEMU), by hand on the others |
| `players/common/test/quick-change.js` | two changes 50 ms apart end on the second one, on a real signalk-server with the plugin | CI (Linux x86_64, QEMU), by hand on the others |
| `players/common/test/mdns.py` | which announced server is chosen (TLS first) | by hand, in a container |
| `players/qt/test/mdns-android.sh` | the APK as installed, release build included, finds a server announced inside the emulator | by hand |
| `players/common/test/mdns-apple.py` | the same through Bonjour, registered for this Mac only | by hand; the iPhone simulator |
| `players/qt/test/app-player.py` | gives the Android or iOS app the command line of a desktop player, so that `tls.js` and `x362.sh` run on it | by hand |
| `players/common/test/instruments.sh` | the drawn widgets, the selector, the timer and the autopilot buttons, with a pretend boat and autopilot | by hand |
| `players/common/test/x362.sh` | tabs, switches, a dragged dimmer, a stepper and a selector carried out by the demo boat, and its drawings | CI (Linux x86_64), by hand on the others, Android included |
| `players/qt/test/sideways-android.py` | opened with the phone held sideways, and turned while it runs: the picture stays centred | by hand, Android emulator |
| `players/common/test/screenshots.sh` | regenerates the computers' images in this document (`desktop`, `nm`, `instruments` and `x362` modes) | by hand, see [reproducibility.md §3.9](reproducibility.md#39-players) |
| `players/qt/test/screenshots-mobile.sh` | regenerates the phones' and tablets' images (`pages` and `instruments` modes), from simulators and emulators | by hand, as above |
| `host-test/sim` scenario "settings on a player whose network the operating system manages" | `NET_WIFI_SYSTEM` in `settings_ui.c` | CI |
| armhf check | the 32-bit binary is ARM EABI5 and starts under `qemu-arm` | CI |

The Qt application has run headless on every desktop target, on an Android emulator (with touch) and in iPhone and iPad
simulators, by touch in both; not yet on a real phone or tablet, nor by hand in a window. The Raspberry Pi player was tested on real hardware: a Pi 3 B+ on its desktop (SDL) with an 800×480 DSI
display, then with SDL on the console (`SDL_VIDEODRIVER=kmsdrm`), touch included
(2026-12-23). DRM scaled to its 800×480 screen and touches through evdev ran there on 2026-12-27. Not yet: DRM on HDMI, fbdev on a screen, DRM leases,
and joining a Wi-Fi network through NetworkManager with a real Wi-Fi chip. [reproducibility.md §5](reproducibility.md#5-verification-status)
keeps the full list.
