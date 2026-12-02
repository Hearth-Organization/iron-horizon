"""Iron Horizon content compatibility: a locomotive or car from an FBX model (Sketchfab, SketchUp, BlendSwap exports ...).

usage: python3 Tools/ihcontent/import_fbx.py MODEL.fbx OUT_ROOT [ID]        (needs bpy, numpy and Pillow)

Text FBX files are read by fbx_ascii.py (Blender can't); binary ones go through Blender's importer. The parts are
found by the model's own names: anything under a "bogie"/"truck" group is a truck, anything under a "wheel" group
inside a truck is a wheelset, the rest is the body. Then, with no settings from the person:
  - size: models arrive in metres, centimetres or inches with any unit tag, so the scale that makes the wheels a real
    wheel size (about 1 m across) wins;
  - axes: the longest side is the length, the cab end (a part named "cab", else the end with the most glass) is the
    front;
  - numbers: a six-axle engine gets a modern six-axle diesel's power and weight, a four-axle one a four-axle's, a car
    a loaded freight car's (vehicle.json can be edited afterwards).
Writes the same OUT_ROOT/<id>/ layout as import_msts.py, so the game loads it the same way.
"""
import json
import math
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fbx_ascii  # noqa: E402

TRUCK = re.compile(r"bogie|truck", re.I)
WHEEL = re.compile(r"wheel", re.I)
CAB = re.compile(r"cab", re.I)
GLASS = re.compile(r"glass|window|clear", re.I)
SCALES = [1.0, 0.01, 0.0254, 0.1, 0.3048, 2.54, 100.0, 39.37]   # relative to what the file says


def slug(text):
    return re.sub(r"[^a-z0-9]+", "_", text.lower()).strip("_")


def load(path):
    head = open(path, "rb").read(32)
    if head.startswith(b"Kaydara FBX Binary"):
        return load_binary(path)
    return fbx_ascii.scene(path)


def load_binary(path):
    """Binary FBX through Blender, into the same shape fbx_ascii.scene() gives."""
    import bpy
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=path)
    meshes, materials = [], {}
    for obj in bpy.context.scene.objects:
        if obj.type != "MESH":
            continue
        names, o = [], obj
        while o is not None:
            names.append(o.name)
            o = o.parent
        m = obj.matrix_world
        data = obj.data
        pos = np.array([tuple(m @ v.co) for v in data.vertices])
        polys = [list(p.vertices) for p in data.polygons]
        uvs = None
        if data.uv_layers.active:
            uvs = np.array([tuple(d.uv) for d in data.uv_layers.active.data])
        mats = []
        for p in data.polygons:
            slot = obj.material_slots[p.material_index].material if p.material_index < len(obj.material_slots) else None
            key = slot.name if slot else None
            if slot and key not in materials:
                c = list(slot.diffuse_color)
                materials[key] = {"name": key, "colour": c[:3], "alpha": c[3]}
            mats.append(key)
        meshes.append({"name": obj.name, "path": list(reversed(names)), "positions": pos, "polygons": polys,
                       "uvs": uvs, "materials": mats, "blender_axes": True})
    return {"unit": 1.0, "up": 2, "meshes": meshes, "materials": materials}


def role(path):
    """('body'|'truck'|'wheels', truck group name, wheel group name) from the names above a mesh."""
    truck = wheel = None
    for name in path:
        if truck is None and TRUCK.search(name):
            truck = name
        elif truck is not None and wheel is None and WHEEL.search(name):
            wheel = name
    if wheel:
        return "wheels", truck, wheel
    if truck:
        return "truck", truck, None
    return "body", None, None


def main(model_file, out_root, vid=None):
    import bpy

    scene = load(model_file)
    meshes = [m for m in scene["meshes"] if len(m["polygons"])]
    vid = vid or slug(os.path.splitext(os.path.basename(os.path.dirname(os.path.dirname(os.path.abspath(model_file)))))[0]
                      if os.path.basename(model_file).lower().startswith("untitled") else os.path.splitext(os.path.basename(model_file))[0])
    vid = slug(vid)
    out = os.path.join(out_root, vid)
    os.makedirs(os.path.join(out, "materials"), exist_ok=True)

    # file axes -> up is z
    up = scene["up"]
    for m in meshes:
        p = m["positions"]
        if not m.get("blender_axes") and up == 1:
            p = np.c_[p[:, 0], -p[:, 2], p[:, 1]]          # y-up to z-up, keeping handedness
        m["positions"] = p                                 # already in metres by the file's own unit tag
    for m in meshes:
        m["role"] = role(m["path"])

    # length along x or y?
    allp = np.vstack([m["positions"] for m in meshes])
    size = allp.max(0) - allp.min(0)
    if size[1] > size[0]:
        for m in meshes:
            p = m["positions"]
            m["positions"] = np.c_[p[:, 1], -p[:, 0], p[:, 2]]
        allp = np.vstack([m["positions"] for m in meshes])

    # scale from the wheels
    wheel_groups = {}
    for m in meshes:
        kind, truck, wheel = m["role"]
        if kind == "wheels":
            wheel_groups.setdefault((truck, wheel), []).append(m)
    diameters = []
    for group in wheel_groups.values():
        p = np.vstack([m["positions"] for m in group])
        diameters.append(p[:, 2].max() - p[:, 2].min())
    scale = 1.0
    if diameters:
        d = float(np.median(diameters))
        scale = min(SCALES, key=lambda s: abs(math.log(max(d * s, 1e-9) / 1.0)))
    else:
        length = allp[:, 0].max() - allp[:, 0].min()
        scale = min(SCALES, key=lambda s: abs(math.log(max(length * s, 1e-9) / 20.0)))
    for m in meshes:
        m["positions"] = m["positions"] * scale
    allp = allp * scale

    # front: the cab end
    centre_x = (allp[:, 0].max() + allp[:, 0].min()) / 2
    cab = [m for m in meshes if any(CAB.search(n) for n in m["path"])]
    front_sign = 1.0
    if cab:
        cx = np.vstack([m["positions"] for m in cab])[:, 0].mean()
        front_sign = 1.0 if cx >= centre_x else -1.0
    rail = None
    wheel_ps = [m["positions"] for m in meshes if m["role"][0] == "wheels"]
    rail = float(np.vstack(wheel_ps)[:, 2].min()) if wheel_ps else float(allp[:, 2].min())
    centre_y = (allp[:, 1].max() + allp[:, 1].min()) / 2
    for m in meshes:
        p = m["positions"]
        x = (p[:, 0] - centre_x) * front_sign
        y = (p[:, 1] - centre_y) * front_sign
        m["positions"] = np.c_[x, y, p[:, 2] - rail]
    allp = np.vstack([m["positions"] for m in meshes])

    # materials: one per colour (faces with none get a plain grey)
    materials = {}
    scene["materials"][None] = {"name": "plain", "colour": [0.5, 0.5, 0.5], "alpha": 1.0}
    for key, mat in scene["materials"].items():
        if mat["alpha"] < 0.05:
            continue                                     # fully clear: helper faces, not drawn
        name = "%s_%s" % (vid, slug(mat["name"]) or "plain")
        clear = mat["alpha"] < 0.95 or GLASS.search(mat["name"] or "")
        values = {"baseColor.color": [round(c, 4) for c in mat["colour"]] + [1.0], "roughness.factor": 0.45 if clear else 0.6,
                  "metallic.factor": 0.0, "general.doubleSided": True}   # many such models are single faces
        if clear:
            values.update({"opacity.mode": "Blended", "opacity.factor": max(0.15, min(0.6, mat["alpha"])),
                           "general.doubleSided": True})
        with open(os.path.join(out, "materials", name + ".material"), "w") as f:
            json.dump({"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
                       "materialTypeVersion": 5, "propertyValues": values}, f, indent=4)
        materials[key] = name

    # gather triangles per part and material
    parts = {}
    for m in meshes:
        kind, truck, wheel = m["role"]
        part = wheel or truck or "body"
        entry = parts.setdefault(part, {"kind": kind, "truck": truck if kind == "wheels" else None, "groups": {}})
        p = m["positions"]
        corner = 0
        for poly, mk in zip(m["polygons"], m["materials"]):
            n = len(poly)
            if mk not in materials:
                corner += n
                continue
            g = entry["groups"].setdefault(materials[mk], ([], [], []))
            base = len(g[0])
            for k, vi in enumerate(poly):
                g[0].append(tuple(p[vi]))
                uv = m["uvs"][corner + k] if m["uvs"] is not None and corner + k < len(m["uvs"]) else (0.0, 0.0)
                g[1].append((float(uv[0]), float(uv[1])))
            g[2].append(tuple(range(base, base + n)))   # whole polygons: Blender triangulates concave ones properly
            corner += n

    # pivots
    out_parts = []
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for name, entry in parts.items():
        pts = np.array([v for g in entry["groups"].values() for v in g[0]]) if entry["groups"] else np.zeros((1, 3))
        lo, hi = pts.min(0), pts.max(0)
        if entry["kind"] == "body":
            pivot = np.zeros(3)
        else:
            pivot = (lo + hi) / 2
        radius = round(float(hi[2] - lo[2]) / 2, 4) if entry["kind"] == "wheels" else None
        if entry["kind"] == "wheels":
            pivot[2] = radius
        for n, (mat, (pos, uvs, tris)) in enumerate(sorted(entry["groups"].items())):
            if not tris:
                continue
            model = "%s_%s_%d" % (vid, slug(name), n)
            mesh = bpy.data.meshes.new(model)
            mesh.from_pydata([tuple(np.array(v) - pivot) for v in pos], [], tris)
            layer = mesh.uv_layers.new(name="UVMap")
            for poly in mesh.polygons:
                for li in poly.loop_indices:
                    layer.data[li].uv = uvs[mesh.loops[li].vertex_index]
            mesh.update()
            obj = bpy.data.objects.new(model, mesh)
            bpy.context.scene.collection.objects.link(obj)
            bpy.ops.object.select_all(action="DESELECT")
            obj.select_set(True)
            bpy.context.view_layer.objects.active = obj
            bpy.ops.object.mode_set(mode="EDIT")
            bpy.ops.mesh.select_all(action="SELECT")
            bpy.ops.mesh.remove_doubles(threshold=0.0005)
            bpy.ops.mesh.quads_convert_to_tris(quad_method="BEAUTY", ngon_method="BEAUTY")
            bpy.ops.mesh.normals_make_consistent(inside=False)
            bpy.ops.object.mode_set(mode="OBJECT")
            if hasattr(bpy.ops.object, "shade_smooth_by_angle"):
                bpy.ops.object.shade_smooth_by_angle()
            obj.rotation_euler[2] = math.pi              # as make_world.py: the engine reads these turned half round
            part_dir = os.path.join(out, model)
            os.makedirs(part_dir, exist_ok=True)
            bpy.ops.export_scene.fbx(filepath=os.path.join(part_dir, model + ".fbx"), use_selection=True,
                                     object_types={"MESH"}, path_mode="STRIP", axis_forward="-Y", axis_up="Z",
                                     apply_scale_options="FBX_SCALE_ALL")
            bpy.data.objects.remove(obj)
            out_parts.append({"part": slug(name), "kind": entry["kind"], "model": model, "material": mat,
                              "pivot": [round(float(c), 4) for c in pivot],
                              "truck": slug(entry["truck"]) if entry["truck"] else None, "wheel_radius": radius})

    trucks = sorted({p["pivot"][0] for p in out_parts if p["kind"] == "truck"})
    axles = len({p["part"] for p in out_parts if p["kind"] == "wheels"})
    length = float(allp[:, 0].max() - allp[:, 0].min())
    engine = axles >= 4 and bool(cab)
    numbers = ({"mass": 188000.0, "max_power": 3200000.0, "max_force": 850000.0, "engine_type": "diesel"} if engine and axles >= 6
               else {"mass": 130000.0, "max_power": 2200000.0, "max_force": 400000.0, "engine_type": "diesel"} if engine
               else {"mass": 120000.0})
    radii = [p["wheel_radius"] for p in out_parts if p["wheel_radius"]]
    vehicle = {
        "format": "fbx", "id": vid, "name": os.path.splitext(os.path.basename(model_file))[0] if not vid else vid.replace("_", " ").upper(),
        "kind": "engine" if engine else "wagon", "source": os.path.basename(model_file),
        "length": round(length, 3), "width": round(float(allp[:, 1].max() - allp[:, 1].min()), 3),
        "height": round(float(allp[:, 2].max()), 3), "wheel_radius": round(float(np.median(radii)), 4) if radii else None,
        "max_continuous_force": None, "truck_centres": round(trucks[-1] - trucks[0], 4) if len(trucks) >= 2 else None,
        "scale": scale, "parts": out_parts,
    }
    vehicle.update({k: numbers.get(k) for k in ("mass", "max_power", "max_force", "engine_type")})
    with open(os.path.join(out, "vehicle.json"), "w") as f:
        json.dump(vehicle, f, indent=2)
    print("VEHICLE", vid, "parts", len(out_parts), "axles", axles, "length", round(length, 2), "scale", scale)
    return vehicle


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
