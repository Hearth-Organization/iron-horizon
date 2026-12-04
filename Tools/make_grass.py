"""Where grass grows, for the real grass blades the game draws round the camera (Gem/Source/Game/Grass.cpp), and the
grass clump models themselves.

usage: python3 Tools/make_grass.py      (after Tools/make_heightmap.py; bpy, numpy, Pillow)

Writes Assets/World/grass.bin: "IHGR", version 2, cells across (int32), origin x y and cell size (float32), then a
byte a cell, south row first: how thick the grass is (0..255): full on meadows, thin under the trees, none on rock,
snow, the shore or in the lake; then a second byte a cell, the soil under it (what bare ground there looks like):
0 topsoil (meadows), 1 forest humus (leaf litter), 2 gravel (the track's shelf, the shore, broken rock and scree). And Assets/Models/Grass/GrassClump<n>: a clump of blades (real geometry, each blade
bending over a little), with Assets/Materials/Grass<Season>.material.
"""
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import make_world as mw  # noqa: E402

TERRAIN = mw.ROOT / "Assets" / "Terrain" / "mountainline"
N = 4096
SEASON_COLOURS = {"Spring": (0.16, 0.38, 0.06), "Summer": (0.14, 0.30, 0.05), "Autumn": (0.42, 0.36, 0.15),
                  "Winter": (0.40, 0.35, 0.24)}


def density_map():
    from PIL import Image
    meta = json.load(open(TERRAIN / "terrain.json"))
    load = lambda n: np.asarray(Image.open(TERRAIN / f"{n}_gsi.png").resize((N, N), Image.BILINEAR), np.float32)[::-1] / 255
    grass = np.clip(load("meadow") + load("forest") * 0.35, 0, 1)
    cell = meta["size"][0] / N
    # none on the railway's ballast and shelf: clear the cells within about 7 m of the track
    pts = mw.line_points()
    dense = np.concatenate([np.linspace(a, b, 8, endpoint=False) for a, b in zip(pts, pts[1:])])
    from scipy.spatial import cKDTree
    xs = meta["min"][0] + (np.arange(N) + 0.5) * cell
    ys = meta["min"][1] + (np.arange(N) + 0.5) * cell
    near = np.zeros((N, N), bool)
    j0 = ((dense[:, 0] - meta["min"][0]) / cell).astype(int)
    i0 = ((dense[:, 1] - meta["min"][1]) / cell).astype(int)
    for di in range(-2, 3):
        for dj in range(-2, 3):
            i, j = np.clip(i0 + di, 0, N - 1), np.clip(j0 + dj, 0, N - 1)
            close = np.hypot(xs[j] - dense[:, 0], ys[i] - dense[:, 1]) < 4.5 + cell * 0.5   # the ballast and its shoulder
            near[i[close], j[close]] = True
    grass[near] = 0
    # the soil: gravel where it's rock, shore or the railway's shelf, humus under the trees, topsoil elsewhere
    forest, rock, shore = load("forest"), load("rock"), load("shore")
    soil = np.where(forest > 0.5, 1, 0).astype(np.uint8)
    soil[(rock > 0.4) | (shore > 0.4) | near] = 2
    out = mw.ROOT / "Assets" / "World" / "grass.bin"
    with open(out, "wb") as fh:
        fh.write(b"IHGR" + struct.pack("<iifff", 2, N, meta["min"][0], meta["min"][1], cell))
        fh.write(np.round(grass * 255).astype(np.uint8).tobytes())
        fh.write(soil.tobytes())
    print("grass map", N, "x", N, "cells of %.1f m" % cell)


def clumps(count=3):
    rng = np.random.default_rng(77)
    for n in range(count):
        v, f, uv, nrm = [], [], [], []
        for _ in range(70):
            r = math.sqrt(rng.random()) * 0.35
            a = rng.uniform(0, 2 * math.pi)
            base = np.array([math.cos(a) * r, math.sin(a) * r, -0.02])
            height = rng.uniform(0.25, 0.6)
            lean = rng.uniform(0, 2 * math.pi)
            bend = rng.uniform(0.1, 0.45)
            width = rng.uniform(0.008, 0.016)
            side = np.array([-math.sin(lean), math.cos(lean), 0.0])
            out = np.array([math.cos(lean), math.sin(lean), 0.0])
            segs = 4
            start = len(v)
            for s in range(segs + 1):
                t = s / segs
                p = base + np.array([0, 0, height * t]) + out * bend * height * t * t
                w = width * (1 - t * 0.9)
                normal = (out * 0.3 + np.array([0, 0, 1.0]))
                normal /= np.linalg.norm(normal)
                for k in (-1, 1):
                    v.append(tuple(p + side * w * k))
                    uv.append((0.5 + 0.5 * k, 1 - t))
                    nrm.append(tuple(normal))
            for s in range(segs):
                a0 = start + s * 2
                f.append((a0, a0 + 1, a0 + 3, a0 + 2))
        mw.export("Grass", f"GrassClump{n}", v, f, uv, normals=nrm)


def materials():
    from PIL import Image
    tex = mw.ROOT / "Assets" / "Textures" / "grass_blade.png"
    h = 256
    t = np.linspace(1, 0, h)[:, None] * np.ones((1, 16))   # top of the blade at the top of the picture
    shade = 0.45 + 0.55 * t                                 # darker at the root
    tip = np.clip((t - 0.85) / 0.15, 0, 1)                  # tips a little dry
    rgb = np.stack([shade + tip * 0.12, shade + tip * 0.08, shade * 0.85], -1)
    Image.fromarray(np.clip(rgb * 255, 0, 255).astype(np.uint8)).save(tex)
    for season, col in SEASON_COLOURS.items():
        # our wind type (Tools/make_wind_type.py): a 0.6 m blade's tip leans ~9 cm in a full gust, and flutters
        mw.material(f"Grass{season}", "grass_blade.png", col, rough=0.9,
                    extra={"general.doubleSided": True, "specularF0.factor": 0.12, "wind.bend": 0.25, "wind.flutter": 0.015,
                           # shrinks into the ground from 40 to 58 m: no edge where the grass stops (Forest::GrassFull 60 m)
                           "wind.fadeEnd": 48.0, "wind.fadeLength": 14.0},
                    material_type="IHTypes/IHWind.materialtype", version=6)


if __name__ == "__main__":
    density_map()
    materials()
    clumps()
