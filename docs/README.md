# Documentation

| Document | Contents |
|---|---|
| [architecture.md](architecture.md) | Problem statement, components, deployment, firmware task model, rendering, fail-safe behaviour, design decisions and limitations |
| [data-flow.md](data-flow.md) | Signal K paths, connection life cycle, touch events and actions, commands, scenes, unit formatting, limits (with sequence diagrams) |
| [players.md](players.md) | Players: the display on Raspberry Pi, Linux, Windows and macOS: architecture, threads, two outputs, configuration, Wi-Fi through NetworkManager, packaging, tests |
| [tls.md](tls.md) | `wss://` and `https://` to the Signal K server: the certificate remembered on first use, what to do when it changes, cost and limits |
| [examples.md](examples.md) | Worked examples: MDL source next to the rendered pages, the editor, the remote, and driving displays from other Signal K clients |
| [reproducibility.md](reproducibility.md) | Environment and versions, step-by-step reproduction of every test, figure and screenshot, the hardware bill of materials, verification status and threats to validity |
| [schemas/](schemas/) | JSON Schemas (draft 2020-12) for the layout document, every `displays.*` value and the player configuration, plus `validate.py` |
| [../MDL.md](../MDL.md) | MDL language reference |
| [../README.md](../README.md) | Installation and user guide |
| [../signalk-remote/README.md](../signalk-remote/README.md) | DisplaySK Remote |
| [../players/README.md](../players/README.md) | Players: install and settings per target |
| [../AGENTS.md](../AGENTS.md), [../CLAUDE.md](../CLAUDE.md) | Guides for coding agents and maintainers: contracts, ground rules, known risks |

## Figures

The images are generated, never edited by hand:

| Files | Generator |
|---|---|
| `display-*.png`, `pages/*/*.png`, `settings/*.png`, `splash/*.png` | `host-test/sim/figures.sh` (firmware UI code in the LVGL simulator) |
| `players/*.png` | `players/common/test/screenshots.sh` (a real player build, see [reproducibility.md §3.8](reproducibility.md#38-players)) |
| `screenshots/*.png` | `signalk-plugin/test-e2e/e2e.py`, `e2e_remote.py` (see [reproducibility.md §3.5](reproducibility.md#35-end-to-end-tests-and-web-app-screenshots)) |
| Diagrams | Mermaid, inline in the Markdown (GitHub renders them) |
