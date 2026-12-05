"""Station buildings (Dec 5, the owner: "Make the Stations look real", "Make it a big building ... 2-3 story with a full
interior"). Our own designs in the classic US brick depot style, built in full inside and out:

  StationHouse   two stories, 85 x 36 ft: a stone base course, red brick walls with stone sills and lintels, real
                 window and door openings (glazed, with painted frames and sashes), a slate hipped roof with deep
                 eaves and a platform awning on brackets toward the track, brick chimneys. Inside, the ground floor:
                 the waiting room (benches, a clock, the stair up), the agent's office with its bay and ticket window,
                 the baggage room (carts, a scale); upstairs: a corridor and offices with doors, desks and chairs.
                 Ceiling lights inside and lamps under the awning (they glow at night).
  UnionStation   three stories, 157 x 59 ft: a tall two-story waiting hall in the middle (marble floor, rows of
                 benches, ticket counters with grilles along the back, a big clock, tall windows), office wings
                 either side with their own stairs, a third floor right across.

Station frame: x along the track, y away from it (the building's front, toward the track, at y = FRONT), z up with
z = 0 the rail top. Each part is its own model, one material each: Stations/<Building><Part>.

Run with Blender's Python (from Tools/make_stations.py).
"""
import math
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "roster"))
import make_world as mw  # noqa: E402
import kit  # noqa: E402

# material name -> (uv metres the texture spans)
UV = {"StationBrick": 2.0, "StationStone": 2.5, "StationStoneTrim": 1.0, "StationSlate": 3.0, "StationTrim": 1.0,
      "StationWindowPaint": 1.0, "StationGlassClear": 1.0, "StationFloorWood": 2.0, "StationPlaster": 1.5,
      "StationCeiling": 1.5, "StationWood": 1.0, "StationIron": 1.0, "StationLight": 1.0, "StationMarble": 2.0}


class Parts:
    def __init__(self):
        self.m = {}

    def __getitem__(self, mat):
        if mat not in self.m:
            self.m[mat] = kit.Mesh(UV[mat])
        return self.m[mat]

    def save(self, building):
        out = []
        for mat, mesh in self.m.items():
            if not mesh.f:
                continue
            part = mat.replace("Station", "")
            mesh.save("Stations", f"{building}{part}")
            out.append((f"{building}{part}", mat))
        return out


def wall(P, axis, at, a0, a1, z0, z1, t, holes, outer_sign, inner="StationPlaster", outer="StationBrick"):
    """A wall along `axis` ('x' or 'y') centred on the line `at`, from a0 to a1 and z0 to z1, thickness t, with
    rectangular openings `holes` [(c0, c1, zb, zt)]. Its outer face (on the outer_sign side of `at`) is `outer`, a thin
    inner skin is `inner` (None: all `outer`)."""
    cuts_a = sorted({a0, a1} | {c for h in holes for c in h[:2]})
    cuts_z = sorted({z0, z1} | {c for h in holes for c in h[2:]})
    skin = 0.02 if inner else 0.0
    for i in range(len(cuts_a) - 1):
        for k in range(len(cuts_z) - 1):
            ca, cb, za, zb = cuts_a[i], cuts_a[i + 1], cuts_z[k], cuts_z[k + 1]
            if cb - ca < 1e-4 or zb - za < 1e-4:
                continue
            am, zm = (ca + cb) / 2, (za + zb) / 2
            if any(h[0] < am < h[1] and h[2] < zm < h[3] for h in holes):
                continue
            # outer layer from the outer face to the skin, then the skin
            o0, o1 = (at - t / 2 + skin, at + t / 2) if outer_sign > 0 else (at - t / 2, at + t / 2 - skin)
            s0, s1 = (at - t / 2, at - t / 2 + skin) if outer_sign > 0 else (at + t / 2 - skin, at + t / 2)
            for (lo, hi, mat) in ((o0, o1, outer), (s0, s1, inner)):
                if mat is None or hi - lo < 1e-5:
                    continue
                if axis == "x":
                    P[mat].box(ca, cb, lo, hi, za, zb)
                else:
                    P[mat].box(lo, hi, ca, cb, za, zb)


def window(P, axis, at, c0, c1, zb, zt, t, outer_sign, sill=True):
    """A double-hung window in an opening: painted frame, two sashes with a meeting rail and muntins, clear glass,
    a stone sill and lintel outside."""
    f, sash = 0.07, 0.05
    inset = t / 2 - 0.1
    g = at + (inset - 0.05) * outer_sign       # the glass plane, set back from the outer face

    def box(a0, a1, w0, w1, z0, z1, mat):
        if axis == "x":
            P[mat].box(a0, a1, min(w0, w1), max(w0, w1), z0, z1)
        else:
            P[mat].box(min(w0, w1), max(w0, w1), a0, a1, z0, z1)

    d0, d1 = g - 0.06, g + 0.06
    W = "StationWindowPaint"
    box(c0, c0 + f, d0, d1, zb, zt, W)
    box(c1 - f, c1, d0, d1, zb, zt, W)
    box(c0, c1, d0, d1, zt - f, zt, W)
    box(c0, c1, d0, d1, zb, zb + f, W)
    zm = (zb + zt) / 2
    box(c0, c1, d0, d1, zm - sash / 2, zm + sash / 2, W)                       # meeting rail
    n = max(1, int(round((c1 - c0) / 0.5)))
    for j in range(1, n):
        x = c0 + (c1 - c0) * j / n
        box(x - 0.015, x + 0.015, g - 0.02, g + 0.02, zb, zt, W)                # muntins
    for zz in ((zb + zm) / 2, (zm + zt) / 2):
        box(c0, c1, g - 0.02, g + 0.02, zz - 0.015, zz + 0.015, W)
    box(c0 + f, c1 - f, g - 0.004, g + 0.004, zb + f, zt - f, "StationGlassClear")
    o = at + t / 2 * outer_sign
    if sill:
        box(c0 - 0.08, c1 + 0.08, o - 0.06 * outer_sign, o + 0.06 * outer_sign, zb - 0.1, zb, "StationStoneTrim")
    box(c0 - 0.12, c1 + 0.12, o - 0.02 * outer_sign, o + 0.04 * outer_sign, zt, zt + 0.28, "StationStoneTrim")


def door(P, axis, at, c0, c1, zb, zt, t, outer_sign, transom=0.6):
    """Double doors with glazed upper panels and a transom light."""
    W, D = "StationWindowPaint", "StationWood"
    zd = zt - transom
    g = at + (t / 2 - 0.12) * outer_sign

    def box(a0, a1, w0, w1, z0, z1, mat):
        if axis == "x":
            P[mat].box(a0, a1, min(w0, w1), max(w0, w1), z0, z1)
        else:
            P[mat].box(min(w0, w1), max(w0, w1), a0, a1, z0, z1)

    box(c0, c0 + 0.08, g - 0.08, g + 0.08, zb, zt, W)
    box(c1 - 0.08, c1, g - 0.08, g + 0.08, zb, zt, W)
    box(c0, c1, g - 0.08, g + 0.08, zt - 0.08, zt, W)
    box(c0, c1, g - 0.08, g + 0.08, zd - 0.06, zd + 0.02, W)
    box(c0 + 0.08, c1 - 0.08, g - 0.004, g + 0.004, zd + 0.02, zt - 0.08, "StationGlassClear")
    mid = (c0 + c1) / 2
    for a, b in ((c0 + 0.08, mid - 0.005), (mid + 0.005, c1 - 0.08)):
        box(a, b, g - 0.03, g + 0.03, zb, zb + 1.0, D)                          # lower panels
        box(a, a + 0.1, g - 0.03, g + 0.03, zb + 1.0, zd - 0.06, D)              # stiles
        box(b - 0.1, b, g - 0.03, g + 0.03, zb + 1.0, zd - 0.06, D)
        box(a + 0.1, b - 0.1, g - 0.004, g + 0.004, zb + 1.0, zd - 0.06, "StationGlassClear")
    box(mid - 0.25, mid - 0.05, g + 0.04 * outer_sign, g + 0.06 * outer_sign, zb + 1.0, zb + 1.05, "StationIron")  # handles
    box(mid + 0.05, mid + 0.25, g + 0.04 * outer_sign, g + 0.06 * outer_sign, zb + 1.0, zb + 1.05, "StationIron")
    o = at + t / 2 * outer_sign
    box(c0 - 0.15, c1 + 0.15, o - 0.02 * outer_sign, o + 0.05 * outer_sign, zt, zt + 0.32, "StationStoneTrim")


def inner_door(P, axis, at, c0, c1, z0, h=2.15):
    """An inside door: casing on both faces and the leaf standing open into the room."""
    W, D = "StationWindowPaint", "StationWood"

    def box(a0, a1, w0, w1, zz0, zz1, mat):
        if axis == "x":
            P[mat].box(a0, a1, w0, w1, zz0, zz1)
        else:
            P[mat].box(w0, w1, a0, a1, zz0, zz1)

    for s in (-1, 1):
        box(c0 - 0.08, c0, at + s * 0.06, at + s * 0.08, z0, z0 + h + 0.08, W)
        box(c1, c1 + 0.08, at + s * 0.06, at + s * 0.08, z0, z0 + h + 0.08, W)
        box(c0 - 0.08, c1 + 0.08, at + s * 0.06, at + s * 0.08, z0 + h, z0 + h + 0.1, W)
    # the leaf, swung open 90 degrees against the wall
    w = c1 - c0
    box(c0, c0 + 0.045, at + 0.06, at + 0.06 + w, z0, z0 + h - 0.02, D)


def bench(P, x0, x1, y, face, z0):
    """A waiting-room bench: wooden slats on cast-iron ends, facing +y (face=1) or -y."""
    W, I = "StationWood", "StationIron"
    for k in range(4):
        P[W].box(x0, x1, y - 0.22 + k * 0.12, y - 0.13 + k * 0.12, z0 + 0.43, z0 + 0.46)    # seat slats
    yb = y - 0.24 * face
    for k in range(3):
        P[W].box(x0, x1, min(yb, yb - 0.03 * face), max(yb, yb - 0.03 * face), z0 + 0.55 + k * 0.13, z0 + 0.64 + k * 0.13)
    for x in (x0 + 0.1, (x0 + x1) / 2, x1 - 0.1):
        P[I].box(x - 0.03, x + 0.03, y - 0.26, y + 0.24, z0, z0 + 0.43)
        P[I].box(x - 0.03, x + 0.03, min(yb, yb - 0.04 * face), max(yb, yb - 0.04 * face), z0 + 0.43, z0 + 0.95)


def desk(P, x, y, z0, w=1.5, d=0.75):
    W = "StationWood"
    P[W].box(x - w / 2, x + w / 2, y - d / 2, y + d / 2, z0 + 0.72, z0 + 0.76)
    P[W].box(x - w / 2, x - w / 2 + 0.45, y - d / 2 + 0.03, y + d / 2 - 0.03, z0, z0 + 0.72)      # drawer pedestal
    for xx in (x + w / 2 - 0.05,):
        for yy in (y - d / 2 + 0.05, y + d / 2 - 0.05):
            P[W].box(xx - 0.03, xx + 0.03, yy - 0.03, yy + 0.03, z0, z0 + 0.72)
    # a chair pulled in
    cy = y + d / 2 + 0.25
    P[W].box(x - 0.22, x + 0.22, cy - 0.2, cy + 0.2, z0 + 0.44, z0 + 0.48)
    P[W].box(x - 0.22, x + 0.22, cy + 0.17, cy + 0.2, z0 + 0.48, z0 + 0.95)
    for dx in (-0.19, 0.19):
        for dy in (-0.17, 0.17):
            P[W].box(x + dx - 0.02, x + dx + 0.02, cy + dy - 0.02, cy + dy + 0.02, z0, z0 + 0.44)


def ceiling_light(P, x, y, z):
    """A schoolhouse pendant: a rod, the shade, the glowing globe."""
    P["StationIron"].box(x - 0.01, x + 0.01, y - 0.01, y + 0.01, z - 0.6, z)
    P["StationIron"].cylinder_z(x, y, z - 0.7, z - 0.6, 0.12, 12)
    P["StationLight"].cylinder_z(x, y, z - 0.95, z - 0.7, 0.16, 12)


def clock(P, x, y, z, r=0.35, axis="y", sign=1):
    """A round wall clock (the face glows faintly; hands in iron)."""
    if axis == "y":
        P["StationWood"].box(x - r, x + r, y, y + 0.06 * sign if sign > 0 else y, z - r, z + r) if sign > 0 else \
            P["StationWood"].box(x - r, x + r, y - 0.06, y, z - r, z + r)
        yf = y + 0.065 * sign
        P["StationCeiling"].box(x - r * 0.85, x + r * 0.85, min(y, yf), max(y, yf), z - r * 0.85, z + r * 0.85)
        P["StationIron"].box(x - 0.015, x + 0.015, min(yf, yf + 0.01 * sign), max(yf, yf + 0.01 * sign), z, z + r * 0.7)
        P["StationIron"].box(x, x + r * 0.5, min(yf, yf + 0.01 * sign), max(yf, yf + 0.01 * sign), z - 0.015, z + 0.015)


def stair(P, x0, x1, y0, y1, z0, z1, rail_side):
    """A straight stair rising along +x from x0 to x1, y0..y1 wide, with a handrail on the open side."""
    n = max(2, int(round((z1 - z0) / 0.19)))
    run = (x1 - x0) / n
    W = "StationWood"
    for k in range(n):
        P[W].box(x0 + k * run, x0 + (k + 1) * run + 0.03, y0, y1, z0 + k * (z1 - z0) / n, z0 + (k + 1) * (z1 - z0) / n)
    yr = y0 if rail_side < 0 else y1
    for k in range(0, n, 2):
        x = x0 + (k + 0.5) * run
        z = z0 + (k + 1) * (z1 - z0) / n
        P["StationIron"].box(x - 0.015, x + 0.015, yr - 0.015, yr + 0.015, z, z + 0.9)          # balusters
    # the handrail along the slope (in short pieces)
    for k in range(n):
        za = z0 + (k + 1) * (z1 - z0) / n + 0.9
        P[W].box(x0 + k * run, x0 + (k + 1) * run + 0.02, yr - 0.03, yr + 0.03, za, za + 0.06)


def roof_hipped(P, a0, a1, b0, b1, ze, rise, mat="StationSlate"):
    """A hipped roof over the rectangle a0..a1 x b0..b1 (x, y) from the eaves at ze."""
    ym = (b0 + b1) / 2
    half = (b1 - b0) / 2
    zr = ze + rise
    ra, rb = a0 + half, a1 - half
    if rb < ra:
        ra = rb = (a0 + a1) / 2
    r = P[mat]
    r.quad((a0, b0, ze), (a1, b0, ze), (rb, ym, zr), (ra, ym, zr))
    r.quad((a1, b1, ze), (a0, b1, ze), (ra, ym, zr), (rb, ym, zr))
    r.quad((a0, b1, ze), (a0, b0, ze), (ra, ym, zr), (ra, ym, zr))
    r.quad((a1, b0, ze), (a1, b1, ze), (rb, ym, zr), (rb, ym, zr))
    P["StationWood"].quad((a0, b0, ze - 0.05), (a0, b1, ze - 0.05), (a1, b1, ze - 0.05), (a1, b0, ze - 0.05))  # soffit
    P["StationIron"].box(ra, rb if rb > ra else ra + 0.01, ym - 0.08, ym + 0.08, zr - 0.02, zr + 0.06)          # ridge cap
    return zr


def building(name, L, D, front, f0, storeys, hall=0.0):
    """One station building, `L` long (x, centred on 0), `D` deep (from y = front back), floors from f0 up."""
    P = Parts()
    x0, x1 = -L / 2, L / 2
    y0, y1 = front, front + D
    T = 0.42                                   # 17 in brick walls
    H1, H = 4.8, 4.0                           # the ground storey's height, the upper storeys'
    levels = [f0] + [f0 + H1 + H * k for k in range(storeys - 1)]
    top = f0 + H1 + H * (storeys - 1)          # the top ceiling (the eaves)
    hall0, hall1 = -hall / 2, hall / 2

    # stone base course from below the ground to just over the floor, brick above, a stone belt at each floor
    # (a ring under the walls, and a fill under the floor, so the floor inside is the floor, not the stone)
    for (a, b, c, d) in ((x0 - 0.06, x1 + 0.06, y0 - 0.06, y0 + T), (x0 - 0.06, x1 + 0.06, y1 - T, y1 + 0.06),
                         (x0 - 0.06, x0 + T, y0, y1), (x1 - T, x1 + 0.06, y0, y1)):
        P["StationStone"].box(a, b, c, d, -2.5, f0 + 0.55)
    P["StationStone"].box(x0 + T, x1 - T, y0 + T, y1 - T, -2.5, f0 - 0.12)
    for z in levels[1:]:
        for (a, b, c, d) in ((x0 - 0.05, x1 + 0.05, y0 - 0.05, y0 + 0.1), (x0 - 0.05, x1 + 0.05, y1 - 0.1, y1 + 0.05),
                             (x0 - 0.05, x0 + 0.1, y0, y1), (x1 - 0.1, x1 + 0.05, y0, y1)):
            P["StationStoneTrim"].box(a, b, c, d, z - 0.25, z + 0.05)
    # cornice under the eaves
    for (a, b, c, d) in ((x0 - 0.15, x1 + 0.15, y0 - 0.15, y0 + 0.1), (x0 - 0.15, x1 + 0.15, y1 - 0.1, y1 + 0.15),
                         (x0 - 0.15, x0 + 0.1, y0, y1), (x1 - 0.1, x1 + 0.15, y0, y1)):
        P["StationTrim"].box(a, b, c, d, top - 0.35, top)

    # ---- openings: windows every bay on every storey, doors on the ground floor
    bay = 3.2
    nb = int(L // bay)
    xs = [x0 + (L - nb * bay) / 2 + bay * (k + 0.5) for k in range(nb)]
    front_holes, back_holes = [], []
    front_items, back_items = [], []
    door_bays = {nb // 2 - 2, nb // 2 + 2} if hall == 0 else {nb // 2 - 1, nb // 2, nb // 2 + 1}
    if hall == 0:
        door_bays.add(nb - 2)                  # the baggage room's wide door
    for s, z in enumerate(levels):
        hgt = (H1 if s == 0 else H)
        for k, x in enumerate(xs):
            tall = hall and s == 0 and hall0 < x < hall1
            if s == 1 and hall and hall0 < x < hall1:
                continue                       # the hall's tall windows span both storeys
            if s == 0 and k in door_bays:
                w = 2.4 if (hall == 0 and k == nb - 2) else 1.8
                h = 3.3 if hall else 3.0
                front_holes.append((x - w / 2, x + w / 2, z + 0.02, z + h))
                front_items.append(("door", x - w / 2, x + w / 2, z + 0.02, z + h))
                if hall:
                    back_holes.append((x - w / 2, x + w / 2, z + 0.02, z + h))
                    back_items.append(("door", x - w / 2, x + w / 2, z + 0.02, z + h))
                continue
            w = 1.2
            zb = z + 0.95
            zt = z + hgt - 0.75
            if tall:
                zt = z + H1 + H - 1.0
            front_holes.append((x - w / 2, x + w / 2, zb, zt))
            front_items.append(("win", x - w / 2, x + w / 2, zb, zt))
            if not (hall and s == 0 and hall0 < x < hall1 and False):
                back_holes.append((x - w / 2, x + w / 2, zb, zt))
                back_items.append(("win", x - w / 2, x + w / 2, zb, zt))
    end_holes = []
    ny = int(D // bay)
    ys = [y0 + (D - ny * bay) / 2 + bay * (k + 0.5) for k in range(ny)]
    for s, z in enumerate(levels):
        hgt = (H1 if s == 0 else H)
        for y in ys:
            end_holes.append((y - 0.6, y + 0.6, z + 0.95, z + hgt - 0.75))

    wall(P, "x", y0 + T / 2, x0, x1, f0 + 0.55, top, T, front_holes, -1)
    wall(P, "x", y1 - T / 2, x0, x1, f0 + 0.55, top, T, back_holes, 1)
    wall(P, "y", x0 + T / 2, y0 + T, y1 - T, f0 + 0.55, top, T, end_holes, -1)
    wall(P, "y", x1 - T / 2, y0 + T, y1 - T, f0 + 0.55, top, T, end_holes, 1)
    for kind, c0, c1, zb, zt in front_items:
        (door if kind == "door" else window)(P, "x", y0 + T / 2, c0, c1, zb, zt, T, -1)
    for kind, c0, c1, zb, zt in back_items:
        (door if kind == "door" else window)(P, "x", y1 - T / 2, c0, c1, zb, zt, T, 1)
    for (c0, c1, zb, zt) in end_holes:
        window(P, "y", x0 + T / 2, c0, c1, zb, zt, T, -1)
        window(P, "y", x1 - T / 2, c0, c1, zb, zt, T, 1)

    # ---- floors and ceilings
    ix0, ix1, iy0, iy1 = x0 + T, x1 - T, y0 + T, y1 - T
    floor_mat = "StationFloorWood"
    P[floor_mat].box(ix0, ix1, iy0, iy1, f0 - 0.1, f0) if not hall else None
    if hall:
        P[floor_mat].box(ix0, hall0, iy0, iy1, f0 - 0.1, f0)
        P[floor_mat].box(hall1, ix1, iy0, iy1, f0 - 0.1, f0)
        P["StationMarble"].box(hall0, hall1, iy0, iy1, f0 - 0.1, f0)
    stairs = []                                # (x0, x1, y0, y1) stairwells cut in the floor above
    sw = 1.2
    if hall:
        stairs = [(ix0 + 0.3, ix0 + 5.3, iy1 - sw, iy1), (ix1 - 5.3, ix1 - 0.3, iy1 - sw, iy1)]
    else:
        stairs = [(ix0 + 1.0, ix0 + 6.0, iy1 - sw, iy1)]
    for s in range(1, storeys):
        z = levels[s]
        holes = list(stairs)
        if hall and s == 1:
            holes.append((hall0, hall1, iy0, iy1))
        # the slab: floor on top, ceiling under, cut round the stairwells (and the hall)
        xc = sorted({ix0, ix1} | {h[0] for h in holes} | {h[1] for h in holes})
        yc = sorted({iy0, iy1} | {h[2] for h in holes} | {h[3] for h in holes})
        for i in range(len(xc) - 1):
            for j in range(len(yc) - 1):
                xm, ym = (xc[i] + xc[i + 1]) / 2, (yc[j] + yc[j + 1]) / 2
                if any(h[0] < xm < h[1] and h[2] < ym < h[3] for h in holes):
                    continue
                P[floor_mat].box(xc[i], xc[i + 1], yc[j], yc[j + 1], z - 0.06, z)
                P["StationCeiling"].box(xc[i], xc[i + 1], yc[j], yc[j + 1], z - 0.35, z - 0.06)
    P["StationCeiling"].box(ix0, ix1, iy0, iy1, top - 0.3, top)
    # stairs from each floor to the next, in the stairwells
    for s in range(storeys - 1):
        for (a, b, c, d) in stairs:
            stair(P, a, b, c, d, levels[s], levels[s + 1], -1)
            # a guard rail round the stairwell's open side upstairs
            zz = levels[s + 1]
            P["StationIron"].box(a, b, c - 0.02, c + 0.02, zz + 0.95, zz + 1.0)
            for x in np.arange(a, b + 0.01, 0.5):
                P["StationIron"].box(x - 0.015, x + 0.015, c - 0.015, c + 0.015, zz, zz + 0.95)

    # ---- the ground floor's rooms
    zf = f0
    lights = []
    if not hall:
        # waiting room | office (with the bay) | baggage room
        pa, pb = -1.6, 4.4
        for px, doorx in ((pa, (iy1 - 2.6, iy1 - 1.6)), (pb, (iy1 - 2.6, iy1 - 1.6))):
            holes = [(doorx[0], doorx[1], zf, zf + 2.15)]
            if px == pa:
                holes.append((iy0 + 1.6, iy0 + 2.8, zf + 1.0, zf + 1.9))     # the ticket window
            wall(P, "y", px, iy0, iy1, zf, levels[1] - 0.35 if storeys > 1 else top - 0.3, 0.14, holes, 1,
                 inner="StationPlaster", outer="StationPlaster")
            inner_door(P, "y", px, doorx[0], doorx[1], zf)
        # the ticket window: a grille and a counter shelf on both sides
        for yy in np.arange(iy0 + 1.65, iy0 + 2.8, 0.08):
            P["StationIron"].box(pa - 0.01, pa + 0.01, yy - 0.006, yy + 0.006, zf + 1.3, zf + 1.9)
        P["StationWood"].box(pa - 0.35, pa + 0.35, iy0 + 1.55, iy0 + 2.85, zf + 1.0, zf + 1.05)
        # the office: the agent's desk in the bay window, a counter, a safe
        desk(P, (pa + pb) / 2, iy0 + 1.0, zf, 1.4, 0.7)
        P["StationWood"].box(pa + 0.07, pa + 0.7, iy0 + 1.4, iy0 + 3.0, zf, zf + 1.0)
        P["StationIron"].box(pb - 0.9, pb - 0.1, iy1 - 0.9, iy1 - 0.1, zf, zf + 1.1)
        # waiting room benches in rows, a clock over the ticket window, a stove
        for k, by in enumerate(np.arange(iy0 + 1.4, iy1 - 2.0, 1.6)):
            bench(P, ix0 + 6.6, pa - 1.0, by, 1 if k % 2 else -1, zf)
        bench(P, ix0 + 0.4, ix0 + 3.4, iy0 + 0.6, 1, zf)
        clock(P, pa - 0.08, iy0 + 2.2, zf + 2.8, axis="y") if False else None
        P["StationIron"].cylinder_z(ix0 + 4.5, iy0 + 3.0, zf, zf + 1.0, 0.35, 14)        # pot-bellied stove
        P["StationIron"].cylinder_z(ix0 + 4.5, iy0 + 3.0, zf + 1.0, levels[1] - 0.35 if storeys > 1 else top - 0.3, 0.07, 8)
        # baggage room: carts and a platform scale
        for cx in (pb + 2.0, pb + 5.0):
            P["StationWood"].box(cx - 1.0, cx + 1.0, iy0 + 1.0, iy0 + 2.0, zf + 0.5, zf + 0.6)
            P["StationIron"].box(cx - 1.0, cx - 0.95, iy0 + 1.0, iy0 + 2.0, zf + 0.6, zf + 1.1)
            for wx in (cx - 0.7, cx + 0.7):
                P["StationIron"].cylinder_y(wx, zf + 0.25, iy0 + 0.98, iy0 + 1.02, 0.25, 12)
                P["StationIron"].cylinder_y(wx, zf + 0.25, iy0 + 1.98, iy0 + 2.02, 0.25, 12)
        P["StationIron"].box(ix1 - 1.6, ix1 - 0.4, iy1 - 1.6, iy1 - 0.4, zf, zf + 0.1)
        lights += [(x, (iy0 + iy1) / 2, levels[1] - 0.35 if storeys > 1 else top - 0.3)
                   for x in (ix0 + 3, pa - 3, (pa + pb) / 2, pb + 3, ix1 - 2.5)]
    else:
        # the hall: rows of benches back to back, ticket counters along the back wall, a big clock over them
        for x in np.arange(hall0 + 2.5, hall1 - 2.0, 3.6):
            for by in np.arange(iy0 + 2.0, iy1 - 4.0, 2.2):
                bench(P, x - 1.4, x + 1.4, by, 1, zf)
                bench(P, x - 1.4, x + 1.4, by + 0.55, -1, zf)
        cy = iy1 - 1.2
        P["StationWood"].box(hall0 + 1.0, hall1 - 1.0, cy - 0.35, cy + 0.35, zf, zf + 1.1)      # the counter
        P["StationMarble"].box(hall0 + 0.95, hall1 - 0.95, cy - 0.4, cy + 0.4, zf + 1.1, zf + 1.15)
        for x in np.arange(hall0 + 1.0, hall1 - 0.9, 2.0):                                     # grilles and posts
            P["StationWood"].box(x - 0.06, x + 0.06, cy - 0.06, cy + 0.06, zf + 1.15, zf + 2.6)
            for xx in np.arange(x + 0.2, x + 1.9, 0.09):
                if xx < hall1 - 1.0:
                    P["StationIron"].box(xx - 0.006, xx + 0.006, cy - 0.006, cy + 0.006, zf + 1.6, zf + 2.4)
        P["StationWood"].box(hall0 + 1.0, hall1 - 1.0, cy - 0.3, cy + 0.3, zf + 2.6, zf + 2.75)
        # the big clock high on the back wall
        r = 0.9
        zc = zf + 6.3
        P["StationWood"].cylinder_y(0.0, zc, iy1 - 0.12, iy1, r, 32)
        P["StationCeiling"].cylinder_y(0.0, zc, iy1 - 0.14, iy1 - 0.12, r * 0.88, 32)
        P["StationIron"].box(-0.02, 0.02, iy1 - 0.16, iy1 - 0.14, zc, zc + r * 0.7)
        P["StationIron"].box(0.0, r * 0.5, iy1 - 0.16, iy1 - 0.14, zc - 0.02, zc + 0.02)
        # hall chandeliers
        for x in np.arange(hall0 + 3.0, hall1 - 2.5, 6.0):
            for y in (iy0 + D * 0.3, iy0 + D * 0.65):
                P["StationIron"].box(x - 0.015, x + 0.015, y - 0.015, y + 0.015, levels[1] + H - 3.5 - 0.35, levels[1] + H - 0.35)
                P["StationIron"].cylinder_z(x, y, levels[1] + H - 3.7, levels[1] + H - 3.5, 0.6, 16)
                for a in range(6):
                    ang = a * math.pi / 3
                    P["StationLight"].cylinder_z(x + 0.55 * math.cos(ang), y + 0.55 * math.sin(ang),
                                                 levels[1] + H - 3.9, levels[1] + H - 3.6, 0.1, 8)
        # the wings: partitions with doors, offices
        for wx0, wx1 in ((ix0, hall0), (hall1, ix1)):
            px = hall0 if wx1 == hall0 else hall1
            wall(P, "y", px, iy0, iy1, zf, levels[2] - 0.35, 0.3,
                 [(iy0 + 2.0, iy0 + 4.4, zf, zf + 3.3), (iy1 - 4.5, iy1 - 2.1, levels[1], levels[1] + 2.2)], 1,
                 inner="StationPlaster", outer="StationPlaster")
            for s in range(storeys):
                z = levels[s]
                ztop = (levels[s + 1] - 0.35) if s + 1 < storeys else top - 0.3
                lights += [((wx0 + wx1) / 2, (iy0 + iy1) / 2 - 2.0, ztop), ((wx0 + wx1) / 2, (iy0 + iy1) / 2 + 2.0, ztop)]
                if s == 0:
                    continue
                desk(P, (wx0 + wx1) / 2 - 2.0, iy0 + 1.5, z)
                desk(P, (wx0 + wx1) / 2 + 2.0, iy0 + 1.5, z)
                desk(P, (wx0 + wx1) / 2, iy0 + 4.0, z)
        # the third floor right across: offices over the hall, a corridor along the back
        z = levels[2]
        for x in np.arange(hall0 + 2.0, hall1 - 1.0, 4.0):
            desk(P, x, iy0 + 1.6, z)
            lights.append((x, iy0 + 2.5, top - 0.3))
        wall(P, "x", iy1 - 2.6, ix0 + 6.0, ix1 - 6.0, z, top - 0.3, 0.14,
             [(x - 0.5, x + 0.5, z, z + 2.15) for x in np.arange(hall0 + 2.0, hall1 - 1.0, 4.0)], 1,
             inner="StationPlaster", outer="StationPlaster")
    # upstairs (the house): a corridor along the back, offices along the front with doors
    if not hall and storeys > 1:
        z = levels[1]
        cy = iy1 - 1.6
        doors = [(x - 0.5, x + 0.5, z, z + 2.15) for x in (ix0 + 8.5, -1.0, 4.0, ix1 - 3.0)]
        wall(P, "x", cy, ix0 + 6.4, ix1, z, top - 0.3, 0.14, doors, 1, inner="StationPlaster", outer="StationPlaster")
        for d0, d1, _, _ in doors:
            inner_door(P, "x", cy, d0, d1, z)
        for px in (1.6, 6.5):
            wall(P, "y", px, iy0, cy - 0.07, z, top - 0.3, 0.14, [], 1, inner="StationPlaster", outer="StationPlaster")
        for x in (ix0 + 9.0, -1.0, 4.0, ix1 - 3.5):
            desk(P, x, iy0 + 1.2, z)
            lights.append((x, iy0 + 2.2, top - 0.3))
        lights.append(((ix0 + ix1) / 2, cy + 0.8, top - 0.3))
    for (x, y, z) in lights:
        ceiling_light(P, x, y, z)
    # wood wainscot round the ground floor's outer walls (skipping the doors), a baseboard upstairs
    doorx = [(c0, c1) for kind, c0, c1, zb, zt in front_items if kind == "door"]
    bdoorx = [(c0, c1) for kind, c0, c1, zb, zt in back_items if kind == "door"]
    for (yy, sgn, gaps) in ((iy0, 1, doorx), (iy1, -1, bdoorx)):
        cuts = sorted({ix0, ix1} | {c for g in gaps for c in g})
        for i in range(len(cuts) - 1):
            m = (cuts[i] + cuts[i + 1]) / 2
            if any(g[0] < m < g[1] for g in gaps):
                continue
            P["StationWood"].box(cuts[i], cuts[i + 1], min(yy, yy + 0.03 * sgn), max(yy, yy + 0.03 * sgn), f0, f0 + 0.9)
            P["StationWindowPaint"].box(cuts[i], cuts[i + 1], min(yy, yy + 0.05 * sgn), max(yy, yy + 0.05 * sgn), f0 + 0.9, f0 + 0.95)
            for z in levels[1:]:
                P["StationWood"].box(cuts[i], cuts[i + 1], min(yy, yy + 0.03 * sgn), max(yy, yy + 0.03 * sgn), z, z + 0.18)
    for (xx, sgn) in ((ix0, 1), (ix1, -1)):
        P["StationWood"].box(min(xx, xx + 0.03 * sgn), max(xx, xx + 0.03 * sgn), iy0, iy1, f0, f0 + 0.9)
        P["StationWindowPaint"].box(min(xx, xx + 0.05 * sgn), max(xx, xx + 0.05 * sgn), iy0, iy1, f0 + 0.9, f0 + 0.95)
        for z in levels[1:]:
            P["StationWood"].box(min(xx, xx + 0.03 * sgn), max(xx, xx + 0.03 * sgn), iy0, iy1, z, z + 0.18)
    # a timetable board and notice boards on the waiting room's back wall
    if not hall:
        P["StationTrim"].box(ix0 + 7.0, ix0 + 9.4, iy1 - 0.06, iy1, f0 + 1.4, f0 + 2.6)
        P["StationCeiling"].box(ix0 + 7.1, ix0 + 9.3, iy1 - 0.07, iy1 - 0.06, f0 + 1.5, f0 + 2.5)
    else:
        for x in (hall0 + 2.0, hall1 - 4.4):
            P["StationTrim"].box(x, x + 2.4, iy1 - 0.06, iy1, f0 + 3.2, f0 + 4.6)
            P["StationCeiling"].box(x + 0.1, x + 2.3, iy1 - 0.07, iy1 - 0.06, f0 + 3.3, f0 + 4.5)

    # ---- the roof, the awning toward the track, chimneys
    ov = 0.7
    ze = top + 0.02
    rise = min(D * 0.42, 6.0)
    zr = roof_hipped(P, x0 - ov, x1 + ov, y0 - ov, y1 + ov, ze, rise)
    # the platform awning: slate, on wooden brackets, its edge 10 ft out over the platform, lamps under it
    aw = 3.2
    za = f0 + H1 - 0.6
    P["StationSlate"].quad((x0 - 0.3, y0 - aw, za - 0.6), (x1 + 0.3, y0 - aw, za - 0.6), (x1 + 0.3, y0, za + 0.15), (x0 - 0.3, y0, za + 0.15))
    P["StationWood"].quad((x0 - 0.3, y0, za + 0.1), (x1 + 0.3, y0, za + 0.1), (x1 + 0.3, y0 - aw, za - 0.65), (x0 - 0.3, y0 - aw, za - 0.65))
    P["StationTrim"].box(x0 - 0.3, x1 + 0.3, y0 - aw - 0.05, y0 - aw + 0.05, za - 0.85, za - 0.55)        # fascia
    for x in np.arange(x0 + 0.8, x1, 2.4):
        P["StationTrim"].box(x - 0.07, x + 0.07, y0 - 2.2, y0, za - 0.35, za - 0.2)                      # brackets
        P["StationTrim"].box(x - 0.06, x + 0.06, y0 - 0.12, y0, za - 1.8, za - 0.2)
        P["StationTrim"].box(x - 0.05, x + 0.05, y0 - 1.3, y0 - 0.1, za - 1.0, za - 0.85)
    for x in np.arange(x0 + 2.0, x1 - 1.0, 4.8):
        P["StationIron"].box(x - 0.01, x + 0.01, y0 - 1.6, y0 - 1.58, za - 0.9, za - 0.25)
        P["StationLight"].cylinder_z(x, y0 - 1.6, za - 1.2, za - 0.9, 0.14, 12)
    for cx in ((x0 + L * 0.25), (x1 - L * 0.25)):
        P["StationBrick"].box(cx - 0.45, cx + 0.45, (y0 + y1) / 2 - 0.45, (y0 + y1) / 2 + 0.45, zr - 1.5, zr + 1.4)
        P["StationStoneTrim"].box(cx - 0.55, cx + 0.55, (y0 + y1) / 2 - 0.55, (y0 + y1) / 2 + 0.55, zr + 1.4, zr + 1.55)
    # steps up to the doors at the back (the town side)
    for kind, c0, c1, zb, zt in (back_items if hall else []):
        if kind == "door":
            for k in range(3):
                P["StationStone"].box(c0 - 0.4, c1 + 0.4, y1 + k * 0.32, y1 + 1.0, -2.0, f0 - k * (f0 / 3))
    return P.save(name)


def materials():
    S = "Scanned"

    def scanned(name, set_, color=(1, 1, 1), rough=0.85, extra=None, tile=1.0):
        g = f"{S}/{set_}/{set_}"
        e = {"roughness.textureMap": f"../Textures/{g}_rough.png", "occlusion.diffuseTextureMap": f"../Textures/{g}_ao.png"}
        e.update(extra or {})
        mw.material(name, f"{g}_diff.png", color, rough=rough, normal=f"{g}_nor.png", tile=tile, extra=e)

    scanned("StationBrick", "large_red_bricks", (0.95, 0.9, 0.88))
    scanned("StationStone", "castle_wall_slates", (0.9, 0.88, 0.85))
    mw.material("StationStoneTrim", "concrete_basecolor.png", (0.78, 0.74, 0.66), rough=0.85, normal="concrete_normal.png")
    scanned("StationSlate", "roof_slates_03", (0.85, 0.87, 0.9), extra={"general.doubleSided": True})
    mw.material("StationTrim", "wood_basecolor.png", (0.16, 0.26, 0.19), rough=0.6, normal="wood_normal.png")
    mw.material("StationWindowPaint", "wood_basecolor.png", (0.86, 0.82, 0.70), rough=0.55, normal="wood_normal.png")
    mw.material("StationGlassClear", None, (0.03, 0.035, 0.04), rough=0.04, metal=0.0,
                extra={"opacity.mode": "Blended", "opacity.factor": 0.18, "opacity.alphaSource": "None",
                       "opacity.alphaAffectsSpecular": 1.0, "general.doubleSided": True})
    scanned("StationFloorWood", "dark_wooden_planks", (1.0, 0.9, 0.8), rough=0.6)
    scanned("StationPlaster", "plaster_grey_04", (1.0, 0.93, 0.80), rough=0.9, extra={"general.doubleSided": True})
    scanned("StationCeiling", "plaster_grey_04", (1.15, 1.12, 1.05), rough=0.9, extra={"general.doubleSided": True})
    scanned("StationWood", "brown_planks_05", (0.62, 0.42, 0.26), rough=0.6, extra={"general.doubleSided": True})
    mw.material("StationIron", "metal_basecolor.png", (0.05, 0.05, 0.05), rough=0.5, metal=0.7, normal="metal_normal.png")
    mw.material("StationLight", None, (1.0, 0.92, 0.75), rough=0.2,
                extra={"emissive.enable": True, "emissive.color": [1.0, 0.86, 0.62, 1.0], "emissive.intensity": 7.0})
    scanned("StationMarble", "marble_tiles", (1.0, 0.98, 0.95), rough=0.35)


if __name__ == "__main__":
    materials()
    print(building("StationHouse", 26.0, 11.0, 6.0, 0.25, 2))
    print(building("UnionStation", 48.0, 18.0, 6.0, 0.25, 3, hall=22.0))
