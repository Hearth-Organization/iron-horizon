"""Bridges (Dec 4, the owner: "have bridges over water, over a few canyons ... show off our tunnels, bridges and
scenery"; track plan step 5). Our own plain designs of the standard US railroad bridge types, built to real sizes:

  Bridges/DeckGirder80        an 80 ft deck plate girder span: two 8 ft riveted girders 6 ft 6 in apart, stiffeners,
                              cross frames, bottom laterals, bearing shoes; open deck of 10 by 12 in bridge ties at
                              14 in with guard timbers (the rails are the track's)
  Bridges/DeckGirderTies80    its bridge ties and guard timbers (own material)
  Bridges/ThroughTruss160     a 160 ft Pratt through truss: six 26 ft 8 in panels, 30 ft deep, trusses 17 ft apart,
                              floor beams and stringers under the deck, top laterals, portals and sway frames
  Bridges/ThroughTrussTies160 its bridge ties and guard timbers
  Bridges/SteelTower          a steel viaduct tower bent: two battered column pairs braced in X panels, 10 m tall as
                              built (the game stretches it to the ground), a 30 ft tower span's girders on top
  Bridges/ConcretePier        a tapered concrete pier with its cap, 1 m tall as built (stretched to the ground)
  Bridges/Abutment            a concrete abutment with wing walls, the bridge seat at the top
  Bridges/Handrail80, Bridges/Handrail160   a walkway and handrail along one side (track workers' safety)
Span frame: x along the track from the span's start (0) to its end, y left, z up, z = 0 the rail top.

Also picks where the line needs bridges (the ground far below the rails, or water), lays out the spans and piers,
and writes Gem/Source/Sim/BridgeData.h. make_world.py's ground then leaves the valley under each bridge as it is (no
fill there), with an abutment's fill at each end.

Run from the repo root with Blender's Python: python3 Tools/make_bridges.py [pick]
"""
import json
import math
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "roster"))
import make_world as mw  # noqa: E402
try:
    import kit  # noqa: E402  (Blender's Python: only the models need it)
except ImportError:
    kit = None

ROOT = mw.ROOT
IN, FT = 0.0254, 0.3048
RAIL_H = 7.3125 * IN
PLATE = 0.016
TIE_TOP = -RAIL_H - PLATE                 # the bridge ties' tops (the rails sit on their plates)
TIE_D = 12 * IN                           # 10 by 12 in bridge ties, 10 ft long, 14 in centres
GIRDER = 80 * FT
TRUSS = 160 * FT                          # two girder spans' worth, so a truss drops into any girder viaduct
TOWER = 30 * FT
KINDS = ("girder", "truss", "tower")


# ---------------------------------------------------------------- the kit

def bridge_deck(length, y_bearers, name):
    """The open deck: bridge ties across the bearers, guard timbers outside the rails, a little gap at each end."""
    t = kit.Mesh(1.0)
    x = 0.20
    while x < length - 0.2:
        t.box(x - 5 * IN, x + 5 * IN, -5 * FT, 5 * FT, TIE_TOP - TIE_D, TIE_TOP)
        x += 14 * IN
    for y in (-1.0, 1.0):                                               # guard timbers, 6 by 8 in, bolted down
        t.box(0.05, length - 0.05, y * (0.98) - 3 * IN, y * (0.98) + 3 * IN, TIE_TOP, TIE_TOP + 6 * IN)
    t.save("Bridges", name)


def deck_girder():
    L = GIRDER
    d = 8 * FT
    top = TIE_TOP - TIE_D
    bot = top - d
    m = kit.Mesh(1.0)
    for yc in (-39 * IN, 39 * IN):                                      # girder centres 6 ft 6 in apart
        fl = 18 * IN
        m.box(0.0, L, yc - fl / 2, yc + fl / 2, top - 1.5 * IN, top)        # top flange (with its cover plate)
        m.box(0.0, L, yc - fl / 2, yc + fl / 2, bot, bot + 1.5 * IN)        # bottom flange
        m.box(0.0, L, yc - 0.25 * IN, yc + 0.25 * IN, bot, top)             # web
        for side in (-1, 1):                                            # flange angles along the web
            m.box(0.0, L, yc + side * 0.25 * IN, yc + side * 6 * IN, top - 2.5 * IN, top - 1.5 * IN)
            m.box(0.0, L, yc + side * 0.25 * IN, yc + side * 6 * IN, bot + 1.5 * IN, bot + 2.5 * IN)
        x = 0.4
        while x < L - 0.3:                                              # stiffener angles, both faces
            for side in (-1, 1):
                m.box(x - 2 * IN, x + 2 * IN, yc + side * 0.25 * IN, yc + side * 5 * IN, bot + 2.5 * IN, top - 2.5 * IN)
            x += 5 * FT
        for x0 in (0.0, L - 0.6):                                       # bearing shoes
            m.box(x0 + 0.05, x0 + 0.55, yc - 0.3, yc + 0.3, bot - 0.15, bot)
    # cross frames every 16 ft: X bracing between the girders, top and bottom struts
    x = 0.3
    while x < L:
        for z0, z1 in ((bot + 0.1, top - 0.1), (top - 0.1, bot + 0.1)):
            steps = 10
            for k in range(steps):
                ya = -39 * IN + 78 * IN * k / steps
                yb = -39 * IN + 78 * IN * (k + 1) / steps
                za = z0 + (z1 - z0) * k / steps
                zb = z0 + (z1 - z0) * (k + 1) / steps
                m.box(x - 0.04, x + 0.04, ya, yb, min(za, zb) - 0.04, max(za, zb) + 0.04)
        m.box(x - 0.05, x + 0.05, -39 * IN, 39 * IN, bot + 0.05, bot + 0.15)
        x += 16 * FT if x + 16 * FT < L else L
    # bottom laterals: a zig-zag of angles in the bottom flanges' plane
    n = 10
    for k in range(n):
        xa, xb = L * k / n, L * (k + 1) / n
        ya, yb = (-39 * IN, 39 * IN) if k % 2 == 0 else (39 * IN, -39 * IN)
        steps = 8
        for j in range(steps):
            x0 = xa + (xb - xa) * j / steps
            x1 = xa + (xb - xa) * (j + 1) / steps
            y0 = ya + (yb - ya) * j / steps
            y1 = ya + (yb - ya) * (j + 1) / steps
            m.box(x0, x1, min(y0, y1) - 0.04, max(y0, y1) + 0.04, bot + 0.02, bot + 0.07)
    m.save("Bridges", "DeckGirder80")
    bridge_deck(L, (-39 * IN, 39 * IN), "DeckGirderTies80")
    handrail(L, "Handrail80", top)
    return bot


def beam(m, p, q, w, h):
    """A box of section w (sideways) by h from p to q (3D points), oriented with its height roughly vertical."""
    p, q = np.array(p, float), np.array(q, float)
    ax = q - p
    L = np.linalg.norm(ax)
    ax /= L
    up = np.array([0, 0, 1.0])
    if abs(ax @ up) > 0.95:
        up = np.array([1.0, 0, 0])
    side = np.cross(up, ax)
    side /= np.linalg.norm(side)
    up = np.cross(ax, side)
    corners = []
    for s, u in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        corners.append(side * s * w / 2 + up * u * h / 2)
    a = [tuple(p + c) for c in corners]
    b = [tuple(q + c) for c in corners]
    # four sides and two ends, faces out
    for i in range(4):
        j = (i + 1) % 4
        m.quad(a[i], a[j], b[j], b[i])
    m.quad(a[3], a[2], a[1], a[0])
    m.quad(b[0], b[1], b[2], b[3])


def through_truss():
    L = TRUSS
    panels = 6
    P = L / panels
    H = 30 * FT
    Y = 8.5 * FT                                                       # trusses 17 ft apart
    floor = TIE_TOP - TIE_D                                             # stringer tops
    fb = floor - 3 * FT                                                 # floor beams under the stringers
    bot = fb - 1.2                                                      # bottom chord (with the floor beams hung inside)
    topz = bot + H
    m = kit.Mesh(1.0)
    for y in (-Y, Y):
        # bottom chord (eyebars), top chord and inclined end posts
        beam(m, (0, y, bot), (L, y, bot), 0.45, 0.7)
        beam(m, (P, y, topz), (L - P, y, topz), 0.55, 0.75)
        beam(m, (0, y, bot), (P, y, topz), 0.55, 0.75)
        beam(m, (L, y, bot), (L - P, y, topz), 0.55, 0.75)
        for k in range(1, panels):                                      # verticals
            beam(m, (k * P, y, bot), (k * P, y, topz if 0 < k < panels else bot), 0.40, 0.45)
        for k in range(1, panels - 1):                                  # Pratt diagonals, sloping down toward the middle
            if k < panels / 2:
                beam(m, (k * P, y, topz), ((k + 1) * P, y, bot), 0.30, 0.35)
            else:
                beam(m, ((k + 1) * P, y, topz), (k * P, y, bot), 0.30, 0.35)
        for x0 in (0.0, L - 0.8):                                       # bearings (a pin shoe and a roller nest)
            m.box(x0, x0 + 0.8, y - 0.5, y + 0.5, bot - 0.6, bot - 0.35)
    for k in range(0, panels + 1):                                      # floor beams at the panel points
        x = k * P
        beam(m, (x, -Y, fb), (x, Y, fb), 0.35, 1.0)
        if 0 < k < panels:                                              # top struts and sway frames
            beam(m, (x, -Y, topz), (x, Y, topz), 0.35, 0.45)
            beam(m, (x, -Y, topz - 0.3), (x, 0, topz - 2.0), 0.15, 0.2)
            beam(m, (x, Y, topz - 0.3), (x, 0, topz - 2.0), 0.15, 0.2)
    for x0, x1 in ((P, 2 * P), (L - P, L - 2 * P)):                     # portals over the end posts
        beam(m, (x0 - 0.0, -Y, topz - 1.6), (x0, Y, topz - 1.6), 0.25, 0.8)
    for k in range(1, panels - 1):                                      # top laterals, X in each interior panel
        beam(m, (k * P, -Y, topz + 0.2), ((k + 1) * P, Y, topz + 0.2), 0.15, 0.15)
        beam(m, (k * P, Y, topz + 0.2), ((k + 1) * P, -Y, topz + 0.2), 0.15, 0.15)
    for k in range(panels):                                             # bottom laterals
        beam(m, (k * P, -Y, bot + 0.1), ((k + 1) * P, Y, bot + 0.1), 0.12, 0.12)
        beam(m, (k * P, Y, bot + 0.1), ((k + 1) * P, -Y, bot + 0.1), 0.12, 0.12)
    for y in (-39 * IN, 39 * IN):                                       # stringers under the rails
        m.box(0.0, L, y - 0.2, y + 0.2, fb + 0.5, floor)
    m.save("Bridges", "ThroughTruss160")
    bridge_deck(L, (-39 * IN, 39 * IN), "ThroughTrussTies160")
    handrail(L, "Handrail160", floor, out=Y - 0.6)
    return bot


def handrail(L, name, deck, out=None):
    """A walkway of grating on brackets off the deck on the right side (-y), a pipe handrail outside it."""
    m = kit.Mesh(1.0)
    y0 = -(out if out is not None else 5 * FT)
    m.box(0.0, L, y0 - 0.75, y0, TIE_TOP - 0.05, TIE_TOP)               # grating
    x = 0.3
    while x < L:
        m.box(x - 0.03, x + 0.03, y0 - 0.80, y0 - 0.74, TIE_TOP, TIE_TOP + 1.07)   # posts
        m.box(x - 0.03, x + 0.03, y0 - 0.80, y0, deck - 0.6, deck - 0.5)            # brackets
        x += 8 * FT
    for z in (0.53, 1.07):
        m.box(0.0, L, y0 - 0.80, y0 - 0.74, TIE_TOP + z - 0.03, TIE_TOP + z)
    m.save("Bridges", name)


def steel_tower(girder_bot):
    """A tower bent pair, built 10 m tall from the girders' bearing level down; batter 1 in 6 across the track."""
    m = kit.Mesh(1.0)
    H = 10.0
    top = girder_bot - 0.15
    w_top = 39 * IN
    for x in (0.0, TOWER):
        for side in (-1, 1):
            beam(m, (x, side * w_top, top), (x, side * (w_top + H / 6), top - H), 0.45, 0.45)
        # X bracing in two panels across the bent, and struts
        for k in range(2):
            za, zb = top - H * k / 2, top - H * (k + 1) / 2
            wa, wb = w_top + H * k / 12, w_top + H * (k + 1) / 12
            beam(m, (x, -wa, za), (x, wb, zb), 0.12, 0.2)
            beam(m, (x, wa, za), (x, -wb, zb), 0.12, 0.2)
            beam(m, (x, -wb, zb), (x, wb, zb), 0.2, 0.25)
    for side in (-1, 1):                                                # the tower's longitudinal bracing
        for k in range(2):
            za, zb = top - H * k / 2, top - H * (k + 1) / 2
            wa, wb = w_top + H * k / 12, w_top + H * (k + 1) / 12
            beam(m, (0.0, side * wa, za), (TOWER, side * wb, zb), 0.12, 0.2)
            beam(m, (TOWER, side * wa, za), (0.0, side * wb, zb), 0.12, 0.2)
            beam(m, (0.0, side * wb, zb), (TOWER, side * wb, zb), 0.2, 0.25)
    for x in (0.0, TOWER):                                              # the footings
        for side in (-1, 1):
            w = w_top + H / 6
            m.box(x - 0.6, x + 0.6, side * w - 0.6, side * w + 0.6, top - H - 0.6, top - H + 0.3)
    m.save("Bridges", "SteelTower")


def pier():
    """1 m of shaft (scaled to the height) under a fixed cap: the game sets the shaft's scale, the cap sits on top."""
    s = kit.Mesh(2.0)
    s.box(-1.4, 1.4, -3.4, 3.4, -1.0, 0.0)                              # shaft (rounded ends left plain)
    s.save("Bridges", "ConcretePier")
    c = kit.Mesh(2.0)
    c.box(-1.6, 1.6, -3.8, 3.8, 0.0, 1.0)                               # cap: the bridge seat
    c.save("Bridges", "ConcretePierCap")


def abutment():
    """The bridge seat at x = 0 facing +x (the span), the backwall up to the deck, wing walls back into the fill."""
    a = kit.Mesh(2.0)
    seat = -4.0
    a.box(-1.5, 0.0, -3.6, 3.6, seat - 6.0, seat)                       # breast wall down into the ground
    a.box(-1.5, -0.6, -3.6, 3.6, seat, TIE_TOP - TIE_D)                 # backwall up to the deck's level
    for side in (-1, 1):                                                # wing walls flaring back at 30 degrees
        for k in range(6):
            xa, xb = -0.6 - 1.2 * k, -0.6 - 1.2 * (k + 1)
            ya = side * (3.6 + 0.6 * k)
            a.box(xb, xa, ya - 0.3, ya + 0.3, seat - 6.0 + k * 0.7, TIE_TOP - TIE_D - k * 0.5)
    a.save("Bridges", "Abutment")


def materials():
    mw.material("BridgeSteel", "metal_basecolor.png", (0.12, 0.13, 0.13), rough=0.55, metal=0.6, normal="metal_normal.png")
    mw.material("BridgeTies", "wood_basecolor.png", (0.30, 0.25, 0.21), rough=0.85, normal="wood_normal.png")
    mw.material("BridgeConcrete", "concrete_basecolor.png", (0.66, 0.64, 0.60), rough=0.9, normal="concrete_normal.png", tile=0.5)
    mw.material("BridgeGalvanised", "metal_basecolor.png", (0.55, 0.56, 0.57), rough=0.45, metal=0.8)


# ---------------------------------------------------------------- more styles (Dec 5, the owner: "for the bridges have
# MANY diffrent styles"; "the feet all most be touching the ground, well actully in the gound"). Every support is
# built from its top down (z = 0 its top) and stretched or picked by height, so its foot always goes into the ground.

GIRDER_BOT = TIE_TOP - TIE_D - 8 * FT          # a deck girder's bearings
BENT_HEIGHTS = (8, 15, 25, 35, 50, 70)         # steel viaduct bents, m from the girders' bearings to the footings
TIMBER_HEIGHTS = (4, 8, 12, 16, 22)            # timber trestle bents, m from the cap to the mudsills
TIMBER_SPAN = 14 * FT
ARCH_SPAN = 60 * FT
ARCH_SPRING = -9.0                             # the arch's springing line under the rail top
BOX_SPAN = 100 * FT
THROUGH_SPAN = 60 * FT
DECK_TRUSS = 120 * FT


def steel_bent(H):
    """A steel viaduct bent: two battered columns (1 in 6), X bracing in panels about 7 m tall, struts at each panel,
    a cap girder under the deck girders and a concrete pedestal at each foot. z = 0 its top, the feet at -H."""
    m = kit.Mesh(1.0)
    w0 = 39 * IN
    panels = max(1, int(round(H / 7.0)))
    m.box(-0.35, 0.35, -w0 - 0.5, w0 + 0.5, -0.9, 0.0)                     # cap
    w = lambda z: w0 + (-z) / 6.0
    for side in (-1, 1):
        beam(m, (0, side * w0, -0.9), (0, side * w(-H + 1.2), -H + 1.2), 0.5, 0.5)
        m.box(-0.8, 0.8, side * w(-H + 1.2) - 0.8, side * w(-H + 1.2) + 0.8, -H, -H + 1.2)   # pedestal, into the ground
    for k in range(panels):
        za = -0.9 - (H - 2.1) * k / panels
        zb = -0.9 - (H - 2.1) * (k + 1) / panels
        beam(m, (0, -w(za), za), (0, w(zb), zb), 0.16, 0.22)
        beam(m, (0, w(za), za), (0, -w(zb), zb), 0.16, 0.22)
        beam(m, (0, -w(zb), zb), (0, w(zb), zb), 0.25, 0.3)
    m.save("Bridges", f"SteelBent{H}")


def timber_bent(H):
    """A timber trestle bent: five 12 in piles (the outer two battered), a 12 by 14 in cap, sway braces crossing each
    story of about 5 m and a sash between them; the piles run on down into the ground. z = 0 the cap's top."""
    m = kit.Mesh(1.0)
    m.box(-0.18, 0.18, -2.3, 2.3, -0.36, 0.0)                             # cap
    ys = (-1.95, -0.9, 0.0, 0.9, 1.95)
    foot = lambda y: y * (1 + (H / 10.0) * (0.12 if abs(y) > 1.5 else 0.0))
    for y in ys:
        m.tube([(0, y, -0.36), (0, foot(y), -H - 2.0)], 0.155, segs=8)
    stories = max(1, int(round(H / 5.0)))
    for k in range(stories):
        za = -0.6 - (H - 0.6) * k / stories
        zb = -0.6 - (H - 0.6) * (k + 1) / stories
        fa = lambda y: y + (foot(y) - y) * (-za) / (H + 2.0)
        fb = lambda y: y + (foot(y) - y) * (-zb) / (H + 2.0)
        for x in (-0.2, 0.2):
            beam(m, (x, fa(-1.95), za), (x, fb(1.95), zb), 0.08, 0.25)
            beam(m, (x, fa(1.95), za), (x, fb(-1.95), zb), 0.08, 0.25)
            beam(m, (x, fb(-1.95) - 0.2, zb), (x, fb(1.95) + 0.2, zb), 0.08, 0.25)   # girts
    m.save("Bridges", f"TimberBent{H}")


def timber_deck():
    """One 14 ft trestle span: three 8 by 16 in stringers under each rail, the bridge ties and guard timbers on top."""
    m = kit.Mesh(1.0)
    top = TIE_TOP - TIE_D
    for yc in (-28.25 * IN, 28.25 * IN):
        for dy in (-0.25, 0.0, 0.25):
            m.box(0.0, TIMBER_SPAN, yc + dy - 0.1, yc + dy + 0.1, top - 16 * IN, top)
    m.save("Bridges", "TimberStringers14")
    bridge_deck(TIMBER_SPAN, None, "TimberTies14")
    handrail(TIMBER_SPAN, "Handrail14", top)


def arch_span():
    """A 60 ft concrete arch between two pier faces 10 ft thick: the ring, spandrel walls up to the deck, a parapet
    each side, fill and the bridge ties on top; z = 0 the rail top, the springing line at ARCH_SPRING. Built of strips
    so every face is a box's (solid, faces out)."""
    m = kit.Mesh(1.5)
    L = ARCH_SPAN
    pier = 1.5                                   # half the pier at each end belongs to this span
    a0, a1 = pier, L - pier
    half = (a1 - a0) / 2
    rise = 6.2
    R = (half ** 2 + rise ** 2) / (2 * rise)
    cx, cz = (a0 + a1) / 2, ARCH_SPRING + rise - R
    W = 2.55
    ring = 0.9
    deck = TIE_TOP - TIE_D - 0.05
    soffit = lambda x: cz + math.sqrt(max(R * R - (x - cx) ** 2, 0.0))
    n = 40
    for k in range(n):                                                    # the ring: a barrel of segments
        xa = a0 + (a1 - a0) * k / n
        xb = a0 + (a1 - a0) * (k + 1) / n
        za, zb = soffit(xa), soffit(xb)
        beam(m, (xa, 0, za + ring / 2), (xb, 0, zb + ring / 2), 2 * W, ring)
    x = 0.0
    step = 0.5
    while x < L - 1e-6:                                                   # spandrel walls and fill, in strips
        xb = min(L, x + step)
        xm = (x + xb) / 2
        z0 = ARCH_SPRING if (xm < a0 or xm > a1) else soffit(xm) + ring * 0.9
        m.box(x, xb, -W, W, z0, deck)
        x = xb
    for side in (-1, 1):                                                  # parapets and their coping
        y0, y1 = (W - 0.35, W) if side > 0 else (-W, -W + 0.35)
        m.box(0.0, L, y0, y1, deck, 1.0)
        y0, y1 = (W - 0.45, W + 0.1) if side > 0 else (-W - 0.1, -W + 0.45)
        m.box(0.0, L, y0, y1, 1.0, 1.15)
    m.save("Bridges", "ArchSpan60")
    bridge_deck(L, None, "ArchTies60")


def concrete_block(name, along, across):
    """A plain concrete shaft 1 m tall (z 0 to -1), stretched to the ground by the game."""
    m = kit.Mesh(2.0)
    m.box(-along / 2, along / 2, -across / 2, across / 2, -1.0, 0.0)
    m.save("Bridges", name)


def footing(name, along, across, depth=1.5):
    """A spread footing, its top at z = 0, set at the ground."""
    m = kit.Mesh(2.0)
    m.box(-along / 2, along / 2, -across / 2, across / 2, -depth, 0.0)
    m.save("Bridges", name)


def box_girder():
    """A 100 ft precast concrete box girder for the city lines: a trapezoid box 8 ft deep under a 19 ft deck slab,
    parapet walls with a cable trough, the ties laid on the slab (direct fixation would come later)."""
    m = kit.Mesh(2.0)
    L = BOX_SPAN
    top = TIE_TOP - TIE_D
    slab = 0.3
    d = 8 * FT
    m.box(0.0, L, -2.9, 2.9, top - slab, top)                             # deck slab
    bot = top - d
    for k in range(10):                                                   # the box: webs sloping in, bottom flange
        za = top - slab - (d - slab - 0.25) * k / 10
        zb = top - slab - (d - slab - 0.25) * (k + 1) / 10
        wa = 2.0 - 0.6 * k / 10
        wb = 2.0 - 0.6 * (k + 1) / 10
        for side in (-1, 1):
            y0, y1 = sorted((side * (wa + wb) / 2 - 0.2, side * (wa + wb) / 2 + 0.2))
            m.box(0.0, L, y0, y1, zb, za)
    m.box(0.0, L, -1.45, 1.45, bot, bot + 0.25)                           # bottom flange
    for side in (-1, 1):                                                  # parapets
        y0, y1 = sorted((side * 2.9, side * 2.65))
        m.box(0.0, L, y0, y1, top, top + 1.1)
    m.save("Bridges", "BoxGirder100")
    bridge_deck(L, None, "BoxTies100")
    return bot


def round_column():
    """A round concrete column 6 ft across, 1 m tall (z 0 to -1), and its hammerhead cap (z 0 to -1.4, 20 ft wide)."""
    m = kit.Mesh(2.0)
    m.tube([(0, 0, 0.0), (0, 0, -1.0)], 0.92, segs=20)
    m.save("Bridges", "ConcreteColumn")
    c = kit.Mesh(2.0)
    for k in range(6):
        za, zb = -1.4 * k / 6, -1.4 * (k + 1) / 6
        w = 3.1 - 2.0 * (k / 6) ** 1.5
        c.box(-0.9, 0.9, -w, w, zb, za)
    c.save("Bridges", "ColumnCap")


def through_girder():
    """A 60 ft through plate girder: two 7 ft girders outside the track with stiffeners and knee braces, floor beams
    and stringers under the ties, so the rails sit low (over rivers and roads with little room under)."""
    m = kit.Mesh(1.0)
    L = THROUGH_SPAN
    deck = TIE_TOP - TIE_D
    fb = deck - 0.9
    Y = 7.5 * FT
    top = fb + 7 * FT
    for y in (-Y, Y):
        m.box(0.0, L, y - 0.012, y + 0.012, fb, top)                      # web
        m.box(0.0, L, y - 0.25, y + 0.25, top - 0.04, top)                # top flange
        m.box(0.0, L, y - 0.25, y + 0.25, fb, fb + 0.04)                  # bottom flange
        x = 0.3
        while x < L:
            sgn = -1 if y < 0 else 1
            y0, y1 = sorted((y - sgn * 0.012, y - sgn * 0.17))
            m.box(x - 0.05, x + 0.05, y0, y1, fb, top)                    # stiffeners inside
            beam(m, (x, y - sgn * 0.1, top - 0.6), (x, y - sgn * 0.9, fb + 0.2), 0.08, 0.12)   # knee braces
            x += 6 * FT
        for x0 in (0.0, L - 0.6):
            m.box(x0, x0 + 0.6, y - 0.35, y + 0.35, fb - 0.2, fb)          # shoes
    x = 0.4
    while x < L:
        m.box(x - 0.15, x + 0.15, -Y, Y, fb, fb + 0.55)                   # floor beams
        x += 10 * FT
    for yc in (-39 * IN, 39 * IN):
        m.box(0.0, L, yc - 0.15, yc + 0.15, fb + 0.55, deck)              # stringers
    m.save("Bridges", "ThroughGirder60")
    bridge_deck(L, None, "ThroughTies60")
    return fb - 0.2


def deck_truss():
    """A 120 ft Warren deck truss 22 ft deep under the deck: chords, diagonals and posts, sway frames and laterals,
    the ties on stringers along the top chords."""
    m = kit.Mesh(1.0)
    L = DECK_TRUSS
    panels = 6
    P = L / panels
    deck = TIE_TOP - TIE_D
    topz = deck - 0.6
    H = 22 * FT
    bot = topz - H
    Y = 6.0 * FT
    for y in (-Y, Y):
        beam(m, (0, y, topz), (L, y, topz), 0.5, 0.6)
        beam(m, (0, y, bot), (L, y, bot), 0.45, 0.55)
        for k in range(panels):
            xa, xb = k * P, (k + 1) * P
            if k % 2 == 0:
                beam(m, (xa, y, topz), (xb, y, bot), 0.4, 0.4)
            else:
                beam(m, (xa, y, bot), (xb, y, topz), 0.4, 0.4)
        for k in range(panels + 1):
            beam(m, (k * P, y, topz), (k * P, y, bot), 0.3, 0.3)
        for x0 in (0.0, L - 0.8):
            m.box(x0, x0 + 0.8, y - 0.5, y + 0.5, bot - 0.5, bot)
    for k in range(panels + 1):
        x = k * P
        beam(m, (x, -Y, topz), (x, Y, topz), 0.3, 0.4)
        beam(m, (x, -Y, bot), (x, Y, bot), 0.3, 0.4)
        beam(m, (x, -Y, topz), (x, Y, bot), 0.15, 0.2)
        beam(m, (x, Y, topz), (x, -Y, bot), 0.15, 0.2)
    for k in range(panels):
        for z in (topz, bot):
            beam(m, (k * P, -Y, z), ((k + 1) * P, Y, z), 0.12, 0.12)
            beam(m, (k * P, Y, z), ((k + 1) * P, -Y, z), 0.12, 0.12)
    for yc in (-39 * IN, 39 * IN):
        m.box(0.0, L, yc - 0.15, yc + 0.15, topz + 0.3, deck)
    m.save("Bridges", "DeckTruss120")
    bridge_deck(L, None, "DeckTrussTies120")
    handrail(L, "Handrail120", deck)
    return bot - 0.5


def styles():
    for H in BENT_HEIGHTS:
        steel_bent(H)
    for H in TIMBER_HEIGHTS:
        timber_bent(H)
    timber_deck()
    arch_span()
    concrete_block("ArchPier", 3.0, 5.4)
    footing("ArchFooting", 4.4, 6.8)
    box_girder()
    round_column()
    footing("ColumnFooting", 4.0, 4.0)
    through_girder()
    deck_truss()
    footing("PierFooting", 4.4, 8.4)


# ---------------------------------------------------------------- where the line needs bridges

STEP = 20.0


def natural_ground(pts):
    """The ground under the line as the mountain itself is (no railway fill)."""
    m = mw.Mountain(pts)
    return m.natural(pts[:, :2])


def pick(min_depth=9.0, min_len=60.0):
    """Stretches where the rails would be over min_depth above the natural ground (or over water) for at least
    min_len: a fill that high is a bridge on a real railroad. Each becomes spans: a through truss over the deepest
    part when it's wider than a truss and deep, steel towers and 80 ft girders where it's tall, else 80 ft girders on
    concrete piers."""
    line = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    pts = np.array(line["points"])
    station = np.arange(len(pts)) * line["step"]
    nat = natural_ground(pts)
    water = mw.lake_shore(pts[:, :2]) > -5.0
    depth = pts[:, 2] - nat
    need = (depth > min_depth) | water
    out = []
    k = 0
    while k < len(pts):
        if not need[k]:
            k += 1
            continue
        j = k
        while j + 1 < len(pts) and need[j + 1]:
            j += 1
        s0, s1 = station[k] - STEP, station[j] + STEP
        if s1 - s0 >= min_len:
            out.append(layout(s0, s1, pts, station, nat, bool(water[k:j + 1].any())))
        k = j + 1
    return [b for b in out if b]


def layout(s0, s1, pts, station, nat, wet=False):
    n = max(1, int(round((s1 - s0) / GIRDER)))
    L = n * GIRDER
    mid = (s0 + s1) / 2
    s0 = mid - L / 2
    rail = lambda s: float(np.interp(s, station, pts[:, 2]))
    ground = lambda s: float(np.interp(s, station, nat))
    spans = []
    for i in range(n):
        a = s0 + i * GIRDER
        spans.append({"from": round(a, 2), "kind": "girder", "length": GIRDER})
    deepest = max(range(n), key=lambda i: rail(s0 + (i + 0.5) * GIRDER) - ground(s0 + (i + 0.5) * GIRDER))
    if wet:
        deepest = n // 2 - (1 if n % 2 == 0 else 0)                     # the channel's middle
    if n >= 3 and (wet or rail(s0 + (deepest + 0.5) * GIRDER) - ground(s0 + (deepest + 0.5) * GIRDER) > 25.0):
        # a truss over the deepest part (or the channel), in place of two girder spans
        i0 = max(0, min(n - 2, deepest))
        a = s0 + i0 * GIRDER
        spans = [sp for sp in spans if not (a - 0.1 <= sp["from"] < a + 2 * GIRDER - 0.1)]
        spans.append({"from": round(a, 2), "kind": "truss", "length": TRUSS})
        spans.sort(key=lambda sp: sp["from"])
    piers = []
    for sp in spans[1:]:
        s = sp["from"]
        piers.append({"at": round(s, 2), "rail": round(rail(s), 2), "ground": round(ground(s), 2)})
    return {"from": round(s0, 2), "to": round(s0 + L, 2), "spans": spans, "piers": piers}


def write_data(bridges):
    lines = ["// Generated by Tools/make_bridges.py: the line's bridges. Do not edit by hand.", "#pragma once", "",
             "namespace IronHorizon::Sim::BridgeData", "{",
             "    // kind: 0 80 ft deck girder, 1 160 ft through truss",
             "    struct Span { double from; int kind; double length; };",
             "    struct Pier { double at; double rail; double ground; };   // rail top and ground heights, m",
             "    struct Bridge { double from, to; int firstSpan, spans, firstPier, piers; };"]
    spans, piers, rows = [], [], []
    for b in bridges:
        rows.append((b["from"], b["to"], len(spans), len(b["spans"]), len(piers), len(b["piers"])))
        spans += b["spans"]
        piers += b["piers"]
    lines.append(f"    inline constexpr int BridgeCount = {len(rows)};")
    lines.append(f"    inline constexpr Bridge Bridges[{max(1, len(rows))}] = {{")
    lines += [f"        {{{a:.2f}, {b:.2f}, {c}, {d}, {e}, {f}}}," for a, b, c, d, e, f in rows]
    lines.append("    };")
    lines.append(f"    inline constexpr Span Spans[{max(1, len(spans))}] = {{")
    lines += [f"        {{{s['from']:.2f}, {KINDS.index(s['kind'])}, {s['length']:.3f}}}," for s in spans]
    lines.append("    };")
    lines.append(f"    inline constexpr Pier Piers[{max(1, len(piers))}] = {{")
    lines += [f"        {{{p['at']:.2f}, {p['rail']:.2f}, {p['ground']:.2f}}}," for p in piers]
    lines += ["    };", "}", ""]
    (ROOT / "Gem" / "Source" / "Sim" / "BridgeData.h").write_text("\n".join(lines))


def read_spans():
    """[(from, to)] of each bridge, for make_world.py's ground (no fill under them)."""
    path = ROOT / "Gem" / "Source" / "Sim" / "BridgeData.h"
    if not path.exists():
        return []
    text = path.read_text()
    block = text.split("Bridges[")[1].split("};")[0] if "Bridges[" in text else ""
    return [(float(a), float(b)) for a, b in re.findall(r"\{([\d.]+), ([\d.]+), \d+, \d+, \d+, \d+\}", block)]


if __name__ == "__main__":
    if "pick" in sys.argv or not (ROOT / "Gem" / "Source" / "Sim" / "BridgeData.h").exists():
        bridges = pick()
        write_data(bridges)
        for b in bridges:
            kinds = [s["kind"] for s in b["spans"]]
            tallest = max([p["rail"] - p["ground"] for p in b["piers"]] or [0])
            print(f"bridge mile {b['from'] / 1609.344:.2f}-{b['to'] / 1609.344:.2f}: {len(kinds)} spans "
                  f"({kinds.count('truss')} truss), tallest pier {tallest / FT:.0f} ft")
    if kit:
        materials()
        gb = deck_girder()
        through_truss()
        steel_tower(gb)
        pier()
        abutment()
        styles()
