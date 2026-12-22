# Case: Olimex ESP32-P4-PC + ESP32-C6-DevKit-Lipo + DCDC6-16-TO5

A 3D-printable case for the `olimex_p4_pc_c6` pair, joined by a 10-pin UEXT ribbon, with a bay for Olimex's [DCDC6-16-TO5](https://www.olimex.com/Products/Power-Supply/Modules/DCDC6-16-TO5/) converter (6–16 V in, 5 V 2 A out) and a VESA 75/100 plate.

| Open, boards in place | Exploded |
|---|---|
| ![Open case](open.png) | ![Exploded view](exploded.png) |

**Status (2026-12-22): not printed yet.** Checked on the computer only:

* No collisions with Olimex's KiCad files and 3D connector models (P4-PC rev. D, whose holes and connectors match rev. B and C; C6 rev. B), assembled and while the parts go in.
* The converter's outline, holes and connector positions come from Olimex's dimension drawing. **Its heights are not published**: 14.5 mm for the USB-A and 11 mm for the jack are assumed, and the openings have a margin. Compare them with your board before the long print.
* The ribbon's folding is not modelled.

Print `clamp.stl` first (about 10 minutes) and try an M3 screw in a 2.6 mm hole with your filament.

## Print

| File | Size (mm) | Filament, with raft | Time |
|---|---|---|---|
| `base.stl` | 168 × 96 × 36 | 80 g | about 8 h |
| `lid.stl` | 141 × 96 × 25 | 37 g | about 3 h 30 min |
| `clamp.stl` | 40 × 9 × 8 | 2 g | about 11 min |
| `vesa.stl` (only for a VESA mount) | 171 × 114 × 6 | 47 g | about 4 h |

PrusaSlicer estimates for PLA with a raft on its default printer profile.

* The STL files are already in print orientation. **No supports.**
* 0.2 mm layers, 0.4 mm nozzle, 3 walls, 20 % infill.
* On a printer with a heated bed: **ASA** or **PETG**, no raft. Don't use carbon-filled or metallic filament: it blocks Wi-Fi.

### MakerBot Replicator (5th generation)

* Every part fits its 252 × 199 × 150 mm build volume, raft included, one part per print. They do **not** fit the Replicator Mini.
* Import the STL files in MakerBot's own software (millimetres), keep the orientation, **raft on, supports off**, 0.2 mm layers, 3 shells, 20 % infill. This was not tried on a MakerBot or in its software: only sliced in PrusaSlicer for a bed of that size.
* The bed is not heated, so print in **PLA**. PLA softens at about 55–60 °C: keep the case out of the sun and away from engine heat.
* Large flat parts can lift at the corners: print away from draughts, and let the part cool before taking it off.
* The lid prints face down on the raft, so its engraved labels come out rougher than on a smooth bed.

## Screws

* 14 × **M3 × 8 mm** pan head, stainless: 3 for the P4, 4 for the converter, 2 for the clamp, 5 for the lid. They cut their own thread in the plastic: tighten gently.
* VESA plate: 4 × M4 × 10 mm and 4 M4 nuts for the ears, and 4 × M4 for the screen (the plate takes 2.6 mm of their length; check how deep your screen's holes are).

## Assembly

1. Unplug all power. Take the microSD card out.
2. **P4**: lower it straight in and fix it with 3 screws.
3. **C6**: lower it in about 3 mm away from its USB wall, pins down, antenna away from the USB wall. Slide it forward until its two USB-C connectors are flush with the outside.
4. **Clamp**: feet down, with the lips behind the edge of the C6 board (antenna side). 2 screws.
5. **Converter**: power jack towards the LAN/HDMI side. Lower it straight in, 4 screws.
6. **Ribbon**: UEXT1 to UEXT1. The two connectors are at a right angle: fold the ribbon flat above the boards, and keep it off the C6's antenna and the converter. There are 22 mm above the C6 board and 26 mm above the P4.
7. **Lid**: 5 screws. If the ribbon pushes back, fold it again; don't force the lid.

### VESA mount

1. Push the 4 M4 nuts into the back of the plate.
2. Screw the plate to the screen (75 × 75 or 100 × 100 mm holes), nuts against the screen. The screw heads sink below the surface.
3. Put the case on it and screw the four ears down.

Without the plate, the ears take M4 screws straight into a panel.

## Power

* 12 V into the jack marked `6-16V IN`, **centre positive**. The converter has **no reverse-polarity protection** (its diode D3 is not fitted): check the plug with a meter first. Then a short **USB-A to USB-C cable**, outside the case, from `5V OUT` to `5V IN`.
* **12 V systems only**: a 24 V system destroys the converter. The converter's limit is 16 V; put a fuse in the 12 V line, and don't rely on its small surge suppressor (D2) alone.
* The converter gives 2 A for everything, USB devices on the P4 included. It does not power the screen.
* **One source at a time**: unplug `5V IN` from the converter before you connect a computer there. The `C6 USB` ports are for flashing and logs, not for power.

## Use

* `RST` and `BOOT` are pressed through the lid with a thin **non-metallic** stick (3 mm).
* The microSD slot is on the left side.
* **Not waterproof.** It has vents and open connectors on two sides: mount it in a dry place.
* No room for a LiPo battery or a PoE module.

## Change it

`case.py` is the source; the main dimensions are at the top (`CEILING` for a thicker ribbon plug, `PILOT` for tighter or looser screws, `EARS = False` for no ears).

```sh
pip install cadquery
python3 case.py      # rewrites the STL (print orientation) and STEP (assembled position) files
```
