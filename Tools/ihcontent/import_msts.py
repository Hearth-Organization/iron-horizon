"""Iron Horizon content compatibility: turns one Train Simulator / Open Rails vehicle into Iron Horizon content.

usage: python3 Tools/ihcontent/import_msts.py VEHICLE.eng|VEHICLE.wag OUT_ROOT       (needs bpy and Pillow)

Reads the .eng/.wag (its shape, size, mass, power, wheel size), the .s shape (msts.py) and its textures, and writes
OUT_ROOT/<id>/ with:
  - one model per part and texture: <id>_<part>_<n>.fbx (the body, each truck, each wheelset ...), each built around
    the part's own pivot, x forward, z up, metres;
  - a material per texture (<id>_<texture>.material, see-through ones blended) and the textures as PNG;
  - vehicle.json: what it is, its real numbers, and every part with its kind (body, truck, wheels, rod), its pivot on
    the vehicle, the truck it rides on, its wheel radius and which model and material it uses.
The game reads vehicle.json (Gem/Source/Game/Content.*) and runs the vehicle: trucks swivel under the body on curves,
wheels turn with the distance travelled, and its numbers drive the physics.
"""
import json
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ace  # noqa: E402
import msts  # noqa: E402

UNITS = {
    "m": 1.0, "cm": 0.01, "mm": 0.001, "in": 0.0254, "ft": 0.3048,
    "t": 1000.0, "kg": 1.0, "lb": 0.45359237, "t-us": 907.18474, "t-uk": 1016.0469,
    "kw": 1000.0, "w": 1.0, "hp": 745.7, "kn": 1000.0, "n": 1.0, "lbf": 4.448222,
}


def number(text, default=None):
    """'42in/2', '188.2t', '3.594m' -> SI."""
    if text is None:
        return default
    text = text.strip().strip('"')
    m = re.match(r"^\s*(-?[0-9.]+(?:e-?[0-9]+)?)\s*([a-zA-Z-]*)\s*(?:/\s*([0-9.]+))?", text)
    if not m:
        return default
    value = float(m.group(1)) * UNITS.get(m.group(2).lower(), 1.0)
    if m.group(3):
        value /= float(m.group(3))
    return value


def read_vehicle(path):
    """The few things we need from an .eng/.wag."""
    tree = msts.parse(msts.read_text(path))
    info = {"file": os.path.basename(path)}

    def first(name, node=tree):
        for item in node.items:
            if isinstance(item, msts.Node):
                if item.name == name:
                    return item
                found = first(name, item)
                if found is not None:
                    return found
        return None

    wagon = first("wagon")
    engine = first("engine")
    shape = first("wagonshape", wagon) if wagon else None
    info["shape"] = shape.values()[0] if shape else None
    size = first("size", wagon) if wagon else None
    if size:
        w, h, l = [number(v) for v in size.values()[:3]]
        info.update(width=w, height=h, length=l)
    for key, name in (("mass", "mass"), ("wheel_radius", "wheelradius")):
        n = first(name, wagon) if wagon else None
        if n:
            info[key] = number(" ".join(n.values()))
    if engine:
        for key, name in (("max_power", "maxpower"), ("max_force", "maxforce"), ("max_continuous_force", "maxcontinuousforce"),
                          ("driver_wheel_radius", "wheelradius")):
            n = first(name, engine)
            if n:
                info[key] = number(" ".join(n.values()))
        t = first("type", engine)
        info["engine_type"] = (t.values()[0] if t and t.values() else "diesel").lower()
        nm = first("name", engine)
        info["name"] = nm.values()[0] if nm and nm.values() else os.path.splitext(info["file"])[0]
    else:
        nm = first("name", wagon) if wagon else None
        info["name"] = nm.values()[0] if nm and nm.values() else os.path.splitext(info["file"])[0]
    info["kind"] = "engine" if engine else "wagon"
    return info


def kind_of(name):
    n = name.lower()
    if re.match(r"^wheels\d+", n):
        return "wheels"
    if re.match(r"^bogie\d*", n):
        return "truck"
    if n.startswith("rod") or "rod" in n:
        return "rod"
    return "body"


def slug(text):
    return re.sub(r"[^a-z0-9]+", "_", text.lower()).strip("_")


def main(vehicle_file, out_root):
    import bpy
    from PIL import Image

    folder = os.path.dirname(os.path.abspath(vehicle_file))
    info = read_vehicle(vehicle_file)
    shape_path = os.path.join(folder, info["shape"]) if info.get("shape") else None
    if not shape_path or not os.path.isfile(shape_path):
        # some names differ in case
        wanted = (info.get("shape") or "").lower()
        hits = [f for f in os.listdir(folder) if f.lower() == wanted]
        shape_path = os.path.join(folder, hits[0]) if hits else None
    if not shape_path:
        raise SystemExit("no shape for %s" % vehicle_file)
    vid = slug(os.path.splitext(info["file"])[0])
    out = os.path.join(out_root, vid)
    os.makedirs(out, exist_ok=True)
    shape = msts.Shape(shape_path)
    meshes = shape.meshes()

    # textures -> PNG, materials
    materials = {}
    for key in {k for parts in meshes.values() for k in parts}:
        tex, see_through = key
        mat_name = "%s_%s%s" % (vid, slug(os.path.splitext(tex)[0]) if tex else "plain", "_clear" if see_through else "")
        values = {"baseColor.color": [1.0, 1.0, 1.0, 1.0], "roughness.factor": 0.55, "metallic.factor": 0.0}
        if tex:
            src = os.path.join(folder, tex)
            if not os.path.isfile(src):
                hits = [f for f in os.listdir(folder) if f.lower() == tex.lower()]
                src = os.path.join(folder, hits[0]) if hits else None
            if src:
                png = slug(os.path.splitext(tex)[0]) + ".png"
                with ace.open_texture(src) as im:
                    im.save(os.path.join(out, png))
                values["baseColor.textureMap"] = "../" + png    # materials sit in materials/, a folder below

        if see_through:
            values.update({"opacity.mode": "Cutout" if not tex or "window" not in tex.lower() else "Blended",
                           "opacity.alphaSource": "Packed", "opacity.factor": 0.5, "general.doubleSided": True})
        os.makedirs(os.path.join(out, "materials"), exist_ok=True)
        with open(os.path.join(out, "materials", mat_name + ".material"), "w") as f:
            json.dump({"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
                       "materialTypeVersion": 5, "propertyValues": values}, f, indent=4)
        materials[key] = mat_name

    # one model per part and texture, around the part's own pivot
    parts = []
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for index, groups in sorted(meshes.items()):
        name = shape.matrix_names[index]
        kind = kind_of(name)
        parent = shape.parents[index] if index < len(shape.parents) else -1
        truck = None
        p = parent
        while p >= 0:
            if kind_of(shape.matrix_names[p]) == "truck":
                truck = shape.matrix_names[p]
                break
            p = shape.parents[p] if p < len(shape.parents) else -1
        pivot = shape.rest_position(index)
        for n, (key, (pos, nrm, uvs, tris)) in enumerate(sorted(groups.items(), key=lambda kv: str(kv[0]))):
            if not tris:
                continue
            model = "%s_%s_%d" % (vid, slug(name), n)
            mesh = bpy.data.meshes.new(model)
            mesh.from_pydata([tuple(v) for v in pos], [], [tuple(t) for t in tris])
            uv_layer = mesh.uv_layers.new(name="UVMap")
            for poly in mesh.polygons:
                for li in poly.loop_indices:
                    vi = mesh.loops[li].vertex_index
                    u, v = uvs[vi]
                    uv_layer.data[li].uv = (u, 1.0 - v)        # DirectX v down, ours up
            mesh.normals_split_custom_set_from_vertices([tuple(v) for v in nrm])
            mesh.update()
            obj = bpy.data.objects.new(model, mesh)
            bpy.context.scene.collection.objects.link(obj)
            bpy.ops.object.select_all(action="DESELECT")
            obj.select_set(True)
            bpy.context.view_layer.objects.active = obj
            obj.rotation_euler[2] = math.pi   # as Tools/make_world.py does: the engine reads these FBX files turned half round
            part_dir = os.path.join(out, model)
            os.makedirs(part_dir, exist_ok=True)
            bpy.ops.export_scene.fbx(filepath=os.path.join(part_dir, model + ".fbx"), use_selection=True,
                                     object_types={"MESH"}, path_mode="STRIP", axis_forward="-Y", axis_up="Z",
                                     apply_scale_options="FBX_SCALE_ALL")
            bpy.data.objects.remove(obj)
            radius = None
            if kind == "wheels":
                zs = [v[2] for v in pos]
                radius = round((max(zs) - min(zs)) / 2, 4)
            parts.append({"part": name, "kind": kind, "model": model, "material": materials[key],
                          "pivot": [round(c, 4) for c in pivot], "truck": truck, "wheel_radius": radius})
    trucks = [p for p in parts if p["kind"] == "truck"]
    xs = sorted({p["pivot"][0] for p in trucks})
    vehicle = {
        "format": "msts", "id": vid, "name": info.get("name"), "kind": info.get("kind"),
        "source": os.path.relpath(vehicle_file, os.path.dirname(folder)),
        "length": info.get("length"), "width": info.get("width"), "height": info.get("height"),
        "mass": info.get("mass"), "wheel_radius": info.get("wheel_radius"),
        "engine_type": info.get("engine_type"), "max_power": info.get("max_power"), "max_force": info.get("max_force"),
        "max_continuous_force": info.get("max_continuous_force"),
        "truck_centres": round(xs[-1] - xs[0], 4) if len(xs) >= 2 else None,
        "parts": parts,
    }
    with open(os.path.join(out, "vehicle.json"), "w") as f:
        json.dump(vehicle, f, indent=2)
    print("VEHICLE", vid, info.get("name"), "parts", len(parts), "length", info.get("length"), "mass", info.get("mass"))
    return vehicle


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
