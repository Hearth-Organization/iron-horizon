"""Terrain and bark materials from the photo-scanned sets (Tools/get_scanned_textures.py), tiled at their real
measured size, with height maps for parallax and the terrain's height-based blending (as Trainz's PBR ground textures
and Frostbite's terrain do).

usage: python3 Tools/make_scanned_materials.py

Writes Assets/Materials/: TerrainMeadow<Season> (spring, summer, autumn), TerrainForest<Season>, TerrainShore,
TerrainRock, TerrainSnow (the terrain's surfaces; Tools/make_terrain_level.py maps them), and Trees/BarkScanned<Kind>
for pine and oak. Also Assets/World/scanned_colours.json: each set's average colour (linear), which
Tools/make_heightmap.py uses for the colour map seen from afar, so near and far match.
"""
import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SCAN = ROOT / "Assets" / "Textures" / "Scanned"
MAT = ROOT / "Assets" / "Materials"
SURFACES = {
    "TerrainMeadowSpring": ("leafy_grass", 0.02),
    "TerrainMeadowSummer": ("sparse_grass", 0.02),
    "TerrainMeadowAutumn": ("grass_ground", 0.02),
    "TerrainForestSpring": ("forest_leaves_04", 0.03),
    "TerrainForestSummer": ("forest_leaves_04", 0.03),
    "TerrainForestAutumn": ("leaves_forest_ground", 0.03),
    "TerrainShore": ("river_small_rocks", 0.04),
    "TerrainRock": ("mossy_rock", 0.05),
    "TerrainSnow": ("snow_02", 0.015),
}


def size_of(name):
    return float((SCAN / name / "size.txt").read_text())


def material(path, name, depth, extra=None):
    tile = round(1.0 / size_of(name), 4)          # one texture across its real width in metres
    rel = "../" * (len(path.relative_to(MAT).parts) - 1) + "../Textures/Scanned"
    values = {
        # Mixed a little toward the terrain's colour map (Frostbite's colormap over tiled detail): the scan gives the close-up
        # structure, the map the place-to-place colour, so no two patches of ground repeat. On meshes using these
        # materials (the tunnel mouths) the base colour is mid grey, which only greys the scan a little.
        "baseColor.color": [0.5, 0.5, 0.5, 1.0],   # meshes: mid grey
        "baseColor.textureBlendMode": "Lerp",
        "baseColor.factor": 0.3,
        "baseColor.textureMap": f"{rel}/{name}/{name}_diff.png",
        "normal.textureMap": f"{rel}/{name}/{name}_nor.png",
        "roughness.textureMap": f"{rel}/{name}/{name}_rough.png",
        "occlusion.diffuseTextureMap": f"{rel}/{name}/{name}_ao.png",
        "parallax.textureMap": f"{rel}/{name}/{name}_disp.png",
        "parallax.factor": depth,
        "metallic.factor": 0.0,
        "uv.tileU": tile, "uv.tileV": tile,
    }
    values.update(extra or {})
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps({"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
                                "materialTypeVersion": 5, "propertyValues": values}, indent=4) + "\n")


def main():
    for mat, (name, depth) in SURFACES.items():
        material(MAT / f"{mat}.material", name, depth)
    colours = {}
    for folder in sorted(p for p in SCAN.iterdir() if p.is_dir()):
        a = np.asarray(Image.open(folder / f"{folder.name}_diff.png").convert("RGB").resize((64, 64)), np.float32) / 255
        colours[folder.name] = [round(float(c), 4) for c in (a ** 2.2).reshape(-1, 3).mean(0)]
    out = ROOT / "Assets" / "World" / "scanned_colours.json"
    out.write_text(json.dumps(colours, indent=1) + "\n")
    print("scanned terrain materials:", len(SURFACES), "; average colours:", len(colours))


if __name__ == "__main__":
    main()
