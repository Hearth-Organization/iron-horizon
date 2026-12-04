"""A still of a roster vehicle as the game assembles it (trucks and wheels at their pivots), rendered in Blender
Cycles under a sunny sky, for checking a model before it goes to the PC.

python3 Tools/roster/preview.py <id> <out.png> [view: three-quarter|side|front|truck|rear] [samples]
"""
import json
import math
import sys
from pathlib import Path

import bpy
import mathutils

ROOT = Path(__file__).resolve().parents[2]


def material(path):
    d = json.load(open(path))["propertyValues"]
    m = bpy.data.materials.new(Path(path).stem)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    col = d.get("baseColor.color", [0.8, 0.8, 0.8, 1])
    b.inputs["Base Color"].default_value = tuple(col)
    b.inputs["Roughness"].default_value = d.get("roughness.factor", 0.5)
    b.inputs["Metallic"].default_value = d.get("metallic.factor", 0.0)
    tex = d.get("baseColor.textureMap")
    if tex:
        p = (Path(path).parent / tex).resolve()
        if p.exists():
            t = nt.nodes.new("ShaderNodeTexImage")
            t.image = bpy.data.images.load(str(p))
            coord = nt.nodes.new("ShaderNodeTexCoord")
            mapping = nt.nodes.new("ShaderNodeMapping")
            s = d.get("uv.tileU", 1.0)
            mapping.inputs["Scale"].default_value = (s, s, 1)
            nt.links.new(coord.outputs["UV"], mapping.inputs["Vector"])
            nt.links.new(mapping.outputs["Vector"], t.inputs["Vector"])
            mix = nt.nodes.new("ShaderNodeMix")
            mix.data_type = "RGBA"
            mix.blend_type = "MULTIPLY"
            mix.inputs["Factor"].default_value = 1.0
            mix.inputs[6].default_value = tuple(col)
            nt.links.new(t.outputs["Color"], mix.inputs[7])
            nt.links.new(mix.outputs[2], b.inputs["Base Color"])
    if d.get("opacity.mode") == "Blended":
        b.inputs["Alpha"].default_value = d.get("opacity.factor", 0.3)
        b.inputs["Transmission Weight"].default_value = 0.0
    if d.get("emissive.enable"):
        b.inputs["Emission Color"].default_value = tuple(d.get("emissive.color", [1, 1, 1, 1]))
        b.inputs["Emission Strength"].default_value = 3.0
    return m


def place(vid, at=(0.0, 0.0, 0.0)):
    folder = ROOT / "Assets" / "Content" / vid
    doc = json.load(open(folder / "vehicle.json"))
    mats = {}
    trucks = {p["part"]: p["pivot"] for p in doc["parts"] if p["kind"] == "truck"}
    for p in doc["parts"]:
        f = folder / p["model"] / f"{p['model']}.fbx"
        bpy.ops.import_scene.fbx(filepath=str(f))
        for o in bpy.context.selected_objects:
            px, py, pz = p["pivot"]
            o.rotation_euler = (0.0, 0.0, 0.0)   # the export turned it for the engine; back to how it was built
            o.location = (o.location.x + px + at[0], o.location.y + py + at[1], o.location.z + pz + at[2])
            if p["material"] not in mats:
                mp = folder / "materials" / f"{p['material']}.material"
                mats[p["material"]] = material(mp)
            o.data.materials.clear()
            o.data.materials.append(mats[p["material"]])
    return doc


def main():
    vid, out = sys.argv[sys.argv.index("--") + 1:][:2] if "--" in sys.argv else sys.argv[1:3]
    rest = (sys.argv[sys.argv.index("--") + 3:] if "--" in sys.argv else sys.argv[3:])
    view = rest[0] if rest else "three-quarter"
    samples = int(rest[1]) if len(rest) > 1 else 64
    bpy.ops.wm.read_factory_settings(use_empty=True)
    doc = place(vid)
    L = doc.get("length", 22)
    sc = bpy.context.scene
    # ground: ballast and rails roughly, so it doesn't float
    bpy.ops.mesh.primitive_plane_add(size=200, location=(0, 0, -0.45))
    g = bpy.data.materials.new("ground"); g.use_nodes = True
    g.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.09, 0.085, 0.08, 1)
    g.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 1.0
    bpy.context.object.data.materials.append(g)
    for y in (-0.755, 0.755):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(0, y, -0.09), scale=(120, 0.07, 0.18))
        r = bpy.data.materials.new("rail"); r.use_nodes = True
        r.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.35, 0.32, 0.30, 1)
        r.node_tree.nodes["Principled BSDF"].inputs["Metallic"].default_value = 0.9
        bpy.context.object.data.materials.append(r)
    cams = {"three-quarter": ((L * 0.55, -L * 0.75, 4.2), (L * 0.10, 0, 2.0), 40),
            "front": ((L * 0.85, -L * 0.22, 2.6), (L * 0.35, 0, 2.2), 45),
            "side": ((0, -L * 1.25, 2.4), (0, 0, 2.2), 45),
            "rear": ((-L * 0.6, L * 0.7, 4.0), (-L * 0.1, 0, 2.0), 40),
            "truck": ((L * 0.2, -5.0, 1.0), (L * 0.2, 0, 0.8), 30)}
    loc, tgt, lens = cams[view]
    cam = bpy.data.cameras.new("c"); co = bpy.data.objects.new("c", cam); sc.collection.objects.link(co); sc.camera = co
    co.location = loc
    co.rotation_euler = (mathutils.Vector(tgt) - mathutils.Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    cam.lens = lens
    sun = bpy.data.lights.new("sun", "SUN"); sun.energy = 3.2; sun.angle = math.radians(1.5)
    so = bpy.data.objects.new("sun", sun); sc.collection.objects.link(so); so.rotation_euler = (math.radians(50), 0, math.radians(35))
    w = bpy.data.worlds.new("w"); sc.world = w; w.use_nodes = True
    sky = w.node_tree.nodes.new("ShaderNodeTexSky")
    try:
        sky.sky_type = "NISHITA"; sky.sun_elevation = math.radians(40); sky.sun_rotation = math.radians(35)
    except Exception:
        pass
    w.node_tree.links.new(sky.outputs["Color"], w.node_tree.nodes["Background"].inputs["Color"])
    w.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.18
    sc.render.engine = "CYCLES"; sc.cycles.samples = samples; sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = 1600, 900
    sc.view_settings.view_transform = "AgX" if "AgX" in [i.identifier for i in sc.view_settings.bl_rna.properties["view_transform"].enum_items] else "Filmic"
    sc.render.filepath = str(Path(out).resolve())
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
