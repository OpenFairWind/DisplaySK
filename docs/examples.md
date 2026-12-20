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

## 4. Controlling displays from a phone

<p>
  <img src="screenshots/remote-displays.png" width="260" alt="DisplaySK Remote: displays and their pages">
  <img src="screenshots/remote-scene-applied.png" width="260" alt="DisplaySK Remote: Anchoring scene applied">
</p>

*Figure 12. DisplaySK Remote on a 390×844 phone viewport. Left: every display with its
pages; the highlighted button is the page shown now. Right: after applying the
⚓ Anchoring scene, the mast display shows Boat and the cockpit display shows Wind.*

<p>
  <img src="screenshots/remote-edit-scene.png" width="260" alt="DisplaySK Remote: creating a scene">
  <img src="screenshots/remote-night.png" width="260" alt="DisplaySK Remote: night palette">
</p>

*Figure 13. Left: creating a scene, with a name preset, an icon and the page for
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
{ "id": "cockpit", "fw": "0.4.1", "w": 1280, "h": 720, "touch": true, "board": "raspberry-pi", "net": "ethernet", "rename": true }
{ "id": "helm",    "fw": "0.4.1", "w": 1280, "h": 720, "touch": true, "board": "raspberry-pi", "net": "ethernet", "rename": true }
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
display in [players.md](players.md#players-displaysk-on-computers).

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

*Figure 14. The 16 pages in the day palette, with demo values: Navigation, Wind, Depth,
Under keel, Steering, two Course pages, a page per battery, Solar, Tanks, Engine & charging,
Outside, Cabin and Tide. The display shows a value with no unit of its own (seconds,
pascals, hertz, watts) as a plain number, so its label names the unit. In the narrowest
cells a long label runs into its unit or its bar's percentage (WATER LEVEL, TARGET SPD,
the tanks, Cabin) and AUTOPILOT is cut: shorten such labels when you adapt the layout.*

The paths name this boat's own devices (`house`, `orionStarter`, `bimini`, `saloon`…).
Change them to yours, or generate your own layout from your server.
Individual full-resolution pages are in [`pages/boat/`](pages/boat/).
