"""The terrain's height where the engine draws it: bilinear between the height map's cell middles, read from
Assets/Terrain/mountainline (height_gsi16.tif and terrain.json, as Tools/make_heightmap.py wrote them)."""
import json
from pathlib import Path

import numpy as np
from PIL import Image

_DIR = Path(__file__).resolve().parents[1] / "Assets" / "Terrain" / "mountainline"
_H = None


def _load():
    global _H
    if _H is None:
        info = json.load(open(_DIR / "terrain.json"))
        q = np.array(Image.open(_DIR / "height_gsi16.tif"), dtype=np.float64)[::-1]   # rows from the south up
        z = info["height_min"] + q / 65535.0 * (info["height_max"] - info["height_min"])
        _H = (np.array(info["min"], float), float(info["cell"]), z)
    return _H


def height(P):
    """Heights (m) at points P (n x 2, world x east and y north)."""
    lo, cell, z = _load()
    P = np.atleast_2d(np.asarray(P, float))
    f = (P[:, :2] - lo) / cell - 0.5
    i = np.clip(np.floor(f).astype(int), 0, np.array(z.shape[::-1]) - 2)
    t = np.clip(f - i, 0.0, 1.0)
    ix, iy = i[:, 0], i[:, 1]
    a, b = z[iy, ix], z[iy, ix + 1]
    c, d = z[iy + 1, ix], z[iy + 1, ix + 1]
    return (a * (1 - t[:, 0]) + b * t[:, 0]) * (1 - t[:, 1]) + (c * (1 - t[:, 0]) + d * t[:, 0]) * t[:, 1]
