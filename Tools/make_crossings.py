"""Grade crossings (Dec 4, the owner: "do everything else that can be placed in trainz 22"; track plan step 4).

1. Picks where county roads cross the line at grade: where the track runs at ground level (not in a tunnel, cut or
   fill), the ground either side is gentle enough for a road, away from turnouts, the line's ends and each other.
   Each gets a kind, the way a US railroad protects a crossing by its traffic: crossbucks only (a farm road), flashing
   lights, lights and gates, or a cantilever over a wider road. Writes Gem/Source/Sim/CrossingData.h; the forest and
   grass tools keep the roads clear (they read that file).
2. Makes the kit (our own plain designs of the standard US parts, no railroad's or maker's markings):
     Crossings/CrossingPanels   concrete panels between and beside the rails, flush with the rail tops (road 1 m wide
                                per x unit: the game stretches it to the road's width)
     Crossings/RoadSegment      1 m of two-lane blacktop (x along the road; the game stretches and tilts each piece)
     Crossings/RoadPaint        its yellow centre line and white edge lines
     Crossings/Crossbuck        the white X on a galvanised post, RAILROAD CROSSING
     Crossings/FlasherMast      mast, crossbuck, a pair of 12 in lamp heads with their black backs and hoods, bell
     Crossings/FlasherLampL/R   the two lenses (lit or dark: the game swaps their materials as they wig-wag)
     Crossings/GateMechanism    the gate's drive box on the mast and its counterweights
     Crossings/GateArm          the arm, red and white stripes, three lamps; pivots on +y at its hub (raised = +90)
     Crossings/CantileverMast   a tall mast with a truss arm over the road, two more lamp pairs out over the lane
     Crossings/CantileverLampL/R
     Signs/WhistlePost          a white board with a black W, a quarter mile before each public crossing
Crossing frame: x along the track, y along the road, z up, z = 0 the rail top, the road's centre at x = 0.
Masts and signs are built for the road's right-hand side facing traffic coming from -y (the game turns them).

Run from the repo root with Blender's Python: python3 Tools/make_crossings.py
"""
import json
import math
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "roster"))
import make_world as mw  # noqa: E402
try:
    import kit  # noqa: E402  (Blender's Python: only the models need it)
except ImportError:
    kit = None

ROOT = mw.ROOT
TERRAIN = ROOT / "Assets" / "Terrain" / "mountainline"
TEX = ROOT / "Assets" / "Textures" / "Signs"
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
IN, FT = 0.0254, 0.3048
HALF = (1.435 + 0.074) / 2
ROAD = 24 * FT                      # two 12 ft lanes
KINDS = ("crossbucks", "flashers", "gates", "cantilever")


# ---------------------------------------------------------------- where the roads cross

def heights():
    meta = json.load(open(TERRAIN / "terrain.json"))
    q = np.asarray(Image.open(TERRAIN / "height_gsi16.tif"), np.float64)[::-1]
    h = meta["height_min"] + q / 65535.0 * (meta["height_max"] - meta["height_min"])
    lo, cell = np.array(meta["min"]), meta["cell"]

    def at(x, y):
        fx = (np.asarray(x) - lo[0]) / cell - 0.5
        fy = (np.asarray(y) - lo[1]) / cell - 0.5
        i = np.clip(np.floor(fx).astype(int), 0, h.shape[1] - 2)
        j = np.clip(np.floor(fy).astype(int), 0, h.shape[0] - 2)
        tx, ty = np.clip(fx - i, 0, 1), np.clip(fy - j, 0, 1)
        return (h[j, i] * (1 - tx) * (1 - ty) + h[j, i + 1] * tx * (1 - ty) + h[j + 1, i] * (1 - tx) * ty
                + h[j + 1, i + 1] * tx * ty)
    return at


STEP = 8.0                          # the road's profile: a height every 8 m along it
MAX_GRADE = 0.08                    # a county road's steepest
FLAT = 10.0                         # level with the rails this far each side of the track (the crossing's approach)


def design(ground, ys, rail):
    """A road's profile from the ground along it: the ground smoothed, level with the rails near the track, and never
    steeper than MAX_GRADE, worked outward from the crossing both ways."""
    k = np.exp(-0.5 * (np.arange(-6, 7) * STEP / 24.0) ** 2)
    k /= k.sum()
    padded = np.r_[np.full(6, ground[0]), ground, np.full(6, ground[-1])]
    t = np.convolve(padded, k, mode="same")[6:-6]
    t[np.abs(ys) <= FLAT] = rail
    mid = len(ys) // 2
    for rng_ in (range(mid + 1, len(ys)), range(mid - 1, -1, -1)):
        prev = mid
        for i in rng_:
            limit = MAX_GRADE * abs(ys[i] - ys[prev])
            t[i] = np.clip(t[i], t[prev] - limit, t[prev] + limit)
            prev = i
    return t


def pick(count=5, road_len=160.0):
    line = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    pts = np.array(line["points"])
    step = line["step"]
    station = np.arange(len(pts)) * step
    meta = json.load(open(TERRAIN / "terrain.json"))
    keep_off = [(0.0, 600.0), (station[-1] - 600.0, station[-1] + 1)]
    keep_off += [(a - 150.0, b + 150.0) for a, b in meta.get("tunnels", [])]
    for sd in line["sidings"]:
        keep_off.append((sd["from"] - 250.0, sd["to"] + 250.0))
    at = heights()
    ys = np.arange(-road_len, road_len + 0.1, STEP)
    good = []
    for k in range(5, len(pts) - 5):
        s = station[k]
        if any(a <= s <= b for a, b in keep_off):
            continue
        d = pts[k + 1, :2] - pts[k - 1, :2]
        d /= np.linalg.norm(d)
        n = np.array([-d[1], d[0]])
        # straight track (a crossing on a curve is a sight-line hazard): the heading barely turns over 200 m
        d2 = pts[k + 5, :2] - pts[k - 5, :2]
        if np.dot(d2 / np.linalg.norm(d2), d) < 0.999:
            continue
        rail = pts[k, 2]
        P = np.c_[pts[k, 0] + n[0] * ys, pts[k, 1] + n[1] * ys]
        ground = at(P[:, 0], P[:, 1])
        if np.max(np.abs(ground[np.abs(ys) <= 40.0] - rail)) > 6.0:   # the line is near the ground here (no deep cut or fill)
            continue
        if mw.lake_shore(P).max() > -30.0:                            # the road stays out of the lake
            continue
        road = design(ground, ys, rail)
        work = np.abs(road - ground)[np.abs(ys) > 16.0]
        if work.max() > 7.0:                                          # no more cut or fill than a county would build
            continue
        good.append((float(work.mean() + 0.2 * work.max()), s, k, road))
    good.sort(key=lambda g: g[0])
    chosen = []
    for score, s, k, road in good:
        if all(abs(s - c[0]) > 2500.0 for c in chosen):
            chosen.append((s, k, road))
        if len(chosen) == count:
            break
    chosen.sort(key=lambda c: c[0])
    out = []
    order = ["gates", "flashers", "cantilever", "crossbucks", "gates", "flashers"]
    for i, (s, k, road) in enumerate(chosen):
        kind = order[i % len(order)]
        width = ROAD + (8 * FT if kind == "cantilever" else 0.0)
        out.append({"station": float(s), "kind": kind, "width": round(width, 2), "length": road_len,
                    "profile": [round(float(z), 2) for z in road]})
    return out


def write_data(crossings):
    n = len(crossings[0]["profile"]) if crossings else 1
    lines = ["// Generated by Tools/make_crossings.py: where county roads cross the line at grade. Do not edit by hand.",
             "#pragma once", "", "namespace IronHorizon::Sim::CrossingData", "{",
             "    // kind: 0 crossbucks, 1 flashers, 2 gates, 3 cantilever. The road runs square to the track, its centre",
             "    // line's height every Step metres from -length to +length (left of the line's direction is +).",
             f"    inline constexpr double Step = {STEP};",
             f"    inline constexpr int Heights = {n};",
             "    struct Entry { double station; int kind; double width; double length; double profile[Heights]; };",
             f"    inline constexpr int Count = {len(crossings)};",
             "    inline constexpr Entry Crossings[Count > 0 ? Count : 1] = {"]
    for c in crossings:
        prof = ", ".join(f"{z:.2f}" for z in c["profile"])
        lines.append(f"        {{{c['station']:.1f}, {KINDS.index(c['kind'])}, {c['width']:.2f}, {c['length']:.1f}, {{{prof}}}}},   // {c['kind']}")
    lines += ["    };", "}", ""]
    (ROOT / "Gem" / "Source" / "Sim" / "CrossingData.h").write_text("\n".join(lines))


def read_data():
    """The crossings as written: [(station, kind, width, length, profile heights)] (for make_world.py's ground,
    make_forest.py and make_grass_map.py)."""
    path = ROOT / "Gem" / "Source" / "Sim" / "CrossingData.h"
    if not path.exists():
        return []
    text = path.read_text()
    out = []
    for a, b, c, d, prof in re.findall(r"\{([\d.]+), (\d), ([\d.]+), ([\d.]+), \{([^}]*)\}\}", text):
        out.append((float(a), int(b), float(c), float(d), np.array([float(z) for z in prof.split(",")])))
    return out


def roads():
    """Each crossing road as (centre (x, y), direction along the road, half width, length, profile) in the world."""
    line = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    pts = np.array(line["points"])
    step = line["step"]
    out = []
    for s, kind, width, length, prof in read_data():
        k = int(round(s / step))
        d = pts[min(k + 1, len(pts) - 1), :2] - pts[max(k - 1, 0), :2]
        d /= np.linalg.norm(d)
        out.append((pts[k, :2].copy(), np.array([-d[1], d[0]]), width / 2, length, prof))
    return out


def road_points(spacing=2.0):
    """Points along every crossing road (x, y), for keeping trees and tall grass off them, and their half widths."""
    out, half = [], []
    for c, n, hw, length, prof in roads():
        for y in np.arange(-length, length + 0.1, spacing):
            out.append(c + n * y)
            half.append(hw)
    return np.array(out).reshape(-1, 2), np.array(half)


# ---------------------------------------------------------------- textures

def write_tex(name, img):
    """Saved upside down: the engine reads v = 0 from the file's top row, and our quads' v grows upward."""
    TEX.mkdir(parents=True, exist_ok=True)
    img.transpose(Image.FLIP_TOP_BOTTOM).save(TEX / f"{name}.png")


def crossbuck_texture():
    """One blade: white reflective sheeting, a thin black border, RAILROAD or CROSSING in black (9 in by 48 in)."""
    for word in ("RAILROAD", "CROSSING"):
        w, h = 1024, 192
        img = Image.new("RGB", (w, h), (238, 238, 232))
        d = ImageDraw.Draw(img)
        d.rectangle([4, 4, w - 5, h - 5], outline=(15, 15, 15), width=8)
        font = ImageFont.truetype(FONT, 118)
        box = d.textbbox((0, 0), word, font=font)
        d.text(((w - (box[2] - box[0])) / 2 - box[0], (h - (box[3] - box[1])) / 2 - box[1]), word, fill=(15, 15, 15), font=font)
        write_tex(f"crossbuck_{word.lower()}", img)


def whistle_texture():
    size = 256
    img = Image.new("RGB", (size, size), (236, 236, 230))
    d = ImageDraw.Draw(img)
    d.rectangle([5, 5, size - 6, size - 6], outline=(15, 15, 15), width=10)
    font = ImageFont.truetype(FONT, 190)
    box = d.textbbox((0, 0), "W", font=font)
    d.text(((size - (box[2] - box[0])) / 2 - box[0], (size - (box[3] - box[1])) / 2 - box[1]), "W", fill=(15, 15, 15), font=font)
    write_tex("whistle", img)


def stripes_texture():
    """The gate arm's 16 in red and white diagonal stripes (u along the arm, 1 unit = 1 m)."""
    w, h = 512, 512
    a = np.zeros((h, w, 3), np.uint8)
    u = np.arange(w)[None, :] / w + np.arange(h)[:, None] / h      # one tile is 4 stripes along and 4 up: they run at 45
    red = (np.floor(u * 4) % 2 == 0)
    a[red] = (190, 20, 18)
    a[~red] = (236, 236, 230)
    write_tex("gate_stripes", Image.fromarray(a))


def asphalt_textures():
    """Weathered blacktop: dark binder, grey stone showing through where traffic has worn it, cracks sealed in tar,
    and a normal map from the same stones. 4 m square, tiles."""
    rng = np.random.default_rng(7)
    n = 1024
    yy, xx = np.mgrid[0:n, 0:n] / n
    base = np.full((n, n), 0.11)
    for scale, amp in ((4, 0.05), (16, 0.03), (64, 0.025)):
        g = rng.random((scale + 1, scale + 1))
        gi = np.kron(g, np.ones((n // scale + 1, n // scale + 1)))[:n, :n]
        base += (gi - 0.5) * amp
    stones = rng.random((n, n))
    grain = np.where(stones > 0.85, 0.04 + 0.05 * rng.random((n, n)), 0.0)
    worn = 0.5 + 0.5 * np.sin(yy * math.tau * 2.0)            # the wheel paths are paler (u across the lane)
    val = base + grain * (0.4 + 0.6 * worn)
    # sealed cracks: thin dark wandering lines
    img = Image.fromarray(np.clip(val * 255, 0, 255).astype(np.uint8)).convert("RGB")
    d = ImageDraw.Draw(img)
    for _ in range(14):
        x, y = rng.random(2) * n
        for _ in range(40):
            nx, ny = x + rng.normal(0, 14), y + rng.normal(0, 14)
            d.line([(x, y), (nx, ny)], fill=(18, 18, 18), width=3)
            x, y = nx % n, ny % n
    mw.ROOT.joinpath("Assets", "Textures").mkdir(exist_ok=True)
    img.save(ROOT / "Assets" / "Textures" / "asphalt_basecolor.png")
    hgt = grain + base
    gy, gx = np.gradient(hgt)
    nz = np.ones_like(gx)
    nrm = np.stack([-gx * 5, -gy * 5, nz], -1)
    nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True)
    Image.fromarray(((nrm * 0.5 + 0.5) * 255).astype(np.uint8)).save(ROOT / "Assets" / "Textures" / "asphalt_normal.png")


# ---------------------------------------------------------------- the kit

def panels():
    """Precast concrete crossing panels, 1 m along the track per unit x (stretched to the road's width), with the
    flangeways open beside the rails' inner faces. The rails themselves are the track's."""
    m = kit.Mesh(1.0)
    top, depth = 0.0, -0.25
    gap = 0.065                                        # 2.5 in flangeway
    head = 0.037
    for y0, y1 in ((-HALF + head + gap, HALF - head - gap), (HALF + head + 0.01, HALF + 1.4), (-HALF - 1.4, -HALF - head - 0.01)):
        m.box(-0.5, 0.5, y0, y1, depth, top - 0.005)
    # the panels' outer edges ramp down into the road's blacktop
    m.save("Crossings", "CrossingPanels")


def road():
    m = kit.Mesh(4.0)
    m.box(0.0, 1.0, -0.5, 0.5, -0.30, 0.0)         # 1 m by 1 m by a foot of base; stretched in x (length) and y (width)
    m.save("Crossings", "RoadSegment")
    p = kit.Mesh(1.0)
    line = 4 * IN
    for y in (-0.5 + 0.03, 0.5 - 0.03):            # edge lines, a little in from each edge (as fractions of the width)
        p.box(0.0, 1.0, y - line / 2 / 7.3, y + line / 2 / 7.3, 0.0, 0.004)
    p.save("Crossings", "RoadPaintWhite")
    q = kit.Mesh(1.0)
    for y in (-0.008, 0.008):                      # double yellow: no passing over the tracks
        q.box(0.0, 1.0, y - line / 2 / 7.3, y + line / 2 / 7.3, 0.0, 0.004)
    q.save("Crossings", "RoadPaintYellow")
    # the gravel shoulder and the fill's side slope down to the ground, for the road's +y edge (x 0..1 stretched like
    # the road; the game turns it round for the other edge): 2 ft of level gravel, then 1 on 1.5 down 5 ft
    sh = kit.Mesh(2.0)
    sh.quad((0, 0, -0.02), (1, 0, -0.02), (1, 0.6, -0.04), (0, 0.6, -0.04))
    sh.quad((0, 0.6, -0.04), (1, 0.6, -0.04), (1, 0.6 + 2.25, -1.54), (0, 0.6 + 2.25, -1.54))
    sh.save("Crossings", "RoadShoulder")


def uvquad(m, pts, uvs=((0, 0), (1, 0), (1, 1), (0, 1))):
    """A quad with its own UVs (make_world's are box-projected); a, b, c, d counter-clockwise seen from its front."""
    n = len(m.v)
    for p, uv in zip(pts, uvs):
        m.v.append(tuple(float(c) for c in p))
        m.u.append(uv)
    m.f.append((n, n + 1, n + 2, n + 3))


def crossbuck_blades(m_rail, m_cross, z, front=-0.07):
    """Two 48 in by 9 in blades at 90 degrees to each other, on the post's face (the face looks toward -y)."""
    L, H = 48 * IN, 9 * IN
    for mesh, ang in ((m_rail, math.radians(45)), (m_cross, math.radians(-45))):
        c, s = math.cos(ang), math.sin(ang)
        y = front if mesh is m_rail else front + 0.005

        def P(u, v):
            return (u * c - v * s, y, z + u * s + v * c)
        a, b, cc, d = P(-L / 2, -H / 2), P(L / 2, -H / 2), P(L / 2, H / 2), P(-L / 2, H / 2)
        uvquad(mesh, (a, b, cc, d))                     # the front, facing -y
        uvquad(mesh, (d, cc, b, a), ((0.03, 0.5),) * 4)    # its back: plain (a white patch of the face's texture)


def crossbuck_post(m, top):
    m.cylinder_z(0.0, 0.0, -0.6, top, 0.045, 12)        # 3.5 in galvanised pipe
    m.box(-0.12, 0.12, -0.12, 0.12, -0.6, -0.3)         # its footing


def crossbuck():
    post = kit.Mesh(0.5)
    crossbuck_post(post, 3.3)
    post.save("Crossings", "CrossbuckPost")
    for z, front, prefix in ((3.0, -0.07, "Crossbuck"), (3.75, -0.07, "FlasherBuck"), (3.75, -0.16, "CantileverBuck")):
        r, c = kit.Mesh(1.0), kit.Mesh(1.0)
        crossbuck_blades(r, c, z, front)
        r.save("Crossings", prefix + "Railroad")
        c.save("Crossings", prefix + "Crossing")


def lamp_head(m, x, z, toward=-1.0):
    """A 12 in lamp: a 20 in round black background, the housing behind, a hood over the top of the lens."""
    y = 0.0
    segs = 20
    for i in range(segs):
        a0, a1 = math.tau * i / segs, math.tau * (i + 1) / segs
        r = 10 * IN
        p0 = (x, y - 0.02, z)
        p1 = (x + r * math.cos(a0), y - 0.02, z + r * math.sin(a0))
        p2 = (x + r * math.cos(a1), y - 0.02, z + r * math.sin(a1))
        m.quad(p0, p1, p2, p0)
        m.quad(p0, p2, p1, p0)
    m.cylinder_y(x, z, -0.02, 0.18, 0.17, 16)                # the housing
    # the hood: a half tube sticking out over the lens toward traffic
    for i in range(10):
        a0, a1 = math.pi * i / 10, math.pi * (i + 1) / 10
        r = 0.165
        m.box(x + r * math.cos(a1) - 0.004, x + r * math.cos(a0) + 0.004, -0.26, -0.03,
              z + r * math.sin(a0) - 0.004, z + r * math.sin(a0) + 0.004)


def lens(x, z):
    m = kit.Mesh(0.3)
    segs = 20
    r = 6 * IN
    for i in range(segs):
        a0, a1 = math.tau * i / segs, math.tau * (i + 1) / segs
        p0 = (x, -0.035, z)
        p1 = (x + r * math.cos(a0), -0.035, z + r * math.sin(a0))
        p2 = (x + r * math.cos(a1), -0.035, z + r * math.sin(a1))
        m.quad(p0, p2, p1, p0)                                  # faces -y
    return m


def flasher():
    """A flashing-light signal: 4.5 in mast on a concrete foundation with its junction box, crossbuck at the top,
    the lamp pair across it at 10 ft, the bell on the very top. Faces -y."""
    m = kit.Mesh(0.5)
    m.box(-0.35, 0.35, -0.35, 0.35, -0.8, -0.15)                 # foundation, a little above grade
    m.cylinder_z(0.0, 0.0, -0.15, 4.25, 0.057, 14)               # mast
    m.box(-0.18, 0.18, 0.06, 0.30, 0.25, 0.85)                   # junction box behind
    m.box(-0.55, 0.55, -0.03, 0.03, 3.00, 3.08)                  # the crossarm the lamps hang on
    for x in (-0.38, 0.38):
        lamp_head(m, x, 3.04)
    m.cylinder_z(0.0, 0.0, 4.25, 4.40, 0.10, 14)                 # bell housing
    m.save("Crossings", "FlasherMast")
    for x, name in ((-0.38, "FlasherLampL"), (0.38, "FlasherLampR")):
        lens(x, 3.04).save("Crossings", name)


def gate():
    """The gate mechanism on the mast's road side at 3 ft, and its arm: 32 ft of fibreglass, stripes, three lamps,
    hub at the origin of its own mesh, pointing along +x when down."""
    g = kit.Mesh(0.5)
    g.box(-0.22, 0.22, -0.28, 0.08, 0.55, 1.35)                  # the drive box
    g.box(-0.05, 0.05, -0.34, -0.28, 0.85, 1.05)                 # the hub boss
    for i in (-1, 1):                                            # counterweight arms and weights, out the back
        g.box(-0.05 + i * 0.12, 0.05 + i * 0.12, -0.40, -0.34, 0.92, 0.98)
    g.box(-1.20, -0.25, -0.46, -0.36, 0.80, 1.10)                # counterweights (stay with the box here)
    g.save("Crossings", "GateMechanism")
    a = kit.Mesh(4 * 16 * IN)                                    # the stripes' texture is four 16 in stripes
    length = 32 * FT
    a.box(0.15, length, -0.05, 0.05, -0.07, 0.07)                # the arm (tapers in reality; plain here)
    a.box(-0.15, 0.15, -0.06, 0.06, -0.12, 0.12)                 # its clamp on the hub
    a.save("Crossings", "GateArm")
    lamps = kit.Mesh(0.3)
    for x in (2.0, 5.5, length - 0.25):
        for y0, y1 in ((-0.09, -0.05), (0.05, 0.09)):              # a lamp each way on each of the three
            lamps.box(x - 0.07, x + 0.07, y0, y1, 0.07, 0.21)
    lamps.save("Crossings", "GateLamps")


def cantilever():
    """A cantilever: a 10 in mast to 22 ft, a two-chord truss out 24 ft over the road, two lamp pairs over the lane,
    a walkway. Faces -y, the arm reaching +x (over the lane the traffic is in)."""
    m = kit.Mesh(0.5)
    m.box(-0.5, 0.5, -0.5, 0.5, -1.0, -0.15)
    m.cylinder_z(0.0, 0.0, -0.15, 7.0, 0.12, 16)
    reach = 24 * FT
    for z in (6.15, 6.85):
        m.box(0.0, reach, -0.06, 0.06, z - 0.05, z + 0.05)       # top and bottom chords
    x = 0.4
    k = 0
    while x < reach:                                             # diagonal lacing
        za, zb = (6.15, 6.85) if k % 2 == 0 else (6.85, 6.15)
        steps = 6
        for j in range(steps):
            xa = x + 0.7 * j / steps
            m.box(xa, xa + 0.7 / steps + 0.02, -0.03, 0.03,
                  min(za + (zb - za) * j / steps, za + (zb - za) * (j + 1) / steps) - 0.02,
                  max(za + (zb - za) * j / steps, za + (zb - za) * (j + 1) / steps) + 0.02)
        x += 0.7
        k += 1
    m.box(0.3, reach, -0.45, -0.07, 6.10, 6.13)                  # the walkway grating
    for cx in (reach * 0.45, reach * 0.85):
        m.box(cx - 0.55, cx + 0.55, -0.03, 0.03, 5.70, 6.10)     # hanger
        for dx in (-0.38, 0.38):
            lamp_head(m, cx + dx, 5.55)
    m.cylinder_z(0.0, 0.0, 7.0, 7.15, 0.10, 14)                  # bell
    for dx in (-0.38, 0.38):                                     # a pair on the mast too, at the usual height
        lamp_head(m, dx, 3.04)
    m.box(-0.55, 0.55, -0.03, 0.03, 3.00, 3.08)
    mirror_x(m)
    m.save("Crossings", "CantileverMast")
    for side, name in ((-0.38, "CantileverLampL"), (0.38, "CantileverLampR")):
        lm = kit.Mesh(0.3)
        _merge_lenses(lm, [(side, 3.04), (reach * 0.45 + side, 5.55), (reach * 0.85 + side, 5.55)])
        mirror_x(lm)
        lm.save("Crossings", name)


def mirror_x(m):
    """Mirrored left for right (x to -x), its faces turned so they still face out."""
    m.v = [(-x, y, z) for x, y, z in m.v]
    m.f = [tuple(reversed(f)) for f in m.f]


def _merge_lenses(m, spots):
    segs = 20
    r = 6 * IN
    for x, z in spots:
        for i in range(segs):
            a0, a1 = math.tau * i / segs, math.tau * (i + 1) / segs
            p0 = (x, -0.035, z)
            p1 = (x + r * math.cos(a0), -0.035, z + r * math.sin(a0))
            p2 = (x + r * math.cos(a1), -0.035, z + r * math.sin(a1))
            m.quad(p0, p2, p1, p0)


def whistle_post():
    """A white board with a black W on a post, facing -x (the trains coming from -x), as make_signs.py's boards."""
    p = kit.Mesh(0.5)
    p.box(0.02, 0.06, -0.02, 0.02, -0.5, 1.9)
    p.box(0.0, 0.02, -0.23, 0.23, 1.40, 1.86)
    p.save("Signs", "WhistlePostPost")
    s = kit.Mesh(0.46)
    x = -0.002
    uvquad(s, ((x, 0.23, 1.40), (x, -0.23, 1.40), (x, -0.23, 1.86), (x, 0.23, 1.86)))
    s.save("Signs", "WhistlePost")


def materials():
    crossbuck_texture()
    whistle_texture()
    stripes_texture()
    asphalt_textures()
    mw.material("CrossingConcrete", "concrete_basecolor.png", (0.72, 0.70, 0.66), rough=0.85, normal="concrete_normal.png", tile=0.5)
    mw.material("Asphalt", "asphalt_basecolor.png", (1, 1, 1), rough=0.88, normal="asphalt_normal.png", tile=0.25)
    mw.material("RoadGravel", "gravel_basecolor.png", (0.85, 0.82, 0.78), rough=0.9, normal="gravel_normal.png", tile=0.5)
    mw.material("RoadPaintWhite", None, (0.80, 0.80, 0.76), rough=0.6)
    mw.material("RoadPaintYellow", None, (0.85, 0.62, 0.08), rough=0.6)
    mw.material("CrossingSteel", "metal_basecolor.png", (0.55, 0.56, 0.57), rough=0.45, metal=0.8)
    mw.material("CrossingBlack", "metal_basecolor.png", (0.03, 0.03, 0.03), rough=0.55, metal=0.2)
    mw.material("CrossbuckRailroad", "Signs/crossbuck_railroad.png", (1, 1, 1), rough=0.4)
    mw.material("CrossbuckCrossing", "Signs/crossbuck_crossing.png", (1, 1, 1), rough=0.4)
    mw.material("GateStripes", "Signs/gate_stripes.png", (1, 1, 1), rough=0.5)
    mw.material("CrossingLampDark", None, (0.20, 0.02, 0.02), rough=0.15)
    mw.material("CrossingLampLit", None, (0.6, 0.05, 0.03), rough=0.15,
                extra={"emissive.enable": True, "emissive.color": [1.0, 0.08, 0.03, 1.0], "emissive.intensity": 9.0})
    mw.material("WhistlePost", "Signs/whistle.png", (1, 1, 1), rough=0.6)
    mw.material("FlasherBuckRailroad", "Signs/crossbuck_railroad.png", (1, 1, 1), rough=0.4)
    mw.material("FlasherBuckCrossing", "Signs/crossbuck_crossing.png", (1, 1, 1), rough=0.4)
    mw.material("CantileverBuckRailroad", "Signs/crossbuck_railroad.png", (1, 1, 1), rough=0.4)
    mw.material("CantileverBuckCrossing", "Signs/crossbuck_crossing.png", (1, 1, 1), rough=0.4)


if __name__ == "__main__":
    # where the roads cross is picked once ("pick" picks again): the ground is graded for the roads it picked, so
    # picking again from the graded ground would move them
    if "pick" in sys.argv or not read_data():
        write_data(pick())
    crossings = [{"station": a, "kind": KINDS[b], "width": c} for a, b, c, d, p in read_data()]
    for c in crossings:
        print(f"mile {c['station'] / 1609.344:6.2f}  {c['kind']:<10}  road {c['width'] / FT:.0f} ft")
    materials()
    panels()
    road()
    crossbuck()
    flasher()
    gate()
    cantilever()
    whistle_post()
