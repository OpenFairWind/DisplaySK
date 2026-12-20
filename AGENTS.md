# AGENTS.md

Guidance for coding agents (Codex, Claude Code, Copilot, Cursor and others) working
in this repository. The full maintainer brief, with the risk register and the debugging
playbook, is [CLAUDE.md](CLAUDE.md); this file is the short, tool-neutral version.
When they disagree, CLAUDE.md wins: fix this file.

## Project in one paragraph

ESP32-P4 firmware (C, ESP-IDF 5.5, LVGL 9.6) drives sunlight-readable HDMI touch
panels on a sailing yacht. A Signal K server plugin (Node.js) compiles layouts written
in MDL into JSON and serves any number of displays; a visual editor and a phone remote
(vanilla JS web apps) manage them. All traffic is standard Signal K deltas and PUTs.
Read [docs/architecture.md](docs/architecture.md) and [docs/data-flow.md](docs/data-flow.md) first.

## Layout

| Path | What |
|---|---|
| `firmware/main/` | `main.c` start-up, `layout.c` model (portable), `ui.c` LVGL renderer, `settings_ui.c` on-screen settings, `sk_client.c` WebSocket, `sk_access.c` access-request replies (portable), `sk_url.c` server address and display id typed on the screen (portable), `net.c`, `touch.c`, `hid_touch_desc.c` and `hid_boot.c` (portable) |
| `firmware/profiles/` | Board profiles `olimex_p4_pc`, `olimex_p4_pc_c6`, `waveshare_p4_module_devkit`; chip revisions. `firmware/coprocessor/`: C6 ESP-Hosted slave (config, reset handler, prepare script) |
| `signalk-plugin/index.js` | Plugin: displays, PUT handlers, actions, scenes, REST API |
| `signalk-plugin/public/mdl.js` | MDL compiler, **UMD**: loaded by Node, the browser and the simulator build |
| `signalk-plugin/public/` | Layout editor web app |
| `signalk-remote/public/` | DisplaySK Remote web app |
| `players/` | DisplaySK players for Raspberry Pi (64- and 32-bit), Linux, Windows and macOS: the firmware's UI, Settings and Signal K client compiled unchanged on a portable ESP-IDF shim (`players/common/shim/`); SDL, DRM/KMS and fbdev back ends (`players/README.md`, design in `docs/players.md`) |
| `host-test/` | Host C tests and the LVGL simulator (`sim/`) |
| `docs/` | Architecture, data flow, examples, reproducibility, JSON Schemas, generated figures |
| `.github/workflows/ci.yml` | CI: every test below, figures, e2e, firmware builds, releases |

## Commands

```sh
cd signalk-plugin && node test.js                                   # compiler + plugin
cd host-test && cc -Wall -Wextra -I../firmware/main test_touch.c ../firmware/main/hid_touch_desc.c -o t && ./t
cd host-test/sim && ./run.sh test                                   # UI simulator (fetches LVGL 9.6.0, cJSON 1.7.19)
cd host-test && cc -Wall -Wextra -I../firmware/main -Isim/.build/cJSON test_layout.c \
   ../firmware/main/layout.c sim/.build/cJSON/cJSON.c -lm -o l && ./l    # layout model
cd host-test && cc -Wall -Wextra -I../firmware/main -Isim/.build/cJSON test_access.c \
   ../firmware/main/sk_access.c sim/.build/cJSON/cJSON.c -o a && ./a     # Signal K access request
cd host-test && cc -Wall -Wextra -I../firmware/main test_url.c ../firmware/main/sk_url.c -o u && ./u   # server address
cd host-test && cc -Wall -Wextra -I../firmware/main test_hid_boot.c ../firmware/main/hid_boot.c -o k && ./k   # USB keyboard + mouse
cd host-test && cc -Wall -Wextra -I../firmware/main test_keynav.c ../firmware/main/keynav.c -o n && ./n   # arrow-key navigation
python3 docs/schemas/validate.py                                    # compiler output vs JSON Schema
cd players/macos-arm64 && ./build.sh                                # player (or players/linux, --docker for Linux/Windows)
sh players/common/test/run.sh --docker                              # player config, keys, nmcli parsing (Linux, or in Docker)
sh players/common/test/smoke.sh players/macos-arm64/build/displaysk-player /tmp/smoke   # headless run of a built player
cd host-test/sim && ./figures.sh                                    # regenerate docs/display-*.png, docs/pages/
```

The end-to-end tests (real signalk-server 2.38.0 and headless Chromium) and the firmware
builds are described step by step in [docs/reproducibility.md](docs/reproducibility.md) §3.5–3.6.
Pass `SK_PORT` if port 3000 is busy.

## Rules

1. **Run the tests before and after every change.** Firmware changes: the host tests and the
   simulator, and `idf.py build` for **both** profiles when ESP-IDF is available. The players compile the
   same `firmware/main` sources: rebuild one (`players/macos-arm64/build.sh` or `players/linux/build.sh`) too.
   Web app or plugin API changes: the e2e tests.
2. **Change contracts on both sides.** Layout JSON (`mdl.js compile` ↔ `layout.c layout_parse`),
   unit formatting (`mdl.js format` ↔ `layout.c unit_format`), Signal K paths (plugin ↔ firmware ↔ remote),
   limits (`mdl.js LIMITS` ↔ `layout.h`), display-id rules (Kconfig, `sk_url.c sk_url_display_id`, `index.js`, `app.js`, `remote.js`).
   Update `docs/schemas/`, `docs/data-flow.md` and regenerate `host-test/example_layout.json`.
3. **Keep `public/mdl.js` isomorphic**: UMD, no `require`, no Node-only or browser-only APIs.
4. **Firmware concurrency**: touch `g_layout` only under `g_layout_mtx`, never hold it across
   `sk_client_set_page`, `update_indicator` or `show_page`, and touch LVGL objects only in the LVGL task.
5. **Fail safe, never stop**: at sea, prefer `--`, keeping the last layout and reconnecting forever
   to `assert` or `ESP_ERROR_CHECK` at runtime. Treat every value from the network as hostile
   (NaN, Infinity, huge numbers, oversized strings).
6. **Write a failing test first** for a bug: a host test, a simulator scenario (`host-test/sim/sim.c`;
   the stub mutex has a `sim_on_give` hook for forcing interleavings), a `test.js` case or an e2e step.
7. **Generated files**: never hand-edit `firmware/main/fonts/*.c` (lv_font_conv), `docs/display-*.png`,
   `docs/pages/` (`figures.sh`), `docs/screenshots/` (e2e tests) or `docs/players/` (`players/common/test/screenshots.sh`).
8. **No secrets in git.** `sdkconfig` holds the Wi-Fi password and the Signal K token and is ignored;
   commit only `sdkconfig.defaults` and `profiles/*.defaults`.
9. **Documentation follows behaviour**: README.md, MDL.md, `signalk-remote/README.md`, `docs/` and the
   verification table in CLAUDE.md §2 / `docs/reproducibility.md` §5. Say what you actually ran.
10. **Small, focused diffs**; one root cause per change.
11. **The players stay aligned with the firmware.** Every player target (`raspberry-pi-lite`, `raspberry-pi`,
    `linux`, `windows`, `macos-arm64`, `macos-intel`) compiles `firmware/main` unchanged, so a firmware feature
    or fix is done only when it builds and behaves the same in the players. Don't fork firmware code into
    `players/`: when the firmware needs a platform call the shim lacks, add it to `players/common/shim/`
    (or the player's `net_player.c`, back ends) in the same change, and handle player-only cases in the firmware
    source the way `settings_ui.c` handles `NET_WIFI_SYSTEM` and `MAST_FIXED_SERVER_TEXT`. Keep the version
    numbers equal: `FW_VERSION` in `sk_client.c` and `PLAYER_VERSION` in `players/common/CMakeLists.txt`
    (and its fallback in `players/common/src/main.c`). Update `players/README.md` when a setting or behaviour
    changes, and run at least one player (`players/common/test/smoke.sh`); CI builds the others.
12. **The documentation stays aligned with the firmware and the players**, in the same change as the code:
    the text (README.md, MDL.md, `signalk-remote/README.md`, `players/README.md`, `docs/*.md`, CLAUDE.md, this file),
    the schemas (`docs/schemas/layout-v2`, `signalk-paths` and `player-config` `.schema.json`, checked by
    `docs/schemas/validate.py`), the figures (`docs/display-*.png`, `docs/pages/`, `docs/settings/`: `host-test/sim/figures.sh`)
    and the screenshots (`docs/screenshots/`: the e2e tests; `docs/players/`: `players/common/test/screenshots.sh`).
    A change that adds or alters a path, a JSON field, a setting or something on screen regenerates the
    figures and screenshots that show it and updates the schema that describes it; never leave an image
    showing a screen that no longer exists.
13. **The DisplaySK Visual Editor stays aligned with the firmware.** The Signal K web app plugin
    (`signalk-plugin/`: `index.js`, `public/`) and its documentation, schemas, figures and screenshots
    (README.md, MDL.md, `docs/schemas/`, `docs/screenshots/` from `test-e2e/e2e.py`) must match the firmware's
    features: a firmware feature that the editor configures or shows is done only when the editor offers it,
    its e2e test covers it and its screenshots are regenerated.
14. **The DisplaySK Remote stays aligned with the firmware.** The Signal K web app `signalk-remote/` and its
    documentation, schemas, figures and screenshots (`signalk-remote/README.md`, `docs/schemas/signalk-paths.schema.json`,
    `docs/screenshots/` from `test-e2e/e2e_remote.py`) must match the firmware's features in the same way.

## Verification status (short)

Verified: plugin and compiler (unit), editor and remote (e2e, signalk-server 2.38.0, security off),
`ui.c`/`layout.c`/HID parser (host + simulator), and the firmware build for **both** profiles
(ESP-IDF 5.5.7 in CI, 0 warnings, a required check). **On hardware** (one Waveshare kit, v1.3):
boot, HDMI, USB touch, the settings screen, Wi-Fi, the Signal K device access request, and a plugin-driven layout.
On the Olimex ESP32-P4-PC with an ESP32-C6 on UEXT (2026-12-20): HDMI, USB touch, a USB keyboard and mouse,
Wi-Fi join, Signal K over Wi-Fi, a cold power-up of both boards, Signal K over Ethernet, and the move
to Wi-Fi and back when the cable is pulled and plugged in again, and Wi-Fi coming back by itself after the C6
restarts.
The Waveshare kit also moves Signal K to Ethernet when the cable is plugged in.
Players (2026-12-20): macOS arm64 run against signalk-server 2.38.2 (pages, swipes, Settings by tap and keys);
macOS Intel under Rosetta, Windows under Wine, Linux arm64 in Docker (SDL dummy, NetworkManager Wi-Fi with a fake `nmcli`);
in CI on every push, headless smoke tests on Linux x86_64/arm64, Windows and macOS arm64/Intel runners, and the 32-bit Pi
build started under `qemu-arm`.
**Not verified**: the editor and remote with security on; any player on a real Raspberry Pi, or with a real screen and input;
the DRM, fbdev, evdev and dual-output (DRM lease) code at run time.
Details: [docs/reproducibility.md §5](docs/reproducibility.md#5-verification-status).
