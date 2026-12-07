#!/usr/bin/env python3
"""The dust's puff pictures and materials (Dec 7; Gem/Source/Game/Dust.h; research: hearth-workspace
iron-horizon/research/2026-12-07-bulk-loading-and-dust).

dust_coal.png, dust_stone.png, dust_ore.png: a 4 x 4 set of wispy puffs, faint (top left) to thick (bottom right), each its own shape, frame k
blocking on average MEANS[k] of the light over its square (0.4% to 36%, evenly spaced on a log scale): the game picks
the frame matching the light the puff's dust stops over the square it's drawn on. White in the picture; each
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
    """one puff: wispy and ragged, not a ball. The dust in front of each point falls off smoothly from a middle that
    wanders (its reach bent by coarse noise, so the outline comes and goes), torn by billows of several sizes; how
    much light it stops follows the dust (Beer-Lambert), so even a thick puff thins softly at its edge"""
    size = CELL
    y, x = (np.mgrid[0:size, 0:size] - (size - 1) / 2) / (size / 2)
    r = np.sqrt(x * x + y * y)
    reach = 0.38 + 0.32 * value_noise(size, size / 2.5, rng)
    billow = sum(value_noise(size, size / f, rng) * w for f, w in ((4, 0.45), (8, 0.3), (16, 0.17), (32, 0.08)))
    billow = (billow - billow.min()) / (billow.max() - billow.min())
    dust = np.exp(-(r / reach) ** 2) * (0.25 + billow ** 1.5) * (r < 0.98)
    dust *= np.clip((0.98 - r) / 0.15, 0, 1)          # nothing at the square's edge
    return 1.0 - np.exp(-dust * thickness)


def main():
    rng = np.random.default_rng(7)
    sheet = np.zeros((CELL * GRID, CELL * GRID, 4), np.float32)
    # Frame k blocks, on average over its whole square, MEANS[k] of the light (from a whisper to as thick as a puff
    # gets): the game works out how much light a puff's dust stops over its square (its mass times sigma over the
    # square's area, Beer-Lambert) and picks the frame with that average, so the dust drawn is the dust there
    means = [0.004 * (0.36 / 0.004) ** (k / 15.0) for k in range(GRID * GRID)]
    for k in range(GRID * GRID):
        shape = puff(rng, 3.0)
        # each pixel stops light as the dust in front of it does (Beer-Lambert, so a thick middle softens off to its
        # edge rather than cutting off); the dust scaled till the square's average is this frame's
        shape = -np.log(np.clip(1.0 - shape, 1e-4, 1.0))       # back from the shape's light-stopping to its dust
        lo, hi = 0.0, 50.0
        for _ in range(40):
            mid = (lo + hi) / 2
            if (1.0 - np.exp(-shape * mid)).mean() < means[k]: lo = mid
            else: hi = mid
        alpha = 1.0 - np.exp(-shape * lo)
        row, col = divmod(k, GRID)
        tile = sheet[row * CELL:(row + 1) * CELL, col * CELL:(col + 1) * CELL]
        tile[..., 0:3] = 1.0
        tile[..., 3] = alpha
    print("frame means:", ", ".join(f"{m:.4f}f" for m in means))
    # each kind's colour in its own picture (a tint on the material didn't take: the dust drew tan whatever it was)
    # (and a steam engine's exhaust: its condensed steam, white as a cloud, and its soot, near black)
    kinds = {"Coal": (0.055, 0.050, 0.046), "Stone": (0.60, 0.58, 0.54), "Ore": (0.36, 0.17, 0.09),
             "Steam": (0.86, 0.87, 0.89), "Smoke": (0.035, 0.033, 0.032)}
    for name, colour in kinds.items():
        picture = sheet.copy()
        # sRGB in the file (the colours above are linear)
        picture[..., 0:3] = np.array([c ** (1 / 2.2) for c in colour], np.float32)
        prefix = "exhaust" if name in ("Steam", "Smoke") else "dust"
        out = ROOT / "Assets" / "Textures" / f"{prefix}_{name.lower()}.png"
        Image.fromarray((picture * 255 + 0.5).astype(np.uint8), "RGBA").save(out)
        print("wrote", out.relative_to(ROOT))
        material = {
            "materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
            "materialTypeVersion": 5,
            "propertyValues": {
                "baseColor.color": [1.0, 1.0, 1.0, 1.0],
                "baseColor.textureMap": f"../Textures/{prefix}_{name.lower()}.png",
                "roughness.factor": 1.0,
                "metallic.factor": 0.0,
                "specularF0.factor": 0.0,
                "opacity.mode": "Blended",
                "opacity.alphaSource": "Packed",
                "opacity.factor": 1.0,
                "opacity.alphaAffectsSpecular": 1.0,
                "general.doubleSided": True,
            },
        }
        path = ROOT / "Assets" / "Materials" / f"{prefix.capitalize()}{name}.material"
        path.write_text(json.dumps(material, indent=4) + "\n")
        print("wrote", path.relative_to(ROOT))


if __name__ == "__main__":
    main()
