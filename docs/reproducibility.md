# Replicability and reproducibility

This document lets an independent reader (a) **reproduce** every result reported for
this repository (tests, simulator scenarios, figures and screenshots) from the
source, and (b) **replicate** the system on their own hardware. It also states
clearly what has *not* been verified.

We use the ACM terminology. A result is **reproducible** if a different team, using
the authors' artefacts, obtains the same result. A system is **replicable** if a
different team can build it from the description and obtain consistent behaviour.

## 1. Artefacts

| Artefact | Path | Produced by |
|---|---|---|
| Firmware source (three board profiles) | `firmware/` | — |
| Players (Raspberry Pi, Linux, Windows, macOS, Android, iOS, iPadOS) | `players/` | `players/<target>/build.sh`; release packages: `players/common/package.sh` |
| Signal K plugin, MDL compiler, editor | `signalk-plugin/` | — |
| DisplaySK Remote | `signalk-remote/` | — |
| Unit tests (compiler, plugin) | `signalk-plugin/test.js` | `node test.js` |
| Host C tests (layout model, HID parser, splash image checks) | `host-test/test_layout.c`, `host-test/test_touch.c`, `host-test/test_splash.c` … | gcc |
| The firmware in QEMU (emulated ESP32-P4) and its tests | `host-test/qemu/` | `run.sh build`, `run.sh test` |
| UI simulator and scenarios | `host-test/sim/` | `run.sh test` |
| End-to-end tests | `signalk-plugin/test-e2e/` | `reset.sh`, `e2e.py`, `e2e_remote.py`, `e2e_security.py` |
| Interface schemas | `docs/schemas/*.schema.json` | written from `mdl.js`, `index.js` |
| Schema conformance check | `docs/schemas/validate.py` | Python + Node |
| Display figures | `docs/display-*.png`, `docs/pages/`, `docs/settings/`, `docs/splash/` | `host-test/sim/figures.sh` |
| Web-app screenshots | `docs/screenshots/` | the e2e tests (see §3.5) |
| Player screenshots | `docs/players/` | `players/common/test/screenshots.sh`; phones and tablets: `players/qt/test/screenshots-mobile.sh` (see §3.9) |
| Plugin configuration schema | `docs/schemas/plugin-config.schema.json` | written from `index.js`; checks `signalk-plugin/examples/plugin-config.json` |
| Player config schema | `docs/schemas/player-config.schema.json` | written from `player_config.c` |
| KIP / SKip import schema | `docs/schemas/kip-import.schema.json` | written from the KIP (`mxtommy/Kip` `2a9f586`) and SKip (`halos-org/skip` `df5a4f3`, 1.6.1) sources; checks `signalk-plugin/examples/kip-config.json` |
| Continuous integration | `.github/workflows/ci.yml` | GitHub Actions |

## 2. Computational environment

The results in this repository were produced with the versions below. Exact
versions matter for the pinned items; for the others, any version in the stated
range is expected to give the same results.

| Component | Version used | Pinned? | Required range |
|---|---|---|---|
| Host OS | macOS 26.6 (arm64); CI: Ubuntu 24.04 (x86-64) | — | any POSIX system with gcc or clang |
| C compiler | Apple clang 21.0; CI: gcc 13 | — | C11 |
| Node.js | 26.15; CI: 20 and 22 | — | ≥ 18 |
| Python | 3.12 | — | ≥ 3.9 |
| Pillow | 13.0 | — | any (PNG output only) |
| jsonschema (Python) | 4.26 | — | ≥ 4.18 (draft 2020-12) |
| LVGL (simulator) | **v9.6.0** | yes, `run.sh` | exactly 9.6.x: the UI uses setters new in 9.6 |
| cJSON (host tests) | **v1.7.19** | yes, `run.sh` | 1.7.x |
| signalk-server (e2e) | **2.38.0** | yes, in the commands below | only 2.38.0 tested |
| Playwright (Python) | 1.64 | — | ≥ 1.40 |
| Chromium / Chrome | Chrome 159 (local); Playwright's Chromium (CI) | — | any current |
| ESP-IDF (firmware) | v5.5.6 (CI container `espressif/idf:v5.5.6`) | yes, in CI | 5.5.3 ≤ v < 5.6 (`idf_component.yml`) |
| Firmware components | `esp_hosted` 2.13.1, `esp_wifi_remote` 1.6.5, `esp_websocket_client` 1.9.0, `usb_host_hid` 1.3.0, `mdns` 1.16.1 | no | resolved by the component manager on 2026-12-19; the CI build uploads `dependencies.lock` |
| Olimex BSP | OLIMEX/ESP32-P4-PC `main` | no | pins `lvgl/lvgl 9.6.0~1`, `esp_lvgl_port 2.7.0` (vendored), `esp_video 1.4.1` |
| Players: build | CMake ≥ 3.21 (Raspberry Pi only: 3.16), Ninja; Linux: `debian:bookworm` (gcc 12, Qt 6.4.2, SDL 2.26 for the Pi, libdrm 2.4.114); Windows: MSYS2 UCRT64 and its Qt 6, or Fedora 42's MinGW; macOS, Android, iOS: Qt **6.8.3**; Android: NDK 26.1, JDK 17 | Qt on macOS, Android, iOS: yes | LVGL and cJSON as above |
| Players: test server | signalk-server 2.38.0 (CI), 2.38.2 in Docker (local) | — | — |

**Determinism.** The unit, host and simulator tests are deterministic: the
simulator drives LVGL with a virtual clock (`sim_now_us`, 10 ms ticks) and a
scripted touch device, so the same inputs produce the same events and the same
pixels. Display figures depend only on the example MDL files and the pinned LVGL
and fonts. The e2e screenshots use live sample NMEA data from signalk-server, so
the numbers shown differ between runs; the assertions do not depend on them.

## 3. Reproducing the results

All commands start at the repository root. Steps 3.1–3.4 need no network access
after the first simulator build, which downloads LVGL and cJSON.

### 3.1 Compiler and plugin unit tests

```sh
cd signalk-plugin && node test.js
```

Expected output: `compiler + plugin tests passed`. This covers MDL parsing, the
print/compile round trip, layout modes, validation messages, pages generated from
Signal K paths, unit formatting
(including hostile values such as NaN and `1e20` rad), multiple displays, events,
commands, scenes and the REST API (with a mocked Signal K app).

### 3.2 Host C tests

```sh
cd host-test
cc -Wall -Wextra -I../firmware/main test_touch.c ../firmware/main/hid_touch_desc.c -o test_touch && ./test_touch
cd sim && ./run.sh test && cd ..          # first run also fetches LVGL v9.6.0 and cJSON v1.7.19
cc -Wall -Wextra -I../firmware/main -Isim/.build/cJSON test_layout.c ../firmware/main/layout.c sim/.build/cJSON/cJSON.c -lm -o test_layout && ./test_layout
cc -Wall -Wextra -I../firmware/main -Isim/.build/cJSON test_access.c ../firmware/main/sk_access.c sim/.build/cJSON/cJSON.c -o test_access && ./test_access
cc -Wall -Wextra -I../firmware/main test_url.c ../firmware/main/sk_url.c -o test_url && ./test_url
cc -Wall -Wextra -I../firmware/main test_pin.c ../firmware/main/sk_pin.c -o test_pin && ./test_pin
cc -Wall -Wextra -I../firmware/main test_net_ip.c ../firmware/main/net_ip.c -o test_net_ip && ./test_net_ip
cc -Wall -Wextra -I../firmware/main test_plan.c ../firmware/main/plan.c -lm -o test_plan && ./test_plan
cc -Wall -Wextra -I../firmware/main test_keynav.c ../firmware/main/keynav.c -o test_keynav && ./test_keynav
cc -Wall -Wextra -I../firmware/main -Isim/.build/cJSON test_splash.c ../firmware/main/splash_img.c ../firmware/main/splash_logo.c sim/.build/cJSON/cJSON.c -o test_splash && ./test_splash
```

Expected output: `touch descriptor + gesture tests passed`, `UI simulation passed`,
`layout tests passed`, `access request tests passed`, `sk_url tests passed`, `sk_pin tests passed`, `net_ip tests passed`, `plan tests passed` and
`test_keynav: all passed`, `test_splash: all passed`, with no
compiler warnings.

The simulator compiles the unmodified `ui.c` and `layout.c` against LVGL 9.6, with
FreeRTOS and `esp_timer` replaced by small stubs (`host-test/sim/stub/`). LVGL is
built with `LV_CHECK_ARG_ASSERT_ON_FAIL`, so any NULL object the UI hands to LVGL
stops the run instead of being silently ignored. The scenarios are:

| # | Scenario | Assertion |
|---|---|---|
| 1 | Swipe left, twice more | page index 1, then 3; page PUT sent |
| 2 | Tap a toggle button | event `boat/navl/click`; no page change |
| 3 | Press and release a momentary button | `press` then `release` |
| 4 | Swipe that starts on a button | no click; page changes |
| 5 | Drag a slider to 80 % | one `change` event with value in (0.7, 0.9); no page change |
| 6 | Commands and night mode | text override applied; indicator refreshed at once after the rebuild |
| 7 | Goto button | jumps to the target page |
| 8 | Page change from Signal K | screen follows `current` |
| 9 | Values older than `stale` | `--` |
| 10 | Portrait at rotation 270° (upside down) | the tap still hits the NAV button (touch mapped through `lv_draw_sw_rotate`, as on the device) |
| 11 | Landscape at 0° and 180° | swipe and tap work in both |
| 12 | New layout during a page change | no access to the old layout's widgets (regression test) |
| 13 | Settings → Server: `tcp://…` typed, then `host:3000x`, then a `ws://` URL, a `wss://` URL, then Automatic | scheme and bad-port messages, nothing saved; the URLs are saved as `host:3000` and `wss://host:3443` and shown as "set here"; Automatic goes back to mDNS |
| 14 | Opening Settings: a 3 s hold on a value, a swipe that starts on the page title, a tap on the title; then `indicator=off` and a 3 s hold on the page | only the tap on the title opens them (the swipe still pages); with no title, the hold on the page does |
| 15 | Splash screen (`splash.c`, `splash_store.c`; the `splash` partition in memory): the built-in logo at start; first Signal K value, timeout, tap and key; a BMP wider than the screen; an animated GIF; a damaged image in flash; timeout 0 | logo centred on white; each event closes it; the BMP shrunk to the width on its background; the GIF changes frames; the damaged image falls back to the logo; no splash with 0 |
| 16 | Drawn widgets (`examples/instruments.mdl`): every page, values, zones, a select tapped and by keys, the timer's buttons, graphs, a new layout that keeps them, night | the right event with the option's index; the timer runs while another page shows; pixels in the zone's colour |
| 17 | Autopilot (`examples/instruments.mdl`, page 6): nothing known, standby, engaged; every button by touch and by keys; a swipe that starts on a button; a refusal | STANDBY at the first tap; modes and tacks only at the second one, on the same button, within 4 s; corrections and tacks only while engaged |
| 18 | TLS: a trusted certificate, a changed one, only a plain server found, a plain address of a server with SSL on | the banner names the change instead of NO SIGNAL K; both fingerprints in Settings; Trust accepts only the certificate that was on the screen; a hint for the other two |
| 19 | Switch panel and drawings (`examples/x362.mdl`): tabs, switches, a dimmer dragged and by keys, quick taps on a stepper, arrows, a light in a drawing, night, absurd values and sizes | a tab opens its page; a switch moves only when Signal K says so; the drag never turns the page and sends once; steps add up and go back without an answer; the lit cabin is painted, and nothing is white at night |
| 20 | A slider dragged | its number follows the finger |

The stub mutex stops the run when it is taken twice: on the device that is a deadlock.

### 3.3 Interface conformance

```sh
python3 docs/schemas/validate.py
```

Compiles the example layouts and validates them, together with
`host-test/example_layout.json`, against `layout-v2.schema.json`. It also validates every
player config file shipped in `players/` against `player-config.schema.json`, the sample
KIP configuration (`signalk-plugin/examples/kip-config.json`) against
`kip-import.schema.json`, and the layouts `MDL.importKip` makes of it (free and grid)
against the layout schema. The sample plugin configuration
(`signalk-plugin/examples/plugin-config.json`) is validated against `plugin-config.schema.json`, its
layouts are compiled and validated, and that schema's names, patterns and limits are
compared with the plugin's own form (`plugin.schema` in `index.js`).

### 3.4 Display figures

```sh
cd host-test/sim && ./figures.sh
```

This regenerates `docs/display-portrait.png`, `docs/display-portrait-night.png`,
`docs/display-landscape.png`, `docs/display-landscape-night.png`, `docs/display-instruments.png`,
`docs/display-instruments-night.png`, `docs/display-boat.png`, `docs/display-x362.png`,
`docs/display-x362-night.png` (`docs/display-x362-small.png`: the macOS player at 1280×768 on the demo, id `small`) and every page
in `docs/pages/` (`docs/pages/kip/`: the sample KIP configuration imported as the editor
does it); from the scripted simulator run, the Settings screens in
`docs/settings/` and the splash screens in `docs/splash/`. The values are demo values (middle of each range, switches on), so
the figures are identical from run to run on the same LVGL version.

### 3.5 End-to-end tests and web-app screenshots

These run the editor and the remote in headless Chromium against a real Signal K
server with simulated displays (`fake_display.js` speaks the same protocol as
the firmware).

```sh
python3 -m pip install playwright pillow && python3 -m playwright install chromium
mkdir -p /tmp/sk && (cd /tmp/sk && npm init -y >/dev/null && npm i signalk-server@2.38.0 ws)
cd signalk-plugin/test-e2e
export SK=/tmp/sk/node_modules/.bin/signalk-server CONF=/tmp/skconf \
       WS_MODULE=/tmp/sk/node_modules/ws SK_PORT=3000
rm -rf $CONF && sh reset.sh && python3 e2e.py          # editor: prints E2E PASSED
sh reset.sh && python3 e2e_remote.py                   # remote (needs a fresh reset): REMOTE E2E PASSED
pkill -f "signalk-server -c $CONF"; pkill -f 'node fake_display.js'
# the boat drawings and the demo: a server of its own, started afresh
rm -rf /tmp/democonf; CONF=/tmp/democonf SK_PORT=3400 ../../demo/run.sh & sleep 20
SK_PORT=3400 python3 e2e_plan.py                       # PLAN E2E PASSED
pkill -f "signalk-server -c /tmp/democonf"
```

With security on and over https/wss (`secure.js` makes test users and device tokens with
random passwords, kept in `$CONF/e2e-auth.json`; leave `TLS` out for plain http):

```sh
export SECURITY=1 TLS=1 CONF=/tmp/skconf-tls SK_PORT=3443   # the http redirect is on SK_PORT + 1
sh reset.sh && python3 e2e.py
sh reset.sh && python3 e2e_remote.py
rm -rf $CONF && sh reset.sh && python3 e2e_security.py      # SECURITY E2E PASSED
unset SECURITY TLS
```

If port 3000 is busy, choose another `SK_PORT`; every script reads it. Set
`CHROME=/path/to/chrome` to use an installed browser instead of Playwright's.
The tests write screenshots into `test-e2e/`; the documentation uses:

| Test file | Screenshot | Documentation file |
|---|---|---|
| `e2e.py` | `01_sail.png` | `screenshots/editor-stack-page.png` |
| `e2e.py` | `03_wind_drag.png` | `screenshots/editor-free-layout.png` |
| `e2e.py` | `04_grid_page.png` | `screenshots/editor-touch-widgets.png` |
| `e2e.py` | `06_displays_after.png` | `screenshots/editor-displays.png` |
| `e2e.py` | `08_landscape_layout.png` | `screenshots/editor-landscape-layout.png` |
| `e2e.py` | `10_generate_dialog.png` | `screenshots/editor-generate-dialog.png` |
| `e2e.py` | `11_generated_layout.png` | `screenshots/editor-generated-layout.png` |
| `e2e.py` | `10_splash.png` | `screenshots/editor-splash.png` |
| `e2e.py` | `12_import_dialog.png` | `screenshots/editor-import-dialog.png` |
| `e2e.py` | `13_imported_layout.png` | `screenshots/editor-imported-layout.png` |
| `e2e.py` | `14_instruments_wind.png` | `screenshots/editor-instruments.png` |
| `e2e.py` | `15_instruments_power.png` | `screenshots/editor-instruments-power.png` |
| `e2e.py` | `16_autopilot.png` | `screenshots/editor-autopilot.png` |
| `e2e_plan.py` | `21_demo_lights.png` | `screenshots/editor-x362-lights.png` |
| `e2e_plan.py` | `22_demo_power.png` | `screenshots/editor-x362-power.png` |
| `e2e_plan.py` | `25_plan_editor.png` | `screenshots/editor-boat-plan.png` |
| `e2e_plan.py` | `26_plan_import.png` | `screenshots/editor-plan-import.png` |
| `e2e_plan.py` | `27_plan_imported.png` | `screenshots/editor-plan-imported.png` |
| `e2e_remote.py` | `r1_start.png` | `screenshots/remote-displays.png` |
| `e2e_remote.py` | `r2_edit_Anchoring.png` | `screenshots/remote-edit-scene.png` |
| `e2e_remote.py` | `r3_anchoring.png` | `screenshots/remote-scene-applied.png` |
| `e2e_remote.py` | `r4_night.png` | `screenshots/remote-night.png` |

### 3.6 Firmware build

```sh
git clone https://github.com/OLIMEX/ESP32-P4-PC.git ../ESP32-P4-PC     # next to this repository
cd firmware
idf.py -B build/pc -DMAST_BOARD=olimex_p4_pc set-target esp32p4 && idf.py -B build/pc build
idf.py -B build/ws -DMAST_BOARD=waveshare_p4_module_devkit set-target esp32p4 && idf.py -B build/ws build
idf.py -B build/pcc6 -DMAST_BOARD=olimex_p4_pc_c6 set-target esp32p4 && idf.py -B build/pcc6 build
```

Use ESP-IDF 5.5.x (`. $IDF_PATH/export.sh`). The CI workflow runs the same three
builds in the `espressif/idf:v5.5.6` container and fails if either breaks. Use that version for a
board: v5.5.7-324, in the v0.6.0 and v0.6.1 releases, lost packets between the Olimex board and its C6.
Expected result (ESP-IDF v5.5.7, 2026-12-19): `Project build complete`, no compiler
warnings, and an application image of 0x195aa0 bytes for `olimex_p4_pc` and 0x1d6640
bytes for `waveshare_p4_module_devkit`, which leaves 60 % and 54 % of the 4 MB app
partition free. Sizes change with component versions, which are not pinned (the
`dependencies.lock` refers to the Olimex BSP by its local path), so expect small differences.

In the CI build the Wi-Fi SSID is empty, so the compiler removes the part of
`net.c wifi_start()` after the SSID check. That code is compiled and type-checked, but
its `esp_wifi_*` calls are not linked. A build with an SSID set in menuconfig is needed
to check that they link.

### 3.7 Everything at once

The CI workflow ([`.github/workflows/ci.yml`](../.github/workflows/ci.yml)) runs
§3.1–3.6, the firmware in QEMU (§3.8) and the player builds and smoke tests of §3.9 on every push and pull request.
It keeps the simulator images, e2e screenshots, firmware binaries and player packages as
downloadable artefacts. A green run on a commit is the reference reproduction of that
commit. On a tag `v*`, the release job publishes the plugin, the remote, the firmware and
the player packages as a GitHub release.

**The macOS, iOS and iPadOS jobs on our own Mac.** GitHub is often short of Macs and cancels a job that
waits 15 minutes. If the repository variable `MAC_RUNNER` (Settings → Secrets and variables → Actions →
Variables) holds the label of a [self-hosted runner](https://docs.github.com/actions/hosting-your-own-runners),
these jobs run there on pushes to `main`, tags and manual runs. Delete the variable to go back to GitHub's
Macs. Pull requests always use GitHub's Macs. That is not a protection by itself, because a pull request can
change the workflow: the repository is public, so keep Settings → Actions → General → *Approval for running
fork pull request workflows* on **Require approval for all external contributors**, and read a pull request,
its workflow files included, before approving its run. The Mac needs Apple silicon with Rosetta, Xcode with
an iOS 18 simulator runtime, CMake, Ninja, Python 3 and Qt 6.8.3 for macOS and iOS in `~/Qt`. It runs one job
at a time and must be awake and online: a job waits for it. The iOS smoke test makes its own simulators and
deletes them (`players/qt/test/smoke-ios-temp.sh`).

### 3.8 The firmware in QEMU

The board's own firmware, `firmware/main` built by ESP-IDF, runs on Espressif's emulated ESP32-P4:

```sh
. $IDF_PATH/export.sh                 # ESP-IDF 5.5.x; the Olimex repository next to this one, as in 3.6
host-test/qemu/run.sh build           # downloads the emulator once (checksum checked) and builds
SK=/path/to/signalk-server WS_MODULE=/path/to/node_modules/ws host-test/qemu/run.sh test /tmp/qemu     # about 2 min
SK_PORT=3400 demo/run.sh &            # or by hand, with the command line of a player:
host-test/qemu/run.sh player --server localhost:3400 --id q --data-dir /tmp/q --test-stdin yes < script
```

`player.py` gives the emulated board the command line of a player, so the players' tests run on it unchanged:

| Test | What the firmware does there |
|---|---|
| `smoke.sh`, `x362.sh`, `instruments.sh`, `tls.js` | as on the players (§3.9): layouts, Settings, switches, the timer and the autopilot, certificates and tokens |
| `page-jump.js` | the page the user chose stays: a late answer with the old page, to and fro faster than the server, a link closed by the server |
| `quick-change.js` | two changes 50 ms apart: the display ends on the second one (a switch, one with two sources, a number) |
| `board.sh` | the touchscreen unplugged and plugged in again, the mouse, a restart that keeps the server and the id |
| `address.sh` | DHCP, a static address typed on the Settings screen (a wrong gateway refused), the restart that keeps it, back to DHCP |

A crash, a restart nobody asked for or a damaged heap fails the test. `memory.txt` lists the least free heap and stacks.

| Emulated | Replaced by a stand-in (`host-test/qemu/components/`) | Not there |
|---|---|---|
| both cores, FreeRTOS, PSRAM, flash and NVS, timers, AES/SHA/RSA, lwIP over an Ethernet controller | the panel (a frame buffer in PSRAM, same LVGL port and rotation), USB touchscreen, keyboard and mouse (same reports, `touch.c` unchanged), the PSRAM's size check | HDMI, the IP101 PHY, real USB, Wi-Fi and the C6, v1 silicon, real speed: say nothing about frame rates from it |

#### The preview film

`docs/preview.mp4` (90 s, 1600×900, no sound) and the picture that links to it, `docs/preview.png`, are recordings of the emulated board:

```sh
SK=/path/to/signalk-server WS_MODULE=/path/to/node_modules/ws host-test/qemu/preview.sh /tmp/preview     # about 4 min
host-test/qemu/preview.sh cut /tmp/preview     # the captions again, without recording
```

It starts the demo ([demo/](../demo/README.md)) and a second server with `boat.js` and the pretend autopilot, drives two emulated boards
by touch and keyboard (`preview.py` has the scenes), copies the panel's memory 30 times a second and adds the frame, the captions and the
finger marks. It needs ffmpeg with x264, Pillow and `host-test/sim` built once (the captions' font). Look at the film before you commit it:
the script does not check what the pages show.

### 3.9 Players

```sh
cd players/macos-arm64 && ./build.sh                        # or linux/, raspberry-pi/ ...; Windows: players/windows/build.sh (Docker)
players/common/test/protect-sd.sh                           # the read-only SD card, on a pretend Raspberry Pi (Docker)
sh players/common/test/run.sh --docker                      # config, keys, nmcli parsing (Linux, or in Docker)
sh players/common/test/smoke.sh players/macos-arm64/build/displaysk-player /tmp/smoke             # headless, offline
sh players/common/test/smoke.sh players/macos-arm64/build/displaysk-player /tmp/smoke HOST:PORT   # with the plugin's server
players/raspberry-pi-lite/build.sh --docker armhf           # 32-bit Raspberry Pi OS, cross-compiled
players/ios/build.sh simulator && sh players/qt/test/smoke-ios.sh players/ios/build/simulator/DisplaySK.app booted /tmp/ios HOST:PORT
players/android/build.sh arm64-v8a --debug && sh players/qt/test/smoke-android.sh players/android/build/displaysk-player-arm64-v8a-debug.apk /tmp/android 10.0.2.2:PORT
python3 players/qt/test/sideways-android.py players/android/build/displaysk-player-arm64-v8a-debug.apk emulator-5554   # opened with the phone on its side
API_SERVER=localhost:3400 sh players/common/test/x362.sh players/android/build/displaysk-player-arm64-v8a-debug.apk /tmp/x362 10.0.2.2:3400   # needs demo/run.sh
```

`node players/common/test/tls.js BIN SIGNALK_SERVER OUT` (about 40 s) starts its own signalk-server with SSL and
security on and checks the whole of [tls.md](tls.md): first use, access request over https, layout over wss, restart,
a changed certificate refused and then trusted by keyboard, a deleted device (401: the token is dropped and access asked for again), and the hint for a `ws://` address. `players/common/test/mdns.py`
(about 30 s, in a container only) checks which announced server a Linux player chooses.

`WS_MODULE=/path/to/node_modules/ws node players/common/test/page-jump.js BIN OUT` (about 20 s) is a pretend server that answers
late and closes the link: the page chosen on the display must stay.

`players/common/test/instruments.sh BIN OUT HOST:PORT` shows the drawn widgets on a built
player, taps the charger selector, the timer and the autopilot, and checks on the server that the
charger's mode changed and the autopilot engaged. It needs a test server (§3.5), which has a pretend
autopilot (`test-e2e/fake-pilot`, installed by `reset.sh`), and the pretend boat, which also works for a board
(give it the board's display id):

```sh
cd signalk-plugin/test-e2e && WS_MODULE=/tmp/sk/node_modules/ws SK_PORT=3300 node boat.js inst
```

`boat.js` rewrites the plugin's `instruments` layout and that display's entry: never use it on a boat's server.

The digit fonts (`firmware/main/fonts/font_value_N.c`, N = 80, 120, 160, 220) are made with:

```sh
npx lv_font_conv@1.5.3 --font DejaVuSansCondensed-Bold.ttf --symbols "0123456789.-+ PS°:'NEW" \
  --size N --bpp 4 --format lvgl --lv-font-name font_value_N -o font_value_N.c
```

The smoke test passes when the player quits by itself after taking two snapshots, Settings
(F2) changed the screen, and, with a server, `new layout:` appears in its log.

The images in `docs/players/` come from a real build against a server running the plugin
(`signalk-plugin/test-e2e/reset.sh`, or signalk-server in Docker with the plugin in its
`node_modules`):

```sh
sh players/common/test/screenshots.sh desktop players/macos-arm64/build/displaysk-player 127.0.0.1:3000 docs/players
# the Raspberry Pi Wi-Fi flow, in Linux (NetworkManager is played by test/fake-nmcli):
players/linux/build.sh --docker arm64
docker run --rm -v "$PWD:/src" displaysk-build:arm64 sh -c "apt-get update -q && apt-get install -y -q python3-pil && \
  sh /src/players/common/test/screenshots.sh nm /src/players/linux/build-arm64/displaysk-player host.docker.internal:3000 /src/docs/players"
```

| Script mode | Output in `docs/players/` |
|---|---|
| `desktop` | `player-page1.png`, `player-page2.png`, `player-page3.png` (a swipe, then →), `player-settings-system.png` |
| `instruments` | `player-instruments.png`, `player-instruments-power.png`, `player-autopilot.png` (needs `boat.js`, below) |
| `x362` | `player-x362.png`, `player-x362-lights.png`, `player-x362-power.png` (needs `demo/run.sh`, at the quay) |
| `nm` | `player-settings-wifi.png`, `player-wifi-wrong.png`, `player-wifi-joined.png` |

**Phones and tablets.** The pictures are copies of a simulator's or emulator's own screen, made while a script in
the app changes the pages:

```sh
M=players/qt/test/screenshots-mobile.sh
sh $M ios players/ios/build/simulator/DisplaySK.app SIMULATOR_UDID iphone docs/players 127.0.0.1:3300
sh $M android players/android/build/displaysk-player-arm64-v8a-debug.apk emulator-5554 android docs/players 10.0.2.2:3300
# the drawn widgets, in landscape: boat.js for the display id <name>_i, and "instruments" at the end
(cd signalk-plugin/test-e2e && WS_MODULE=/tmp/sk/node_modules/ws SK_PORT=3300 node boat.js iphone_i) &
sh $M ios players/ios/build/simulator/DisplaySK.app SIMULATOR_UDID iphone docs/players 127.0.0.1:3300 instruments
```

| Name | Device used | Files |
|---|---|---|
| `iphone` | iPhone 16 Pro simulator, iOS 18.4 | `player-iphone-{sail,wind,nav,boat,settings}.png`, and `-{instruments,power,autopilot}.png` |
| `ipad` | iPad Pro 11" (M4) simulator, iPadOS 18.4 | `player-ipad-…`, the same eight |
| `android` | Pixel 9a emulator, Android 15 | `player-android-…`, the same eight |
| `tablet` | Pixel Tablet emulator, Android 15 | `player-tablet-…`, the same eight |

* The simulator must run iOS 18: Qt 6.8 has no libraries for newer ones on Apple silicon.
* Turn an iOS simulator to landscape by hand before `instruments` (Device → Rotate Left): `simctl` cannot. The script
  turns the Android emulators.
* Use devices made for this (`xcrun simctl create`, `avdmanager create avd`): the app and its data are removed first.

The values on the pages come from live sample data, so they differ between runs.

## 4. Replicating the hardware

### 4.1 Bill of materials

| Item | Example part | Notes |
|---|---|---|
| Controller, option A | Olimex ESP32-P4-PC | LT8912B HDMI, Ethernet, 4 USB-A behind a hub; no radio |
| Controller, option B | Waveshare ESP32-P4-Module-DEV-KIT + Olimex MIPI-HDMI | Ethernet and Wi-Fi 6 (ESP32-C6); USB jumpers set to HOST |
| Display | 10.1" 1920×1200 IP65 sunlight-readable HDMI panel with USB HID touch | about 19 W at full brightness |
| Power over Ethernet | 802.3at (PoE+) injector or switch, 12–24 V DC input | 802.3bt for headroom |
| At the display | Isolated PoE+ splitter, 12 V out; 12→5 V 2 A buck converter | Do not use a non-isolated module |
| Cable | Outdoor, UV-resistant, shielded Cat6 | One cable up the mast |
| Instead of a controller: a player | Raspberry Pi Zero 2 W / 3 / 4 / 5, a PC or a Mac with an HDMI monitor ([players.md](players.md)) | USB touch, mouse or keyboard |
| Signal K server | Raspberry Pi 4/5 or any computer running signalk-server ≥ 2.38 | Sample data, or the public demo server as a data connection (README §1, *Demo data*), is enough for testing |

### 4.2 Procedure

1. Install signalk-server, then the plugin and the remote (README §1). Enable **Mast Display**.
2. Build and flash the firmware for your profile (§3.6, then `idf.py -B build/<p> flash monitor`).
   In menuconfig, set the display id and, if needed, Wi-Fi and the Signal K token.
3. Connect HDMI and the touch USB cable. Power the board.
4. Expected log sequence (`idf.py monitor`): network up (`ethernet IP …` or `wifi IP …`),
   `found Signal K server by mDNS` (or `Signal K at ws://…` for a server set on the screen), `connected`,
   `subscribed to N paths`, `new layout: P pages, W widgets`. If mDNS finds no server, or the wrong one,
   tap the page title and set it under Settings → **Server**.
5. Expected behaviour: the built-in Sail page, then the layout from the plugin within about a
   second of connecting. The display appears as online in the editor's Displays tab.
6. For each symptom that differs, use the debugging playbook in
   [`CLAUDE.md` §8](../CLAUDE.md#8-debugging-playbook-symptom--where-to-look).

## 5. Verification status

Readers should weigh results by how they were obtained. As of this revision:

| Claim | Evidence | Status |
|---|---|---|
| MDL compiler, plugin logic, scenes, commands | Unit tests (§3.1) | verified |
| Editor and remote behaviour | E2E against signalk-server 2.38.0, security **off** (§3.5) | verified |
| Editor and remote with security on, over http/ws and https/wss | `e2e.py`, `e2e_remote.py`, `e2e_security.py` with `SECURITY=1`, and with `TLS=1` too (§3.5); CI job `e2e-security` | verified |
| Players with security on: request, approval, stored token, revoked token, read-only token | macOS arm64 player against signalk-server 2.38.0, 2026-12-23. All but the read-only token: `players/common/test/tls.js`, in CI on Linux x86_64 and by hand on macOS arm64 and Intel (Rosetta), Linux arm64 and the Pi build (Docker) | verified; read-only token **once** |
| Firmware UI, layout model, HID parser | Host tests and simulator with real LVGL 9.6 (§3.2) | verified on the host |
| Wire format | Schema conformance (§3.3) | verified for the examples |
| Firmware build for both profiles, including `sk_client.c`, `net.c`, `touch.c`, `main.c` | CI job (§3.6): ESP-IDF v5.5.7, 0 warnings | verified (compile and link) |
| Wi-Fi start-up after the SSID check (`net.c wifi_start()`) | Compiled; not linked, because CI builds with an empty SSID | **partly verified** |
| Waveshare kit (ESP32-P4 v1.3) + MIPI-HDMI: boot, HDMI, USB touch, on-screen Wi-Fi settings, Wi-Fi via the C6 (factory slave firmware) | Manual bring-up with serial logs, 2026-12-19 | **verified on one kit** |
| Device access request with security on (request, approval, stored token after a restart) | One display against a signalk-server 2.31.1 in Docker, 2026-12-19; reply parsing: `host-test/test_access.c` | **verified once** |
| TLS to the server (`wss://`), certificate pinned on first use | `host-test/test_pin.c`, simulator scenario 18, `players/common/test/tls.js` on macOS and Linux against signalk-server 2.38.0 with SSL and security on, `smoke.sh` over `wss://` on Linux and Windows (Wine); Olimex + C6 over Wi-Fi with serial logs, 2026-12-23 | verified on players and **on one board** |
| Signal K server set on the Settings screen (`sk_url.c`, `settings_ui.c`, `sk_client.c`) | Address parsing: `host-test/test_url.c`; screen: simulator scenario 13; firmware build | verified on the host; on the Waveshare kit 2026-12-19: server typed on the screen, reconnect in under 1 s (`Signal K server set on the screen`, `connected`, `subscribed to 16 paths`); the saved server is used after a restart (no mDNS); 2026-12-20: Automatic goes back to mDNS (`Signal K server: back to automatic (mDNS)`), and Settings opens with a tap on the page title and on the "NO SIGNAL K" warning |
| Plugin-driven layout on hardware | Plugin 0.3.0 (`signalk-mast-display`, before the rename) in a signalk-server 2.31.1 in Docker, security on, 2026-12-19: announce accepted, layout of 4 pages / 19 widgets / 16 paths received and shown | **verified once** |
| Olimex ESP32-P4-PC + ESP32-C6 on UEXT (`olimex_p4_pc_c6`): HDMI, USB touch behind the hub, USB keyboard and mouse, Wi-Fi joined on screen, Signal K over Wi-Fi and over Ethernet, cable pulled and plugged back (failover both ways), C6 restarted alone | Manual tests with serial logs of both boards, 2026-12-20 (CLAUDE.md §2) | **verified on one board** |
| Waveshare kit: Ethernet, boot on Ethernet, cable pulled and plugged back, keyboard-only use, C6 reset (the P4 restarts by design over SDIO) | Manual tests with serial logs, 2026-12-20 | **verified on one kit** |
| A real Wi-Fi drop at the access point while Wi-Fi is the only link | — | **not verified** |
| Splash screen: built-in logo, closed by the first Signal K value or the 15 s timeout; a PNG and a BMP downloaded from the plugin with the device token (security on) and shown at the next start; back to the logo | Waveshare kit, plugin from this branch in a signalk-server 2.31.1 in Docker, serial logs, 2026-12-20; simulator scenario 15; `test_splash.c`; e2e (§3.5) | **verified on one kit** (the image on the panel was not looked at, only logged) |
| The Qt application (`players/qt`): macOS, Linux, Windows, Android, iOS, iPadOS | 2026-12-23, signalk-server 2.38.0: `smoke.sh` and `instruments.sh` headless on macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64 (Docker), Windows (Wine); `tls.js` on all but Windows; Android emulator with touch; iPhone and iPad simulators; smoke test of each in CI | verified headless and in emulators; real windows, phones and tablets **not verified** |
| The Qt application on phones and tablets: pages, Settings, drawn widgets in landscape | 2026-12-26, signalk-server 2.38.0, security off: `screenshots-mobile.sh` in iPhone 16 Pro and iPad Pro 11" simulators (iOS 18.4) and Pixel 9a and Pixel Tablet emulators (Android 15), layouts received, every picture looked at | verified in simulators, pages changed by scripted keys; real devices **not verified** |
| Switch panel widgets, boat drawings and their editor, the demo (0.6.0) | 2026-12-27, signalk-server 2.38.0, security off: `test.js`, `test_layout.c`, `test_plan.c`, simulator scenarios 19 and 20, `e2e_plan.py`; `players/common/test/x362.sh` on macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64 and the Pi build (Docker) and Windows (Wine); `smoke-ios.sh` with the demo in iPhone and iPad simulators; `x362.sh`, `smoke-android.sh` and `sideways-android.py` in Pixel 9a and Pixel Tablet emulators (Android 15); three firmware profiles built | verified on computers and in emulators; 2026-12-27 also: in QEMU, with security on (`x362.sh` with `API_TOKEN`), on an iPad simulator, and by touch in the iPhone simulator; on a board **not verified** |
| Boat drawings imported from a picture, and the demo's X-362 redrawn (editor only, after v0.6.2) | 2026-12-27, macOS, signalk-server 2.38.0, Chrome: `test.js` (a sheet with both views of the demo boat, black on white, pale and inverted, traced to within 6 cm), `e2e_plan.py`; `e2e.py`, `e2e_remote.py` (security off), `e2e_security.py` (https/wss); simulator, `test_layout.c`, `test_plan.c`; `x362.sh` on the macOS arm64 player; the preview film in QEMU. By hand: screenshots of a Drawing Database sheet and of the X-362's sail plan and deck plan | verified on one computer; other browsers, a phone, pictures of many boats, copying from SailboatData **not verified** |
| The players before Qt, and the Raspberry Pi ones: build, protocol, UI and Settings (§3.9) | macOS arm64 against signalk-server 2.38.2; macOS Intel under Rosetta; Windows under Wine 8; Linux arm64 in Docker with a fake `nmcli`; in CI on every push: Linux x86_64 (with signalk-server 2.38.0) and arm64, Windows (real runner), macOS arm64 and Intel (real runners), smoke test each; armhf cross build started under `qemu-arm`; every target rebuilt and rerun by hand on 2026-12-23 | verified, headless |
| Player on a Raspberry Pi 3 B+ (Raspberry Pi OS trixie desktop, SDL, 800×480 DSI display) | by hand, 2026-12-23, 0.5.0 and 0.5.1, signalk-server 2.31.1 with security on | verified: access approved, layout and live values, Settings shown with the Wi-Fi list, start after a reboot (0.5.0). Then SDL on the console, no desktop (`SDL_VIDEODRIVER=kmsdrm`): start at boot, live values, and touch with the fix made after 0.5.1 |
| Raspberry Pi 3 B+ on its 800×480 DSI screen, no desktop: DRM scaled from 1280×768, evdev touch, the systemd service (SDL) | 2026-12-27: player log, and the switch change received by the demo server; touches made by a script (`uinput`), a 28 s run with DRM | verified; the picture with DRM and a finger **not verified** |
| Read-only SD card that keeps the settings (`protect-sd.sh`) | 2026-12-27: `players/common/test/protect-sd.sh`; on the Pi 3 B+: on, two settings saved, a player updated, the plug pulled once | verified on one Pi; cuts during `save` and `update` in Docker only (the test's part `cut`: 159 to 168 copies of the card in each of three runs, always a whole player and whole settings); `off` on the Pi and the [guide](raspberry-pi-image.md) on an empty Raspberry Pi OS Lite card **not verified** |
| Players on a Raspberry Pi: DRM on HDMI, fbdev on a screen, a keyboard through evdev, DRM leases for two outputs, joining Wi-Fi through NetworkManager with a real Wi-Fi chip | — | **not verified** |
| DHCP or a static address on the Settings screen (`net_ip.c`, `net.c`, `settings_ui.c`) | 2026-12-27: `test_net_ip.c`, simulator scenario, `host-test/qemu/address.sh` (Ethernet), three firmware profiles built | verified in QEMU over Ethernet; Wi-Fi, two interfaces at once and a real board **not verified** |
| The firmware in QEMU (§3.8) | 2026-12-27, ESP-IDF v5.5.6, QEMU esp-develop-9.2.2-20261109, signalk-server 2.38.0: all six tests | verified; what the emulator lacks is listed in §3.8 |
| Quick taps during a repaint (`touch_queue_t`) | 2026-12-27: `test_touch.c`; `host-test/qemu/run.sh test` on a slowed computer (on a Mac: `taskpolicy -b`), where the old firmware lost a tap | verified in QEMU; on a board **not verified** |
| The page chosen stays; reconnect after a proper close (`sk_client.c`) | 2026-12-27: `players/common/test/page-jump.js` fails with v0.6.0 and passes now on macOS arm64 and Intel (Rosetta), Linux arm64 and the Pi build (Docker) and in QEMU | verified; 2026-12-27 also on the Olimex + C6 (a temporary build with test commands, not in the repository) |
| Bursts of values not dropped (`CONFIG_LWIP_TCP_RECVMBOX_SIZE`) | 2026-12-27, QEMU, signalk-server 2.38.0: 8 taps on a selector shown after 0.3 to 4 s before, 0.2 to 0.35 s now; packets sent again 48 of 567 before, 0 of 695 now (by hand, no script in the repository) | verified in QEMU; 2026-12-27 also on the Olimex + C6 (a temporary build with test commands, not in the repository) |
| The last of two quick changes stays (`add_sub()`, `layout_path_every()`) | 2026-12-27: `players/common/test/quick-change.js` fails on the code before and passes now on macOS arm64 and Intel (Rosetta), Linux arm64 and the Pi build (Docker) and in QEMU, signalk-server 2.38.0; 2.31.1 on macOS arm64 | verified; 2026-12-27 also on the Olimex + C6 (a temporary build with test commands, not in the repository) |
| One swipe, one page (`ui.c`) | 2026-12-27: found in the iPhone simulator, simulator scenario "a long swipe on the background…" (fails without the fix), then the iPhone simulator again | verified in simulators |
| Other server versions | 2026-12-27, signalk-server 2.31.1 and 2.38.2: `e2e.py`, `e2e_remote.py`, and on the macOS arm64 player `instruments.sh` and `tls.js` | verified; other versions **not verified** |
| Behind a reverse proxy that adds TLS (`test-e2e/tls-proxy.js`) | 2026-12-27, security off: `e2e.py`, `e2e_remote.py`, `smoke.sh` over `wss://` on macOS arm64 | verified with that small proxy |
| Behind nginx 1.22.1 and Caddy 2.6.2 (Debian bookworm, in Docker), security on | 2026-12-27, signalk-server 2.38.0: `e2e.py`, `e2e_remote.py`, `e2e_security.py`; the macOS arm64 player with a device token, each proxy stopped and started again; `tls.js` with a proxy that wants a name on macOS arm64 and Intel (Rosetta), Linux arm64, the Pi build (Docker), Windows (Wine), and the firmware in QEMU with this computer's name (by hand) | verified; a path prefix **not verified** |
| The autopilot with security on | 2026-12-27, macOS arm64: `instruments.sh` with `API_TOKEN` and `boat.js` with `SK_TOKEN`; a read-only device is refused (403) | verified with the pretend autopilot |
| The v0.6.2 packages started | 2026-12-27: Linux x86_64 (Docker) and Windows (Wine) `smoke.sh` with a server, armhf under `qemu-arm` (no screen), the APK in phone and tablet emulators (`mdns-android.sh`) | verified; the `.ipa` **not verified** (unsigned, for devices) |
| "Allow Readonly Access" on the server | 2026-12-27: `e2e_security.py` with `READONLY=1` | verified |

### Threats to validity

* **Simulation fidelity.** The simulator uses LVGL's software renderer with stubs for
  FreeRTOS and the ESP-IDF timer. The stub mutex does not block, so concurrency is
  tested by forcing specific interleavings (a hook on the mutex release), not by real
  pre-emption. Timing, frame rate and memory pressure on the ESP32-P4 are not modelled.
* **Fake displays.** The e2e displays (`fake_display.js`) implement the protocol from the
  specification rather than running the firmware, so they share any misunderstanding of
  the specification.
* **Few server versions.** PUT reply semantics vary between Signal K server versions;
  2.31.1, 2.38.0 and 2.38.2 have been exercised.
* **Players run headless in tests.** The smoke tests and screenshots use Qt's offscreen platform (SDL's dummy video
  driver on the Raspberry Pi builds) and scripted input (`--test-stdin`), so real windows, monitors and input devices
  are not exercised; the shim (threads instead of FreeRTOS, sockets instead of lwIP) has
  different timing from the board.
* **Sample data.** E2E tests use signalk-server's bundled NMEA 0183 sample. Behaviour with
  NMEA 2000 sources, high update rates or missing paths is covered only by unit tests.

## 6. Reporting a reproduction

When you report a reproduction (or a failure to reproduce), include the commit hash,
the output of `node --version`, `cc --version` and `python3 --version`, the
signalk-server version, and for hardware the board profile, chip revision and the
first 200 lines of `idf.py monitor`.
