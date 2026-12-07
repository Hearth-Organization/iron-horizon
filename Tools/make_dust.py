#!/usr/bin/env python3
"""The dust's puff pictures and materials (Dec 7; Gem/Source/Game/Dust.h; research: hearth-workspace
iron-horizon/research/2026-12-07-bulk-loading-and-dust).

dust_puffs.png: a 4 x 4 set of soft, billowy puffs, faint (top left) to thick (bottom right), each its own shape: the
game picks the one matching how much light a puff's dust stops (1 - exp(-sigma m / pi r^2)). White in the picture; each
kind's material gives its colour: coal dust near black with a brown cast, granite dust pale grey, ore dust rust.
Lit by the sun like anything else, so a puff's sunny side is brighter and its far side in its own shade.

Run: python3 Tools/make_dust.py
"""
from pathlib import Path
import json
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
CELL, GRID = 128, 4


def value_noise(size, scale, rng):
    """smooth noise: a coarse random grid blown up with smooth steps"""
    n = int(np.ceil(size / scale)) + 2
    g = rng.random((n, n))
    y, x = np.mgrid[0:size, 0:size] / scale
    x0, y0 = x.astype(int), y.astype(int)
    fx, fy = x - x0, y - y0
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a, b = g[y0, x0], g[y0, x0 + 1]
    c, d = g[y0 + 1, x0], g[y0 + 1, x0 + 1]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def puff(rng, thickness):
    """one puff: wispy and ragged, not a ball. Its edge wanders in and out (the radius bent by coarse noise), its body is
    billows of several sizes with thin gaps, densest a little off its middle, as eddies tear dust apart"""
    size = CELL
    y, x = (np.mgrid[0:size, 0:size] - (size - 1) / 2) / (size / 2)
    r = np.sqrt(x * x + y * y)
    reach = 0.45 + 0.55 * value_noise(size, size / 2.5, rng)          # how far the edge comes out, all the way round
    billow = sum(value_noise(size, size / f, rng) * w for f, w in ((4, 0.45), (8, 0.3), (16, 0.17), (32, 0.08)))
    billow = (billow - billow.min()) / (billow.max() - billow.min())
    edge = np.clip(1.0 - r / reach, 0, 1) ** 1.2
    body = np.clip(edge * (billow ** 1.6) * 1.9 - 0.05, 0, 1)
    body = body / max(body.max(), 1e-6)
    return np.clip(1.0 - np.exp(-body * thickness), 0, 1)


def main():
    rng = np.random.default_rng(7)
    sheet = np.zeros((CELL * GRID, CELL * GRID, 4), np.float32)
    for k in range(GRID * GRID):
        # the frame's thickness: the game's alpha a picks frame int(16 a); the frame's middle stops about that much light
        a = (k + 0.5) / 16.0
        alpha = puff(rng, -np.log(max(1e-3, 1.0 - a)) * 1.6)
        alpha *= a / max(alpha.max(), 1e-6)
        row, col = divmod(k, GRID)
        tile = sheet[row * CELL:(row + 1) * CELL, col * CELL:(col + 1) * CELL]
        tile[..., 0:3] = 1.0
        tile[..., 3] = alpha
    out = ROOT / "Assets" / "Textures" / "dust_puffs.png"
    Image.fromarray((sheet * 255 + 0.5).astype(np.uint8), "RGBA").save(out)
    print("wrote", out.relative_to(ROOT))
    # the materials: lit, rough, no shine; blended by the picture's alpha
    kinds = {"DustCoal": (0.055, 0.050, 0.046), "DustStone": (0.60, 0.58, 0.54), "DustOre": (0.36, 0.17, 0.09)}
    for name, colour in kinds.items():
        material = {
            "materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
            "materialTypeVersion": 5,
            "propertyValues": {
                "baseColor.color": [*colour, 1.0],
                "baseColor.textureMap": "../Textures/dust_puffs.png",
                "roughness.factor": 1.0,
                "metallic.factor": 0.0,
                "specularF0.factor": 0.1,
                "opacity.mode": "Blended",
                "opacity.alphaSource": "Packed",
                "opacity.factor": 1.0,
                "opacity.alphaAffectsSpecular": 1.0,
                "general.doubleSided": True,
            },
        }
        path = ROOT / "Assets" / "Materials" / f"{name}.material"
        path.write_text(json.dumps(material, indent=4) + "\n")
        print("wrote", path.relative_to(ROOT))


if __name__ == "__main__":
    main()
