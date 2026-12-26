# Older releases

What changed in v0.4.0 to v0.4.4, as written at the time. Newer versions are in [README.md](README.md#whats-new-since-v051), and every
version is on the [releases page](https://github.com/OpenFairWind/DisplaySK/releases).

## v0.4.4

[Download v0.4.4](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.4.4): plugin, remote, firmware for the three board profiles, and ready-built players.

* **Splash screen**: a display shows the DisplaySK logo at start, until its first Signal K value arrives or for at most 15 s. Choose another image (PNG, BMP or GIF, animated too), the timeout and the background colour in the editor's Displays tab. See [Splash screen](README.md#splash-screen). The firmware has a new `splash` flash partition: the first update from v0.4.x needs a full `idf.py flash` (the saved Wi-Fi, server, token and display id are kept).
* **Import from KIP or SKip** in the editor: **⇪ KIP / SKip** turns the dashboards of [KIP](https://github.com/mxtommy/Kip) or [SKip](https://github.com/halos-org/skip) into DisplaySK pages, one per dashboard, keeping each widget's place, path, unit, scale and colour. It reads a file they downloaded, or a configuration they saved on the Signal K server. See [the editor](README.md#1-signal-k-plugin-and-visual-editor-signalk-plugin) and [the examples](docs/examples.md#importing-dashboards-from-kip-or-skip).
* **Full-circle dials** (`sweep=360`) with numbers on no longer print the last number over the first (360 over 0, 180 over −180) on the display and the players: the first one is shown, as in the editor. Tested in the host simulator; not yet on a board.
* Versions: the firmware, the players and the editor plugin (`displaysk-editor`) are 0.4.4; the remote is still 0.2.0.
* The splash screen was tested on the Waveshare kit (built-in logo, a PNG and a BMP from the editor, the timeout), with the players on macOS, Linux and Windows; not yet on the Olimex boards, nor a GIF on a board. The KIP / SKip import was tested with unit tests and end-to-end against signalk-server 2.38.0 with a sample KIP configuration; not yet with real KIP or SKip configurations from a boat, nor against a server with security on.

## v0.4.3

[Download v0.4.3](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.4.3): plugin, remote, firmware for the three board profiles, and ready-built players.

* **From Signal K, tuned on a real boat's data** (166 paths: batteries, solar, chargers, tanks, cabin sensors, course and under-keel data):
  * A page for each battery, solar panel, charger, engine or cabin ("House battery": SOC, volts, amps, temperature, time left), and new groups for Course, Under keel, Tide and Outside.
  * The groups ticked at first are the ones that fit on the display (16 pages), most useful first, so nothing is left out unless you tick more.
  * Clearer labels: no internal names ("capacity", "calcValues"), long words shortened only as needed (BOW THR VOLTS, FRIDGE TEMP), tanks as FUEL 1, FUEL 2, and the unit after values the display shows as plain numbers (BARO Pa, TTG s).
  * Left out: sensor housekeeping (a sensor's battery and link quality), the host computer's statistics, energy counters and charger inputs. Paths the server has no units for get them from their name.
* Only the editor plugin changed (`displaysk-editor` 0.4.3). The firmware and the players are the same as in v0.4.1 and still report 0.4.1; the remote is still 0.2.0.

## v0.4.2

[Download v0.4.2](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.4.2): plugin, remote, firmware for the three board profiles, and ready-built players.

* **Generate from Signal K** in the editor: **⚡ From Signal K** reads the values your server has and builds the pages and widgets for you, one page per group (Navigation, Wind, Depth, Performance, Steering, Environment, Engine, Electrical, Tanks), with units, decimals and labels chosen from each path and its Signal K units. Make a new layout from them or add the pages to the current one, then edit them as usual. See [the editor](README.md#1-signal-k-plugin-and-visual-editor-signalk-plugin).
* Only the editor plugin changed (`displaysk-editor` 0.4.2). The firmware and the players are the same as in v0.4.1 and still report 0.4.1; the remote is still 0.2.0.
* Tested with unit tests and end-to-end against signalk-server 2.38.0 with sample data; not yet with a real boat's data.

## v0.4.1

[Download v0.4.1](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.4.1): plugin, remote, firmware for the three board profiles, and ready-built players.

* **Display id without a rebuild**: set it at the panel (Settings → **Display id**), or rename a connected display from the editor's Displays tab (**Rename**). The display keeps the new id after a restart; **Firmware's** goes back to the built-in one. See [Renaming a display](README.md#renaming-a-display). Displays on older firmware can still be renamed only by rebuilding them.
* **Firmware version** and board under the Settings title.
* Every player has the same features as the firmware: they all report 0.4.1.
* Tested on the Waveshare kit (set at the panel, kept after a restart, Rename from the editor, Firmware's) and on the macOS (arm64, Intel), Windows, Linux x86_64 and Raspberry Pi players. The Raspberry Pi Lite players were only checked to read a saved id at start.

## v0.4.0

[Download v0.4.0](https://github.com/OpenFairWind/DisplaySK/releases/tag/v0.4.0): plugin, remote, firmware for the three board profiles, and ready-built players.

* **Players**: DisplaySK on a **Raspberry Pi** (Zero 2 W and 3 on Raspberry Pi OS Lite, 64- or 32-bit; 4 and 5 with one or two HDMI outputs), a **Linux PC**, **Windows** or a **Mac**. They run the firmware's own UI and Settings screen, so the plugin and the remote treat each one as one more display. See [Players](README.md#players-displaysk-on-a-computer-a-phone-or-a-tablet-players) and [docs/players.md](docs/players.md).
* **Olimex ESP32-P4-PC + ESP32-C6** (`olimex_p4_pc_c6`): Wi-Fi through a C6 on the UEXT connector, alongside Ethernet.
* **Ethernet ↔ Wi-Fi failover**: Signal K moves to Wi-Fi when the cable is pulled and back to Ethernet when it returns. Wi-Fi starts again by itself when the C6 restarts.
* **USB keyboard and mouse**: run the whole display, Settings included, from a keyboard alone.
* **Settings screen**: opens with a tap on the page title. You can set the Signal K server there (for servers in Docker Desktop, or networks with several servers), and turn Settings itself to portrait or landscape.
* **Renamed** to DisplaySK Editor (`displaysk-editor`) and DisplaySK Remote (`displaysk-remote`).
* Tested on the Waveshare kit and on the Olimex board with a C6 (see [docs/reproducibility.md §5](docs/reproducibility.md#5-verification-status)). The desktop player has run on one real Raspberry Pi (3 B+, DSI touch display); its touch has not been checked.
