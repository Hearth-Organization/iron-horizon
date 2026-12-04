"""Track kinds (Dec 4, the owner: "just as many types of track like trainz 22 does"): the meshes for every kind of
track in Gem/Source/Sim/TrackKind.h, laid end to end by the game like the first track panel.

Each panel comes in parts, so any rail goes with any ties and any ballast:
  TrackKinds/Rails<lb><W|J><S|L>     rails of that weight (AREMA/ASCE sections), welded or jointed, short or long
  TrackKinds/RailsN<lb>J<S|L>        3 ft narrow gauge rails          TrackKinds/RailsD<lb>J<S|L>  dual gauge (3 rails)
  TrackKinds/Ties<Wood|Concrete|Steel|NarrowWood><W|J><S|L>  the ties alone (one material: wood, concrete or steel)
  TrackKinds/Fast<Wood|Concrete|Steel|NarrowWood><W|J><S|L>  what holds the rails to them: tie plates and spikes on
                                                         wood, pads and spring clips on concrete and steel (metal)
  TrackKinds/Ballast<Std|Narrow><W|J><S|L>  the ballast section (its material picks granite, slag, cinders, dirt ...)
  TrackKinds/Paved<W|J><S|L>          street running: pavement up to the rail heads, with the flangeways open
(W|J: the welded or jointed panel lengths.)
Panel lengths: welded track 10 m (S) and 30 m (L); jointed track one 39 ft rail (S) and three (L), so the joint bars
fall in the right places, staggered: one rail's joints opposite the middle of the other's, as US track is laid.

Heights: rails have their top at z = 0. Ties, fastenings and ballast are built with the top of the tie plate at z = 0;
the game lowers them by the rail's height (RailFor(lb).height), so any rail weight sits right on any ties.
Our own plain designs (no maker's clip or plate design).

Run from the repo root: python3 Tools/make_track_kinds.py   (Blender's Python module, like the other make_* tools)
"""
import math
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_world as mw  # noqa: E402

IN = 0.0254
FT = 0.3048
STD_GAUGE = 56.5 * IN
NARROW_GAUGE = 36.0 * IN
# lb: (height, base, head width, web) in inches, as Gem/Source/Sim/TrackKind.cpp
SECTIONS = {60: (4.25, 4.25, 2.375, 0.5), 70: (4.625, 4.625, 2.4375, 0.515625), 85: (5.1875, 5.1875, 2.5625, 0.5625),
            90: (5.625, 5.125, 2.5625, 0.5625), 100: (6.0, 5.5, 2.6875, 0.5625), 112: (6.625, 5.5, 2.71875, 0.59375),
            115: (6.625, 5.5, 2.71875, 0.625), 132: (7.125, 6.0, 3.0, 0.65625), 136: (7.3125, 6.0, 2.9375, 0.6875),
            141: (7.4375, 6.0, 3.0, 0.6875)}
WELDED = {"S": 10.0, "L": 30.0}
JOINTED = {"S": 39 * FT, "L": 3 * 39 * FT}
# ties: (length ft, width in, height in, spacing in)
TIES = {"Wood": (8.5, 9.0, 7.0, 19.5), "Concrete": (8.25, 11.0, 9.0, 24.0), "Steel": (8.5, 10.5, 4.0, 24.0),
        "NarrowWood": (6.0, 8.0, 6.0, 22.0)}


def rail_outline(lb):
    """The rail's cross-section, (y, z) around the outline, top of the head at z = 0, centred on y = 0."""
    h, b, hw, w = (v * IN for v in SECTIONS[lb])
    flange = 0.09 * h      # base flange edge thickness
    head = 0.27 * h        # head depth
    return [(-b / 2, -h), (b / 2, -h), (b / 2, -h + flange), (w / 2, -h + 0.21 * h), (w / 2, -head - 0.03 * h),
            (hw / 2, -head), (hw / 2, -0.03 * h), (hw / 2 - 0.006, 0.0), (-hw / 2 + 0.006, 0.0), (-hw / 2, -0.03 * h),
            (-hw / 2, -head), (-w / 2, -head - 0.03 * h), (-w / 2, -h + 0.21 * h), (-b / 2, -h + flange)]


def rail_centres(gauge_kind, lb):
    hw = SECTIONS[lb][2] * IN
    std = STD_GAUGE / 2 + hw / 2
    if gauge_kind == "N":
        return [-(NARROW_GAUGE / 2 + hw / 2), NARROW_GAUGE / 2 + hw / 2]
    if gauge_kind == "D":
        # the common rail on the left (-y); the narrow gauge's own rail inside the standard right rail
        return [-std, std, -STD_GAUGE / 2 + NARROW_GAUGE + hw / 2]
    return [-std, std]


def joint_bar(mesh, x, c, lb, long_bars):
    """A pair of bars bolted through the web either side (36 in, 6 holes; old track 24 in, 4 holes), with nuts."""
    h, b, hw, w = (v * IN for v in SECTIONS[lb])
    half = (12.0 if not long_bars else 18.0) * IN
    holes = 4 if not long_bars else 6
    z0, z1 = -h + 0.22 * h, -0.30 * h
    for side in (-1, 1):
        y = c + side * (w / 2 + 0.012)
        mesh.box(x - half, x + half, y - 0.012, y + 0.012, z0, z1)
        for k in range(holes):
            bx = x - half + (k + 0.5) * 2 * half / holes
            yy = c + side * (w / 2 + 0.024 + 0.012)
            mesh.box(bx - 0.016, bx + 0.016, yy - 0.012, yy + 0.012, (z0 + z1) / 2 - 0.016, (z0 + z1) / 2 + 0.016)


def rails(gauge_kind, lb, joints, size):
    length = (JOINTED if joints == "J" else WELDED)[size]
    m = mw.Mesh(0.5)
    outline = rail_outline(lb)
    centres = rail_centres(gauge_kind, lb)
    for c in centres:
        m.section(0.0, length, [(c + y, z) for y, z in outline])
    if joints == "J":
        rail = 39 * FT
        modern = lb >= 112
        for i, c in enumerate(centres):
            offset = 0.0 if i % 2 == 0 else rail / 2
            x = offset
            while x < length - 0.01:
                joint_bar(m, x, c, lb, modern)
                x += rail
    tag = {"S": "", "N": "N", "D": "D"}[gauge_kind]
    m.save("TrackKinds", f"Rails{tag}{lb}{joints}{size}", smooth=False)


def ties(kind, size, length, rng):
    tl, tw, th, spacing = TIES[kind]
    tl, tw, th, spacing = tl * FT, tw * IN, th * IN, spacing * IN
    narrow = kind == "NarrowWood"
    gauge = NARROW_GAUGE if narrow else STD_GAUGE
    centres = [-(gauge / 2 + 0.037), gauge / 2 + 0.037]
    t = mw.Mesh(1.0)
    f = mw.Mesh(0.5)
    count = max(1, round(length / spacing))
    plate = 0.016 if kind in ("Wood", "NarrowWood") else 0.008
    top = -plate
    for i in range(count):
        jitter = 0.02 if kind != "Concrete" else 0.005
        x = (i + 0.5) * length / count + rng.uniform(-jitter, jitter)
        skew = rng.uniform(-0.015, 0.015) if kind != "Concrete" else 0.0
        if kind == "Concrete":
            # tapered: wider at the foot; a little thinner in the middle between the rails
            mid = top - th * 0.85
            t.box(x - tw / 2, x + tw / 2, -tl / 2, -0.55, top - th, top)
            t.box(x - tw / 2, x + tw / 2, 0.55, tl / 2, top - th, top)
            t.box(x - tw / 2 + 0.01, x + tw / 2 - 0.01, -0.55, 0.55, top - th, mid + th * 0.7)
        elif kind == "Steel":
            # an upside-down trough: a top plate and two skirts, the ends turned down into the ballast
            t.box(x - tw / 2, x + tw / 2, -tl / 2, tl / 2, top - 0.010, top)
            for s in (-1, 1):
                t.box(x + s * tw / 2 - 0.006, x + s * tw / 2 + 0.006, -tl / 2, tl / 2, top - th, top)
        else:
            sag = rng.uniform(-0.01, 0.005)
            t.box(x - tw / 2 + skew, x + tw / 2 + skew, -tl / 2, tl / 2, top - th + sag, top)
        for c in centres:
            if kind in ("Wood", "NarrowWood"):
                pw = 0.36 if not narrow else 0.28
                f.box(x - 0.09, x + 0.09, c - pw / 2, c + pw / 2, top, top + plate)           # tie plate
                for s in (-1, 1):                                                              # cut spikes, heads on the base
                    sy = c + s * 0.075
                    f.box(x - 0.008, x + 0.008, sy - 0.008, sy + 0.008, top + plate, top + plate + 0.020)
                    f.box(x - 0.011, x + 0.011, sy - 0.020 * s - 0.006, sy + 0.006, top + plate + 0.016, top + plate + 0.024)
            else:
                f.box(x - 0.08, x + 0.08, c - 0.09, c + 0.09, top, top + plate)                # pad and seat
                for s in (-1, 1):                                                              # shoulder and spring clip
                    sy = c + s * 0.095
                    f.box(x - 0.025, x + 0.025, sy - 0.018, sy + 0.018, top - 0.01, top + 0.045)
                    y0, y1 = sorted((c + s * 0.04, sy))
                    f.box(x - 0.012, x + 0.012, y0, y1, top + 0.030, top + 0.042)
    t.save("TrackKinds", f"Ties{kind}{size}")
    f.save("TrackKinds", f"Fast{kind}{size}")


def ballast(gauge_kind, size, length, rng):
    narrow = gauge_kind == "Narrow"
    k = 0.75 if narrow else 1.0
    top = -0.046                      # 3 cm below the tie tops (the cribs filled)
    toe = top - 0.178 - 0.30
    m = mw.Mesh(1.0)
    steps = max(1, round(length))
    profile = [(-4.4 * k, toe - 1.2), (-3.3 * k, toe), (-1.9 * k, top - 0.05), (-1.3 * k, top), (1.3 * k, top), (1.9 * k, top - 0.05),
               (3.3 * k, toe), (4.4 * k, toe - 1.2)]
    for i in range(steps):
        x0, x1 = length * i / steps, length * (i + 1) / steps
        for (ya, za), (yb, zb) in zip(profile, profile[1:]):
            j = rng.uniform(-0.01, 0.01)
            m.quad((x0, ya, za + (0 if abs(ya) > 3 * k else j)), (x1, ya, za), (x1, yb, zb), (x0, yb, zb))
    m.save("TrackKinds", f"Ballast{gauge_kind}{size}")


def paved(size, length):
    """Street running: the pavement level with the rail heads, open 2.5 in flangeways inside each rail, out 4 m."""
    m = mw.Mesh(1.0)
    c = STD_GAUGE / 2 + 0.037
    z = -0.004
    strips = [(-4.0, -c - 0.04), (-c + 0.037 + 0.064, c - 0.037 - 0.064), (c + 0.04, 4.0)]
    steps = max(1, round(length / 2))
    for i in range(steps):
        x0, x1 = length * i / steps, length * (i + 1) / steps
        for ya, yb in strips:
            m.quad((x0, ya, z), (x1, ya, z), (x1, yb, z), (x0, yb, z))
        for ya in (-c + 0.037, c - 0.037 - 0.064):        # the flangeways' floors, 1.5 in down
            m.quad((x0, ya, z - 0.04), (x1, ya, z - 0.04), (x1, ya + 0.064, z - 0.04), (x0, ya + 0.064, z - 0.04))
    m.save("TrackKinds", f"Paved{size}")


def materials():
    g = "Scanned/gravel_stones/gravel_stones"
    stone = {"roughness.textureMap": f"../Textures/{g}_rough.png", "occlusion.diffuseTextureMap": f"../Textures/{g}_ao.png",
             "parallax.textureMap": f"../Textures/{g}_disp.png", "parallax.factor": 0.04}
    # ballast: the same crushed stone, the colour of each rock (granite light grey, trap rock dark blue-grey, slag
    # rusty black, cinders sooty brown and finer); dirt and pavement their own pictures
    for name, col, tile in (("Granite", (1.0, 1.0, 1.0), 0.5), ("TrapRock", (0.52, 0.54, 0.58), 0.5),
                            ("Slag", (0.42, 0.35, 0.30), 0.5), ("Cinders", (0.26, 0.23, 0.21), 0.9)):
        mw.material(f"Ballast{name}", f"{g}_diff.png", col, rough=1.0, normal=f"{g}_nor.png", tile=tile, extra=dict(stone))
    mw.material("BallastDirt", "dirt_basecolor.png", (0.85, 0.80, 0.74), rough=1.0, normal="dirt_normal.png", tile=0.5)
    mw.material("BallastPaved", "concrete_basecolor.png", (0.62, 0.61, 0.58), rough=0.92, normal="concrete_normal.png", tile=0.5)
    # ties: new creosoted wood is near black-brown; old wood weathers silver-grey and checks; concrete ties go a dusty
    # grey-tan (Dec 4: the first ones in game read as bright white)
    mw.material("TieWood", "wood_basecolor.png", (0.22, 0.19, 0.17), rough=0.85, normal="wood_normal.png")
    mw.material("TieWoodOld", "wood_basecolor.png", (0.40, 0.41, 0.42), rough=0.95, normal="wood_normal.png")
    mw.material("TieConcrete", "concrete_basecolor.png", (0.58, 0.56, 0.52), rough=0.9, normal="concrete_normal.png")
    mw.material("TieSteel", "metal_basecolor.png", (0.34, 0.25, 0.19), rough=0.8, metal=0.6, normal="metal_normal.png")
    mw.material("TrackFastenings", "metal_basecolor.png", (0.30, 0.24, 0.20), rough=0.75, metal=0.7, normal="metal_normal.png")
    # rail on track that sees few trains rusts on top too
    mw.material("TrackRailsRusty", "metal_basecolor.png", (0.40, 0.24, 0.15), rough=0.8, metal=0.6, normal="metal_normal.png")


if __name__ == "__main__":
    what = set(sys.argv[1:]) or {"rails", "ties", "ballast", "materials"}
    rng = random.Random(11)
    if "materials" in what:
        materials()
    if "rails" in what:
        for lb in SECTIONS:
            for joints in ("W", "J"):
                for size in ("S", "L"):
                    rails("S", lb, joints, size)
        for lb in (60, 70):
            for size in ("S", "L"):
                rails("N", lb, "J", size)
        for size in ("S", "L"):
            rails("D", 90, "J", size)
    if "ties" in what:
        for kind in TIES:
            for joints, lengths in (("W", WELDED), ("J", JOINTED)):
                for size, length in lengths.items():
                    ties(kind, f"{joints}{size}", length, rng)
    if "ballast" in what:
        for joints, lengths in (("W", WELDED), ("J", JOINTED)):
            for size, length in lengths.items():
                ballast("Std", f"{joints}{size}", length, rng)
                ballast("Narrow", f"{joints}{size}", length, rng)
                paved(f"{joints}{size}", length)
