# Data flow and interface contracts

All communication between the displays, the plugin and the web apps uses the Signal K
data model of the own vessel (`vessels.self`), under the `displays` branch. This
document specifies the messages, their order and their invariants. The
machine-readable form is in [`schemas/`](schemas/):

* [`layout-v2.schema.json`](schemas/layout-v2.schema.json) is the layout document a display receives.
* [`signalk-paths.schema.json`](schemas/signalk-paths.schema.json) covers every other value under `displays.*`.
* [`player-config.schema.json`](schemas/player-config.schema.json) is the configuration of a player (not on the wire).
* [`kip-import.schema.json`](schemas/kip-import.schema.json) is the part of a KIP or SKip configuration the editor's import reads (not on the wire to the displays).
* [`plugin-config.schema.json`](schemas/plugin-config.schema.json) is what the plugin stores on the server and the editor saves: layouts (MDL), displays, scenes, splash screen. Example: [`plugin-config.json`](../signalk-plugin/examples/plugin-config.json).

A "display" here is an ESP32-P4 board or a **player** ([players.md](players.md)). Both run
the same `sk_client.c`, so everything below applies to both.

`python3 docs/schemas/validate.py` checks that the compiler's output conforms to
the layout schema, and the CI workflow runs it on every push.

## 1. Paths

| Path | Producer → consumer | Kind | Value |
|---|---|---|---|
| `displays.announce` | display → plugin | PUT | `{id, fw, w, h, touch, board, net, rssi, rename}` on connect and every 60 s (`rename: true`: the firmware follows `displays.<id>.rename`) |
| `displays.<id>.config` | plugin → display | delta | Layout JSON v2 plus `rot` and `splash` `{ms, bg, hash, fmt, size}` |
| `displays.<id>.page` | both ways | delta and PUT | Page index; PUT also accepts a page id, `next` or `prev`. After a change on the display itself, it ignores other values until the server has answered its PUT and repeated that page, 5 s at most |
| `displays.<id>.night` | both ways | delta and PUT | Night palette (global to all displays) |
| `displays.<id>.command` | plugin → display | delta | `{seq, cmds:[{id, prop, value}]}`; PUT accepts Nextion-style text |
| `displays.<id>.event` | display → plugin → anyone | PUT, then delta | `{page, id, event, value?}`, re-published with `display` and `time` |
| `displays.<id>.rename` | anyone → plugin → display | PUT, then delta | PUT a new id; delta `{to, seq}`, then `null` once the display announced itself as `to` |
| `displays.list` | plugin → remote and others | delta | Every display with its pages and current page |
| `displays.scenes` | both ways | delta and PUT | Named display→page sets |
| `displays.scene` | anyone → plugin | PUT | Scene id or name to apply |
| `displays.activeScene` | plugin → anyone | delta | Last scene applied, with skipped entries |

In the announce, `board` names the hardware: `olimex-esp32-p4-pc`, `waveshare-esp32-p4-module-devkit`,
or a player's target (`raspberry-pi-lite`, `raspberry-pi`, `linux`, `windows`, `macos-arm64`,
`macos-intel`, `android`, `ios`, `ipados`). `net` is the interface that carries the traffic now (`ethernet`, `wifi`, `none`).
`rssi` (dBm) is sent when Wi-Fi carries the traffic and its signal is known: on the boards, and on players that manage Wi-Fi through NetworkManager.

Display ids match `^[a-z0-9_]{1,15}$`. The ids `announce`, `list`, `scene`,
`scenes`, `activescene` and `all` are reserved because they would collide with
the paths above. The id comes from menuconfig, unless one was saved on the
display (NVS `disp_id`): typed on the Settings screen or received in
`displays.<id>.rename`. A rename is accepted only for an online display whose
announce has `rename: true`; the plugin then moves the display's settings and
scene pages to the new id, and the display reconnects (new subscriptions, new
announce) and keeps its Signal K token.

```mermaid
flowchart LR
  subgraph D["Display ID"]
    D1[sk_client.c]
  end
  subgraph S["Signal K server"]
    P[plugin]
    M[(data model)]
  end
  subgraph W["Web apps and third parties"]
    ED[Editor]
    RM[Remote]
    NR[Node-RED / KIP]
  end
  D1 -- "PUT announce, event, page" --> P
  P -- "config, page, night, command" --> M --> D1
  M -- "instrument values<br/>(subscribed paths)" --> D1
  P -- "list, scenes, activeScene, event" --> M
  M --> RM
  M --> NR
  RM -- "PUT page, scene, scenes, night" --> P
  NR -- "PUT page, command, scene" --> P
  ED -- "REST /api/* (admin)" --> P
  P -- "PUT action paths<br/>(switches, autopilot)" --> M
```

*Figure 1. Who writes and who reads each group of paths.*

## 2. Display life cycle

```mermaid
sequenceDiagram
  autonumber
  participant D as Display (sk_client.c)
  participant S as Signal K server
  participant P as Plugin (index.js)
  D->>S: mDNS query _signalk-wss._tcp and _signalk-ws._tcp (unless a server is set on the screen or in menuconfig)
  D->>S: WebSocket /signalk/v1/stream?subscribe=none [Bearer token]
  D->>S: unsubscribe all, then subscribe displays.ID.* and every layout path (controls and states: instant. Measured values: fixed, period 200 ms)
  D->>S: PUT displays.announce {id, fw, w, h, touch, board, net, rssi}
  S->>P: announce handler
  P->>P: seen(id), register PUT handlers for displays.ID.*
  P-->>S: delta displays.ID.config (layout + rot)
  P-->>S: delta displays.ID.page, displays.ID.night
  S-->>D: config, page, night
  D->>D: hash differs → parse into s_tmp → swap under mutex → gen+1
  D->>S: re-subscribe to the new layout's paths
  opt splash hash differs from the one in flash (splash task)
    D->>P: HTTP GET /plugins/displaysk-editor/splash/HASH [Bearer token]
    P-->>D: the image (PNG, BMP or GIF)
    D->>D: check size, FNV-1a hash and format → write the splash partition (shown from the next start)
  end
  loop every delta
    S-->>D: navigation.*, environment.* … → layout_set_path()
  end
  Note over D: the first value for a layout path closes the splash screen
  loop every 60 s
    D->>S: PUT displays.announce (keeps the display online, ONLINE_MS = 150 s)
  end
```

*Figure 2. Connection, announce and layout delivery.*

Two answers at the handshake stop a connection until something changes. When the server
refuses the stored token (HTTP 401: the device was deleted in the admin, or its token
expired), the display drops the token and sends a new access request. When a TLS server
shows another certificate than the one remembered, the display never sends it the token and
keeps trying until the right one is back or the new one is trusted in Settings
([tls.md](tls.md)).

Two invariants make this robust to repetition. First, the plugin republishes
`config` every 30 s and on every announce, and the display ignores a layout whose
FNV-1a hash equals the current one, so republishing costs no rebuild. Second, the
subscription policy is `instant`, so the server never replays stale cached
instrument values; a value that stops arriving becomes `--` after `stale` seconds.

The splash screen uses the same hash idea. `splash.hash` is the FNV-1a hash of the
image bytes (`mdl.js splashHash()` and `splash_img.c splash_hash()` must agree;
`""` = the built-in logo). The display downloads only when it differs from the hash
in its flash header, so republishing `config` costs nothing either.

## 3. Touch events and actions

A widget with `put=` or `emit=` in MDL gets an *action* in the compiled output. The
display only reports what happened; the plugin decides what it means. As a result,
the firmware never needs write access to switch or autopilot paths.

```mermaid
sequenceDiagram
  autonumber
  actor U as Crew
  participant UI as ui.c (LVGL task)
  participant TX as sk_tx task
  participant P as Plugin
  participant SK as Signal K
  participant DEV as Switch / relay provider
  U->>UI: tap "NAV" button
  UI->>UI: copy widget under mutex (no swipe in progress)
  UI->>TX: queue {page: boat, id: navl, event: click}
  TX->>P: PUT displays.mast.event
  P-->>SK: delta displays.mast.event {display, page, id, event, time}
  P->>P: actions.navl = {put: …navLights.state, toggle}
  P->>SK: PUT electrical.switches.navLights.state = !current
  SK->>DEV: PUT handler of the provider
  DEV-->>SK: delta …navLights.state = true
  SK-->>UI: (via sk_client) state path → button lit
```

*Figure 3. A toggle button. The button lights from the **state** path reported by
the device, not from the tap, so the display always shows the true state.*

Action semantics (`index.js handleEvent()`):

| MDL | Value sent on the trigger event |
|---|---|
| `toggle` | `!current value of state` |
| `value=X` | the literal `X` (`true`, `false`, number or text) |
| `value.press=true value.release=false` | one value per event (momentary, e.g. a horn) |
| slider (`change`) | the slider position converted to SI units |
| select (`change`) | the chosen option's value. The display sends the option's index; the plugin replaces it with the value from the layout, and refuses an index the widget doesn't have |
| switch (`change`) | the display sends 0 or 1; the plugin turns it into `false` / `true`, or the value of the two `options=` |
| dimmer (`change`, `switch`) | the level, 0 to 1, to `<switch>.dimmingLevel`; `false` or `true` to `<switch>.state` |
| stepper (`change`) | the number, kept between `min` and `max` by the plugin too, in SI units |
| otherwise | `true` |

`put=` sends a Signal K PUT, which needs a provider with a PUT handler for that path.
`emit=` publishes a delta from the plugin, for consumers such as Node-RED.

### Switches, dimmers and steppers

These send to their own path, so they need no `put=`. The plugin checks the value
(`index.js controlValue()`) and answers 400 to anything else. The display shows what the server
reports; only a level or a number asked for shows at once, and goes back when nothing confirms it:

```mermaid
sequenceDiagram
  autonumber
  actor U as Crew
  participant W as widgets.c
  participant P as Plugin
  participant D as Device (PUT handler)
  U->>W: tap + twice on SHORE LIMIT (10 A)
  W->>W: show 12 for 2 s
  W->>P: event {id: limit, event: change, value: 11}, then 12
  P->>P: between min and max?
  P->>D: PUT electrical.ac.shore.currentLimit = 11, 12
  alt the device takes it
    D-->>W: delta currentLimit = 12
  else no answer
    W->>W: after 2 s, back to 10
  end
```

*Figure 4. A stepper. Quick taps add up from the value asked for.*

### Autopilot

The buttons of an `autopilot` widget send `standby`, `mode` (the index of the mode), `adjust`
(−10, −1, 1, 10) or `tack` (−1 port, 1 starboard). The rules are checked twice:

| Rule | Display (`widgets.c wgt_pilot_press()`) | Plugin (`index.js handlePilot()`) |
|---|---|---|
| `standby` | sent at the first tap, always | always carried out; if the autopilot API fails, the PUT path is tried too |
| `mode`, `tack` | second tap on the same button within 4 s | the mode must be in the layout, the tack enabled there |
| `adjust`, `tack` | only while the pilot is engaged | only while the server says it is engaged; no other step than ±1 and ±10 |

`pilotCommand()` calls the provider of the server's default autopilot (the v2 autopilot API:
`disengage`, `setState` or `setMode`, `adjustTarget`, `tack`). signalk-server has no function
for a plugin to do that, so it reads the API's own list of providers (`app.autopilotApi`):
check it when a new server version comes out. Without a provider it PUTs
`steering.autopilot.state`, `.actions.adjustHeading` (degrees) and `.actions.tack`. A command
that fails, or gets no answer in 10 s, puts its reason on the widget for 6 s, with the
command `<id>.text=`.

While the display is not connected, a button's event is dropped, not kept for later.

## 4. Commands

Commands change a display at runtime without editing the layout, in the style of
Nextion instructions:

```text
bsp.text="REEFED"; dpt.visible=0; soc.value=0.42; page wind; night on
```

```mermaid
sequenceDiagram
  participant C as Client (Node-RED, editor)
  participant P as Plugin
  participant D as Display
  C->>P: PUT displays.mast.command bsp.text=REEFED + page wind
  P->>P: parseCommands(): check widget ids and properties against the layout
  P-->>D: delta displays.mast.page = 1
  P-->>D: delta displays.mast.command {seq: 1734600000000, cmds: [{id: bsp, prop: text, value: REEFED}]}
  D->>D: seq > last seq → layout_command() → widget rev+1 → redraw
```

*Figure 5. Commands are checked against the display's layout on the server; the
display applies them once (`seq` removes duplicates when a cached delta is replayed).*

| Property | Value | Effect on the display |
|---|---|---|
| `text` | string (≤ 31 bytes) | Replaces button or text content |
| `color`, `bg` | slot name or `#rrggbb` | Recolours the widget |
| `visible` | `0`/`1`, `true`/`false`, `on`/`off` | Hides or shows it |
| `value` | number in SI units | Local value for a widget without a path |
| `reset` | `1` | Clears `minmax` and the graph, sets a timer back to its start |

## 5. Scenes

A scene is a named mapping from display ids to page ids, for example
`anchoring → {mast: boat, cockpit: wind}`. Applying it is a single PUT:

```mermaid
sequenceDiagram
  participant R as DisplaySK Remote (phone)
  participant P as Plugin
  participant M as mast
  participant K as cockpit
  R->>P: PUT displays.scene "anchoring"
  P->>P: for each (display, pageId): known? page exists?
  P-->>M: delta displays.mast.page = 3 (boat)
  P-->>K: delta displays.cockpit.page = 1 (wind)
  P-->>R: delta displays.activeScene {id, name, time, applied: 2, skipped: []}
  P-->>R: delta displays.list (pageId per display)
  R->>R: scene highlighted while every display still shows its page
```

*Figure 6. Applying a scene. Unknown displays and missing page ids are reported in
`skipped` instead of failing the whole scene.*

## 6. Units and formatting

Signal K carries SI units (m/s, radians, kelvin, ratios). Conversion and formatting
happen at the edge, in two implementations that must agree exactly:
`mdl.js format()` (editor preview) and `layout.c unit_format()` (display).

| Unit | Conversion from SI | Format rule |
|---|---|---|
| `kn`, `km/h`, `m/s` | × 1.943 844 492 4, × 3.6, × 1 | `dec` decimals |
| `angle` | rad → deg, wrapped to [−180°, 180°] | absolute value with `°P` (port, red) or `°S` (starboard, green); `180°` and `0°` carry no side |
| `bearing` | rad → deg, wrapped to [0°, 360°) | `359.7°` at `dec=0` shows `0°`, never `360°` |
| `deg` | rad → deg | `°` suffix |
| `C` | K − 273.15 | — |
| `%` | ratio × 100 | — |
| `m`, `ft`, `nm` | × 1, × 3.280 839 895, ÷ 1852 | — |
| `l` | m³ × 1000 | — |
| `V`, `A`, `W`, `Hz` | × 1 | — |
| any | non-finite (NaN, ±∞) | `--` |

Values that round to zero print as `0`, never `-0.0`. Both test suites cover these
rules (`test.js`, `test_layout.c`), including hostile inputs such as `1e20` rad.

### Values that are objects

Signal K sends a position, the attitude and a notification as one object. The layout names
their members (`navigation.position.latitude`, `navigation.attitude.roll`,
`notifications.navigation.anchor.state`). The display subscribes to the member **and** to the
object, and splits the object when it arrives; the editor does the same
(`mdl.js objectOf()`, `layout.c layout_object_path()`).

A `null` for an object clears its members, and a `null` on `steering.autopilot.*` clears that
path (there is no target in standby). On any other path the display ignores it and keeps the
last value until it is stale: with several sources, one may send `null` while another sends
the value.

## 7. Limits

| Quantity | Limit | Where enforced |
|---|---|---|
| Pages per layout | 16 | `mdl.js LIMITS`, `layout.h L_MAX_PAGES` |
| Widgets per layout / per page | 160 / 32 | both |
| Distinct Signal K paths | 128 | both |
| Graphs / `select`, `autopilot` and `switch` widgets with options | 16 / 16 | both |
| Tabs in a bar, values on a card | 8, 4 | both |
| Boat drawings, shapes, points, points per shape | 4, 160, 2000, 64 | both |
| Zones per widget, options per select, modes per autopilot | 4, 6, 4 | both (the modes: `mdl.js`) |
| Ids, labels, text, path | 15, 15, 31, 95 | `mdl.js` counts characters, `layout.c` stores bytes: keep non-ASCII text short |
| Page title | 23 | both |
| WebSocket message | 96 KB | `sk_client.c RX_MAX` |
