"""Town buildings (Dec 6, the owner: towns "like city skylines and transport freedom"): our own designs of the
American small-town-to-city buildings a lot grows through, levels 1 to 5, two designs each, for homes (R), shops (C),
works (I) and offices (O). Outside only (they're seen from the train and the street), at real sizes, with the
photo-scanned materials: clapboard, brick, block, corrugated iron, shingles, slate.

  R  1 cottage, front-gable cottage   2 bungalow with a porch, Cape Cod      3 foursquare, Victorian
     4 brick row houses, duplex       5 brick walk-up apartments (4 and 5 stories)
  C  1 false-front store, brick store  2 store with an awning, two-story corner store
     3 two-story main-street blocks (flats above)   4 three-story blocks   5 department store, hotel
  I  1 workshop shed, block garage     2 brick warehouse, iron warehouse      3 sawtooth works, block works
     4 three-story warehouse, tall shed   5 factory with a stack, factory with a water tank
  O  1 small office, doctor's office   2 stone bank with columns, brick office  3 four-story offices
     4 seven- and eight-story offices  5 twelve- and fifteen-story towers (setbacks at the top)

Lot frame: x along the street (the lot is about 52 ft wide), y back from the street with the lot's front edge at
y = -LOT_D / 2 (the street side), z up from the ground. Each building is several models, one material each:
Town/<Variant><Part>. The walls' material is chosen by the game per lot (house colours vary): see
Gem/Source/Game/TownBuildingData.h, which this writes.

Run from the repo root: python3 Tools/make_town_buildings.py
"""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "roster"))
import make_world as mw  # noqa: E402
import kit  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
LOT_W, LOT_D = 15.0, 30.0
FRONT = -LOT_D / 2

# part -> uv metres the texture spans (the walls' material is the game's choice, so walls get a generic scale)
UV = {"ShopGlass": 1.0, "Inside": 1.5, "Goods": 0.5, "Light": 1.0, "Shutter": 1.0, "Walls": 1.6, "Roof": 4.0, "Trim": 1.0, "Glass": 1.0, "Wood": 1.0, "Base": 1.5, "Awning": 1.0, "Metal": 1.0,
      "Stone": 2.5}
# the part's fixed material (Walls picks from the wall kinds below)
PART_MAT = {"ShopGlass": "TownShopGlass", "Inside": "StationPlaster", "Goods": "TownGoods", "Light": "StationLight", "Shutter": "StationTrim", "Trim": "TownTrim", "Glass": "TownGlass", "Wood": "StationWood", "Base": "StationStoneTrim",
            "Awning": "TownAwning", "Metal": "StationIron", "Stone": "StationStone"}
WALL_KINDS = {
    "siding": ["TownSidingWhite", "TownSidingCream", "TownSidingYellow", "TownSidingBlue", "TownSidingGreen",
               "TownSidingRed", "TownSidingGrey"],
    "brick": ["StationBrick", "TownBrick2"],
    "block": ["TownBlock"],
    "iron": ["TownIron"],
    "stone": ["StationStone"],
    "concrete": ["TownConcrete"],
}
ROOF_KINDS = {"shingle": "TownShingle", "slate": "StationSlate", "flat": "TerminalRoof", "iron": "TownIron"}


class Parts:
    def __init__(self):
        self.m = {}

    def __getitem__(self, part):
        if part not in self.m:
            self.m[part] = kit.Mesh(UV.get(part, 1.0))
        return self.m[part]


def holes_wall(P, part, axis, at, a0, a1, z0, z1, t, holes):
    """a solid wall with openings (no inner skin: these are seen from outside)"""
    cuts_a = sorted({a0, a1} | {c for h in holes for c in h[:2]})
    cuts_z = sorted({z0, z1} | {c for h in holes for c in h[2:]})
    for i in range(len(cuts_a) - 1):
        for k in range(len(cuts_z) - 1):
            ca, cb, za, zb = cuts_a[i], cuts_a[i + 1], cuts_z[k], cuts_z[k + 1]
            if cb - ca < 1e-4 or zb - za < 1e-4:
                continue
            am, zm = (ca + cb) / 2, (za + zb) / 2
            if any(h[0] < am < h[1] and h[2] < zm < h[3] for h in holes):
                continue
            if axis == "x":
                P[part].box(ca, cb, at - t / 2, at + t / 2, za, zb)
            else:
                P[part].box(at - t / 2, at + t / 2, ca, cb, za, zb)


def _box(P, part, axis, a0, a1, w0, w1, z0, z1):
    if axis == "x":
        P[part].box(a0, a1, min(w0, w1), max(w0, w1), z0, z1)
    else:
        P[part].box(min(w0, w1), max(w0, w1), a0, a1, z0, z1)


def window(P, axis, at, sign, t, c0, c1, zb, zt, panes=2, sill="Trim", head="Trim", shutters=False):
    """a window set in its opening: glass set back, a painted frame and meeting rail, muntins, sill and head"""
    g = at + sign * (t / 2 - 0.12)
    _box(P, "Glass", axis, c0, c1, g - 0.01, g + 0.01, zb, zt)
    f = 0.06
    for a0, a1, z0, z1 in ((c0, c0 + f, zb, zt), (c1 - f, c1, zb, zt), (c0, c1, zt - f, zt), (c0, c1, zb, zb + f),
                           (c0, c1, (zb + zt) / 2 - 0.03, (zb + zt) / 2 + 0.03)):
        _box(P, "Trim", axis, a0, a1, g - 0.04, g + 0.05 * sign, z0, z1)
    for k in range(1, panes):
        x = c0 + (c1 - c0) * k / panes
        _box(P, "Trim", axis, x - 0.015, x + 0.015, g - 0.02, g + 0.03 * sign, zb, zt)
    o = at + sign * t / 2
    _box(P, sill, axis, c0 - 0.06, c1 + 0.06, o - 0.04 * sign, o + 0.07 * sign, zb - 0.07, zb)
    _box(P, head, axis, c0 - 0.1, c1 + 0.1, o - 0.02 * sign, o + 0.05 * sign, zt, zt + 0.16)
    if shutters:
        w = (c1 - c0) * 0.48
        for a0, a1 in ((c0 - 0.05 - w, c0 - 0.05), (c1 + 0.05, c1 + 0.05 + w)):
            _box(P, "Shutter", axis, a0, a1, o + 0.01 * sign, o + 0.04 * sign, zb, zt)


def door(P, axis, at, sign, t, c0, c1, zb, zt, glass=0.45):
    g = at + sign * (t / 2 - 0.1)
    _box(P, "Wood", axis, c0, c1, g - 0.03, g + 0.03, zb, zt)
    zg = zb + (zt - zb) * (1 - glass)
    _box(P, "Glass", axis, c0 + 0.12, c1 - 0.12, g + 0.035 * sign - 0.005, g + 0.035 * sign + 0.005, zg, zt - 0.12)
    o = at + sign * t / 2
    for a0, a1 in ((c0 - 0.12, c0), (c1, c1 + 0.12)):
        _box(P, "Trim", axis, a0, a1, o - 0.02 * sign, o + 0.05 * sign, zb, zt + 0.12)
    _box(P, "Trim", axis, c0 - 0.15, c1 + 0.15, o - 0.02 * sign, o + 0.07 * sign, zt, zt + 0.2)
    _box(P, "Metal", axis, c1 - 0.18, c1 - 0.12, g + 0.03 * sign, g + 0.08 * sign, zb + 0.95, zb + 1.0)


def spaced(a0, a1, n, w):
    """n openings of width w spread evenly along a0..a1: [(c0, c1)]"""
    if n <= 0:
        return []
    step = (a1 - a0) / n
    return [(a0 + step * (i + 0.5) - w / 2, a0 + step * (i + 0.5) + w / 2) for i in range(n)]


def gable_roof(P, x0, x1, y0, y1, ze, rise, ridge="x", over=0.45, roof="Roof", gable_part="Walls", t=0.2):
    """a gable roof over x0..x1 x y0..y1 from the eaves at ze; ridge along x (eaves front and back) or y (gable to
    the street). Gable ends are filled in `gable_part`; fascia and soffits in Trim."""
    if ridge == "x":
        ym, zr = (y0 + y1) / 2, ze + rise
        a0, a1, b0, b1 = x0 - over, x1 + over, y0 - over, y1 + over
        drop = rise * over / ((y1 - y0) / 2)
        P[roof].quad((a0, b0, ze - drop), (a1, b0, ze - drop), (a1, ym, zr), (a0, ym, zr))
        P[roof].quad((a1, b1, ze - drop), (a0, b1, ze - drop), (a0, ym, zr), (a1, ym, zr))
        P[gable_part].quad((x1, y0, ze), (x1, y1, ze), (x1, ym, zr), (x1, ym, zr))   # the gable ends
        P[gable_part].quad((x0, y1, ze), (x0, y0, ze), (x0, ym, zr), (x0, ym, zr))
        P["Trim"].box(a0, a1, b0 - 0.04, b0 + 0.02, ze - drop - 0.18, ze - drop + 0.02)
        P["Trim"].box(a0, a1, b1 - 0.02, b1 + 0.04, ze - drop - 0.18, ze - drop + 0.02)
        P["Trim"].quad((a0, b0, ze - drop - 0.01), (a0, b1, ze - drop - 0.01), (a1, b1, ze - drop - 0.01), (a1, b0, ze - drop - 0.01))
        return zr
    xm, zr = (x0 + x1) / 2, ze + rise
    a0, a1, b0, b1 = x0 - over, x1 + over, y0 - over, y1 + over
    drop = rise * over / ((x1 - x0) / 2)
    P[roof].quad((a0, b1, ze - drop), (a0, b0, ze - drop), (xm, b0, zr), (xm, b1, zr))
    P[roof].quad((a1, b0, ze - drop), (a1, b1, ze - drop), (xm, b1, zr), (xm, b0, zr))
    P[gable_part].quad((x0, y0, ze), (x1, y0, ze), (xm, y0, zr), (xm, y0, zr))
    P[gable_part].quad((x1, y1, ze), (x0, y1, ze), (xm, y1, zr), (xm, y1, zr))
    P["Trim"].box(a0 - 0.04, a0 + 0.02, b0, b1, ze - drop - 0.18, ze - drop + 0.02)
    P["Trim"].box(a1 - 0.02, a1 + 0.04, b0, b1, ze - drop - 0.18, ze - drop + 0.02)
    # rake boards up the gable to the street
    for (ya, yb) in ((b0 - 0.02, b0 + 0.06), (b1 - 0.06, b1 + 0.02)):
        P["Trim"].quad((a0, ya, ze - drop), (xm, ya, zr + 0.02), (xm, yb, zr + 0.02), (a0, yb, ze - drop))
        P["Trim"].quad((xm, ya, zr + 0.02), (a1, ya, ze - drop), (a1, yb, ze - drop), (xm, yb, zr + 0.02))
    P["Trim"].quad((a0, b1, ze - drop - 0.01), (a0, b0, ze - drop - 0.01), (a1, b0, ze - drop - 0.01), (a1, b1, ze - drop - 0.01))
    return zr


def hip_roof(P, x0, x1, y0, y1, ze, rise, over=0.5, roof="Roof"):
    a0, a1, b0, b1 = x0 - over, x1 + over, y0 - over, y1 + over
    half = min(a1 - a0, b1 - b0) / 2
    zr = ze + rise
    if (a1 - a0) >= (b1 - b0):
        ym = (b0 + b1) / 2
        ra, rb = a0 + half, a1 - half
        P[roof].quad((a0, b0, ze), (a1, b0, ze), (rb, ym, zr), (ra, ym, zr))
        P[roof].quad((a1, b1, ze), (a0, b1, ze), (ra, ym, zr), (rb, ym, zr))
        P[roof].quad((a0, b1, ze), (a0, b0, ze), (ra, ym, zr), (ra, ym, zr))
        P[roof].quad((a1, b0, ze), (a1, b1, ze), (rb, ym, zr), (rb, ym, zr))
    else:
        xm = (a0 + a1) / 2
        ra, rb = b0 + half, b1 - half
        P[roof].quad((a1, b0, ze), (a1, b1, ze), (xm, rb, zr), (xm, ra, zr))
        P[roof].quad((a0, b1, ze), (a0, b0, ze), (xm, ra, zr), (xm, rb, zr))
        P[roof].quad((a0, b0, ze), (a1, b0, ze), (xm, ra, zr), (xm, ra, zr))
        P[roof].quad((a1, b1, ze), (a0, b1, ze), (xm, rb, zr), (xm, rb, zr))
    P["Trim"].quad((a0, b0, ze - 0.02), (a0, b1, ze - 0.02), (a1, b1, ze - 0.02), (a1, b0, ze - 0.02))
    for (p0, p1) in (((a0, b0), (a1, b0)), ((a1, b1), (a0, b1))):
        P["Trim"].box(min(p0[0], p1[0]), max(p0[0], p1[0]), p0[1] - 0.04, p0[1] + 0.04, ze - 0.2, ze)
    for x in (a0, a1):
        P["Trim"].box(x - 0.04, x + 0.04, b0, b1, ze - 0.2, ze)
    return zr


def flat_roof(P, x0, x1, y0, y1, ztop, parapet=0.9, cornice=True, cornice_part="Trim"):
    """a flat gravel roof inside a parapet, with a projecting cornice at the front (and sides)"""
    P["Roof"].quad((x0, y0, ztop + 0.05), (x1, y0, ztop + 0.05), (x1, y1, ztop + 0.05), (x0, y1, ztop + 0.05))
    t = 0.25
    for (a, b, c, d) in ((x0, x1, y0, y0 + t), (x0, x1, y1 - t, y1), (x0, x0 + t, y0, y1), (x1 - t, x1, y0, y1)):
        P["Walls"].box(a, b, c, d, ztop, ztop + parapet)
    P["Base"].box(x0 - 0.05, x1 + 0.05, y0 - 0.05, y1 + 0.05, ztop + parapet, ztop + parapet + 0.08)   # coping
    if cornice:
        z = ztop + parapet - 0.1
        P[cornice_part].box(x0 - 0.45, x1 + 0.45, y0 - 0.5, y0 + 0.3, z - 0.15, z + 0.12)
        P[cornice_part].box(x0 - 0.3, x1 + 0.3, y0 - 0.3, y0 + 0.2, z - 0.45, z - 0.15)
        for k in range(int((x1 - x0) / 0.6)):                   # brackets
            x = x0 + 0.3 + k * 0.6
            P[cornice_part].box(x - 0.06, x + 0.06, y0 - 0.45, y0, z - 0.4, z - 0.15)


def chimney(P, x, y, z0, z1, w=0.6, d=0.6, part="Walls"):
    P[part].box(x - w / 2, x + w / 2, y - d / 2, y + d / 2, z0, z1)
    P["Base"].box(x - w / 2 - 0.05, x + w / 2 + 0.05, y - d / 2 - 0.05, y + d / 2 + 0.05, z1, z1 + 0.1)


def porch(P, x0, x1, y_wall, depth, z_floor, z_roof, posts=4, roof_rise=0.5, rail=True):
    """a front porch: a board deck on piers, steps to the walk, turned posts, a railing, a shed roof"""
    yf = y_wall - depth
    P["Wood"].box(x0, x1, yf, y_wall, z_floor - 0.12, z_floor)
    P["Base"].box(x0 + 0.1, x1 - 0.1, yf + 0.1, y_wall, 0.0, z_floor - 0.12)
    xm = (x0 + x1) / 2
    for k in range(int(math.ceil(z_floor / 0.18))):                  # steps
        z = z_floor - (k + 1) * 0.18
        P["Wood"].box(xm - 0.7, xm + 0.7, yf - (k + 1) * 0.28, yf - k * 0.28, max(0.0, z), z + 0.18)
    for k in range(posts):
        x = x0 + 0.12 + (x1 - x0 - 0.24) * k / max(1, posts - 1)
        P["Trim"].box(x - 0.08, x + 0.08, yf + 0.04, yf + 0.2, z_floor, z_roof)
    if rail:
        for a, b in ((x0 + 0.12, xm - 0.75), (xm + 0.75, x1 - 0.12)):
            P["Trim"].box(a, b, yf + 0.08, yf + 0.16, z_floor + 0.85, z_floor + 0.92)
            P["Trim"].box(a, b, yf + 0.08, yf + 0.16, z_floor + 0.08, z_floor + 0.14)
            for k in range(int((b - a) / 0.12)):
                x = a + 0.06 + k * 0.12
                P["Trim"].box(x - 0.02, x + 0.02, yf + 0.1, yf + 0.14, z_floor + 0.14, z_floor + 0.85)
    P["Roof"].quad((x0 - 0.2, yf - 0.3, z_roof), (x1 + 0.2, yf - 0.3, z_roof), (x1 + 0.2, y_wall, z_roof + roof_rise),
                   (x0 - 0.2, y_wall, z_roof + roof_rise))
    P["Trim"].box(x0 - 0.2, x1 + 0.2, yf - 0.32, yf - 0.1, z_roof - 0.22, z_roof)
    P["Trim"].quad((x0 - 0.2, y_wall, z_roof - 0.01), (x1 + 0.2, y_wall, z_roof - 0.01), (x1 + 0.2, yf - 0.3, z_roof - 0.01),
                   (x0 - 0.2, yf - 0.3, z_roof - 0.01))


def box_body(P, x0, x1, y0, y1, z0, floors, fh, t=0.22, front_wins=2, side_wins=2, back_wins=2, win_w=0.9,
             win_h=1.5, sill=0.85, door_at=None, door_w=1.0, shop=False, shutters=False, sill_part="Trim",
             head_part="Trim", panes=2):
    """the walls of a box building, floors high fh each from z0: windows on every face, a door on the front, and a
    storefront on the ground floor if `shop` (big glass, a recessed door, a transom and a sign band)"""
    ztop = z0 + floors * fh
    doors = [] if door_at is None else (list(door_at) if isinstance(door_at, (list, tuple)) else [door_at])
    # the side walls fit between the front and back ones (no doubled faces at the corners)
    faces = [("x", y0, -1, x0, x1, front_wins), ("x", y1, 1, x0, x1, back_wins), ("y", x0, -1, y0 + t, y1 - t, side_wins),
             ("y", x1, 1, y0 + t, y1 - t, side_wins)]
    for axis, at, sign, a0, a1, n in faces:
        holes = []
        for f in range(floors):
            zb = z0 + f * fh + sill
            if f == 0 and axis == "x" and sign < 0 and shop:
                continue
            for c0, c1 in spaced(a0 + 0.4, a1 - 0.4, n, win_w):
                if f == 0 and axis == "x" and sign < 0 and any(c0 - 0.4 < da < c1 + 0.4 for da in doors):
                    continue
                holes.append((c0, c1, zb, zb + win_h))
        front = axis == "x" and sign < 0
        if front and not shop:
            for da in doors:
                holes.append((da - door_w / 2, da + door_w / 2, z0, z0 + 2.15))
        if front and shop:
            holes.append((a0 + 0.5, a1 - 0.5, z0 + 0.45, z0 + fh - 0.9))
        holes_wall(P, "Walls", axis, at + (-t / 2 if sign > 0 else t / 2), a0, a1, z0, ztop, t, holes)
        for (c0, c1, zb, zt) in holes:
            if front and shop and zb < z0 + 0.5:
                continue
            if front and zb <= z0 + 0.01 and any(abs((c0 + c1) / 2 - da) < 0.01 for da in doors):
                door(P, axis, at + (-t / 2 if sign > 0 else t / 2), sign, t, c0, c1, zb, zt)
            else:
                window(P, axis, at + (-t / 2 if sign > 0 else t / 2), sign, t, c0, c1, zb, zt, panes=panes,
                       sill=sill_part, head=head_part, shutters=shutters)
    if shop:
        storefront(P, x0 + 0.5, x1 - 0.5, y0, z0, fh)
    if z0 < 2.0:
        P["Base"].box(x0 - 0.04, x1 + 0.04, y0 - 0.04, y1 + 0.04, 0.0, z0)   # foundation (the ground floor's only)
    return ztop


def storefront(P, x0, x1, y, z0, fh):
    """a main-street storefront: a low bulkhead, plate glass in a painted frame, a recessed door in the middle,
    transom lights above and a sign band"""
    g = y + 0.08
    zt = z0 + fh - 0.9
    xm = (x0 + x1) / 2
    P["Trim"].box(x0, x1, y - 0.06, y + 0.2, z0 + 0.45, z0 + 0.55)      # bulkhead cap
    P["Wood"].box(x0, x1, y + 0.05, y + 0.2, z0, z0 + 0.45)               # bulkhead
    P["ShopGlass"].box(x0 + 0.05, xm - 0.75, g - 0.01, g + 0.01, z0 + 0.55, zt - 0.6)
    P["ShopGlass"].box(xm + 0.75, x1 - 0.05, g - 0.01, g + 0.01, z0 + 0.55, zt - 0.6)
    for x in (x0, xm - 0.75, xm + 0.75, x1):
        P["Trim"].box(x - 0.05, x + 0.05, g - 0.05, g + 0.05, z0 + 0.45, zt)
    P["Trim"].box(x0, x1, g - 0.05, g + 0.05, zt - 0.65, zt - 0.55)
    P["Glass"].box(x0 + 0.05, x1 - 0.05, g - 0.01, g + 0.01, zt - 0.55, zt - 0.05)   # transoms
    for k in range(1, int((x1 - x0) / 0.6)):
        x = x0 + k * (x1 - x0) / int((x1 - x0) / 0.6)
        P["Trim"].box(x - 0.02, x + 0.02, g - 0.03, g + 0.03, zt - 0.55, zt)
    # the recessed entry: side glass, the door at the back of the recess, a floor
    P["ShopGlass"].box(xm - 0.75, xm - 0.73, g, g + 1.0, z0 + 0.55, zt - 0.6)
    P["ShopGlass"].box(xm + 0.73, xm + 0.75, g, g + 1.0, z0 + 0.55, zt - 0.6)
    door(P, "x", y + 1.0, -1, 0.2, xm - 0.5, xm + 0.5, z0, z0 + 2.3, glass=0.65)
    P["Base"].box(xm - 0.75, xm + 0.75, y, y + 1.0, z0 - 0.02, z0 + 0.01)
    # the shop inside, seen through the glass: a floor, the back wall and side walls, shelves and counters, lights
    yb = y + 6.0
    P["Inside"].quad((x0, y + 0.2, z0 + 0.01), (x1, y + 0.2, z0 + 0.01), (x1, yb, z0 + 0.01), (x0, yb, z0 + 0.01))
    P["Inside"].quad((x1, yb, z0), (x0, yb, z0), (x0, yb, zt), (x1, yb, zt))
    P["Inside"].quad((x0, yb, z0), (x0, y + 0.2, z0), (x0, y + 0.2, zt), (x0, yb, zt))
    P["Inside"].quad((x1, y + 0.2, z0), (x1, yb, z0), (x1, yb, zt), (x1, y + 0.2, zt))
    P["Inside"].quad((x0, y + 0.2, zt), (x0, yb, zt), (x1, yb, zt), (x1, y + 0.2, zt))
    for k in range(3):
        xs = x0 + 0.6 + (x1 - x0 - 1.2) * k / 2
        P["Wood"].box(xs - 0.9, xs + 0.9, yb - 0.5, yb - 0.05, z0, z0 + 2.0)          # shelves on the back wall
        for zz in (0.6, 1.1, 1.6):
            P["Goods"].box(xs - 0.85, xs + 0.85, yb - 0.45, yb - 0.1, z0 + zz, z0 + zz + 0.3)
        P["Light"].box(xs - 0.4, xs + 0.4, y + 2.5, y + 2.7, zt - 0.08, zt - 0.02)
    P["Wood"].box(x0 + 0.8, x0 + 3.6, y + 3.0, y + 3.7, z0, z0 + 1.0)               # the counter
    P["Trim"].box(x0 - 0.3, x1 + 0.3, y - 0.12, y + 0.05, zt, zt + 0.75)     # the sign band
    P["Trim"].box(x0 - 0.35, x1 + 0.35, y - 0.2, y + 0.05, zt + 0.75, zt + 0.85)


def awning(P, x0, x1, y, z, depth=1.6, drop=0.7, part="Awning"):
    P[part].quad((x0, y - depth, z - drop), (x1, y - depth, z - drop), (x1, y, z), (x0, y, z))
    P[part].quad((x0, y - depth, z - drop - 0.3), (x1, y - depth, z - drop - 0.3), (x1, y - depth, z - drop),
                 (x0, y - depth, z - drop))
    for x in (x0, x1):
        P[part].quad((x, y, z), (x, y - depth, z - drop), (x, y - depth, z - drop - 0.3), (x, y, z - 0.01))
    for x in (x0 + 0.2, x1 - 0.2):
        P["Metal"].box(x - 0.015, x + 0.015, y - depth + 0.05, y, z - 0.03, z)


def sawtooth(P, x0, x1, y0, y1, z, teeth=4, h=1.6):
    """a works' sawtooth roof: north lights (glass) and sloped iron"""
    step = (y1 - y0) / teeth
    for k in range(teeth):
        a, b = y0 + k * step, y0 + (k + 1) * step
        P["Roof"].quad((x0, a, z), (x1, a, z), (x1, b, z + h), (x0, b, z + h))
        P["Glass"].quad((x1, b, z), (x0, b, z), (x0, b, z + h), (x1, b, z + h))
        P["Walls"].quad((x0, a, z), (x0, b, z + h), (x0, b, z), (x0, b, z))
        P["Walls"].quad((x1, b, z), (x1, b, z + h), (x1, a, z), (x1, a, z))


def water_tank(P, x, y, z0):
    for dx in (-1.2, 1.2):
        for dy in (-1.2, 1.2):
            P["Metal"].box(x + dx - 0.07, x + dx + 0.07, y + dy - 0.07, y + dy + 0.07, z0, z0 + 3.0)
    P["Wood"].cylinder_z(x, y, z0 + 3.0, z0 + 6.0, 1.7, 20)
    P["Roof"].cylinder_z(x, y, z0 + 6.0, z0 + 6.1, 1.85, 20)
    P["Roof"].quad((x - 1.85, y, z0 + 6.1), (x, y - 1.85, z0 + 6.1), (x + 0.001, y, z0 + 7.0), (x, y, z0 + 7.0))
    P["Roof"].quad((x, y - 1.85, z0 + 6.1), (x + 1.85, y, z0 + 6.1), (x, y, z0 + 7.0), (x, y, z0 + 7.0))
    P["Roof"].quad((x + 1.85, y, z0 + 6.1), (x, y + 1.85, z0 + 6.1), (x, y, z0 + 7.0), (x, y, z0 + 7.0))
    P["Roof"].quad((x, y + 1.85, z0 + 6.1), (x - 1.85, y, z0 + 6.1), (x, y, z0 + 7.0), (x, y, z0 + 7.0))


# ----------------------------------------------------------------------------------------------------- the buildings
def house(P, w, d, set_back, storeys, roof, ridge="x", porch_w=None, porch_d=2.4, chim=True, rise=None, shutters=True,
          fw=2, sw=2, bay=False):
    """a wood-frame house: a block foundation, clapboard walls, windows each side, a front door with a porch or
    stoop, a gable or hip roof with an overhang, a chimney"""
    x0, x1 = -w / 2, w / 2
    y0, y1 = FRONT + set_back, FRONT + set_back + d
    zf, fh = 0.6, 2.9
    zt = box_body(P, x0, x1, y0, y1, zf, storeys, fh, front_wins=fw, side_wins=sw, back_wins=2, door_at=0.0 if fw % 2 == 0 else x0 + 1.4,
                  shutters=shutters)
    if bay:
        bx0, bx1 = x0 + 0.8, x0 + 3.2
        P["Walls"].box(bx0, bx1, y0 - 0.8, y0, zf, zf + fh * min(storeys, 2))
        for f in range(min(storeys, 2)):
            window(P, "x", y0 - 0.8 + 0.11, -1, 0.22, bx0 + 0.3, bx1 - 0.3, zf + f * fh + 0.85, zf + f * fh + 2.35)
        P["Roof"].quad((bx0 - 0.1, y0 - 0.95, zf + fh * min(storeys, 2)), (bx1 + 0.1, y0 - 0.95, zf + fh * min(storeys, 2)),
                       (bx1 + 0.1, y0, zf + fh * min(storeys, 2) + 0.5), (bx0 - 0.1, y0, zf + fh * min(storeys, 2) + 0.5))
    if roof == "gable":
        r = rise if rise is not None else (d / 2 if ridge == "x" else w / 2) * 0.75
        zr = gable_roof(P, x0, x1, y0, y1, zt, r, ridge=ridge)
    else:
        r = rise if rise is not None else min(w, d) / 2 * 0.55
        zr = hip_roof(P, x0, x1, y0, y1, zt, r)
    if porch_w:
        porch(P, -porch_w / 2, porch_w / 2, y0, porch_d, zf, zf + 2.7)
    else:                                                          # a stoop
        for k in range(3):
            P["Base"].box(-0.8, 0.8, y0 - 0.3 * (k + 1), y0, 0, zf - k * 0.2)
    if chim:
        chimney(P, x1 - 1.2, (y0 + y1) / 2 + 1.0, 0.0, zr + 0.8)
    # the front walk to the sidewalk
    P["Base"].box(-0.6, 0.6, FRONT, y0 - (porch_d if porch_w else 0.9), 0.0, 0.03)


def row_houses(P, units, w, d, set_back, storeys):
    """brick row houses (or a walk-up): flat roof and cornice, stoops, windows in rows"""
    x0, x1 = -w / 2, w / 2
    y0, y1 = FRONT + set_back, FRONT + set_back + d
    zf, fh = 0.9, 3.1
    doors = [x0 + w * (k + 0.5) / units for k in range(units)]
    zt = box_body(P, x0, x1, y0, y1, zf, storeys, fh, front_wins=units * 3, side_wins=3, back_wins=units * 2, win_h=1.7,
                  door_at=doors, door_w=1.1, sill_part="Base", head_part="Base", panes=1)
    for xc in doors:                                                  # each unit's stoop and railings
        for st in range(5):
            P["Base"].box(xc - 0.75, xc + 0.75, y0 - 0.3 * (st + 1), y0, 0, zf - st * 0.18)
        P["Metal"].box(xc - 0.8, xc - 0.76, y0 - 1.5, y0, zf, zf + 0.95)
        P["Metal"].box(xc + 0.76, xc + 0.8, y0 - 1.5, y0, zf, zf + 0.95)
    flat_roof(P, x0, x1, y0, y1, zt)
    for k in range(units):
        chimney(P, x0 + w * (k + 0.5) / units, y1 - 1.0, zt, zt + 1.8, part="Walls")


def main_street(P, w, d, storeys, set_back=0.0, cornice=True, awn=True, flats=True, fh0=4.2, fh=3.3, wins=3):
    """a brick commercial block: storefront below, offices or flats above, cornice"""
    x0, x1 = -w / 2, w / 2
    y0, y1 = FRONT + set_back, FRONT + set_back + d
    z0 = 0.15
    box_body(P, x0, x1, y0, y1, z0, 1, fh0, front_wins=0, side_wins=4, back_wins=2, shop=True)
    zt = z0 + fh0
    if storeys > 1:
        zt = box_body(P, x0, x1, y0, y1, z0 + fh0, storeys - 1, fh, front_wins=wins, side_wins=5, back_wins=3,
                      win_w=1.0, win_h=1.9, sill=0.8, sill_part="Base", head_part="Base", panes=1)
    flat_roof(P, x0, x1, y0, y1, zt, parapet=1.2 if cornice else 0.6, cornice=cornice)
    if awn:
        awning(P, x0 + 0.4, x1 - 0.4, y0, z0 + fh0 - 0.95)
    P["Base"].box(x0, x1, FRONT, y0, 0.0, 0.03) if set_back > 0 else None


def false_front(P, w, d):
    """a frontier-style wood store: a tall square false front hiding its gable roof, a porch roof over the walk"""
    x0, x1 = -w / 2, w / 2
    y0, y1 = FRONT + 0.5, FRONT + 0.5 + d
    z0, fh = 0.3, 3.8
    zt = box_body(P, x0, x1, y0, y1, z0, 1, fh, front_wins=0, side_wins=3, back_wins=1, shop=True)
    gable_roof(P, x0, x1, y0 + 0.3, y1, zt, w / 2 * 0.6, ridge="y", over=0.3)
    P["Walls"].box(x0, x1, y0 - 0.05, y0 + 0.2, zt, zt + 2.2)
    P["Trim"].box(x0 - 0.15, x1 + 0.15, y0 - 0.25, y0 + 0.2, zt + 2.2, zt + 2.4)
    porch(P, x0, x1, y0, 2.2, z0, z0 + 3.2, posts=4, roof_rise=0.3, rail=False)


def works(P, w, d, set_back, storeys, wall_part="Walls", roof="flat", fh=4.5, dock=True, saw=False, wins=4):
    x0, x1 = -w / 2, w / 2
    y0, y1 = FRONT + set_back, FRONT + set_back + d
    z0 = 0.2
    zt = box_body(P, x0, x1, y0, y1, z0, storeys, fh, front_wins=wins, side_wins=max(3, int(d / 4)), back_wins=wins,
                  win_w=1.8, win_h=2.0, sill=1.4, door_at=None, sill_part="Base", head_part="Base", panes=4)
    # a big freight door in the side, a loading dock with a canopy
    if dock:
        yd = y0 + d * 0.55
        P["Wood"].box(x1 + 0.0, x1 + 0.08, yd - 1.8, yd + 1.8, z0, z0 + 3.6)
        P["Base"].box(x1, x1 + 2.2, yd - 3.0, yd + 3.0, 0.0, 1.2)
        P["Roof"].quad((x1, yd - 3.2, z0 + 4.2), (x1, yd + 3.2, z0 + 4.2), (x1 + 2.6, yd + 3.2, z0 + 3.8), (x1 + 2.6, yd - 3.2, z0 + 3.8))
        P["Metal"].box(x1 + 2.4, x1 + 2.5, yd - 3.1, yd - 3.0, 1.2, z0 + 3.8)
        P["Metal"].box(x1 + 2.4, x1 + 2.5, yd + 3.0, yd + 3.1, 1.2, z0 + 3.8)
    if saw:
        sawtooth(P, x0, x1, y0, y1, zt, teeth=max(3, int(d / 6)))
    elif roof == "gable":
        gable_roof(P, x0, x1, y0, y1, zt, w / 2 * 0.35, ridge="y", over=0.3)
    else:
        flat_roof(P, x0, x1, y0, y1, zt, parapet=0.7, cornice=False)
    return x0, x1, y0, y1, zt


def tower(P, w, d, storeys, set_back=1.5, steps=0, fh=3.6, base="Stone"):
    """an office building: a stone base story, then floors of windows in rows, setbacks at the top (art deco)"""
    x0, x1 = -w / 2, w / 2
    y0, y1 = FRONT + set_back, FRONT + set_back + d
    z0 = 0.2
    box_body(P, x0, x1, y0, y1, z0, 1, 4.5, front_wins=3, side_wins=6, back_wins=3, win_w=1.6, win_h=2.6,
             sill=0.9, door_at=0.0, door_w=2.0, sill_part="Base", head_part="Base", panes=2)
    P[base].box(x0 - 0.06, x1 + 0.06, y0 - 0.06, y0 + 0.2, z0, z0 + 4.5)  # the stone front (over the walls)
    door(P, "x", y0 - 0.06 + 0.11, -1, 0.22, -1.0, 1.0, z0, z0 + 3.0, glass=0.8)
    z = z0 + 4.5
    body = storeys - 1 - steps * 2
    zt = box_body(P, x0, x1, y0, y1, z, body, fh, front_wins=4, side_wins=7, back_wins=4, win_w=1.3, win_h=1.9,
                  sill=0.8, sill_part="Base", head_part="Base", panes=1)
    for s in range(steps):
        inset = 1.5 * (s + 1)
        zt = box_body(P, x0 + inset, x1 - inset, y0 + inset, y1 - inset, zt, 2, fh, front_wins=3 - s, side_wins=6 - s,
                      back_wins=3 - s, win_w=1.2, win_h=1.9, sill=0.8, sill_part="Base", head_part="Base", panes=1)
        P["Roof"].quad((x0 + inset - 1.5, y0 + inset - 1.5, zt - 2 * fh + 0.05), (x1 - inset + 1.5, y0 + inset - 1.5, zt - 2 * fh + 0.05),
                       (x1 - inset + 1.5, y1 - inset + 1.5, zt - 2 * fh + 0.05), (x0 + inset - 1.5, y1 - inset + 1.5, zt - 2 * fh + 0.05))
    i = 1.5 * steps
    flat_roof(P, x0 + i, x1 - i, y0 + i, y1 - i, zt, parapet=1.0, cornice=steps == 0, cornice_part="Base")
    # vertical piers between the window columns, the art deco look
    for k in range(5):
        x = x0 + i + (w - 2 * i) * k / 4
        P["Base"].box(x - 0.15, x + 0.15, y0 + i - 0.12, y0 + i, z0 + 4.5, zt + 1.0)
    P["Base"].box(x0 + i - 0.3, x1 - i + 0.3, FRONT, y0, 0.0, 0.05)
    return zt


def bank(P):
    """a stone bank: a temple front with columns, steps, a pediment"""
    w, d = 13.0, 18.0
    x0, x1 = -w / 2, w / 2
    y0, y1 = FRONT + 3.0, FRONT + 3.0 + d
    z0 = 1.2
    zt = box_body(P, x0, x1, y0 + 2.2, y1, z0, 2, 3.8, front_wins=2, side_wins=4, back_wins=2, win_w=1.3, win_h=2.6,
                  door_at=0.0, door_w=1.8, sill_part="Base", head_part="Base", panes=2)
    P["Base"].box(x0, x1, y0, y0 + 2.2, 0.0, z0)                         # the portico floor
    for k in range(6):                                                      # steps the width of the front
        P["Base"].box(x0 + 0.5, x1 - 0.5, y0 - 0.32 * (k + 1), y0, 0.0, z0 - k * 0.2)
    for k in range(4):
        x = x0 + 1.2 + (w - 2.4) * k / 3
        P["Stone"].cylinder_z(x, y0 + 0.8, z0, zt - 0.8, 0.42, 16)
        P["Base"].box(x - 0.55, x + 0.55, y0 + 0.25, y0 + 1.35, z0, z0 + 0.3)
        P["Base"].box(x - 0.55, x + 0.55, y0 + 0.25, y0 + 1.35, zt - 0.8, zt - 0.55)
    P["Base"].box(x0 - 0.2, x1 + 0.2, y0 - 0.1, y1, zt - 0.55, zt)          # entablature
    P["Base"].quad((x0 - 0.2, y0 - 0.1, zt), (x1 + 0.2, y0 - 0.1, zt), (0.0, y0 - 0.1, zt + 2.2), (0.0, y0 - 0.1, zt + 2.2))
    P["Base"].quad((x1 + 0.2, y0 - 0.1, zt), (x0 - 0.2, y0 - 0.1, zt), (0.0, y0 - 0.1, zt + 2.2), (0.0, y0 - 0.1, zt + 2.2))
    gable_roof(P, x0 - 0.2, x1 + 0.2, y0 - 0.1, y1, zt, 2.2, ridge="y", over=0.15, gable_part="Base")
    P["Base"].box(-2.0, 2.0, FRONT, y0 - 1.9, 0.0, 0.05)


def factory(P, w, d, storeys, tank=False):
    x0, x1, y0, y1, zt = works(P, w, d, 2.0, storeys, fh=4.8, dock=True, wins=5)
    if tank:
        water_tank(P, x0 + 3.0, y1 - 3.5, zt + 0.9)
    else:
        P["Walls"].cylinder_z(x1 - 2.2, y1 - 2.2, 0.0, zt + 14.0, 1.1, 18)
        P["Base"].cylinder_z(x1 - 2.2, y1 - 2.2, zt + 14.0, zt + 14.5, 1.25, 18)
        P["Base"].cylinder_z(x1 - 2.2, y1 - 2.2, 0.0, 2.0, 1.5, 18)
    for k in range(3):                                                    # roof vents
        P["Metal"].cylinder_z(x0 + 3.0 + k * 3.0, (y0 + y1) / 2, zt + 0.9, zt + 1.9, 0.35, 12)


# variant -> (zone, level, wall kind, roof kind, builder)
VARIANTS = {
    "R1a": ("R", 1, "siding", "shingle", lambda P: house(P, 7.6, 7.4, 7.5, 1, "gable", "x", porch_w=None, fw=2)),
    "R1b": ("R", 1, "siding", "shingle", lambda P: house(P, 6.4, 9.0, 7.0, 1, "gable", "y", porch_w=6.4, porch_d=2.0, fw=1,
                                                         rise=2.6)),
    "R2a": ("R", 2, "siding", "shingle", lambda P: house(P, 9.0, 10.5, 7.0, 1, "hip", porch_w=9.0, rise=2.0, fw=2)),
    "R2b": ("R", 2, "siding", "shingle", lambda P: house(P, 9.6, 8.2, 7.5, 1, "gable", "x", rise=3.6, fw=2)),
    "R3a": ("R", 3, "siding", "shingle", lambda P: house(P, 9.0, 9.0, 7.0, 2, "hip", porch_w=9.0, rise=2.6, fw=2)),
    "R3b": ("R", 3, "siding", "slate", lambda P: house(P, 8.2, 12.0, 6.5, 2, "gable", "y", porch_w=8.2, porch_d=2.2, fw=1,
                                                       rise=3.8, bay=True)),
    "R4a": ("R", 4, "brick", "flat", lambda P: row_houses(P, 3, 14.0, 12.0, 3.5, 3)),
    "R4b": ("R", 4, "siding", "shingle", lambda P: house(P, 11.6, 11.0, 6.0, 2, "gable", "y", porch_w=11.6, porch_d=2.2,
                                                         fw=2, rise=3.6)),
    "R5a": ("R", 5, "brick", "flat", lambda P: row_houses(P, 2, 14.4, 22.0, 2.0, 4)),
    "R5b": ("R", 5, "brick", "flat", lambda P: row_houses(P, 1, 14.4, 24.0, 2.0, 5)),
    "C1a": ("C", 1, "siding", "shingle", lambda P: false_front(P, 8.0, 14.0)),
    "C1b": ("C", 1, "brick", "flat", lambda P: main_street(P, 10.0, 16.0, 1, set_back=0.5, cornice=False, awn=False)),
    "C2a": ("C", 2, "brick", "flat", lambda P: main_street(P, 14.0, 20.0, 1, set_back=0.3, cornice=True, awn=True)),
    "C2b": ("C", 2, "siding", "flat", lambda P: main_street(P, 12.0, 14.0, 2, set_back=0.5, cornice=False, awn=True, wins=3)),
    "C3a": ("C", 3, "brick", "flat", lambda P: main_street(P, 14.6, 22.0, 2, wins=3)),
    "C3b": ("C", 3, "brick", "flat", lambda P: main_street(P, 14.6, 20.0, 2, wins=4, awn=False)),
    "C4a": ("C", 4, "brick", "flat", lambda P: main_street(P, 14.8, 25.0, 3, wins=4)),
    "C4b": ("C", 4, "brick", "flat", lambda P: main_street(P, 14.8, 24.0, 3, wins=3, awn=False)),
    "C5a": ("C", 5, "brick", "flat", lambda P: main_street(P, 14.9, 28.0, 4, wins=4, fh0=5.0)),
    "C5b": ("C", 5, "brick", "flat", lambda P: main_street(P, 14.9, 26.0, 5, wins=4, awn=True, fh=3.2)),
    "I1a": ("I", 1, "iron", "iron", lambda P: works(P, 10.0, 14.0, 4.0, 1, roof="gable", fh=4.2, dock=False, wins=2)),
    "I1b": ("I", 1, "block", "flat", lambda P: works(P, 9.0, 12.0, 4.0, 1, fh=3.8, dock=False, wins=2)),
    "I2a": ("I", 2, "brick", "flat", lambda P: works(P, 13.0, 22.0, 3.0, 1, fh=5.0, wins=3)),
    "I2b": ("I", 2, "iron", "iron", lambda P: works(P, 13.0, 22.0, 3.0, 1, roof="gable", fh=5.5, wins=2)),
    "I3a": ("I", 3, "brick", "iron", lambda P: works(P, 14.0, 24.0, 2.5, 1, fh=5.5, saw=True, wins=4)),
    "I3b": ("I", 3, "block", "flat", lambda P: works(P, 14.0, 24.0, 2.5, 2, fh=4.5, wins=4)),
    "I4a": ("I", 4, "brick", "flat", lambda P: works(P, 14.5, 26.0, 2.0, 3, fh=4.5, wins=5)),
    "I4b": ("I", 4, "iron", "iron", lambda P: works(P, 14.5, 26.0, 2.0, 1, roof="gable", fh=9.0, wins=3)),
    "I5a": ("I", 5, "brick", "flat", lambda P: factory(P, 14.6, 26.0, 3)),
    "I5b": ("I", 5, "brick", "flat", lambda P: factory(P, 14.6, 26.0, 4, tank=True)),
    "O1a": ("O", 1, "brick", "flat", lambda P: main_street(P, 12.0, 14.0, 1, set_back=3.0, cornice=True, awn=False)),
    "O1b": ("O", 1, "siding", "shingle", lambda P: house(P, 10.0, 10.0, 6.0, 1, "hip", porch_w=None, rise=2.4, fw=3)),
    "O2a": ("O", 2, "stone", "slate", bank),
    "O2b": ("O", 2, "brick", "flat", lambda P: main_street(P, 14.0, 18.0, 2, set_back=2.0, awn=False, wins=4)),
    "O3a": ("O", 3, "concrete", "flat", lambda P: tower(P, 14.0, 20.0, 4)),
    "O3b": ("O", 3, "brick", "flat", lambda P: tower(P, 14.0, 20.0, 4, base="Base")),
    "O4a": ("O", 4, "concrete", "flat", lambda P: tower(P, 14.4, 24.0, 7)),
    "O4b": ("O", 4, "brick", "flat", lambda P: tower(P, 14.4, 24.0, 8, base="Base")),
    "O5a": ("O", 5, "concrete", "flat", lambda P: tower(P, 14.6, 26.0, 12, steps=1)),
    "O5b": ("O", 5, "stone", "flat", lambda P: tower(P, 14.6, 26.0, 15, steps=2)),
}


def materials():
    S = "Scanned"

    def scanned(name, set_, color=(1, 1, 1), rough=0.85, extra=None, tile=1.0):
        g = f"{S}/{set_}/{set_}"
        e = {"roughness.textureMap": f"../Textures/{g}_rough.png", "occlusion.diffuseTextureMap": f"../Textures/{g}_ao.png"}
        e.update(extra or {})
        mw.material(name, f"{g}_diff.png", color, rough=rough, normal=f"{g}_nor.png", tile=tile, extra=e)

    # clapboard: the painted boards turned to run across, in the colours American towns are painted
    side = {"uv.rotateDegrees": 90.0, "general.doubleSided": True}
    for name, c in (("White", (1.25, 1.25, 1.22)), ("Cream", (1.25, 1.15, 0.92)), ("Yellow", (1.25, 1.08, 0.62)),
                    ("Blue", (0.70, 0.86, 1.10)), ("Green", (0.72, 0.92, 0.72)), ("Red", (0.95, 0.42, 0.36)),
                    ("Grey", (0.82, 0.84, 0.86))):
        scanned(f"TownSiding{name}", "distressed_painted_planks", c, rough=0.7, extra=side)
    scanned("TownBrick2", "brick_wall_02", (0.95, 0.92, 0.9), extra={"general.doubleSided": True})
    scanned("TownBlock", "concrete_wall_004", (1.0, 1.0, 1.0), extra={"general.doubleSided": True})
    scanned("TownConcrete", "concrete_wall_004", (1.15, 1.12, 1.05), extra={"general.doubleSided": True})
    scanned("TownIron", "corrugated_iron_02", (1.0, 1.0, 1.0), rough=0.6, extra={"general.doubleSided": True})
    scanned("TownShingle", "grey_roof_01", (0.95, 0.95, 0.95), extra={"general.doubleSided": True})
    mw.material("TownTrim", None, (0.80, 0.79, 0.75), rough=0.5, normal="wood_normal.png",   # white paint
                extra={"general.doubleSided": True})
    mw.material("TownGlass", None, (0.015, 0.02, 0.022), rough=0.12, metal=0.0)
    mw.material("TownShopGlass", None, (0.03, 0.035, 0.04), rough=0.04, metal=0.0,
                extra={"opacity.mode": "Blended", "opacity.factor": 0.15, "opacity.alphaSource": "None",
                       "opacity.alphaAffectsSpecular": 1.0, "general.doubleSided": True})
    mw.material("TownGoods", "wood_basecolor.png", (0.55, 0.45, 0.35), rough=0.8)
    mw.material("TownAwning", None, (0.32, 0.08, 0.07), rough=0.9, extra={"general.doubleSided": True})
    scanned("TownStreet", "asphalt_02", (0.9, 0.9, 0.9), rough=0.9)
    scanned("TownSidewalk", "concrete_pavement", (1.05, 1.05, 1.02), rough=0.9)
    # lawns: the scanned meadow, mown greener; tiled at its real size across the scaled yard (the yard's UVs run 0..1,
    # so the game's lots, about 50 x 100 ft, get ~8 x 15 repeats)
    # (Dec 6: the sparse meadow scan read as bare soil from above; the leafy one, greener, reads as a mown lawn)
    scanned("TownLawn", "leafy_grass", (0.62, 0.95, 0.42), rough=0.95, tile=12.0)


def streets():
    """street pieces, 10 m long (x), laid end to end by the game and tilted to the ground: blacktop between 6 in
    granite-coloured curbs, and 6 ft concrete sidewalks each side (a 30 ft street and a 50 ft avenue with a centre line)"""
    for name, w in (("Street9", 9.0), ("Street15", 15.0)):
        a = kit.Mesh(3.0)
        a.box(0.0, 10.0, -w / 2, w / 2, -0.25, 0.0)
        a.save("Town", f"{name}Asphalt")
        c = kit.Mesh(1.0)
        for s_ in (-1, 1):
            y0 = s_ * w / 2
            c.box(0.0, 10.0, min(y0, y0 + s_ * 0.15), max(y0, y0 + s_ * 0.15), -0.25, 0.15)                 # curb
        c.save("Town", f"{name}Curb")
        k = kit.Mesh(1.8)
        for s_ in (-1, 1):
            y0 = s_ * (w / 2 + 0.15)
            k.box(0.0, 10.0, min(y0, y0 + s_ * 1.85), max(y0, y0 + s_ * 1.85), -0.25, 0.14)                   # sidewalk
            k.quad((0, y0 + s_ * 1.85, 0.14), (10, y0 + s_ * 1.85, 0.14), (10, y0 + s_ * 2.6, -0.4), (0, y0 + s_ * 2.6, -0.4)) \
                if s_ > 0 else k.quad((10, y0 + s_ * 1.85, 0.14), (0, y0 + s_ * 1.85, 0.14), (0, y0 + s_ * 2.6, -0.4), (10, y0 + s_ * 2.6, -0.4))
        k.save("Town", f"{name}Walk")
        if w > 10:
            p = kit.Mesh(1.0)
            for y in (-0.08, 0.08):
                p.box(0.0, 10.0, y - 0.05, y + 0.05, 0.0, 0.004)
            p.save("Town", f"{name}Paint")
    # a lot's lawn: a unit square the game scales to the lot and tilts to the ground (yards and empty lots are grass,
    # not the forest floor the trees were cleared from)
    y = kit.Mesh(1.0)
    y.quad((-0.5, -0.5, 0.0), (0.5, -0.5, 0.0), (0.5, 0.5, 0.0), (-0.5, 0.5, 0.0))
    y.save("Town", "Yard")
    # a plinth under buildings on sloping lots: a unit block hanging down from z = 0 (scaled to the footprint and drop)
    pl = kit.Mesh(1.0)
    pl.box(-0.5, 0.5, -0.5, 0.5, -1.0, 0.0)
    pl.save("Town", "Plinth")


def build_all():
    rows = []
    for vid, (zone, level, wall_kind, roof_kind, make) in VARIANTS.items():
        P = Parts()
        make(P)
        import numpy as _np
        wv = _np.array(P["Walls"].v)
        box = (float(wv[:, 0].min()), float(wv[:, 0].max()), float(wv[:, 1].min()), float(wv[:, 1].max()))
        parts = []
        for part, mesh in P.m.items():
            if not mesh.f:
                continue
            mesh.save("Town", f"{vid}{part}")
            if part == "Walls":
                mat = "@" + wall_kind
            elif part == "Roof":
                mat = ROOF_KINDS[roof_kind]
            else:
                mat = PART_MAT[part]
            parts.append((f"{vid}{part}", mat))
        rows.append((vid, zone, level, parts, box))
    return rows


def write_header(rows):
    zones = {"R": "Residential", "C": "Commercial", "I": "Industrial", "O": "Office"}
    lines = ["#pragma once", "// Iron Horizon: the town buildings' models, written by Tools/make_town_buildings.py. Do not edit.",
             "// A part's material: a name, or \"@<kind>\" for the walls, which the game picks per lot from WallKinds.",
             "#include \"../Sim/Economy.h\"", "", "namespace IronHorizon", "{",
             "    struct TownPart { const char* model; const char* material; };",
             "    // box: the walls' footprint in the lot frame (x0, x1, y0, y1; m)",
             "    struct TownBuilding { const char* id; Sim::Zone zone; int level; float box[4]; int parts; TownPart part[14]; };",
             "    struct WallKind { const char* kind; int count; const char* material[8]; };", "",
             "    inline constexpr WallKind WallKinds[] = {"]
    for k, mats in WALL_KINDS.items():
        lines.append(f'        {{"{k}", {len(mats)}, {{' + ", ".join(f'"{m}"' for m in mats) + "}},")
    lines.append("    };")
    lines.append("")
    lines.append("    inline constexpr TownBuilding TownBuildings[] = {")
    for vid, zone, level, parts, box in rows:
        ps = ", ".join(f'{{"{m}", "{mat}"}}' for m, mat in parts)
        b = ", ".join(f"{v:.2f}f" for v in box)
        lines.append(f'        {{"{vid}", Sim::Zone::{zones[zone]}, {level}, {{{b}}}, {len(parts)}, {{{ps}}}}},')
    lines.append("    };")
    lines.append("}")
    (ROOT / "Gem" / "Source" / "Game" / "TownBuildingData.h").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    only = sys.argv[1:]
    if only:
        VARIANTS = {k: v for k, v in VARIANTS.items() if k in only}
    materials()
    if not only:
        streets()
    rows = build_all()
    if not only:
        write_header(rows)
    for vid, zone, level, parts, box in rows:
        print(vid, zone, level, len(parts), "parts")
