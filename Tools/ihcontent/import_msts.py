"""Iron Horizon content compatibility: turns one Train Simulator / Open Rails vehicle into Iron Horizon content.

usage: python3 Tools/ihcontent/import_msts.py VEHICLE.eng|VEHICLE.wag OUT_ROOT       (needs Pillow; the engine's Python has it)

Reads the .eng/.wag (its shape, size, mass, power, wheel size), the .s shape (msts.py) and its textures, and writes
OUT_ROOT/<id>/ with:
  - one model per part and texture: <id>_<part>_<n>.glb (the body, each truck, each wheelset ...), each built around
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
import glb  # noqa: E402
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


def expand_includes(path, depth=0):
    """The .eng/.wag text with its include ( "file" ) lines replaced by those files (Open Rails .eng files include the
    original and then override parts of it). Paths are relative to the including file; case and slashes vary."""
    text = msts.read_text(path)
    if depth > 6:
        return text
    folder = os.path.dirname(path)

    def find(rel):
        here = folder
        for piece in rel.replace("\\", "/").split("/"):
            if piece in ("", "."):
                continue
            if piece == "..":
                here = os.path.dirname(here)
                continue
            try:
                hits = [f for f in os.listdir(here) if f.lower() == piece.lower()]
            except OSError:
                return None
            if not hits:
                return None
            here = os.path.join(here, hits[0])
        return here if os.path.isfile(here) else None

    def swap(m):
        target = find(m.group(1))
        return expand_includes(target, depth + 1) if target else ""

    return re.sub(r'(?i)include\s*\(\s*"([^"]+)"\s*\)', swap, text)


def read_vehicle(path):
    """The few things we need from an .eng/.wag (an Open Rails file's own values win over what it includes)."""
    tree = msts.parse(expand_includes(path))
    info = {"file": os.path.basename(path)}

    def first(name, node):
        """The first such block inside node (depth first)."""
        for item in node.items:
            if isinstance(item, msts.Node):
                if item.name == name:
                    return item
                found = first(name, item)
                if found is not None:
                    return found
        return None

    # the top-level Wagon ( ) and Engine ( ) blocks, in order: with includes, the original's come first and the
    # including file's overrides after, so the last block that has a value wins
    wagons = tree.nodes("wagon")
    engines = tree.nodes("engine")

    def last(name, blocks):
        found = None
        for block in blocks:
            hit = first(name, block)
            if hit is not None:
                found = hit
        return found

    shape = last("wagonshape", wagons)
    info["shape"] = shape.values()[0] if shape else None
    size = last("size", wagons)
    if size:
        w, h, l = [number(v) for v in size.values()[:3]]
        info.update(width=w, height=h, length=l)
    for key, name in (("mass", "mass"), ("wheel_radius", "wheelradius")):
        n = last(name, wagons)
        if n:
            info[key] = number(" ".join(n.values()))
    engine = engines[-1] if engines else None
    if engines:
        for key, name in (("max_power", "maxpower"), ("max_force", "maxforce"), ("max_continuous_force", "maxcontinuousforce"),
                          ("driver_wheel_radius", "wheelradius")):
            n = last(name, engines)
            if n:
                info[key] = number(" ".join(n.values()))
        t = last("type", engines)
        info["engine_type"] = (t.values()[0] if t and t.values() else "diesel").lower()
        nm = last("name", engines)
        info["name"] = nm.values()[0] if nm and nm.values() else os.path.splitext(info["file"])[0]
    else:
        nm = last("name", wagons)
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

    folder = os.path.dirname(os.path.abspath(vehicle_file))
    info = read_vehicle(vehicle_file)
    shape_path = os.path.join(folder, info["shape"]) if info.get("shape") else None
    if not shape_path or not os.path.isfile(shape_path):
        # some names differ in case
        # names differ in case, and Open Rails' own .eng files (in an OpenRails folder) use the shape beside them
        wanted = os.path.basename((info.get("shape") or "").replace("\\", "/")).lower()
        shape_path = None
        for place in (folder, os.path.dirname(folder)):
            hits = [f for f in os.listdir(place) if f.lower() == wanted]
            if hits:
                shape_path = os.path.join(place, hits[0])
                folder = place                    # its textures are there too
                break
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
            part_dir = os.path.join(out, model)
            os.makedirs(part_dir, exist_ok=True)
            glb.write(os.path.join(part_dir, model + ".glb"), pos, tris,
                      [(u, 1.0 - v) for u, v in uvs], nrm, model)     # DirectX v down, ours up
            radius = None
            if kind == "wheels":
                zs = [v[2] for v in pos]
                radius = round((max(zs) - min(zs)) / 2, 4)
            parts.append({"part": name, "kind": kind, "model": model, "material": materials[key],
                          "pivot": [round(c, 4) for c in pivot], "truck": truck, "wheel_radius": radius})
    trucks = [p for p in parts if p["kind"] == "truck"]
    xs = sorted({p["pivot"][0] for p in trucks})
    vehicle = {
        "format": "msts", "model_format": "glb", "id": vid, "name": info.get("name"), "kind": info.get("kind"),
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
