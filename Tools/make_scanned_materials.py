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
    "TerrainRock": ("mossy_rock", 0.015),
    "TerrainSnow": ("snow_02", 0.015),
}


def size_of(name):
    return float((SCAN / name / "size.txt").read_text())


def detail_map(name):
    """The scan divided by its own blurred self (Frostbite's detail over a colour map): mid grey on average, only the
    close-up light and dark of the stones, blades and leaves left. Laid over the terrain's colour map (Overlay, which
    multiplies dark ground by twice this), the map decides the colour and the scan adds full-strength structure, and
    the big blotches that showed the tiling are gone."""
    from scipy.ndimage import gaussian_filter
    out = SCAN / name / f"{name}_fine_diff.png"
    # the engine blends in display (sRGB) values, so mid grey is sRGB 128 and the ratio is taken in those values too
    a = np.asarray(Image.open(SCAN / name / f"{name}_diff.png").convert("RGB"), np.float32) / 255
    blur = np.stack([gaussian_filter(a[..., c], a.shape[0] / 6, mode="wrap") for c in range(3)], -1)
    # mostly the light and dark (one ratio for all three colours), with only a little of the scan's own colour on top:
    # a ratio per colour blew up where the blurred colour had little of it (blue, over grass) and painted pale blades
    # lilac-blue (Dec 2)
    lum = np.array([0.2126, 0.7152, 0.0722], np.float32)
    ratio_l = (a @ lum) / np.maximum(blur @ lum, 1e-3)
    ratio_c = a / np.maximum(blur, 1e-3)
    ratio = ratio_l[..., None] * np.clip(ratio_c / np.maximum(ratio_l[..., None], 1e-3), 0.85, 1.15)
    b = np.clip(0.5 * ratio, 0, 1)
    Image.fromarray((b * 255 + 0.5).astype(np.uint8)).save(out)
    return out


def material(path, name, depth, extra=None):
    tile = round(1.0 / size_of(name), 4)          # one texture across its real width in metres
    rel = "../" * (len(path.relative_to(MAT).parts) - 1) + "../Textures/Scanned"
    values = {
        # Frostbite's colour map over tiled detail: the terrain's colour map gives the place-to-place colour, the scan's
        # detail map (detail_map) the close-up structure at full strength, so no two patches of ground repeat. On
        # meshes using these materials (the tunnel mouths) the base colour is the scan's average, giving the scan back.
        "baseColor.color": average(name) + [1.0],   # meshes: the scan's own average colour
        "baseColor.textureBlendMode": "Overlay",
        "baseColor.factor": 1.0,
        "baseColor.textureMap": f"{rel}/{name}/{name}_fine_diff.png",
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


def average(name):
    a = (np.asarray(Image.open(SCAN / name / f"{name}_diff.png").convert("RGB").resize((64, 64)), np.float32) / 255) ** 2.2
    return [round(float(c), 4) for c in a.reshape(-1, 3).mean(0)]


def main():
    for mat, (name, depth) in SURFACES.items():
        detail_map(name)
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
