"""The roster's model kit (Dec 4, the owner: "make them look almost like real life"): mesh pieces for building
locomotives and cars part by part, procedural weathered textures, and a writer that saves a vehicle the way the game's
content loader reads it (Assets/Content/<id>/vehicle.json, one FBX per part and material, materials beside them).

Vehicle coordinates: metres, x forward (the vehicle's middle between its trucks at x = 0), y left, z up, z = 0 the top
of the rail. Trucks and wheelsets are saved around their own pivots so the game can swing and spin them.
"""
import json
import math
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import make_world as mw  # noqa: E402

import bpy  # noqa: E402

ROOT = mw.ROOT
CONTENT = ROOT / "Assets" / "Content"
TEX = ROOT / "Assets" / "Textures" / "Roster"
IN, FT = 0.0254, 0.3048
STOCK_TYPE = "../../../Materials/IHTypes/IHWind.materialtype"   # snow settles and rain wets the paint (make_world)
PBR_TYPE = "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype"


class Mesh(mw.Mesh):
    """make_world's boxes, prisms and cylinders, and the round and fiddly bits rolling stock is made of."""

    def __init__(self, uv=1.0):
        super().__init__(uv)

    # make_world's section() and cylinder_y have inward sides but outward end caps; cylinder_x is inward all over.
    # Ours all face out (Dec 5: flipping section's caps too left the long hood's back end see-through).
    def _flip_since(self, n, count=None):
        end = len(self.f) if count is None else n + count
        self.f[n:end] = [tuple(reversed(f)) for f in self.f[n:end]]

    def section(self, x0, x1, outline):
        n = len(self.f); super().section(x0, x1, outline); self._flip_since(n, len(outline))

    def cylinder_x(self, *a, **k):
        n = len(self.f); super().cylinder_x(*a, **k); self._flip_since(n)

    def cylinder_y(self, x, z, y0, y1, r, segs=16):
        n = len(self.f); super().cylinder_y(x, z, y0, y1, r, segs); self._flip_since(n, segs)

    def tube(self, pts, r, segs=8, caps=True):
        """A rod or handrail through a list of points."""
        pts = [np.array(p, float) for p in pts]
        rings = []
        for i, p in enumerate(pts):
            d = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)])
            d /= np.linalg.norm(d) + 1e-12
            ref = np.array([0, 0, 1.0]) if abs(d[2]) < 0.9 else np.array([1.0, 0, 0])
            a = np.cross(d, ref); a /= np.linalg.norm(a)
            b = np.cross(d, a)
            rings.append([p + r * (math.cos(2 * math.pi * k / segs) * a + math.sin(2 * math.pi * k / segs) * b) for k in range(segs)])
        for r0, r1 in zip(rings, rings[1:]):
            for k in range(segs):
                k1 = (k + 1) % segs
                self.quad(tuple(r0[k1]), tuple(r1[k1]), tuple(r1[k]), tuple(r0[k]))
        if caps:
            for ring, rev in ((rings[0], False), (rings[-1], True)):
                base = len(self.v)
                for p in ring:
                    self.v.append(tuple(p)); self.u.append((p[0] / self.s, p[2] / self.s))
                idx = list(range(base, base + segs))
                self.f.append(tuple(idx) if rev else tuple(reversed(idx)))

    def revolve_y(self, profile, x=0.0, z=0.0, segs=32):
        """A wheel, hub or axle: an outline of (radius, y) points turned round an axis along y through (x, z)."""
        rings = [[(x + r * math.cos(2 * math.pi * k / segs), y, z + r * math.sin(2 * math.pi * k / segs)) for k in range(segs)]
                 for r, y in profile]
        for r0, r1 in zip(rings, rings[1:]):
            for k in range(segs):
                k1 = (k + 1) % segs
                self.quad(r1[k], r1[k1], r0[k1], r0[k])

    def revolve_x(self, profile, y=0.0, z=0.0, segs=32):
        """A boiler, dome or tank: an outline of (radius, x) points turned round an axis along x through (y, z)."""
        rings = [[(x, y + r * math.cos(2 * math.pi * k / segs), z + r * math.sin(2 * math.pi * k / segs)) for k in range(segs)]
                 for r, x in profile]
        for r0, r1 in zip(rings, rings[1:]):
            for k in range(segs):
                k1 = (k + 1) % segs
                self.quad(r1[k1], r1[k], r0[k], r0[k1])

    def revolve_z(self, profile, x=0.0, y=0.0, segs=24):
        """A stack, dome, bell or horn bell: (radius, z) turned round an upright axis through (x, y)."""
        rings = [[(x + r * math.cos(2 * math.pi * k / segs), y + r * math.sin(2 * math.pi * k / segs), z) for k in range(segs)]
                 for r, z in profile]
        for r0, r1 in zip(rings, rings[1:]):
            for k in range(segs):
                k1 = (k + 1) % segs
                self.quad(r0[k], r0[k1], r1[k1], r1[k])

    def grille_side(self, x0, x1, z0, z1, y, side, bars=None, frame=0.03, depth=0.03, horizontal=True):
        """A grille set into a side: a frame standing proud and closely spaced bars (louvres) across it."""
        out = side * depth
        b = lambda xa, xb, ya, yb, za, zb: self.box(min(xa, xb), max(xa, xb), min(ya, yb), max(ya, yb), za, zb)
        b(x0, x1, y, y + out, z1 - frame, z1); b(x0, x1, y, y + out, z0, z0 + frame)
        b(x0, x0 + frame, y, y + out, z0, z1); b(x1 - frame, x1, y, y + out, z0, z1)
        if horizontal:
            n = bars or max(3, int((z1 - z0) / 0.045))
            for k in range(1, n):
                z = z0 + (z1 - z0) * k / n
                b(x0 + frame, x1 - frame, y, y + out * 0.7, z - 0.008, z + 0.008)
        else:
            n = bars or max(3, int((x1 - x0) / 0.04))
            for k in range(1, n):
                x = x0 + (x1 - x0) * k / n
                b(x - 0.006, x + 0.006, y, y + out * 0.7, z0 + frame, z1 - frame)

    def fan_top(self, x, y, z, r, blades=8, rings=4):
        """A radiator or dynamic brake fan on a roof: its rim, a grid of rings and spokes over the blades."""
        self.revolve_z([(r, z), (r, z + 0.05), (r - 0.04, z + 0.05), (r - 0.04, z + 0.01)], x, y, 36)
        for k in range(1, rings + 1):
            rr = r * k / (rings + 1)
            self.revolve_z([(rr + 0.008, z + 0.045), (rr - 0.008, z + 0.045), (rr - 0.008, z + 0.03), (rr + 0.008, z + 0.03)], x, y, 28)
        for k in range(blades):
            a = 2 * math.pi * k / blades
            self.tube([(x, y, z + 0.04), (x + r * math.cos(a), y + r * math.sin(a), z + 0.04)], 0.008, 4)
        self.revolve_z([(0.12, z - 0.12), (0.12, z + 0.02), (0.0, z + 0.03)], x, y, 16)   # the hub below the guard

    def panel_door(self, x0, x1, z0, z1, y, side, hinges=True):
        """A hood door: a raised plate, its seams, hinges and a latch handle."""
        t = side * 0.006
        b = lambda xa, xb, ya, yb, za, zb: self.box(min(xa, xb), max(xa, xb), min(ya, yb), max(ya, yb), za, zb)
        b(x0 + 0.01, x1 - 0.01, y, y + t, z0 + 0.01, z1 - 0.01)
        if hinges:
            for z in (z0 + 0.12, z1 - 0.12):
                b(x0 + 0.02, x0 + 0.06, y, y + 2 * t, z - 0.05, z + 0.05)
        b(x1 - 0.10, x1 - 0.05, y, y + 3 * t, (z0 + z1) / 2 - 0.08, (z0 + z1) / 2 + 0.08)

    def handrail(self, pts, stanchions, r=0.019):
        """A handrail through pts with stanchions dropping from it (list of (top, foot) point pairs)."""
        self.tube(pts, r, 8)
        for top, foot in stanchions:
            self.tube([top, foot], r * 0.9, 6)


# ---------------------------------------------------------------- textures

def _save(name, arr):
    from PIL import Image
    TEX.mkdir(parents=True, exist_ok=True)
    Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8)).save(TEX / f"{name}.png")


def _noise(size, scale, seed):
    rng = np.random.default_rng(seed)
    out = np.zeros((size, size))
    amp, total = 1.0, 0.0
    s = scale
    while s <= size:
        g = rng.random((s + 1, s + 1))
        xs = np.linspace(0, s, size, endpoint=False)
        i = xs.astype(int); f = xs - i
        f = f * f * (3 - 2 * f)
        a = g[i][:, i] * (1 - f)[None, :] + g[i][:, i + 1] * f[None, :]
        b = g[i + 1][:, i] * (1 - f)[None, :] + g[i + 1][:, i + 1] * f[None, :]
        out += amp * (a * (1 - f)[:, None] + b * f[:, None])
        total += amp
        amp *= 0.5
        s *= 2
    return out / total


def textures():
    """Weathering pictures, tiled over the box-projected UVs (1 picture = 2 m): near white so a material's colour
    sets the paint, with the grime real locomotives and cars carry (streaks running down, soot, dust, chips)."""
    n = 1024
    rng = np.random.default_rng(3)
    base = _noise(n, 4, 1)
    streak = np.repeat(rng.random((1, n)), n, axis=0)               # rain streaks running down the sides
    streak = np.convolve(streak[0], np.ones(9) / 9, mode="same")[None, :].repeat(n, axis=0)
    streak = streak * (0.6 + 0.4 * _noise(n, 8, 2))
    fine = _noise(n, 64, 4)
    chips = (rng.random((n, n)) > 0.9993).astype(float)
    from scipy.ndimage import gaussian_filter, maximum_filter
    chips = gaussian_filter(maximum_filter(chips, 3), 1.0)
    shade = 0.93 - 0.10 * base - 0.10 * np.clip(streak - 0.5, 0, 1) * 2 - 0.04 * fine - 0.35 * np.clip(chips * 3, 0, 1)
    rgb = np.stack([shade * 255, shade * 250, shade * 242], -1)
    _save("paint_weathered", rgb)
    rough = 0.38 + 0.25 * base + 0.2 * np.clip(streak - 0.5, 0, 1) + 0.25 * chips
    _save("paint_weathered_rough", np.repeat((np.clip(rough, 0, 1) * 255)[..., None], 3, -1))
    # dirty steel and black: brake dust, rust bloom, grease
    g = 0.55 + 0.25 * _noise(n, 6, 7) + 0.15 * fine
    rust = np.clip(_noise(n, 16, 9) - 0.55, 0, 1) * 2.2
    rgb = np.stack([g * 255 * (1 + 0.5 * rust), g * 250 * (1 + 0.15 * rust), g * 245 * (1 - 0.2 * rust)], -1)
    _save("grime", rgb)
    _save("grime_rough", np.repeat(((0.6 + 0.3 * _noise(n, 8, 11)) * 255)[..., None], 3, -1))
    # diamond-tread walkway plate
    t = np.zeros((256, 256))
    for cy in range(0, 256, 32):
        for cx in range(0, 256, 32):
            off = 16 if (cy // 32) % 2 else 0
            yy, xx = np.ogrid[:256, :256]
            t += np.exp(-(((xx - (cx + off) % 256) / 9.0) ** 2 + ((yy - cy) / 3.0) ** 2))
    _save("tread_normal_h", np.repeat((np.clip(t, 0, 1) * 255)[..., None], 3, -1))


# ---------------------------------------------------------------- the writer

def finish(obj, bevel=0.006):
    """What makes a built model read as a real, manufactured thing: the pieces welded where they touch, every hard
    edge rounded a few millimetres so it catches the light (nothing real has a perfectly sharp corner), and the faces
    shaded with weighted normals so flat panels stay flat and the round parts look round."""
    import bmesh
    me = obj.data
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0004)
    bm.to_mesh(me)
    bm.free()
    bpy.context.view_layer.objects.active = obj
    if bevel > 0:
        b = obj.modifiers.new("bevel", "BEVEL")
        b.width = bevel
        b.segments = 2
        b.limit_method = "ANGLE"
        b.angle_limit = math.radians(35)
        b.harden_normals = True
        bpy.ops.object.modifier_apply(modifier=b.name)
    for poly in me.polygons:
        poly.use_smooth = True
    try:
        bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
    except Exception:
        pass
    wn = obj.modifiers.new("weighted", "WEIGHTED_NORMAL")
    wn.keep_sharp = True
    try:
        bpy.ops.object.modifier_apply(modifier=wn.name)
    except Exception:
        pass


# how each kind of surface weathers: (grime colour, how much grime gathers in corners, how much dust low down, rain
# streaks, roof soot, rust bloom); linear colours
WEAR = {
    "paint": ((0.060, 0.050, 0.040), 0.65, 0.35, 0.30, 0.45, 0.06),
    "stripe": ((0.070, 0.058, 0.045), 0.65, 0.35, 0.35, 0.40, 0.05),
    "black": ((0.110, 0.090, 0.070), 0.50, 0.55, 0.15, 0.30, 0.10),   # black frames go dusty brown
    "frame": ((0.110, 0.090, 0.070), 0.55, 0.60, 0.15, 0.20, 0.12),
    "steel": ((0.120, 0.070, 0.040), 0.50, 0.40, 0.10, 0.10, 0.30),
    "wheels": ((0.130, 0.070, 0.035), 0.40, 0.70, 0.05, 0.00, 0.45),  # brake dust and rust
    "safety": ((0.090, 0.070, 0.050), 0.60, 0.50, 0.25, 0.20, 0.10),
    "grille": ((0.060, 0.050, 0.040), 0.40, 0.20, 0.10, 0.40, 0.05),
    "rubber": ((0.050, 0.045, 0.040), 0.30, 0.30, 0.00, 0.00, 0.00),
}


def weather(obj, color, kind, size, out_png, samples=24):
    """Bakes a worn base colour for one part: its paint darkened and dirtied by what real ones gather (grime packed
    into every corner and crevice, found by ambient occlusion; dust and road dirt thrown up low down; rain streaks
    running down the sides; soot settled on top; rust bloom), unwrapped onto the part's own UVs."""
    grime, corner, low, streak, soot, rust = WEAR[kind]
    me = obj.data
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    while me.uv_layers:
        me.uv_layers.remove(me.uv_layers[0])
    me.uv_layers.new(name="UVMap")
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.004)
    bpy.ops.object.mode_set(mode="OBJECT")
    img = bpy.data.images.new(obj.name + "_bake", size, size)
    mat = bpy.data.materials.new(obj.name + "_weather")
    mat.use_nodes = True
    nt = mat.node_tree
    N = nt.nodes.new
    L = nt.links.new
    bsdf = nt.nodes["Principled BSDF"]
    ao = N("ShaderNodeAmbientOcclusion"); ao.samples = 16; ao.inputs["Distance"].default_value = 0.35
    tc = N("ShaderNodeTexCoord")
    sep = N("ShaderNodeSeparateXYZ"); L(tc.outputs["Object"], sep.inputs[0])
    geo = N("ShaderNodeNewGeometry")
    nsep = N("ShaderNodeSeparateXYZ"); L(geo.outputs["Normal"], nsep.inputs[0])

    def math_node(op, a, b=None, clamp=True):
        n = N("ShaderNodeMath"); n.operation = op; n.use_clamp = clamp
        for i, x in enumerate((a, b)):
            if x is None:
                continue
            if isinstance(x, (int, float)):
                n.inputs[i].default_value = x
            else:
                L(x, n.inputs[i])
        return n.outputs[0]

    def noise(scale, detail, stretch=(1, 1, 1)):
        mp = N("ShaderNodeMapping"); mp.inputs["Scale"].default_value = stretch
        L(tc.outputs["Object"], mp.inputs["Vector"])
        nz = N("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = scale; nz.inputs["Detail"].default_value = detail
        L(mp.outputs["Vector"], nz.inputs["Vector"])
        return nz.outputs["Fac"]

    occl = math_node("POWER", math_node("SUBTRACT", 1.0, ao.outputs["AO"]), 0.7)                 # crevices
    lowd = math_node("MULTIPLY", math_node("SUBTRACT", 1.0, math_node("DIVIDE", sep.outputs["Z"], 1.6)), 1.0)
    st = math_node("MULTIPLY", math_node("SUBTRACT", noise(3.0, 4, (14, 14, 0.6)), 0.45), 3.0)      # streaks down
    side = math_node("SUBTRACT", 1.0, math_node("ABSOLUTE", nsep.outputs["Z"], None))
    st = math_node("MULTIPLY", st, side)
    top = math_node("MULTIPLY", math_node("SUBTRACT", nsep.outputs["Z"], 0.6), 2.5)
    sootf = math_node("MULTIPLY", top, noise(1.2, 3))
    rustf = math_node("MULTIPLY", math_node("SUBTRACT", noise(9.0, 6), 0.62), 6.0)
    blotch = noise(2.0, 6)
    f = math_node("MULTIPLY", occl, corner)
    f = math_node("ADD", f, math_node("MULTIPLY", lowd, low))
    f = math_node("ADD", f, math_node("MULTIPLY", st, streak))
    f = math_node("ADD", f, math_node("MULTIPLY", math_node("MULTIPLY", blotch, 0.25), 1.0))
    f = math_node("MULTIPLY", f, 0.85)
    mix = N("ShaderNodeMix"); mix.data_type = "RGBA"
    mix.inputs[6].default_value = (*color, 1)
    mix.inputs[7].default_value = (*grime, 1)
    L(f, mix.inputs["Factor"])
    mix2 = N("ShaderNodeMix"); mix2.data_type = "RGBA"
    L(mix.outputs[2], mix2.inputs[6]); mix2.inputs[7].default_value = (0.02, 0.02, 0.02, 1)
    L(math_node("MULTIPLY", sootf, soot), mix2.inputs["Factor"])
    mix3 = N("ShaderNodeMix"); mix3.data_type = "RGBA"
    L(mix2.outputs[2], mix3.inputs[6]); mix3.inputs[7].default_value = (0.20, 0.075, 0.03, 1)
    L(math_node("MULTIPLY", rustf, rust), mix3.inputs["Factor"])
    L(mix3.outputs[2], bsdf.inputs["Base Color"])
    tex = N("ShaderNodeTexImage"); tex.image = img
    nt.nodes.active = tex
    me.materials.clear(); me.materials.append(mat)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"; sc.cycles.samples = samples; sc.cycles.device = "CPU"
    sc.render.bake.use_pass_direct = False; sc.render.bake.use_pass_indirect = False
    sc.render.bake.margin = 4
    bpy.ops.object.bake(type="DIFFUSE", pass_filter={"COLOR"})
    img.filepath_raw = str(out_png); img.file_format = "PNG"; img.save()
    me.materials.clear()
    me.materials.append(bpy.data.materials.new(obj.name))


class Vehicle:
    """One locomotive or car being built: its parts (each a mesh with one material) and its physics numbers."""

    def __init__(self, vid, name, kind, **numbers):
        self.id, self.name, self.kind = vid, name, kind
        self.numbers = numbers
        self.parts = []            # (part, kind, mesh, material, pivot, truck, extra)
        self.materials = {}
        self.bake = True          # bake worn paint and grime into each part (off for quick shape checks)
        self.samples = 24

    def material(self, name, color, rough=0.5, metal=0.0, tex="paint_weathered", stock=True, extra=None):
        values = {"baseColor.color": [*color, 1.0], "roughness.factor": rough, "metallic.factor": metal}
        if tex:
            values["baseColor.textureMap"] = f"../../../Textures/Roster/{tex}.png"
            values["uv.tileU"] = 0.5
            values["uv.tileV"] = 0.5
        values.update(extra or {})
        self.materials[name] = {"materialType": STOCK_TYPE if stock else PBR_TYPE,
                                "materialTypeVersion": 6 if stock else 5, "propertyValues": values}
        return name

    def add(self, part, kind, mesh, material, pivot=(0.0, 0.0, 0.0), truck=None, **extra):
        if mesh is not None and mesh.f:
            self.parts.append((part, kind, mesh, material, pivot, truck, extra))

    def save(self):
        out = CONTENT / self.id
        (out / "materials").mkdir(parents=True, exist_ok=True)
        for name, m in self.materials.items():
            json.dump(m, open(out / "materials" / f"{self.id}_{name}.material", "w"), indent=2)
        parts = []
        count = {}
        baked = {}
        for part, kind, mesh, material, pivot, truck, extra in self.parts:
            k = count.get(part, 0); count[part] = k + 1
            model = f"{self.id}_{part}_{k}"
            bpy.ops.wm.read_factory_settings(use_empty=True)
            obj, nv, nf = mw._mesh_object(model, mesh.v, mesh.f, mesh.u, False, None, model)
            finish(obj, bevel=extra.pop("bevel", 0.006) if "bevel" in extra else (0.0 if material in ("glass", "lamp") else 0.006))
            folder = out / model
            folder.mkdir(parents=True, exist_ok=True)
            mat_name = f"{self.id}_{material}"
            if material in WEAR and self.bake:
                # every copy of the same mesh (the wheelsets) shares one bake
                key = (id(mesh), material)
                if key not in baked:
                    size = 2048 if len(mesh.f) > 4000 else 1024 if len(mesh.f) > 300 else 512
                    if self.kind != "engine":
                        size = min(size, 1024)   # a car's wear at 1024 (about 3/4 in a pixel): 4x quicker to bake on a small machine
                    weather(obj, self.materials[material]["propertyValues"]["baseColor.color"][:3], material, size,
                            folder / f"{model}_color.png", self.samples)
                    m = json.loads(json.dumps(self.materials[material]))
                    m["propertyValues"]["baseColor.color"] = [1.0, 1.0, 1.0, 1.0]
                    m["propertyValues"]["baseColor.textureMap"] = f"../{model}/{model}_color.png"
                    m["propertyValues"].pop("uv.tileU", None); m["propertyValues"].pop("uv.tileV", None)
                    baked[key] = (f"{self.id}_{part}_{k}_worn", m)
                    json.dump(m, open(out / "materials" / f"{baked[key][0]}.material", "w"), indent=2)
                else:
                    # the same unwrap as the first copy (identical meshes unwrap identically)
                    me = obj.data
                    while me.uv_layers:
                        me.uv_layers.remove(me.uv_layers[0])
                    me.uv_layers.new(name="UVMap")
                    bpy.context.view_layer.objects.active = obj
                    bpy.ops.object.mode_set(mode="EDIT"); bpy.ops.mesh.select_all(action="SELECT")
                    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.004)
                    bpy.ops.object.mode_set(mode="OBJECT")
                mat_name = baked[key][0]
            folder.mkdir(parents=True, exist_ok=True)
            bpy.context.view_layer.objects.active = obj
            bpy.ops.export_scene.fbx(filepath=str(folder / f"{model}.fbx"), use_selection=True, object_types={"MESH"},
                                     path_mode="STRIP", axis_forward="-Y", axis_up="Z", apply_scale_options="FBX_SCALE_ALL")
            entry = {"part": part, "kind": kind, "model": model, "material": mat_name,
                     "pivot": [round(float(c), 4) for c in pivot], "truck": truck}
            entry.update(extra)
            parts.append(entry)
        doc = {"format": "fbx", "model_format": "fbx", "id": self.id, "name": self.name, "kind": self.kind,
               "source": "Tools/roster (our own design)"}
        doc.update(self.numbers)
        doc["parts"] = parts
        json.dump(doc, open(out / "vehicle.json", "w"), indent=1)
        print(f"{self.id}: {len(parts)} parts, {sum(len(p[2].f) for p in self.parts)} faces")
