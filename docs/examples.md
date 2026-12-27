# Worked examples

Each example below pairs an input (MDL source, a command or a request) with the
output the system produces. Every display image was rendered by the unmodified
firmware UI code (`ui.c`, `layout.c`, LVGL 9.6) in the host simulator, and every
web-app image comes from the end-to-end tests against signalk-server 2.38.0.
[reproducibility.md](reproducibility.md) explains how to regenerate all of them.

## 1. A portrait mast display

Source: [`signalk-plugin/examples/default.mdl`](../signalk-plugin/examples/default.mdl), the layout every new display receives.

```text
display w=720 h=1280 swipe=horizontal indicator=top stale=5

page sail "Sail"
  layout stack
  value bsp label=BSP path=navigation.speedThroughWater      unit=kn    dec=1
  value twa label=TWA path=environment.wind.angleTrueWater   unit=angle dec=0
  value tws label=TWS path=environment.wind.speedTrue        unit=kn    dec=1
  value vmg label=VMG path=performance.velocityMadeGood      unit=kn    dec=1

page wind "Wind"
  layout free
  dial  awa x=60 y=70 w=600 h=600 label=AWA path=environment.wind.angleApparent unit=angle dec=0 min=-180 max=180 sweep=360 rotation=90 ticks=37 major=3 labels=off
  value aws x=0 y=700 w=720 h=290 label=AWS path=environment.wind.speedApparent unit=kn dec=1
  value tws2 x=0 y=990 w=720 h=290 label=TWS path=environment.wind.speedTrue unit=kn dec=1

page nav "Nav"
  layout stack
  value sog label=SOG   path=navigation.speedOverGround        unit=kn      dec=1
  value cog label=COG   path=navigation.courseOverGroundTrue   unit=bearing dec=0
  value hdg label=HDG   path=navigation.headingMagnetic        unit=bearing dec=0
  value dpt label=DEPTH path=environment.depth.belowTransducer unit=m       dec=1

page boat "Boat"
  layout grid 2x5
  button navl "NAV"    state=electrical.switches.navLights.state put=electrical.switches.navLights.state toggle
  button anch "ANCHOR" state=electrical.switches.anchorLight.state put=electrical.switches.anchorLight.state toggle
  button deck "DECK"   state=electrical.switches.deckLight.state put=electrical.switches.deckLight.state toggle
  button horn "HORN"   emit=mastDisplay.horn value.press=true value.release=false
  bar    soc  label=HOUSE path=electrical.batteries.house.stateOfCharge unit=% dec=0 min=0 max=100 span=2
  slider dim  label=CABIN path=electrical.switches.cabinDimmer.dimmingLevel put=electrical.switches.cabinDimmer.dimmingLevel unit=% dec=0 min=0 max=100 span=2
  led    bilge label=BILGE path=notifications.bilge.active oncolor=port
  button back "SAIL"   goto=sail
```

![Portrait layout, day palette](display-portrait.png)

*Figure 1. The four pages in the day palette, as the 1280×720 panel shows them rotated by 90°.
The three layout modes appear side by side: **stack** (Sail, Nav), **free** (Wind) and **grid** (Boat).
The true wind angle is shown as `42°P` in the port colour; the apparent wind dial as `43°S` in the starboard colour.*

![Portrait layout, night palette](display-portrait-night.png)

*Figure 2. The same pages in the night palette. Slot colours (`fg`, `accent`, …) follow the
palette; literal colours would be converted to a dark red of similar luminance.*

Individual full-resolution pages are in [`pages/portrait/`](pages/portrait/).

## 2. A landscape helm display

Source: [`signalk-plugin/examples/landscape.mdl`](../signalk-plugin/examples/landscape.mdl).
`display orientation=landscape` alone selects the 1280×720 logical size and a screen
rotation of 0°.

```text
display orientation=landscape swipe=horizontal indicator=top stale=5

page sail "Sail"
  layout grid 2x2 gap=8 pad=8
  value bsp label=BSP path=navigation.speedThroughWater    unit=kn    dec=1
  value twa label=TWA path=environment.wind.angleTrueWater unit=angle dec=0
  value tws label=TWS path=environment.wind.speedTrue      unit=kn    dec=1
  value dpt label=DEPTH path=environment.depth.belowTransducer unit=m dec=1
  …
```

![Landscape layout, day palette](display-landscape.png)

*Figure 3. Landscape pages: a 2×2 grid, a free layout with the wind dial beside two
values, and a 4×3 grid of switches, a bar, a slider and an LED.*

![Landscape layout, night palette](display-landscape-night.png)

*Figure 4. Landscape pages in the night palette.*

### Drawn instruments

Source: [`signalk-plugin/examples/instruments.mdl`](../signalk-plugin/examples/instruments.mdl)
(firmware or player 0.5.0).

```text
page wind "Wind"
  layout free
  wind  wind1 x=20 y=64 w=800 h=636 path=environment.wind.angleApparent aws=environment.wind.speedApparent twa=environment.wind.angleTrueWater tws=environment.wind.speedTrue heading=navigation.headingMagnetic unit=kn dec=1 tack=40
  value bsp   x=840 y=64 w=420 h=310 label=BSP path=navigation.speedThroughWater unit=kn dec=1 minutes=5 minmax=on
  graph tws1  x=840 y=390 w=420 h=310 label=TWS path=environment.wind.speedTrue unit=kn dec=1 minutes=10 zones="20..25:warn,25..:alarm"
  …
```

![The drawn widgets, day palette](display-instruments.png)

*Wind; compass, position, clock and depth; heel and horizon; batteries, tanks with zones, bus
voltage and a charger selector; start timer and two notifications; autopilot, compass and
rudder. Pages in
[`pages/instruments/`](pages/instruments/).*

![The drawn widgets, night palette](display-instruments-night.png)

![The Power page in the editor, with a tank in its alarm zone](screenshots/editor-instruments-power.png)

*The same widgets in the editor's preview: a fuel tank in its alarm zone fills its box.*

![The autopilot widget in the editor](screenshots/editor-autopilot.png)

*The Autopilot page in the editor, with the test server's pretend autopilot in standby: the
corrections and the tacks are dim until it is engaged ([how it works](../MDL.md#autopilot)).*

<img src="players/player-autopilot.png" width="480" alt="The Autopilot page on a player: a tack refused">

*The same page on a player, engaged in Auto. The pretend autopilot refused a tack, and the
display says why.*

<p>
<img src="players/player-iphone-autopilot.png" width="400" alt="The Autopilot page on an iPhone">
<img src="players/player-ipad-instruments.png" width="270" alt="The Wind page on an iPad">
</p>

*The same layout on an iPhone and an iPad (simulators), used as displays. More in
[players.md](players.md#4-phones-and-tablets).*

## 3. Building a page in the editor

The **DisplaySK Editor** (Signal K → Webapps) reads and writes the same MDL. The
preview uses the compiler and formatter the display uses, with live values from the server.

![Editor: stack page with live values](screenshots/editor-stack-page.png)

*Figure 5. The Sail page of the default layout, live from the sample NMEA data. The
left column lists layouts, pages and widgets; the inspector on the right edits the selection.*

![Editor: free layout](screenshots/editor-free-layout.png)

*Figure 6. A free layout page. Widgets are dragged and resized on a 10 px grid.*

![Editor: touch widgets in a grid](screenshots/editor-touch-widgets.png)

*Figure 7. A grid page built during the test: a toggle button bound to
`electrical.switches.deck.state`, a second button, an LED and a slider. The ☝ badge marks
widgets that send touch events; the inspector's Touch section sets the action.*

![Editor: landscape layout](screenshots/editor-landscape-layout.png)

*Figure 8. A second layout created as landscape (1280×720) and assigned to the
`cockpit` display.*

![Editor: displays](screenshots/editor-displays.png)

*Figure 9. The Displays tab with three simulated displays: `mast` (portrait, Ethernet),
`cockpit` (landscape, mounted upside down, Wi-Fi −58 dBm) and a newly detected `helm`
waiting to be added. The page column controls each display live.*

![Editor: Generate from Signal K dialog](screenshots/editor-generate-dialog.png)

*Figure 10. **⚡ From Signal K** reads the values the server has (here the sample NMEA
data) and offers one page per group: Navigation, Wind, Depth, Performance… (on a boat with
more sensors, also Course, Batteries, Tanks, Tide, Solar, Cabin…, with a page per battery or
panel). The groups ticked at first are those that fit in the display's 16 pages. The group
boxes, the target (a new layout, or more pages in the current one), the orientation, grid
or stack, and the number of widgets per page decide what is generated.*

![Editor: a generated layout](screenshots/editor-generated-layout.png)

*Figure 11. The generated Navigation page: SOG and STW in knots, COG and heading as
bearings, labels from the path. HDG shows `--` because the sample data has no heading
yet. The pages are ordinary MDL: edit them like any other, then Save.*

### Importing dashboards from KIP or SKip

[KIP](https://github.com/mxtommy/Kip) and [SKip](https://github.com/halos-org/skip) (a
fork of KIP 4.8) are the Signal K instrument panels most boats already have. **⇪ KIP / SKip**
turns their dashboards into DisplaySK pages: one page per dashboard, each widget on the same
Signal K path. The configuration comes from a file KIP or SKip downloaded (Settings →
Configurations → Download: `KipConfig.json`, `SkipConfig.json`), or from one they saved on
this Signal K server (only when security is on, the editor's admin login reads it).
The sample [`signalk-plugin/examples/kip-config.json`](../signalk-plugin/examples/kip-config.json)
has four dashboards: Sailing (numbers, a wind steering widget, a compass), Boat (a switch
panel, a radial gauge, a linear gauge, a slider, a group with two temperatures, a label),
Chart (a position, and a chart plotter, which DisplaySK cannot show) and Instruments (horizon,
heel, race timer, data chart, battery monitor, date & time, zones panel).

![Editor: Import from KIP or SKip dialog](screenshots/editor-import-dialog.png)

*Figure 12. The import dialog with the sample KIP configuration as saved on the server
(global scope, name `default`). The dashboards to import, a new layout or more pages in
the current one, the orientation, and the placement: as in KIP (free: KIP's 24×24 grid
scaled to the screen, below the page indicator), grid or stack. Details lists the widgets
left out and the units shown differently (°F → °C).*

![Editor: the imported Sailing page](screenshots/editor-imported-layout.png)

*Figure 13. The Sailing dashboard imported, with live values from the sample data. The
wind steering widget became a `wind` widget, the compass a `compass`, and KIP's blue colour
stayed on STW.*

<p>
  <img src="pages/kip/page1_sailing.png" width="420" alt="Imported Sailing page on the display">
  <img src="pages/kip/page2_boat.png" width="420" alt="Imported Boat page on the display">
  <img src="pages/kip/page4_instruments.png" width="420" alt="Imported Instruments page on the display">
</p>

*Figure 14. The same pages on the display (firmware UI in the simulator, demo values). On
Boat, the switch panel became a toggle button (Nav lights), a press/release button (Horn)
and an LED (Bilge); the radial gauge a dial, the linear gauge a bar and the slider a slider
that PUTs its path.*

| KIP / SKip widget | DisplaySK |
|---|---|
| Numeric, Level gauge | `value` |
| Text, Multi-state switch | `text` showing the path |
| Date & time | `clock`, in UTC (set `tz=`) |
| Position | `position` |
| Static label | `text` |
| Radial, Classic steel | `dial` (scale kept) |
| Compass | `compass` |
| Linear, Compact linear | `bar` (scale kept; `vertical=on` when upright) |
| Slider | `slider` with `put=` its path |
| Switch panel | toggle: `button` with `toggle`; push button: `button` with `value.press=true value.release=false`; light: `led` |
| Windsteer, Racesteer | `wind` (`value`s when it has no apparent wind angle) |
| Wind trends | `graph`s TWD, TWS |
| Data chart | `graph` over the same time |
| Heel gauge | `heel` |
| Pitch & roll, Sea horizon | `horizon` |
| Race timer | `timer` |
| BMS | a `battery` for each battery chosen |
| Zones state panel | an `alert` for each path |
| Autopilot | `autopilot` with the modes Auto and Wind (add others with `options=`) |
| Freeboard-SK, AIS radar, chargers, inverters, AC, anchor alarms, other race widgets, web page, video | left out, listed in Details |

Units follow KIP's format: knots → `kn`, km/h, m/s, °C, m, ft, nm, V, A, % (percent), degrees
→ `bearing` for headings, courses and directions, `angle` (port/starboard) for the other
angles. Formats DisplaySK has no unit for are shown in the nearest one (mph → kn, °F → °C,
km and miles → nm) or as the Signal K value (hPa, rpm…), and listed. A gauge's scale is
read in the unit it shows (KIP, SKip before config version 22) or in SI (SKip from 22).
Paths of other vessels and widgets with no path are left out; groups of widgets are
flattened in their place. The display's limits stay: 32 widgets on a free page (grid and
stack pages hold 12 and continue on "Boat 2"…), 16 pages, 160 widgets, 128 paths.

## 4. Controlling displays from a phone

<p>
  <img src="screenshots/remote-displays.png" width="260" alt="DisplaySK Remote: displays and their pages">
  <img src="screenshots/remote-scene-applied.png" width="260" alt="DisplaySK Remote: Anchoring scene applied">
</p>

*Figure 15. DisplaySK Remote on a 390×844 phone viewport. Left: every display with its
pages; the highlighted button is the page shown now. Right: after applying the
⚓ Anchoring scene, the mast display shows Boat and the cockpit display shows Wind.*

<p>
  <img src="screenshots/remote-edit-scene.png" width="260" alt="DisplaySK Remote: creating a scene">
  <img src="screenshots/remote-night.png" width="260" alt="DisplaySK Remote: night palette">
</p>

*Figure 16. Left: creating a scene, with a name preset, an icon and the page for
each display ("don't change" leaves a display alone; "Use pages shown now" fills
the form from the current state). Right: the night palette switched from the remote,
which applies to all displays. The dashed Windward card shows a scene that no longer
matches what the displays show.*

## 5. Driving displays from other Signal K clients

Everything the remote does is a standard Signal K request, so a script, Node-RED or a
KIP button can do the same. With security on, add `-H "Authorization: Bearer $TOKEN"`
using a token with write access.

```sh
SK=http://localhost:3000/signalk/v1/api/vessels/self

# show the wind page on the mast display (index, page id, next or prev)
curl -X PUT -H 'Content-Type: application/json' -d '{"value":"wind"}' $SK/displays/mast/page

# apply a scene to every display in it
curl -X PUT -H 'Content-Type: application/json' -d '{"value":"anchoring"}' $SK/displays/scene

# Nextion-style commands: change a label, hide a widget, switch page
curl -X PUT -H 'Content-Type: application/json' \
     -d '{"value":"bsp.text=\"REEFED\"; dpt.visible=0; page sail"}' $SK/displays/mast/command

# night palette on all displays
curl -X PUT -H 'Content-Type: application/json' -d '{"value":true}' $SK/displays/mast/night

# what every display shows now
curl $SK/displays/list
```

Touch events can be consumed the same way. A Node-RED `signalk-subscribe` node on
`displays.mast.event` receives, for the horn button:

```json
{ "display": "mast", "page": "boat", "id": "horn", "event": "press", "time": "2026-12-19T08:13:02.114Z" }
```

## 6. A display that is mounted upside down

Mounting is a property of the display, not of the layout. In the Displays tab, set
**Mounted** to *upside down*. The plugin then adds 180° to the rotation it sends with
the layout (`rot` 270 for portrait, 180 for landscape). LVGL rotates both the image and
the touch coordinates, so no touch recalibration is needed. The simulator checks this:
in `run.sh test`, a tap on the NAV button of a portrait layout at `rot 270` still produces
the event `boat/navl/click`.

## 7. Two displays from one Raspberry Pi 5

A Pi 4 or 5 behind the helm drives two HDMI screens, each a DisplaySK of its own.
Install the player ([`players/raspberry-pi`](../players/raspberry-pi/)) with this
configuration (`conf/console-independent.conf`):

```ini
backend = drm
dual = independent
output = HDMI-A-1
id = cockpit
output2 = HDMI-A-2
id2 = helm
input = usb-0:1.1
input2 = usb-0:1.2
```

`input` and `input2` pick each screen's touchscreen and keyboard by a part of their path
in `/dev/input/by-path` (here, the USB ports they are plugged into).

On start, the supervisor leases one HDMI output to each of two player processes
([players.md §2](players.md#2-process-and-thread-model)). Each announces itself, so the
plugin sees two new displays, with the board name the player was built for:

```json
{ "id": "cockpit", "fw": "0.6.0", "w": 1280, "h": 720, "touch": true, "board": "raspberry-pi", "net": "ethernet", "rename": true }
{ "id": "helm",    "fw": "0.6.0", "w": 1280, "h": 720, "touch": true, "board": "raspberry-pi", "net": "ethernet", "rename": true }
```

From here they behave like two boards: give each a layout in the editor, put them in a
scene in the remote, or switch a page from any Signal K client:

```sh
curl -X PUT -H 'Content-Type: application/json' -d '{"value":"wind"}' \
  http://signalk.local:3000/signalk/v1/api/vessels/self/displays/helm/page
```

If one screen's player stops, the supervisor starts it again after 2 s while the other
keeps running. The same layout on a Mac or a PC needs no configuration at all:
`displaysk-player --server signalk.local:3000 --id saloon` opens a window that shows the
display in [players.md](players.md).

## 8. A real boat's data, made with From Signal K

Source: [`signalk-plugin/examples/boat-data.mdl`](../signalk-plugin/examples/boat-data.mdl).
**⚡ From Signal K** (Figure 10) made it from a real boat's server, with the dialog's
defaults (portrait, grid, 4 per page), and it was then edited by hand so more groups fit in the
display's 16 pages:
* Navigation and Course hold 6 values a page, and VMG to the waypoint went to Course.
* Solar shows each panel's power, and Cabin holds 8 temperature and humidity values.
* The engine shares a page with the two DC-DC chargers.
* An Under keel page follows Depth, and a few labels were shortened.

The result is 16 pages and 80 values, as it runs on a Waveshare kit with a 10.1" panel:

```text
page batteries2 "House battery"
  layout grid 2x3
  bar house_soc label=SOC path=electrical.batteries.house.capacity.stateOfCharge unit=% dec=0 min=0 max=100
  value house_volts label=VOLTS path=electrical.batteries.house.voltage unit=V dec=1
  value house_amps label=AMPS path=electrical.batteries.house.current unit=A dec=1
  value house_temp label=TEMP path=electrical.batteries.house.temperature unit=C dec=1
  value hse_time_left label="TIME LEFT s" path=electrical.batteries.house.capacity.timeRemaining unit=raw dec=0
  …
```

![A real boat's layout, 16 pages](display-boat.png)

*Figure 17. The 16 pages in the day palette, with demo values: Navigation, Wind, Depth,
Under keel, Steering, two Course pages, a page per battery, Solar, Tanks, Engine & charging,
Outside, Cabin and Tide. The display shows a value with no unit of its own (seconds,
pascals, hertz, watts) as a plain number, so its label names the unit. In the narrowest
cells a long label runs into its unit or its bar's percentage (WATER LEVEL, TARGET SPD,
the tanks, Cabin) and AUTOPILOT is cut: shorten such labels when you adapt the layout.*

The paths name this boat's own devices (`house`, `orionStarter`, `bimini`, `saloon`…).
Change them to yours, or generate your own layout from your server.
Individual full-resolution pages are in [`pages/boat/`](pages/boat/).

## 9. A switch panel with the boat's drawings

Source: [`signalk-plugin/examples/x362.mdl`](../signalk-plugin/examples/x362.mdl)
(firmware or player 0.6.0). It runs on the [demo](../demo/README.md), a pretend X-Yachts
X-362 Sport: `demo/run.sh`.

```text
page power "Power"
  layout free
  tabs    tabs3   x=0 y=0 w=1280 h=66
  card    shore   x=10 y=90 w=300 h=230 label=SHORE rows="electrical.ac.shore.phase.single.lineNeutralVoltage:V:0,electrical.ac.shore.phase.single.current:A:1,electrical.ac.shore.phase.single.frequency:Hz:0" bg=panel radius=16
  flow    f_shore x=314 y=180 w=152 h=50 path=electrical.ac.shore.phase.single.current
  stepper limit   x=10 y=340 w=300 h=170 label="SHORE LIMIT" path=electrical.ac.shore.currentLimit unit=A dec=0 step=1 min=4 max=16 bg=panel radius=16
  …
```

![The demo boat, day palette](display-x362.png)

*Figure 18. Overview, Lights, Power and Hydraulics, with demo values. Pages in
[`pages/x362/`](pages/x362/).*

![The demo boat, night palette](display-x362-night.png)

*Figure 19. At night. Lit cabins are red too: a drawing's own colors keep only their brightness.*

![The Power page in the editor](screenshots/editor-x362-power.png)

*Figure 20. Power in the editor. The arrows run where the power goes: here from the shore to the
inverter, and on to the loads and the battery.*

![Drawing the boat](screenshots/editor-boat-plan.png)

*Figure 21. The side view in the editor of the drawings, its hull selected. White points are
corners, green ones curves ([how to use it](../README.md#boat-drawings)).*

![A top view traced from a picture](screenshots/editor-plan-imported.png)

*A top view just traced from a picture, which still shows through for corrections
([how](../README.md#import-a-drawing-from-a-picture)).*

<img src="players/player-x362-lights.png" width="640" alt="The Lights page on a player">

*Figure 22. Lights on a player, after its taps: the demo boat switched on the navigation and deck
lights, turned the saloon's light red and dimmed the forecabin's.*
