"""Puts Hearth Engine's terrain (the Terrain gem) into the Mountain Line level, from what Tools/make_heightmap.py wrote:
the ground's heights, where it's snow and where bare rock, its colour from afar, and a hole at each tunnel mouth.

usage: python3 Tools/make_terrain_level.py

Adds to Levels/MountainLine/MountainLine.prefab (running it again replaces what it added before, nothing else):
  the level: Terrain World (heights -50..1200 m, sampled every 2 m) and Terrain World Renderer
  "Terrain": the whole area as a box, a layer spawner, the height gradient, snow and rock surfaces with their
             materials (Assets/Materials/TerrainSnow, TerrainRock), the colour map
  "Terrain Height", "Terrain Snow", "Terrain Rock": image gradients over the Terrain's box
  "Terrain Hole N": a higher-priority spawner with no ground, which leaves a gap for each tunnel mouth
Asset references carry the id the Asset Processor gives the file (a name UUID of its project path, lower case).
"""
import copy
import hashlib
import json
import random
import uuid
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LEVEL = ROOT / "Levels" / "MountainLine" / "MountainLine.prefab"
TERRAIN = ROOT / "Assets" / "Terrain" / "mountainline"
MARK = "Terrain"                       # the entities this tool owns are named "Terrain" or "Terrain ..."
FIRST_ID = 7300000000000


def source_uuid(project_path):
    h = bytearray(hashlib.sha1(project_path.lower().encode()).digest()[:16])
    h[6] = (h[6] & 0x0F) | 0x50
    h[8] = (h[8] & 0x3F) | 0x80
    return "{%s}" % str(uuid.UUID(bytes=bytes(h))).upper()


def image(path):
    return {"assetId": {"guid": source_uuid(path), "subId": 1000}, "assetHint": path.lower() + ".streamingimage"}


def material(path):
    return {"assetId": {"guid": source_uuid(path)}, "assetHint": path.lower().replace(".material", ".azmaterial")}


def tag(name):
    return {"SurfaceTagCrc": zlib.crc32(name.lower().encode())}


def main():
    doc = json.loads(LEVEL.read_text())
    meta = json.loads((TERRAIN / "terrain.json").read_text())
    rng = random.Random(4014)
    level_id = doc["ContainerEntity"]["Id"]

    # forget what an earlier run added
    doc["Entities"] = {k: e for k, e in doc["Entities"].items()
                       if not (e["Name"] == MARK or e["Name"].startswith(MARK + " "))}
    level_comps = doc["ContainerEntity"]["Components"]
    for key in [k for k, c in level_comps.items() if c["$type"] in ("EditorTerrainWorldComponent", "EditorTerrainWorldRendererComponent")]:
        del level_comps[key]

    # the editor's own bookkeeping components, as every entity in the level has them
    template = next(e for e in doc["Entities"].values() if e["Name"] == "Global Sky")
    keep = {"EditorInspectorComponent", "EditorOnlyEntityComponent", "EditorPendingCompositionComponent", "EditorEntitySortComponent",
            "EditorDisabledCompositionComponent", "EditorEntityIconComponent", "EditorLockComponent", "EditorVisibilityComponent"}
    base = {k: c for k, c in template["Components"].items() if c["$type"] in keep}
    transform_type = "{27F1E1A1-8D9D-4C3B-BD3A-AFB9762449C0} TransformComponent"
    next_id = [FIRST_ID]

    def new_id():
        next_id[0] += 1
        return "Entity_[%d]" % next_id[0]

    def component(ctype, **fields):
        c = {"$type": ctype, "Id": rng.getrandbits(63)}
        c.update(fields)
        return c

    def entity(eid, name, parent, translate, comps):
        e = {"Id": eid, "Name": name, "Components": {}}
        for k, c in base.items():
            c = copy.deepcopy(c)
            c["Id"] = rng.getrandbits(63)
            if c["$type"] == "EditorEntitySortComponent":
                c.pop("Child Entity Order", None)
            e["Components"]["Component_[%d]" % c["Id"]] = c
        t = component(transform_type, **{"Parent Entity": parent, "Transform Data": {"Translate": [round(v, 3) for v in translate]}})
        e["Components"]["Component_[%d]" % t["Id"]] = t
        for c in comps:
            e["Components"]["Component_[%d]" % c["Id"]] = c
        doc["Entities"][eid] = e
        return e

    x0, y0 = meta["min"]
    sx, sy = meta["size"]
    z0, z1 = meta["height_min"], meta["height_max"]
    centre = [x0 + sx / 2, y0 + sy / 2, (z0 + z1) / 2]
    bounds = [sx, sy, z1 - z0]
    folder = "Assets/Terrain/mountainline/"

    terrain_id, height_id = new_id(), new_id()
    surfaces = {"snow": "TerrainSnow", "rock": "TerrainRock", "meadow": "TerrainMeadowSummer",
                "forest": "TerrainForestSummer", "shore": "TerrainShore"}
    ids = {name: new_id() for name in surfaces}
    mats = {name: material(f"Assets/Materials/{m}.material") for name, m in surfaces.items()}

    def gradient(eid, name, picture, sampling):
        entity(eid, name, terrain_id, [0, 0, 0], [
            component("EditorImageGradientComponent", Previewer={"BoundsEntity": ""},
                      Configuration={"StreamingImageAsset": image(folder + picture), "SamplingType": sampling}),
            component("EditorGradientTransformComponent", Configuration={"ShapeReference": "", "Bounds": bounds, "Translate": centre}),
            component("EditorReferenceShapeComponent", Configuration={"ShapeEntityId": terrain_id}),
        ])

    entity(terrain_id, MARK, level_id, centre, [
        component("EditorAxisAlignedBoxShapeComponent", AxisAlignedBoxShape={"Configuration": {"Dimensions": bounds}}),
        component("EditorTerrainLayerSpawnerComponent"),
        component("EditorTerrainHeightGradientListComponent", Configuration={"GradientEntities": [height_id]}),
        component("EditorTerrainSurfaceGradientListComponent", Configuration={"Mappings": [
            {"Gradient Entity": ids[n], "Surface Tag": tag(n)} for n in surfaces]}),
        component("EditorTerrainSurfaceMaterialsListComponent", Configuration={
            "DefaultMaterial": {"Surface": tag("meadow"), "MaterialAsset": mats["meadow"]},
            "Mappings": [{"Surface": tag(n), "MaterialAsset": mats[n]} for n in surfaces]}),
        component("EditorTerrainMacroMaterialComponent", Configuration={"MacroColor": image(folder + "macro_basecolor.png")}),
    ])
    gradient(height_id, MARK + " Height", "height_gsi16.tif", 1)   # bilinear, as the mouth pieces blend into it
    for n in surfaces:
        gradient(ids[n], f"{MARK} {n.title()}", f"{n}_gsi.png", 1)

    for n, hole in enumerate(meta["holes"], 1):
        lo, hi = hole["min"], hole["max"]
        entity(new_id(), "%s Hole %d" % (MARK, n), level_id, [(a + b) / 2 for a, b in zip(lo, hi)], [
            component("EditorAxisAlignedBoxShapeComponent",
                      AxisAlignedBoxShape={"Configuration": {"Dimensions": [round(b - a, 3) for a, b in zip(lo, hi)]}}),
            component("EditorTerrainLayerSpawnerComponent", Configuration={"Priority": 100, "UseGroundPlane": False}),
        ])

    world = component("EditorTerrainWorldComponent", Configuration={
        "MinHeight": -50.0, "MaxHeight": 1200.0, "HeightQueryResolution": 2.0, "SurfaceDataQueryResolution": 2.0})
    # The mountains are seen from 9 km and more (the default draws the ground to 4 km); the scanned detail textures
    # out to 700 m, fading into the colour map over the last 350 m (further out the tiles showed as a repeating pattern;
    # Frostbite fades its detail the same way); height-based blending, so stones and roots poke
    # through the next material rather than a soft fade (as Frostbite and Trainz's PBR ground textures do).
    renderer = component("EditorTerrainWorldRendererComponent", Configuration={
        "MeshConfiguration": {"RenderDistance": 16000.0, "FirstLodDistance": 128.0, "ClodEnabled": True, "ClodDistance": 16.0},
        "DetailMaterialConfiguration": {"UseHeightBasedBlending": True, "RenderDistance": 700.0, "FadeDistance": 350.0,
                                        "Scale": 1.0},
        # virtual texturing for the ground (the owner's OK, Dec 2): the engine's clipmaps bake the ground's layers
        # into a stack of textures around the camera once, sharp up close (up to 2048 texels a metre) and cheaper to
        # read than blending every material in every pixel, every frame
        # Dec 3 night: off again. Moving at train speed the clipmaps fell behind redrawing and left stripes across
        # the ground (the owner: "whats going on with the ground?"); the ground blends its materials per pixel instead
        "ClipmapConfiguration": {"ClipmapEnabled": False, "ClipmapSize": 2048, "MacroClipmapMaxResolution": 2.0,
                                 "DetailClipmapMaxResolution": 2048.0, "MacroClipmapScaleBase": 2.0,
                                 "DetailClipmapScaleBase": 2.0, "MacroClipmapMarginSize": 4, "DetailClipmapMarginSize": 4}})
    for c in (world, renderer):
        level_comps["Component_[%d]" % c["Id"]] = c

    LEVEL.write_text(json.dumps(doc, indent=4) + "\n")
    print("terrain:", len([e for e in doc["Entities"].values() if e["Name"].startswith(MARK)]), "entities;",
          len(meta["holes"]), "holes; box", [round(v) for v in bounds], "centred", [round(v) for v in centre])


if __name__ == "__main__":
    main()
