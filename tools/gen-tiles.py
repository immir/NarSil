#!/usr/bin/env python3
"""Draws NarSil's flat vector tile set: lib-silq/tiles/narsil/64x64.png.

The sheet has the same grid as MicroChasm's 16x16.png (32 columns, 18 rows), so graf-mcm.prf maps to it unchanged.
Tiles drawn here replace the matching MicroChasm cell; every other cell is MicroChasm's tile, enlarged (so the set
can grow a few tiles at a time).  Needs rsvg-convert and Pillow.

    tools/gen-tiles.py [out.png]
"""
import io
import subprocess
import sys

import numpy as np
from PIL import Image, ImageFilter

T = 64                      # pixels per tile
COLS, ROWS = 32, 18
OUT_LINE = "#12151c"
SRC = "lib-silq/tiles/microchasm/16x16.png"

# ---------------------------------------------------------------- palette (flat: a few tones per material)
STEEL, STEEL_D, STEEL_L = "#9AA6B4", "#667180", "#CBD4DE"
MITH, MITH_D, MITH_L = "#6CC3DA", "#3A8CA6", "#BDEBF5"
WOOD, WOOD_D, WOOD_L = "#8A5A32", "#5E3A1E", "#B0804F"
LEATHER, LEATHER_D = "#9A6A3E", "#6B4526"
GOLD, GOLD_D, GOLD_L = "#E6B83A", "#A87D1C", "#FFE48A"
CLOTH, CLOTH_D = "#8E3B3B", "#5E2323"
BONE, BONE_D = "#E4DCC8", "#B2A88E"
FLOOR, FLOOR_L = "#262932", "#2F333E"
WALL, WALL_D, WALL_L = "#4B515D", "#363B45", "#666E7C"

TILES = {}                  # (row, col) -> svg fragment in a 64 x 64 box


def tile(row, col, body):
    TILES[(row, col)] = body


def line(x1, y1, x2, y2, c, w=4, cap="round"):
    return f'<path d="M{x1} {y1} L{x2} {y2}" stroke="{c}" stroke-width="{w}" stroke-linecap="{cap}" fill="none"/>'


def poly(pts, fill, stroke=OUT_LINE, w=2.2):
    d = " ".join(f"{x},{y}" for x, y in pts)
    return f'<polygon points="{d}" fill="{fill}" stroke="{stroke}" stroke-width="{w}" stroke-linejoin="round"/>'


def rect(x, y, w, h, fill, r=0, stroke=OUT_LINE, sw=2.2):
    s = f' stroke="{stroke}" stroke-width="{sw}"' if stroke else ""
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}"{s}/>'


def circ(x, y, r, fill, stroke=OUT_LINE, sw=2.2):
    s = f' stroke="{stroke}" stroke-width="{sw}"' if stroke else ""
    return f'<circle cx="{x}" cy="{y}" r="{r}" fill="{fill}"{s}/>'


def path(d, fill="none", stroke=OUT_LINE, w=2.2):
    s = f' stroke="{stroke}" stroke-width="{w}" stroke-linejoin="round" stroke-linecap="round"' if stroke else ""
    return f'<path d="{d}" fill="{fill}"{s}/>'


def floor():
    flecks = "".join(rect(x, y, 3, 3, FLOOR_L, stroke=None) for x, y in ((9, 12), (40, 8), (24, 30), (50, 44), (12, 50), (34, 54)))
    return rect(0, 0, 64, 64, FLOOR, stroke=None) + flecks


def wall(tint=WALL):
    return (rect(0, 0, 64, 64, tint, stroke=None)
            + rect(0, 0, 64, 5, WALL_L, stroke=None)
            + "".join(line(0, y, 64, y, WALL_D, 2, "butt") for y in (21, 42))
            + "".join(line(x, y0, x, y0 + 21, WALL_D, 2, "butt") for x, y0 in ((32, 0), (16, 21), (48, 21), (32, 42))))


# ---------------------------------------------------------------- terrain
tile(0, 0, rect(0, 0, 64, 64, "#000000", stroke=None))
tile(0, 1, floor())
for c in (4,):
    tile(0, c, wall())
tile(0, 6, wall("#555C6B") + "".join(
    poly(p, "#E9DDEA", w=1.6) for p in (((14, 40), (20, 22), (26, 40)), ((38, 52), (45, 30), (52, 52)), ((26, 18), (31, 8), (36, 18)))))
tile(0, 16, floor() + circ(32, 32, 24, "#FFE48A", stroke=None).replace('fill=', 'fill-opacity="0.32" fill='))
tile(0, 21, floor() + "".join(poly(p, c) for p, c in (
    (((8, 52), (14, 34), (30, 32), (36, 52)), "#6A7280"),
    (((30, 54), (34, 38), (50, 36), (58, 54)), "#58606E"),
    (((18, 34), (24, 18), (40, 20), (42, 36)), "#7C8493"))))
tile(0, 10, floor() + rect(10, 6, 44, 54, WOOD, 3) + "".join(line(10 + i * 11, 8, 10 + i * 11, 58, WOOD_D, 2, "butt") for i in (1, 2, 3))
     + rect(10, 6, 44, 6, WOOD_D, 2) + circ(46, 34, 3.4, GOLD))
tile(0, 11, floor() + rect(8, 6, 10, 54, WOOD, 2) + rect(18, 8, 38, 50, "#0A0B10", stroke=None) + poly(((18, 8), (30, 14), (30, 52), (18, 58)), WOOD_D))
tile(0, 12, floor() + poly(((10, 54), (20, 20), (28, 30), (24, 56)), WOOD) + poly(((34, 58), (44, 26), (52, 36), (50, 58)), WOOD_D)
     + line(30, 22, 38, 12, WOOD_L, 3))


def stairs(up, shaft=False):
    steps = "".join(rect(8 + (i * 5 if up else (3 - i) * 5), 14 + i * 11, 48 - i * 10, 9, c, 1, stroke=None)
                    for i, c in enumerate(("#6C7585", "#59606F", "#464C59", "#343944")))
    arrow = poly(((32, 4), (44, 16), (36, 16), (36, 26), (28, 26), (28, 16), (20, 16)) if up else
                 ((32, 60), (44, 48), (36, 48), (36, 38), (28, 38), (28, 48), (20, 48)), GOLD, w=1.8)
    if shaft:
        return floor() + circ(32, 32, 24, "#05060A") + arrow
    return floor() + steps + arrow


tile(0, 22, stairs(True))
tile(0, 25, stairs(False))
tile(0, 29, stairs(True, True))
tile(0, 28, stairs(False, True))
tile(0, 17, floor() + '<ellipse cx="32" cy="34" rx="24" ry="16" fill="#05060A" stroke="#12151c" stroke-width="2"/>')
tile(10, 22, floor() + '<ellipse cx="32" cy="36" rx="24" ry="15" fill="#05060A"/>' + "".join(poly(((x - 4, 44), (x, 26), (x + 4, 44)), STEEL_L, w=1.4) for x in (18, 32, 46)))
tile(11, 5, floor() + path("M0 30 L16 24 L28 36 L40 22 L52 32 L64 26 L64 64 L0 64 Z", "#05060A"))
tile(15, 2, floor() + path("M10 40 L54 40 L54 46 L10 46 Z M18 26 L50 26 Q58 26 56 34 L18 34 Z M24 46 L40 46 L44 58 L20 58 Z", STEEL_D))
tile(15, 8, floor() + circ(32, 34, 26, "#FFE48A", stroke=None).replace('fill=', 'fill-opacity="0.3" fill=')
     + path("M10 40 L54 40 L54 46 L10 46 Z M18 26 L50 26 Q58 26 56 34 L18 34 Z M24 46 L40 46 L44 58 L20 58 Z", MITH))
tile(15, 11, floor() + circ(32, 34, 26, "#C084FC", stroke=None).replace('fill=', 'fill-opacity="0.35" fill=')
     + path("M10 40 L54 40 L54 46 L10 46 Z M18 26 L50 26 Q58 26 56 34 L18 34 Z M24 46 L40 46 L44 58 L20 58 Z", GOLD))


# ---------------------------------------------------------------- objects (on a clear tile: the map draws the floor first)
def chest(small, body, band):
    s = 0.8 if small else 1.0
    w, h = 46 * s, 32 * s
    x, y = 32 - w / 2, 34 - h / 2 + 4
    return (rect(x, y + h * 0.35, w, h * 0.65, body, 2) + path(f"M{x} {y + h * 0.35} Q{x} {y - 4} {x + w / 2} {y - 4} Q{x + w} {y - 4} {x + w} {y + h * 0.35} Z", band)
            + rect(32 - 4, y + h * 0.3, 8, 11, GOLD, 1.5))


for col, (small, body, band) in enumerate(((True, WOOD, WOOD_D), (False, WOOD, WOOD_D), (True, STEEL, STEEL_D), (False, STEEL, STEEL_D),
                                           (True, "#C2548A", GOLD_D), (False, "#C2548A", GOLD_D))):
    tile(1, col, chest(small, body, band))
tile(1, 6, rect(14, 26, 36, 26, "#C23B52", 2) + rect(29, 26, 6, 26, GOLD, 0) + rect(14, 36, 36, 6, GOLD, 0) + path("M32 26 Q20 8 26 18 M32 26 Q44 8 38 18", "none", GOLD_D, 3))


def blade_sword(length, width, col, hilt=GOLD, curve=0):
    # hilt at the lower left, point at the upper right
    x0, y0 = 14, 50
    x1, y1 = x0 + length * 0.7, y0 - length * 0.7
    nx, ny = 0.7071 * width, 0.7071 * width
    blade = poly(((x0 + 5 - nx / 2, y0 - 5 - ny / 2), (x0 + 5 + nx / 2, y0 - 5 + ny / 2), (x1 + nx / 2, y1 + ny / 2), (x1 + 4, y1 - 4)), col)
    guard = line(x0 + 1, y0 - 9, x0 + 11, y0 + 1, hilt, 4.5)
    grip = line(x0 + 4, y0 - 4, x0 - 4, y0 + 4, WOOD_D, 4.5)
    return blade + guard + grip


tile(6, 0, blade_sword(24, 7, STEEL_L))
tile(6, 1, path("M12 50 Q20 20 50 12 Q40 24 36 30 Q30 40 12 50 Z", STEEL_L) + line(10, 52, 20, 42, WOOD_D, 4.5) + line(16, 40, 26, 50, GOLD, 4))
tile(6, 2, blade_sword(32, 8, STEEL_L))
tile(6, 3, blade_sword(40, 8, STEEL_L))
tile(6, 4, blade_sword(40, 8, MITH_L, MITH_D))
tile(6, 5, blade_sword(46, 11, STEEL_L))
tile(6, 6, blade_sword(46, 11, MITH_L, MITH_D))
tile(6, 7, blade_sword(42, 9, STEEL_L))
tile(17, 3, blade_sword(28, 7, STEEL_D))
tile(17, 4, blade_sword(46, 10, "#7C3A5A", "#C084FC"))


def staff(head, haft=WOOD):
    return line(12, 54, 50, 14, WOOD_D, 6) + line(12, 54, 50, 14, haft, 3) + head


tile(6, 8, staff(circ(52, 12, 5, STEEL_D)))
tile(6, 9, staff(poly(((48, 24), (60, 6), (56, 26)), STEEL_L)))
tile(6, 10, staff(poly(((46, 28), (60, 4), (56, 30)), STEEL_L)))
tile(6, 11, staff(poly(((44, 26), (62, 6), (56, 18), (50, 30)), STEEL_L)))
tile(6, 12, staff(rect(42, 6, 18, 14, STEEL_D, 2)))
tile(6, 13, staff(path("M40 20 Q50 4 62 10 L56 22 Q48 18 40 20 Z", STEEL_L)))
tile(6, 14, staff(path("M38 22 Q50 2 62 8 L58 26 Q48 22 38 22 Z", STEEL_L)))
tile(6, 15, staff(path("M34 24 Q48 -2 64 6 L60 30 Q46 24 34 24 Z", STEEL_L)))
tile(6, 16, staff(poly(((40, 18), (60, 14), (56, 30), (44, 26)), STEEL_D)))
tile(6, 17, staff(poly(((38, 16), (60, 10), (62, 24), (42, 28)), STEEL_D)))
tile(6, 19, staff(rect(40, 4, 22, 18, MITH_D, 2)))
tile(5, 27, line(10, 54, 54, 10, WOOD_L, 3.4) + poly(((54, 6), (60, 4), (58, 10), (50, 14)), STEEL_L, w=1.4) + poly(((10, 56), (6, 48), (14, 52)), "#C23B52", w=1.4))


def bow(col, size):
    return (path(f"M{32 - size} 8 Q{32 + size + 10} 32 {32 - size} 56", "none", col, 5) + line(32 - size, 8, 32 - size, 56, "#E8E0C8", 1.6))


tile(5, 29, bow(WOOD, 12))
tile(5, 30, bow(WOOD_L, 16))
tile(5, 31, bow(BONE, 16))


def helm(col, crest=None):
    return (path("M12 44 Q12 14 32 14 Q52 14 52 44 L44 44 L44 36 L20 36 L20 44 Z", col) + rect(28, 32, 8, 14, OUT_LINE, 1, stroke=None)
            + (crest or ""))


tile(5, 23, helm(STEEL))
tile(5, 24, helm(STEEL_L) + rect(14, 38, 36, 8, STEEL_D, 2))
tile(5, 25, helm(MITH))
tile(2, 20, helm("#7B5B45"))
tile(5, 26, path("M14 14 L50 14 L50 40 Q32 56 14 40 Z", "#C9B27A") + circ(24, 28, 3.5, OUT_LINE, None) + circ(40, 28, 3.5, OUT_LINE, None))


def boots(col, tall=False):
    h = 34 if tall else 26
    return (path(f"M18 {56 - h} L34 {56 - h} L34 44 L54 48 L54 58 L18 58 Z", col) + rect(18, 56 - h, 16, 4, STEEL_L if col != LEATHER else LEATHER_D, 0, None))


tile(2, 21, boots("#6B5A48"))
tile(5, 9, boots(LEATHER))
tile(5, 10, boots(STEEL_D, True))
tile(5, 11, boots(MITH, True))


def torso(col, trim, arms=True):
    sh = "M14 16 L26 10 Q32 18 38 10 L50 16 L56 30 L46 32 L46 56 L18 56 L18 32 L8 30 Z"
    return path(sh, col) + line(32, 18, 32, 56, trim, 2.4) + (line(20, 40, 44, 40, trim, 2) if trim else "")


tile(5, 4, torso("#8B6B7A", "#5E4252"))
tile(5, 12, torso(LEATHER, LEATHER_D))
tile(5, 13, torso(LEATHER, STEEL_L) + "".join(circ(x, y, 1.8, STEEL_L, None) for x in (24, 40) for y in (24, 34, 46)))
tile(5, 14, torso(STEEL, STEEL_D) + "".join(line(18, y, 46, y, STEEL_D, 1.6) for y in (26, 36, 46)))
tile(5, 15, torso(STEEL_L, STEEL_D) + "".join(line(18, y, 46, y, STEEL_D, 1.6) for y in (26, 36, 46)))
tile(5, 16, torso(MITH_L, MITH_D) + "".join(line(18, y, 46, y, MITH_D, 1.6) for y in (26, 36, 46)))
tile(9, 17, torso("#3A3F52", "#7C86A8"))
tile(17, 2, path("M18 12 L46 12 L50 56 L40 50 L32 58 L24 50 L14 56 Z", "#8A8068"))
tile(5, 2, path("M14 12 Q32 6 50 12 L56 54 Q32 46 8 54 Z", "#5A4A6E") + circ(32, 14, 3, GOLD))
tile(5, 3, path("M14 12 Q32 6 50 12 L56 54 Q32 46 8 54 Z", "#2A2C3A") + circ(32, 14, 3, STEEL))
tile(6, 18, path("M6 22 Q20 10 32 18 Q44 10 58 22 L48 52 L32 44 L16 52 Z", "#3A3C46"))
tile(11, 7, path("M14 12 Q32 6 50 12 L56 54 Q32 46 8 54 Z", "#8A8A92"))


def shield(shape, col, rim):
    if shape == "round":
        return circ(32, 32, 22, col, OUT_LINE) + circ(32, 32, 22, "none", rim, 3) + circ(32, 32, 6, rim)
    return path("M32 6 L54 14 L50 38 Q44 52 32 58 Q20 52 14 38 L10 14 Z", col) + path("M32 12 L32 54", "none", rim, 3)


tile(5, 17, shield("round", WOOD, STEEL))
tile(5, 18, shield("kite", STEEL_D, STEEL_L))
tile(5, 19, shield("kite", MITH_D, MITH_L))
tile(11, 28, path("M32 6 L54 14 L50 38 L36 34 L32 58 Q20 52 14 38 L10 14 Z", STEEL_D))


def glove(col, cuff):
    return (path("M20 52 L20 30 L22 14 L28 14 L28 28 L30 10 L36 10 L36 28 L38 14 L44 14 L44 32 L46 22 L52 24 L48 44 L44 52 Z", col)
            + rect(18, 50, 30, 8, cuff, 2))


tile(5, 20, glove(LEATHER, LEATHER_D))
tile(5, 21, glove(STEEL, STEEL_D))
tile(5, 22, glove(MITH, MITH_D))

# lights
tile(2, 30, line(32, 56, 32, 26, WOOD, 7) + path("M32 6 Q42 18 38 26 Q32 30 26 26 Q22 18 32 6 Z", "#FF8A2A") + path("M32 14 Q37 22 35 26 Q32 28 29 26 Q27 22 32 14 Z", "#FFE48A", None))
tile(11, 31, line(32, 56, 32, 26, WOOD_L, 7) + path("M32 6 Q42 18 38 26 Q32 30 26 26 Q22 18 32 6 Z", "#7CE0A8") + path("M32 14 Q37 22 35 26 Q32 28 29 26 Q27 22 32 14 Z", "#E8FFF0", None))
tile(2, 29, rect(22, 26, 20, 28, GOLD_D, 3) + rect(24, 30, 16, 18, "#FFE48A", 2) + path("M24 26 Q32 6 40 26", "none", GOLD, 3))
tile(2, 31, circ(32, 34, 20, "#FFFFFF", None).replace('fill=', 'fill-opacity="0.18" fill=') + path("M32 8 L46 30 L32 56 L18 30 Z", "#FFF4C0") + path("M32 8 L46 30 L32 30 Z", "#FFFFFF", None))
tile(2, 27, path("M32 10 L46 28 L32 54 L18 28 Z", "#9ED8FF") + path("M32 10 L46 28 L32 28 Z", "#E6F5FF", None))
tile(12, 16, circ(32, 32, 28, "#FFF1B8", None).replace('fill=', 'fill-opacity="0.35" fill=') + path("M32 6 L52 24 L44 54 L20 54 L12 24 Z", "#FFF4C0") + path("M32 6 L52 24 L32 30 Z", "#FFFFFF", None)
     + path("M12 24 L32 30 L20 54 Z", GOLD_L, None))

# jewellery, crowns, food
tile(11, 29, circ(32, 38, 15, "none", GOLD, 6) + circ(32, 20, 7, "#C23B52"))
tile(11, 27, path("M16 8 Q32 54 48 8", "none", GOLD, 4) + circ(32, 46, 9, "#2FA86A"))
crown_p = "M12 50 L12 22 L24 34 L32 14 L40 34 L52 22 L52 50 Z"
tile(1, 9, path(crown_p, GOLD) + circ(32, 40, 4, "#C23B52") + circ(20, 42, 3, "#2F8FD0") + circ(44, 42, 3, "#2F8FD0"))
tile(17, 1, path(crown_p, GOLD) + circ(32, 40, 4, "#C23B52") + circ(20, 42, 3, "#2F8FD0") + circ(44, 42, 3, "#2FA86A"))
tile(5, 28, path("M10 52 L10 18 L22 34 L28 12 L36 34 L42 12 L48 34 L54 18 L54 52 Z", "#5A6572") + rect(10, 46, 44, 8, "#3A424D", 1)
     + circ(32, 24, 5, "#FFF4C0") + circ(18, 40, 2.4, "#FFF4C0") + circ(46, 40, 2.4, "#FFF4C0"))
tile(5, 5, path("M10 44 Q10 24 32 24 Q54 24 54 44 Z", "#4A3A2A") + line(18, 36, 46, 36, "#6A5440", 2))
tile(5, 6, path("M12 22 L52 26 L50 44 L10 40 Z", "#9A4A3A") + line(20, 30, 44, 34, "#C8745E", 2))
tile(5, 7, rect(16, 22, 32, 24, "#E8DFA8", 2) + line(16, 34, 48, 34, "#B8AE76", 2))
tile(5, 8, path("M24 56 L24 30 L28 22 L28 14 L36 14 L36 22 L40 30 L40 56 Z", "#3C8FA8") + rect(26, 8, 12, 8, WOOD, 1))
tile(1, 21, poly(((22, 14), (46, 12), (54, 34), (38, 54), (14, 40)), MITH_L) + path("M22 14 L38 54 M46 12 L14 40", "none", MITH_D, 1.6))
tile(12, 10, circ(22, 40, 12, "#7C8493") + circ(42, 40, 12, "#9A6A3E") + circ(32, 24, 11, "#E6B83A"))
tile(0, 31, rect(12, 8, 40, 48, "#E9DDB4", 2) + "".join(line(18, y, 46, y, "#9A8A5A", 2) for y in (18, 28, 38, 48)))


def skeleton(col):
    return (circ(32, 18, 10, col) + line(32, 28, 32, 52, col, 5) + "".join(line(22, y, 42, y, col, 3.4) for y in (34, 42, 50))
            + circ(28, 17, 2.4, OUT_LINE, None) + circ(36, 17, 2.4, OUT_LINE, None))


tile(3, 28, skeleton("#B7B28F"))
tile(3, 29, skeleton(BONE))
tile(3, 30, skeleton("#D8E2D6"))


# ---------------------------------------------------------------- creatures
def humanoid(body, head, weapon=None, big=1.0, cape=None, kind="man"):
    """A figure with torso, belt, legs and boots, hands, a face, and a head-piece by kind:
    man (hair), orc (horned helm, shield), troll (hunched, tusks, heavy brow), elf (circlet), dark (hood)."""
    dark = lambda c: c  # tones come in as flat colours; shading adds the depth
    parts = []
    if cape:
        parts.append(path("M20 24 L44 24 L51 58 L13 58 Z", cape))
    hunch = 4 if kind in ("orc", "troll") else 0
    parts += [rect(24, 44, 6, 14, WOOD_D, 2), rect(34, 44, 6, 14, WOOD_D, 2),            # legs
              rect(22, 56, 9, 5, "#2A2118", 2), rect(33, 56, 9, 5, "#2A2118", 2),         # boots
              path(f"M22 28 Q32 {20 + hunch} 42 28 L44 48 L20 48 Z", body),               # torso
              rect(20, 43, 24, 4, LEATHER_D, 1), rect(29, 42, 6, 6, GOLD, 1),             # belt, buckle
              line(23, 29, 14, 44, body, 6), line(41, 29, 50, 44, body, 6),               # arms
              circ(14, 45, 3.2, head), circ(50, 45, 3.2, head)]                           # hands
    if kind in ("orc", "troll"):
        parts.append(path("M16 30 Q12 40 18 48 L26 44 L24 30 Z", LEATHER_D))             # shield on the arm
        parts.append(circ(20, 39, 3, STEEL_L, None))
    if kind == "man":
        parts.append(path("M26 36 L32 40 L38 36", "none", STEEL_D, 2))
    parts.append(circ(32, 17 + hunch / 2, 9 * big, head))
    if kind == "orc":
        parts += [poly(((24, 11), (20, 2), (28, 9)), BONE), poly(((40, 11), (44, 2), (36, 9)), BONE),
                  path("M24 12 Q32 6 40 12 L40 16 L24 16 Z", STEEL_D)]
    if kind == "troll":
        parts += [path("M24 12 L40 12 L40 15 L24 15 Z", "#2A2118", None), poly(((27, 24), (28, 29), (30, 24)), BONE), poly(((34, 24), (36, 29), (37, 24)), BONE)]
    if kind == "elf":
        parts.append(path("M25 11 Q32 6 39 11", "none", GOLD, 2.4))
    if kind == "dark":
        parts.append(path("M22 22 Q22 4 32 4 Q42 4 42 22 L36 18 L28 18 Z", body))
    face_y = 17 + hunch / 2
    parts += [circ(28, face_y, 1.8, "#FFF4C0" if kind != "man" else OUT_LINE, None), circ(36, face_y, 1.8, "#FFF4C0" if kind != "man" else OUT_LINE, None),
              line(29, face_y + 5, 35, face_y + 5, OUT_LINE, 1.6)]
    if weapon:
        parts.append(weapon)
    return "".join(parts)


tile(13, 0, humanoid("#5C7FC4", "#E8C9A4", line(52, 52, 52, 18, STEEL_L, 3.6) + line(47, 42, 57, 42, GOLD, 3.6), cape="#2E4A8A"))
for col, (body, head) in {25: ("#6B8E4E", "#9CB46C"), 26: ("#6B8E4E", "#9CB46C"), 27: ("#5E7C44", "#8FA862"), 28: ("#6B8E4E", "#9CB46C"),
                          29: ("#5A7A44", "#8FA862"), 30: ("#7A5A3A", "#9CB46C"), 31: ("#8A3A3A", "#9CB46C")}.items():
    tile(7, col, humanoid(body, head, line(50, 54, 54, 22, STEEL, 3.4) if col != 26 else path("M50 18 Q60 32 50 46", "none", WOOD, 3), kind="orc"))
tile(8, 8, humanoid("#8A3A3A", "#9CB46C", line(50, 54, 54, 14, STEEL_L, 4), 1.1, kind="orc"))
tile(8, 7, humanoid("#8A3A3A", "#9CB46C", line(50, 54, 54, 14, STEEL_L, 4), 1.1, kind="orc"))
for col, (b, h) in {12: ("#8AA0B8", "#C8D8E8"), 13: ("#7A6A58", "#A89880"), 14: ("#5E6A5A", "#8A9884"), 15: ("#58606E", "#8A94A4"), 16: ("#4A3A3A", "#8A7A70")}.items():
    tile(9, col, humanoid(b, h, line(52, 56, 52, 18, STEEL_D, 5), 1.25, kind="troll"))


def beast(col, ear=True):
    return (path("M10 40 Q12 26 28 26 L44 26 Q52 22 58 30 L56 40 Q50 36 44 40 L44 54 L38 54 L38 44 L22 44 L22 54 L16 54 L16 44 Z", col)
            + (poly(((46, 26), (48, 16), (52, 28)), col) if ear else "") + circ(52, 32, 1.8, "#FFE48A", None))


tile(8, 17, beast("#6A6E78"))
tile(8, 18, beast("#E6EAF0"))
tile(8, 20, beast("#5E4A3E"))
tile(8, 21, beast("#4A3A32"))


def spider(col, size=1.0):
    legs = "".join(path(f"M32 32 Q{32 + dx * 22} {32 + dy * 12} {32 + dx * 28} {32 + dy * 26}", "none", col, 3) for dx in (-1, 1) for dy in (-2, -1, 1, 2))
    return legs + circ(32, 34, 11 * size, col) + circ(32, 22, 6 * size, col) + circ(30, 21, 1.4, "#E85A5A", None) + circ(34, 21, 1.4, "#E85A5A", None)


for col, c in {1: "#6A5A7A", 2: "#7A4A4A", 3: "#8A8A98", 4: "#9A6A5A", 5: "#3A3248", 6: "#4A3A32", 7: "#2E2A3A", 9: "#1E1A28"}.items():
    tile(7, col, spider(c, 1.15 if col > 6 else 1.0))


def bat(col):
    return (path("M32 30 Q20 14 4 20 Q12 26 10 36 Q18 30 24 38 Q28 32 32 40 Q36 32 40 38 Q46 30 54 36 Q52 26 60 20 Q44 14 32 30 Z", col) + circ(32, 32, 6, col))


tile(7, 14, bat("#4A3A5A"))
tile(8, 10, bat("#2A2438"))
tile(6, 27, bat("#2E2E3A"))

tile(10, 16, humanoid("#8A2E2E", "#D8864A", line(52, 56, 52, 14, "#3A3F4A", 6), 1.3, "#3A1A1A", kind="orc"))
tile(10, 18, humanoid("#1E1822", "#4A3A52", line(52, 56, 52, 10, "#4A4458", 7), 1.2, "#120E16", kind="dark")
     + path("M22 8 L26 -2 L32 6 L38 -2 L42 8 Z", "#5A6572") + circ(32, 7, 2, "#FFF4C0", None))


# ---------------------------------------------------------------- the rest of the monsters
EYE = "#FFE48A"
RED_EYE = "#FF5A4A"


def serpent(col, belly, size=1.0, crest=None):
    w = 7 * size
    body = path("M10 52 Q4 36 22 36 Q40 36 34 24 Q30 12 44 12 Q56 12 54 22", "none", OUT_LINE, w + 4)
    return (body + path("M10 52 Q4 36 22 36 Q40 36 34 24 Q30 12 44 12 Q56 12 54 22", "none", col, w)
            + path("M10 52 Q4 36 22 36 Q40 36 34 24", "none", belly, w * 0.35, ) + circ(52, 20, 5.5 * size, col)
            + circ(54, 18, 1.6, EYE, None) + path("M57 24 L62 28 M57 24 L62 22", "none", RED_EYE, 1.8)
            + (poly(((46, 8), (50, 2), (54, 10)), crest) if crest else ""))


for col, (c, b) in {24: ("#4A7AC4", "#9ABCE8"), 25: ("#C44A4A", "#E8A09A"), 26: ("#4AA45A", "#9AD8A4"), 27: ("#3A3A48", "#6A6A7C")}.items():
    tile(8, col, serpent(c, b))
for col, (c, b) in {28: ("#3A5EC4", "#B4C8F4"), 29: ("#C42E4A", "#F4A0B0"), 30: ("#2EA46A", "#A0F0C4"), 31: ("#8A4AC4", "#D4B0F4")}.items():
    tile(8, col, serpent(c, b, 1.1, GOLD))
for col, (c, b) in {0: ("#B8C0CC", "#F0F4FA"), 1: ("#2A46A0", "#9AB0F0"), 2: ("#A02040", "#F090A0"), 3: ("#1E8A58", "#90E8B8"), 4: ("#7236A8", "#C8A0F0"), 5: ("#D0D8E4", "#FFFFFF")}.items():
    tile(9, col, serpent(c, b, 1.3, GOLD_L))


def dragon(col, belly, size=1.0, wings=True, flame=None):
    parts = []
    if wings:
        parts.append(path("M30 28 Q14 4 2 14 Q8 22 6 34 Q16 28 22 36 Q28 32 32 38 Z", col))
        parts.append(path("M34 28 Q50 4 62 14 Q56 22 58 34 Q48 28 42 36 Q36 32 32 38 Z", col))
    parts += [path("M6 54 Q18 56 22 46 L30 46 Q32 58 28 60", col), path("M6 54 Q2 50 8 48", "none", col, 4)]
    parts += [path("M16 48 Q14 32 28 28 Q40 24 46 28 Q52 22 58 28 L58 34 Q52 32 48 36 Q46 46 40 50 L40 60 L32 60 L32 52 L22 52 L22 60 L14 60 Z", col),
              path("M24 44 Q32 50 42 44 L40 50 Q32 54 24 50 Z", belly, None),
              poly(((46, 28), (48, 20), (52, 28)), BONE), poly(((52, 26), (56, 18), (58, 28)), BONE),
              circ(54, 30, 1.8, EYE, None)]
    parts += [poly(((20 + i * 8, 34 - i), (23 + i * 8, 28 - i), (26 + i * 8, 34 - i)), belly, None) for i in range(3)]
    if flame:
        parts.append(path("M58 32 Q62 30 62 34 Q58 36 58 34", flame, None))
    return "".join(parts)


for col, (c, b, sz, fl) in {26: ("#D2452A", "#F0A060", 1, 0), 27: ("#B83A22", "#E89050", 1, 0), 28: ("#8A2A1A", "#D88040", 1, 1),
                            29: ("#5A8AC4", "#C8E0F4", 1, 0), 30: ("#3A66A8", "#B0D0F0", 1, 1), 31: ("#7A8A4A", "#D8D098", 1, 0)}.items():
    tile(9, col, dragon(c, b))
for col, (c, b) in {0: ("#D8A82A", "#FFE48A"), 1: ("#5A4A6A", "#A090B0"), 2: ("#1E1A22", "#5A5060"), 3: ("#6A8A3A", "#C0D890")}.items():
    tile(10, col, dragon(c, b))
for col, c in {4: "#C45A2A", 5: "#3A6AC4", 6: "#7A5A8A", 7: "#4A9A5A", 8: "#8A8A98", 9: "#C4A02A"}.items():
    tile(10, col, dragon(c, "#EAD7A0", 1, True))


def balrog(col, flame):
    return (path("M20 22 Q4 6 2 24 Q10 18 20 30 Z", "#2A1A22") + path("M44 22 Q60 6 62 24 Q54 18 44 30 Z", "#2A1A22")
            + path("M20 26 Q32 18 44 26 L48 52 L38 52 L38 62 L26 62 L26 52 L16 52 Z", col)
            + path("M24 14 Q32 6 40 14 L42 24 L22 24 Z", col) + poly(((24, 14), (20, 4), (28, 12)), BONE) + poly(((40, 14), (44, 4), (36, 12)), BONE)
            + circ(28, 18, 2.2, EYE, None) + circ(36, 18, 2.2, EYE, None)
            + path("M50 50 Q58 30 54 14 Q62 22 58 36 Q62 44 54 56 Z", flame) + line(8, 50, 8, 12, "#6A6A78", 3))


for col, (c, f) in {10: ("#4A1A1A", "#FF8A2A"), 11: ("#2A1A3A", "#C44AFF"), 12: ("#161418", "#6A7AFF"), 13: ("#5A2A1A", "#FFC42A"), 14: ("#6A1A1A", "#FF4A2A"), 15: ("#2A0A0A", "#FFE08A")}.items():
    tile(10, col, balrog(c, f))


def wraith(col, glow, tattered=False):
    hem = " L16 54 L22 60 L28 54 L34 60 L40 54 L46 60 L52 54" if tattered else " L52 60"
    return (path(f"M32 6 Q16 8 16 28 L10 60{hem} L48 28 Q48 8 32 6 Z", col)
            + path("M24 16 Q32 10 40 16 L40 28 Q32 34 24 28 Z", "#0A0810", None)
            + circ(28, 22, 2.4, glow, None) + circ(36, 22, 2.4, glow, None)
            + path("M18 36 L10 50 M46 36 L54 50", "none", col, 5) + circ(9, 52, 2.6, glow, None) + circ(55, 52, 2.6, glow, None))


for col, (c, g) in {10: ("#6A6A84", "#9AF0FF"), 11: ("#8A8A6A", "#C8F0A0"), 12: ("#5A6A5A", "#8AFFA0"), 13: ("#7A6A8A", "#E0A0FF"),
                    20: ("#3A3A58", "#80C0FF"), 21: ("#2E2E40", "#C0C0FF"), 22: ("#4A4A60", "#FFFFFF"), 23: ("#1A1A26", "#FF5A4A"), 24: ("#9AA0B8", "#E0F0FF")}.items():
    tile(7, col, wraith(c, g, tattered=col in (11, 21, 24)))
tile(8, 11, wraith("#5A6A7A", "#FFE48A"))
tile(8, 16, wraith("#3A2A3A", "#FF5A4A", tattered=True))


def vampire(col, cape, big=1.0):
    return (path("M12 58 L20 22 L32 30 L44 22 L52 58 Z", cape)
            + humanoid(col, "#E8E0E8", None, big, None, kind="man")
            + poly(((29, 24), (30, 29), (31, 24)), "#FFFFFF", None) + poly(((33, 24), (34, 29), (35, 24)), "#FFFFFF", None)
            + circ(28, 17, 1.8, RED_EYE, None) + circ(36, 17, 1.8, RED_EYE, None))


for col, (b, cape, sz) in {15: ("#4A3A5A", "#6A2A3A", 1), 16: ("#3A2A4A", "#7A1A2A", 1.05), 17: ("#2A1A3A", "#8A1A2A", 1.1), 18: ("#2E2038", "#A02030", 1.1), 19: ("#6A5A3A", "#3A2A1A", 1.05)}.items():
    tile(7, col, vampire(b, cape, sz))


def thrall(col, skin, shackle=True):
    return (humanoid(col, skin, None, 1.0, None, kind="man")
            + (line(12, 46, 22, 48, STEEL_D, 3) + line(42, 48, 52, 46, STEEL_D, 3) if shackle else ""))


tile(8, 1, thrall("#6A5A48", "#E0B890"))
tile(8, 2, thrall("#5A6A58", "#E8D0B0"))
tile(12, 26, thrall("#7A6A58", "#E0B890", False))
tile(12, 27, thrall("#6A7A68", "#E8D0B0", False))
tile(8, 0, humanoid("#5A2E2E", "#9CB46C", line(52, 56, 52, 14, STEEL_D, 4) + path("M46 18 Q36 20 36 30", "none", "#3A2A1E", 2), 1.1, None, kind="orc"))
for col, (b, h, cape) in {3: ("#7A2A2A", "#8A9E5A", "#3A1A1A"), 4: ("#2E2E3A", "#7A8A5A", "#1A1A22"), 5: ("#5A3A2A", "#9A8A5A", "#2A1A12"), 6: ("#6A3A5A", "#A0A86A", "#2A1A26")}.items():
    tile(8, col, humanoid(b, h, line(52, 56, 52, 12, "#3A3F4A", 7), 1.35, cape, kind="orc"))
for col, (b, h) in {6: ("#8A3A2A", "#D8B088"), 7: ("#6A4A2A", "#D8B088"), 8: ("#3A3A4A", "#D8B088"), 9: ("#6A1A1A", "#D8B088"), 10: ("#1E1E2A", "#D8B088")}.items():
    tile(9, col, humanoid(b, h, (line(52, 56, 52, 18, STEEL, 3.6) if col != 7 else path("M50 18 Q60 32 50 46", "none", WOOD, 3)), 1.0, "#3A1A1A" if col > 8 else None, kind="man"))
tile(9, 11, humanoid("#4A5A8A", "#E8D8C0", line(52, 56, 52, 14, STEEL_L, 3.6), 1.0, "#26305A", kind="elf"))


def giant(col, skin):
    return humanoid(col, skin, line(54, 60, 54, 10, WOOD_D, 8) + circ(54, 10, 7, "#6A6A72"), 1.35, None, kind="troll")


tile(9, 18, giant("#6A5A48", "#B89A78"))
tile(9, 19, giant("#4A5A6A", "#A8B0B8"))
tile(9, 20, giant("#6A3A2A", "#C09070"))


def cat(col, mark, big=1.0):
    return (path("M6 44 Q2 30 12 26 L16 34 Q18 28 30 28 L46 28 Q50 22 56 26 L58 36 Q52 34 50 38 L50 54 L44 54 L44 44 L22 44 L22 54 L16 54 L16 44 Z", col)
            + poly(((48, 26), (48, 16), (54, 26)), col) + poly(((54, 26), (58, 17), (60, 28)), col)
            + circ(55, 31, 1.8, EYE, None) + line(6, 44, 6, 22, mark, 3) + path("M20 34 L24 40 M28 34 L32 40 M36 34 L40 40", "none", mark, 2))


tile(9, 21, humanoid("#5A4A3A", "#C8A070", line(52, 56, 52, 18, STEEL, 3.6), 1.0, None, kind="man") + poly(((24, 12), (22, 4), (29, 10)), "#C8A070") + poly(((40, 12), (42, 4), (35, 10)), "#C8A070"))
tile(9, 22, humanoid("#1E1E2A", "#8A7A5A", line(52, 56, 52, 18, STEEL_D, 3.2), 1.0, "#12121A", kind="dark"))
tile(9, 23, cat("#4A3A3A", "#2A2020"))
tile(9, 24, cat("#6A5A4A", "#2A2020", 1.1))
tile(9, 25, cat("#2E2A3A", "#8A5ACA", 1.2))


def wolf(col, eye=EYE, scale=1.0):
    return (path("M6 40 Q8 28 26 28 L44 28 Q50 20 58 26 L60 34 Q54 32 50 36 L50 54 L44 54 L44 44 L22 44 L22 54 L16 54 L16 42 Q8 46 4 42 Z", col)
            + poly(((46, 28), (48, 16), (54, 28)), col) + circ(55, 31, 2, eye, None)
            + path("M52 38 Q56 42 52 44", "none", "#FFFFFF", 2) + path("M8 38 Q0 36 2 26", "none", col, 4))


tile(8, 19, wolf("#5A4A4A", RED_EYE))
tile(8, 22, wolf("#2A2428", RED_EYE))
tile(8, 23, wolf("#6A1A1A", "#FF8A2A"))
tile(11, 12, wolf("#E6EAF0", "#6AA0FF"))


def horror(col, eye, arms=5):
    tent = "".join(path(f"M32 38 Q{32 + 20 * (i - arms / 2)} {58 - 4 * abs(i - arms / 2)} {20 + i * 24 / arms} 62", "none", col, 4) for i in range(arms))
    return tent + circ(32, 34, 17, col) + circ(26, 30, 4, eye, None) + circ(38, 30, 4, eye, None) + circ(26, 30, 1.6, OUT_LINE, None) + circ(38, 30, 1.6, OUT_LINE, None)


for col, (c, e) in {12: ("#3A2A4A", "#FF5A4A"), 13: ("#4A5A3A", "#E0FF8A"), 14: ("#5A2A4A", "#FFE48A"), 15: ("#2A3A5A", "#8AE0FF")}.items():
    tile(8, col, horror(c, e, 6))
tile(7, 0, "".join(path(f"M32 30 Q{32 + dx * 24} {30 + dy * 14} {32 + dx * 30} {30 + dy * 28}", "none", "#1A1420", 4) for dx in (-1, 1) for dy in (-2, -1, 1, 2))
     + circ(32, 34, 17, "#1A1420") + circ(32, 20, 9, "#1A1420") + circ(28, 19, 2.4, RED_EYE, None) + circ(36, 19, 2.4, RED_EYE, None) + path("M24 38 Q32 44 40 38", "none", "#6A2A5A", 3))
tile(7, 8, spider("#2A2230", 1.1) + circ(32, 34, 3, "#8A2A5A", None))
tile(8, 9, spider("#8A8A2A", 0.7) + path("M10 20 Q16 16 24 22 M54 20 Q48 16 40 22", "none", "#CFE8F0", 4))


def plant(col, leaf):
    return (rect(28, 34, 8, 26, "#5A3A22", 2) + "".join(path(f"M32 {44 - i * 8} Q{32 + d * 20} {34 - i * 8} {32 + d * 22} {24 - i * 8}", "none", leaf, 4) for i, d in ((0, 1), (0, -1), (1, 1), (1, -1)))
            + circ(32, 24, 12, col) + circ(28, 22, 2, EYE, None) + circ(36, 22, 2, EYE, None) + path("M26 30 L29 33 L32 30 L35 33 L38 30", "none", OUT_LINE, 2))


for col, (c, l) in {29: ("#4A7A3A", "#6AA04A"), 30: ("#5A5A2A", "#8A8A3A"), 31: ("#2A3A2A", "#4A6A3A")}.items():
    tile(6, col, plant(c, l))
tile(6, 28, bat("#1A1820") + circ(32, 32, 8, "#1A1820") + poly(((38, 30), (46, 33), (38, 36)), "#C8A02A"))
tile(6, 26, bat("#8A6A3A") + poly(((38, 30), (48, 33), (38, 37)), GOLD) + circ(33, 29, 2, EYE, None))
tile(6, 24, circ(32, 32, 14, "#C8CCD8") + circ(32, 32, 7, "#2A2E48") + circ(32, 32, 3, EYE, None) + "".join(line(32, 32, 32 + 26 * dx, 32 + 26 * dy, "#C8CCD8", 3) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))))
tile(6, 25, path("M14 56 L14 34 L8 22 L20 26 L22 14 L32 20 L42 14 L44 26 L56 22 L50 34 L50 56 Z", "#6A6E7A") + circ(26, 32, 3, RED_EYE, None) + circ(38, 32, 3, RED_EYE, None) + path("M24 44 L28 48 L32 44 L36 48 L40 44", "none", OUT_LINE, 2.4))


def ent(col, leaf):
    return (path("M24 60 L26 38 L18 28 L22 14 L42 14 L46 28 L38 38 L40 60 Z", col) + path("M22 24 Q4 20 2 34 M42 24 Q60 20 62 34", "none", col, 6)
            + circ(14, 12, 10, leaf) + circ(32, 6, 11, leaf) + circ(50, 12, 10, leaf) + circ(28, 24, 2.2, EYE, None) + circ(36, 24, 2.2, EYE, None))


tile(11, 9, ent("#6A4A2A", "#3A8A3A"))
tile(11, 10, ent("#7A5A3A", "#6AA84A"))


def eagle(col):
    return (path("M32 30 Q16 8 2 12 Q10 22 6 34 Q18 28 26 38 Z", col) + path("M32 30 Q48 8 62 12 Q54 22 58 34 Q46 28 38 38 Z", col)
            + path("M24 26 Q32 20 40 26 L38 52 L26 52 Z", col) + circ(32, 20, 7, "#F4F0E8") + poly(((36, 19), (46, 22), (36, 25)), GOLD) + circ(33, 18, 1.8, OUT_LINE, None))


tile(11, 11, eagle("#C8B488"))
tile(10, 17, humanoid("#1A1218", "#3A2A32", line(52, 56, 52, 8, "#4A4458", 6), 1.35, "#0E0A0E", kind="dark"))
tile(10, 19, humanoid("#E6D8A0", "#F0E0C8", line(52, 56, 52, 10, GOLD, 4), 1.1, "#B89A3A", kind="elf") + path("M22 6 L26 -2 L32 4 L38 -2 L42 6 Z", GOLD))
tile(11, 8, humanoid("#E8E0F4", "#F8F0E8", line(52, 56, 52, 12, GOLD_L, 3.4), 1.05, "#A8A0D0", kind="elf") + circ(32, 7, 2.4, "#FFFFFF", None))
tile(11, 4, humanoid("#0A080C", "#2A2028", line(52, 58, 52, 4, "#3A3A48", 8), 1.5, "#050407", kind="dark") + path("M20 8 L24 -2 L30 6 L34 -2 L38 6 L44 -2 L44 10 Z", "#4A4A58") + circ(32, 7, 3, "#FFF4C0", None))


# ---------------------------------------------------------------- depth: shading applied to every drawn tile
def blur(a, radius):
    return np.asarray(Image.fromarray((a * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(radius)), dtype=np.float32) / 255


def shade(tile_img, seed):
    """Light from the top left: bevel the shapes from their blurred alpha, add a vertical sheen, cast a soft shadow,
    and roughen opaque tiles with fine grain."""
    px = np.asarray(tile_img, dtype=np.float32)
    rgb, alpha = px[..., :3], px[..., 3] / 255
    relief = blur(alpha, 3.0) * 4
    gy, gx = np.gradient(relief)
    lit = np.clip(1 - (gx + gy) * 0.9, 0.7, 1.35)
    sheen = np.linspace(1.10, 0.86, tile_img.height, dtype=np.float32)[:, None]
    grain = 1 + (np.random.default_rng(seed).random(alpha.shape, dtype=np.float32) - 0.5) * 0.10 * (alpha.mean() > 0.97)
    body = np.clip(rgb * (lit * sheen * grain)[..., None], 0, 255)
    shadow = np.roll(blur(alpha, 2.6), (4, 3), (0, 1)) * 0.55
    out_a = alpha + (1 - alpha) * shadow
    out_rgb = body * alpha[..., None]            # shadow pixels stay black
    return Image.fromarray(np.dstack([out_rgb / np.maximum(out_a, 1e-4)[..., None] * (alpha > 0)[..., None] + 0 * body, out_a * 255]).clip(0, 255).astype(np.uint8), "RGBA")

# ---------------------------------------------------------------- output
def render():
    body = "".join(f'<svg x="{c * T}" y="{r * T}" width="{T}" height="{T}" viewBox="0 0 64 64">{b}</svg>' for (r, c), b in TILES.items())
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="{COLS * T}" height="{ROWS * T}" viewBox="0 0 {COLS * T} {ROWS * T}">{body}</svg>'
    png = subprocess.run(["rsvg-convert", "-w", str(COLS * T), "-h", str(ROWS * T)], input=svg.encode(), capture_output=True, check=True).stdout
    return Image.open(io.BytesIO(png)).convert("RGBA")


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "lib-silq/tiles/narsil/64x64.png"
    base = Image.open(SRC).convert("RGBA").resize((COLS * T, ROWS * T), Image.NEAREST)
    drawn = render()
    for (r, c) in TILES:
        box = (c * T, r * T, (c + 1) * T, (r + 1) * T)
        base.paste(shade(drawn.crop(box), r * COLS + c), box)
    import os
    os.makedirs(os.path.dirname(out), exist_ok=True)
    base.save(out, optimize=True)
    print(f"{len(TILES)} tiles drawn -> {out}")


if __name__ == "__main__":
    main()
