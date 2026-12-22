#!/usr/bin/env python3
"""3D-printable case for the Olimex ESP32-P4-PC + ESP32-C6-DevKit-Lipo (UEXT ribbon)
and a DCDC6-16-TO5 converter (6-16 V in, 5 V out), with a VESA 75/100 plate.

    pip install cadquery
    python3 case.py            # writes base, lid, clamp and vesa: STL (print orientation) and STEP (assembled)

Coordinates (mm): X right, Y up, Z up, seen from above. The origin is the P4 board's
corner next to its USB-C connector; the case's outside bottom is Z = 0.
Board data comes from Olimex's KiCad files: P4-PC rev. D (the holes and connectors
used here are the same in rev. B and C) and C6-DevKit-Lipo rev. B.
    P4: X = kx - 135, Y = 122 - ky        C6: X = kx - 59, Y = 164 - ky
The converter's outline, holes and connector positions come from Olimex's dimension
drawing. Its component heights are not published: 14.5 mm (USB-A) and 11 mm (jack) assumed.
"""
import os
import cadquery as cq

# ---- Parameters -------------------------------------------------------------
WALL = 2.4            # side walls
FLOOR = 2.4
LID = 2.4
GAP = 0.5             # P4 board edge to wall
CEILING = 36.0        # Z of the lid's inner face: room for the UEXT plugs and the folded ribbon
PILOT = 2.6           # M3 screw cutting its own thread
SCREW = 3.4           # M3 clearance
EARS = True           # mounting ears
EAR_HOLE = 4.5        # M4
VESA_T = 6.0          # VESA plate thickness
LID_FIT = 0.3         # lid lip clearance per side
SLOT_FIT = 0.25       # C6 board edge in its wall slot

# ---- Boards -----------------------------------------------------------------
P4_T, C6_T = 1.6, 1.6
P4_BOT = FLOOR + 6.0          # LAN pins reach 2.7 below the board
P4_TOP = P4_BOT + P4_T
C6_BOT = FLOOR + 9.6          # its pin headers point down and reach 8.5 below the board
C6_TOP = C6_BOT + C6_T
P4_HOLES = [(45.5, 86.0), (38.5, 4.0), (13.5, 53.5)]
P4_RESTS = [(8.0, 14.3), (55.0, 6.5), (56.0, 44.0), (5.0, 86.0)]   # clear of solder and parts
C6_X = (68.0, 93.4)
C6_Y = (37.0, 81.45)
DC_X = 102.5                  # converter board: 22.86 wide (X), 43.18 long (Y), jack at the top
DC_W, DC_L, DC_INSET = 22.86, 43.18, 3.175
DC_JACK, DC_USB = 4.0, 10.2   # how far the connectors reach past the board
DC_Y1 = 90.0 - DC_JACK        # board's top edge: jack 0.5 inside the wall
DC_Y0 = DC_Y1 - DC_L
DC_BOT = FLOOR + 5.0
DC_TOP = DC_BOT + 1.6
DC_C = DC_X + DC_W / 2        # both connectors are on the board's centre line
DC_HOLES = [(x, y) for x in (DC_X + DC_INSET, DC_X + DC_W - DC_INSET) for y in (DC_Y0 + DC_INSET, DC_Y1 - DC_INSET)]

# ---- Case outline -----------------------------------------------------------
X0, X1 = -GAP, 60.0 + GAP             # main body, inside
Y0, Y1 = -GAP, 90.0 + GAP
XW = 126.0                            # wing, inside right
YW_OUT = 36.95                        # wing's lower outside face: flush with the C6's USB-C
YW = YW_OUT + WALL
XD = 101.5                            # converter bay, inside left (below the C6)
YD = DC_Y0 - DC_USB - 0.5             # converter bay, inside bottom
BASE_H = CEILING                      # the lid sits on the walls
LID_POSTS = [(X0 - 3.6, 82.0), (X0 - 3.6, 5.0), (X1 + 3.6, 5.0), (XW + 3.6, 86.0), (XW + 3.6, 43.0)]
EAR_POS = [(X0 - 14.0, 82.0), (X0 - 14.0, 5.0), (XW + 14.0, 84.0), (XW + 14.0, 43.5)]
CLAMP_Y = 78.2
CLAMP_X = (64.1, 97.6)
CLAMP_Z = C6_TOP + 3.0                # clears the Wi-Fi module (2.55 high)
CLAMP_T = 4.0
BTN = [(10.0, 41.0), (10.0, 46.0)]    # BOOT, RST


def box(x0, x1, y0, y1, z0, z1):
    return cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))


def cyl(x, y, r, z0, z1):
    return cq.Workplane("XY").circle(r).extrude(z1 - z0).translate((x, y, z0))


def outline(grow, z0, z1, r):
    """The interior grown by `grow`, as a prism with rounded vertical edges."""
    g = grow
    pts = [(X0 - g, Y0 - g), (X1 + g, Y0 - g), (X1 + g, YW - g),
           (XD - g, YW - g), (XD - g, YD - g), (XW + g, YD - g), (XW + g, Y1 + g), (X0 - g, Y1 + g)]
    p = cq.Workplane("XY").polyline(pts).close().extrude(z1 - z0).translate((0, 0, z0))
    return p.edges("|Z").fillet(r) if r else p


def lid_post(x, y, z0, z1):
    """Screw post outside the wall, with a web to the wall so there is no thin crevice."""
    d = 1.8 if x < X0 else -1.8
    return cyl(x, y, 3.6, z0, z1).union(box(min(x, x + d), max(x, x + d), y - 3.6, y + 3.6, z0, z1))


def port_y(xc, zc, w, h, y0, y1, r):
    """Rounded opening through a wall that faces Y."""
    return cq.Workplane("XZ").rect(w, h).extrude(-(y1 - y0)).edges("|Y").fillet(r).translate((xc, y0, zc))


def vents_x(xa, xb, y0, n):
    s = box(xa, xb, y0 - 1.2, y0 + 1.2, 14, 30)
    for i in range(1, n):
        s = s.union(box(xa, xb, y0 + 5 * i - 1.2, y0 + 5 * i + 1.2, 14, 30))
    return s


def base():
    b = outline(WALL, 0, BASE_H, 2.4)
    for x, y in LID_POSTS:
        b = b.union(lid_post(x, y, 0, BASE_H))
    if EARS:
        for x, y in EAR_POS:
            px = X0 - 1 if x < X0 else XW + 1               # reach into the wall: no slit beside the post
            b = b.union(cyl(x, y, 6.5, 0, 4).union(box(min(x, px), max(x, px), y - 6.5, y + 6.5, 0, 4)))
    b = b.cut(outline(0, FLOOR, BASE_H + 1, 0.8))
    if EARS:
        for x, y in EAR_POS:
            b = b.cut(cyl(x, y, EAR_HOLE / 2, -1, 5))

    # P4: three screw posts and four plain rests
    for x, y in P4_HOLES:
        b = b.union(cyl(x, y, 3.5, FLOOR - 0.5, P4_BOT))
    for x, y in P4_RESTS:
        b = b.union(cyl(x, y, 1.8, FLOOR - 0.5, P4_BOT))
    # C6: two ledges at the antenna end, one behind the USB connectors
    b = b.union(box(71.0, 75.0, 77.0, 83.0, FLOOR - 0.5, C6_BOT))
    b = b.union(box(87.7, 90.5, 77.0, 83.0, FLOOR - 0.5, C6_BOT))
    b = b.union(box(76.0, 78.8, 47.6, 52.0, FLOOR - 0.5, C6_BOT))
    # converter
    for x, y in DC_HOLES:
        b = b.union(cyl(x, y, 3.0, FLOOR - 0.5, DC_BOT))
    # flat towards the middle: a solder tail of the jack is close to one of the holes
    b = b.cut(box(DC_C - 6.1, DC_C + 6.1, DC_Y0, DC_Y1, FLOOR, DC_BOT + 1))
    # clamp posts
    for x in CLAMP_X:
        b = b.union(cyl(x, CLAMP_Y, 3.3, FLOOR - 0.5, CLAMP_Z))

    # pilot holes (M3 x 8 everywhere)
    for x, y in P4_HOLES:
        b = b.cut(cyl(x, y, PILOT / 2, 1.0, P4_BOT + 1))
    for x, y in DC_HOLES:
        b = b.cut(cyl(x, y, PILOT / 2, 0.8, DC_BOT + 1))
    for x in CLAMP_X:
        b = b.cut(cyl(x, CLAMP_Y, PILOT / 2, CLAMP_Z - 9, CLAMP_Z + 1))
    for x, y in LID_POSTS:
        b = b.cut(cyl(x, y, PILOT / 2, BASE_H - 10, BASE_H + 1))

    # connectors, lower side: USB-C, 2 x double USB-A
    lo, hi = Y0 - WALL - 1, Y0 + 0.2
    b = b.cut(port_y(6.5, P4_TOP + 1.6, 13.0, 8.0, lo, hi, 2.0))
    for x in (27.0, 50.5):
        b = b.cut(port_y(x, P4_TOP + 8.1, 17.0, 17.6, lo, hi, 0.8))
    # upper side: LAN, HDMI, audio
    lo, hi = Y1 - 0.2, Y1 + WALL + 1
    b = b.cut(port_y(9.5, P4_TOP + 7.4, 17.4, 15.8, lo, hi, 0.8))
    b = b.cut(port_y(32.5, P4_TOP + 3.1, 23.0, 13.0, lo, hi, 2.0))
    b = b.cut(port_y(53.5, P4_TOP + 2.5, 11.0, 11.0, lo, hi, 5.0))
    # converter: power jack at the top, USB-A (standing on its side) at the bottom
    b = b.cut(port_y(DC_C, DC_TOP + 6.0, 13.0, 14.0, lo, hi, 3.0))
    b = b.cut(port_y(DC_C, DC_TOP + 7.2, 10.5, 18.5, YD - WALL - 1, YD + 0.2, 0.8))
    # microSD on the left, flared for a fingertip
    sd = (cq.Workplane("YZ").center(19.5, P4_TOP + 1.5).rect(23, 17)
          .workplane(offset=WALL).rect(18, 12).loft().translate((X0 - WALL, 0, 0)))
    b = b.cut(sd)

    # room for the shield springs of the LAN jack, which reach past the board edge
    b = b.cut(box(X0 - 0.9, X0 + 0.1, 78.0, Y1, P4_BOT - 1, BASE_H + 1))

    # C6: its USB edge sits in a slot, connectors flush with the outside
    b = b.cut(box(67.0, 95.0, YW_OUT + 1.5, YW + 0.1, C6_BOT - 3, C6_TOP + 4.4))
    f = SLOT_FIT
    b = b.cut(box(C6_X[0] - f, C6_X[1] + f, YW_OUT - 1, YW, C6_BOT - 0.15, C6_TOP + 0.2))
    b = b.cut(box(69.88 - 0.35, 91.52 + 0.35, YW_OUT - 1, YW, C6_TOP, C6_TOP + 3.21 + 0.3))
    b = b.cut(box(C6_X[0], C6_X[1], YW_OUT + 0.9, YW, C6_TOP, C6_TOP + 1.0))   # solder of the connector tabs
    b = b.cut(box(74.0, 78.3, YW_OUT + 0.9, YW, C6_BOT - 1.2, C6_BOT))      # two resistors at the edge

    # ventilation
    b = b.cut(vents_x(X0 - WALL - 1, X0 + 0.2, 35, 8))
    b = b.cut(vents_x(X1 - 0.2, X1 + WALL + 1, 13, 4))
    b = b.cut(vents_x(XW - 0.2, XW + WALL + 1, 50, 6))
    return b


LABELS = [("DisplaySK", 30, 76, 8), ("RST", 10, 53.5, 4.5), ("BOOT", 10, 33.5, 4.5),
          ("Wi-Fi", 81, 74, 7), ("LAN", 9.5, 86, 4.5), ("HDMI", 32.5, 86, 4.5),
          ("AUDIO", 52.5, 86, 4.5), ("5V IN", 9, 4, 4.5), ("USB", 27, 4, 4.5),
          ("USB", 50.5, 4, 4.5), ("C6 USB", 80.7, 44, 4.5),
          ("6-16V IN", 113, 86, 4.5), ("5V OUT", 113.5, 37, 4.5)]


def lid():
    """Modelled in place; the outside face is at CEILING + LID."""
    z0, z1 = CEILING, CEILING + LID
    p = outline(WALL, z0, z1, 2.4)
    for x, y in LID_POSTS:
        p = p.union(lid_post(x, y, z0, z1))
    p = p.union(outline(-LID_FIT, z0 - 3, z0 + 0.5, 0.6).cut(outline(-LID_FIT - 1.8, z0 - 4, z0 + 1, 0)))
    # guides for a thin non-metallic stick to press BOOT and RST
    zb = P4_TOP + 2.5 + 1.0
    p = p.union(box(6.5, 13.5, 37.5, 49.5, zb, z0 + 0.5))
    for x, y in BTN:
        p = p.cut(cyl(x, y, 1.7, zb - 1, z1 + 1))
    for x, y in LID_POSTS:
        p = p.cut(cyl(x, y, SCREW / 2, z0 - 1, z1 + 1))
    for i in range(9):                                      # over the P4 and its regulators
        x = 20 + 4.5 * i
        p = p.cut(box(x - 1.1, x + 1.1, 28, 62, z0 - 1, z1 + 1))
    for i in range(4):                                      # over the converter
        x = 107 + 4.5 * i
        p = p.cut(box(x - 1.1, x + 1.1, 48, 74, z0 - 1, z1 + 1))
    for t, x, y, s in LABELS:
        p = p.cut(cq.Workplane("XY").text(t, s, 0.6, kind="bold").translate((x, y, z1 - 0.5)))
    return p


def clamp():
    z0, z1 = CLAMP_Z, CLAMP_Z + CLAMP_T
    c = box(CLAMP_X[0], CLAMP_X[1], CLAMP_Y - 3.6, CLAMP_Y + 4.95, z0, z1)
    for x in CLAMP_X:
        c = c.union(cyl(x, CLAMP_Y, 3.3, z0, z1))
    c = c.intersect(box(CLAMP_X[0] - 3.3, CLAMP_X[1] + 3.3, 60, 100, z0 - 10, z1))
    for a, b in ((70.9, 73.7), (87.7, 90.5)):
        c = c.union(box(a, b, 79.1, 83.15, C6_TOP + 0.1, z0 + 0.5))          # presses on the board
        c = c.union(box(a, b, 81.65, 83.15, C6_BOT + 0.2, z0 + 0.5))         # stops it sliding back
    for x in CLAMP_X:
        c = c.cut(cyl(x, CLAMP_Y, SCREW / 2, z0 - 1, z1 + 1))
    return c


def vesa():
    """Adapter plate, top face at Z = 0 (the case's underside). M4 screws hold it to the
    screen (75 or 100 mm pattern); the case's ears then screw to four M4 nuts held in its back."""
    cx, cy = (EAR_POS[0][0] + EAR_POS[2][0]) / 2, 45.0
    t = VESA_T
    p = box(cx - 57, cx + 57, cy - 57, cy + 57, -t, 0).edges("|Z").fillet(7)
    for x, y in EAR_POS:
        p = p.union(cyl(x, y, 8, -t, 0)).union(box(min(x, cx), max(x, cx), y - 8, y + 8, -t, 0))
    p = p.cut(box(cx - 28, cx + 28, cy - 44, cy + 44, -t - 1, 1).edges("|Z").fillet(8))
    for d in (37.5, 50.0):
        for x in (cx - d, cx + d):
            for y in (cy - d, cy + d):
                p = p.cut(cyl(x, y, 2.3, -t - 1, 1)).cut(cyl(x, y, 4.6, -3.4, 1))    # head below the surface
    for x, y in EAR_POS:
        nut = cq.Workplane("XY").polygon(6, 7.3 / 0.8660254).extrude(4.4).translate((x, y, -t - 1))
        p = p.cut(cyl(x, y, EAR_HOLE / 2, -t - 1, 1)).cut(nut)
    return p


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    parts = {"base": (base(), 0), "lid": (lid(), 180), "clamp": (clamp(), 180), "vesa": (vesa(), 0)}   # lid and clamp print upside down
    for n, (p, turn) in parts.items():
        assert p.solids().size() == 1, f"{n}: {p.solids().size()} separate solids"
        q = p.rotate((0, 0, 0), (1, 0, 0), turn) if turn else p
        bb = q.val().BoundingBox()
        q = q.translate((-bb.xmin, -bb.ymin, -bb.zmin))
        cq.exporters.export(q, os.path.join(here, f"{n}.stl"), tolerance=0.02, angularTolerance=0.15)
        cq.exporters.export(p, os.path.join(here, f"{n}.step"))
        print(f"{n}: {bb.xlen:.1f} x {bb.ylen:.1f} x {bb.zlen:.1f} mm, {p.val().Volume() / 1000:.1f} cm3")


if __name__ == "__main__":
    main()
