# MDL: Mast Display Language

MDL describes the display's **pages and widgets**. Like a Nextion HMI file, it says
what each page shows and which widgets react to touch. Unlike Nextion, widgets
bind straight to Signal K paths, and touch events go back to Signal K.

The **displaysk-editor** plugin turns the MDL text into compact JSON, checking
it as it goes and reporting errors with their line numbers. The displays only ever
receive that JSON. The plugin keeps a library of layouts, and each display shows one of them.

You can edit a layout in two ways:

* **Visually**, in the **DisplaySK Editor** web app (Signal K → Webapps). It reads and writes MDL for you.
* **As text**, in the editor's **MDL source** tab. The text can also be edited in Admin → Plugin Config.

To start from your boat's data, use **⚡ From Signal K** in the editor: it writes the pages and
widgets (plain MDL, `layout grid` or `stack`) for the Signal K paths your server has. In code,
`MDL.generate(paths, { orientation, style, perPage, groups, into })` in `public/mdl.js` does the same;
`MDL.defaultGroups(MDL.suggest(paths), { perPage })` names the groups that fit in the 16 pages.

To start from the dashboards you already have in KIP or SKip, use **⇪ KIP / SKip**: each
dashboard becomes a page (plain MDL, `layout free` with KIP's places, or `grid` / `stack`),
each widget a DisplaySK widget on the same path. In code,
`MDL.importKip(config, { orientation, placement, dashboards, into })` does the same; see
[docs/examples.md](docs/examples.md#importing-dashboards-from-kip-or-skip) for what each KIP widget becomes.

Displays update as soon as you save, without reflashing.

In the paths below, `<id>` is the display's id (for example `mast`), set in its firmware.

## Syntax

```
# comment
keyword  [id]  ["positional text"]  key=value  key="quoted value"  flag
```

* Each statement goes on its own line, and indentation is ignored.
* `#` starts a comment only at the start of a word. `color=#ff8800` is a color, not a comment.
* Widget lines belong to the most recent `page` line.
* Widget ids must be unique across **all** pages (letters, digits, `_`, up to 15 characters).

## Global statements

| Statement | Keys | Default |
|---|---|---|
| `display` | `orientation`: `portrait` (720×1280) or `landscape` (1280×720). `w`, `h`: other sizes (optional). `swipe`: `horizontal`, `vertical` or `off`. `indicator`: page title `top`, `bottom` or `off` (a tap on the title opens the display's Settings; with `off`, hold an empty area for 3 s instead). `tapnext`: tapping an empty area goes to the next page (`on`/`off`). `stale`: seconds after which an old value shows `--`. | `orientation=portrait swipe=horizontal indicator=top tapnext=off stale=5` |
| `theme day` / `theme night` | Palette colors: `bg fg dim accent panel port stbd line` | Day: white on black. Night: red on black. |

Night mode switches the palette. Widgets that use slot names (`fg`, `accent`…) follow
it automatically, and literal `#rrggbb` colors are turned into a dark red so they
don't ruin night vision. Night mode is set by the plugin (`auto` follows
`environment.mode`), by `night on`, or by a PUT to `displays.<id>.night`. The night palette applies to all displays.

### Portrait or landscape

A layout is either portrait or landscape, and the display rotates its panel to match. The same firmware handles both, and the display rotates its touch input too.

* The setting for a screen mounted **upside down** is per display: tick it in the editor's Displays tab, and it turns the panel another 180°.
* In the editor, switching a layout's orientation re-flows its stack and grid pages. Free-layout pages are scaled to the new size, so check them afterwards.
* A grid suits landscape best. Stacked rows become very wide in landscape.
* See `examples/landscape.mdl`.

## Pages and layouts

```
page <id> ["Title"]
  layout stack                 # default: full-width rows, top to bottom
  layout grid COLSxROWS        # cells in reading order; span=, rowspan=
  layout free                  # every widget gives x= y= w= h=
```

`layout` also accepts `gap=` and `pad=` in pixels. The defaults are 0 for `stack` and 12 for `grid`.

* **stack**: rows share the height. Use `weight=2` to make a row twice as tall. Rows are separated by a line when `gap=0`.
* **grid**: widgets get a `panel` background and rounded corners. Space is kept clear for the page indicator.
* **free**: absolute positions on the canvas (720×1280 in portrait, 1280×720 in landscape).

## Widgets

| Widget | Shows | Specific keys | Default events |
|---|---|---|---|
| `value` | Label, unit and a large number from `path` | | none |
| `text` | Static text, or the value of `path` (string, number or bool) | `font=20\|28\|40\|48`, `align=left\|center\|right` | none |
| `button` | Text. Filled with `accent` while `state` is true. | `state=` (path) | `click` |
| `bar` | Label, value and a bar from `min` to `max` | `min=` `max=` | none |
| `slider` | Like a bar, but draggable. Sends the new value. | `min=` `max=` | `change` |
| `dial` | Round scale with a needle | `min` `max` `sweep` (degrees) `rotation` (0° = 3 o'clock) `ticks` `major` `labels=on\|off` | none |
| `led` | Colored lamp and a label. Lit when `path` is true or non-zero. | `oncolor=` `offcolor=` | none |
| `position` | Latitude and longitude, in degrees and minutes | | none |
| `clock` | Time or date from `path` (ISO 8601, UTC) | `format=time\|hm\|date\|datetime` `tz=` (hours added to UTC) | none |
| `compass` | Compass rose that turns with the heading, and its value | `cog=` (course marker) `waypoint=` (bearing marker) | none |
| `wind` | Apparent and true wind around the bow, with speeds, angles and heading | `aws=` `twa=` `tws=` `heading=` `tack=` (close-hauled angle, 0 = no bands; default 40) | none |
| `heel` | Clinometer, port red and starboard green, and a fine ±5° scale | `max=` (5–90°, default 40) `zones=` | none |
| `horizon` | Artificial horizon: roll and pitch | `pitch=` (when it isn't in the same object) | none |
| `graph` | A value over the last minutes, and its latest number | `minutes=` (1–1440, default 10) `min=` `max=` (automatic without them) `zones=` | none |
| `select` | A row of buttons, one per choice. The one that matches `path` is lit. | `options="Off:off,On:on,Eco:eco"` (2 to 6, label:value) | `change` |
| `timer` | Start countdown with START/PAUSE, SYNC (to the nearest minute) and RESET. After zero it counts up. | `minutes=` (1–60, default 5) | none (it runs on the display) |
| `battery` | State of charge, volts, amps, temperature and time left of one battery | `soc=` (another state of charge path) `zones=` (on the %) | none |
| `alert` | A notification: OK, or its state and message | | none |
| `autopilot` | The autopilot's state, target and heading, with buttons to correct it, let it go, change its mode and tack. See [Autopilot](#autopilot). | `options="Auto:auto,Wind:wind"` (its modes, 2 to 4) `tacks=on` `heading=` (default `navigation.headingMagnetic`) | its own |
| `tabs` | A bar with the names of the pages. A tap opens one; the page on screen is underlined. | `pages=overview,lights` (default: all, up to 8) | none (it changes the page) |
| `switch` | ON or OFF, for a light or a pump. A tap asks for the other one. | `options="White:white,Red:red"` (exactly two, off first) `swatch=on` (two color dots) `oncolor=` `offcolor=` | `change` |
| `dimmer` | A light: its level, by dragging, and its switch | `vertical=on` | `change`, `switch` |
| `stepper` | A number between − and + | `step=` (default 1) `min=` `max=` (0 to 100) | `change` |
| `card` | A box with up to 4 values, one under the other | `rows="path:unit:decimals,…"` | none |
| `flow` | Arrows that run while `path` is not zero, and turn round when it is negative | `dir=right\|left\|up\|down` (for a positive value) `idle=` (still below this, Signal K units, default 0.1) | none |
| `tank` | Level, percentage and litres of a tank | `capacity=` (litres; default: the tank's own capacity path) `since=on` `zones=` (on the %) | none |
| `boat` | A drawing of the boat, whose lamps and cabins light up. See [Boat drawings](#boat-drawings). | `plan=` (its id) | none |

These keys work on all widgets:

* **Content**: `label=`, `text=` (or a quoted positional string), `path=`, `unit=`, `dec=` (0–3 decimals)
* **Style**: `color=`, `bg=`, `radius=`
* **Free layout**: `x= y= w= h=`
* **Grid layout**: `span=`, `rowspan=`
* **Stack layout**: `weight=`

![The drawn widgets on six pages](docs/display-instruments.png)

*`signalk-plugin/examples/instruments.mdl` on the display, demo values ([night](docs/display-instruments-night.png)).*

More keys for the first widgets:

| Key | On | Effect |
|---|---|---|
| `zones="..3:alarm,3..5:warn"` | `value` `bar` `dial` `heel` `graph` `battery` | Up to 4 ranges `FROM..TO:state`, in display units; leave out `FROM` or `TO` for an open end. States: `nominal` (green), `warn` (amber), `alarm` (red). `value` and `bar` turn amber in `warn`, and in `alarm` the whole box turns red. Bars, dials, heel gauges and graphs also draw the ranges. |
| `minmax=on` | `value` | The lowest and highest value since the display started |
| `minutes=5` | `value` | A small graph behind the number |
| `vertical=on` | `bar` `slider` `dimmer` | Grows upwards |
| `since=on` | `battery` `tank` | What was used or added since the display started. The command `<id>.reset=1` starts again |

About the new widgets:

* **Paths**: `position`, `clock`, `compass`, `wind`, `heel` and `horizon` use the usual Signal K path when `path=` is left out (for example `navigation.position`). `battery` takes the battery itself, `path=electrical.batteries.house`, and `alert` a notification, `path=notifications.navigation.anchor`.
* **`battery`** without zones turns amber at 40 % and red at 20 %.
* **`select`** sends the chosen value with `put=` or `emit=`. It shows the state the server reports, not the last tap.
* **Graphs, extremes and timers** are kept on the display's memory: they survive page changes and layout edits that keep the widget, but not a restart. Every graph has 120 points, whatever its length.
* **Alerts only show** the notification. They make no sound and cannot silence it.
* `position` to `autopilot` need **firmware 0.5.0** (or player 0.5.0), `tabs` to `boat` **0.6.0**. Older displays skip widgets they don't know; the editor's Displays tab says so.

### Autopilot

```
autopilot ap label=AUTOPILOT options="Auto:auto,Wind:wind,Route:route" tacks=on
```

![The autopilot page](docs/pages/instruments/page6_pilot.png)

| Button | Does | Taps |
|---|---|---|
| **STANDBY** | Lets go of the helm. It is sent whatever the display knows about the autopilot. | 1 |
| **-10 -1 +1 +10** | Changes the target by that many degrees. Only while the autopilot is engaged. | 1 |
| The modes (`options=`) | Engages the autopilot in that mode, or changes the mode | **2** |
| **TACK PORT**, **TACK STBD** (`tacks=on`) | Tacks. Only while the autopilot is engaged. | **2** |

* **Two taps**: the first one turns the button amber (**CONFIRM**), and the second one, within 4 seconds, sends the command. Rain and spray can press a touch screen, so nothing that turns the boat a lot goes out at the first touch. The corrections do go out at the first touch.
* **What it shows** comes from the autopilot, never from the tap: the state (green while it steers), the target heading or wind angle, and the heading. A state or a target older than `stale` seconds is drawn dim. When a command fails, the reason shows for 6 seconds.
* **Modes** are `Label:value`, where the value is a state (or a mode) of your autopilot, for example `auto`, `wind` or `route`.
* **Which autopilot**: the default one of the Signal K server, on `steering.autopilot`. The plugin sends the commands through the server's autopilot API (signalk-server 2, for plugins that provide an autopilot), or with PUTs to the paths of [`@signalk/signalk-autopilot`](https://github.com/SignalK/signalk-autopilot) (`steering.autopilot.state`, `.actions.adjustHeading`, `.actions.tack`) when no autopilot uses the API.
* It takes no `path=`, `events=`, action or `goto=`. Give it at least 400×300 pixels.

> **Safety**: this is a convenience, not the autopilot's own control head. It depends on the network, the Signal K server and the plugin. Keep the real control within reach, and try every button in open water first.

### Switches, dimmers and steppers

![The demo's Lights page](docs/pages/x362/page2_lights.png)

```
switch  nav   label=Navigation path=electrical.switches.navigation.state
switch  tint  label=Color path=electrical.switches.saloon.color options="White:white,Red:red" swatch=on
dimmer  sal   label=Saloon path=electrical.switches.saloon vertical=on
stepper limit label="SHORE LIMIT" path=electrical.ac.shore.currentLimit unit=A step=1 min=4 max=16
```

* **They send to their own path**: a PUT to `path`, unless you give another one with `put=` or `emit=`. The device that owns the path must accept it.
* **They show what Signal K reports**, never the tap. A `stepper` and a `dimmer` show the value you asked for, for 2 seconds; if the device doesn't take it, they go back.
* A `switch` reads `true`, any number but 0, `on` or any other word as ON, and `false`, 0, `off` or `standby` as OFF. With `options=` it compares with the two values instead. It never turns stale: many switches only report when they change.
* A `dimmer` takes the switch itself, `path=electrical.switches.saloon`, and uses its `dimmingLevel` and `state`.
* On a `stepper`, quick taps add up. The plugin keeps the value between `min` and `max`, too.
* They take no `toggle`, `value=` or `trigger=`; use a `button` for those.

### Boat drawings

![The demo's Overview page](docs/pages/x362/page1_overview.png)

A `plan` is a drawing: a side view, a top view, or anything else. It comes before the pages, and `boat` widgets show it, scaled to fit. The editor draws them for you, or traces them from a picture ([Boat drawings](README.md#boat-drawings)); this is the text it writes:

```
plan top "Our boat" view=top w=1190 h=460
  shape poly points="60,90 700,40~ 1130,230 700,420~ 60,370" fill=bg stroke=fg width=6
  shape rect at=430,120 size=250,220 fill=panel stroke=dim state=electrical.switches.saloon.state oncolor=#ffe9a8
  shape circle at=1110,200 r=12 fill=line state=electrical.switches.navigation.state oncolor=port
  shape text "SALOON" at=555,230

page lights "Lights"
  layout free
  boat b plan=top x=10 y=76 w=800 h=310
```

| Shape | Its place | Style |
|---|---|---|
| `poly` | `points="x,y x,y …"`, closed. `~` after a point makes the outline curve through it | `fill` `stroke` `width` |
| `line` | `points=`, open | `stroke` `width` |
| `rect` | `at=x,y` (top left) `size=w,h` | `fill` `stroke` `width` |
| `circle` | `at=x,y` (center) `r=` one radius, or two: `r=20,10` | `fill` `stroke` `width` |
| `text` | `at=x,y`, up to 15 characters | `color` `font` `align` |

* **Lights**: with `state=` (a path) and `oncolor=`, a shape takes that color while the path is on, read as a `switch` reads it.
* Shapes are painted in order: the last one is in front. Coordinates are whole numbers, in units of your choice (1 cm in the demo and in traced drawings).
* At night everything is red, a color of your own too.
* Only the drawings a page shows are sent to the display.

**Units** convert the Signal K SI value for display:

| Unit | Shows |
|---|---|
| `raw` | The value unchanged |
| `kn`, `m/s`, `km/h` | Speed |
| `deg` | Degrees |
| `angle` | Signed angle, for example `42°P` in red or `42°S` in green |
| `bearing` | 0–359° |
| `m`, `ft`, `nm` | Distance or depth |
| `C` | Degrees Celsius |
| `V`, `A`, `W`, `Hz` | Volts, amps, watts, hertz |
| `l` | Litres (Signal K has m³) |
| `%` | A 0–1 ratio shown as a percentage |

A widget's `min` and `max` are in the units it displays.

## Touch: events and actions

Any widget becomes **active** when it has `events=`, an action, or `goto=`.

| Event | When |
|---|---|
| `click` | Tap and release. It isn't sent if the finger swiped. |
| `long` | Held for the long-press time (1 s by default) |
| `press` / `release` | Finger down / finger up. A release is always sent after a press, even if the finger slides away. |
| `change` | A slider was released (the value is in Signal K SI units), or a choice of a `select` was tapped (its value). Also a tap on a `switch` or a `stepper`, and the end of a drag on a `dimmer`. |
| `switch` | The ON/OFF button of a `dimmer` was tapped |
| `standby`, `mode`, `adjust`, `tack` | A button of an `autopilot` (value: the mode; the degrees; −1 port, 1 starboard). It always sends these; they are not for `events=`. |

Each event reaches the plugin as `{page, id, event, value}`. The plugin re-publishes
it on **`displays.<id>.event`** (with the display id added), so Node-RED, other plugins or KIP can react to any
touch, just like a Nextion's touch messages to an MCU. The plugin then runs the
widget's action:

| Key | Action |
|---|---|
| `put=path` | Signal K **PUT** to `path`. The device that owns the path (a switch, an autopilot…) carries it out. |
| `emit=path` | Publishes a delta on `path`. Use this for virtual switches with no PUT handler. |
| `toggle` | The value sent is the opposite of the current one (read from `state=`, or from `put`/`emit`) |
| `value=X` | Sends this value (`true`, `false`, a number or a string). Without it, the event's value is sent, or `true`. |
| `value.press=X value.release=Y` | A different value for each event. This also sets `events=`. |
| `trigger=event` | Which event runs the action (default: `click`, or `change` for sliders, selects, switches, dimmers and steppers) |
| `goto=next\|prev\|<page id>` | Changes page on the display itself, so it reacts instantly |

## Commands to the display (Nextion style)

PUT a string to **`displays.<id>.command`**, or use the editor's Displays tab. Separate several commands with `;` or a new line:

```
bsp.text="hi"          # text of a text or button widget
dpt.visible=0          # hide or show a widget
soc.color=port         # color, or bg=, as a slot name or #rrggbb
soc.value=0.5          # value for a widget without a path (SI units)
bsp.reset=1            # clears minmax, the graph and "since start", sets a timer back
page wind              # page id, index, next or prev
night on
```

For example, with curl:

```sh
curl -X PUT -H 'Content-Type: application/json' \
  -d '{"value":"page wind; aws.color=#ff8800"}' \
  http://SK:3000/signalk/v1/api/vessels/self/displays/mast/command
```

## Complete example

See `signalk-plugin/examples/default.mdl`. It has four pages:

* Sail: 4 stacked values
* Wind: a dial and 2 values
* Nav
* Boat: light switches with toggle, a horn with press/release, a battery bar, a dimmer slider, a bilge LED and a goto button

`signalk-plugin/examples/instruments.mdl` shows every drawn widget: wind, compass, position, clock, heel, horizon, graph, batteries, selector, timer, alerts and the autopilot.

`signalk-plugin/examples/boat-data.mdl` is a full-size one: 16 grid pages and 80 values from a real boat, made with the editor's **⚡ From Signal K** and edited by hand ([docs/examples.md §8](docs/examples.md#8-a-real-boats-data-made-with-from-signal-k)).

`signalk-plugin/examples/x362.mdl` is the [demo boat](demo/README.md): tabs, switches, dimmers, tanks, power flow, and a side and a top drawing.

## Limits

* 16 pages, 160 widgets (32 per page) and 128 different Signal K paths
* 16 graphs (`graph`, or `value` with `minutes=`) and 16 `select`, `autopilot` and `switch` widgets with `options=`
* 8 tabs in a bar, 4 values on a card
* 4 drawings in use, 160 shapes and 2000 points in all of them, 64 points a shape
* Ids: 15 characters. Text: 31 characters. Labels: 15 characters. `select` option labels and values: 15 characters each.
* Large numbers use a digits-only font. A `value` widget that receives a string (for example `ON`) switches to a text font.
