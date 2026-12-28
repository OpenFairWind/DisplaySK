# Boat display: RISC-V ESP32-P4 + Signal K

[![CI](https://github.com/OpenFairWind/DisplaySK/actions/workflows/ci.yml/badge.svg)](https://github.com/OpenFairWind/DisplaySK/actions/workflows/ci.yml)

A portrait or landscape, touch-enabled mast display that works like a smart display, but runs over Signal K:

* **Pages and widgets** are designed in a **visual editor** (a Signal K web app) or written in a small text language, [MDL](MDL.md), and change at runtime.
* **Several displays** (mast, helm, cockpit…) can share one Signal K server. Each one has its own layout and current page.
* **Remote control and scenes**: a second web app, **DisplaySK Remote**, shows every display with its pages and the page it shows now. From your phone you can switch any display to any page, or apply a named **scene** (anchoring, sailing, starting…) that sets several displays in one tap.
* **Portrait or landscape**: each layout is one or the other, and the display rotates itself to match. A display can also be marked as mounted upside down.
* **Swipe** to change pages. **Touch** buttons, sliders and other active widgets.
* **Touch events** go back to Signal K, and the plugin can turn them into PUTs (switches, autopilot) or deltas.
* **Commands** from Signal K can change widget text, colors, visibility and the current page.

```
 Signal K server (Pi, below deck)                Mast, helm, cockpit…
 ┌──────────────────────────────┐   Cat6 + PoE+   ┌──────────────────────────────┐
 │ displaysk-editor plugin      │ ─────────────── │ PoE+ splitter (isolated)     │
 │  editor web app, MDL → JSON  │  config, page,  │  12 V → Sailproof 10.1" HDMI │
 │  events → PUT / deltas       │  night, command │  12→5 V → ESP32-P4-PC (USB-C)│
 │  commands → display          │ ◀── events ──── │  USB touch → board USB port  │
 └──────────────────────────────┘                 └──────────────────────────────┘
```

## Preview

[![A frame of the preview: the demo boat's Overview page. Click to play.](docs/preview.png)](docs/preview.mp4)

[**preview.mp4**](docs/preview.mp4): every widget and the main features in 90 seconds, no sound. It is the boards' firmware on an emulated ESP32-P4, with simulated boat data; a real board draws at its own speed. How it is made: [docs/reproducibility.md](docs/reproducibility.md#the-preview-film).

## What's new in v0.6.3

[Download v0.6.3](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.6.3): boat drawings from a picture, in the editor, and two fixes.

* **Fixed**: a board or a player could not connect through a reverse proxy that picks its certificate by name, such as Caddy. How to set up nginx or Caddy: [docs/tls.md](docs/tls.md#behind-a-reverse-proxy).
* **Fixed** on a Raspberry Pi with a protected card: a file that could not be read for a moment stopped `displaysk-protect-sd update` before the new player was on the card. It tries again now.
* **Import a boat drawing** in the editor: a side or top view from a picture, such as the drawings on Drawing Database, The-Blueprints or SailboatData, becomes a drawing you can edit and light up. See [Boat drawings](#import-a-drawing-from-a-picture).
* **The demo's X-362 Sport has its real shape**: open transom, bulb keel, fractional rig, coachroof and bulkheads where they are on the boat ([what is measured and what is not](demo/README.md#how-true-to-the-boat-it-is)).
* Versions: firmware, players and `displaysk-editor` 0.6.3; the remote is still 0.2.0. Displays with firmware or player 0.6.0 or later show the imported drawings. From v0.4.4 or later, flashing the app alone is enough.
* Tested on computers and with the firmware in QEMU, not yet on a board or a Raspberry Pi.

## What's new in v0.6.2

[Download v0.6.2](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.6.2). Update the firmware of an Olimex board with the ESP32-C6, and the script on a Raspberry Pi with a protected card. Otherwise it is the same as v0.6.1.

* **Fixed**: the ready-built firmware of v0.6.0 and v0.6.1 lost packets between the Olimex board and its ESP32-C6. The releases are now built with ESP-IDF v5.5.6, which does not do this.
* **Fixed**: on a Raspberry Pi with a protected card, `sudo displaysk-protect-sd update` installed the new player but could leave the card writable until a restart. With the script of v0.6.1 or earlier, restart the Pi when it says so.
* Versions: firmware and players 0.6.2; `displaysk-editor` is still 0.6.0 and the remote 0.2.0. From v0.4.4 or later, flashing the app alone is enough.

## What's new in v0.6.1

[Download v0.6.1](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.6.1): fixes for the displays. Update the firmware or the player; the editor plugin has not changed.

* **Fixed**: a display could jump back to the previous page by itself when the page was changed just as the server answered an older message, so the next tap could land on the wrong page. A page changed while the connection is down is now kept too.
* **Fixed**: a board stayed on NO SIGNAL K when the server, or a proxy in front of it, closed the connection properly. A normal signalk-server restart was not affected.
* **Fixed**: with many values on a page, the boards' firmware could show an answer from the server up to 3 seconds late: part of every burst of values was dropped and had to be sent again. On the Olimex board over Wi-Fi, a tap on a selector now shows within 0.23 s; it took up to 1.2 s.
* **Fixed**: when a value changed twice within 200 ms, signalk-server kept the second change from the display. A switch, lamp or alarm that is reported only when it changes could then stay wrong. Controls and states now get every change at once; measured numbers get the newest value every 200 ms.
* **New**: a [90-second film](docs/preview.mp4) of every widget and the main features.
* Versions: firmware and players 0.6.1; `displaysk-editor` is still 0.6.0 and the remote 0.2.0. From v0.4.4 or later, flashing the app alone is enough.
* Tested on computers, with the firmware in QEMU, and on the Olimex + ESP32-C6 board over Wi-Fi.
* **Known problem**: on the Olimex board with the ESP32-C6, the ready-built firmware of v0.6.0 and v0.6.1 loses some packets on the link to the C6. The display stays connected or reconnects by itself. Fixed in v0.6.2.

## What's new in v0.6.0

[Download v0.6.0](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.6.0): plugin, remote, firmware for the three board profiles, and ready-built players, the Android and iOS apps included.

* **Switch panel pages**: tabs, switches, dimmers, − / + steppers, value cards, tanks, and arrows that show where the power flows ([MDL.md](MDL.md#widgets)). They need firmware or player 0.6.0.
* **Boat drawings**: a side and a top view of your boat on the display, with its lights and cabins lighting up. The editor draws them ([Boat drawings](#boat-drawings)).
* **DHCP or a static address**, for Ethernet and Wi-Fi each, on the display's Settings screen: IP address, network mask, gateway and DNS ([docs/settings.md](docs/settings.md#network-address-dhcp-or-static)).
* **A demo**: a pretend X-Yachts X-362 Sport with its own server, in one command ([demo/](demo/README.md)).
* **DisplaySK on phones and tablets**: an app for Android and one for iPhone and iPad. See [Players](#players-displaysk-on-a-computer-a-phone-or-a-tablet-players).
* The players for macOS, Windows, Linux, Android, iOS and iPadOS are now one Qt application ([players/qt](players/qt/README.md)). The Raspberry Pi players are as before.
* **Fixed**: the number on a slider now follows your finger; it used to wait for Signal K's answer.
* **Small touchscreens** on a Raspberry Pi (800×480): the picture is scaled to the screen without a desktop too, and the demo has [pages made for one](demo/README.md#on-a-small-touchscreen).
* **Raspberry Pi switched off at the breaker**: [`protect-sd.sh`](players/raspberry-pi-lite/README.md#switching-off-by-cutting-the-power) makes the SD card read-only and still keeps the display's settings. The [Raspberry Pi guide](docs/raspberry-pi-image.md) goes from an empty card to a finished display.
* **Fixed**: a Raspberry Pi player that started before NetworkManager had no Wi-Fi list on its Settings screen.
* **Fixed**: a quick tap could be lost while the screen was being repainted (boards and Raspberry Pi).
* **Fixed**: one long swipe could turn two pages or more. Every display had this.
* **Fixed**: Settings on a board without Wi-Fi (the Olimex board alone) no longer shows an empty list of networks.
* **Fixed**: touch on a Raspberry Pi with SDL on the console, without a desktop.
* The boards' firmware is now also tested in Espressif's QEMU, an emulated ESP32-P4 ([docs/reproducibility.md](docs/reproducibility.md#38-the-firmware-in-qemu)).
* Versions: firmware, players and `displaysk-editor` 0.6.0; the remote is still 0.2.0. From v0.4.4 or later, flashing the app alone is enough.
* Tested headless on computers, in Android emulators and iPhone and iPad simulators, and the firmware in QEMU. The Raspberry Pi player also ran on a Pi 3 B+ with an 800×480 touchscreen, its plug pulled included. Not yet on a board, on a real phone or tablet, nor by hand in a window.

![The demo boat: Overview, Lights, Power and Hydraulics](docs/display-x362.png)

*The demo boat's pages, drawn by the firmware's code.*

<p>
<img src="docs/players/player-iphone-sail.png" width="130" alt="The Sail page on an iPhone">
<img src="docs/players/player-android-wind.png" width="126" alt="The Wind page on an Android phone">
<img src="docs/players/player-ipad-instruments.png" width="390" alt="The Wind page with drawn widgets on an iPad">
</p>

*DisplaySK in an iPhone simulator, an Android emulator and an iPad simulator.*

## What's new in v0.5.1

[Download v0.5.1](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.5.1): plugin, remote, firmware for the three board profiles, and ready-built players.

* **SSL on in the Signal K server**: displays and players connect over `wss://` and `https://`, found by mDNS or set by hand. They remember the server's certificate the first time and refuse another one until you press **Trust new certificate**. See [docs/tls.md](docs/tls.md).
* **Fixed**: a display whose access was removed in the admin, or whose token expired, stayed on NO SIGNAL K. It now asks for access again.
* **Fixed** in the editor: **Retry** after a new login threw away unsaved changes. The login page now opens in a new tab.
* Versions: firmware, players and `displaysk-editor` 0.5.1; the remote is still 0.2.0. From v0.4.4 or later, flashing the app alone is enough.
* Tested with the players on macOS, Linux and Windows (Wine), and on the Olimex + ESP32-C6 board over Wi-Fi with serial logs. The 0.5.1 desktop player also ran on a real Raspberry Pi 3 B+, over `ws://`. Not yet: TLS on the Waveshare kit, over Ethernet or on a real Raspberry Pi, or **Trust new certificate** pressed on a board's screen.

## What's new in v0.5.0

[Download v0.5.0](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.5.0): plugin, remote, firmware for the three board profiles, and ready-built players. Inspired by the widget library of [SKip](https://github.com/halos-org/skip#widget-library).

* **Eleven new widgets**, drawn on the display: `wind`, `compass`, `heel`, `horizon`, `position`, `clock`, `graph`, `battery`, `select` (a row of choices, for example a charger's mode), `alert` (a Signal K notification) and `timer` (start countdown). See [MDL.md](MDL.md#widgets).
* **Autopilot controls**: the `autopilot` widget shows the state, target and heading, and has STANDBY, the modes, ±1°, ±10° and tack buttons. STANDBY takes one tap; engaging, changing mode and tacking take two, because spray can press a touch screen. The plugin drives the server's autopilot. See [MDL.md](MDL.md#autopilot), and its safety note.
* **Coloured zones** (`zones=`) on values, bars, dials, heel gauges, graphs and batteries. The editor can take them from the server's metadata.
* `value` can show its lowest and highest value (`minmax=on`) and a small graph behind the number (`minutes=`). `bar` can stand upright (`vertical=on`).
* **The editor** previews all of them with live values, and **KIP / SKip** and **From Signal K** use them. A display with older firmware skips the new widgets, and the Displays tab says so.
* **Fixed**: the display could stop for good while it drew a page, when LVGL resized a touch widget at the wrong moment.
* **Fixed**: a dial with a range under 1 (`min=0 max=0.5`) could crash the players on x86 computers.
* A 3D-printable [case](enclosures/olimex-p4-c6/README.md) for the Olimex boards and a 12 V converter, not printed yet.
* Versions: firmware, players and `displaysk-editor` 0.5.0; the remote is still 0.2.0.
* Tested in the simulator, with the players on macOS, Linux and Windows (Wine), and on the Olimex + ESP32-C6 board with simulated boat data. The autopilot controls were tested on the same players and board with a pretend autopilot and with the emulator of `@signalk/signalk-autopilot` 2.6.0. Not yet: a real autopilot, the Waveshare kit, a real Raspberry Pi, real boat data, or the new buttons touched by hand on a board.

![The drawn widgets](docs/display-instruments.png)

Older releases, v0.4.0 to v0.4.4: [CHANGELOG.md](CHANGELOG.md).

## Screens

The images below come from the real firmware UI code (`ui.c`, `layout.c`, LVGL 9.6) running in the host simulator, from the example layouts. Regenerate them with `host-test/sim/figures.sh`.

**Portrait** (`examples/default.mdl`, the layout new displays receive): Sail, Wind, Nav and Boat.

![Portrait display, day palette](docs/display-portrait.png)

![Portrait display, night palette](docs/display-portrait-night.png)

**Landscape** (`examples/landscape.mdl`, e.g. a helm or nav-station display): Sail, Wind and Boat.

![Landscape display, day palette](docs/display-landscape.png)

![Landscape display, night palette](docs/display-landscape-night.png)

**A switch panel** (`examples/x362.mdl`, the [demo](demo/README.md)): Overview, Lights, Power and Hydraulics of an X-Yachts X-362 Sport.

![The demo boat, day palette](docs/display-x362.png)

![The demo boat, night palette](docs/display-x362-night.png)

**A real boat's data** (`examples/boat-data.mdl`): 16 pages made with the editor's **⚡ From Signal K** from a boat's own server, then edited by hand ([examples §8](docs/examples.md#8-a-real-boats-data-made-with-from-signal-k)).

![A real boat's layout, 16 pages](docs/display-boat.png)

*Day and night palettes. In the night palette everything is red on black, to keep night vision.*

**Settings**: network, Signal K server and display id are set on the display itself, by touch or keyboard ([docs/settings.md](docs/settings.md)).

<p>
<img src="docs/settings/settings.png" width="190" alt="Settings: status and Wi-Fi networks">
<img src="docs/settings/settings_join.png" width="190" alt="Joining a Wi-Fi network">
<img src="docs/settings/settings_server.png" width="190" alt="Typing the Signal K server">
<img src="docs/settings/settings_display_id.png" width="190" alt="Typing the display id">
</p>

## Documentation

| | |
|---|---|
| [docs/architecture.md](docs/architecture.md) | How the system is built: components, deployment, firmware tasks, design decisions |
| [docs/data-flow.md](docs/data-flow.md) | Every Signal K path and message, with sequence diagrams |
| [docs/players.md](docs/players.md) | The display on a Raspberry Pi, a PC, a Mac, a phone or a tablet: design, two outputs, configuration, packaging |
| [docs/raspberry-pi-image.md](docs/raspberry-pi-image.md) | A Raspberry Pi Lite player, from an empty SD card to the boat |
| [docs/settings.md](docs/settings.md) | The Settings screen, view by view: Wi-Fi, server, display id, access, keyboard use |
| [docs/tls.md](docs/tls.md) | `wss://` and `https://` to the Signal K server |
| [docs/examples.md](docs/examples.md) | Worked examples: MDL source next to the rendered screens, commands, scenes, curl |
| [docs/reproducibility.md](docs/reproducibility.md) | How to reproduce every test, figure and screenshot, and what is verified |
| [MDL.md](MDL.md) | The layout language |
| [docs/schemas/](docs/schemas/) | JSON Schemas of the layout document, the `displays.*` values, the plugin's and the players' configuration, and the KIP / SKip import ([list](docs/README.md#schemas)) |
| [demo/README.md](demo/README.md) | A pretend boat with its server, to try or show DisplaySK |
| [CHANGELOG.md](CHANGELOG.md) | Older releases |

## 1. Signal K plugin and visual editor (`signalk-plugin/`)

Install it on the Signal K server:

```sh
cd ~/.signalk
npm install /path/to/signalk-plugin
npm install /path/to/signalk-remote      # optional: the DisplaySK Remote web app
sudo systemctl restart signalk
```

Enable **DisplaySK Editor** in Admin → Plugin Config. Then open **Webapps → DisplaySK Editor** (`http://<server>:3000/displaysk-editor/`); the remote is at `/displaysk-remote/`. If Signal K security is on, you need to be logged in as an administrator for the editor, and as a user with write access for the remote. Both also work over `https://`.

> **Upgrading from `signalk-mast-display`**: the packages were renamed `displaysk-editor` and `displaysk-remote`, which changes the web app paths and the plugin id. Uninstall the old packages (`npm uninstall signalk-mast-display signalk-mast-display-remote` in `~/.signalk`), install the new ones, and keep your layouts and scenes by renaming `~/.signalk/plugin-config-data/signalk-mast-display.json` to `displaysk-editor.json` before restarting.

![DisplaySK Editor: a stack page with live values](docs/screenshots/editor-stack-page.png)

### No boat at hand?

`demo/run.sh` starts a server with a pretend X-Yachts X-362 Sport, whose lights, inverter and hydraulics answer your taps ([demo/](demo/README.md)). Or add live data to your own server:

### Demo data: the public Signal K demo server

Without a boat, your Signal K server can take live data from the public demo server at
`wss://demo.signalk.org/signalk/v1/stream`: position, speed, heading, wind, depth and AIS
targets from a real boat. The displays then show moving values, and the editor's preview
does too. Your server connects to the demo server; the displays keep connecting to your
server, as usual, because the pages come from the plugin there.

In the Signal K admin, **Server → Data Connections → Add** (labels as in signalk-server 2.31):

| Field | Value |
|---|---|
| Data Type | **Signal K** |
| ID | `signalk-demo` (any name) |
| SignalK Source | **WebSocket SSL** (`wss`) |
| Host, Port | `demo.signalk.org`, `443` (discovery off) |
| 'self' handling | **Map remote 'self' to local 'self'** (the default) |

Save and restart the server. The *self* mapping makes the demo boat your `vessels.self`, which
is what the displays read. Under **Dashboard**, the connection shows a deltas-per-second rate,
and the **Data Browser** fills with `navigation.*`, `environment.wind.*` and the rest.

The same thing in `~/.signalk/settings.json` (stop the server first, then add it to `pipedProviders`):

```json
{
  "id": "signalk-demo",
  "enabled": true,
  "pipeElements": [{
    "type": "providers/simple",
    "options": {
      "type": "SignalK",
      "logging": false,
      "subOptions": { "type": "wss", "host": "demo.signalk.org", "port": 443, "selfHandling": "useRemoteSelf" }
    }
  }]
}
```

With the official Docker image the file is in the container's `/home/node/.signalk/` (a volume),
so edit it with `docker exec`, or use the admin, then `docker restart <container>`. The demo server
needs internet access, and its values replace any sample data on the same paths. To stop, disable
or delete the connection. Tested with signalk-server 2.31.1 in Docker on 2026-12-19: the server
connects and the data shows in the Data Browser.

The editor has three tabs.

**Layouts** is where you build pages:

* **Layouts**: a library of layouts. Create, duplicate, rename or delete them.
* **⚡ From Signal K** (next to **+ New**) generates pages and widgets from the Signal K paths on your server:
  * It reads the server's current values (`/signalk/v1/api/vessels/self`) and their units, and groups them, most useful first: Navigation, Wind, Depth, Performance, Steering, Course, Batteries, Tanks, Engine, Outside, Tide, Under keel, Solar, Charging, Cabin, Electrical, Environment and Other.
  * The groups ticked at first are the ones that fit on the display (16 pages) in that order; Other is never ticked at first. Tick and untick them as you like: the summary says how many pages and widgets you get, and how many values would be left out.
  * Each battery, solar panel, charger, engine and cabin gets a page of its own, titled "House battery", "Bimini solar", "Saloon"…, with its values in a fixed order (SOC, volts, amps, power, temperature, time left) and up to 8 on the page. Smaller ones share a page.
  * Each value gets a widget: well-known paths get their usual name (SOG, COG, AWA, TWS, DEPTH, DIST WPT, XTE, TIDE…), others a label from the path (`electrical.batteries.bowThruster.voltage` → BOW THR VOLTS; just VOLTS on the battery's own page). Words are shortened only when the 15 characters need it. Tanks are labelled FUEL, or FUEL 1, FUEL 2 when there are several. Units follow the Signal K unit: m/s → knots, rad → bearing for headings and courses and ±angle (port/starboard) for the rest, K → °C, ratio → %, V, A, m; values the display shows as plain numbers name their unit in the label (BARO Pa, TTG s). Paths the server has no units for get them from their name. Tank levels and battery charge become bars (0–100 %), on/off values LEDs.
  * Position, UTC and attitude get their own widgets (`position`, `clock`, `horizon`), and the warning and alarm ranges in the server's metadata become `zones=`.
  * Left out: names and other text, notifications, the displays' own paths, the server's and the host computer's statistics, sensor housekeeping (a sensor's own battery and link quality), energy counters (J) and charger inputs. Paths with no value yet are kept when their unit is known: they show `--` until data arrives.
  * **Into**: a new layout (name, portrait or landscape), or more pages at the end of the current layout. **Pages**: grid (sized to the widgets on each page, so a single value fills the screen) or stack. **Widgets per page**: 2 to 8; a larger group continues on "Course 2", "Course 3"… (with 4 or more per page, a single value left over joins the page before).
  * The display's limits are kept (16 pages, 160 widgets, 128 paths); the dialog says how many values were left out. Nothing is published until you press Save, and Undo removes what was generated.
* **⇪ KIP / SKip** imports the dashboards of [KIP](https://github.com/mxtommy/Kip) or [SKip](https://github.com/halos-org/skip) (a fork of KIP 4.8), one page per dashboard:
  * **From**: a configuration they saved on this server (`applicationData/global|user/kip|skip/11`, read with the editor's admin login; the server keeps them only when security is on), or a file they downloaded (Settings → Configurations → Download: `KipConfig.json`, `SkipConfig.json`). KIP 3.x and later (configuration version 11 or newer) and every SKip; an older KIP file must be opened once in KIP to upgrade it.
  * Numbers become values, text widgets text, date & time a clock, radial gauges dials, linear gauges bars (upright ones too), the compass, wind, heel, horizon, position, data chart, race timer and battery monitor widgets their DisplaySK equivalents, zones panels alerts, autopilot heads autopilot controls, sliders sliders that PUT their path, switch panels toggle buttons, push buttons (press/release) and LEDs. Labels, decimals, scales and KIP's colours are kept; units are mapped to DisplaySK's (degrees → bearing or port/starboard angle). Chart plotters, AIS radars and the other widgets DisplaySK has no equivalent for are left out and listed under **Details**, with any unit shown differently (°F → °C).
  * **Widgets**: as in KIP (free: KIP's 24×24 grid scaled to the screen), grid or stack. **Into**: a new layout (portrait or landscape) or more pages in the current one. The display's limits are kept, nothing is published until you press Save, and Undo removes what was imported.
  * In code: `MDL.kipInfo(json)` and `MDL.importKip(json, { orientation, placement, dashboards, into })` in `public/mdl.js`. The part of the KIP/SKip format read is in [`docs/schemas/kip-import.schema.json`](docs/schemas/kip-import.schema.json).
* **Pages**: add, duplicate, reorder (▲▼) and delete pages. Each page uses one layout mode:
  * **stack**: full-width rows
  * **grid**: columns × rows
  * **free**: absolute positions
* **Widgets**: add them from the palette above the preview. Click a widget in the preview to edit it in the inspector on the right.
  * **Free layout**: drag a widget to move it, and drag its corner to resize it (10 px snap, arrow keys to nudge).
  * **Stack and grid**: drag a widget onto another one to reorder them.
* **Inspector**:
  * Signal K paths autocomplete from your server.
  * Units, decimals, ranges and coloured zones. **Use the zones from Signal K** copies the ranges in the server's metadata.
  * **Orientation** (portrait / landscape) is set per layout, under Screen settings or the layout's own settings. Switching it re-flows stack and grid pages and scales free pages. New layouts ask for an orientation and start with a page that suits it.
  * Colors: a theme slot or a custom color.
  * Touch section: which events are sent, the action (PUT a path or publish a delta, toggle, value or press/release values), and goto.
* **Preview**: shows live Signal K values, or demo values. It has a **Night** palette preview, and errors appear in a banner as you type.
* **Editing**: undo/redo (Ctrl+Z / Ctrl+Y), duplicate (Ctrl+D), Delete, save (Ctrl+S).

![Grid page with touch widgets and the Touch section of the inspector](docs/screenshots/editor-touch-widgets.png)

![The drawn widgets in the editor, with live values](docs/screenshots/editor-instruments.png)

![Generate from Signal K: the dialog](docs/screenshots/editor-generate-dialog.png)

![A layout generated from the sample data](docs/screenshots/editor-generated-layout.png)

![Import from KIP or SKip: the dialog](docs/screenshots/editor-import-dialog.png)

![A KIP dashboard imported, with live values](docs/screenshots/editor-imported-layout.png)

![A landscape layout in the editor](docs/screenshots/editor-landscape-layout.png)

#### Boat drawings

**Boat drawings**, in the list on the left, holds the drawings of the current layout. **+ Side** and **+ Top** start from a simple yacht, and ✎ opens the editor:

![The editor of the boat's drawings](docs/screenshots/editor-boat-plan.png)

* **Start from** the X-362 of the demo, another sloop, or an empty sheet (**+ Drawing…**), or from a picture of your own boat (**⇪ Import…**, below). To draw over a picture by hand, choose it under **Picture**: it stays in your browser and is not saved.
* **Draw** with Area, Line, Box, Circle and Text. A click adds a point; a double click or Enter ends the shape, Esc drops it.
* **Change** a shape with Select: drag it or its points, drag a small dot to add a point, double-click a point to make it round or sharp. Alt leaves the grid, the arrow keys nudge.
* **Lights up**: give a shape a Signal K path and a color, and it takes that color while the path is on. **All lit** shows them all.
* **Done** keeps every change as one undo step in the layout; **Cancel** drops them.

Put a drawing on a page with the **boat** widget. In text: [MDL.md](MDL.md#boat-drawings).

##### Import a drawing from a picture

**⇪ Import**, next to **+ Side** and **+ Top**, traces a side or top view into shapes:

![Tracing the top view of a sheet with two drawings](docs/screenshots/editor-plan-import.png)

1. **Find your boat** on [Drawing Database](https://drawingdatabase.com/category/watercraft/yacht/), [The-Blueprints](https://www.the-blueprints.com/blueprints/ships/yachts/), [SailboatData](https://sailboatdata.com/) or in its brochure. Right-click the drawing, **Copy image**, and paste it in the dialog. You can also save it and choose the file, or drop it there. PNG, JPEG, GIF, WebP and SVG work; for a PDF, take a screenshot.
2. **Choose the view.** The drawings found on the sheet are framed: click one, or drag around another part. **Turn** and **Mirror** bring the bow to the right.
3. **Give the boat's length**, so that one unit of the drawing is 1 cm.
4. **Choose the shapes**: the outline (blue), closed areas such as sails, cabins and windows (green), parts drawn solid (orange), and single lines such as wires (pink, off at first). Move **Detail**, **Smallest**, **Contrast** and **Close gaps** until the preview looks right.
5. **Create drawing.** Then delete what you don't need, correct points and give the cabins their lights. The picture stays visible for that until you remove it; it is not saved. For the other view, press **⇪ Import…** again: the sheet is still there.

The best sources are clean line drawings, 1000 pixels wide or more. Hatching, dimension lines and shaded pictures give extra shapes, and an outline with gaps may need **Close gaps**. A display takes at most 160 shapes and 2000 points in all its drawings; the import stays within what is left.

The editor doesn't download from these sites: SailboatData refuses programs, and The-Blueprints asks people not to republish what they buy there. The picture is read in your browser and is not sent or saved anywhere; only the shapes go into the layout. **Most of these drawings are under copyright**: use them for your own boat's display, and ask the owner before you publish a layout made from one.

![The demo's Lights page in the editor](docs/screenshots/editor-x362-lights.png)

**Displays** lists every display:

* Each display shows whether it's online, its firmware, and the layout assigned to it. Each layout is marked ▯ portrait or ▭ landscape.
* **Mounted: normal / upside down** turns the display another 180°.
* A warning appears if the layout doesn't match the panel's size (it is then centred, or clipped).
* **Live page control** changes the page right away.
* **Auto-cycle** switches pages on a timer.
* The **night palette** setting applies to all displays.
* A **command line** sends Nextion-style commands to a display.
* New displays appear by themselves when they connect. Until you add them, they show the first layout.

![Displays tab: three displays, one portrait, one landscape mounted upside down, one newly detected](docs/screenshots/editor-displays.png)

**MDL source** shows the same layout as text ([MDL.md](MDL.md)). Edit it there and press Apply. Comments are not kept when the visual editor rewrites the text.

**Save** checks every layout, stores the configuration and restarts the plugin. Every display then gets its layout within a second. What is stored: [schema](docs/schemas/plugin-config.schema.json), [example](signalk-plugin/examples/plugin-config.json).

### Remote control and scenes (`signalk-remote/`)

**DisplaySK Remote** is a separate web app, made for a phone in the cockpit. It uses only standard Signal K paths and PUT requests, so crew users with write access can use it without administrator rights. See [signalk-remote/README.md](signalk-remote/README.md).

<p>
  <img src="docs/screenshots/remote-displays.png" width="230" alt="DisplaySK Remote: displays and pages">
  <img src="docs/screenshots/remote-scene-applied.png" width="230" alt="DisplaySK Remote: scene applied">
  <img src="docs/screenshots/remote-edit-scene.png" width="230" alt="DisplaySK Remote: creating a scene">
  <img src="docs/screenshots/remote-night.png" width="230" alt="DisplaySK Remote: night palette">
</p>

*DisplaySK Remote on a phone: displays and their pages, the Anchoring scene applied, creating a scene, and the night palette.*

* **Displays**: whether each display is online, its orientation, all its pages and the page it shows now. Tap a page to show it on that display.
* **Scenes**: named display→page sets, for example ⚓ Anchoring, 🧭 Navigation, ⛵ Sailing, 🏁 Starting, ⬆️ Windward or ⬇️ Running. One tap applies a scene to every display.
  * A scene stays highlighted while it still matches what the displays show.
  * **Edit scenes** creates a scene from the pages shown now. You can rename, change, reorder and delete scenes.
* **🌙**: switches the night palette on all displays.
* Scenes are stored in the plugin's configuration. Saving from the layout editor keeps them.
* The layout editor's top bar has a **Remote ↗** link to this app.

| Signal K path | |
|---|---|
| `displays.list` | All displays: `{id, name, online, orientation, page, pageId, pages:[{id,title}], night}` |
| `displays.scenes` | `[{id, name, icon, pages:{displayId: pageId}}]`. PUT the whole list to change them. |
| `displays.scene` | PUT a scene id or name to apply it. Unknown displays or missing pages are skipped and reported. |
| `displays.activeScene` | The last scene applied: `{id, name, time, applied, skipped}` |

Because scenes and pages are plain Signal K paths, Node-RED, KIP buttons or WilhelmSK can use them too. For example, Node-RED could apply "Starting" five minutes before a race.

### Multiple displays

Every display runs the same firmware with its own **display id** (`mast`, `helm`, `cockpit`…). It comes from menuconfig, unless one was saved on the display: typed on its **Settings → Display id** screen, or given by **Rename** in the editor's Displays tab (see *Renaming a display* below). Each display:

* uses its own `displays.<id>.*` paths,
* keeps its own current page,
* runs the actions of its own layout.

| Signal K path | Direction | Value |
|---|---|---|
| `displays.announce` | display → (PUT) | `{id, fw, w, h, touch}` on connect and every minute. Shows the display as online in the editor. |
| `displays.<id>.config` | → display | Compiled layout for this display, with its rotation and the splash screen (`splash`) |
| `displays.<id>.page` | ↔ (PUT) | Page index. Also accepts a page id, `next` or `prev`. |
| `displays.<id>.night` | ↔ (PUT) | Night palette (applies to all displays) |
| `displays.<id>.command` | → display (PUT) | Nextion-style commands: `bsp.text="hi"; dpt.visible=0; page wind` |
| `displays.<id>.event` | display → | Touch events `{display, page, id, event, value, time}`, re-published as deltas for Node-RED and others |
| `displays.<id>.rename` | → display (PUT) | PUT a new id. The plugin sends `{to, seq}`; the display saves the id and reconnects under it. Cleared (`null`) once it announces itself with the new id. |

#### Renaming a display

* **On the display**: Settings → **Display id** (the button next to **Server**; the line beside it shows the id in use and where it comes from), type the id and press Save. **Firmware's** (or an empty field) goes back to the firmware's id. The id is saved in NVS (`disp_id`) and used instead of menuconfig's, also after a restart.
* **From the editor**: Displays tab → **Rename** on an online display, or a PUT to `displays.<id>.rename`. The plugin moves the display's settings (layout, name, mounting, auto-cycle), its current page and its scene pages to the new id, and tells the display, which saves the id and reconnects. Only for displays that are online and whose firmware announces that it follows renames (`rename: true` in the announce); older firmware shows the button greyed out. The new id must not be used by another display.
* Ids: `a-z`, `0-9` and `_`, up to 15 characters (capitals typed on the display become lower case); `announce`, `list`, `scene`, `scenes`, `activescene` and `all` are reserved.
* The Signal K token stays valid: it does not depend on the id. Only the access request's name in the admin (`mast-display-<id>-…`) keeps the old id.

### Splash screen

![The splash screen card in the editor's Displays tab](docs/screenshots/editor-splash.png)

Every display shows a splash screen when it starts. It goes away when the **first Signal K value** for its layout arrives, after the **timeout** (15 000 ms by default, at most 60 000 ms), or at a tap or a key press.

| Built-in logo (default) | An image from the editor (BMP, dark background, shrunk to fit) |
|---|---|
| <img src="docs/splash/splash.png" width="200" alt="The built-in DisplaySK logo, centred on white"> | <img src="docs/splash/splash_bmp.png" width="200" alt="A wide BMP shrunk to the screen width on a dark background"> |

* **Editor, Displays tab, Splash screen** (one splash screen for all displays): **Choose image…** takes PNG, BMP (16/24/32-bit, uncompressed) or GIF (animated too), up to 1920×1920 pixels and 1 MB. The editor converts other images (JPEG, WebP, SVG…) to PNG and shrinks larger ones. **Use the DisplaySK logo** goes back to the built-in image. **Timeout** (ms, 0 = no splash screen) and **Background** take effect when you press Save.
* The image is centred on the background colour. An image larger than the screen is shrunk to fit; a smaller one is not enlarged.
* **How it reaches the display**: the layout in `displays.<id>.config` carries `splash: {ms, bg, hash, fmt, size}` (`hash` "" = the built-in logo). When the hash differs from the one in its flash, the display downloads the image from `GET /plugins/displaysk-editor/splash/<hash>` with its device token, checks its size, hash (FNV-1a) and format, and saves it in its `splash` partition (players: `splash.bin` in their data directory). The new image shows from the **next start**; the display never waits for the network to show it. A failed download is tried again a minute later.
* With security on, the download needs a server that lets read-only device tokens read plugin routes (signalk-server 2.31 or later; tested with 2.31.1). On older servers the display keeps the image it has.
* An image that fails its checks in flash, or any decoding error, falls back to the built-in logo.

### REST API (used by the editor)

These routes are admin-only when security is on:

* `GET /plugins/displaysk-editor/api/state`
* `PUT …/api/config`
* `POST …/api/compile`
* `POST …/api/displays/<id>/page|night|command|rename`
* `PUT …/api/splash` (the image bytes; `X-File-Name` header), `DELETE …/api/splash` (back to the built-in logo), `GET …/api/splash/image` (the current image)

The displays download the splash image from `GET /plugins/displaysk-editor/splash/<hash>`, which read-only device tokens may read.

Settings from v0.1 and v0.2 are migrated automatically, to layout `default` on display `mast`.

### Tests

* `cd signalk-plugin && node test.js` covers the compiler, the parse/print round trip, generating pages from Signal K paths (`MDL.suggest` / `MDL.generate` / `MDL.defaultGroups`: units, labels, groups, a page per battery, what is left out, grid sizes, adding to a layout, the 16-page budget, the limits), importing KIP and SKip configurations (`MDL.kipInfo` / `MDL.importKip` on `examples/kip-config.json` and inline SKip configurations: every widget kind, units and scales in KIP and SKip versions, groups, placements, adding to a layout, the limits, refused and hostile input), multiple displays, events, commands and the REST API.
* `test-e2e/` runs the editor against a real Signal K server, with sample data and two simulated displays, in headless Chrome. It needs Playwright for Python. See the comments in `reset.sh`. It covers:
  * dragging and resizing widgets, undo and redo
  * building a grid page with a toggle button
  * reordering widgets, validation errors
  * saving and checking that the displays receive the new layout
  * adding a newly detected display and assigning it a layout
  * live page control and the MDL source round trip
  * **From Signal K**: generating a layout from the server's sample data, adding its pages again to the same layout (unique ids), undo, saving it and giving it to a display
  * **KIP / SKip**: importing the sample KIP configuration as saved on the server (the applicationData answers are given by the test, as security is off), the Details list, the imported layout with live values, a downloaded file added as a grid page, undo, a file that is not KIP's refused, no applicationData requests when security is off, and saving
  * `e2e_remote.py` tests DisplaySK Remote on a phone-sized screen with three displays: it lists the displays and their pages, sets pages, creates and edits scenes, applies them, checks that a scene stops matching after a manual change, uses night mode, and checks that scenes are saved
  * `e2e_security.py` (with `SECURITY=1`, and `TLS=1` for https/wss) checks what nobody, a read-only user, a read/write user, an administrator and a device token may do, and that unsaved changes in the editor survive a new login.
  * creating a landscape layout, mounting a display upside down (the display receives 1280×720 with rotation 180°), and switching an existing layout from portrait to landscape
  * the drawn widgets (`examples/instruments.mdl`): live values, zones, notification text escaped, every new type added from the palette, zones taken from the server's metadata, and the notice for a display with older firmware
  * the splash screen: a BMP uploaded and downloaded by a fake display, a large JPEG converted to PNG, a non-image refused, timeout and background saved, back to the logo
  * `e2e_plan.py`, against the [demo](demo/README.md): the switch panel widgets' events carried out by the demo boat, their live previews, and the editor of the boat's drawings (every tool, points, curves, undo, lights, renaming, saving, what the display receives), and the import from a picture (a sheet with two views, a pasted picture, turning, mirroring, choosing a part)

## 2. Firmware (`firmware/`)

The firmware uses ESP-IDF **v5.5.x**, the toolchain Olimex validated. HDMI support comes from Olimex's LT8912B BSP, so clone their repo next to this folder:

```sh
git clone https://github.com/OLIMEX/ESP32-P4-PC.git     # next to DisplaySK/
cd DisplaySK/firmware

# Olimex ESP32-P4-PC
idf.py -B build/pc -DMAST_BOARD=olimex_p4_pc set-target esp32p4
idf.py -B build/pc menuconfig          # Mast display → display id, Signal K, touch
idf.py -B build/pc build flash monitor

# Olimex ESP32-P4-PC + ESP32-C6-DevKit-Lipo on the UEXT ribbon (Wi-Fi)
idf.py -B build/pcc6 -DMAST_BOARD=olimex_p4_pc_c6 set-target esp32p4
idf.py -B build/pcc6 build flash monitor

# Waveshare ESP32-P4-Module-DEV-KIT + Olimex MIPI-HDMI
idf.py -B build/ws -DMAST_BOARD=waveshare_p4_module_devkit set-target esp32p4
idf.py -B build/ws menuconfig          # optional: Wi-Fi can also be set on the screen (see Settings)
idf.py -B build/ws build flash monitor
```

If the repo is somewhere else, add `-DOLIMEX_P4PC=/path/to/ESP32-P4-PC` to the build command.

**Partition table**: `partitions.csv` has a 1 MB `splash` partition (the splash screen image, see [Splash screen](#splash-screen)) after the app. The first update from v0.4.x or older needs a full `idf.py flash`, which writes the new partition table; NVS stays where it was, so the saved settings are kept.

### Board profiles

A **board profile** (`-DMAST_BOARD=…`, files in `firmware/profiles/`) sets everything board-specific. Each build directory keeps its own `sdkconfig`, so you can build for both boards side by side.

| | Olimex ESP32-P4-PC (`olimex_p4_pc`) | Waveshare ESP32-P4-Module-DEV-KIT (`waveshare_p4_module_devkit`) |
|---|---|---|
| HDMI | LT8912B on the board | **Olimex MIPI-HDMI** module (also LT8912B) on the 15-pin DSI connector, with an FPC-15-1.0 cable |
| Ethernet | IP101, address 1 | IP101GRI, address found by scanning. Same pins: MDC 31, MDIO 52, reset 51, REF_CLK 50 |
| Wi-Fi | none on the board; `olimex_p4_pc_c6` adds an ESP32-C6-DevKit-Lipo on UEXT (see below) | **Wi-Fi 6** through the ESP32-C6 on the module (ESP-Hosted over SDIO) |
| USB touch | 4 USB-A behind a hub (hub reset on GPIO21) | 1 USB-A. Set its jumper caps to **HOST** mode. |
| Chip revision (default) | ESP32-P4 v1.x | ESP32-P4 v3.x (kits also ship with v1.x: build with `-DMAST_CHIP_REV=v1`) |

* **One HDMI driver for both boards**: the Olimex BSP's LT8912B driver works unchanged for the MIPI-HDMI module. It uses the same bridge, I2C on GPIO7/8 (which the Waveshare board also routes to its DSI connector), 2 DSI lanes, and DSI power from the P4's LDO_VO3 at 2.5 V (Waveshare's own examples use the same).
* **Chip revision**: ESP32-P4 boards ship with v1.x or v3.x silicon, and the firmware must be built for the right one. If the bootloader refuses your chip, rebuild with `-DMAST_CHIP_REV=v1` or `-DMAST_CHIP_REV=v3`. `idf.py monitor` shows the chip revision.
* **Wi-Fi co-processor**: ESP-Hosted expects **slave firmware that matches the host version** (`esp_hosted` 2.12–2.x) on the ESP32-C6.
  * Kits ship with a factory C6 firmware that reports version 0.0.0. Scan, join and reconnect work with it, but the log warns "Version mismatch … Upgrade co-proc to avoid RPC timeouts".
  * **Updating the C6 without wiring** (done on one kit, 2026-12-20): ESP-Hosted can send a new slave image to the C6 over the SDIO link itself (`esp_hosted_slave_ota_begin/write/end`; see the `host_performs_slave_ota` example in the `esp_hosted` component). Build the slave from the same `esp_hosted` version as the P4 firmware (`managed_components/espressif__esp_hosted/slave`, `idf.py set-target esp32c6 build`; SDIO is the C6 default), and run the update from a P4 build that keeps this project's partition table, so the saved Wi-Fi, server and token survive. Don't flash the example itself: its partition table overlaps this project's NVS. The firmware has no built-in updater: this was a one-off test build.
  * If Wi-Fi doesn't start ("co-processor not answering" in the log), the update over SDIO can't work either: flash the matching C6 slave image through the board's separate C6 UART header. The ESP-Hosted repository has the images and the steps.
* **HDMI on the Waveshare kit**: tested with the MIPI-HDMI module on a v1.3 kit (2026-12-19). The LT8912B needs **100 kHz I2C** there: at 400 kHz its first write failed on almost every boot. The Waveshare profile sets this. If the bridge still fails, the display restarts after 10 s instead of looping.
* **Wi-Fi on the Olimex ESP32-P4-PC** (`olimex_p4_pc_c6`): an Olimex **ESP32-C6-DevKit-Lipo** on a 10-pin UEXT ribbon (UEXT1 to UEXT1) gives the board Wi-Fi through ESP-Hosted over **SPI** (UEXT carries no SDIO). MISO/MOSI/SCK/CS are UEXT pins 7–10, handshake and data-ready the two I2C pins (5, 6), C6 reset pin 4, 10 MHz.
  * **C6 reset over the ribbon**: UEXT has no reset line, and ESP-Hosted's SPI link only comes up when the C6 restarts after the P4 starts listening. The P4 pulses UEXT pin 4 (its GPIO38, the unused UART0 RX) and the C6 restarts on it. No extra wire.
  * Flash the C6 with the matching slave (same `esp_hosted` version as the P4 firmware, plus that reset handler): `sh coprocessor/prepare_c6_slave.sh` in `firmware/` after a P4 build, then `idf.py set-target esp32c6 build flash` in `build/c6-hosted/slave` through the C6's own USB port.
  * UEXT pin 1 joins the two boards' 3.3 V. Power the pair from the P4; the C6's own USB is for flashing and logs.
  * **3D-printable case** for the two boards and a 12 V converter, with a VESA mount: [enclosures/olimex-p4-c6](enclosures/olimex-p4-c6/README.md).
* **Spare pin**: the BSP sets up GPIO23 as a backlight PWM output. On the Waveshare board that is a spare header pin, so leave it unconnected.

* **Orientation**: the display is set to portrait or landscape at runtime. The panel is native 1280×720 landscape. Portrait layouts rotate it by 90°, landscape layouts don't rotate it, and "upside down" adds 180° (so 270° or 180°).
  * The rotation comes from the plugin with each layout. Touch input follows, because LVGL rotates the touch points the same way.
  * There is no rotation setting in the firmware any more. The only exception is `MAST_ROTATION_OFFSET`, for panels whose native orientation is portrait.
  * A layout that isn't exactly the panel size is centred.
* **Rendering**: the display builds LVGL screens from the layout JSON. Pages slide in when you swipe, when a goto button is pressed, or when Signal K changes the page.
  * Before the plugin answers, the display shows a built-in Sail page.
  * Only the visible page is refreshed, 10 times a second.
* **Touch**: plug the screen's USB-A touch cable into a USB port of the board.
  * The firmware reads the controller's HID report descriptor to find the Tip Switch and the absolute X/Y. These feed an LVGL pointer, and LVGL rotates them to portrait.
  * Many touchscreens describe both a multi-touch digitizer and a mouse. Some start in mouse mode, where a finger held still is "released" after about 0.6 s. Like Windows, the firmware reads the controller's feature reports (contact count and certification) when it connects, which switches them to multi-touch. Tested with an ILITEK `222a:0001` (the 10.1" panel).
  * If a finger on the screen flickers between pressed and released, set "Touch: a release counts after" in menuconfig (try 250 ms).
  * **Swiping** across a button doesn't click it, and dragging a slider doesn't change the page.
  * The swipe distance, long-press time and X/Y swap or invert are set in menuconfig.
* **USB keyboard and mouse** (optional, also through a wireless receiver): a mouse shows a round cursor that clicks, drags and swipes like a finger, and hides after 10 s without moving. A keyboard alone runs the whole display, with no touch:
  * **On the pages**: **F2** opens Settings; the **arrow keys** and Page Up/Down change the page; **Enter** or **Space** puts a frame on the page's first active widget (a button, a slider, any widget with an event or `goto`). Then the arrows (or Tab / Shift+Tab) move the frame to the nearest widget that way, Enter or Space presses the framed widget as a tap would (press, release, click, `goto`), and **Esc** leaves. On a framed **slider**, Enter starts sliding (the frame turns green): the arrows move it in 5 % steps, Enter or Space keeps the value and sends it (press, release, change), Esc puts it back. Page Up/Down still change the page, and the frame moves to the new page.
  * **In Settings**: the arrows move a frame between the buttons and text fields (Left/Right move the cursor inside a text field), **Enter** or **Space** presses the framed button, **Esc** goes back (and closes Settings from its main view), **F2** closes. In a text field, Enter is OK (after the network name: on to the password), Space types a space, and typing while a button is framed goes back to the field.
  * Mice are read with their report descriptor (many ignore the boot protocol); keyboards use the boot protocol, US layout. Tested with a Rapoo `24ae:1006` keyboard + mouse receiver, including keyboard-only use of the pages and Settings (Olimex + C6).
* **Olimex ESP32-P4-PC USB**: its FE1.1s hub runs at high speed and ESP-IDF 5.5 has no transaction translator, so full- and low-speed devices behind it (touch controllers, keyboards, mice) are refused. The firmware runs the USB host at full speed on this board ("Touch: USB host at full speed", on by default for the Olimex boards). `CONFIG_USB_HOST_EXT_PORT_RESET_RECOVERY_DELAY_MS=100` (the default 30 ms was too short for the receiver above).
  * A touch controller without X/Y still works in a simpler mode: tap = next page, long press = previous page.
* **Display id**: set it in menuconfig (`MAST_DISPLAY_ID`, default `mast`), or later on the display (Settings → Display id) or from the editor (Rename). Give each display on the boat its own id.
* **Settings screen**: **tap the page title** to open it: the page name and number at the top (or bottom) of the screen, or the red warning that replaces it ("NO SIGNAL K", "ACCESS DENIED"). A layout with `indicator=off` shows no title: then hold an empty spot of the page (not a button) for 3 s instead. A swipe that starts on the title still changes the page. It shows the Wi-Fi, Ethernet and Signal K status, and which Signal K server is in use and how it was found. **Address** chooses DHCP or a static address (IP, network mask, gateway, DNS) for Ethernet and for Wi-Fi. It scans for Wi-Fi networks and joins one with the on-screen keyboard (open networks join at once; "Other network" for a hidden one). The network is kept in NVS and used instead of the menuconfig one; **Forget** goes back to menuconfig's. **Server** sets the Signal K server by hand (see *Finding the server*); **Display id** sets the display id (see *Renaming a display*). Under the title, the firmware version and the board. **Landscape / Portrait** turns the Settings screen only, for a display whose pages are the other way round; the pages keep their own orientation, and the next opening starts in it again. The screen closes after 2 minutes without a touch or a key. Every view, with pictures: [docs/settings.md](docs/settings.md).
* **Signal K**: one WebSocket handles everything. The display announces itself (`displays.announce`), values come in as deltas, and events and page changes go out as PUTs.
  * **Security on**: the display asks for access itself (a Signal K device access request) and shows "APPROVE THIS DISPLAY IN SIGNAL K ADMIN". In the admin, go to **Security → Access Requests** and approve "Mast display …" with **Read/Write**. The display keeps the token in NVS. If the token is later removed or expires, it asks again. If access is denied or read-only, Settings offers **Request Signal K access again**.
  * A token set in menuconfig (`MAST_SK_TOKEN`) is used instead, and then the display never asks.
  * Security off: nothing to do (the server answers that access requests are not needed).
* **Fonts**: large numbers use DejaVu Sans Condensed Bold, digits and `.-+ PS°:'NEW` only, at 220, 160, 120 and 80 px. Each value takes the largest size that fits its box. Text uses Montserrat at 20, 28, 40 and 48 px.
* **HDMI**: 1280×720 by default, the mode Olimex validated. The panel is 16:10. For exact proportions, try the experimental `1280x800` mode.
* **Network**: Ethernet (IP101 PHY) and/or **Wi-Fi** (Waveshare and Olimex + C6 profiles). Each uses DHCP, or a static address set on the display (Settings → **Address**). With both enabled, Ethernet carries the traffic while the cable is plugged in, and Wi-Fi takes over when it isn't: when the link in use goes down, the display reconnects to Signal K at once over the other one, and moves back to Ethernet as soon as the cable is plugged in again (about 1.5 s); a silent dead link is detected within about 20 seconds (WebSocket ping). Wi-Fi reconnects by itself, also after the ESP32-C6 restarts on its own (about 3 s back to Signal K), and power saving is off so touches are answered quickly.
* **Finding the server**: by default the display finds the server on the network by **mDNS** (`_signalk-ws._tcp`, or `_signalk-wss._tcp` with SSL on), which works whether the server is on Ethernet or Wi-Fi. If the connection is lost for a minute, it searches again.
  * **Set it by hand** when mDNS doesn't find it, or finds the wrong one (several servers on the network): Settings → **Server**, type the address and **Save**. The display reconnects at once and keeps the server in NVS, so it survives a restart. **Automatic** goes back to mDNS.
  * Accepted forms: `192.168.1.20` (port 3000), `192.168.1.20:3000`, `signalk.local:3000`, or a URL such as `ws://192.168.1.20:3000/signalk/v1/stream` (only the host and port are used; a URL without a port means port 80). With SSL on in the server: `wss://192.168.1.20:3443`. IPv6 addresses are not accepted.
  * **SSL on in the server**: the display remembers the server's certificate the first time it connects. If the certificate changes, it stops and says **SERVER CERTIFICATE CHANGED**; if you changed it, tap the message and then **Trust new certificate**. Details, and what to do when you turn SSL off: [docs/tls.md](docs/tls.md).
  * Order of priority: the server set on the screen, then `MAST_SK_HOST`/`MAST_SK_PORT`/`MAST_SK_TLS` from menuconfig (a build-time default for a fleet), then mDNS.
  * A device token is kept when you change the server. If the new server refuses it, the display drops it and asks the new server for access.
  * Signal K in **Docker Desktop** (macOS, Windows) cannot announce itself: multicast does not leave the container. Set the server by hand, or announce it from the host computer, e.g. on macOS `dns-sd -R "Signal K" _signalk-ws._tcp local 3000`.
* **Status in the editor**: each display reports its board and active network (with the Wi-Fi signal in dBm). The editor's Displays tab shows them, and so does the remote.
* **Extra button (optional)**: a GPIO to GND gives next/previous page. Don't use BOOT (GPIO35): it is shared with Ethernet.

## Testing and previewing on a PC

```sh
cd host-test
gcc -I../firmware/main test_touch.c ../firmware/main/hid_touch_desc.c && ./a.out     # touch parser
gcc -I../firmware/main test_url.c ../firmware/main/sk_url.c && ./a.out              # Signal K server address
gcc -I../firmware/main test_pin.c ../firmware/main/sk_pin.c && ./a.out              # server certificate, trust on first use
gcc -I../firmware/main test_net_ip.c ../firmware/main/net_ip.c && ./a.out           # DHCP or a static address
gcc -I../firmware/main test_hid_boot.c ../firmware/main/hid_boot.c && ./a.out       # USB keyboard + mouse
gcc -I../firmware/main test_keynav.c ../firmware/main/keynav.c && ./a.out           # arrow-key navigation
cd sim
./run.sh test                    # real UI code + LVGL on a simulated 1280x720 panel: swipes, taps, slider,
                                 # keyboard only (pages, focus frame, slider, Settings), Settings turned,
                                 # commands, portrait/landscape, upside down (touch mapped like the real port),
                                 # a new layout arriving mid page change; LVGL stops on any NULL object
./run.sh preview my_layout.mdl   # renders every page of YOUR layout, day and night, to PNG
./figures.sh                     # regenerates the figures in docs/ from the example layouts
```

The whole firmware also runs on an emulated ESP32-P4 (needs ESP-IDF): `host-test/qemu/run.sh build`, then `run.sh test`; see [docs/reproducibility.md](docs/reproducibility.md#38-the-firmware-in-qemu).

`run.sh` downloads LVGL 9.6.0 and cJSON 1.7.19 the first time. It needs gcc, git, node and, optionally, Python with Pillow for PNG output. The layout model test (`test_layout.c`) uses the same cJSON: see the comment at the top of the file.

## Players: DisplaySK on a computer, a phone or a tablet (`players/`)

A **player** is a DisplaySK display that runs on a computer, a phone or a tablet instead of the ESP32-P4. It compiles the firmware's own
UI, layout, Signal K client and Settings screen unchanged, so it looks and behaves like the board, and the plugin,
the editor and the remote see it as one more display.

| Folder | Runs on | Screen |
|---|---|---|
| [`players/raspberry-pi-lite`](players/raspberry-pi-lite/) | Pi Zero 2 W, Pi 3, Raspberry Pi OS Lite (64- or 32-bit) | full screen on HDMI (DRM/KMS), no window manager; Wi-Fi on the Settings screen, as on the board |
| [`players/raspberry-pi`](players/raspberry-pi/) | Pi 4, Pi 5 | console or desktop; one HDMI output, two mirrored, or two independent (each one its own DisplaySK) |
| [`players/linux`](players/linux/) | Linux PCs | window, full screen, DRM or framebuffer |
| [`players/windows`](players/windows/) | Windows 11 and 10, x86_64 | window or full screen |
| [`players/macos-arm64`](players/macos-arm64/), [`players/macos-intel`](players/macos-intel/) | macOS 12+ | window or full screen, `.app` |
| [`players/android`](players/android/) | Android 9+, phones and tablets | full screen, `.apk` |
| [`players/ios`](players/ios/) | iPhone and iPad, iOS / iPadOS 16+ | full screen; Apple requires you to sign the app yourself |

All but the Raspberry Pi players are one Qt C++ application, [`players/qt`](players/qt/README.md). That is new in v0.6.0:
the v0.5.1 packages are the earlier SDL players, for macOS 11 or later, and have no Android or iOS app.

Every [release](https://github.com/OpenFairWind/DisplaySK/releases) has a ready-built package for each target: unpack it and
run `install.sh` (Linux, Raspberry Pi), the `.exe` (Windows) or the app (macOS). Or build it (Qt 6.8 for the Mac: [players/qt/README.md](players/qt/README.md)):

```sh
cd players/macos-arm64 && ./build.sh
./build/displaysk-player --server 192.168.1.10:3000 --id saloon
```

<p>
<img src="docs/players/player-page1.png" width="200" alt="A player showing the Sail page">
<img src="docs/players/player-settings-wifi.png" width="200" alt="Wi-Fi on the Settings screen of a Raspberry Pi player">
</p>

*A computer (macOS), and the Settings screen of a Raspberry Pi player.*

| iPhone | Android phone | iPad | Android tablet |
|---|---|---|---|
| <img src="docs/players/player-iphone-nav.png" width="150" alt="The Nav page on an iPhone"> | <img src="docs/players/player-android-boat.png" width="146" alt="The Boat page on an Android phone"> | <img src="docs/players/player-ipad-wind.png" width="200" alt="The Wind page on an iPad"> | <img src="docs/players/player-tablet-sail.png" width="182" alt="The Sail page on an Android tablet"> |

<p>
<img src="docs/players/player-iphone-autopilot.png" width="400" alt="The autopilot controls on an iPhone">
<img src="docs/players/player-tablet-power.png" width="295" alt="Batteries and tanks on an Android tablet">
</p>

*Simulators and emulators with test data. All the pages on every device: [docs/players.md](docs/players.md#4-phones-and-tablets).*

See [players/README.md](players/README.md) for the settings, the dual-output set-ups and what has been tested, and
[docs/players.md](docs/players.md) for how the players are built.

## 3. Power and wiring (PoE+)

**Waveshare board**:

* **Power**: 5 V through USB-C or the 5 V header. Feed it from the PoE splitter's 5 V output, or fit Waveshare's PoE module on the reserved header.
* **MIPI-HDMI module**: powered from the 3.3 V on the DSI cable.
* **On Wi-Fi**: only the power cable has to go up the mast.

The rest of this section is about the Olimex board.


* **Budget**: screen about 19 W, plus the board about 1.5 W, plus converter losses. That comes to about **23–24 W**, out of the **25.5 W** that 802.3at delivers. If you want headroom, use **802.3bt**.
* **Below deck**: a 12/24 V DC PoE+ injector or switch.
* **Up the mast**: one outdoor, UV-resistant, shielded Cat6 cable.
* **At the display**: an **isolated** PoE+ splitter with 12 V output, plus a 12→5 V 2 A buck converter to the USB-C port.
  * Don't use Olimex's POEv3 module. It isn't isolated, and it only powers the board.
* While flashing over USB, unplug the 5 V buck converter so the board has a single power source.
* **Mounting height**: to use touch, mount the screen within reach, for example on the mast just above the boom or at the mast base.
* Cable exits should point down. Use drip loops and seal the RJ45 with a waterproof gland (IP67).
