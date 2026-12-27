# System architecture

This document describes the structure of the Mast Display system: the problem it
addresses, the decomposition into components, the deployment on board, the
concurrency model of the firmware and the design decisions that shape it. The
wire-level contracts are specified separately in [data-flow.md](data-flow.md),
and the procedure for reproducing every result is in
[reproducibility.md](reproducibility.md).

## 1. Problem statement

Instrument displays on sailing yachts are usually closed, single-vendor units
whose pages are fixed in firmware. Signal K provides an open, vendor-neutral data
model for the vessel, but on-board displays that consume it are mostly
general-purpose tablets or computers. Those are poorly suited to a mast or cockpit
location: they are fragile, hard to read in direct sunlight, and power-hungry.

The system combines three ideas:

1. **A dedicated, low-power renderer.** An ESP32-P4 microcontroller drives a sunlight-readable
   IP65 HDMI panel. It has no operating system or browser to maintain on the device itself.
   Where a computer is already on board, a **player** runs the same display code on a
   Raspberry Pi, a PC, a Mac, a phone or a tablet instead ([players.md](players.md)).
2. **Declarative layouts.** Pages and widgets are described in a small domain-specific
   language, MDL (Mast Display Language). The plugin compiles MDL to a compact JSON
   document, in the same spirit as a Nextion HMI file.
3. **Signal K as the only bus.** Layout delivery, live values, touch events, page
   changes and remote commands all travel as standard Signal K deltas and PUT requests.
   As a result, the displays need no proprietary protocol, and any Signal K client
   (Node-RED, KIP, WilhelmSK) can observe or drive them.

## 2. Components

| Component | Location | Technology | Responsibility |
|---|---|---|---|
| Firmware | `firmware/` | C, ESP-IDF 5.5, LVGL 9.6, FreeRTOS | Renders the layout and keeps values fresh; turns touch into events; sends announce, event and page messages |
| Layout model | `firmware/main/layout.c` | Portable C + cJSON | Parses layout JSON v2, converts units, formats values, applies commands (host-testable) |
| Signal K plugin | `signalk-plugin/index.js` | Node.js | Configuration, multiple displays, PUT handlers, event actions, scenes, REST API |
| MDL compiler | `signalk-plugin/public/mdl.js` | UMD JavaScript (Node and browser) | MDL parse, print and compile; unit formatting identical to `layout.c`; pages and widgets generated from Signal K paths (`suggest`, `generate`) or imported from KIP and SKip dashboards (`kipInfo`, `importKip`) |
| Layout editor | `signalk-plugin/public/` | Vanilla JS web app | Visual page and widget editing, drawings of the boat (`plan-editor.js`, starting from `plans.js` or traced from a picture by `plan-import.js` and `trace.js`), live preview, display management, layouts generated from the server's paths or imported from KIP/SKip (a file, or their configurations in the server's applicationData) |
| DisplaySK Remote | `signalk-remote/` | Vanilla JS web app | Phone-first page control and scenes; standard paths and PUT only |
| Host simulator | `host-test/sim/` | C + LVGL 9.6 on the PC | Runs the unmodified `ui.c` and `layout.c` for tests and figures |
| Players | `players/` | C + LVGL 9.6; Qt 6 (C++) on computers, phones and tablets; DRM/KMS, fbdev, SDL2 on the Raspberry Pi | The firmware's display code, unmodified, on Raspberry Pi, Linux, Windows, macOS, Android, iOS and iPadOS, on an ESP-IDF shim ([players.md](players.md)) |

```mermaid
flowchart LR
  subgraph Server["Signal K server (below deck)"]
    direction TB
    SK[(Signal K data model<br/>vessels.self)]
    P[displaysk-editor plugin<br/>index.js]
    C[MDL compiler<br/>mdl.js]
    E[Layout editor<br/>web app]
    R[DisplaySK Remote<br/>web app]
    P --- C
    E -- "REST (admin)" --> P
    E -. "uses" .-> C
    R -- "PUT / deltas" --> SK
    P -- "deltas, PUT handlers" --> SK
  end
  subgraph Display["Display (mast / helm / cockpit)"]
    direction TB
    FW[sk_client.c<br/>WebSocket]
    LM[layout.c<br/>model]
    UI[ui.c<br/>LVGL renderer]
    T[touch.c<br/>USB HID]
    N[net.c<br/>Ethernet / Wi-Fi]
    FW --> LM --> UI
    T --> UI
    UI -- "events, page" --> FW
    N --- FW
  end
  SK <== "WebSocket: deltas in,<br/>PUT out" ==> FW
  Third["Node-RED, KIP,<br/>WilhelmSK …"] <-- "standard paths" --> SK
```

*Figure 1. Component view. Thick arrows carry the single WebSocket per display.
Dashed arrows are code reuse, not communication.*

## 3. Deployment

Three board profiles share one firmware source tree (`firmware/profiles/`):

| | Olimex ESP32-P4-PC (`olimex_p4_pc`) | Olimex + ESP32-C6 (`olimex_p4_pc_c6`) | Waveshare ESP32-P4-Module-DEV-KIT (`waveshare_p4_module_devkit`) |
|---|---|---|---|
| HDMI | LT8912B on the board | as `olimex_p4_pc` | Olimex MIPI-HDMI module (LT8912B) on the 15-pin DSI connector |
| Network | Ethernet (IP101) | Ethernet, and Wi-Fi through an ESP32-C6-DevKit-Lipo on UEXT (ESP-Hosted over SPI) | Ethernet (IP101GRI) and Wi-Fi 6 through an ESP32-C6 (ESP-Hosted over SDIO) |
| Touch | 4 USB-A behind an FE1.1s hub | as `olimex_p4_pc` | 1 USB-A (jumpers set to HOST) |
| Silicon (default) | ESP32-P4 v1.x | ESP32-P4 v1.x | ESP32-P4 v3.x |

```mermaid
flowchart LR
  subgraph Below["Below deck"]
    PI["Signal K server<br/>(e.g. Raspberry Pi)"]
    SW["PoE+ switch / injector<br/>12–24 V DC"]
    NMEA["NMEA 0183 / 2000<br/>gateways"]
    NMEA --> PI
    PI --- SW
  end
  subgraph Mast["At the display"]
    SPL["Isolated PoE+ splitter<br/>12 V out"]
    BUCK["12 → 5 V buck"]
    BRD["ESP32-P4 board"]
    PAN["10.1&quot; 1920×1200 IP65 panel<br/>HDMI + USB touch"]
    SPL --> BUCK --> BRD
    SPL -- "12 V" --> PAN
    BRD -- "HDMI 1280×720" --> PAN
    PAN -- "USB HID touch" --> BRD
  end
  SW == "one Cat6 cable<br/>(data + 25.5 W)" ==> SPL
  PHONE["Phone<br/>DisplaySK Remote"] -. "Wi-Fi" .-> PI
```

*Figure 2. Physical deployment of the Olimex profile over PoE+. On the Waveshare
profile, Wi-Fi can replace the data cable, so only power has to reach the display.*

### 3.1 Players

A player needs no board of its own: any computer with an HDMI output and the network can be
a display. Typical uses are a Raspberry Pi behind a helm screen, a nav-station PC, or a
laptop, phone or tablet used as a second cockpit display. Every player is one more display for the plugin.
A Pi 4 or 5 with two HDMI outputs can be two displays.

```mermaid
flowchart LR
  SK["Signal K server<br/>+ displaysk-editor plugin"]
  subgraph ESP["ESP32-P4 displays"]
    D1[mast]
  end
  subgraph Players
    PL["Pi Zero 2 W / Pi 3<br/>raspberry-pi-lite<br/>HDMI panel + USB touch"]
    P4["Pi 4 / Pi 5<br/>two HDMI outputs:<br/>cockpit + helm"]
    PC["Nav-station PC<br/>windows / linux"]
    MAC["Mac<br/>macos-arm64 / -intel"]
    MOB["Phone or tablet<br/>android / ios / ipados"]
  end
  SK <== "same Signal K paths" ==> D1 & PL & P4 & PC & MAC & MOB
```

*Figure 3. Players and boards side by side. The server sees seven displays: the Pi 4/5 counts as two.*

The power budget is set by the panel (about 19 W), the board (about 1.5 W) and the
conversion losses. The total, about 23–24 W, is just inside the 25.5 W of IEEE
802.3at; 802.3bt gives headroom. See the README, section 3.

## 4. Firmware structure

### 4.1 Start-up sequence

`main.c` brings the subsystems up in an order chosen so that the screen shows
something useful as early as possible and every later failure is survivable:

```mermaid
sequenceDiagram
  autonumber
  participant M as app_main
  participant S as sk_client
  participant D as BSP / LVGL
  participant U as ui.c
  participant N as net.c
  participant T as touch.c
  M->>S: sk_client_init() — g_layout in PSRAM, built-in "Sail" layout
  M->>D: bsp_display_start() — LT8912B, DSI, HDMI 1280×720
  M->>U: ui_create() — screens from the built-in layout, then the splash screen on top
  M->>T: touch_create_indev() — LVGL pointer
  M->>N: net_start() — Ethernet and/or Wi-Fi in the background
  M->>S: sk_client_start() — server set on screen, menuconfig host or mDNS, then WebSocket
  M->>T: touch_start() — USB host, HID driver
  Note over U: The display is usable (built-in page, "NO SIGNAL K")<br/>before any network exists. The splash screen<br/>(image from the splash partition) covers it until<br/>the first Signal K value, the timeout, a tap or a key
```

*Figure 4. Start-up order (`firmware/main/main.c`).*

### 4.2 Tasks and shared state

The firmware runs several FreeRTOS tasks. All of them share one layout model,
`g_layout` (a `layout_t` of about 45 KB, measured on the 64-bit host; two copies live in PSRAM), protected by one mutex,
`g_layout_mtx`.

```mermaid
flowchart TB
  subgraph LVGL["LVGL task (esp_lvgl_port)"]
    RF["refresh() every 100 ms<br/>rebuild on new gen / palette<br/>update visible page only"]
    EV["event callbacks<br/>swipe, click, slider"]
  end
  subgraph WS["websocket task (esp_websocket_client)"]
    RX["ws_event → handle_message<br/>apply_layout · apply_commands<br/>layout_set_path"]
  end
  subgraph TX["sk_tx task (8 KB)"]
    LOOP["subscribe, announce every 60 s<br/>send page and event PUTs<br/>reconnect on route loss / mDNS"]
  end
  subgraph SPL["splash task (4 KB)"]
    DL["new splash hash in the layout:<br/>HTTP GET the image, check it,<br/>write the splash partition"]
  end
  subgraph USB["usb_lib + HID tasks"]
    HID["iface_cb: tip switch, X/Y"]
  end
  G[("g_layout<br/>+ g_layout_mtx")]
  Q[["event queue (16)"]]
  RX -- "lock" --> G
  RF -- "lock" --> G
  EV -- "lock (copy widget)" --> G
  EV -- "sk_client_send_event" --> Q --> LOOP
  EV -- "sk_client_set_page" --> LOOP
  RX -- "splash wanted (s_srv_mux)" --> DL
  HID -- "volatile x, y, down" --> LVGL
```

*Figure 5. Task model. Arrows marked "lock" take `g_layout_mtx`.*

The discipline that makes this safe is short (CLAUDE.md §6.5):

* **Read or write `g_layout` only under `g_layout_mtx`.** Never hold the mutex across a
  call that takes it again (`sk_client_set_page`, `update_indicator`, `show_page`).
* **Only the LVGL task touches LVGL objects.** Widget callbacks copy what they need
  out of the model and release the lock before sending anything.
* **New layouts replace the model atomically.** `apply_layout()` parses into a second
  buffer (`s_tmp`) without the lock, then swaps the pointers under it and increments
  `gen`. `refresh()` sees the new `gen` and rebuilds every screen. If the swap happens
  while `refresh()` has released the lock around a page change, `refresh()` returns
  and rebuilds on the next tick, because its per-widget state belongs to the old layout.
  The simulator scenario "new layout arrives while a page change from Signal K is
  being shown" checks this path.

### 4.3 Rendering model

Each page is an LVGL screen built once per layout (or palette) generation.
Widgets are absolute rectangles, because the compiler has already resolved the
stack, grid and free layouts to pixels. Only the visible page is refreshed, and
each widget redraws only when its formatted text, on/off state or quantised value
changes. A value is *fresh* if it arrived less than `stale` seconds ago;
otherwise the widget shows `--` in the `line` colour. This makes a dead sensor
visible, where a frozen number would look current.

The instruments that LVGL has no widget for (`wind`, `compass`, `heel`, `horizon`, `graph`,
`battery`, `autopilot`, `switch`, `tank`, `flow`…) are drawn by `widgets.c`: one LVGL object with a draw callback. On each refresh it
takes a snapshot of its values, rounded to what can be seen, and redraws only when the
snapshot changed; the callback draws from that snapshot and never touches `g_layout`. The
editor draws the same geometry as SVG (`public/instruments.js`). Graphs, extremes and
the timer live in the layout model, so they go on while another page shows.

A `boat` widget shows a *plan*: up to 160 polygons, lines and words. Filling them on every
frame would be too slow for the ESP32-P4's software renderer, so `plan.c` paints them once into
a picture in PSRAM, with smooth edges, and paints it again only when a light in it changes, or
the palette:

```mermaid
flowchart LR
  PE["plan-editor.js<br/>drawing, points, lights"] --> MDL["plan / shape<br/>in the MDL text"]
  PL["plans.js<br/>yachts from measures"] --> PE
  PI["plan-import.js, trace.js<br/>a picture, traced in the browser"] --> PE
  MDL --> C["mdl.js compilePlans()<br/>rect and circle → points"]
  C --> J["plans[] in the layout JSON<br/>only the ones shown"]
  J --> L["layout.c<br/>shapes and points"]
  L --> P["plan.c<br/>curves, fill, outline"]
  P --> B["picture in PSRAM"] --> W["widgets.c<br/>boat widget"]
  SK["state paths"] -- "a light changed" --> P
  J --> SVG["instruments.js<br/>the same curves as SVG"]
```

*Figure 6. A drawing's way from the editor to the screen. `planFlatten()` in `mdl.js` and
`plan_flatten()` in `plan.c` compute the same curves; `test.js` and `test_plan.c` compare them.*

Portrait and landscape share one code path. The plugin sends a screen rotation
`rot` with every layout: 90° for portrait, 0° for landscape, plus 180° for a display
mounted upside down. `ui.c` applies `lv_display_set_rotation()`, and LVGL rotates
the touch points with the same transform, so touch alignment follows rotation
without separate calibration.

### 4.4 Fail-safe behaviour

A display on a mast must never stop at sea. The firmware therefore prefers
degraded operation to stopping:

| Condition | Behaviour |
|---|---|
| No plugin answer yet | Built-in "Sail" page with the four primary values |
| Signal K unreachable | "NO SIGNAL K" indicator; the client reconnects every 3 s; after 60 s without mDNS success it searches again. If mDNS finds nothing, the server can be typed on the Settings screen (kept in NVS) |
| Wi-Fi co-processor (ESP32-C6) restarts on its own | `net.c` sees ESP-Hosted's `CP_INIT` event, marks Wi-Fi down and starts it again on the C6 (~2 s to an IP) |
| Link carrying the traffic lost, or Ethernet back | The WebSocket restarts at once over the remaining link, or back over Ethernet when the cable returns (`net_route_changes()`); silent failures are caught by a 20 s pong timeout |
| Stale or non-finite value | `--` (NaN, ±Infinity and absurd magnitudes cannot hang the formatter) |
| Malformed or oversized layout | Rejected; the previous layout stays |
| Unknown widget type in a newer layout | Skipped; the rest of the page renders |
| No memory for a boat drawing's picture | The drawing is left out; the rest of the page works |
| A switch, dimmer or stepper gets no answer | It shows what Signal K reports; a value asked for goes back after 2 s |
| Touch controller without X/Y | Tap = next page, long press = previous page |
| Splash image damaged in flash, or cannot be decoded | The built-in logo; a download that fails is tried again a minute later, and the image only shows from the next start, so the display never waits for it |
| No Signal K data at start | The splash screen closes after its timeout (15 s by default) and the built-in page shows |

## 5. Server side

The plugin keeps a *library* of layouts and a list of displays. Each display is
assigned one layout and has its own current page. Displays that announce
themselves but are not configured get the first layout, which makes first
installation self-service.

```mermaid
flowchart LR
  MDL["MDL text<br/>(editor or config)"] --> PARSE["parse()<br/>tokenise, statements"]
  PARSE --> DOC["document<br/>display, themes, pages"]
  DOC --> PRINT["print()<br/>(round trip to text)"]
  DOC --> COMPILE["compile()<br/>validate, limits,<br/>stack / grid / free → x y w h"]
  COMPILE --> LAYOUT["layout JSON v2"]
  COMPILE --> ACTIONS["actions<br/>widget → put / emit / toggle"]
  LAYOUT --> PUB["publish displays.ID.config<br/>+ rot"]
  ACTIONS --> HANDLE["handleEvent()<br/>event → PUT or delta"]
```

*Figure 7. The MDL compilation pipeline (`public/mdl.js`) and how the plugin
uses its two outputs.*

The compiler is *isomorphic*: the same file runs in Node inside the plugin, in the
browser inside the editor, and in the build of the host simulator. Validation, the
error messages and unit formatting are therefore identical in all three places. The
firmware re-implements only the formatting, and the contract tests keep the two
implementations equal (`test.js` and `test_layout.c`).

What the plugin stores (layouts as MDL, displays, scenes, splash settings) is described by
[`plugin-config.schema.json`](schemas/plugin-config.schema.json):

```mermaid
erDiagram
  CONFIG ||--|{ LAYOUT : "library"
  CONFIG ||--o{ DISPLAY : "known displays"
  CONFIG ||--o{ SCENE : "named scenes"
  LAYOUT ||--|{ PAGE : "MDL compiles to"
  DISPLAY }o--|| LAYOUT : "shows"
  SCENE }o--o{ DISPLAY : "page per display"
  LAYOUT {
    string id
    string mdl
  }
  DISPLAY {
    string id
    string layout
    bool flip
    number autoCycleSeconds
  }
  SCENE {
    string id
    string name
    object pages
  }
```

*Figure 8. The stored configuration. A scene names pages by id, so renaming a page breaks the scenes that use it.*

The **DisplaySK Remote** web app deliberately uses only standard Signal K paths
(`displays.list`, `displays.scenes`, `displays.scene`, `displays.activeScene`) and
PUT requests. Crew members can therefore control the displays with an ordinary
write-capable account, without administrator rights, and the same capability is
open to any other Signal K client.

## 6. Design decisions and trade-offs

| Decision | Rationale | Cost |
|---|---|---|
| Compile on the server, render on the device | The device stays small and stable; errors appear in the editor with line numbers, not at sea | The firmware must track the JSON contract (`layout-v2.schema.json`) |
| Signal K as the only transport | No custom protocol; third parties can observe and drive displays; one socket per display | PUT reply semantics differ between server versions (handled in `handleEvent()`) |
| Software rotation in LVGL | Portrait and landscape from one panel and one code path; touch follows automatically | CPU cost of rotating 1280×720 RGB888 frames (hardware PPA rotation is future work) |
| `policy: instant` subscriptions | A silent sensor becomes `--` after `stale` seconds instead of showing a cached value | Values are blank until the first delta after a reconnect |
| Absolute widget geometry in JSON | Trivial renderer, pixel-identical between editor preview, simulator and device | Layouts are tied to a logical size (720×1280 or 1280×720); other sizes are centred |
| Players compile the firmware sources unchanged on an ESP-IDF shim | One UI and one protocol implementation for boards and computers; every firmware fix reaches the players | The firmware may only use ESP-IDF APIs the shim provides (`players/common/shim/`); one process drives one display, so two outputs need two processes |
| One Qt C++ application for desktops, phones and tablets; C with DRM, fbdev and SDL for the Raspberry Pi | One source for seven systems, with touch, scaling and app packaging from Qt; the Pi Lite needs no desktop and no Qt | Qt in every package (LGPL); macOS 12, Android 9 and iOS 16 are the oldest |
| The server's TLS certificate is pinned on first use ([tls.md](tls.md)) | Signal K servers use a self-signed certificate for `localhost`: no authority can vouch for it | An impostor at the very first connection is trusted; a new certificate must be accepted on each display |
| One global night palette | Night vision is a property of the cockpit, not of one display | `displays.<id>.night` looks per-display but is global |

## 7. Limitations

* The firmware has run on one Waveshare kit and on the Olimex board with a C6; the players
  have run on macOS, under Rosetta, under Wine, in Linux containers, in Android and iOS
  emulators and, before the Qt application, on one Raspberry Pi 3 B+; not yet on a real phone or tablet. See the verification status in [reproducibility.md](reproducibility.md#5-verification-status).
* TLS (`wss://`) checks that the server's certificate is the one seen first, not an
  authority, a name or an expiry date; see [tls.md](tls.md). It has run on the players and on one board
  (Olimex + C6, Wi-Fi), not yet on the Waveshare kit or over Ethernet.
* A static address is not checked for another device using it.
* Wi-Fi is set on the Settings screen and stored in NVS unencrypted; there is no OTA update yet.
* Command overrides (text, colour, visibility) are not kept across a layout
  change or a display reboot.
