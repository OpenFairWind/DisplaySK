# Documentation

| Document | Contents |
|---|---|
| [architecture.md](architecture.md) | Problem statement, components, deployment, firmware task model, rendering, fail-safe behaviour, design decisions and limitations |
| [data-flow.md](data-flow.md) | Signal K paths, connection life cycle, touch events and actions, commands, scenes, unit formatting, limits (with sequence diagrams) |
| [players.md](players.md) | Players: the display on Raspberry Pi, Linux, Windows, macOS, Android, iOS and iPadOS: architecture, threads, two outputs, phones and tablets (with pictures), configuration, Wi-Fi through NetworkManager, packaging, tests |
| [raspberry-pi-image.md](raspberry-pi-image.md) | A Raspberry Pi Lite player from an empty card: system, player, screen, a card that survives power cuts, copies for more displays |
| [settings.md](settings.md) | The Settings screen, view by view: Wi-Fi, Signal K server, display id, access, certificate, keyboard use |
| [tls.md](tls.md) | `wss://` and `https://` to the Signal K server: the certificate remembered on first use, what to do when it changes, cost and limits |
| [examples.md](examples.md) | Worked examples: MDL source next to the rendered pages, the editor, the remote, and driving displays from other Signal K clients |
| [reproducibility.md](reproducibility.md) | Environment and versions, step-by-step reproduction of every test, figure and screenshot, the hardware bill of materials, verification status and threats to validity |
| [schemas/](schemas/) | JSON Schemas (draft 2020-12) for the layout document, every `displays.*` value, the plugin's stored configuration, the player configuration and the KIP / SKip import, plus `validate.py` |
| [../MDL.md](../MDL.md) | MDL language reference |
| [../README.md](../README.md) | Installation and user guide |
| [../demo/README.md](../demo/README.md) | The demo: a pretend X-Yachts X-362 Sport, its server and pages |
| [../CHANGELOG.md](../CHANGELOG.md) | What changed in the older releases |
| [../signalk-remote/README.md](../signalk-remote/README.md) | DisplaySK Remote |
| [../players/README.md](../players/README.md) | Players: install and settings per target |
| [../AGENTS.md](../AGENTS.md), [../CLAUDE.md](../CLAUDE.md) | Guides for coding agents and maintainers: contracts, ground rules, known risks |

## Figures

The images are generated, never edited by hand:

| Files | Generator |
|---|---|
| `display-*.png`, `pages/*/*.png`, `settings/*.png`, `splash/*.png` | `host-test/sim/figures.sh` (firmware UI code in the LVGL simulator) |
| `players/*.png` | `players/common/test/screenshots.sh` (a real player build, see [reproducibility.md §3.9](reproducibility.md#39-players)) |
| `players/player-{iphone,ipad,android,tablet}-*.png` | `players/qt/test/screenshots-mobile.sh` (the app in iOS simulators and Android emulators, same section) |
| `screenshots/*.png` | `signalk-plugin/test-e2e/e2e.py`, `e2e_remote.py`, `e2e_plan.py` (see [reproducibility.md §3.5](reproducibility.md#35-end-to-end-tests-and-web-app-screenshots)) |

## Schemas

| Schema | Describes | Checked by `validate.py` against |
|---|---|---|
| [`layout-v2`](schemas/layout-v2.schema.json) | the layout a display receives | every example layout, compiled; the KIP import's result; `host-test/example_layout.json` |
| [`signalk-paths`](schemas/signalk-paths.schema.json) | the other values under `displays.*` | nothing yet: written from `index.js` |
| [`plugin-config`](schemas/plugin-config.schema.json) | layouts, displays, scenes and splash settings, as the plugin stores them | `signalk-plugin/examples/plugin-config.json`, and the plugin's own `plugin.schema` |
| [`player-config`](schemas/player-config.schema.json) | a player's `player.conf` | every config file in `players/` |
| [`kip-import`](schemas/kip-import.schema.json) | the part of a KIP or SKip configuration the import reads | `signalk-plugin/examples/kip-config.json` |

The diagrams are Mermaid, inline in the Markdown; GitHub draws them.
