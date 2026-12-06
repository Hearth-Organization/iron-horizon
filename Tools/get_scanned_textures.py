"""Photo-scanned ground and bark textures for the photoreal look: CC0 sets from Poly Haven (polyhaven.com, public
domain, no licence strings attached; credit given in Assets/Textures/Scanned/README.md anyway).

usage: python3 Tools/get_scanned_textures.py      (downloads what isn't there yet; 2k JPEGs)

Each set lands in Assets/Textures/Scanned/<name>/ as PNG (the engine can't read JPEGs): <name>_diff.png (colour), _nor.jpg (normal, OpenGL style),
_rough.jpg, _disp.jpg (height, for parallax and height-based blending), _ao.jpg, scaled down to
1024 px (colour, normal) and 512 px (the rest): ground a couple of metres across needs no more; size.txt says how many metres
across the texture is (Poly Haven's measured size), so materials tile it at real scale. Fetched as 2k JPEGs.
"""
import json
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Assets" / "Textures" / "Scanned"
SETS = {
    # ground
    "sparse_grass": "meadow, summer (green grass over soil)",
    "leafy_grass": "meadow, spring (fresh grass with last year's leaves)",
    "grass_ground": "meadow, autumn (dry grass)",
    "forest_leaves_04": "conifer forest floor (pine needles, twigs)",
    "leaves_forest_ground": "broadleaf forest floor in autumn (fallen leaves)",
    "forest_ground_04": "bare forest ground and paths (soil, small stones)",
    "river_small_rocks": "lake shore and stream beds",
    "mossy_rock": "granite with lichen and moss (cliffs and rock outcrops)",
    "rock_face_03": "weathered rock faces",
    "snow_02": "snow",
    "gravel_stones": "track ballast",
    # bark
    "pine_bark": "pine bark (lodgepole, ponderosa)",
    "jolcham_oak_bark_01": "oak bark",
    # stations (Dec 5, the owner: "Make the Stations look real")
    "large_red_bricks": "station walls (red brick)",
    "roof_slates_03": "station roofs (slate)",
    "brick_pavement_02": "town station platforms (brick pavers)",
    "concrete_tiles": "city platforms (concrete slabs)",
    "dashed_anti_skid_tiles": "platform edge warning strip",
    "box_profile_metal_sheet": "platform canopy roofs",
    "dark_wooden_planks": "station floors (wood)",
    "plaster_grey_04": "station inside walls and ceilings (plaster)",
    "marble_tiles": "union station hall floor",
    "castle_wall_slates": "station base course (stone)",
    "brown_planks_05": "station doors, counters, benches (wood)",
    # towns (Dec 6): clapboard, shingles, streets and sidewalks, works and offices
    "distressed_painted_planks": "painted clapboard siding on houses and stores (tinted per house)",
    "grey_roof_01": "asphalt shingle roofs",
    "asphalt_02": "town streets",
    "concrete_pavement": "sidewalks",
    "corrugated_iron_02": "workshops and warehouses",
    "concrete_wall_004": "offices and factories",
    "brick_wall_02": "a second brick for main-street blocks and apartments",
}
MAPS = {"Diffuse": "diff", "nor_gl": "nor", "Rough": "rough", "Displacement": "disp", "AO": "ao"}


def get(url, path):
    req = urllib.request.Request(url, headers={"User-Agent": "iron-horizon-texture-fetch"})
    path.write_bytes(urllib.request.urlopen(req, timeout=120).read())


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    assets = json.loads(urllib.request.urlopen(urllib.request.Request(
        "https://api.polyhaven.com/assets?t=textures", headers={"User-Agent": "iron-horizon-texture-fetch"}), timeout=60).read())
    credits = []
    for name, use in SETS.items():
        folder = OUT / name
        folder.mkdir(exist_ok=True)
        files = json.loads(urllib.request.urlopen(urllib.request.Request(
            f"https://api.polyhaven.com/files/{name}", headers={"User-Agent": "iron-horizon-texture-fetch"}), timeout=60).read())
        for key, short in MAPS.items():
            target = folder / f"{name}_{short}.png"
            if target.exists() or key not in files:
                continue
            # fetched as JPEG, kept as PNG: the engine's image builder can't read JPEGs (Dec 2026)
            get(files[key]["2k"]["jpg"]["url"], target)
            from PIL import Image
            im = Image.open(target)
            px = 1024 if short in ("diff", "nor") else 512
            grey = short in ("rough", "disp", "ao")
            im.convert("L" if grey else "RGB").resize((px, px), Image.LANCZOS).save(target, format="PNG", optimize=True)
        metres = max(assets[name].get("dimensions", [2000, 2000])) / 1000.0
        (folder / "size.txt").write_text(f"{metres:.2f}\n")
        authors = ", ".join(assets[name].get("authors", {}))
        credits.append(f"- `{name}`: {use}. {metres:.1f} m across. By {authors}, Poly Haven, CC0.")
        print(name, "ok", metres, "m")
    (OUT / "README.md").write_text(
        "# Scanned textures\n\nPhoto-scanned PBR sets from Poly Haven (https://polyhaven.com), CC0 (public domain). "
        "Fetched by Tools/get_scanned_textures.py.\n\n" + "\n".join(credits) + "\n")


if __name__ == "__main__":
    main()
