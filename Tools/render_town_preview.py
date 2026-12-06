"""Preview renders of the town buildings (Tools/make_town_buildings.py) in Blender, with their real materials, so they
can be checked before they go in the game.

usage: python3 Tools/render_town_preview.py OUT.png [variant ...] [--row] [--cam x,y,z,tx,ty,tz] [--res W,H]
  default: every variant on a grid of lots along streets, seen from above at an angle
"""
import json
import math
import random
import sys
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools"))
import make_town_buildings as tb  # noqa: E402

MATS = ROOT / "Assets" / "Materials"
TEX = ROOT / "Assets" / "Textures"


def mat_from_file(name):
    m = bpy.data.materials.get(name)
    if m:
        return m
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    path = MATS / f"{name}.material"
    if not path.exists():
        bsdf.inputs["Base Color"].default_value = (0.5, 0.5, 0.5, 1)
        return m
    v = json.load(open(path))["propertyValues"]
    col = v.get("baseColor.color", [1, 1, 1, 1])
    bsdf.inputs["Roughness"].default_value = v.get("roughness.factor", 0.8)
    bsdf.inputs["Metallic"].default_value = v.get("metallic.factor", 0.0)
    if "opacity.factor" in v:                                   # see-through glass
        bsdf.inputs["Alpha"].default_value = v["opacity.factor"] + 0.1
    if v.get("emissive.enable"):
        e = v.get("emissive.color", [1, 1, 1, 1])
        bsdf.inputs["Emission Color" if "Emission Color" in bsdf.inputs else "Emission"].default_value = (e[0], e[1], e[2], 1)
        bsdf.inputs["Emission Strength"].default_value = 3.0
    tile = v.get("uv.tileU", 1.0)
    rot = math.radians(v.get("uv.rotateDegrees", 0.0))
    if "baseColor.textureMap" in v:
        tex = nt.nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(str((MATS / v["baseColor.textureMap"]).resolve()))
        coord = nt.nodes.new("ShaderNodeTexCoord")
        mapping = nt.nodes.new("ShaderNodeMapping")
        mapping.inputs["Scale"].default_value = (tile, tile, 1)
        mapping.inputs["Rotation"].default_value = (0, 0, rot)
        nt.links.new(coord.outputs["UV"], mapping.inputs["Vector"])
        nt.links.new(mapping.outputs["Vector"], tex.inputs["Vector"])
        mix = nt.nodes.new("ShaderNodeMixRGB")
        mix.blend_type = "MULTIPLY"
        mix.inputs["Fac"].default_value = 1.0
        mix.inputs["Color2"].default_value = (min(col[0], 1.5), min(col[1], 1.5), min(col[2], 1.5), 1)
        nt.links.new(tex.outputs["Color"], mix.inputs["Color1"])
        nt.links.new(mix.outputs["Color"], bsdf.inputs["Base Color"])
    else:
        bsdf.inputs["Base Color"].default_value = (col[0], col[1], col[2], 1)
    return m


def place(vid, x, y, yaw, rng):
    zone, level, wall_kind, roof_kind, make = tb.VARIANTS[vid]
    for part in ("ShopGlass", "Inside", "Goods", "Light", "Shutter", "Walls", "Roof", "Trim", "Glass", "Wood", "Base", "Awning", "Metal", "Stone"):
        fbx = ROOT / "Assets" / "Models" / "Town" / f"{vid}{part}" / f"{vid}{part}.fbx"
        if not fbx.exists():
            continue
        before = set(bpy.data.objects)
        bpy.ops.import_scene.fbx(filepath=str(fbx))
        for o in set(bpy.data.objects) - before:
            o.location = (x, y, 0)
            o.rotation_euler = (0, 0, yaw)
            if part == "Walls":
                name = rng.choice(tb.WALL_KINDS[wall_kind])
            elif part == "Roof":
                name = tb.ROOF_KINDS[roof_kind]
            else:
                name = tb.PART_MAT[part]
            o.data.materials.clear()
            o.data.materials.append(mat_from_file(name))


def main():
    args = sys.argv[1:]
    out = args[0]
    cam = None
    res = (1920, 1080)
    row = "--row" in args
    variants = []
    i = 1
    while i < len(args):
        if args[i] == "--cam":
            cam = [float(v) for v in args[i + 1].split(",")]
            i += 2
        elif args[i] == "--res":
            res = tuple(int(v) for v in args[i + 1].split(","))
            i += 2
        elif args[i] == "--row":
            i += 1
        else:
            variants.append(args[i])
            i += 1
    variants = variants or list(tb.VARIANTS)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    rng = random.Random(3)
    # lots along streets: rows of 10, the street in front of each row (front faces -y)
    per = len(variants) if row else 10
    for k, vid in enumerate(variants):
        r, c = divmod(k, per)
        place(vid, c * tb.LOT_W, -r * (tb.LOT_D * 2 + 12.0), 0.0, rng)
    rows = (len(variants) + per - 1) // per
    # ground, streets, sidewalks
    bpy.ops.mesh.primitive_plane_add(size=2000, location=(0, 0, -0.02))
    g = bpy.data.materials.new("lawn")
    g.use_nodes = True
    g.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.06, 0.10, 0.03, 1)
    g.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.95
    bpy.context.object.data.materials.append(g)
    for r in range(rows):
        y = -r * (tb.LOT_D * 2 + 12.0) + tb.FRONT
        bpy.ops.mesh.primitive_plane_add(size=1, location=(per * tb.LOT_W / 2 - tb.LOT_W / 2, y - 6.0, 0.0))
        o = bpy.context.object
        o.scale = (per * tb.LOT_W + 40, 9.0, 1)
        o.data.materials.append(mat_from_file("TownStreet"))
        bpy.ops.mesh.primitive_plane_add(size=1, location=(per * tb.LOT_W / 2 - tb.LOT_W / 2, y - 0.8, 0.01))
        o = bpy.context.object
        o.scale = (per * tb.LOT_W + 40, 1.6, 1)
        o.data.materials.append(mat_from_file("TownSidewalk"))
    # sky and sun
    world = bpy.data.worlds.new("w")
    bpy.context.scene.world = world
    world.use_nodes = True
    sky = world.node_tree.nodes.new("ShaderNodeTexSky")
    sky.sun_elevation = math.radians(35)
    sky.sun_rotation = math.radians(210)
    world.node_tree.links.new(sky.outputs["Color"], world.node_tree.nodes["Background"].inputs["Color"])
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.12
    bpy.ops.object.light_add(type="SUN", rotation=(math.radians(55), 0, math.radians(210)))
    bpy.context.object.data.energy = 3.0
    bpy.context.object.data.angle = math.radians(1.0)
    # camera
    if cam is None:
        w = per * tb.LOT_W
        cam = [w * 0.5, -rows * 70.0 - 60.0, 90.0, w * 0.5, -rows * 30.0, 0.0]
    bpy.ops.object.camera_add(location=cam[:3])
    c = bpy.context.object
    d = Vector(cam[3:]) - Vector(cam[:3])
    c.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
    c.data.lens = 35
    bpy.context.scene.camera = c
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 48
    sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = res
    sc.view_settings.view_transform = "Filmic" if "Filmic" in [i.identifier for i in sc.view_settings.bl_rna.properties["view_transform"].enum_items] else "AgX"
    sc.view_settings.exposure = -0.6
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
