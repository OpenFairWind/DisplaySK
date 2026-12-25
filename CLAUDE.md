# CLAUDE.md: Mast Display project brief for Claude Code

> Put this file at the root of the repository. Claude Code reads it at the start of every session.
> It is a working brief for analysing, assessing, improving, debugging and fixing the project.
> Read section 2 ("What is verified and what is not") before changing anything.

---

## 1. What this project is

The project is a sailing **mast and cockpit display system** that works like a Nextion display over **Signal K**. It has four parts.

1. **Firmware** (`firmware/`, ESP-IDF 5.5, C, LVGL 9.6)
   * Runs on ESP32-P4 boards with HDMI output through an LT8912B bridge. The screen is a 10.1" 1920×1200 IP65 sunlight-readable panel, driven at 1280×720 or 1280×800, with USB HID touch.
   * Renders pages and widgets from a JSON layout, handles swipes, sends touch events, and runs in portrait or landscape.
   * Supports Ethernet, and Wi-Fi through an ESP32-C6 running ESP-Hosted. Finds the Signal K server by mDNS.
2. **Signal K plugin and layout editor web app** (`signalk-plugin/`, Node.js plus vanilla JS)
   * Compiles **MDL** (Mast Display Language) into layout JSON.
   * Serves many displays: one layout and one current page per display.
   * Runs widget actions (PUT or delta), handles Nextion-style commands, scenes and a REST API.
   * `public/` contains the visual editor (pages, widgets, drag and resize, inspector, MDL source view).
3. **DisplaySK Remote web app** (`signalk-remote/`, vanilla JS, phone-first)
   * Lists displays and their pages, sets the page on a display, and manages named **scenes** (anchoring, sailing, starting…).
   * Uses standard Signal K paths and PUT only. No admin rights needed.
4. **Players** (`players/`, LVGL 9.6): DisplaySK displays on computers, phones and tablets instead of the ESP32-P4. One Qt 6 C++ application (`players/qt`) for macOS, Linux, Windows, Android, iOS and iPadOS; C for the Raspberry Pi.
   * They compile `firmware/main` (`ui.c`, `settings_ui.c`, `layout.c`, `sk_client.c`, `sk_access.c`, `sk_url.c`, `keynav.c`, `hid_boot.c`, fonts) **unchanged** on a portable ESP-IDF shim (`players/common/shim/`: FreeRTOS on threads, NVS in a JSON file, WebSocket and HTTP clients, mDNS browse). `sdkconfig.h` there maps `CONFIG_MAST_*` to the player's run-time settings.
   * Back ends: Qt (window or full screen: all but the Pi), SDL (the Pi's desktop), DRM/KMS and fbdev (Linux console, no window manager), evdev input. `net_player.c` implements `net.h`: NetworkManager (`nmcli`) for the Wi-Fi scan/join on the Settings screen, or `NET_WIFI_SYSTEM` when the OS manages the network.
   * One process is one DisplaySK. Two independent HDMI outputs: `supervisor.c` forks two players (DRM lease per output on the console, a window per monitor on the desktop).
   * Design: `docs/players.md`. Targets: `raspberry-pi-lite` (Zero 2 W, Pi 3, DRM; 64-bit, and 32-bit armhf cross-compiled), `raspberry-pi` (Pi 4/5, console or desktop, single/mirror/independent), `linux`, `windows` (MinGW, a folder with its DLLs), `macos-arm64`, `macos-intel` (`.app`, Qt inside), `android` (`.apk`), `ios` (iPhone and iPad, one app, the user signs it).

There are two board profiles (see `firmware/profiles/`):

* `olimex_p4_pc`: Olimex ESP32-P4-PC. LT8912B on the board, IP101 Ethernet, 4 USB-A behind an FE1.1s hub. No radio.
* `olimex_p4_pc_c6`: the same Olimex board plus an Olimex ESP32-C6-DevKit-Lipo on a UEXT ribbon for Wi-Fi: ESP-Hosted over **SPI** (UEXT has no SDIO), handshake/data-ready on the UEXT I2C pins. UEXT has no reset line: the P4 pulses UEXT pin 4 (GPIO38, UART0 RX) and the C6 slave restarts itself on it (`firmware/coprocessor/c6_host_reset.c`). Build the C6 slave with `firmware/coprocessor/prepare_c6_slave.sh`.
* `waveshare_p4_module_devkit`: Waveshare ESP32-P4-Module-DEV-KIT with the **Olimex MIPI-HDMI** module (LT8912B) on its 15-pin DSI connector. IP101GRI Ethernet, ESP32-C6 for Wi-Fi 6, one USB-A port (jumpers set to HOST).

---

## 2. What is verified and what is not

| Area | Status |
|---|---|
| Plugin logic (`index.js`, `public/mdl.js`) | ✅ Unit tests in `signalk-plugin/test.js` pass |
| Editor and remote web apps | ✅ End-to-end tests against a **real signalk-server 2.38.0** with sample NMEA data and fake displays, in headless Chrome (`test-e2e/`). Last run 2026-12-20 on macOS (Chrome 159, port set by `SK_PORT`); the editor screenshots in `docs/screenshots/` come from that run, the remote ones from 2026-12-19. |
| Editor **⚡ From Signal K** (`mdl.js suggest/generate/groupsOf/defaultGroups`, `app.js openGenerate()`): pages and widgets from the server's paths and their meta units | ✅ 2026-12-20: `test.js` (units, labels, groups, skipped paths, grid sizes, adding to a layout without id clashes, the 16/160/128 limits, MDL round trip) and `e2e.py` against signalk-server 2.38.0 with the sample NMEA data: 12 values → Navigation 6, Wind 4, Depth 1, Performance 1; added again to the same layout (`nav2`…), undo, saved and given to the fake `mast` display, which received its pages. ✅ 0.4.3 (2026-12-20) tuned on a real boat's path list (166 paths from the Docker signalk-server 2.31.1: batteries, solar, chargers, tanks, cabin sensors, course, under keel, tide; used locally, not committed): 88 values kept, default groups fill 16 pages with nothing left out (4 per page), a page per battery; `test.js` has a boat-like fixture (housekeeping left out, labels unique, battery page order, default groups within the budget). ✅ On hardware (2026-12-21): "Boat data" generated in the editor from that boat's live data (defaults: portrait, grid, 4 per page; 16 pages, 58 widgets, no compile errors or warnings), saved and assigned to `mast`, the Waveshare kit (firmware 0.4.1, Wi-Fi, 1280×720) on the Docker signalk-server 2.31.1: the server reported the 16 pages with fit exact, and the user saw the Navigation page on the panel, looking right. Only the first page was looked at; swiping through the others was not reported |
| Editor **⇪ KIP / SKip** import (`mdl.js kipInfo/importKip`, `app.js openImport()`, `docs/schemas/kip-import.schema.json`): KIP (config version 11–12) and SKip (13+) dashboards → pages, from a downloaded file or `applicationData/{global,user}/{kip,skip}/11` | ✅ 2026-12-20: `test.js` (sample `examples/kip-config.json` written from the KIP `2a9f586` and SKip `df5a4f3` sources: every widget kind, KIP's 24×24 grid → free positions below the indicator, groups, switch panel → toggle/press-release buttons and LED, units and their notes, scales in the shown unit (KIP) or SI (SKip ≥ 22), grid/stack, into a layout, the 32/16/160/128 limits, refused and hostile input, MDL round trip); `validate.py` (the sample against the schema, its import against the layout schema); `e2e.py` against signalk-server 2.38.0, Chrome 159: the server's applicationData answers given by the test (shapes from the 2.38.0 source; security is off, where the server has no applicationData and the editor no longer asks), import as a new layout with live values, a file added as a grid page, undo, a non-KIP file refused, saved; `figures.sh` renders the imported pages with the firmware UI (`docs/pages/kip/`). ❌ Not tried: a server with security on, real KIP or SKip configurations from a boat, a hardware display |
| Firmware UI (`ui.c`), layout model (`layout.c`), touch descriptor parser (`hid_touch_desc.c`) | ✅ Compiled on the PC with real LVGL 9.6 in a host simulator (`host-test/sim`). Covers swipes, taps, sliders, press and release, commands, all 4 rotations, and touch mapping through `lv_draw_sw_rotate`. Full-circle dials with numbers (2026-12-21): the last number is hidden, so 360 no longer covers 0 (scenario "full-circle dial", a compass and a −180…180 dial compared with the same dial stopped one tick short; fails without the fix); the three firmware profiles build with ESP-IDF v5.5.6 locally, 0 warnings, and the macOS arm64 player builds. Not yet seen on a board or in a player window |
| Drawn widgets (`widgets.c`: wind, compass, heel, horizon, position, clock, graph, select, timer, battery, alert; `zones`, `minmax`, `minutes`, `vertical`; firmware, players and plugin 0.5.0, released in v0.5.0) | ✅ 2026-12-22: `test_layout.c` (ASan/UBSan), simulator scenarios "instruments: …", `test.js`, `validate.py`, `e2e.py` and `e2e_remote.py` against signalk-server 2.38.0. The three firmware profiles build in fresh dirs with ESP-IDF v5.5.6, 0 warnings (0x1c3b30, 0x200310, 0x207470 bytes: 56, 50, 49 % free). Every player target builds with 0 warnings in our sources; `players/common/test/instruments.sh` passes on macOS arm64, macOS Intel (Rosetta), Linux arm64 and x86_64, the Pi build (Docker) and Windows (Wine); the Pi Lite builds only compiled (arm64 `--help`). ✅ Olimex + C6: a temporary build (not committed: fixed test server and id, `lv_snapshot` sent over HTTP) with `examples/instruments.mdl` and `test-e2e/boat.js`: all five pages and the night palette checked on the framebuffer copies, no resets, LVGL 56–66 % idle on the Wind and Trim pages, 2.5 KB of its stack never used. Then the normal 0.5.0 build, app flashed over 0.4.4 (NVS kept): Wi-Fi 11.6 s, Signal K 13.2 s, `new layout: 16 pages, 80 widgets, 80 paths` from the Docker server, no resets in the 45 s log. ❌ Not tried: the select and timer buttons touched on a board, the picture on the panel itself, the Waveshare kit, real boat data |
| Autopilot controls (`autopilot` widget: `widgets.c draw_pilot()/wgt_pilot_press()`, `layout.c layout_pilot()`, `index.js handlePilot()/pilotCommand()`; 0.5.0, released in v0.5.0) | ✅ 2026-12-22: `test_layout.c`, `test_keynav.c` and the others (ASan/UBSan), `test.js`, `validate.py`, simulator scenario "autopilot", `e2e.py` and `e2e_remote.py` against signalk-server 2.38.0 with `test-e2e/fake-pilot`. The three firmware profiles build with ESP-IDF v5.5.6, 0 warnings (0x1c4e60, 0x201640, 0x2087a0 bytes). Every player target builds with 0 warnings in our sources and `instruments.sh` passes on macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64, the Pi build (Docker) and Windows (Wine); Pi Lite arm64 only `--help`, armhf only built. ✅ `@signalk/signalk-autopilot` 2.6.0 with its **emulator**, through the v2 API: standby, auto, wind, ±, and "Unsupported" shown for a tack. ✅ Olimex + C6: a temporary build (not committed: fixed test server, key presses from a script, framebuffer copies over HTTP) against that emulator: CONFIRM, engaged, refused tack, correction, STANDBY, no resets; then the normal build flashed back. ❌ Not tried: a real autopilot, a finger on the board's buttons, the v1 PUT fallback against a real plugin (unit tests only), a server with security on |
| Layout mutex taken twice (`ui.c widget_event_cb`) | ✅ Fixed 2026-12-22: LVGL sends size events to touch widgets from `lv_obj_update_layout()` inside `refresh()`, which holds the mutex; the callback took it again and the display stopped for good. Found on the macOS player; the 0.4.4 code fails the same way in the stricter simulator (its stub mutex now fails the run when taken twice) |
| `sk_client.c`, `net.c`, `touch.c`, `main.c` | ✅ Compiled and linked with ESP-IDF v5.5.7 in CI for both profiles, 0 warnings (2026-12-19), including the route-loss reconnect and `pingpong_timeout_sec`. Never run. ⚠️ CI builds with an empty Wi-Fi SSID, so the compiler drops the rest of `net.c wifi_start()` after the SSID check: that code is compiled but its `esp_wifi_*` calls are not linked. |
| Hostile values (NaN, Infinity, 1e20 on an angle path) | ✅ `test_layout.c` and `test.js`: show `--` or a wrapped angle, no hang (fixed 2026-12-19) |
| `ui.c refresh()` with a new layout arriving during a page change | ✅ Simulator scenario; the simulator now builds LVGL with `LV_CHECK_ARG_ASSERT_ON_FAIL`, so any NULL object handed to LVGL fails the run |
| Page indicator after a rebuild (night switch, new layout) | ✅ Simulator scenario: the indicator shows the new page title at once (it used to lag up to 1 s; fixed 2026-12-19) |
| Layout JSON against `docs/schemas/layout-v2.schema.json` | ✅ `docs/schemas/validate.py` (both examples and `host-test/example_layout.json`) |
| CI workflow (`.github/workflows/ci.yml`) | ✅ Runs on GitHub; every job passed on PR #1 (2026-12-19). An e2e flake there (`bounding_box()` read during a redraw) was fixed by waiting for the element. ✅ 2026-12-21, `main` at `75aa837`: all 12 jobs passed on GitHub (run 50898039829; Release skipped, no tag). The run before it (50882262115, `a9db799`) shows as failed only because "Players, macOS (macos-arm64)" got no runner (GitHub capacity) and was cancelled after 15 min in the queue: re-run the job. ✅ Again on `main` at `ba8ceba` (docs only since `75aa837`; 2026-12-21): all 12 jobs passed at the first attempt (run 50919416139; Release skipped, no tag). ✅ Also on 2026-12-21, every job run by hand on this Mac (macOS arm64) from `75aa837`, nothing changed: `test.js` on Node 20 and 22 (`node:*-slim` in Docker) and 26, `validate.py`; the host C tests with `-Wall -Wextra -Werror`, `run.sh test`, `figures.sh` (figures identical to the committed ones); `e2e.py` and `e2e_remote.py` against signalk-server 2.38.0 (port 3300, Chrome); the three firmware profiles with ESP-IDF v5.5.6 in fresh build dirs, 0 warnings (0x1b7ca0, 0x1f45e0 and 0x1fc3a0 bytes: 57, 51 and 50 % free); players with clean builds, 0 warnings in our sources: macOS arm64 and Intel (smoke, package, `codesign --verify`; Intel under Rosetta), Linux arm64 and x86_64 in Docker (x86_64 emulated; player unit tests, Linux, Pi Lite and Pi builds, smoke, x86_64 also against the server: layout 4 pages, 19 widgets, 16 paths), Pi Lite armhf cross-compiled (ARM EABI5, `--help` under `qemu-arm`), Windows with MinGW in Docker (built and packaged, **not run**: no Windows or Wine here); every player package built. Not run by hand: the Release job ✅ 2026-12-24: the macOS arm64, Intel (Rosetta) and iOS jobs on our own Mac (runner `displaysk-mac`, variable `MAC_RUNNER`, docs/reproducibility.md §3.7): manual run 51567378699 on the branch `mac-runner` at `2b5da04`, every job passed, those three in 7.5 min one after the other. Not tried there: a push to `main`, a release tag |
| Full firmware build (`idf.py build`) for both profiles | ✅ CI, `espressif/idf:release-v5.5` (ESP-IDF v5.5.7), 0 warnings. App image 0x195aa0 bytes (Olimex) and 0x1d6640 bytes (Waveshare); 60 % and 54 % of the 4 MB partition free. A required check since 2026-12-19. |
| Waveshare kit (ESP32-P4 **v1.3**, built with `-DMAST_CHIP_REV=v1`) + MIPI-HDMI + 10.1" panel | ✅ Bring-up 2026-12-19 with serial logs: boot, HDMI 1280×720 (LT8912B at **100 kHz** I2C), PSRAM 32 MB, USB touch (ILITEK `222a:0001`, multi-touch after the feature reads), 3 s hold → settings, Wi-Fi scan + join + reconnect after a restart via the C6 (**factory slave firmware, version 0.0.0**). ✅ Retested 2026-12-20 with `main` at 8aa15db (route-change reconnect, USB keyboard/mouse code): boot, HDMI 1280×720, C6 over SDIO, Wi-Fi joined at 13.0 s, Signal K (saved server + stored token) at 15.2 s, plugin layout (4 pages, 19 widgets, 16 paths), then 60 s with no errors or resets. ✅ Again with `main` at 5a38360 (keyboard-only UI, C6-restart Wi-Fi recovery), 0 build warnings: same boot timings (Wi-Fi 13.0 s, Signal K 15.2 s, plugin layout), ILITEK touch enumerated with its feature reads, no spurious "co-processor restarted" at boot over SDIO (the P4's own GPIO54 reset of the C6 counts as the first boot), 60 s with no errors or resets. Same build, user at the panel: swipes through the pages, taps on widgets, Settings opened by a tap on the page title and turned portrait/landscape and back, all OK, no errors in the log. C6 reset alone while the P4 runs (temporary test build pulling GPIO54, the C6 EN line, low for 20 ms; not committed), 4 times: over **SDIO** ESP-Hosted cannot recover the link (`sdio_write_task: Failed to send data`, `Unrecoverable host sdio state`) and restarts the P4 (`CONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE`, on by default), so `net.c`'s C6-restart handler never runs here. The display came back every time: Signal K over Ethernet ~7.0 s after the restart, Wi-Fi ~10.9 s; screen blank for those seconds. Unlike the Olimex + C6 over SPI, where Wi-Fi restarts without a reboot. ✅ C6 slave updated over SDIO (2026-12-20; temporary test build of `main`, not committed, carrying the ESP-Hosted 2.13.1 SDIO slave and calling `esp_hosted_slave_ota_begin/write/end`): the factory slave did not answer the version request (`Response not received … Req_GetCoprocessorFwVersion`), took the 1,238,336-byte image in 12.9 s, OTA end OK, and booted it by itself (no activate call before 2.6). Afterwards: C6 reports 2.13.1, no version-mismatch or transport-size warnings, Wi-Fi IP 8.4 s after boot (was ~11–13 s), Signal K over Ethernet 7.1 s; saved Wi-Fi, server and token kept |
| Settings screen (`settings_ui.c`) | ✅ Simulator scenarios (tap on the page title, or a hold on the page with `indicator=off`; scan, join, wrong password, hidden network, forget, idle close, landscape, access denied) and on the board; opening it with a tap on the page title or on the red "NO SIGNAL K" warning confirmed on the Waveshare kit (2026-12-20). The 3 s hold with `indicator=off` is tested only in the simulator |
| Keyboard-only use (`ui.c ui_key()`, `settings_ui.c settings_ui_key()`, `keynav.c`, F2 in `hid_boot.c`): pages by arrows, F2 → Settings, focus frame on active widgets (Enter/Space click, slider by keys, Esc), Settings by arrows/Enter/Space/Esc; Settings-only Portrait/Landscape button | ✅ `host-test/test_keynav.c`, `test_hid_boot.c` (F2), two simulator scenarios ("keyboard only: …"), including a page shown wrong after two page changes within one slide (fixed 2026-12-20 in `ui.c refresh()`). Both profiles build with ESP-IDF v5.5.6 locally, 0 warnings (2026-12-20). ✅ On the Olimex + C6 (2026-12-20) with a Rapoo `24ae:1006` keyboard, touch unused: arrows and Page Up/Down page (a quick → ← lands on the page the title names), Enter frames NAV, Space toggles it, CABIN slider by keys (Esc restores, Enter keeps), SAIL goto ends focus mode, Esc leaves; F2 opens and closes Settings, arrows/Tab/Enter/Space/Esc there, Server view by keys, Portrait/Landscape toggled and the pages' orientation (and touch mapping) back on close. Serial log: no errors or restarts, Signal K connected throughout. ✅ Retested on merged `main` (`ab078c0`, with the Ethernet and C6-restart changes; 2026-12-20): pages, focus frame, button, slider, Esc, F2, Settings frame and Portrait/Landscape all worked by keys; no errors or restarts. ✅ On the Waveshare kit (`main` at 5a38360, 2026-12-20), Rapoo `24ae:1006` receiver in the only USB-A port, touch panel unplugged: receiver found as mouse + keyboard (its media-key interface ignored); pages by arrows and Page Up/Down, focus frame, button, CABIN slider (Esc restores, Enter keeps), Esc, F2, Settings by keys and Portrait/Landscape with the pages' orientation back on close, all worked; serial log: no errors or restarts |
| Signal K device access request (`sk_access.c`, `sk_client.c`) | ✅ `host-test/test_access.c` (signalk-server 2.38 reply shapes, hostile tokens) and once on the board against signalk-server **2.31.1** in Docker with security on: request, admin approval, token in NVS used after a restart |
| Signal K server set by hand on the Settings screen (`sk_url.c`, `settings_ui.c`, `sk_client.c`; NVS key `sk_server`; priority screen > menuconfig > mDNS) | ✅ `host-test/test_url.c` (forms, bad ports, long hosts), simulator scenario (bad scheme, bad port, `ws://` and `wss://` URLs saved, Automatic), both profiles build with ESP-IDF v5.5.6 locally, 0 warnings (2026-12-19). ✅ On the Waveshare kit (2026-12-19): `192.168.1.113:3000` typed on the screen, the display reconnected in under 1 s with the stored token and re-subscribed its 16 paths; after a restart it went straight to the saved server (no mDNS). Automatic goes back to mDNS on the board (2026-12-20: `Signal K server: back to automatic (mDNS)`; mDNS then found nothing, as expected with the server in Docker Desktop) |
| TLS to the Signal K server (`wss://`, `https://`; `sk_tls.c`, `sk_pin.c`, `sk_client.c`, `sk_url.c`, `settings_ui.c`; players: `shim_conn.c` with mbedTLS 3.6.8; [docs/tls.md](docs/tls.md)): the server's certificate is pinned on first use, a changed one is refused until **Trust new certificate** | ✅ 2026-12-23: `test_pin.c`, `test_url.c` and the other host tests (ASan/UBSan), simulator scenario "TLS: a changed certificate…". The three firmware profiles build with ESP-IDF v5.5 locally, 0 warnings (0x1c5df0, 0x2025b0, 0x20a340 bytes: about 4 KB more than 0.5.0; 56, 50, 49 % free). Every player target builds with 0 warnings in our sources. `players/common/test/tls.js` against signalk-server 2.38.0 with SSL (self-signed) and security on passes on macOS arm64 and Intel (Rosetta): first use, access request and approval over https, layout over wss, restart, changed certificate refused then trusted by keyboard, hint for a `ws://` address. `smoke.sh` over `wss://` and `ws://` (security off): macOS arm64, Linux arm64 and x86_64, the Pi build (Docker), Windows (Wine); macOS Intel `ws://`. Pi Lite arm64 only `--help`, armhf `--help` under `qemu-arm`. mDNS choice (`mdns.py`, Linux arm64 in Docker): TLS wins, a pinned display is never moved to `ws://`. ✅ Olimex + C6 over Wi-Fi (same day, serial log only; a temporary build, not committed: test commands over USB and its own NVS namespace) against signalk-server 2.38.0 with SSL and security on: first certificate saved, access request and approval over https, layout over wss, a splash PNG downloaded over https and shown at the next start, restart with the saved certificate and token, changed certificate refused (also after a restart, no `sk: connected`) then trusted through `sk_client_trust_cert()`, hint for the `ws://` address; no crash. Reconnect about 0.2 s after the retry starts; internal heap never below 238 KB free, about 35 KB of PSRAM taken by the connection; never used of the stacks: `sk_tx` 7.0 KB, splash 5.5 KB, WebSocket 5.2 KB. Then the normal build of the PR with the board's own settings: `ws://` to the Docker signalk-server 2.31.1, 16 pages, 79 widgets, 84 paths. The board was put back to its earlier firmware. ❌ Not tried: **Trust new certificate** pressed on a board's screen, the picture on the panel, the Waveshare kit, Ethernet, long runs, a TLS server found by mDNS on a real network |
| A stored token the server refuses (401: device deleted in the admin, or token expired; `sk_client.c ws_event()`): dropped, access asked for again | ✅ 2026-12-23. Cause, read in esp_websocket_client 1.9.0 and ESP-IDF v5.5.6: the component never sets `WEBSOCKET_ERROR_TYPE_HANDSHAKE`, which the firmware waited for, so a board kept retrying with the dead token (NO SIGNAL K). Now the 401 status alone decides. The player shim (`shim_ws.c`) reports errors as the component does (error type of the failure before, last HTTP status kept); with it, the old condition fails `players/common/test/tls.js`. The fixed code passes it on macOS arm64 and Intel (Rosetta) against signalk-server 2.38.0: device deleted, new request, approved, new token writes, and a server away for a few seconds does not lose the token. Host C tests, simulator and `smoke.sh` pass; the three firmware profiles build with ESP-IDF v5.5.6, the macOS, Linux arm64 and Windows players too, 0 warnings. ✅ Olimex + C6 over Wi-Fi (same day, serial log only; the normal build of the PR, temporary NVS settings) against signalk-server 2.38.0 with security on, `ws://`: the firmware already on it (`v0.4.4-9`) repeated the 401 every 3 s (5 in the log) and never asked; the fixed one dropped the token at the first 401, both at boot and after a server restart, asked, was approved (token stored 3 s later) and wrote with the new token; a server away for ~8 s did not lose it; no resets. Board then restored from a flash backup. ❌ Not tried: the message on the panel, the Waveshare kit, a token that expires (only a deleted device), over `wss://` on a board |
| Demo data from `wss://demo.signalk.org/signalk/v1/stream` (a Signal K data connection on the server, README §1) | ✅ signalk-server 2.31.1 in Docker (2026-12-19): connection open, data in the Data Browser |
| Olimex ESP32-P4-PC (v1.3) + ESP32-C6-DevKit-Lipo on UEXT (`olimex_p4_pc_c6`, ESP-Hosted 2.13.1 SPI slave + `c6_host_reset.c` on the C6, 10 MHz) | ✅ 2026-12-20, serial logs of both boards: HDMI 1280×720; on a reset of the P4 alone it restarts the C6 over UEXT pin 4 and the link is up ~0.8 s later (`Identified slave [esp32c6]`, Wi-Fi station started), 4 out of 4 resets. ✅ Same day: USB touch (ILITEK `222a:0001`, taps and swipes) behind the FE1.1s hub with the host at full speed (`MAST_USB_FULL_SPEED`); a Rapoo `24ae:1006` keyboard + mouse receiver (cursor, clicks, drags; typing in Settings); Wi-Fi joined on screen (password typed on the USB keyboard, IP by DHCP); Signal K over Wi-Fi (server typed in Settings, signalk-server 2.31.1 in Docker, stored token, data on screen); after a restart Wi-Fi up at 9.5 s and Signal K at 11.1 s; a cold power-up of both boards (all power removed) came back with data. ✅ Ethernet (IP101, 2026-12-20): link up 4.5 s after boot, DHCP at 5.5 s, Signal K connected over Ethernet at 6.1 s (before Wi-Fi). Cable pulled: `network route changed (now wifi)`, reconnected and re-subscribed over Wi-Fi in ~80 ms. Cable plugged back: `network route changed (now ethernet)` 1 s after the link came up (DHCP), reconnected 0.55 s later. Data kept flowing both ways. C6 restarted alone while the P4 runs (reset from its USB-serial chip, 4 times, Wi-Fi the only link): `wifi co-processor restarted: starting Wi-Fi again`, Wi-Fi IP ~2 s and Signal K ~3.3 s after the C6 boot (before the fix the P4 never restarted Wi-Fi and stayed on NO SIGNAL K). ✅ Firmware 0.4.4 (2026-12-21, `main` at 3b1ac16, `v0.4.4-3-g3b1ac16`, fresh build dir with ESP-IDF v5.5.6, 0 warnings), full `idf.py flash` over v0.3.0 (new partition table with `splash`; NVS kept: Wi-Fi and token still used): HDMI 1280×720 at 1.8 s, C6 identified at 9.3 s, Wi-Fi IP 11.6 s, Signal K 13.2 s (the first attempt, before Wi-Fi was up, failed and was retried), `new layout: 16 pages, 80 widgets, 80 paths`, then no errors or restarts to the end of the 25 s log. Touch panel unplugged, no Ethernet link in the log; the HDMI picture was not looked at. ❌ Not yet: a real Wi-Fi drop at the access point (the router test switched off a band the 2.4 GHz-only C6 wasn't using) |
| Ethernet on the Waveshare kit (IP101GRI, PHY address found by scanning) | ✅ 2026-12-20, `main` at 5a38360: cable plugged in with Wi-Fi carrying Signal K: link up, DHCP 4.5 s later (192.168.1.75), `network route changed (now ethernet)`, reconnected and re-subscribed 16 paths in 45 ms. Boot with the cable in (same build): link 4.6 s, DHCP 5.6 s, Signal K over Ethernet at 7.05 s, before Wi-Fi (11.0 s). Cable pulled and plugged back twice: `ethernet link down` → `network route changed (now wifi)`, re-subscribed over Wi-Fi in 80 ms and 460 ms; on return the link came up, DHCP 1.0 s later, `network route changed (now ethernet)`, re-subscribed 0.32 s and 0.51 s after the IP. No errors besides the dropped socket. Ethernet with **no Wi-Fi** (saved network removed with Settings → Forget, empty built-in SSID; `wifi: no network set`): boot with the cable in, Signal K over Ethernet at 7.06 s. Cable pulled while connected: NO SIGNAL K, reconnect tried every 3 s with no crash; cable back: DHCP 1.0 s after the link, Signal K 0.28 s after the IP. Cable pulled 1 s after boot, before Signal K connected: retries until the cable returned, Signal K 2.8 s after the IP (it waits for the next 3 s retry; with no route change there is no immediate reconnect) |
| Plugin-driven layout on hardware (plugin 0.3.0, packaged before the DisplaySK rename as `signalk-mast-display`, installed from a local package in the Docker signalk-server 2.31.1, security on) | ✅ Waveshare kit 2026-12-19: announce accepted, `new layout: 4 pages, 19 widgets, 16 paths`, 16 paths subscribed, the plugin's pages on screen |
| Players (`players/`), macOS arm64 (this Mac, 2026-12-20) | ✅ Built with Apple clang, 0 warnings in our sources; run against signalk-server **2.38.2** in Docker (security off, sample NMEA): connect, `new layout: 4 pages, 19 widgets, 16 paths`, live values; scripted (`--test-stdin`, SDL dummy driver): swipe to page 2, tap on the title → Settings, F2 → Settings, arrows frame Server (Wi-Fi list hidden, "set in the operating system", "player setting"), Esc, Right → page 3; `turn-window` opens a 720×1280 view for a portrait layout. Real window on screen not exercised by hand. The firmware with the `settings_ui.c` change (`NET_WIFI_SYSTEM`, frame on Server when there is no Wi-Fi list) builds for both profiles with ESP-IDF v5.5.6 locally, 0 warnings; a simulator scenario covers it |
| Players: macOS Intel, Windows, Linux | ✅ macOS x86_64 `.app` built (SDL linked in, no non-system dylibs) and run under **Rosetta**: layout + snapshot. Windows `.exe` cross-built with MinGW-w64 (static) and run under **Wine 8**: connected, layout, Settings. Linux arm64 built in Debian bookworm (Docker) with SDL, DRM and fbdev, 0 warnings: SDL dummy run gets the layout; DRM with no screen retries every 5 s; Settings Wi-Fi scan / wrong password / join / Forget through a fake `nmcli`. `players/common/test/run.sh --docker` passes. ❌ Not tested: any real Windows PC or Intel Mac (a real Raspberry Pi: next row); DRM/KMS, fbdev, evdev touch/keyboard, DRM leases and mirror at run time (the Docker VM has no vkms, fbdev or uinput); systemd service |
| Player on a real Raspberry Pi 3 B+ (Raspberry Pi OS trixie 64-bit, labwc desktop, 800×480 DSI display with ft5x06 touch; the `raspberry-pi` arm64 build, SDL, installed in the user's home without `sudo`) | ✅ 2026-12-23, over Wi-Fi against the Docker signalk-server 2.31.1 with security on, `ws://`, checked with screenshots taken on the Pi (`grim`) and the log. 0.5.0 (`main` at 2b5adbd): access requested and approved, stored token used after a reboot, started by itself with the desktop, `new layout: 4 pages, 19 widgets, 16 paths`, live values, Settings (F2 from a script) with the Wi-Fi list from NetworkManager, about 10 % CPU; a killed player came back through `lwrespawn`. `size = 1280x720` scaled by SDL: at 800x480 Settings and the 1280×720 layouts are cropped. Then the 0.5.1 build of the tag: restarted, stored token, layout and live values. ❌ Not tried: touch, a Wi-Fi join, TLS, a reboot with 0.5.1, the console (DRM) player, a Pi 4/5, long runs. The Pi reported undervoltage throughout |
| Player with SDL on the console, no desktop (`SDL_VIDEODRIVER=kmsdrm`), and its touch (`backend_sdl.c finger_event()`) | ✅ 2026-12-23, the same Pi 3 B+: systemd service, starts at boot, stored token, layout 4 pages, 19 widgets, 16 paths; boot 43.9 s and 221 MB used (desktop 52.9 s, 377 MB). 0.5.1 ignored touch: SDL 2.32.4 reads the touchscreen itself there, names no window and so makes no mouse events. Fixed after 0.5.1: the same window-less touch, pushed through SDL (dummy driver, Linux arm64), opens Settings with the fix and does nothing with 0.5.1; touch confirmed by the user on the display. SDL players built with 0 warnings in our sources; `smoke.sh` without a server passes on macOS arm64 and Intel, Linux arm64 and x86_64 and the Pi build (Docker), `run.sh --docker` too; Windows only built. ❌ Not tried: mirror mode with touch, a USB keyboard on this console |
| Every player target with the current firmware (2026-12-23, `main` at `2b5adbd`, after the TLS and 401 changes) | ✅ All eight builds (macOS arm64 and Intel, Linux arm64 and x86_64, Pi, Pi Lite arm64 and armhf, Windows): our sources recompiled, 0 warnings. Against signalk-server 2.38.0, one server per target, mDNS off: `smoke.sh` over `ws://` and `instruments.sh` pass on macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64, the Pi build (Docker) and Windows (Wine); `smoke.sh` over `wss://` on Linux x86_64, the Pi build and Windows; `tls.js` (security on) on macOS arm64 and Intel, Linux arm64 and the Pi build (Docker, the first time on Linux arm64); `mdns.py` on Linux arm64; `run.sh --docker`. Pi Lite arm64 and armhf (`qemu-arm`) only `--help`. Host C tests, simulator, `test.js`, `validate.py` pass; `figures.sh` changes no figure; new player screenshots differ from the committed ones only in live values and the server's port. GitHub CI on that commit (run 51298031999): every job passed except "Players, macOS (macos-arm64)", which got no runner (GitHub capacity) and was cancelled after 15 min; that build is the one checked here. ❌ Not tried: `tls.js` on Windows, a real Raspberry Pi |
| The Qt application (`players/qt`): one C++ source for macOS arm64 and Intel, Linux, Windows, Android, iOS and iPadOS, in place of the SDL desktop players (firmware 0.5.1 sources, `firmware/main` unchanged) | ✅ 2026-12-23, on this Mac (macOS arm64), signalk-server 2.38.0, 0 warnings in our sources: headless `smoke.sh` with a server, `instruments.sh` and `tls.js` on macOS arm64 and Intel (Rosetta), Linux arm64 and x86_64 (Docker, Qt 6.4.2); `mdns.py`, a full-screen X11 window under Xvfb and the fake-`nmcli` Wi-Fi flow on Linux arm64; `smoke.sh` over `ws://` and `wss://` and `instruments.sh` on Windows (Fedora MinGW build, Wine 8). Android (debug APK, emulator, Android 15 arm64): `smoke-android.sh`, then taps, swipes, Settings by a tap on the title, Back, rotation, background and return, checked on screen copies. Found there and fixed: a tap shorter than LVGL's 33 ms read period was lost (`panel.cpp` queues the pointer now), and Qt's Android window kept parts of older frames after partial updates (whole-window updates there now). iPhone 16 Pro and iPad Pro 11" simulators (iOS 18.4): `smoke-ios.sh`, screens looked at (on the iPad the picture starts 24 pt lower, clear of the system's window dots); these runs came before the tap fix, the simulator app was only rebuilt after it. Unsigned device `.ipa` and release `.apk` built, not installed. The Pi builds, still C, after the shared core was split (`common/core.cmake`): 0 warnings; `smoke.sh` over `wss://` and `instruments.sh` on the Pi build (Docker), Pi Lite arm64 only `--help`, armhf only built; `run.sh --docker` passes. ✅ GitHub CI on the branch `qt-players` at `18bbd8a` (run 51448917455): every job passed (macos-arm64 at the second attempt: no runner at the first); Android smoke test in an Android 14 x86_64 emulator, iOS in iPhone and iPad simulators (iOS 18), Windows on a real runner without MSYS2 in the PATH; all without a server. On the slow runner the iPhone `screen.png` was taken after the app had quit; its own snapshots are right. ❌ Not tried: a real window by hand on macOS, Windows or Linux (Wayland included), two monitors, a real Windows PC, phone or tablet; on iOS touch, rotation, background and return; mDNS on macOS/iOS/Android, TLS on Android and iOS; iOS 26 or later (Qt 6.8 has no arm64 simulator libraries, and iOS 26 simulators refuse x86_64 apps); `tls.js` on Windows |
| Players in CI and releases (v0.4.0, 2026-12-20) | ✅ Every push: Linux x86_64 and arm64 in `debian:bookworm` (glibc 2.36, runs on Pi OS bookworm), Windows (MSYS2 UCRT64, real runner), macOS arm64 and Intel (real runners); 0 warnings in `players/` and `firmware/`; `smoke.sh` on each, on Linux x86_64 against signalk-server 2.38.0 with the plugin (layout must arrive). 32-bit Pi Lite (armhf) cross-compiled in Debian bookworm, ARM EABI5, started under `qemu-arm` (CI, and by hand: `--help`, DRM back-end retrying with no screen). `docs/players/*.png` from real builds (macOS arm64; Linux arm64 with the fake `nmcli`) against signalk-server 2.38.2. Fixed: `docker-build.sh` dropped the first CMake option (the board name) |
| Release **v0.4.0** (tag on `eb221ee`, 2026-12-20) | ✅ Every CI job passed on the tag run (run 50669298314), and the release job published 13 assets: `displaysk-editor-0.4.0.tgz`, `displaysk-remote-0.2.0.tgz`, `firmware-olimex_p4_pc.zip`, `firmware-olimex_p4_pc_c6.zip`, `firmware-waveshare_p4_module_devkit.zip`, and the players `linux-x86_64`, `linux-arm64`, `raspberry-pi-arm64`, `raspberry-pi-lite-arm64`, `raspberry-pi-lite-armhf` (tar.gz), `windows-x86_64`, `macos-arm64`, `macos-intel` (zip). Downloaded and checked: the armhf package unpacks to `raspberry-pi-lite/` + `common/` and its binary is ARM EABI5 and starts under `qemu-arm` as `raspberry-pi-lite`; the macOS arm64 app's signature verifies and `smoke.sh` passes on it; the C6 firmware zip has the app, bootloader, partition table and `flasher_args.json`; the editor package is version 0.4.0. Release notes written by hand (upgrade from `signalk-mast-display`, tested / not tested). Versions: plugin 0.4.0, remote 0.2.0, firmware and players 0.4.0 (`FW_VERSION`, `PLAYER_VERSION`) |
| Release **v0.4.1** (tag on `c0e93ac`, 2026-12-20) | ✅ Every CI job passed on the tag run (run 50681655836) and the release job published the same 13 assets as v0.4.0, with `displaysk-editor-0.4.1.tgz` (remote still 0.2.0). Downloaded and checked: the editor package is 0.4.1 and has the rename; the macOS arm64 app's signature verifies and it starts (`--help`) with 0.4.1 inside; the armhf Pi Lite binary is ARM 32-bit with 0.4.1; the Waveshare firmware zip has the app (0.4.1), bootloader, partition table and `flasher_args.json`. Release notes written by hand (display id, upgrade from v0.4.0, tested / not tested). Versions: plugin 0.4.1, remote 0.2.0, firmware and players 0.4.1 |
| Release **v0.4.2** (tag on `d614236`, 2026-12-20) | ✅ Every CI job passed on the tag run (run 50683712039) and the release job published the same 13 assets with `displaysk-editor-0.4.2.tgz` (downloaded: version 0.4.2, contains `MDL.generate` and the From Signal K dialog). Only the editor changed: firmware and players stay 0.4.1, remote 0.2.0. Release notes written by hand |
| Release **v0.4.3** (tag on `a99f2a6`, merge of #19, 2026-12-20) | ✅ Every CI job passed on the tag run (run 50687075604), 13 assets; `displaysk-editor-0.4.3.tgz` downloaded (version 0.4.3, contains `MDL.defaultGroups`). Installed on the Docker signalk-server 2.31.1 (security on, admin login in the editor): plugin running, `mast` online, From Signal K on that boat's live data: 81 values, default groups → 16 pages, 59 widgets, nothing left out (dialog cancelled, nothing generated). Only the editor changed: firmware and players 0.4.1, remote 0.2.0. Release notes written by hand |
| Release **v0.4.4** (tag on `37bb658`, 2026-12-21) | ✅ Every CI job passed on the tag run (run 50871878079), 13 assets. Downloaded and checked: `displaysk-editor-0.4.4.tgz` (version 0.4.4, has `importKip` and the splash routes); the macOS arm64 app's signature verifies, `--help` works, 0.4.4 inside; the armhf Pi Lite binary is ARM 32-bit with 0.4.4; the Waveshare firmware zip has the app (0.4.4), bootloader, a partition table with `splash`, and `flasher_args.json`. Before tagging: host C tests, `run.sh test` (via `figures.sh`), `node test.js`, `validate.py`, macOS arm64 and Linux arm64 players built with 0 warnings, `smoke.sh` on macOS arm64 against signalk-server 2.38.0; Settings figures and player screenshots regenerated with 0.4.4. Firmware, players and plugin 0.4.4 (splash screen, KIP/SKip import, full-circle dial labels); remote 0.2.0. Release notes written by hand (full flash needed for the `splash` partition). Flashed on the Olimex + C6 on 2026-12-21 (a local build of `main` at 3b1ac16, not the release zip; see its row) |
| Release **v0.5.0** (tag on `22c9e22`, 2026-12-22) | ✅ Every CI job passed on the tag run (run 50989956760), 13 assets. Downloaded and checked: `displaysk-editor-0.5.0.tgz` (version 0.5.0, has the autopilot code); the macOS arm64 app's signature verifies, `--help` works, `smoke.sh` passes without a server, 0.5.0 inside; the armhf Pi Lite binary is ARM 32-bit with 0.5.0 (not started); the Waveshare firmware zip has the app (0.5.0), bootloader, a partition table with `splash`, and `flasher_args.json`. Firmware, players and plugin 0.5.0 (drawn widgets, autopilot controls, dial range fix); remote 0.2.0. Flash layout unchanged since v0.4.4. Release notes written by hand. The release zips were not flashed on a board |
| Release **v0.5.1** (tag on `b9d21bc`, 2026-12-23) | ✅ Every CI job passed on the tag run (run 51369994807, first attempt), 13 assets, all downloaded and checked: `displaysk-editor-0.5.1.tgz` (version 0.5.1, has the Retry fix), remote 0.2.0; all eight player binaries are for the right platform with 0.5.1 inside; the macOS arm64 app's signature verifies and `smoke.sh` passes on it without a server; the armhf Pi Lite binary starts under `qemu-arm` (`--help`); the three firmware zips have the app (0.5.1), bootloader, a partition table with `splash`, and `flasher_args.json`. Before tagging, with 0.5.1: all eight player builds 0 warnings, `smoke.sh` and `instruments.sh` on the six that run headless, `tls.js` on macOS arm64, `test.js`, `validate.py`, simulator, `e2e.py`, `e2e_remote.py`. Firmware, players and plugin 0.5.1 (TLS, refused token, editor Retry); remote 0.2.0. Flash layout unchanged since v0.4.4. Release notes written by hand. ❌ The release zips were not flashed on a board |
| Display id set on the display or renamed from the editor (`sk_url.c sk_url_display_id`, NVS `disp_id` in `sk_client.c`, Settings → Display id view, `displays.<id>.rename` in `index.js`, Rename in `app.js`) | ✅ 2026-12-20: `host-test/test_url.c` (regex, reserved ids, case, length), simulator scenario (its own row and view on the Settings home, next to Server; bad and reserved ids refused, saved, Firmware's; fits in landscape and portrait; firmware version and board under the title), `test.js` (offline / old firmware / taken / reserved refused, settings and scene pages moved, no ghost under the old id, order cleared on the new announce), editor e2e (Rename on a fake display that follows it) and remote e2e against signalk-server 2.38.0. The real `sk_client.c` in the macOS arm64 player against signalk-server 2.38.0: renamed over REST, reconnected as the new id and re-subscribed in ~25 ms, the saved id used after a restart. Every player target (2026-12-20, `main` after the merge): built with 0 warnings in our sources; macOS arm64 and Intel, Windows (Wine), Linux x86_64 and the Raspberry Pi build pass a scripted run (REST Rename, saved id at the next start, Firmware's); the Pi Lite builds (arm64, armhf) read a saved id at start (no screen in Docker, so no Signal K). Both firmware profiles build with ESP-IDF v5.5.6 locally, 0 warnings. ✅ Waveshare kit (2026-12-20, branch at 65609ba, Wi-Fi only, plugin 0.3.0 in Docker): Settings → Display id, `deck` typed at the panel: `display id: mast -> deck (saved on this display)`, reconnected 23 ms later and re-subscribed 16 paths, no errors; after a restart `display id "deck" (saved on this display)` at 1.8 s, Signal K with the stored token at 12.2 s. ✅ Rename from the editor on the same kit: plugin 0.4.0 (this branch, `npm pack`) installed in the Docker signalk-server 2.31.1, security on; after the server restart the display reconnected in ~3 s; Rename `deck` → `helm2` in the Displays tab: `display id: deck -> helm2 (saved on this display)`, reconnected 22 ms later, 16 paths. ✅ Firmware's on the same kit: `display id: helm2 -> mast (firmware's own)`, reconnected 16 ms later; NVS `disp_id` erased |
| Splash screen (`splash.c`, `splash_img.c`, `splash_store.c`, `splash_logo.c`; `splash` partition; `splash` in the layout JSON; editor Displays tab, `index.js` `/splash/<hash>` and `/api/splash`) | ✅ 2026-12-20: `host-test/test_splash.c` (parse, header, hash, format sniffing, hostile values), simulator scenarios (logo centred, closed by the first value / the timeout / a tap / a key, a BMP shrunk to fit, an animated GIF, a damaged image → the logo, timeout 0), `test.js` (config value, upload/download, limits, the device-token route), editor e2e (BMP upload downloaded by a fake display, JPEG → PNG, non-image refused, timeout and background saved, back to the logo) and remote e2e against signalk-server 2.38.0; `validate.py`. All three firmware profiles build with ESP-IDF v5.5 locally, 0 warnings (app 0x1fb600 Waveshare, 0x1f4490 Olimex + C6, 0x1b7b40 Olimex; 50–57 % free). Players: macOS arm64 (smoke with and without a server; a GIF downloaded from signalk-server 2.38.0 and shown at the next start), Linux arm64 in Docker and Windows under Wine (smoke, splash snapshot), 0 warnings in our sources. ✅ Waveshare kit (branch `splash-screen`, Wi-Fi, plugin from this branch in the Docker signalk-server 2.31.1, **security on**): built-in logo at 2.0 s `up to 15000 ms`, closed 50 ms after the first values (12.2 s); a PNG 800×300 and a BMP 640×240 (460 KB, saved 4.6 s after the layout) downloaded with the device token and shown at the next start (`splash: png 800x300`, `bmp 640x240`); with Signal K late the 15 s timeout closed it (15059 ms); image removed on the server → `splash screen saved for the next start: built-in logo`. Rebased on v0.4.1 and flashed again: logo, closed with the first values at 12.4 s. Only the serial log was checked, not the panel. ✅ Olimex + C6 (2026-12-21, serial log only): built-in logo at 2.0 s, closed 33 ms after the plugin layout arrived (13.35 s). Not tested: a custom image on the Olimex boards, a GIF on hardware |
| Case for the Olimex P4-PC + C6 + DCDC6-16-TO5 converter, with a VESA 75/100 plate (`enclosures/olimex-p4-c6/`, CadQuery `case.py` → STL, STEP) | ⚠️ 2026-12-22, on the computer only: no collisions with Olimex's KiCad/STEP models (P4 rev. D, C6 rev. B) nor with a converter modelled from Olimex's dimension drawing (component heights assumed), assembled and along the insertion paths, screws and typical plugs included; STLs watertight; sliced with PrusaSlicer without supports on a 252 × 199 × 150 mm unheated bed with a raft (MakerBot Replicator 5th gen size). ❌ Not printed, not tried with real boards, a MakerBot or its software; the ribbon's fold is not modelled |
| Editor and remote with **security on**, and over **https/wss** (`SECURITY=1`, `TLS=1` in `test-e2e/reset.sh`) | ✅ 2026-12-23, signalk-server 2.38.0, Chrome, fake displays with device tokens: `e2e.py` (admin; KIP configurations read from the server's real applicationData), `e2e_remote.py` (a read/write user) and `e2e_security.py` (nobody, read-only, read/write, admin, device tokens, a bad token; the session ending with unsaved edits; the server's own login page) pass with security on over http/ws and over https/wss (the server's self-signed certificate, accepted by the test browser); `e2e.py` and `e2e_remote.py` still pass with security off. Fixed in `app.js open()`: **Retry** after a login threw away unsaved changes and did not read the server's paths (empty **From Signal K**). In CI on every push since 2026-12-23 (job `e2e-security`, http and https/wss; its steps were first run by hand on macOS). ❌ Not tried: `allow_readonly` on, a reverse proxy, TLS with security off, a phone with the self-signed certificate |
| Displays with security on, plain `ws://` (macOS arm64 player, the real `sk_client.c`; `wss://` has its own row) | ✅ 2026-12-23, signalk-server 2.38.0, before the TLS change: access requested, approved, layout received, stored token used at the next start; token revoked → 401 → asks again; approved read-only → layout and values shown with "READ-ONLY ACCESS". The "APPROVE THIS DISPLAY" text was not seen: the splash screen covered it when the snapshot was taken |
| Other Signal K server versions | ❌ Only 2.38.0 was tested |

Assumptions made from documentation or source reading that still need checking on hardware or a real build:

* **Olimex BSP**: ✅ confirmed on one Waveshare kit (2026-12-19): the BSP drives the MIPI-HDMI module unchanged (I2C on GPIO7/8, LT8912B, 2 DSI lanes, LDO_VO3), but only with I2C at 100 kHz (`# CONFIG_BSP_I2C_FAST_MODE is not set` in the Waveshare profile).
* **ESP-Hosted on IDF 5.5**: ✅ works on the board (host 2.13.1, esp_wifi_remote 1.6.5) with the C6 on its factory slave firmware (reports 0.0.0, logs a version-mismatch warning): scan, join and reconnect work. ✅ The Waveshare kit's C6 was updated to the ESP-Hosted **2.13.1** SDIO slave over SDIO (2026-12-20, README *Wi-Fi co-processor*): the warning is gone. Its DMA mempool must be in PSRAM (`CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM`), or the boot loops. Long runs: ✅ 31 minutes on the Waveshare kit with the 2.13.1 slave, **Wi-Fi the only link** (2026-12-20, cable out, `main` at 6d23d2c): Wi-Fi IP 10.4 s, Signal K 12.2 s, then no errors, reconnects, restarts or RPC timeouts in the serial log and 152 of 152 pings to the Wi-Fi address answered (the planned hour was cut short when another session flashed the kit). Untested: a run of hours, and long runs on the factory slave.
* **Runtime rotation**: `esp_lvgl_port` (the copy inside the Olimex BSP) handles rotation changes at runtime. It reacts to `LV_EVENT_RESOLUTION_CHANGED` and rotates with `lv_draw_sw_rotate`.
* **mDNS**: Signal K announces `_signalk-ws._tcp` (or `_signalk-wss._tcp` when SSL is on; the firmware searches for both and prefers TLS). mDNS can be turned off in the server settings.
* **Ethernet PHY**: the IP101 PHY address on Waveshare is found by scanning (`MAST_ETH_PHY_ADDR=-1`).
* **Chip revision**: Olimex defaults to ESP32-P4 v1.x and Waveshare to v3.x (`-DMAST_CHIP_REV=v1|v3`). The Waveshare kit tested was v1.3, so kits ship with both.

---

## 3. Repository map

```
CLAUDE.md                 this brief
AGENTS.md                 short tool-neutral guide for coding agents (keep in sync with this file)
.github/workflows/ci.yml  CI: unit, host, simulator, schema, figures, e2e (security off; security on over http and https/wss), firmware builds, players (Linux x86_64/arm64, Windows, macOS arm64/Intel, Android emulator, iPhone and iPad simulators), releases (plugin, remote, firmware and player packages from `players/common/package.sh`)
README.md                 user documentation (install, wiring, PoE+, editor, remote, profiles)
MDL.md                    MDL language reference
docs/                     architecture.md, data-flow.md, players.md, tls.md (wss:// and the certificate pin), examples.md, reproducibility.md, schemas/ (JSON Schema + validate.py; player-config.schema.json checks players/**/*.conf; kip-import.schema.json: the KIP/SKip configuration the editor imports)
  display-*.png, pages/   GENERATED by host-test/sim/figures.sh (do not edit)
  players/                GENERATED by players/common/test/screenshots.sh (see docs/reproducibility.md 3.8)
  screenshots/            GENERATED by the e2e tests (see docs/reproducibility.md 3.5)

firmware/
  CMakeLists.txt          board profile selection (MAST_BOARD, MAST_CHIP_REV), pulls the Olimex BSP
  sdkconfig.defaults      common settings (HDMI 1280x720, LVGL, USB hub, mDNS)
  profiles/*.defaults     board and chip-revision settings
  partitions.csv
  coprocessor/            ESP32-C6 ESP-Hosted slave for olimex_p4_pc_c6: prepare_c6_slave.sh, olimex_c6_uext.defaults, c6_host_reset.c
  main/
    main.c                startup: display -> UI -> touch indev -> network -> Signal K -> USB touch
    layout.c/.h           layout model: parses layout JSON v2, unit conversion and formatting, commands, colours
    ui.c/.h               LVGL renderer: screens per page, widgets, swipe and goto, events, rotation; a tap on the page title (or a 3 s hold on the page, with no title, or F2) opens settings; ui_key(): keyboard pages and focus frame
    widgets.c/.h          the drawn widgets (wind, compass, graph, battery…): one LVGL object each, drawn in a callback from a snapshot of its values
    settings_ui.c/.h      on-screen settings: firmware version, network status, Wi-Fi scan and join (keyboard), Signal K server (typed or mDNS), display id, access status; keyboard frame (arrows/Enter/Esc); Portrait/Landscape for Settings only
    keynav.c/.h           pure: arrow-key navigation between rectangles (page widgets, Settings buttons) (host-tested)
    sk_client.c/.h        WebSocket: announce, subscribe, deltas -> model, PUT events and page, server (screen/NVS > menuconfig > mDNS), display id (NVS disp_id > menuconfig; rename), access request + NVS token
    sk_access.c/.h        pure: Signal K device access request body and reply parsing (host-tested)
    sk_url.c/.h           pure: Signal K server address (host:port, ws://..., wss://...) and display id typed on the Settings screen (host-tested)
    sk_pin.c/.h           pure: trust on first use of the server's TLS certificate (host-tested)
    sk_tls.c/.h           mbedTLS verify callback that asks sk_pin, for the WebSocket and HTTP clients
    net.c/.h              Ethernet (IP101 RMII) and Wi-Fi (esp_wifi_remote); Ethernet gets the higher route priority; Wi-Fi scan/set/forget (NVS)
    touch.c/.h            USB host + HID: finds tip switch and X/Y, LVGL pointer indev, fallback tap/long-press; USB mouse (cursor) and keyboard (Settings typing, page keys); full-speed host on the Olimex hub
    hid_boot.c/.h         pure: boot keyboard keys (US), relative mouse from its report descriptor, cursor and rotation (host-tested)
    hid_touch_desc.c/.h   pure HID report descriptor parser (digitizer + mouse, feature reports) + gesture logic + release debounce (host-tested)
    Kconfig.projbuild     all MAST_* options (board, network, Signal K, touch, Ethernet pins)
    idf_component.yml     websocket client, usb_host_hid, mdns, esp_wifi_remote, esp_hosted
    splash.c/.h           splash screen on lv_layer_top at start: image from the splash partition (PNG/BMP/GIF) or the built-in logo; closes on the first Signal K value, the timeout, a tap or a key
    splash_img.c/.h       pure: splash config from the layout JSON, partition header, FNV-1a hash, PNG/BMP/GIF sniffing (host-tested)
    splash_store.c/.h     the `splash` partition (partitions.csv): 4 KB header + image, header written last
    splash_logo.c         GENERATED from splash/displaysk.png by splash/png2c.py (the built-in logo). Do not edit by hand.
    fonts/font_value_*.c  GENERATED digit fonts (lv_font_conv, DejaVu Sans Condensed Bold). Do not edit by hand.

host-test/
  test_layout.c           layout.c tests (needs cJSON; run.sh downloads it)
  test_touch.c            HID descriptor parser + gesture tests
  test_access.c           Signal K access request replies
  test_url.c              Signal K server address parser (sk_url.c)
  test_pin.c              server certificate pin (sk_pin.c)
  test_hid_boot.c         USB keyboard keys, mouse descriptors (real Rapoo receiver), cursor rotation (hid_boot.c)
  test_keynav.c           arrow-key navigation (keynav.c)
  test_splash.c           splash screen config, partition header, hash and image checks (splash_img.c)
  example_layout.json     compiled examples/default.mdl, used by test_layout.c
  sim/run.sh, sim.c       LVGL host simulator: `test` (scripted) and `preview <file.mdl>` (PNGs)
  sim/figures.sh          regenerates the docs/ display figures (contact_sheet.py tiles the pages)

signalk-plugin/
  index.js                plugin: config, multi-display, PUT handlers, scenes, REST API
  public/mdl.js           MDL parse/print/compile + unit formatting + generate (pages from Signal K paths) + importKip (pages from KIP/SKip dashboards), UMD (used by Node AND the browser)
  public/index.html, app.js, style.css   visual layout editor (Signal K web app)
  public/instruments.js   SVG preview of the drawn widgets: same geometry as firmware/main/widgets.c
  examples/default.mdl, landscape.mdl, instruments.mdl (every drawn widget), boat-data.mdl (a real boat's 16 pages from From Signal K, edited), kip-config.json (a sample KIP configuration: import tests, figures)
  test.js                 unit tests (no dependencies)
  public/splash-default.png   the built-in splash logo (the editor's preview)
  test-e2e/               reset.sh, secure.js + sk_env.py (SECURITY=1, TLS=1), fake_display.js, e2e.py (editor), e2e_remote.py (remote), e2e_security.py (who may do what), boat.js (pretend boat for the drawn widgets on a player or a board; test servers only), fake-pilot/ (pretend autopilot plugin, installed by reset.sh; test servers only)

enclosures/
  olimex-p4-c6/           3D-printable case for the Olimex P4-PC + C6 + DC-DC converter, VESA plate: case.py (CadQuery source), GENERATED STL and STEP, README.md

signalk-remote/
  public/index.html, remote.js, remote.css   DisplaySK Remote web app

players/                  DisplaySK on computers, phones and tablets (README.md: settings, dual outputs, what is tested)
  common/core.cmake       firmware sources, shim, LVGL, cJSON, mbedTLS, PLAYER_VERSION: shared by the two CMake projects
  common/CMakeLists.txt   the Raspberry Pi players (PLAYER_BACKENDS: sdl, drm, fbdev)
  qt/                     the Qt application of every other target: src/ (main, panel, panel_window, platform_*), icons, plists, manifest, android/src/ PlayerActivity.java; test/ smoke-ios.sh, smoke-ios-temp.sh (its own simulators, CI), smoke-android.sh
  common/shim/            ESP-IDF/FreeRTOS shim + include/ (sdkconfig.h maps CONFIG_MAST_* to g_cfg); shim_conn.c: plain or TLS connection (mbedTLS)
  common/src/             player_app.c (start-up), main.c (Pi), player_config.c, net_player.c (+ nm_parse.c), backend_sdl/drm/fbdev.c, input_evdev.c, supervisor.c, test_hook.c
  common/test/            test_player.c, run.sh (--docker), fake-nmcli, smoke.sh (headless run, CI), tls.js (wss:// with its own server, CI), mdns.py (in a container only), instruments.sh (the drawn widgets, with boat.js), screenshots.sh (docs/players/)
  common/docker/          Linux, armhf-cross and MinGW (Fedora, with Qt) build images; install-linux.sh, displaysk-player.service, polkit rule (in common/)
  common/package.sh       release packages per target (tar.gz Linux/Pi, zip Windows/macOS, apk, ipa)
  raspberry-pi-lite/ raspberry-pi/ linux/ windows/ macos-arm64/ macos-intel/ android/ ios/   build.sh, configs, README per target
```

---

## 4. Contracts that must stay in sync

These are the places where a change on one side silently breaks the other. **Check all of them whenever you touch one.**

### 4.1 Layout JSON v2: `mdl.js compile()` → `layout.c layout_parse()`

* **Top level**: `v:2, w, h, orientation, swipe, tapnext, indicator, stale, themes{day,night}{bg,fg,dim,accent,panel,port,stbd,line}, pages[{id,title,widgets[]}]`. The plugin adds `rot` per display, and `splash: {ms, bg, hash, fmt, size}` (`hash` "" = the built-in logo; absent = the display keeps what it has).
* **Widget**: `id, t (value|text|button|bar|dial|slider|led|position|clock|compass|wind|heel|horizon|graph|select|timer|battery|alert|autopilot), x, y, w, h, label, text, path, state, unit, dec, min, max, font, align, color, bg, oncolor, offcolor, radius, sep, ev[], goto, sweep, rot (dial start angle), ticks, major, labels, p[] (further paths, order fixed per type: PX_* in layout.h), zones[[from,to,state]], minmax, mins, vert, fmt, tz, tack, tacks, opts[], vals[]`.
* **Members of objects**: `navigation.position.latitude`, `navigation.attitude.roll`, `notifications.x.state`: subscribe to the object too. `mdl.js objectOf()/storeValue()` = `layout.c layout_object_path()` and `layout_set_path()`.
* **`select`**: the display's `change` event carries the option's **index**; `index.js handleEvent()` turns it into the value.
* **`autopilot`**: always on `steering.autopilot.state`; `p[]` = target, target.headingMagnetic, target.windAngleApparent, mode, engaged, heading (`PX_TGT`…`PX_HEAD`); it counts as a `select` for the limits. `mdl.js pilotState()/pilotOff()` = `layout.c layout_pilot()/pilot_off()`. Its safety rules are in `widgets.c wgt_pilot_press()` (STANDBY at the first tap, a mode or a tack at the second one within `AP_CONFIRM_MS`, corrections only while engaged) **and** again in `index.js handlePilot()`: never loosen one side alone.
* **`null`**: clears `steering.autopilot.*` and the members of an object at once. Any other path keeps its last value until it is stale, because one source may send null while another sends the value.
* **Drawn widgets**: `widgets.c` and `public/instruments.js` draw the same geometry; `mdl.js zoneOf/coord/clock/selectIndex/alertLevel` = their `layout.c` counterparts.
* **Note**: `rot` means the screen rotation at the top level, but the dial start angle inside a widget. In C they are `layout_t.screen_rot` and `lwidget_t.rot`.
* **Firmware limits** (`layout.h`): 16 pages, 160 widgets, 128 paths, 4 zones, 6 options, 16 graphs, 16 selects, id 15 chars, text 31 chars, label 15 chars, path 95 chars. They must match `LIMITS` in `mdl.js`.

### 4.2 Unit formatting

`mdl.js format/toDisplay/toSI` must give the same results as `layout.c unit_format/unit_to_display/unit_to_si`. That covers angle P/S sides, bearing wrap (359.7 → 0°), and no "-0.0". Both have tests: `test.js` and `test_layout.c`.

### 4.3 Signal K paths (plugin ↔ firmware ↔ remote ↔ third parties)

| Path | Producer → consumer |
|---|---|
| `displays.announce` (PUT) | firmware → plugin: `{id, fw, w, h, touch, board, net, rssi, rename}` (`rename: true`: follows `displays.<id>.rename`) |
| `displays.<id>.config` | plugin → firmware: layout + `rot` + `splash`; the image itself is a plugin route, `GET /plugins/displaysk-editor/splash/<hash>` (device token, read-only) |
| `displays.<id>.page` | both ways. PUT accepts an index, a page id, `next` or `prev`. |
| `displays.<id>.night` | both ways (global night palette) |
| `displays.<id>.command` | plugin → firmware: `{seq, cmds[{id,prop,value}]}`. `seq` deduplicates cached deltas. |
| `displays.<id>.event` | firmware PUT `{page,id,event,value}` → plugin re-publishes the delta with `display`, `time`. An `autopilot` widget sends `standby`, `mode` (index), `adjust` (±1, ±10), `tack` (−1 port, 1 starboard) |
| `steering.autopilot.*` | autopilot → firmware (state, target). Plugin → autopilot: the server's v2 autopilot provider (`app.autopilotApi`, internal to the server: check it on a new server version), else v1 PUTs to `.state`, `.actions.adjustHeading`, `.actions.tack` |
| `displays.<id>.rename` | PUT a new id (anyone; editor REST too) → plugin moves the display's config and scene pages, publishes `{to, seq}` → firmware saves NVS `disp_id`, reconnects as `to`; plugin publishes `null` on the old path at the new id's announce. Online displays with `rename: true` only |
| `displays.list` / `.scenes` / `.scene` / `.activeScene` | plugin ↔ remote (and Node-RED, KIP…) |

Reserved display ids (would clash with paths): `announce, list, scene, scenes, activescene, all`.

### 4.4 The same rules in three places

* Display id regex `^[a-z0-9_]{1,15}$` and the reserved ids: Kconfig help, `sk_url.c sk_url_display_id()` (Settings screen and rename), `index.js`, `app.js`, `remote.js`.
* Rotation rule: `index.js rotOf()` (portrait = 90, flip adds 180) and `layout.c` default (`h>w ? 90 : 0`).
* Splash screen: `mdl.js SPLASH` (max size 1 MB − 4 KB, 1920 px, timeout 0–60000, default 15000 ms, background) and `splash_img.h`; `mdl.js splashHash()` and `splash_img.c splash_hash()` (FNV-1a 32, 8 hex digits); `mdl.js splashSniff()` and `splash_sniff()` (PNG, GIF, BMP 16/24/32-bit uncompressed). The LVGL decoder options (`LV_USE_LODEPNG/BMP/GIF`, `LV_USE_FS_MEMFS`) in `sdkconfig.defaults`, `host-test/sim/run.sh` and `players/common/core.cmake`.
* Server certificate pin: NVS `sk_pin`, one per display; cleared whenever `sk_server` changes. Every connection that can carry the token (WebSocket, `sk_http()`, `splash_fetch()`) goes through `sk_tls_attach()`: never add one that skips it.
* `ui.c apply_rotation()` applies `MAST_ROTATION_OFFSET`; so does `settings_ui.c rot_cb()`, which pairs landscape/portrait as `rotOf()` does (0 ↔ 90, 180 ↔ 270) and restores the pages' rotation on close.

---

## 5. Commands

```sh
# Plugin + MDL unit tests (Node >= 18, no npm install needed)
cd signalk-plugin && node test.js

# Host C tests
cd host-test
gcc -I../firmware/main test_touch.c ../firmware/main/hid_touch_desc.c && ./a.out
gcc -I../firmware/main test_url.c ../firmware/main/sk_url.c && ./a.out
gcc -I../firmware/main test_pin.c ../firmware/main/sk_pin.c && ./a.out
gcc -I../firmware/main test_hid_boot.c ../firmware/main/hid_boot.c && ./a.out
gcc -I../firmware/main test_keynav.c ../firmware/main/keynav.c && ./a.out
gcc -I../firmware/main -Isim/.build/cJSON test_splash.c ../firmware/main/splash_img.c ../firmware/main/splash_logo.c sim/.build/cJSON/cJSON.c && ./a.out   # after run.sh fetched cJSON
cd sim && ./run.sh test            # first run: clones LVGL v9.6.0 + cJSON into .build/, builds once (~1 min)
cd .. && gcc -I../firmware/main -Isim/.build/cJSON test_layout.c ../firmware/main/layout.c sim/.build/cJSON/cJSON.c -lm && ./a.out
cd sim && ./run.sh preview ../../signalk-plugin/examples/landscape.mdl   # PNG per page, day and night

# End-to-end (real Signal K server + headless Chrome)
npm i -g signalk-server  # or a local install; then:
cd signalk-plugin/test-e2e
SK=$(which signalk-server) CONF=/tmp/skconf WS_MODULE=/path/to/node_modules/ws SK_PORT=3000 sh reset.sh   # pick a free SK_PORT
CHROME=/path/to/chrome python3 e2e.py            # editor (pip install playwright pillow)
sh reset.sh && CONF=/tmp/skconf CHROME=... python3 e2e_remote.py  # remote (needs a fresh reset; reads CONF)
# Note: reset.sh stops only the server and the fake displays that use $CONF. Pass the same SK_PORT and CONF to e2e*.py.
# Security on (SECURITY=1) and https/wss (TLS=1): the same variables for reset.sh and the tests, and a CONF of their own; also:
SECURITY=1 TLS=1 CONF=/tmp/skconf-tls SK_PORT=3443 sh reset.sh && SECURITY=1 TLS=1 CONF=/tmp/skconf-tls SK_PORT=3443 python3 e2e_security.py

# Interface schema and documentation figures
python3 docs/schemas/validate.py
cd host-test/sim && ./figures.sh

# Players (firmware/main changes also need one player rebuilt)
cd players/macos-arm64 && ./build.sh                 # needs Qt 6 (~/Qt/6.8.3/macos or QT_ROOT_DIR); or players/linux/build.sh; --docker arm64|amd64 on other hosts
players/raspberry-pi-lite/build.sh --docker armhf    # 32-bit Pi OS, cross-compiled (or --cross armhf on Debian with crossbuild-essential-armhf)
cd players/windows && ./build.sh                     # MinGW in Docker
players/ios/build.sh simulator; sh players/qt/test/smoke-ios.sh players/ios/build/simulator/DisplaySK.app booted OUT [HOST:PORT]     # iOS 18 simulator
players/android/build.sh arm64-v8a --debug; sh players/qt/test/smoke-android.sh players/android/build/displaysk-player-arm64-v8a-debug.apk OUT [10.0.2.2:PORT]
sh players/common/test/run.sh --docker               # pure parts (config, keys, nmcli parsing)
sh players/common/test/smoke.sh BIN OUT [HOST:PORT]  # headless: page snapshot, F2 -> Settings, quit; with a server, a layout must arrive
node players/common/test/tls.js BIN SIGNALK_SERVER OUT    # wss:// end to end, with its own server (SSL and security on), ~40 s
QT_QPA_PLATFORM=offscreen ./build/displaysk-player --server HOST:PORT --id test --test-stdin yes < script   # tap/key/snap scripted run

# Firmware (ESP-IDF v5.5.x; Olimex repo cloned next to the project)
git clone https://github.com/OLIMEX/ESP32-P4-PC.git ../ESP32-P4-PC
cd firmware
idf.py -B build/pc -DMAST_BOARD=olimex_p4_pc set-target esp32p4 && idf.py -B build/pc build
idf.py -B build/ws -DMAST_BOARD=waveshare_p4_module_devkit set-target esp32p4 && idf.py -B build/ws build
idf.py -B build/ws menuconfig   # Mast display → Network (Wi-Fi), Signal K, display id, touch
idf.py -B build/ws flash monitor
```

---

## 6. Ground rules for changes

1. **Run the relevant tests before and after every change**: `node test.js`, the host C tests, `run.sh test`. Run the e2e tests when the web apps or the plugin API change. Run `idf.py build` for **both** profiles when firmware changes.
2. **Keep `public/mdl.js` isomorphic.** It's UMD, has no `require`, and has no Node or browser-only APIs. The plugin, the editor and `host-test/sim/run.sh` all load it.
3. **Change contracts on both sides** (section 4). When the layout JSON changes, also update `host-test/example_layout.json`. Regenerate it from `examples/default.mdl` with the `node -e` command in `host-test/sim/run.sh`.
4. **Don't edit `firmware/main/fonts/*.c` by hand.** Regenerate them with `lv_font_conv` (the command is in docs/reproducibility.md §3.8). The value fonts contain only `0123456789.-+ PS°:'NEW` (`numeric_text()` in `ui.c` must agree). Any other text falls back to Montserrat.
5. **Mutex discipline in the firmware.** Read and write `g_layout` only under `g_layout_mtx`, and never hold it across a call that also takes it (`sk_client_set_page`, `update_indicator`, `show_page`). LVGL may send an object's events (size, style, draw) while `refresh()` holds the mutex: a callback returns before `lock()` unless the event is one it handles. LVGL objects are touched only in the LVGL task. Event callbacks already run there.
6. **No secrets in git.** `sdkconfig` holds the Wi-Fi password and the Signal K token. Commit only `sdkconfig.defaults` and the profiles. Build directories are `build/<profile>/`.
7. **Keep diffs small and focused.** Update README.md, MDL.md or `signalk-remote/README.md` when behaviour or configuration changes.
8. **The marine context matters.** Prefer a fail-safe behaviour (show `--`, keep the last layout, reconnect forever) to crashing or asserting at runtime. Every `assert` in the firmware is a potential reboot at sea.
9. **The players compile `firmware/main` unchanged.** Keep firmware sources free of new direct ESP-IDF calls the shim lacks (or add them to `players/common/shim/`), and rebuild a player after firmware changes. `settings_ui.c` handles `NET_WIFI_SYSTEM` (no Wi-Fi list) and `MAST_FIXED_SERVER_TEXT`. **All the players stay aligned with the firmware**: a firmware feature or fix is done only when every player target builds and behaves the same (no forks of firmware code in `players/`), `FW_VERSION` (`sk_client.c`) equals `PLAYER_VERSION` (`players/common/core.cmake` and the fallback in `players/common/src/player_app.c`), and `players/README.md` follows (AGENTS.md rule 11). **The documentation stays aligned too**: text, schemas (`docs/schemas/`), figures (`figures.sh`: `docs/display-*.png`, `docs/pages/`, `docs/settings/`) and screenshots (`docs/screenshots/` from the e2e tests, `docs/players/` from `players/common/test/screenshots.sh`) change in the same change as the firmware or player behaviour they describe (AGENTS.md rule 12).
10. **The web apps stay aligned with the firmware.** The DisplaySK Visual Editor plugin (`signalk-plugin/`) and the DisplaySK Remote (`signalk-remote/`), with their documentation, schemas, figures and screenshots, must match the firmware's features: a firmware feature they configure or show is done only when they offer it, their e2e tests cover it and their screenshots are regenerated (AGENTS.md rules 13 and 14).

---

## 7. Known risks and suspicious spots (assessment starting points)

### P0: the firmware build (resolved 2026-12-19)

Both profiles build in CI with ESP-IDF v5.5.7 and no warnings, so these earlier doubts are settled:

* The `esp_video` workaround in `firmware/CMakeLists.txt` works, because the BSP pulls in `esp_video` 1.4.1. A `if(TARGET ...)` guard would still make it safer if the BSP ever drops it.
* `main/CMakeLists.txt` REQUIRES, the esp_websocket_client 1.9.0 fields, the usb_host_hid 1.3.0 API, the LVGL 9.6 calls, `ESP_NETIF_*_DEFAULT_ETH`, `wifi_config_t.sta.pmf_cfg` and the `mdns_query_ptr` types all compile.
* The component versions resolve on IDF 5.5, and `CONFIG_ESP_HOSTED_ENABLED` is a real Kconfig symbol.

What remains:

* **Wi-Fi link check**: CI builds with an empty SSID, so the compiler drops the rest of `net.c wifi_start()` after the SSID check, and its `esp_wifi_*` calls are never linked. Build once with an SSID set (menuconfig) to confirm they link.
* **Unpinned versions**: the component manager resolves the newest versions in range, and the Olimex BSP is cloned from `main`. A future release can break the build. The `dependencies.lock` from the CI artifact lists what was used, but it refers to the BSP by local path, so it is not committed.

### P1: hardware behaviour to confirm

* Wi-Fi/Ethernet failover: route priority 200 for Ethernet. `net.c` counts changes of the interface carrying the traffic (`net_route_changes()`: the link in use is lost, or Ethernet gets an IP while Wi-Fi carries the traffic), and `sk_client.c` restarts the WebSocket when the count changes; `pingpong_timeout_sec = 20` catches silent dead links. ✅ On the Olimex + C6 (2026-12-20): pulling the cable moved the display to Wi-Fi in ~80 ms, plugging it back moved it to Ethernet ~1.5 s after the link came up. A C6 restart is handled too (`net.c do_cp_restarted()` on `ESP_HOSTED_EVENT_CP_INIT`): ✅ on the Olimex + C6. Not tested: a real Wi-Fi drop at the access point while Wi-Fi is the only link. (`pingpong_timeout_sec` exists in the resolved esp_websocket_client 1.9.0: the build passes.)
* USB touch on the Waveshare board (no hub): the default `usb_host_config_t` peripheral must be the high-speed OTG port.
* GPIO23 is set up as backlight PWM by the BSP. On Waveshare it is a free header pin.
* Frame rate with 1280×720 RGB888 and software rotation in portrait. Consider RGB565 or the PPA/DMA2D rotation if it's sluggish.
* The HDMI 16:10 panel at 1280×720: aspect distortion. Try the experimental 1280×800 BSP mode.

### P2: logic hazards worth reviewing

* **`ui.c build()`** deletes old screens with `lv_obj_delete_async` while a `lv_screen_load_anim` from one of them may still be running. Check for use-after-free on a layout change in the middle of a swipe.
* **`ui.c refresh()`** unlocks and relocks around `show_page()`. Any `L` pointer taken before the unlock must be re-read afterwards, and if `gen` or the night mode changed meanwhile it returns and rebuilds on the next tick (`s_w[]` belongs to the old layout). The simulator scenario "new layout arrives while a page change…" covers it: keep it passing.
* **`sk_client.c`**:
  * `P()` returns a static buffer. It's safe only because all its callers run in the client task.
  * `apply_layout()` swaps `g_layout`/`s_tmp`; values are lost until the next deltas arrive (expected).
  * The `s_page_to_send` single slot can drop a page change on a quick double swipe (acceptable?).
* **`touch.c`**: the interface callback writes `volatile` fields from the USB task while the indev callback reads them in the LVGL task. A torn x/y read is possible but harmless; check it.
* **Plugin `handleEvent()`**: `putSelfPath` reply semantics differ between server versions (callback, return value, promise). All three are handled, but test against your server version.
* **Plugin `saveScenes()`**: `savePluginOptions` with the in-memory `cfg`. A concurrent editor save (restart) and a remote scene edit can race.
* **Editor (`app.js`)**:
  * Undo snapshots are pushed on input focus (no-op entries).
  * MDL comments are lost in the visual round trip.
  * There is no protection against two admins editing at once (last save wins).
* **Global night**: `displays.<id>.night` is global, even though the path is per display.
* **Scenes and page ids**: scenes reference page **ids**. Renaming a page in the editor makes scenes show it as missing, with no automatic rename.
* **TLS** ([docs/tls.md](docs/tls.md)): works on the Olimex + C6 with room in heap and stacks (section 2). Still to check: the Waveshare kit, and a run of hours.
* **`sk_client.c` 401**: fixed 2026-12-23 (section 2). `esp_ws_handshake_status_code` is the last answer since `esp_websocket_client_start()`, not of this attempt, and `error_type` in an ERROR event is the one of the failure before: don't trust either alone in new code. A 401 must keep ending in `restart_ws()`, which makes a new client.

### P3: polish and backlog

* Wi-Fi provisioning without a rebuild: ✅ done on screen (`settings_ui.c`, NVS). The Signal K server can be set on screen too (Settings → Server, NVS), for Docker Desktop servers whose mDNS does not leave the container or networks with several servers. Still open: the Wi-Fi password is stored in NVS unencrypted (consider NVS encryption).
* OTA firmware update, perhaps pushed from the plugin.
* Brightness control, if the panel accepts DDC/CI over HDMI or another channel.
* A `layout columns` mode for landscape stacks.
* The editor shows `--` for widgets with no path; it could offer a widget library or templates.
* Remote/PWA: add a manifest and offline shell, and haptic feedback.
* Detected (unconfigured) displays in the editor table don't show the board or network yet.

---

## 8. Debugging playbook (symptom → where to look)

| Symptom | Check |
|---|---|
| Build fails in the BSP / esp_video | Section 7 P0; `OLIMEX_P4PC` path; IDF version |
| Bootloader refuses the image | Chip revision: rebuild with `-DMAST_CHIP_REV=v1` or `v3` |
| HDMI black (Olimex PC) | Monitor log for the LT8912B I2C init; try another HDMI mode in `sdkconfig.defaults` |
| HDMI black (Waveshare + MIPI-HDMI) | FPC orientation, 15-pin pinout, I2C 7/8 ACK at the LT8912B address, 3.3 V on the DSI cable, LDO_VO3 |
| `lt8912b: send command failed` / "HDMI init failed, restarting in 10 s" | I2C too fast for the bridge: the Waveshare profile must keep `CONFIG_BSP_I2C_FAST_MODE` off (100 kHz) |
| Boot loop with "mempool create failed: no mem" (ESP-Hosted) | `CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM=y` (Waveshare profile) |
| Bootloader: "requires chip revision v3.0-v3.99 (this chip is v1.3)" | Rebuild in a fresh build dir with `-DMAST_CHIP_REV=v1` (an existing sdkconfig keeps the old value) |
| Shows "Sail" page only | The plugin never answered: check `displays.<id>.config` in the Signal K data browser and the plugin status |
| "NO SIGNAL K" | `sk` log lines: mDNS not found (server mDNS disabled? **server in Docker Desktop**: multicast stays in the container: set the server under Settings → Server), wrong host, token rejected (401). Settings shows the server in use and where it came from |
| "SERVER CERTIFICATE CHANGED" | The certificate is not the one remembered (NVS `sk_pin`). Changed or renewed on purpose: Settings → **Trust new certificate**. Otherwise another machine answers at that address, or mDNS found another TLS server: set it under Settings → Server |
| Settings says only a server without TLS answers | SSL was turned off on the server; a display with a pinned certificate does not go back to `ws://` by itself: Settings → Server → **Automatic** |
| NO SIGNAL K after SSL was turned on, server set by hand | The `ws://` port only redirects: set `wss://host:3443` (Settings shows the hint) |
| iOS: `Failed to find matching arch` on install in a simulator | Qt 6.8's simulator libraries are x86_64: use an iOS 18 simulator |
| Android: the player starts again by itself (a second splash screen) | Android recreated its window, for a change `configChanges` cannot name (`AndroidManifest.xml` lists every public one), such as a new system theme. Qt 6.8 cannot go on in a second activity: alone it dropped the arguments, or, while its native part was starting, left an empty window for good. `PlayerActivity.java` starts the app again with its arguments instead. 2026-12-25, Android 15 emulator: 8 starts of 8 with a theme change at 0.4 to 1.4 s, two changes in a row, one while running; home and back, rotation and dark mode do not restart it. Not tried on a real device |
| CI: a macOS or iOS job stays queued | With the repository variable `MAC_RUNNER` set it waits for our own Mac: awake, online, runner started (`./svc.sh status` in its folder)? Deleting the variable goes back to GitHub's Macs, which cancel after 15 min when none is free: re-run the job |
| iPhone or iPad player finds no server | Settings → Privacy → Local Network on the device: DisplaySK must be allowed; or type the server on its Settings screen |
| Display announces another id than menuconfig's | An id saved on the display (Settings → Display id, or Rename in the editor): log `display id "x" (saved on this display)`. **Firmware's** in Settings → Display id goes back to the firmware's |
| Rename button greyed out / "cannot be renamed remotely" | Firmware older than the rename support (no `rename: true` in the announce): set the id on its Settings screen. "offline": the display must be connected |
| Display shows the wrong server's data (several servers on the network, e.g. an e2e test server) | mDNS takes the first answer: `found Signal K server by mDNS: host:port`. Set the server under Settings → Server |
| Want moving values without a boat | Add the public demo server as a Signal K data connection on your server (README §1, *Demo data*). The display itself needs your server: the demo server has no plugin |
| "APPROVE THIS DISPLAY IN SIGNAL K ADMIN" | Security is on: approve "Mast display …" with Read/Write in Security → Access Requests. "Access denied"/"read-only": Settings → Request Signal K access again |
| `PUT refused (405) PUT not supported for displays.announce` | The `displaysk-editor` plugin is not installed or not enabled on that server |
| Values show `--` | Stale after `stale` seconds (instant subscription). Is the path present in the data browser? Is the unit correct? |
| Touch does nothing | `touch` log: HID interface found? `has_xy`? Waveshare: USB jumpers set to HOST? Olimex: hub reset GPIO21 |
| Olimex: `Connected device is FS, TT not supported` (touch, keyboard, mouse ignored) | The FE1.1s hub runs at high speed and IDF 5.5 has no TT: `CONFIG_MAST_USB_FULL_SPEED=y` (log: "USB host at full speed") |
| A USB receiver fails with `CHECK_SHORT_DEV_DESC` / enumeration errors behind the hub | `CONFIG_USB_HOST_EXT_PORT_RESET_RECOVERY_DELAY_MS` (100 in `sdkconfig.defaults`; try more) |
| `RPC_WRAP: Coprocessor Boot-up` in the middle of a run, then NO SIGNAL K | The C6 restarted on its own. Expect `net: wifi co-processor restarted: starting Wi-Fi again` and a Wi-Fi IP ~2 s later; if not, check `cp_event()` in `net.c`. Opening the C6's serial port from a PC resets it (DTR/RTS) |
| Mouse cursor: one axis right, the other erratic | The mouse ignores boot protocol: check the log says "mouse (report descriptor)"; add its descriptor to `test_hid_boot.c` |
| Taps work, a 3 s hold on the page does nothing (layout with `indicator=off`) | The controller is in mouse mode (releases after ~0.6 s): check the log for "feature report N: read"; an unknown controller may need its own feature report |
| Touch lands in the wrong place | menuconfig: swap/invert X/Y, `MAST_ROTATION_OFFSET`; verify with `host-test/sim` (`port_rotate_point`) |
| Buttons do nothing on the boat | Plugin log for `PUT … failed`: the target path has no PUT handler; use `emit=` or add a provider |
| `the server refused the stored token: asking for a new one` | The device was deleted in Security → Devices or its token expired: approve the new request. Firmware up to 0.5.0 stays on NO SIGNAL K instead, with `esp_ws_handshake_status_code=401` in the log: update it (Settings shows no button for this there) |
| "PUT refused (403)" on the display | The device token needs **write** access |
| Waveshare: `Unrecoverable host sdio state`, then a restart (`rst:0xc SW_CPU_RESET`) | The C6 restarted on its own (glitch, crash). Over SDIO ESP-Hosted cannot re-open the link and restarts the P4 by design (`CONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE`); the display is back in ~7 s. Repeated restarts: check the C6 supply |
| Wi-Fi "co-processor not answering" | C6 ESP-Hosted slave version ≠ host version; SDIO pins (profile uses the P4 Function EV board defaults). Olimex + C6 on UEXT: is the C6 running the **SPI** slave (its log says "Transport used :: SPI only")? "Waiting for esp_hosted slave to be ready" then "Not able to connect": the C6 did not restart after the P4 started. Its log should show `host_reset_pin: host reset on GPIO4` (slave built with `prepare_c6_slave.sh`?) and UEXT pin 4 must be connected |
| Editor shows the login overlay | Security is on, so the editor needs an **admin** login (plugin routes are admin-only) |
| The splash screen stays the old image after a new one in the editor | It shows from the **next start**. `sk` log: `splash image <hash>: download failed (HTTP 401/403/404…)`; with security on the route needs read-only device access (signalk-server ≥ 2.31). `no "splash" partition: the built-in logo only` or `splash screen: cannot write the flash partition`: the board was flashed app-only from v0.4.x: run a full `idf.py flash` (new partition table) |
| Scene "skipped" entries | `displays.activeScene.skipped`: the display is unknown or the page id no longer exists |

---

## 9. Assessment checklist

For each component, report **findings with file:function, severity (P0–P3), evidence and a proposed fix**:

* **Correctness**: contracts (section 4), edge cases (empty layouts, 0 pages, unknown widget types, huge layouts close to the limits, unicode text, negative and NaN values).
* **Concurrency**: firmware tasks (LVGL, sk_tx, websocket, USB lib, HID, gesture) and the plugin's async PUT handling.
* **Memory**: PSRAM use (`layout_t` ×2, 96 KB RX buffer, LVGL CLIB malloc), stack sizes (HID callback, sk_tx 8 KB), static buffers in the HID parser.
* **Robustness at sea**: reconnect loops, stale data, power cycling, a missing touch device, a missing network, a malformed delta.
* **Security**: token handling, admin-only routes, PUT permission model, input validation in `index.js` (`validate`, `validateScenes`, `parseCommands`), XSS in the web apps (they build DOM nodes, not HTML strings, except the dial SVG in `app.js renderWidget()`, where values are numbers or theme colours: check this).
* **UX**: sunlight and night readability, touch target sizes (gloves, spray), editor discoverability, remote one-hand use.
* **Tests**: what is uncovered (sk_client, net, touch.c), and add host tests with stubs where feasible.

---

## 10. Ready-to-paste prompts for Claude Code

**A. First assessment (read-only)**
> Read CLAUDE.md, README.md and MDL.md, then the source. Don't change any files yet. Run every test that can run here (section 5) and report the results. Then produce an assessment, grouped by component and ranked P0–P3. For each finding give file:function, evidence, impact and a proposed fix. Finish with the 10 most valuable next actions.

**B. Make the firmware build**
> Build the firmware for both profiles (section 5). Fix compile and link errors with minimal changes, one root cause at a time. After each fix, rebuild both profiles. Don't change behaviour. If an API differs from what the code assumes, adapt to the real API and note it. At the end, list every change and why, and update section 2 of CLAUDE.md.

**C. Code review of one area**
> Review `firmware/main/ui.c` and `sk_client.c` for concurrency, memory and LVGL lifetime bugs (CLAUDE.md sections 6.5 and 7 P2). Write a failing host test or a simulator scenario for every real bug before fixing it.

**D. Debug from a log**
> Here is the serial log from the display: <paste>. Using the playbook in CLAUDE.md section 8, explain what happens step by step, find the root cause in the code, and propose the smallest fix plus a test.

**E. Add a feature safely**
> Add <feature>. First list every contract in CLAUDE.md section 4 that it touches, then implement both sides, then extend `test.js`, the host tests and the e2e tests. Update the docs, and finally run the whole test suite.

**F. Hardware bring-up session (Waveshare + MIPI-HDMI)**
> Help me bring up the Waveshare ESP32-P4-Module-DEV-KIT with the Olimex MIPI-HDMI module. Go step by step: build, flash, HDMI output, Ethernet, Wi-Fi via the C6, mDNS, USB touch, then rotation and touch alignment. Tell me what to check after each step, and fix the code when the hardware disagrees with the assumptions in section 2.

---

## 11. Definition of done

* All tests in section 5 pass, and both firmware profiles build without new warnings.
* Contracts (section 4) are updated on every side, and `example_layout.json` is regenerated if the layout JSON changed.
* README.md, MDL.md and the remote README match the behaviour.
* Section 2 ("What is verified") is updated with what you actually ran.
