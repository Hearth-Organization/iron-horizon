"""The mountain line's forests: where trees grow, which kinds, and every tree's place, from the terrain's own heights.

usage: python3 Tools/make_forest.py      (after Tools/make_heightmap.py; needs numpy, scipy, Pillow)

Where trees grow (fields()), as in the real Rockies' valleys and slopes:
  - none above the tree line (fading out 700-820 m), on cliffs (slope over about 45 degrees), within 20 m of the
    track (the railway keeps its right of way clear), in the lake or on its shore, or in meadows and clearings
  - which kinds: cottonwoods, birch and red maple by the water; oaks and maples on the low valley sides; aspen in
    groves; ponderosa pine on dry south-facing slopes; lodgepole pine and Douglas-fir on the middle slopes;
    Engelmann spruce high up
Writes Assets/World/forest.bin: every tree within 1.6 km of the line, sorted into 64 m cells, for the game to stream
round the camera (Gem/Source/Game/Forest.cpp reads it):
  "IHFR", version 1, cell size, origin x y (float32), cells across x y (int32), then (cells + 1) uint32 offsets
  into the trees, then 8 bytes a tree: x and y in the cell (uint16, 0..65535 across it), height of its foot
  ((z + 100) * 50, uint16), kind * 4 + variant (uint8), yaw (high 4 bits, 16ths of a turn) and size (low 4 bits,
  0.55 + 0.04 * n of the model's own size).
"""
import json
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import make_world as mw  # noqa: E402

TERRAIN = mw.ROOT / "Assets" / "Terrain" / "mountainline"
OUT = mw.ROOT / "Assets" / "World" / "forest.bin"
KINDS = ["Lodgepole", "Ponderosa", "Spruce", "DouglasFir", "Aspen", "Birch", "RedOak", "WhiteOak", "SugarMaple",
         "RedMaple", "Cottonwood", "Juniper", "Serviceberry", "Boulder", "Log", "Stump", "Fern"]
# the order make_trees.py's KINDS has; the game's Forest.cpp has it too. The last three (GROUND) are the low growth and
# rocks of the open ground: placed by their own rules, and too small to have far stand-ins.
GROUND = ["Juniper", "Serviceberry", "Boulder", "Log", "Stump", "Fern"]
GROUND_SPACING = 7.0                         # grid for shrubs and boulders (each cell keeps one by its density)
VARIANTS = 3                                 # make_trees.py samples: <Kind>0..2
SPACING = 13.0                               # m between stems in full forest (about 60 trees a hectare; Dec 4, the owner: "remove all but a 1/4 of the trees", it was 6.5 m)
REACH = 1600.0                               # trees this far from the line
CELL = 64.0
FAR_OUT = mw.ROOT / "Assets" / "World" / "far_forest.bin"
FAR_SPACING = 40.0                           # far stand-ins: one for every ~9 real trees, over the whole map (20 m with all the trees)
FAR_CELL = 512.0                             # each far cell is one mesh in the game
TREE_LINE = (700.0, 820.0)


ROAD_CLEAR = None                            # 0 on the crossing roads, 1 clear of them (fields() sets it)


def smooth(t):
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3 - 2 * t)


def load_heights():
    from PIL import Image
    meta = json.load(open(TERRAIN / "terrain.json"))
    q = np.asarray(Image.open(TERRAIN / "height_gsi16.tif"), np.float64)[::-1]
    h = meta["height_min"] + q / 65535.0 * (meta["height_max"] - meta["height_min"])
    return h, np.array(meta["min"]), meta["cell"]


def fields(h, lo, cell, pts):
    """How thick the forest is (0..1) at each height-map cell, and each kind's share there: (density, weights[kind])."""
    from scipy.spatial import cKDTree
    ny, nx = h.shape
    xs = lo[0] + (np.arange(nx) + 0.5) * cell
    ys = lo[1] + (np.arange(ny) + 0.5) * cell
    X, Y = np.meshgrid(xs, ys)
    P = np.c_[X.ravel(), Y.ravel()]
    gy, gx = np.gradient(h, cell, cell)
    slope = np.hypot(gx, gy)
    dense = []
    for a, b in zip(pts, pts[1:]):
        for t in np.linspace(0, 1, 5, endpoint=False):
            dense.append(a + (b - a) * t)
    for sp in mw.spur_points():                                      # the engine terminal lead
        for a, b in zip(sp, sp[1:]):
            for t in np.linspace(0, 1, 4, endpoint=False):
                dense.append(a + (b - a) * t)
    dist = cKDTree(np.array(dense)[:, :2]).query(P)[0].reshape(h.shape)
    inside = mw.lake_shore(P).reshape(h.shape).astype(np.float32)
    clear = mw.value_noise(P[:, 0], P[:, 1], 91, 380).reshape(h.shape)
    grove = mw.value_noise(P[:, 0], P[:, 1], 92, 230).reshape(h.shape)
    edge = mw.value_noise(P[:, 0], P[:, 1], 93, 60).reshape(h.shape)
    del P, X, Y

    density = smooth((TREE_LINE[1] - h) / (TREE_LINE[1] - TREE_LINE[0]))
    density *= smooth((0.95 - slope) / 0.25)
    density *= smooth((dist - 20.0) / 15.0)
    global ROAD_CLEAR
    for px, py, pr, pz in mw.PADS:                                    # the engine terminal's level ground
        GXp, GYp = np.meshgrid(xs, ys)
        pad = smooth((np.hypot(GXp - px, GYp - py) - pr) / 20.0)
        density *= pad
        ROAD_CLEAR = pad.astype(np.float32) if ROAD_CLEAR is None else ROAD_CLEAR * pad
        del GXp, GYp
    # the towns' sites (Tools/make_town_sites.py, Dec 6): no forest on them (their lots are lawns, their streets paved)
    tf = mw.ROOT / "Assets" / "World" / "town_sites.json"
    if tf.exists():
        import math as _m
        xs_, ys_ = np.asarray(xs), np.asarray(ys)
        for t in json.load(open(tf)):
            # only the cells round each site (the whole map at once runs an 8 GB machine out of memory)
            R = _m.hypot(t["reach"][0], max(abs(t["v0"]), abs(t["v0"] + (t["nv"] - 1) * t["grid"]))) + 60.0
            i0, i1 = np.searchsorted(xs_, t["x"] - R), np.searchsorted(xs_, t["x"] + R)
            j0, j1 = np.searchsorted(ys_, t["y"] - R), np.searchsorted(ys_, t["y"] + R)
            if i1 <= i0 or j1 <= j0:
                continue
            GXt, GYt = np.meshgrid(xs_[i0:i1], ys_[j0:j1])
            c_, s_ = _m.cos(t["angle"]), _m.sin(t["angle"])
            dx, dy = GXt - t["x"], GYt - t["y"]
            u, v = dx * c_ + dy * s_, -dx * s_ + dy * c_
            vlo, vhi = t["v0"], t["v0"] + (t["nv"] - 1) * t["grid"]
            out = np.maximum(np.abs(u) - t["reach"][0], 0.0) + np.maximum(vlo - v, 0.0) + np.maximum(v - vhi, 0.0)
            town = smooth((out - 10.0) / 25.0).astype(np.float32)
            density[j0:j1, i0:i1] *= town
            if ROAD_CLEAR is None:
                ROAD_CLEAR = np.ones(density.shape, np.float32)
            ROAD_CLEAR[j0:j1, i0:i1] *= town
            del GXt, GYt, dx, dy, u, v, out, town
    import make_crossings as mc                                       # the crossing roads' own clearings
    rp, rh = mc.road_points()
    if len(rp):
        GX, GY = np.meshgrid(xs, ys)
        rd, ri = cKDTree(rp).query(np.c_[GX.ravel(), GY.ravel()], distance_upper_bound=200.0)
        ri = np.minimum(ri, len(rh) - 1)
        del GX, GY
        density *= smooth((rd.reshape(h.shape) - rh[ri].reshape(h.shape) - 6.0) / 10.0)
        roadclear = smooth((rd.reshape(h.shape) - rh[ri].reshape(h.shape) - 2.5) / 3.0).astype(np.float32)
        ROAD_CLEAR = roadclear if ROAD_CLEAR is None else ROAD_CLEAR * roadclear
    density *= smooth((-inside - 12.0) / 25.0) * (inside < 0)
    density *= smooth((clear + 0.36 + edge * 0.10) / 0.12)          # meadows and clearings (about one tenth), ragged edges
    density *= np.where(h < LOW_MEADOW, smooth((h - 1.0) / 6.0), 1.0)   # the wet valley floor stays open grass

    low = smooth((160.0 - h) / 110.0)
    high = smooth((h - 320.0) / 160.0)
    mid = np.clip(1.0 - low - high, 0, 1)
    dry = np.clip(gy / (slope + 1e-3), 0, 1) * smooth(slope / 0.3)   # ground rising northward faces the sun
    water = np.clip(1.0 + inside / 250.0, 0, 1) * (inside < 0)
    aspen = smooth((grove - 0.3) / 0.15)
    w = {
        "Cottonwood": water * low * 3.0,
        "Aspen": aspen * (low + mid) * 3.0 + 0.12 * mid,
        "Birch": low * 0.5 + water * 0.5,
        "RedOak": low * 0.45 * (1 - water),
        "WhiteOak": low * 0.35 * (1 - water) * (0.5 + dry),
        "SugarMaple": low * 0.6 * (1 - dry * 0.5),
        "RedMaple": low * 0.45 + water * 0.3,
        "Ponderosa": mid * (0.25 + 1.6 * dry),
        "Lodgepole": mid * 0.9 + high * 0.3,
        "DouglasFir": mid * (1.0 - dry * 0.5) + low * 0.25,
        "Spruce": high * 1.6 + mid * 0.2 * (1 - dry),
    }
    f32 = lambda a: np.asarray(a, np.float32)
    return f32(density), {k: f32(v) for k, v in w.items()}, f32(dist), f32(inside), f32(slope)


LOW_MEADOW = 4.0   # below this height the valley floor is wet meadow


def scatter(h, lo, cell, density, weights, dist, slope, spacing, reach, seed, kinds=None):
    """Stems on a jittered grid `spacing` apart, kept where the forest is that thick (and within `reach` of the line):
    rows of x, y, z (foot), kind, variant, yaw (0..15), size (0..15)."""
    rng = np.random.default_rng(seed)
    ny, nx = h.shape
    size = np.array([nx, ny]) * cell
    gx = np.arange(lo[0] + spacing / 2, lo[0] + size[0], spacing)
    gy = np.arange(lo[1] + spacing / 2, lo[1] + size[1], spacing)
    trees = []
    for y in gy:
        P = np.c_[gx + rng.uniform(-0.45, 0.45, len(gx)) * spacing, np.full(len(gx), y) + rng.uniform(-0.45, 0.45, len(gx)) * spacing]
        i = np.clip(((P[:, 1] - lo[1]) / cell).astype(int), 0, ny - 1)
        j = np.clip(((P[:, 0] - lo[0]) / cell).astype(int), 0, nx - 1)
        keep = (dist[i, j] < reach) & (rng.random(len(P)) < density[i, j])
        if not keep.any():
            continue
        P, i, j = P[keep], i[keep], j[keep]
        wk = weights[i, j] + 1e-6
        cum = np.cumsum(wk / wk.sum(1, keepdims=True), 1)
        kind = (rng.random(len(P))[:, None] > cum).sum(1).clip(0, weights.shape[-1] - 1)
        if kinds is not None:   # weights for just these kinds (their indices in KINDS)
            kind = np.asarray(kinds)[kind]
        f = (P - lo) / cell - 0.5
        f0 = np.floor(f).astype(int)
        t = f - f0
        a0, a1 = np.clip(f0[:, 1], 0, ny - 1), np.clip(f0[:, 1] + 1, 0, ny - 1)
        b0, b1 = np.clip(f0[:, 0], 0, nx - 1), np.clip(f0[:, 0] + 1, 0, nx - 1)
        z = (h[a0, b0] * (1 - t[:, 0]) + h[a0, b1] * t[:, 0]) * (1 - t[:, 1]) + \
            (h[a1, b0] * (1 - t[:, 0]) + h[a1, b1] * t[:, 0]) * t[:, 1] - 0.3 - slope[i, j] * 0.6
        trees.append(np.c_[P, z, kind, rng.integers(0, VARIANTS, len(P)), rng.integers(0, 16, len(P)),
                           np.clip(np.round(rng.beta(4, 1.6, len(P)) * 15), 0, 15)])   # mostly grown, some young
    return np.concatenate(trees)


def write_cells(path, magic, T, lo, size, cell_size, extra=b""):
    """Trees sorted into square cells: header, (cells + 1) uint32 offsets, then 8 bytes a tree."""
    ncx, ncy = int(np.ceil(size[0] / cell_size)), int(np.ceil(size[1] / cell_size))
    cx = ((T[:, 0] - lo[0]) // cell_size).astype(int)
    cy = ((T[:, 1] - lo[1]) // cell_size).astype(int)
    cid = cy * ncx + cx
    order = np.argsort(cid, kind="stable")
    T, cid, cx, cy = T[order], cid[order], cx[order], cy[order]
    offsets = np.searchsorted(cid, np.arange(ncx * ncy + 1)).astype(np.uint32)
    rec = np.zeros(len(T), dtype=[("x", "<u2"), ("y", "<u2"), ("z", "<u2"), ("kv", "u1"), ("ys", "u1")])
    rec["x"] = np.clip((T[:, 0] - lo[0] - cx * cell_size) / cell_size * 65535, 0, 65535)
    rec["y"] = np.clip((T[:, 1] - lo[1] - cy * cell_size) / cell_size * 65535, 0, 65535)
    rec["z"] = np.clip((T[:, 2] + 100) * 50, 0, 65535)
    rec["kv"] = T[:, 3].astype(int) * 4 + T[:, 4].astype(int)
    rec["ys"] = T[:, 5].astype(int) * 16 + T[:, 6].astype(int)
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as fh:
        fh.write(magic + struct.pack("<ifffii", 1, cell_size, lo[0], lo[1], ncx, ncy) + extra)
        fh.write(offsets.tobytes())
        fh.write(rec.tobytes())
    return len(T)


def main():
    h, lo, cell = load_heights()
    pts = mw.line_points()
    print("fields over", h.shape, "cells of %.2f m" % cell, flush=True)
    density, w, dist, inside, slope = fields(h, lo, cell, pts)
    ny, nx = h.shape
    size = np.array([nx, ny]) * cell
    trees = [k for k in KINDS if k not in GROUND]
    weights = np.stack([w[k] for k in trees], -1)
    del w
    T = scatter(h, lo, cell, density, weights, dist, slope, SPACING, REACH, 1869)
    # The open ground: junipers on dry and rocky slopes, serviceberry along the forest edges and in moist hollows,
    # boulders on steep and rocky ground and scattered everywhere; none on the track, the beach or in the lake.
    from scipy.ndimage import gaussian_filter
    gy, gx = np.gradient(h, cell, cell)
    dry = np.clip(gy / (slope + 1e-3), 0, 1) * smooth(slope / 0.3)
    near_trees = gaussian_filter(density, 6)                         # forest edges (~25 m)
    rocky = smooth((slope - 0.45) / 0.35)
    open_ = (1 - smooth(density / 0.5)) * smooth((dist - 9.0) / 4.0) * smooth((-inside - 8.0) / 6.0) * (inside < 0)
    gw = {"Juniper": (0.35 + dry) * (1 - rocky * 0.4) * smooth((h - 60.0) / 80.0),
          "Serviceberry": near_trees * 2.0 + 0.15,
          "Boulder": 0.25 + rocky * 2.5}
    if ROAD_CLEAR is not None:                                       # nothing growing on the crossing roads
        open_ = open_ * ROAD_CLEAR
    gdensity = open_ * np.clip(0.10 + 0.35 * rocky + 0.25 * near_trees + 0.10 * dry, 0, 0.6)
    gkinds = list(gw)
    gweights = np.stack([np.broadcast_to(gw[k], density.shape) for k in gkinds], -1).astype(np.float32)
    del gw
    G = scatter(h, lo, cell, gdensity.astype(np.float32), gweights, dist, slope, GROUND_SPACING, REACH, 1871,
                kinds=[KINDS.index(k) for k in gkinds])
    del gweights
    # The forest floor: fallen trunks and stumps where the forest is thick, bracken in its shade on the lower, moister
    # slopes, thickest in patches (bracken spreads by its roots)
    floor = smooth((density - 0.35) / 0.3) * smooth((dist - 8.0) / 4.0)
    if ROAD_CLEAR is not None:
        floor = floor * ROAD_CLEAR
    xs, ys = lo[0] + (np.arange(nx) + 0.5) * cell, lo[1] + (np.arange(ny) + 0.5) * cell
    patch = np.zeros_like(density)
    for j0 in range(0, ny, 256):   # a band of rows at a time (all at once runs out of memory)
        X, Y = np.meshgrid(xs, ys[j0:j0 + 256])
        patch[j0:j0 + 256] = mw.value_noise(X.ravel(), Y.ravel(), 95, 70).reshape(X.shape)
    moist = 1.0 - dry
    fw = {"Log": np.float32(0.22), "Stump": np.float32(0.16),
          "Fern": (1.4 * smooth((patch - 0.1) / 0.3) * moist * smooth((420.0 - h) / 200.0)).astype(np.float32)}
    fdensity = floor * np.clip(0.06 + 0.4 * fw["Fern"], 0, 0.6)
    fkinds = list(fw)
    fweights = np.stack([np.broadcast_to(fw[k], density.shape) for k in fkinds], -1).astype(np.float32)
    del fw
    F2 = scatter(h, lo, cell, fdensity.astype(np.float32), fweights, dist, slope, GROUND_SPACING, REACH, 1873,
                 kinds=[KINDS.index(k) for k in fkinds])
    del fweights
    T = np.concatenate([T, G, F2])
    write_cells(OUT, b"IHFR", T, lo, size, CELL)
    # far away: stand-ins over the whole map (every mountainside, not just near the line), sparser; each kind's
    # picture size (make_impostors.py) goes in the header so the stand-ins are the trees' real size
    far_sizes = json.load(open(mw.ROOT / "Assets" / "World" / "far_trees.json"))["sizes"]
    extra = b"".join(struct.pack("<ff", *((far_sizes[k]["width"], far_sizes[k]["height"]) if k in far_sizes else (0, 0)))
                     for k in KINDS)
    F = scatter(h, lo, cell, density, weights, dist, slope, FAR_SPACING, 1e9, 1870)
    nfar = write_cells(FAR_OUT, b"IHFF", F, lo, size, FAR_CELL, extra)
    counts = np.bincount(T[:, 3].astype(int), minlength=len(KINDS))
    print("trees:", len(T), dict(zip(KINDS, counts.tolist())), "file %.1f MB" % (OUT.stat().st_size / 1e6),
          "; far stand-ins:", nfar, "%.1f MB" % (FAR_OUT.stat().st_size / 1e6))


if __name__ == "__main__":
    main()
