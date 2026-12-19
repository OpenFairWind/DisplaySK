# Documentation

| Document | Contents |
|---|---|
| [architecture.md](architecture.md) | Problem statement, components, deployment, firmware task model, rendering, fail-safe behaviour, design decisions and limitations |
| [data-flow.md](data-flow.md) | Signal K paths, connection life cycle, touch events and actions, commands, scenes, unit formatting, limits (with sequence diagrams) |
| [examples.md](examples.md) | Worked examples: MDL source next to the rendered pages, the editor, the remote, and driving displays from other Signal K clients |
| [reproducibility.md](reproducibility.md) | Environment and versions, step-by-step reproduction of every test, figure and screenshot, the hardware bill of materials, verification status and threats to validity |
| [schemas/](schemas/) | JSON Schemas (draft 2020-12) for the layout document and every `displays.*` value, plus `validate.py` |
| [../MDL.md](../MDL.md) | MDL language reference |
| [../README.md](../README.md) | Installation and user guide |
| [../signalk-remote/README.md](../signalk-remote/README.md) | DisplaySK Remote |
| [../AGENTS.md](../AGENTS.md), [../CLAUDE.md](../CLAUDE.md) | Guides for coding agents and maintainers: contracts, ground rules, known risks |

## Figures

The images are generated, never edited by hand:

| Files | Generator |
|---|---|
| `display-*.png`, `pages/*/*.png` | `host-test/sim/figures.sh` (firmware UI code in the LVGL simulator) |
| `screenshots/*.png` | `signalk-plugin/test-e2e/e2e.py`, `e2e_remote.py` (see [reproducibility.md §3.5](reproducibility.md#35-end-to-end-tests-and-web-app-screenshots)) |
| Diagrams | Mermaid, inline in the Markdown (GitHub renders them) |
