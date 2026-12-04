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


# ---- GPU grass (Dec 3, the owner: grass like Trainz 22's TurfFX, far out in front of the train) ----
# Three flat tiles, 19.2 m square, one tuft in each square of `cell` metres (the vertex shader stands each tuft on
# the ground from Tools/make_grass_map.py's map and keeps or leaves it by how much grass grows there): near (1.2 m
# squares, full tufts), mid (2.4 m, wider tufts of fewer blades), far (4.8 m, a few wide blades). A tuft stays inside
# its own square (the shader finds its root from which square a vertex is in).
TILE = 19.2
TILE_LODS = {"Near": (1.2, 60, 4, 1.65), "Mid": (2.4, 40, 3, 3.3), "Far": (4.8, 26, 2, 6.6)}   # Dec 4: thicker (was 40/30/22, spread 1/2/3.6)   # cell, blades, segments, spread


def tuft(rng, cx, cy, blades, segs, spread, v, f, uv, nrm, cell):
    reach = min(0.35 * spread, 0.47 * cell)
    for _ in range(blades):
        r = math.sqrt(rng.random()) * reach
        a = rng.uniform(0, 2 * math.pi)
        base = np.array([cx + math.cos(a) * r, cy + math.sin(a) * r, -0.02])
        height = rng.uniform(0.24, 0.5)   # Dec 4, the owner: real-life size, a hair bigger for looks (cars come later)
        lean = rng.uniform(0, 2 * math.pi)
        bend = rng.uniform(0.1, 0.45)
        width = rng.uniform(0.008, 0.016) * (1.0 + 0.6 * (spread - 1.0))   # far blades wider: fewer cover as much
        side = np.array([-math.sin(lean), math.cos(lean), 0.0])
        out = np.array([math.cos(lean), math.sin(lean), 0.0])
        start = len(v)
        for s in range(segs + 1):
            t = s / segs
            p = base + np.array([0, 0, height * t]) + out * bend * height * t * t
            w = width * (1 - t * 0.9)
            normal = out * 0.3 + np.array([0, 0, 1.0])
            normal /= np.linalg.norm(normal)
            for k in (-1, 1):
                q = p + side * w * k
                # keep every vertex inside its square, so the shader finds the right root
                q[0] = min(max(q[0], cx - cell * 0.49), cx + cell * 0.49)
                q[1] = min(max(q[1], cy - cell * 0.49), cy + cell * 0.49)
                v.append(tuple(q))
                uv.append((0.5 + 0.5 * k, 1 - t))
                nrm.append(tuple(normal))
        for s in range(segs):
            a0 = start + s * 2
            f.append((a0, a0 + 1, a0 + 3, a0 + 2))


def tiles():
    for name, (cell, blades, segs, spread) in TILE_LODS.items():
        rng = np.random.default_rng(1234 + int(cell * 10))
        v, f, uv, nrm = [], [], [], []
        n = int(round(TILE / cell))
        for j in range(n):
            for i in range(n):
                cx, cy = (i + 0.5) * cell, (j + 0.5) * cell
                tuft(rng, cx, cy, blades, segs, spread, v, f, uv, nrm, cell)
        # a hair-thin sliver 40 m tall in the first square: makes the tile's bounds tall enough that the renderer
        # never culls a tile whose tufts the shader has stood on ground well above or below the tile's own height
        c0 = cell * 0.5
        s0 = len(v)
        v += [(c0, c0, -20.0), (c0 + 0.0005, c0, -20.0), (c0, c0, 20.0)]
        uv += [(0.5, 1.0)] * 3
        nrm += [(0.0, 0.0, 1.0)] * 3
        f.append((s0, s0 + 1, s0 + 2))
        mw.export("Grass", f"GrassTile{name}", v, f, uv, normals=nrm)


def gpu_materials():
    info = json.load(open(mw.ROOT / "Assets" / "World" / "grass_map.json"))
    # each detail level hands over to the next across a 15 m band, a tuft at a time (Forest::m_gpuNear/Mid/Far are the
    # band starts); the far ring fades out over its last 30 m. In oval metres (farther ahead).
    fades = {"Near": (0.0, 15.0, 60.0, 15.0), "Mid": (45.0, 15.0, 110.0, 15.0), "Far": (95.0, 15.0, 160.0, 30.0)}   # fade in start, length, fade out end, length
    for season, col in SEASON_COLOURS.items():
        for name, (cell, _, _, _) in TILE_LODS.items():
            fin, finlen, end, length = fades[name]
            mw.material(f"GrassGpu{season}{name}", "grass_blade.png", col, rough=0.9,
                        extra={"general.doubleSided": True, "specularF0.factor": 0.12, "wind.bend": 0.25, "wind.flutter": 0.015,
                               "wind.fadeEnd": end, "wind.fadeLength": length, "wind.grassCell": cell,
                               "wind.grassFadeIn": fin, "wind.grassFadeInLength": finlen,
                               "wind.grassMap": "../Textures/Grass/grass_map_lutrgba8.png",
                               "wind.grassMapMin": info["min"], "wind.grassMapSize": info["size"],
                               "wind.grassHeights": [info["height_min"], info["height_max"]]},
                        material_type="IHTypes/IHWind.materialtype", version=6)


# ---- snow (Dec 4, the owner: thick snow that builds up the longer it snows, on the track too) ----
# A flat 19.2 m tile of fine grid (40 cm) that the wind type's snow branch stands on the ground and lifts by the depth
# of snow lying (Forest sets it); the scanned snow texture, tiled in world-ish metres (the tile's own UVs).
def snow_tile():
    n = 48
    step = TILE / n
    v, f, uv, nrm = [], [], [], []
    for j in range(n + 1):
        for i in range(n + 1):
            v.append((i * step, j * step, 0.0))
            uv.append((i * step / 2.0, j * step / 2.0))   # the texture every 2 m
            nrm.append((0.0, 0.0, 1.0))
    for j in range(n):
        for i in range(n):
            a = j * (n + 1) + i
            f.append((a, a + 1, a + n + 2, a + n + 1))
    s0 = len(v)   # the bounds sliver, as on the grass tiles
    v += [(0.2, 0.2, -20.0), (0.2005, 0.2, -20.0), (0.2, 0.2, 60.0)]   # up to 60 m of snow stays in the bounds
    uv += [(0.0, 0.0)] * 3
    nrm += [(0.0, 0.0, 1.0)] * 3
    f.append((s0, s0 + 1, s0 + 2))
    mw.export("Grass", "SnowTile", v, f, uv, normals=nrm)


def snow_material():
    info = json.load(open(mw.ROOT / "Assets" / "World" / "grass_map.json"))
    g = "Scanned/snow_02/snow_02"
    # (Dec 4: plain snow white, ~85% like real fresh snow; the scanned colour map read grey beside the terrain's own snow)
    mw.material("SnowShell", None, (0.86, 0.88, 0.92), rough=0.75, normal=f"{g}_nor.png",
                extra={"roughness.textureMap": f"../Textures/{g}_rough.png",
                       "occlusion.diffuseTextureMap": f"../Textures/{g}_ao.png",
                       "wind.snowShell": 1.0, "wind.snowDepth": 0.0, "wind.snowTrack": 1.0,
                       "wind.fadeEnd": 130.0, "wind.fadeLength": 40.0,
                       "wind.grassMap": "../Textures/Grass/grass_map_lutrgba8.png",
                       "wind.grassMapMin": info["min"], "wind.grassMapSize": info["size"],
                       "wind.grassHeights": [info["height_min"], info["height_max"]]},
                material_type="IHTypes/IHWind.materialtype", version=6)


FLOOD_TILE = 76.8


def flood_tile():
    """The flood water's tile (Dec 4, the owner: rain builds into flooded rivers and low ground): a flat 76.8 m grid,
    a vertex every 0.6 m, that the wind type's flood branch raises to the water's level where the ground's lower."""
    n = 128
    step = FLOOD_TILE / n
    v, f, uv, nrm = [], [], [], []
    for j in range(n + 1):
        for i in range(n + 1):
            v.append((i * step, j * step, 0.0))
            uv.append((i * step / 4.8, j * step / 4.8))   # the ripples every 4.8 m (16 to a tile: no seams)
            nrm.append((0.0, 0.0, 1.0))
    for j in range(n):
        for i in range(n):
            a = j * (n + 1) + i
            f.append((a, a + 1, a + n + 2, a + n + 1))
    s0 = len(v)   # the bounds sliver: valleys under a hilltop tile's middle, and water standing up to 80 m
    v += [(0.3, 0.3, -90.0), (0.3005, 0.3, -90.0), (0.3, 0.3, 90.0)]
    uv += [(0.0, 0.0)] * 3
    nrm += [(0.0, 0.0, 1.0)] * 3
    f.append((s0, s0 + 1, s0 + 2))
    mw.export("Grass", "FloodTile", v, f, uv, normals=nrm)


def flood_material():
    """Flood water: brown with the soil it carries, glassy, with the lake's ripples."""
    info = json.load(open(mw.ROOT / "Assets" / "World" / "grass_map.json"))
    mw.material("FloodWater", None, (0.085, 0.068, 0.045), rough=0.06, normal="water_normal.png",
                extra={"opacity.mode": "Blended", "opacity.factor": 0.9, "opacity.alphaSource": "None",
                       "opacity.alphaAffectsSpecular": 1.0, "normal.factor": 0.35,
                       "detailLayerGroup.enableDetailLayer": True, "detailLayerGroup.enableNormals": True,
                       "detailLayerGroup.normalDetailMap": "../Textures/water_fine_normal.png",
                       "detailLayerGroup.normalDetailStrength": 0.6,
                       "detailUV.tileU": 4.0, "detailUV.tileV": 4.0, "detailUV.rotateDegrees": 37.0,
                       "wind.floodShell": 1.0, "wind.baseflow": 0.6, "wind.floodLevel": 0.0, "wind.floodRiver": 0.0, "wind.lakeRise": 0.0, "wind.pondsOn": 0.0,
                       "wind.pondMap": "../Textures/Grass/pond_map_lutrgba8.png",
                       "wind.fadeEnd": 350.0, "wind.fadeLength": 60.0,
                       "wind.floodMap": "../Textures/Grass/flood_map_lutrgba8.png",
                       "wind.grassMap": "../Textures/Grass/grass_map_lutrgba8.png",
                       "wind.grassMapMin": info["min"], "wind.grassMapSize": info["size"],
                       "wind.grassHeights": [info["height_min"], info["height_max"]]},
                material_type="IHTypes/IHWind.materialtype", version=6)


if __name__ == "__main__":
    if sys.argv[1:] == ["gpu"]:   # only the GPU grass tiles and their materials, and the snow
        tiles()
        gpu_materials()
        snow_tile()
        snow_material()
        flood_tile()
        flood_material()
    else:
        density_map()
        materials()
        clumps()
        tiles()
        gpu_materials()
        snow_tile()
        snow_material()
