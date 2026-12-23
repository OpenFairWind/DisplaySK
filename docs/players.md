# Players: DisplaySK on computers

A **player** is a DisplaySK display that runs on a computer instead of the ESP32-P4:
a Raspberry Pi behind the chart table, a PC at the nav station, a Mac in the saloon.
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
| [`linux`](../players/linux/) | Linux PCs, x86_64 or arm64 | SDL window or full screen; DRM; fbdev | NetworkManager when present |
| [`windows`](../players/windows/) | Windows 10/11 x86_64 | SDL window or full screen | set in Windows |
| [`macos-arm64`](../players/macos-arm64/), [`macos-intel`](../players/macos-intel/) | macOS 11+ | SDL window or full screen (`.app`) | set in macOS |

<p>
<img src="players/player-page1.png" width="200" alt="Sail page on a player">
<img src="players/player-page2.png" width="200" alt="Wind page on a player">
<img src="players/player-page3.png" width="200" alt="Nav page on a player">
<img src="players/player-settings-system.png" width="200" alt="Settings on a desktop player">
</p>

*The macOS player against signalk-server 2.38.2 with sample NMEA data, all with the default
layout: the Sail, Wind and Nav pages, and the Settings screen, where the network is set by
the operating system and the server by the player's settings.*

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
    MD[mdns_query_async: _signalk-wss._tcp, _signalk-ws._tcp<br/>shim_mdns.c]
    CFG[sdkconfig.h: CONFIG_MAST_* from the player's config]
  end
  subgraph SRC["players/common/src"]
    NET[net_player.c: net.h<br/>routes, NetworkManager via nmcli]
    BE[backend_sdl.c / backend_drm.c / backend_fbdev.c<br/>blit.c: rotation, letterbox]
    IN[input_evdev.c / SDL events]
    SUP[supervisor.c: two outputs]
    MAIN[main.c / player_config.c / test_hook.c]
  end
  OS[(Linux / Windows / macOS<br/>SDL2, libdrm, sockets)]
  UI --> LM
  SKC --> LM
  SKC --> WS & HTTP & MD & NVS
  UI --> NET
  FW -. "CONFIG_MAST_*" .-> CFG
  FW --> RT
  MAIN --> UI & BE & IN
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
    M["main thread<br/>lv_timer_handler + back-end events<br/>(SDL events or evdev polling)<br/>ui.c, settings_ui.c"]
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

On the desktop, the two copies each open a full-screen SDL window on their own monitor.
`dual = mirror` needs no second process: the DRM back-end copies each frame into a buffer per
connector, and the SDL back-end draws the same frame into two windows.

## 3. Rendering and input

| Back-end | Output | Buffer | Rotation |
|---|---|---|---|
| `sdl` | window or full screen, one per output | SDL texture, XRGB8888, letterboxed to keep 1280×720 square pixels | software (`lv_draw_sw_rotate`, as the board), or with `turn-window` the window itself turns portrait |
| `drm` | the connector's mode closest to `size` | two dumb buffers, XRGB8888, centred | software |
| `fbdev` | `/dev/fbN`, 32 or 16 bpp | the framebuffer itself | software |

LVGL always renders the layout's logical size (1280×720, or 720×1280 for portrait), so a
player shows the same picture as the board on any screen.

* **Touch** (evdev absolute axes) is scaled to the panel and then goes through
  `hid_screen_to_panel()`, the same rotation mapping the board uses for USB touch.
  `touch-swap-xy` and `touch-invert-x`/`-y` correct panels that need it.
* **Mouse**: a cursor, with clicks as touch.
* **Keyboard**: Linux key codes are turned into a USB HID boot report and passed to
  `hid_kbd_new_keys()`, so key repeat, F2 and the US keymap behave as on the board.
  Players grab their input devices (`EVIOCGRAB`), so keys don't also reach the console.
* With SDL, the same key map is built from SDL key events, and text comes from `SDL_TEXTINPUT`.

## 4. Data flow

A player speaks exactly the protocol in [data-flow.md](data-flow.md). The announce carries
the player's target as `board` and the interface that carries the traffic as `net`:

```json
{ "id": "saloon", "fw": "0.5.1", "w": 1280, "h": 720, "touch": true, "board": "macos-arm64", "net": "wifi", "rename": true }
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

On Windows, macOS and desktop Linux without NetworkManager, the operating system manages
the network (`NET_WIFI_SYSTEM`). Settings then shows the address only, with no Wi-Fi list,
and the keyboard frame starts on Server.

## 5. Build, packaging and release

All targets build from one CMake project,
[`players/common/CMakeLists.txt`](../players/common/CMakeLists.txt). Each target's `build.sh`
selects the back-ends, the default network mode and the board name. LVGL 9.6.0 and cJSON
1.7.19 are the versions the simulator uses. The macOS and Windows builds link SDL 2.30
statically.

| Package (GitHub release) | Built by CI on | Contents |
|---|---|---|
| `displaysk-player-linux-x86_64.tar.gz`, `-arm64.tar.gz` | `debian:bookworm` (x86_64, arm64 runners) | `linux/` + `common/` (installer, systemd unit, polkit rule) |
| `displaysk-player-raspberry-pi-lite-arm64.tar.gz` | `debian:bookworm`, arm64 | as above; `sudo ./install.sh` |
| `displaysk-player-raspberry-pi-lite-armhf.tar.gz` | `debian:bookworm`, cross-compiled (`crossbuild-essential-armhf`), checked under `qemu-arm` | 32-bit Raspberry Pi OS; ARMv7, so Pi Zero 2 W and later, not the ARMv6 Pi Zero W / Pi 1 |
| `displaysk-player-raspberry-pi-arm64.tar.gz` | `debian:bookworm`, arm64 | console and desktop configs |
| `displaysk-player-windows-x86_64.zip` | `windows-latest`, MSYS2 UCRT64 | static `.exe`, README, sample config |
| `displaysk-player-macos-arm64.zip`, `-macos-intel.zip` | `macos-15`, `macos-15-intel` | `DisplaySK Player.app` (ad-hoc signed) |

The Linux binaries are built on Debian bookworm, so they need glibc 2.36: they run on
Raspberry Pi OS bookworm, Debian 12 and newer distributions.
[`players/common/package.sh`](../players/common/package.sh) packs each build.

## 6. Testing

| Test | What it checks | Where it runs |
|---|---|---|
| `players/common/test/run.sh` | config parsing and id rules, Linux keys → firmware key logic, `nmcli` output parsing | CI (Linux), or `--docker` |
| `players/common/test/smoke.sh` | a real build, headless: page snapshot, F2 → Settings, clean exit; with a server, a layout must arrive | CI on every target (with signalk-server 2.38.0 on Linux x86_64) |
| `players/common/test/tls.js` | a real build against its own signalk-server with SSL and security on: certificate remembered, access request, changed certificate refused then trusted, a deleted device asks again | CI (Linux x86_64), by hand on the others |
| `players/common/test/mdns.py` | which announced server is chosen (TLS first) | by hand, in a container |
| `players/common/test/instruments.sh` | the drawn widgets, the selector, the timer and the autopilot buttons, with a pretend boat and autopilot | by hand |
| `players/common/test/screenshots.sh` | regenerates the images in this document (`desktop`, `nm` and `instruments` modes) | by hand, see [reproducibility.md §3.8](reproducibility.md#38-players) |
| `host-test/sim` scenario "settings on a player whose network the operating system manages" | `NET_WIFI_SYSTEM` in `settings_ui.c` | CI |
| armhf check | the 32-bit binary is ARM EABI5 and starts under `qemu-arm` | CI |

Tested on real hardware: a Raspberry Pi 3 B+ on its desktop (SDL) with an 800×480 DSI
display, then with SDL on the console (`SDL_VIDEODRIVER=kmsdrm`), touch included
(2026-12-23). Not yet: the DRM, fbdev and evdev paths, DRM leases,
and joining a Wi-Fi network through NetworkManager with a real Wi-Fi chip. [reproducibility.md §5](reproducibility.md#5-verification-status)
keeps the full list.
