"""The engine terminal beside the west valley yard (Dec 4, the owner: "make me a train yard that we start out at with a
few roundhouses filled with each locomotive"). Our own plain designs of the classic US engine terminal:

  Terminal/TurntablePit        a 120 ft turntable's concrete pit: ring wall with its coping, the floor, the circle
                               rail the bridge's end trucks run on, the centre pivot pier
  Terminal/TurntableBridge     the 120 ft bridge: two fish-belly deck girders, its ties, end trucks, the operator's cab
                               (the rails are laid by the game like any other track)
  Terminal/TurntableCab        the cab's glass
  Terminal/StallBrick          one roundhouse stall, as wide as STALL_ANGLE at the turntable: its radial wall (on the
                               stall's -angle side), the pilasters between the doors, the back wall with its windows
  Terminal/StallEndWall        the last radial wall that closes a roundhouse's fan
  Terminal/StallRoof           the stall's roof (tar and gravel), its clerestory and the smoke jack over the engine
  Terminal/StallDoors          the two timber doors, swung open: boards, ledges and braces
  Terminal/StallDoorIron       their strap hinges, pintles, bolts, handles and drop bars
  Terminal/StallWindows        the back wall's and clerestory's glass (steel sash)
  Terminal/StallFloor          the concrete floor and the inspection pit between the rails
Stall frame: x outward along the stall's middle from the turntable's centre, y to the stall's left, z up, z = 0 the
rail top. The game turns a stall to its angle round the turntable's centre and lays each stall's track.

Run from the repo root with Blender's Python: python3 Tools/make_terminal.py
"""
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "roster"))
import make_world as mw  # noqa: E402
import kit  # noqa: E402
import make_crossings as mc  # noqa: E402
from make_bridges import beam  # noqa: E402

FT, IN = 0.3048, 0.0254
TT_R = 60 * FT                 # 120 ft turntable
PIT_R = TT_R + 0.35
STALL_ANGLE = math.radians(7.5)
R_IN = 33.0                    # the roundhouse's inner (door) wall
R_OUT = 86.0                   # its back wall: 174 ft stalls (Dec 5, the owner: the whole engine inside), two six-axle units or a Big Boy and tender
EAVE_IN, EAVE_OUT = 6.6, 8.2   # roof heights over the rail at the door wall and the back wall
WALL = 0.45                    # 18 in brick


def polar(r, a, z):
    return (r * math.cos(a), r * math.sin(a), z)


def wall_between(m, p, q, z0, z1, t):
    """A vertical wall of thickness t from plan point p to q."""
    p, q = np.array(p[:2], float), np.array(q[:2], float)
    d = q - p
    L = np.linalg.norm(d)
    d /= L
    n = np.array([-d[1], d[0]]) * t / 2
    a, b, c, e = p - n, q - n, q + n, p + n
    quad = m.quad
    quad((*a, z0), (*b, z0), (*b, z1), (*a, z1))
    quad((*c, z0), (*e, z0), (*e, z1), (*c, z1))
    quad((*e, z1), (*c, z1), (*b, z1), (*a, z1))
    quad((*a, z0), (*b, z0), (*c, z0), (*e, z0))
    quad((*e, z0), (*a, z0), (*a, z1), (*e, z1))
    quad((*b, z0), (*c, z0), (*c, z1), (*b, z1))


def pit():
    m = kit.Mesh(2.0)
    segs = 72
    for i in range(segs):
        a0, a1 = math.tau * i / segs, math.tau * (i + 1) / segs
        # (the pit is shallow here: its floor just over the terrace's ground, which is 0.75 m under the rails)
        wall_between(m, polar(PIT_R + 0.3, a0, 0), polar(PIT_R + 0.3, a1, 0), -1.2, -0.12, 0.6)    # ring wall
        wall_between(m, polar(PIT_R + 0.45, a0, 0), polar(PIT_R + 0.45, a1, 0), -0.12, -0.02, 0.9)  # coping
        # the floor: a ring of quads in the pit, a hair above the ground
        m.quad(polar(0.0, a0, -0.72), polar(PIT_R, a0, -0.72), polar(PIT_R, a1, -0.72), polar(0.0, a1, -0.72))
        wall_between(m, polar(TT_R - 0.6, a0, 0), polar(TT_R - 0.6, a1, 0), -0.72, -0.55, 0.15)     # circle rail
    m.cylinder_z(0.0, 0.0, -0.72, -0.62, 1.3, 24)                                                 # pivot pier
    m.save("Terminal", "TurntablePit")


def bridge():
    m = kit.Mesh(1.0)
    top = -0.19 - 0.016 - 0.3                     # the ties' underside
    for y in (-1.0, 1.0):
        # fish-belly girder: deepest at the pivot, shallow at the ends, in panels
        n = 24
        for k in range(n):
            x0 = -TT_R + 2 * TT_R * k / n
            x1 = -TT_R + 2 * TT_R * (k + 1) / n
            d0 = 0.2 + 0.0 * (1 - (x0 / TT_R) ** 2)       # shallow girders over the shallow pit
            d1 = 0.2 + 0.0 * (1 - (x1 / TT_R) ** 2)
            d = min(d0, d1)
            m.box(x0, x1, y - 0.012, y + 0.012, top - d, top)                    # web
            m.box(x0, x1, y - 0.22, y + 0.22, top - 0.03, top)                    # top flange
            m.box(x0, x1, y - 0.22, y + 0.22, top - d - 0.03, top - d)            # bottom flange
            m.box(x0 - 0.03, x0 + 0.03, y - 0.12, y + 0.12, top - d0, top)        # stiffener
    for x in np.arange(-TT_R + 0.3, TT_R - 0.2, 14 * IN):                       # ties
        m.box(x - 0.11, x + 0.11, -1.4, 1.4, top, top + 0.3)
    for x in (-TT_R + 0.4, TT_R - 0.4):                                           # end trucks over the circle rail
        m.box(x - 0.35, x + 0.35, -1.3, 1.3, -0.45, top - 0.2)
        for y in (-0.9, 0.9):
            m.cylinder_y(x, -0.45, y - 0.08, y + 0.08, 0.1, 14)
    m.box(-0.8, 0.8, -1.2, 1.2, -0.62, top - 0.2)                                 # pivot bearing
    # the operator's cab on the end, off to the right
    cx = TT_R - 3.0
    m.box(cx - 1.1, cx + 1.1, -3.4, -1.5, top, top + 0.1)                         # its platform
    for x0, x1, y0, y1 in ((cx - 1.0, cx + 1.0, -3.3, -3.25), (cx - 1.0, cx + 1.0, -1.65, -1.6)):
        m.box(x0, x1, y0, y1, top + 0.1, top + 1.0)                               # lower walls
    for x in (cx - 1.0, cx + 0.95):
        m.box(x, x + 0.05, -3.3, -1.6, top + 0.1, top + 1.0)
    for x, y in ((cx - 1.0, -3.3), (cx + 0.95, -3.3), (cx - 1.0, -1.65), (cx + 0.95, -1.65)):
        m.box(x, x + 0.05, y, y + 0.05, top + 1.0, top + 2.3)                     # corner posts
    m.box(cx - 1.15, cx + 1.15, -3.45, -1.45, top + 2.3, top + 2.4)               # roof
    m.save("Terminal", "TurntableBridge")
    g = kit.Mesh(1.0)
    for y in (-3.28, -1.63):
        g.box(cx - 0.95, cx + 0.95, y, y + 0.01, top + 1.0, top + 2.3)
    for x in (cx - 0.98, cx + 0.97):
        g.box(x, x + 0.01, -3.25, -1.65, top + 1.0, top + 2.3)
    g.save("Terminal", "TurntableCab")


def stall():
    h = STALL_ANGLE / 2
    b = kit.Mesh(2.0)
    # the radial wall on the stall's -angle side, from the door wall to the back, up to the roof line
    p, q = polar(R_IN, -h, 0), polar(R_OUT, -h, 0)
    n = 10
    for k in range(n):
        r0 = R_IN + (R_OUT - R_IN) * k / n
        r1 = R_IN + (R_OUT - R_IN) * (k + 1) / n
        z1 = EAVE_IN + (EAVE_OUT - EAVE_IN) * (k + 1) / n
        wall_between(b, polar(r0, -h, 0), polar(r1, -h, 0), -0.75, z1, WALL)
    # the door wall: pilasters each side and the header over the door
    wall_between(b, polar(R_IN, -h, 0), polar(R_IN, -h + 0.012, 0), -0.75, EAVE_IN, 0.9)   # pilaster
    door = (polar(R_IN, -h + 0.012, 0), polar(R_IN, h - 0.012, 0))
    wall_between(b, door[0], door[1], 5.2, EAVE_IN, WALL)                                 # header (17 ft door)
    # the back wall: brick to the sill, piers between three windows, brick over them
    back = [polar(R_OUT, -h + 2 * h * k / 6, 0) for k in range(7)]
    wall_between(b, back[0], back[6], -0.75, 1.2, WALL)
    wall_between(b, back[0], back[6], 6.0, EAVE_OUT, WALL)
    for k in (0, 2, 4, 6):
        a = -h + 2 * h * k / 6
        wall_between(b, polar(R_OUT, a - 0.006 if k else a, 0), polar(R_OUT, a + 0.006 if k < 6 else a, 0), 1.2, 6.0, WALL)
    b.save("Terminal", "StallBrick")
    e = kit.Mesh(2.0)
    for k in range(n):
        r0 = R_IN + (R_OUT - R_IN) * k / n
        r1 = R_IN + (R_OUT - R_IN) * (k + 1) / n
        z1 = EAVE_IN + (EAVE_OUT - EAVE_IN) * (k + 1) / n
        wall_between(e, polar(r0, h, 0), polar(r1, h, 0), -0.75, z1, WALL)
    wall_between(e, polar(R_IN, h - 0.012, 0), polar(R_IN, h, 0), -0.75, EAVE_IN, 0.9)
    e.save("Terminal", "StallEndWall")
    # roof: a slab following the eaves, a clerestory (monitor) along the middle, a smoke jack over the stack
    r = kit.Mesh(2.0)
    over = 0.35
    a0, a1 = -h - 0.004, h + 0.004
    zin, zout = EAVE_IN + 0.05, EAVE_OUT + 0.05
    t = 0.25
    for z_off, flip in ((t, False), (0.0, True)):
        quad = [polar(R_IN - over, a0, zin + z_off), polar(R_OUT + over, a0, zout + z_off),
                polar(R_OUT + over, a1, zout + z_off), polar(R_IN - over, a1, zin + z_off)]
        if flip:                                   # the underside faces down
            r.quad(quad[3], quad[2], quad[1], quad[0])
        else:                                      # the top faces up
            r.quad(quad[0], quad[1], quad[2], quad[3])
    for (pa, pb) in (((R_IN - over, a0), (R_OUT + over, a0)), ((R_OUT + over, a1), (R_IN - over, a1)),
                     ((R_OUT + over, a0), (R_OUT + over, a1)), ((R_IN - over, a1), (R_IN - over, a0))):
        za = zin if pa[0] < R_OUT else zout
        zb = zin if pb[0] < R_OUT else zout
        A, B = polar(pa[0], pa[1], za), polar(pb[0], pb[1], zb)
        r.quad(A, B, (B[0], B[1], B[2] + t), (A[0], A[1], A[2] + t))
    # clerestory: a raised box along the middle third, its sides glazed (StallWindows)
    mid = 0.0
    w = 1.6
    rm0, rm1 = R_IN + 6.0, R_OUT - 4.0
    zm0 = zin + t + (zout - zin) * (rm0 - R_IN) / (R_OUT - R_IN)
    zm1 = zin + t + (zout - zin) * (rm1 - R_IN) / (R_OUT - R_IN)
    beam(r, (rm0, 0, zm0 + 1.3), (rm1, 0, zm1 + 1.3), 2 * w + 0.6, 0.15)            # its roof
    for y in (-w, w):
        beam(r, (rm0, y, zm0 + 0.1), (rm1, y, zm1 + 0.1), 0.15, 0.2)                # sills
    # smoke jack: a hood over where an engine's stack stands, a tall stack through the roof
    sx = R_IN + 9.0
    sz = zin + t + (zout - zin) * (sx - R_IN) / (R_OUT - R_IN)
    r.box(sx - 1.4, sx + 1.4, -0.7, 0.7, sz - 1.4, sz - 0.2)
    r.cylinder_z(sx, 0.0, sz - 0.2, sz + 3.2, 0.42, 16)
    r.cylinder_z(sx, 0.0, sz + 3.2, sz + 3.5, 0.6, 16)
    r.save("Terminal", "StallRoof")
    win = kit.Mesh(1.0)
    for k in (1, 3, 5):
        a_l, a_r = -h + 2 * h * (k - 0.9) / 6, -h + 2 * h * (k + 0.9) / 6
        A, B = polar(R_OUT - 0.05, a_l, 1.2), polar(R_OUT - 0.05, a_r, 1.2)
        win.quad(A, B, (B[0], B[1], 6.0), (A[0], A[1], 6.0))
        win.quad((A[0], A[1], 6.0), (B[0], B[1], 6.0), B, A)
    for y in (-w, w):
        A, B = (rm0, y, zm0 + 0.2), (rm1, y, zm1 + 0.2)
        win.quad(A, B, (B[0], B[1], B[2] + 1.1), (A[0], A[1], A[2] + 1.1))
        win.quad((A[0], A[1], A[2] + 1.1), (B[0], B[1], B[2] + 1.1), B, A)
    win.save("Terminal", "StallWindows")
    d, iron = kit.Mesh(1.0), kit.Mesh(1.0)
    hw = R_IN * math.tan(h) - 0.45
    x0, x1, z0, z1 = R_IN - 0.2 - hw, R_IN - 0.2, -0.75, 5.1
    rng = np.random.default_rng(7)
    for side in (-1, 1):                                                           # leaves swung open against the walls
        y = side * (hw + 0.05)                     # the leaf's middle; +side is its outer (hinge-strap) face
        t = 0.05                                   # 2 in boards
        # vertical tongue-and-groove boards, about 6 in wide with a hairline gap, each a touch proud or sunk
        n = max(1, round((x1 - x0) / 0.155))
        bw = (x1 - x0) / n
        for k in range(n):
            e = rng.uniform(-0.004, 0.004)
            d.box(x0 + k * bw + 0.004, x0 + (k + 1) * bw - 0.004, y - t / 2 + e, y + t / 2 + e, z0 + rng.uniform(0, 0.02), z1)
        # ledges and the brace on the inside face (towards the stall track): three rails, braces rising to the hinges
        yi0, yi1 = (y - side * t / 2, y - side * (t / 2 + 0.045))
        ya, yb = min(yi0, yi1), max(yi0, yi1)
        rails = (z0 + 0.35, (z0 + z1) / 2, z1 - 0.35)
        for zr in rails:
            d.box(x0 + 0.05, x1 - 0.05, ya, yb, zr - 0.11, zr + 0.11)
        ym = (ya + yb) / 2
        for za, zb in ((rails[0], rails[1]), (rails[1], rails[2])):          # braces lean up towards the hinge edge
            beam(d, (x0 + 0.25, ym, za + 0.12), (x1 - 0.25, ym, zb - 0.12), 0.045, 0.2)
        # three strap hinges on the outer face, from the hinge edge most of the way across, plus a pull handle
        yo = y + side * t / 2
        ya, yb = sorted((yo, yo + side * 0.012))
        for zr in rails:
            iron.box(x0 + 0.45 * (x1 - x0), x1 + 0.03, ya, yb, zr - 0.04, zr + 0.04)
            iron.box(x1 - 0.02, x1 + 0.06, ya - 0.03, yb + 0.03, zr - 0.12, zr + 0.12)   # the pintle on the post
            for bx in (x1 - 0.15, x1 - 0.6, x1 - 1.1):                                 # bolt heads
                iron.box(bx - 0.012, bx + 0.012, min(ya, yb) - 0.006, max(ya, yb) + 0.006, zr - 0.012, zr + 0.012)
        ya, yb = sorted((yo, yo + side * 0.08))
        iron.box(x0 + 0.12, x0 + 0.15, ya, yb, 0.9, 1.5)
        # a drop bar on the inside to hold the doors shut in winter
        yi = y - side * (t / 2 + 0.045)
        ya, yb = sorted((yi, yi - side * 0.03))
        iron.box(x0 + 0.08, x0 + 0.12, ya, yb, -0.6, 0.6)
    d.save("Terminal", "StallDoors")
    iron.save("Terminal", "StallDoorIron")
    f = kit.Mesh(2.0)
    f.quad(polar(R_IN - 0.5, -h, -0.74), polar(R_OUT, -h, -0.74), polar(R_OUT, h, -0.74), polar(R_IN - 0.5, h, -0.74))
    f.save("Terminal", "StallFloor")


def textures():
    """Brick: common red brick in running bond with grey mortar, weathered darker low down and soot streaked high up."""
    rng = np.random.default_rng(3)
    W, H = 1024, 1024                         # 2 m square (the walls' UVs are in 2 m units)
    img = Image.new("RGB", (W, H), (120, 118, 112))
    d = ImageDraw.Draw(img)
    bw, bh = int(W * 0.2032 / 2.0), int(H * 0.0677 / 2.0)    # 8 in by 2 2/3 in courses
    mortar = 3
    for row in range(0, H // bh + 1):
        off = (bw // 2) * (row % 2)
        for col in range(-1, W // bw + 2):
            x0 = col * bw + off
            y0 = row * bh
            base = np.array([128, 52, 38]) * (0.8 + 0.35 * rng.random()) + rng.normal(0, 6, 3)
            d.rectangle([x0 + mortar, y0 + mortar, x0 + bw - 1, y0 + bh - 1], fill=tuple(int(c) for c in np.clip(base, 0, 255)))
    a = np.asarray(img).astype(np.float32)
    noise = rng.normal(0, 7, a.shape[:2])[..., None]
    a = np.clip(a + noise, 0, 255).astype(np.uint8)
    Image.fromarray(a).save(mw.ROOT / "Assets" / "Textures" / "brick_basecolor.png")


def materials():
    textures()
    mw.material("TerminalBrick", "brick_basecolor.png", (1, 1, 1), rough=0.85)
    mw.material("TerminalConcrete", "concrete_basecolor.png", (0.62, 0.60, 0.57), rough=0.9, normal="concrete_normal.png", tile=0.5)
    mw.material("TerminalRoof", "gravel_basecolor.png", (0.22, 0.21, 0.20), rough=0.95, tile=0.25)
    mw.material("TerminalGlass", None, (0.08, 0.10, 0.11), rough=0.08, metal=0.1)
    # the doors: real scanned boards (brown_planks_05) under worn boxcar-red paint (Dec 5)
    g = "Scanned/brown_planks_05/brown_planks_05"
    mw.material("TerminalDoors", f"{g}_diff.png", (0.72, 0.21, 0.13), rough=0.8, normal=f"{g}_nor.png",
                extra={"roughness.textureMap": f"../Textures/{g}_rough.png",
                       "occlusion.diffuseTextureMap": f"../Textures/{g}_ao.png", "general.doubleSided": True,
                       "uv.rotateDegrees": 90.0})          # the scan's grain runs across: turn it to run up the boards
    mw.material("TurntableSteel", "metal_basecolor.png", (0.08, 0.08, 0.085), rough=0.6, metal=0.6)


if __name__ == "__main__":
    materials()
    pit()
    bridge()
    stall()
