"""Iron Horizon content: dailerob's Union Pacific 4-8-8-4 "Big Boy" (BlendSwap 14538, CC-BY, private build only) as two
imported vehicles with moving parts: up_4014 (the engine) and up_4014_tender.

usage: python3 Tools/ihcontent/import_bigboy_content.py 4-8-8-4.blend OUT_ROOT        (needs bpy, numpy, Pillow)

Uses Tools/import_bigboy.py to clean, turn, scale and split the model, then sorts every piece:
  - wheelsets: round pieces standing on the rail, gathered per axle with everything that turns with them (spokes,
    counterweights, crank pins); they turn by the distance rolled;
  - rods: the long pieces in the rod metal beside the drivers; each engine unit's side gets its crank pin's place
    from its side rods, and every rod on that side rides round with it, staying level;
  - the rest is the body. Each part is written once per material, as import_msts.py writes its parts.
vehicle.json gives the real numbers (UP 4014's fact sheet) and the engine names its tender, so the game runs them
together on our steam physics.
"""
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.dirname(HERE))
import import_bigboy as bb  # noqa: E402

CRANK = 0.406                                # m, half the 32 in piston stroke
RETURN = 0.15                                # m, the return crank's throw (Walschaerts valve gear)


def slug(text):
    import re
    return re.sub(r"[^a-z0-9]+", "_", text.lower()).strip("_")


def bounds(o):
    lo, hi = bb.world_bounds([o])
    return np.array(lo), np.array(hi)


def wheel_axles(objs, whole_sets=False):
    """[(x, z, radius)] from the round pieces that stand on the rail (rail top is z = 0 here). With whole_sets, also
    pieces that are a whole wheelset (both wheels and the axle in one object), as the engine's pilot truck is."""
    found = []
    for o in objs:
        lo, hi = bounds(o)
        size = hi - lo
        c = (lo + hi) / 2
        d = size[2]
        if not 0.6 < d < 1.95:
            continue
        if abs(size[0] - d) > 0.12 * d:
            continue                      # not round seen from the side
        if size[1] > 0.35 and not (whole_sets and size[1] < 1.9 and abs(lo[2]) < 0.03 * d):
            continue                      # not a disc (or, with whole_sets, a wheelset standing right on the rail)
        if abs(lo[2]) > 0.25 * d:
            continue                      # not down by the rail
        found.append((c[0], c[2], d / 2))
    axles = []
    for x, z, r in sorted(found):
        if axles and abs(axles[-1][0] - x) < 0.25:
            if r > axles[-1][2]:
                axles[-1] = (axles[-1][0], z, r)      # the tread, not a smaller disc on the same axle
            continue
        axles.append((x, z, r))
    return axles


def classify(objs, axles, rod_metal):
    """Each object to ('wheels', axle index) | ('rod', side) | ('body', None)."""
    out = {}
    for o in objs:
        lo, hi = bounds(o)
        c = (lo + hi) / 2
        size = hi - lo
        mats = {m.name.lower() for m in o.data.materials if m}
        if mats & rod_metal and size[0] > 1.2 and c[2] < 2.4 and abs(c[1]) > 0.9:
            out[o.name] = ("rod", 1 if c[1] > 0 else -1)
            continue
        hit = None
        for i, (x, z, r) in enumerate(axles):
            if abs(c[0] - x) < 0.5 * r and abs(c[2] - z) < 0.5 * r and size[0] < 2.3 * r and size[2] < 2.3 * r:
                hit = i
                break
        out[o.name] = ("wheels", hit) if hit is not None else ("body", None)
    return out


def cranks(objs, kinds, axles):
    """{side: crank pin offset (x, z) from its axle at rest}, from the side rods (the ones that lie between drivers)."""
    found = {}
    for o in objs:
        kind = kinds[o.name]
        if kind[0] != "rod":
            continue
        lo, hi = bounds(o)
        inside = [a for a in axles if lo[0] - 0.05 <= a[0] <= hi[0] + 0.05]
        if len(inside) < 2:
            continue                      # a main rod reaches forward to the crosshead: not a side rod
        c = (lo + hi) / 2
        mean_x = sum(a[0] for a in inside) / len(inside)
        found.setdefault(kind[1], []).append((c[0] - mean_x, c[2] - inside[0][1], inside[0][2]))
    result = {}
    for side, offs in found.items():
        dx = float(np.median([o[0] for o in offs]))
        dz = float(np.median([o[1] for o in offs]))
        # the rods show which way the pin points; the Big Boy's 32 in stroke makes the crank 16 in (0.41 m) long
        angle = math.atan2(dz, dx) if math.hypot(dx, dz) > 0.02 else 0.0
        result[side] = (CRANK * math.cos(angle), CRANK * math.sin(angle))
    return result


HINGE_CLEAR = 1.1    # m: the front engine unit's parts all start ahead of this (the rear unit's cylinders end at 0.96)


def units_of(axles):
    """{'front': [driver axles ahead of the middle], 'rear': [those behind]}, each sorted rear to front."""
    big = max(a[2] for a in axles)
    drivers = [a for a in axles if a[2] > 0.9 * big]
    return {"front": sorted(a for a in drivers if a[0] > 0), "rear": sorted(a for a in drivers if a[0] < 0)}


def ends(o):
    """The middle of each end of a long piece: ((x, y, z) at its rear end, (x, y, z) at its front end)."""
    import bpy
    ev = o.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = ev.to_mesh()
    pts = np.array([tuple(o.matrix_world @ v.co) for v in mesh.vertices])
    ev.to_mesh_clear()
    lo, hi = pts[:, 0].min(), pts[:, 0].max()
    reach = min(0.15, 0.2 * (hi - lo))
    rear = pts[pts[:, 0] < lo + reach].mean(axis=0)
    front = pts[pts[:, 0] > hi - reach].mean(axis=0)
    return rear, front


def gear_roles(objs, kinds, axles, rod_metal, front_x):
    """Each running-gear piece (in the rod metal, out beside the drivers) to its part record, by where it sits on
    its engine unit: side rods ride their crank pins round; the main rod runs from the main driver's pin to the
    crosshead, which slides with the piston; the eccentric rod runs from the return crank to the expansion link's foot,
    the link rocks, the radius rod and valve rod slide with it. Anything else in the rod metal (guide bars, pins)
    stays put. Cranks are found per engine unit and side, as the two units are quartered on their own."""
    units = units_of(axles)
    roles = {}
    for o in objs:
        mats = {m.name.lower() for m in o.data.materials if m}
        if not mats & rod_metal:
            continue
        lo, hi = bounds(o)
        c, size = (lo + hi) / 2, hi - lo
        if abs(c[1]) < 0.9 or hi[2] > 2.4:
            continue
        unit = "front" if c[0] > front_x else "rear"
        A = units[unit]
        if len(A) < 4:
            continue
        L, h = size[0], size[2]
        if L > 5:
            role = "side" if abs(lo[0] - A[0][0]) < 0.75 and abs(hi[0] - A[-1][0]) < 0.75 else "static"
        elif 3.4 < L < 4.6 and abs(lo[0] - A[1][0]) < 0.9:
            role = "main"
        elif 1.9 < L < 2.4 and h > 0.8 and abs(lo[0] - A[1][0]) < 0.5:
            role = "eccentric"
        elif 2.2 < L < 3.3 and lo[2] > 0.95:
            role = "radius"
        elif 2.3 < L < 3.3 and lo[2] < 0.7:
            role = "crosshead"
        elif L < 0.5 and h > 0.8:
            role = "link"
        elif 0.6 < L < 1.0 and h < 0.15:
            role = "valve"
        else:
            role = "static"
        roles[o.name] = (unit, 1 if c[1] > 0 else -1, role)
    # each unit and side's crank, from its side rods' places against all four of the unit's axles
    crank = {}
    for o in objs:
        if roles.get(o.name, (0, 0, ""))[2] != "side":
            continue
        unit, side, _ = roles[o.name]
        A = units[unit]
        lo, hi = bounds(o)
        c = (lo + hi) / 2
        dx, dz = c[0] - sum(a[0] for a in A) / len(A), c[2] - A[0][1]
        angle = math.atan2(dz, dx) if math.hypot(dx, dz) > 0.02 else 0.0
        crank.setdefault((unit, side), []).append(angle)
    crank = {k: (CRANK * math.cos(float(np.median(v))), CRANK * math.sin(float(np.median(v)))) for k, v in crank.items()}
    # the main rods and eccentric rods, which the other moving pieces follow
    follow = {}
    for o in objs:
        unit, side, role = roles.get(o.name, (0, 0, ""))
        if role not in ("main", "eccentric") or (unit, side) not in crank:
            continue
        A = units[unit]
        rear, front = ends(o)
        axle = np.array([A[1][0], rear[1], A[1][1]])
        main = crank[(unit, side)]
        # the return crank sits a quarter turn from the main crank; its throw (0.15 m) gives the link a fair swing.
        # The model's own rod end is too close to the axle to read it from.
        pin = main if role == "main" else (-main[1] * RETURN / CRANK, main[0] * RETURN / CRANK)
        follow[(unit, side, role)] = {"axle": axle.tolist(), "crank": [pin[0], 0.0, pin[1]],
                                      "guide": [float(front[0]), float(rear[1]), float(front[2])]}
    records = {}
    for o in objs:
        if o.name not in roles:
            continue
        unit, side, role = roles[o.name]
        r = units[unit][1][2]
        base = {"kind": "rod", "pivot": [0.0, 0.0, 0.0], "wheel_radius": r, "truck": "front" if unit == "front" else None}
        lo, hi = bounds(o)
        if role == "side" and (unit, side) in crank:
            dx, dz = crank[(unit, side)]
            rec = dict(base, crank=[dx, 0.0, dz])
        elif role in ("main", "crosshead") and (unit, side, "main") in follow:
            rec = dict(base, **follow[(unit, side, "main")], motion="link" if role == "main" else "slide", gain=1.0)
        elif role == "eccentric" and (unit, side, "eccentric") in follow:
            rec = dict(base, **follow[(unit, side, "eccentric")], motion="link", gain=1.0)
        elif role == "link" and (unit, side, "eccentric") in follow:
            rec = dict(base, **follow[(unit, side, "eccentric")], motion="rock", gain=1.0,
                       centre=[float((lo[0] + hi[0]) / 2), float((lo[1] + hi[1]) / 2), float((lo[2] + hi[2]) / 2)])
        elif role in ("radius", "valve") and (unit, side, "eccentric") in follow:
            rec = dict(base, **follow[(unit, side, "eccentric")], motion="slide", gain=0.5)
        else:
            rec = {"kind": "body", "pivot": [0.0, 0.0, 0.0], "truck": base["truck"]}
            role = "static"
        records[o.name] = ("gear_%s_%s_%s_%s" % (unit, "left" if side > 0 else "right", role, slug(o.name)), rec)
    return records, crank


def gather(objs, kinds, axles, crank_of, gear=None, front_x=None):
    """{part name: {material: (positions, uvs, triangles)}} plus each part's record."""
    import bpy
    depsgraph = bpy.context.evaluated_depsgraph_get()
    parts, records = {}, {}
    for o in objs:
        kind, ref = kinds[o.name]
        lo, hi = bounds(o)
        on_front = front_x is not None and lo[0] > HINGE_CLEAR and hi[2] < 2.45
        if gear is not None and o.name in gear:
            name, rec = gear[o.name]
            records[name] = rec
        elif kind == "wheels":
            name = "driver_%d" % ref
            x, z, r = axles[ref]
            records[name] = {"kind": "wheels", "pivot": [x, 0.0, z], "wheel_radius": r,
                             "truck": "front" if front_x is not None and x > HINGE_CLEAR else None}
        elif on_front:
            name = "front_unit"
            records[name] = {"kind": "body", "pivot": [0.0, 0.0, 0.0], "truck": "front"}
        elif kind == "rod":
            name = "rods_%s" % ("left" if ref > 0 else "right")
            dx, dz = crank_of.get(ref, (CRANK, 0.0))
            r = max(a[2] for a in axles) if axles else 0.85   # rods go round with the drivers, the biggest wheels
            records[name] = {"kind": "rod", "pivot": [0.0, 0.0, 0.0], "wheel_radius": r, "crank": [dx, 0.0, dz]}
        else:
            name = "body"
            records[name] = {"kind": "body", "pivot": [0.0, 0.0, 0.0]}
        pivot = np.array(records[name]["pivot"])
        ev = o.evaluated_get(depsgraph)
        mesh = ev.to_mesh()
        m = o.matrix_world
        verts = np.array([tuple(m @ v.co) for v in mesh.vertices]) - pivot
        uvl = mesh.uv_layers.active.data if mesh.uv_layers.active else None
        for poly in mesh.polygons:
            mat = o.material_slots[poly.material_index].material if poly.material_index < len(o.material_slots) else None
            key = mat.name if mat else "plain"
            pos, uvs, tris = parts.setdefault(name, {}).setdefault(key, ([], [], []))
            base = len(pos)
            for k, li in enumerate(poly.loop_indices):
                pos.append(verts[mesh.loops[li].vertex_index])
                uvs.append(tuple(uvl[li].uv) if uvl else (0.0, 0.0))
            tris.append(tuple(range(base, base + len(poly.loop_indices))))
        ev.to_mesh_clear()
    return parts, records


def paint(src, dst):
    """The model's painted maps are masks: white where the black paint shows, dark for the lettering, numbers and
    grime that its Cycles materials laid on in silver. Bakes that into the colour the engine's material can use."""
    from PIL import Image
    with Image.open(src) as im:
        mask = np.asarray(im.convert("L"), dtype=np.float32) / 255.0
    black, silver = 0.03, 0.85
    value = black + (1.0 - mask) * (silver - black)
    out = Image.fromarray(np.clip(value * 255.0, 0, 255).astype(np.uint8), "L").convert("RGB")
    if max(out.size) > 2048:
        out = out.resize((2048, 2048), Image.LANCZOS)
    out.save(dst)


def write_material(out, vid, name, tex_dir):
    look = bb.LOOKS.get(name.lower(), ((0.2, 0.2, 0.2), 0.3, 0.6, None, 1.0))
    colour, metal, rough, image, alpha = look
    values = {"baseColor.color": list(colour) + [1.0], "metallic.factor": metal, "roughness.factor": rough}
    if image:
        src = os.path.join(tex_dir, image + ".png")
        if os.path.isfile(src):
            paint(src, os.path.join(out, slug(image) + ".png"))
            values["baseColor.textureMap"] = "../" + slug(image) + ".png"
    if alpha < 0.95:
        values.update({"opacity.mode": "Blended", "opacity.factor": max(0.15, alpha), "general.doubleSided": True})
    mat = "%s_%s" % (vid, slug(name) or "plain")
    os.makedirs(os.path.join(out, "materials"), exist_ok=True)
    with open(os.path.join(out, "materials", mat + ".material"), "w") as f:
        json.dump({"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
                   "materialTypeVersion": 5, "propertyValues": values}, f, indent=4)
    return mat


def export(out_root, vid, parts, records, tex_dir):
    import bpy
    out = os.path.join(out_root, vid)
    os.makedirs(out, exist_ok=True)
    listed = []
    mats = {}
    for name, groups in sorted(parts.items()):
        for n, (mname, (pos, uvs, tris)) in enumerate(sorted(groups.items())):
            if not tris:
                continue
            if mname not in mats:
                mats[mname] = write_material(out, vid, mname, tex_dir)
            model = "%s_%s_%d" % (vid, name, n)
            mesh = bpy.data.meshes.new(model)
            mesh.from_pydata([tuple(map(float, v)) for v in pos], [], tris)
            layer = mesh.uv_layers.new(name="UVMap")
            for li, loop in enumerate(mesh.loops):
                layer.data[li].uv = uvs[loop.vertex_index]
            mesh.update()
            obj = bpy.data.objects.new(model, mesh)
            bpy.context.scene.collection.objects.link(obj)
            bpy.ops.object.select_all(action="DESELECT")
            obj.select_set(True)
            bpy.context.view_layer.objects.active = obj
            if hasattr(bpy.ops.object, "shade_smooth_by_angle"):
                bpy.ops.object.shade_smooth_by_angle()
            obj.rotation_euler[2] = math.pi              # as make_world.py: the engine reads these turned half round
            folder = os.path.join(out, model)
            os.makedirs(folder, exist_ok=True)
            bpy.ops.export_scene.fbx(filepath=os.path.join(folder, model + ".fbx"), use_selection=True,
                                     object_types={"MESH"}, path_mode="STRIP", axis_forward="-Y", axis_up="Z",
                                     apply_scale_options="FBX_SCALE_ALL")
            bpy.data.objects.remove(obj)
            bpy.data.meshes.remove(mesh)
            rec = dict(records[name])
            extra = {k: [round(float(c), 4) for c in rec[k]] for k in ("crank", "axle", "guide", "centre") if k in rec}
            if "motion" in rec:
                extra.update(motion=rec["motion"], gain=round(float(rec.get("gain", 1.0)), 3))
            listed.append({"part": name, "kind": rec["kind"], "model": model, "material": mats[mname],
                           "pivot": [round(float(c), 4) for c in rec["pivot"]], "truck": rec.get("truck"),
                           "wheel_radius": round(float(rec["wheel_radius"]), 4) if rec.get("wheel_radius") else None,
                           **extra})
    return listed


def centre_on(objs):
    """Moves the objects so the middle of their length is x = 0 and gives back their real length."""
    import mathutils
    lo, hi = bb.world_bounds(objs)
    cx, cy = (lo.x + hi.x) / 2, (lo.y + hi.y) / 2
    for o in objs:
        o.matrix_world = mathutils.Matrix.Translation((-cx, -cy, 0.0)) @ o.matrix_world
    return hi.x - lo.x


def main(blend, out_root):
    import bpy
    import mathutils
    engine, tender, rail_top, tex_dir = bb.prepare(blend, os.path.join(out_root, "_bigboy_work"))
    for o in engine + tender:
        o.matrix_world = mathutils.Matrix.Translation((0.0, 0.0, -rail_top)) @ o.matrix_world
    bpy.context.view_layer.update()
    rod_metal = {"connecting rod"}
    results = {}
    for vid, objs in (("up_4014", engine), ("up_4014_tender", tender)):
        model_length = centre_on(objs)
        bpy.context.view_layer.update()
        engine = vid == "up_4014"
        axles = wheel_axles(objs, whole_sets=engine)
        kinds = classify(objs, axles, rod_metal if engine else set())
        # stand it on the rail by its wheels' treads (the model's lowest point may be something else)
        wheel_objs = [o for o in objs if kinds[o.name][0] == "wheels"]
        if wheel_objs:
            bottom = min(float(bounds(o)[0][2]) for o in wheel_objs)
            for o in objs:
                o.matrix_world = mathutils.Matrix.Translation((0.0, 0.0, -bottom)) @ o.matrix_world
            bpy.context.view_layer.update()
            axles = wheel_axles(objs, whole_sets=engine)
            kinds = classify(objs, axles, rod_metal if engine else set())
        crank_of = cranks(objs, kinds, axles)
        gear, front_x, pivots = None, None, None
        if engine:
            units = units_of(axles)
            front_x = (units["rear"][-1][0] + units["front"][0][0]) / 2
            pivots = {"front": round(float(np.mean([a[0] for a in units["front"]])), 3),
                      "rear": round(float(np.mean([a[0] for a in units["rear"]])), 3)}
            gear, unit_cranks = gear_roles(objs, kinds, axles, rod_metal, front_x)
            from collections import Counter
            print("GEAR", Counter(n.split("_")[1] + " " + n.split("_")[3] for n, _ in gear.values()), "cranks", unit_cranks,
                  "pivots", pivots, flush=True)
        print("VEHICLE", vid, "model length %.2f" % model_length, "axles", len(axles),
              "rods", sum(1 for k in kinds.values() if k[0] == "rod"), "cranks", crank_of, flush=True)
        parts, records = gather(objs, kinds, axles, crank_of, gear, front_x)
        results[vid] = (export(out_root, vid, parts, records, tex_dir), model_length, axles, pivots)
    engine_parts, engine_len, engine_axles, engine_pivots = results["up_4014"]
    tender_parts, tender_len, tender_axles, _ = results["up_4014_tender"]
    big = max(a[2] for a in engine_axles) if engine_axles else 0.86
    drivers = [a for a in engine_axles if a[2] > 0.9 * big]
    common = {"format": "blend", "source": "4-8-8-4.blend (BlendSwap 14538, dailerob, CC-BY)", "width": 3.35, "height": 4.9}
    engine_json = dict(common, id="up_4014", name="UNION PACIFIC 4014 BIG BOY", kind="engine", engine_type="steam",
                       tender="up_4014_tender", length=round(engine_len, 3), mass=345000.0,
                       wheel_radius=round(drivers[0][2], 4) if drivers else 0.86, max_power=4.7e6, max_force=600000.0,
                       truck_centres=round(max(a[0] for a in drivers) - min(a[0] for a in drivers), 3) if drivers else 16.0,
                       model_length=round(engine_len, 3), pivots=engine_pivots, parts=engine_parts)
    tender_json = dict(common, id="up_4014_tender", name="UNION PACIFIC 4014 TENDER", kind="tender",
                       length=round(tender_len, 3), mass=154000.0, wheel_radius=0.46,
                       truck_centres=round(max(a[0] for a in tender_axles) - min(a[0] for a in tender_axles), 3) if tender_axles else 14.0,
                       model_length=round(tender_len, 3), parts=tender_parts)
    def plain(v):
        if isinstance(v, dict):
            return {k: plain(x) for k, x in v.items()}
        if isinstance(v, (list, tuple)):
            return [plain(x) for x in v]
        return float(v) if isinstance(v, (np.floating, np.integer)) else v
    for doc in (engine_json, tender_json):
        doc = plain(doc)
        with open(os.path.join(out_root, doc["id"], "vehicle.json"), "w") as f:
            json.dump(doc, f, indent=2)
    print("DONE", len(engine_parts), "engine parts", len(tender_parts), "tender parts")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
