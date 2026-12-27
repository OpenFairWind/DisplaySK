# Demo: an X-Yachts X-362 Sport

A pretend boat, its server and its display pages, to try DisplaySK without a boat, or to show it.
You need [Node.js](https://nodejs.org) 18 or later (macOS or Linux; on Windows, in WSL or Git Bash).

```sh
demo/run.sh                    # at the quay, on shore power
```

```sh
SCENE=sailing demo/run.sh      # under sail
```

The first run installs signalk-server 2.38.0 unless you have a `signalk-server` command; that takes
a few minutes and needs the internet. Then open <http://localhost:3400/displaysk-editor/>.

![The demo's four pages](../docs/display-x362.png)

*Overview, Lights, Power and Hydraulics, drawn by the firmware's code ([night](../docs/display-x362-night.png)).*

## Show it on a display

| Display | How |
|---|---|
| A [player](../players/README.md) on the same computer | `displaysk-player --server localhost:3400 --id demo` |
| A phone, a tablet or a board | On its Settings screen, **Server**: this computer's address and port 3400, for example `192.168.1.20:3400` |

Then try:

* The tabs change the page. So does a swipe, or ← and → on a keyboard.
* On **Lights**, switch a cabin on: it lights up in the drawing. Drag a dimmer. **All off** turns the cabins off.
* On **Power**, set the inverter to *Charge only*, or lower the shore limit: the arrows and the numbers follow.
* On **Hydraulics**, start the pump and raise the backstay's target: the pressure climbs to it.
* In the editor, press ✎ next to a boat drawing and change it.

![Lights in the editor](../docs/screenshots/editor-x362-lights.png)

![The editor of the boat's drawings](../docs/screenshots/editor-boat-plan.png)

## On a small touchscreen

The display id `small` gets five pages made for an 800×480 display, such as a 5" one on a Raspberry Pi: few values,
large targets.

![Sail, Lights, Power, Tanks and Rig on a small screen](../docs/display-x362-small.png)

*The pages at 1280×768, the panel's size; the player scales them to 800×480.*

On the Raspberry Pi, in the player's configuration ([console-small.conf](../players/raspberry-pi/conf/console-small.conf)):

```
id = small
server = 192.168.1.20:3400
backend = drm
size = 1280x768
```

Settings opens with F2, or by holding an empty spot of a page for 3 seconds.

## Options

| Variable | Default | |
|---|---|---|
| `SCENE` | `quay` | `quay` or `sailing` |
| `SK_PORT` | `3400` | The server's port |
| `SK` | `signalk-server` | The server to run |
| `CONF` | `displaysk-demo` in the temporary folder | Its settings. Your changes in the editor are kept there; delete it to start afresh |
| `MDNS` | off | `MDNS=1` announces the server on the network |

> **Keep it away from a real boat's network.** The demo server has no password. With `MDNS=1`, displays that look
> for their server may find this one instead of the boat's.

## What is in it

| File | |
|---|---|
| [`run.sh`](run.sh) | Sets up and starts the server |
| [`boat/`](boat/) | The boat: a Signal K plugin that sends the values once a second and carries out the PUTs (lights, inverter, shore limit, hydraulics). Never install it on a boat's server |
| [`../signalk-plugin/examples/x362.mdl`](../signalk-plugin/examples/x362.mdl) | The layout. Also in the editor: **+ New**, start from **Demo: X-362 Sport** |
| [`../signalk-plugin/examples/x362-small.mdl`](../signalk-plugin/examples/x362-small.mdl) | The layout for a small touchscreen |

## How true to the boat it is

The boat is an example. This project has no connection with X-Yachts, and the drawings are our own,
simplified, made from measures ([`plans.js`](../signalk-plugin/public/plans.js)). They are not the yard's plans.

| | Value | From |
|---|---|---|
| Hull length, waterline, beam | 10.70 m, 9.27 m, 3.48 m | published listings of the X-362 Sport |
| Draft | 2.05 m | the listings give 1.94 to 2.25 m |
| Fuel, water | 79 l, 136 l | published listings |
| Sail area | about 62 m² | published; mast, boom and sail measures are **estimated** to add up to it |
| Freeboard, coachroof, cabins | | **estimated** |
| Holding tank | 50 l | **estimated** |
| Batteries, loads, shore power, hydraulics | | **invented** for the demo |

Listings: [X-Yachts brokerage](https://www.x-yachts.com/en/brokerage/x-362-sport-95417/),
[Mauripro](https://www.mauripro.com/collections/sailboat-data-x-362-sport),
[Scanboat](https://scanboat.com/en/boat-market/boats/sailing-boat-x-yachts-x-362-sport-17489618).
