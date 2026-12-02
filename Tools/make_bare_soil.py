"""The bare-soil decal: what dug, poured-over and worn ground looks like until the grass grows back (the living
ground, Sim/Cover.h; Game/Forest.cpp lays one decal per bare spot and fades it as the grass returns).

The photo-scanned forest soil (forest_ground_04, Poly Haven CC0), four tiles across the picture so it keeps its real
size (6.3 m across), with a soft, ragged round edge in the alpha so a spot reads as worn ground, not a stamp.
usage: python3 Tools/make_bare_soil.py   (writes Assets/Textures/bare_soil_decal.png, bare_soil_normal.png and
Assets/Materials/BareSoilDecal.material; "_decal" picks the engine's decal texture preset)"""
import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SCAN = ROOT / "Assets" / "Textures" / "Scanned" / "forest_ground_04"
N = 1024


def fbm(n, seed, octaves=5):
    rng = np.random.default_rng(seed)
    out = np.zeros((n, n), np.float32)
    amp, total = 1.0, 0.0
    for o in range(octaves):
        k = 4 * 2 ** o
        g = rng.random((k + 1, k + 1)).astype(np.float32)
        img = np.asarray(Image.fromarray(g).resize((n, n), Image.BICUBIC), np.float32)
        out += amp * img
        total += amp
        amp *= 0.5
    return out / total


def main():
    half = N // 2
    diff = Image.open(SCAN / "forest_ground_04_diff.png").convert("RGB").resize((half, half), Image.LANCZOS)
    nor = Image.open(SCAN / "forest_ground_04_nor.png").convert("RGB").resize((half, half), Image.LANCZOS)
    colour, normal = Image.new("RGB", (N, N)), Image.new("RGB", (N, N))
    for x in (0, half):
        for y in (0, half):
            colour.paste(diff, (x, y))
            normal.paste(nor, (x, y))
    y, x = np.mgrid[0:N, 0:N].astype(np.float32)
    d = np.hypot(x - N / 2 + 0.5, y - N / 2 + 0.5) / (N / 2)
    ragged = d + (fbm(N, 7) - 0.5) * 0.45
    alpha = np.clip((0.95 - ragged) / 0.35, 0, 1) ** 1.5
    rgba = np.dstack([np.asarray(colour), (alpha * 255).astype(np.uint8)])
    Image.fromarray(rgba.astype(np.uint8), "RGBA").save(ROOT / "Assets" / "Textures" / "bare_soil_decal.png")
    normal.save(ROOT / "Assets" / "Textures" / "bare_soil_normal.png")
    mat = {"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
           "materialTypeVersion": 5,
           "propertyValues": {"baseColor.textureMap": "../Textures/bare_soil_decal.png",
                              "normal.textureMap": "../Textures/bare_soil_normal.png",
                              "opacity.mode": "Blended", "opacity.alphaSource": "Packed"}}
    (ROOT / "Assets" / "Materials" / "BareSoilDecal.material").write_text(json.dumps(mat, indent=4) + "\n")
    print("bare soil decal written")


if __name__ == "__main__":
    main()
