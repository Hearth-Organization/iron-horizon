"""Iron Horizon: preview renders of the mountain test line, made in Blender (Cycles) from the same exported models the
game loads (terrain tiles, tunnels, track panels, placeholder rolling stock), under a real sky. For screenshots until
the game itself runs on the owner's PC.

usage: python3 Tools/render_preview.py OUT_DIR [shot ...]       (bpy, numpy)
shots: yard, horseshoe, portal, climb, summit, mountain (default: all)
"""
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT / "Assets" / "Models"
TEX = ROOT / "Assets" / "Textures"
LINE = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
PTS = np.array(LINE["points"])
TILES = json.load(open(MODELS / "Terrain" / "tiles.json"))
STEP = 20.0
DAWN_ELEVATION = 0.6   # degrees: the sun just up, so the train's lights show
DAWN_AZIMUTH = 70.0


def at(s):
    """Point and forward direction s metres along the line (straight between the 20 m points)."""
    s = float(np.clip(s, 0, (len(PTS) - 1) * STEP - 0.01))
    i = int(s // STEP)
    t = (s - i * STEP) / STEP
    p = PTS[i] + (PTS[i + 1] - PTS[i]) * t
    f = PTS[i + 1] - PTS[i]
    return Vector(p), Vector(f).normalized()


def material(name, color, rough, texture=None, scale=1.0, metal=0.0, bump=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nodes, links = m.node_tree.nodes, m.node_tree.links
    bsdf = nodes["Principled BSDF"]
    bsdf.inputs["Roughness"].default_value = rough
    bsdf.inputs["Metallic"].default_value = metal
    if texture:
        tex = nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(str(TEX / texture))
        coord = nodes.new("ShaderNodeTexCoord")
        mapping = nodes.new("ShaderNodeMapping")
        mapping.inputs["Scale"].default_value = (scale, scale, scale)
        links.new(coord.outputs["UV"], mapping.inputs["Vector"])
        links.new(mapping.outputs["Vector"], tex.inputs["Vector"])
        mix = nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.blend_type = "MULTIPLY"
        mix.inputs["Factor"].default_value = 1.0
        mix.inputs[6].default_value = (*color, 1)
        links.new(tex.outputs["Color"], mix.inputs[7])
        links.new(mix.outputs[2], bsdf.inputs["Base Color"])
    else:
        bsdf.inputs["Base Color"].default_value = (*color, 1)
    if bump:
        noise = nodes.new("ShaderNodeTexNoise")
        noise.inputs["Scale"].default_value = 40.0
        b = nodes.new("ShaderNodeBump")
        b.inputs["Strength"].default_value = bump
        links.new(noise.outputs["Fac"], b.inputs["Height"])
        links.new(b.outputs["Normal"], bsdf.inputs["Normal"])
    return m


def mountain_material():
    m = bpy.data.materials.new("Mountain")
    m.use_nodes = True
    nt = m.node_tree
    nodes, links = nt.nodes, nt.links
    for n in list(nodes):
        nodes.remove(n)
    out = nodes.new("ShaderNodeOutputMaterial")
    coord = nodes.new("ShaderNodeTexCoord")
    # snow: bright, slightly translucent (light goes into it), with wind-blown ripples
    snow = nodes.new("ShaderNodeBsdfPrincipled")
    snow.inputs["Base Color"].default_value = (0.90, 0.93, 0.98, 1)
    snow.inputs["Roughness"].default_value = 0.45
    snow.inputs["Subsurface Weight"].default_value = 0.25
    snow.inputs["Subsurface Radius"].default_value = (0.9, 1.0, 1.2)
    ripples = nodes.new("ShaderNodeTexNoise")
    ripples.inputs["Scale"].default_value = 0.35
    ripples.inputs["Detail"].default_value = 8
    links.new(coord.outputs["Object"], ripples.inputs["Vector"])
    sb = nodes.new("ShaderNodeBump")
    sb.inputs["Strength"].default_value = 0.25
    sb.inputs["Distance"].default_value = 0.6
    links.new(ripples.outputs["Fac"], sb.inputs["Height"])
    links.new(sb.outputs["Normal"], snow.inputs["Normal"])
    # rock: the rock texture by world position, darker, rougher
    rock = nodes.new("ShaderNodeBsdfPrincipled")
    tex = nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(str(TEX / "rock_basecolor.png"))
    tex.projection = "BOX"
    tex.projection_blend = 0.3
    mapping = nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (0.08, 0.08, 0.08)
    links.new(coord.outputs["Object"], mapping.inputs["Vector"])
    links.new(mapping.outputs["Vector"], tex.inputs["Vector"])
    tint = nodes.new("ShaderNodeMix")
    tint.data_type = "RGBA"
    tint.blend_type = "MULTIPLY"
    tint.inputs["Factor"].default_value = 1.0
    tint.inputs[6].default_value = (0.42, 0.41, 0.43, 1)
    links.new(tex.outputs["Color"], tint.inputs[7])
    links.new(tint.outputs[2], rock.inputs["Base Color"])
    rock.inputs["Roughness"].default_value = 0.85
    rb = nodes.new("ShaderNodeBump")
    rb.inputs["Strength"].default_value = 0.5
    links.new(tex.outputs["Color"], rb.inputs["Height"])
    links.new(rb.outputs["Normal"], rock.inputs["Normal"])
    # how steep: snow can't hold on faces steeper than about 40 degrees; a little noise breaks up the edge
    geo = nodes.new("ShaderNodeNewGeometry")
    sep = nodes.new("ShaderNodeSeparateXYZ")
    links.new(geo.outputs["Normal"], sep.inputs["Vector"])
    edge = nodes.new("ShaderNodeTexNoise")
    edge.inputs["Scale"].default_value = 0.05
    links.new(coord.outputs["Object"], edge.inputs["Vector"])
    add = nodes.new("ShaderNodeMath")
    add.operation = "MULTIPLY_ADD"
    links.new(edge.outputs["Fac"], add.inputs[0])
    add.inputs[1].default_value = 0.16
    links.new(sep.outputs["Z"], add.inputs[2])
    ramp = nodes.new("ShaderNodeMapRange")
    ramp.inputs["From Min"].default_value = 0.80
    ramp.inputs["From Max"].default_value = 0.88
    links.new(add.outputs["Value"], ramp.inputs["Value"])
    mix = nodes.new("ShaderNodeMixShader")
    links.new(ramp.outputs["Result"], mix.inputs["Fac"])
    links.new(rock.outputs["BSDF"], mix.inputs[1])
    links.new(snow.outputs["BSDF"], mix.inputs[2])
    links.new(mix.outputs["Shader"], out.inputs["Surface"])
    return m


def scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    import os
    sc.cycles.samples = int(os.environ.get("SAMPLES", "24"))
    sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = (800, 450) if os.environ.get("FAST") else (1600, 900)
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"
    sc.view_settings.exposure = 0.6
    world = bpy.data.worlds.new("Sky")
    sc.world = world
    world.use_nodes = True
    sky = world.node_tree.nodes.new("ShaderNodeTexSky")
    sky.sky_type = "NISHITA" if hasattr(sky, "sky_type") and "NISHITA" in [i.identifier for i in sky.bl_rna.properties["sky_type"].enum_items] else sky.sky_type
    try:
        sky.sun_elevation = math.radians(DAWN_ELEVATION)
        sky.sun_rotation = math.radians(DAWN_AZIMUTH)
        sky.altitude = 600
        sky.air_density = 1.4
        sky.dust_density = 2.0
    except AttributeError:
        pass
    bg = world.node_tree.nodes["Background"]
    bg.inputs["Strength"].default_value = 0.24
    world.node_tree.links.new(sky.outputs["Color"], bg.inputs["Color"])
    sun = bpy.data.lights.new("Sun", "SUN")
    sun.energy = 0.9
    sun.color = (1.0, 0.66, 0.42)   # low dawn sun, warm
    sun.angle = math.radians(0.6)
    so = bpy.data.objects.new("Sun", sun)
    so.rotation_euler = (math.radians(90 - DAWN_ELEVATION), 0, math.radians(DAWN_AZIMUTH + 90))
    sc.collection.objects.link(so)
    mats = {
        "snow": None,
        "rock": None,
        "TrackRails": material("Rails", (0.45, 0.38, 0.32), 0.45, metal=0.9),
        "TrackTies": material("Ties", (0.42, 0.34, 0.27), 0.9, "wood_basecolor.png", 1.0),
        "TrackBallast": material("Ballast", (0.62, 0.6, 0.58), 0.95, "rock_basecolor.png", 1.5, bump=0.5),
        "TunnelLining": material("Lining", (0.55, 0.54, 0.52), 0.9, "concrete_basecolor.png", 0.5),
        "TunnelPortal": material("Portal", (0.7, 0.68, 0.64), 0.85, "concrete_basecolor.png", 0.5),
        "DieselBody": material("Paint", (0.06, 0.20, 0.12), 0.35),
        "DieselStripe": material("Cream", (0.85, 0.80, 0.62), 0.4),
        "DieselGrille": material("Grille", (0.05, 0.055, 0.06), 0.55, metal=0.4),
        "DieselFrame": material("Black", (0.02, 0.02, 0.02), 0.7),
        "DieselGlass": material("Glass", (0.01, 0.015, 0.02), 0.05),
        "StockTruck": material("Truck", (0.03, 0.028, 0.026), 0.8, metal=0.3),
        "BoxcarBody": material("Boxcar", (0.33, 0.11, 0.07), 0.7),
        "HopperBody": material("Hopper", (0.55, 0.56, 0.56), 0.6),
        "SteamBody": material("SteamBlack", (0.018, 0.018, 0.02), 0.32),
        "SteamSmokebox": material("Smokebox", (0.20, 0.20, 0.21), 0.6, metal=0.2),
        "SteamRods": material("Rods", (0.55, 0.55, 0.56), 0.28, metal=0.95),
        "SteamGlass": material("SteamGlass", (0.01, 0.015, 0.02), 0.05),
        "TenderBody": material("Tender", (0.018, 0.018, 0.02), 0.35),
    }
    mats["snow"] = mats["rock"] = mountain_material()
    return sc, mats


def load(path, mat, keep_rotation=False):
    bpy.ops.import_scene.fbx(filepath=str(path))
    objs = list(bpy.context.selected_objects)
    for o in objs:
        if not keep_rotation:
            o.rotation_euler = (0, 0, 0)
        o.data.materials.clear()
        o.data.materials.append(mat)
    return objs


def place_copy(source, location, forward):
    o = source.copy()
    bpy.context.scene.collection.objects.link(o)
    o.location = location
    o.rotation_mode = "QUATERNION"
    o.rotation_quaternion = Vector((1, 0, 0)).rotation_difference(forward)
    return o


def build(sc, mats, centre, radius):
    """Terrain and tunnels within radius of centre (far blocks everywhere), track and a train near the centre."""
    c = np.array(centre[:2])
    for tile in TILES["tiles"]:
        name = tile["name"]
        parts = name.split("_")
        x0 = float(parts[1].replace("m", "-"))
        y0 = float(parts[2].replace("m", "-"))
        size = 480.0 if name.startswith("Near") else 1920.0
        d = np.hypot(*(np.clip(c, [x0, y0], [x0 + size, y0 + size]) - c))
        if name.startswith("Near") and d > radius:
            continue
        if name.startswith("Far") and d > 14000:
            continue
        for kind in ("Snow", "Rock"):
            f = MODELS / "Terrain" / f"{name}_{kind}" / f"{name}_{kind}.fbx"
            if f.exists():
                load(f, mats["snow" if kind == "Snow" else "rock"])
    for f in sorted((MODELS / "Tunnels").glob("*/*.fbx")):
        objs = load(f, mats["TunnelPortal" if "Portal" in f.name else "TunnelLining"])
        for o in objs:
            o.data.update()
    # track panels along the line near the centre
    panel = {}
    for part in ("TrackRails", "TrackTies", "TrackBallast"):
        objs = load(MODELS / "Track" / part / f"{part}.fbx", mats[part])
        panel[part] = objs[0]
        objs[0].hide_render = True
    d = np.hypot(*(PTS[:, :2] - c).T)
    near = np.where(d < min(radius, 1600))[0]
    if len(near):
        lo, hi = near.min() * STEP, near.max() * STEP
        tracks = [lambda s: at(s)[0]]
        spans = [(lo, hi)]
        for sd in LINE.get("sidings", []):
            # the siding beside the main: the same easing out of the points and back in as Track.cpp
            def siding_at(s, sd=sd):
                p, f = at(s)
                left = Vector((-f.y, f.x, 0)).normalized()
                e = min(max((s - sd["from"]) / 80.0, 0), max((sd["to"] - s) / 80.0, 0), 1.0)
                return p + left * (sd["offset"] * e * e * (3 - 2 * e))
            a, b = max(lo, sd["from"]), min(hi, sd["to"])
            if a < b:
                tracks.append(siding_at)
                spans.append((a, b))
        for where, (a, b) in zip(tracks, spans):
            for s in np.arange(a, b, 10.0):
                p, q = where(s), where(s + 10.0)
                for part in panel.values():
                    o = place_copy(part, p, (q - p).normalized())
                    o.hide_render = False
    # block signals: every 2,400 m and a home signal before each siding, on the right of the track
    homes = [sd["from"] - 60.0 for sd in LINE.get("sidings", [])]
    at_list = [x for x in np.arange(2400.0, len(PTS) * STEP - 200, 2400.0) if all(abs(x - h) >= 960 for h in homes)] + homes
    mast = load(MODELS / "Signals" / "SignalMast" / "SignalMast.fbx", material("SignalMast", (0.03, 0.03, 0.03), 0.6, metal=0.3))[0]
    lens = load(MODELS / "Signals" / "SignalLamp" / "SignalLamp.fbx", material("Dark", (0.03, 0.03, 0.035), 0.15))[0]
    mast.hide_render = lens.hide_render = True
    glow = {}
    for name, col in (("G", (0.1, 1.0, 0.45)), ("Y", (1.0, 0.78, 0.1)), ("R", (1.0, 0.08, 0.05))):
        m = bpy.data.materials.new("Lens" + name)
        m.use_nodes = True
        em = m.node_tree.nodes.new("ShaderNodeEmission")
        em.inputs["Color"].default_value = (*col, 1)
        em.inputs["Strength"].default_value = 40.0
        m.node_tree.links.new(em.outputs["Emission"], m.node_tree.nodes["Material Output"].inputs["Surface"])
        glow[name] = m
    for x in at_list:
        p, f = at(x)
        if (Vector((p.x, p.y)) - Vector((c[0], c[1]))).length > 1500:
            continue
        right = Vector((f.y, -f.x, 0)).normalized()
        flat = Vector((f.x, f.y, 0)).normalized()
        base = p + right * 3.4 + Vector((0, 0, -0.2))
        place_copy(mast, base, flat).hide_render = False
        lit = SIGNAL_ASPECT.get(int(x), "G")
        for k, (z, name) in enumerate(((5.82, "G"), (5.52, "Y"), (5.22, "R"))):
            o = place_copy(lens, base + Vector((0, 0, z)), flat)
            o.hide_render = False
            if name == lit:
                o.data = o.data.copy()
                o.data.materials.clear()
                o.data.materials.append(glow[name])
    return panel


SIGNAL_ASPECT = {}


def train(mats, head, power="diesel"):
    """The diesel (or the 4-8-8-4 and tender) and a string of cars, sitting on their trucks along the line."""
    stock = {}
    for name in ("DieselBody", "DieselStripe", "DieselFrame", "DieselGrille", "DieselGlass", "DieselTruck", "BoxcarBody", "HopperBody",
                 "FreightTruck", "SteamBody", "SteamSmokebox", "SteamRods", "SteamGlass", "TenderBody", "TenderTruck"):
        m = mats["StockTruck"] if "Truck" in name else mats[name]
        objs = load(MODELS / "Stock" / name / f"{name}.fbx", m)
        stock[name] = objs[0]
        objs[0].hide_render = True
    lead = [("diesel", 22.6, 14.2)] if power == "diesel" else [("steam", 26.0, 16.0), ("tender", 21.5, 14.0)]
    consist = lead + [(("boxcar" if i % 3 == 2 else "hopper"), 17.4 if i % 3 == 2 else 18.0, 12.3 if i % 3 == 2 else 12.6)
                                         for i in range(14)]
    s = head
    for kind, length, centres in consist:
        s -= length / 2
        a, _ = at(s + centres / 2)
        b, _ = at(s - centres / 2)
        mid, fwd = (a + b) / 2, (a - b).normalized()
        truck = {"diesel": "DieselTruck", "tender": "TenderTruck"}.get(kind, "FreightTruck")
        if kind != "steam":  # the 4-8-8-4's wheels are part of its own model
            for t in (s + centres / 2, s - centres / 2):
                p, f = at(t)
                place_copy(stock[truck], p, f).hide_render = False
        bodies = {"diesel": ["DieselBody", "DieselStripe", "DieselFrame", "DieselGrille", "DieselGlass"],
                  "steam": ["SteamBody", "SteamSmokebox", "SteamRods", "SteamGlass"], "tender": ["TenderBody"],
                  "boxcar": ["BoxcarBody"], "hopper": ["HopperBody"]}[kind]
        for bname in bodies:
            place_copy(stock[bname], mid, fwd).hide_render = False
        if kind == "diesel":
            lights(mid, fwd)
        if kind == "steam":
            lights(mid, fwd, steam=True)
        s -= length / 2


def lights(mid, fwd, steam=False):
    """The diesel's headlight pair on the nose and its ditch lights low on the pilot: real spot lights, ray traced, with a
    glowing lens on each."""
    left = Vector((-fwd.y, fwd.x, 0)).normalized()
    up = fwd.cross(left).normalized()
    nose = mid + fwd * (22.6 / 2 - 0.40)
    glow = bpy.data.materials.new("Lens")
    glow.use_nodes = True
    em = glow.node_tree.nodes.new("ShaderNodeEmission")
    em.inputs["Color"].default_value = (1.0, 0.88, 0.70, 1)
    em.inputs["Strength"].default_value = 60.0
    glow.node_tree.links.new(em.outputs["Emission"], glow.node_tree.nodes["Material Output"].inputs["Surface"])
    if steam:
        nose = mid + fwd * 12.3
    lamps = (("Headlight", 0.0, 4.25, 14000, 18, 2.0),) if steam else (
        ("Headlight L", 0.22, 2.76, 9000, 22, 3.0), ("Headlight R", -0.22, 2.76, 9000, 22, 3.0),
        ("Ditch L", 1.20, 1.26, 4500, 40, 6.0), ("Ditch R", -1.20, 1.26, 4500, 40, 6.0))
    for name, offset, height, power, spread, pitch in lamps:
        light = bpy.data.lights.new(name, "SPOT")
        light.energy = power
        light.color = (1.0, 0.90, 0.74)
        light.spot_size = math.radians(spread)
        light.spot_blend = 0.6
        light.shadow_soft_size = 0.08
        o = bpy.data.objects.new(name, light)
        bpy.context.scene.collection.objects.link(o)
        o.location = nose + left * offset + up * height + fwd * (0.55 if height < 2 else 0.02)
        if steam:
            o.location = nose + up * height
        aim = (fwd * math.cos(math.radians(pitch)) - up * math.sin(math.radians(pitch)))
        o.rotation_mode = "QUATERNION"
        o.rotation_quaternion = aim.to_track_quat("-Z", "Y")
        bpy.ops.mesh.primitive_uv_sphere_add(radius=0.11, location=o.location, segments=12, ring_count=8)
        lens = bpy.context.active_object
        lens.data.materials.append(glow)


def camera(sc, eye, target, lens=32):
    # never inside the ground: lift the eye clear of whatever is under it
    dg = bpy.context.evaluated_depsgraph_get()
    hit, loc, *_ = sc.ray_cast(dg, Vector((eye[0], eye[1], 3000.0)), Vector((0, 0, -1)))
    eye = Vector(eye)
    if hit and loc.z > eye.z - 1.8:
        eye.z = loc.z + 2.5
    cam = bpy.data.cameras.new("Camera")
    cam.lens = lens
    cam.clip_end = 30000
    cam.clip_start = 0.1
    o = bpy.data.objects.new("Camera", cam)
    sc.collection.objects.link(o)
    o.location = Vector(eye)
    o.rotation_mode = "QUATERNION"
    o.rotation_quaternion = (Vector(target) - Vector(eye)).to_track_quat("-Z", "Y")
    sc.camera = o


def side(s, dist, up):
    p, f = at(s)
    left = Vector((-f.y, f.x, 0)).normalized()
    return p + left * dist + Vector((0, 0, up))


SHOTS = {
    # name: (train head m, camera eye, look at, lens, terrain radius)
    "yard": lambda: (700, side(745, -5.5, 1.8), at(690)[0] + Vector((0, 0, 2.6)), 28, 1800),
    "loco": lambda: (720, side(741, -8.5, 2.9), at(711)[0] + Vector((0, 0, 2.3)), 30, 1500),
    "steam": lambda: (722, side(745, -9.5, 3.0), at(712)[0] + Vector((0, 0, 2.8)), 30, 1500),
    "signal": lambda: (2330, side(2368, 2.2, 4.2), at(2405)[0] + Vector((0, 0, 4.6)), 30, 1500),
    "climb": lambda: (3900, side(3960, 22, 9), at(3820)[0] + Vector((0, 0, 3)), 28, 2000),
    "portal": lambda: (4340, at(4150)[0] + Vector((0, 0, 4.2)), at(4300)[0] + Vector((0, 0, 3.5)), 30, 1500),
    "horseshoe": lambda: (6900, at(6740)[0] + Vector((-260, 420, 240)), at(6740)[0], 24, 2200),
    "summit": lambda: (19600, side(19500, 60, 30), at(19700)[0] + Vector((0, 0, 3)), 24, 2400),
    "mountain": lambda: (14500, Vector((-9800, 9400, 1900)), Vector((-2200, 3000, 300)), 30, 6000),
}


if __name__ == "__main__":
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    shots = sys.argv[2:] or list(SHOTS)
    for name in shots:
        head, eye, target, lens, radius = SHOTS[name]()
        sc, mats = scene()
        build(sc, mats, eye, radius)
        train(mats, head, "steam" if name == "steam" else "diesel")
        camera(sc, eye, target, lens)
        sc.render.filepath = str(out / f"{name}.png")
        bpy.ops.render.render(write_still=True)
        print("rendered", name)
