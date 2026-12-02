"""The bare-soil decal: what dug, poured-over and worn ground looks like until the grass grows back (the living
ground, Sim/Cover.h; Game/Forest.cpp lays one decal per bare spot and fades it as the grass returns).

The photo-scanned forest soil (forest_ground_04, Poly Haven CC0), four tiles across the picture so it keeps its real
size (6.3 m across), with a soft, ragged round edge in the alpha so a spot reads as worn ground, not a stamp.
One decal per soil (Tools/make_grass.py's soil map): topsoil (forest_ground_04), forest humus (leaves_forest_ground)
and gravel (gravel_stones), each tiled to its scan's real size.
usage: python3 Tools/make_bare_soil.py   (writes Assets/Textures/bare_<soil>_decal.png, bare_<soil>_normal.png and
Assets/Materials/Bare<Soil>Decal.material; "_decal" picks the engine's decal texture preset)"""
import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SCANS = ROOT / "Assets" / "Textures" / "Scanned"
SOILS = {"soil": "forest_ground_04", "humus": "leaves_forest_ground", "gravel": "gravel_stones"}   # names kept: "soil" is the original
ACROSS = 6.3   # metres the decal picture covers (Forest.cpp DecalHalf * 2)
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


def decal(soil, scan):
    size = float((SCANS / scan / "size.txt").read_text())
    tiles = max(1, round(ACROSS / size))
    tile = N // tiles
    diff = Image.open(SCANS / scan / f"{scan}_diff.png").convert("RGB").resize((tile, tile), Image.LANCZOS)
    nor = Image.open(SCANS / scan / f"{scan}_nor.png").convert("RGB").resize((tile, tile), Image.LANCZOS)
    colour, normal = Image.new("RGB", (N, N)), Image.new("RGB", (N, N))
    for x in range(0, N, tile):
        for y in range(0, N, tile):
            colour.paste(diff, (x, y))
            normal.paste(nor, (x, y))
    y, x = np.mgrid[0:N, 0:N].astype(np.float32)
    d = np.hypot(x - N / 2 + 0.5, y - N / 2 + 0.5) / (N / 2)
    ragged = d + (fbm(N, 7 if soil == "soil" else 7 + len(soil)) - 0.5) * 0.45
    alpha = np.clip((0.95 - ragged) / 0.35, 0, 1) ** 1.5
    rgba = np.dstack([np.asarray(colour), (alpha * 255).astype(np.uint8)])
    Image.fromarray(rgba.astype(np.uint8), "RGBA").save(ROOT / "Assets" / "Textures" / f"bare_{soil}_decal.png")
    normal.save(ROOT / "Assets" / "Textures" / f"bare_{soil}_normal.png")
    mat = {"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
           "materialTypeVersion": 5,
           "propertyValues": {"baseColor.textureMap": f"../Textures/bare_{soil}_decal.png",
                              "normal.textureMap": f"../Textures/bare_{soil}_normal.png",
                              "opacity.mode": "Blended", "opacity.alphaSource": "Packed"}}
    (ROOT / "Assets" / "Materials" / f"Bare{soil.capitalize()}Decal.material").write_text(json.dumps(mat, indent=4) + "\n")
    print("bare", soil, "decal written,", tiles, "tiles across")


def main():
    for soil, scan in SOILS.items():
        decal(soil, scan)


if __name__ == "__main__":
    main()
