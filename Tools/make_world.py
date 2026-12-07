"""Iron Horizon: the first test line's models, made in Blender's Python (bpy), like Noclip Protocol's level tools.

  Assets/Models/Track/      TrackRails, TrackTies, TrackBallast: one 10 m panel each, laid end to end by the game
                            (TestLineComponent) along the line, bent to follow the curve piece by piece.
  Assets/Models/Terrain/    Terrain_<i>_<j>_Snow / _Rock: the snowy mountain in 480 m tiles (8 m detail near the
                            line, 40 m far off): the track's formation, rock cuts and embankments beside it, rock
                            spurs, peaks along the crest, valleys either side; bare rock where it's too steep for snow.
  Assets/Models/Tunnels/    Tunnel<n>_Lining and Tunnel<n>_PortalA/B, wherever rock stands 14 m over the rails.
  Assets/Models/Stock/      Placeholder rolling stock until Hearth Forge makes the real ones: the six-axle diesel's
                            body (paint, black, glass), its trucks, a boxcar, a covered hopper, a freight truck.
  Assets/Materials/         One material for each.

Every model is built in game coordinates (metres, x along the track, z up, z = 0 at the top of the rail) and turned
half way round before export, because Hearth Engine's import turns models half way round (as Noclip's make_houses.py).

usage: python3 Tools/make_world.py         (bpy, numpy)
The line comes from Tools/make_line.py (Assets/Lines/mountain.json).
"""
import json
import math
import random
import sys
from pathlib import Path

import bpy
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT / "Assets" / "Models"
MATERIALS = ROOT / "Assets" / "Materials"
GAUGE = 1.435
RAIL_HEAD = 0.074
RAIL_CENTRE = GAUGE / 2 + RAIL_HEAD / 2
PANEL = 10.0
STEP_M = 20.0


# ---------------------------------------------------------------- the line (Tools/make_line.py makes it)

def line_points():
    return np.array(json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))["points"])


def line_terrain_z(count):
    """The line's heights as first laid out (before any raising above the floods), or None."""
    data = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    tp = data.get("terrain_points")
    return np.array(tp)[:, 2] if tp is not None and len(tp) == count else None


def spur_points():
    """The dead-end tracks off the main (the engine terminal lead), each an array of (x, y, z) every 2 m."""
    data = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    return [np.array(s["points"]) for s in data.get("spurs", []) + data.get("transit", [])]


# ---------------------------------------------------------------- export helpers

def material(name, base, color=(1, 1, 1), rough=0.8, metal=0.0, normal=None, tile=1.0, extra=None,
             material_type="@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype", version=5):
    MATERIALS.mkdir(parents=True, exist_ok=True)
    values = {"baseColor.color": [*color, 1.0], "roughness.factor": rough, "metallic.factor": metal}
    if base:
        values["baseColor.textureMap"] = f"../Textures/{base}"
    if normal:
        values["normal.textureMap"] = f"../Textures/{normal}"
    if tile != 1.0:
        values["uv.tileU"] = tile
        values["uv.tileV"] = tile
    values.update(extra or {})
    json.dump({"materialType": material_type, "materialTypeVersion": version, "propertyValues": values},
              open(MATERIALS / f"{name}.material", "w"), indent=4)


def _mesh_object(name, verts, faces, uvs, smooth, normals, material_name):
    # Keep only the vertices these faces use.
    used = sorted({i for f in faces for i in f})
    if len(used) < len(verts):
        remap = {old: new for new, old in enumerate(used)}
        verts = [verts[i] for i in used]
        uvs = [uvs[i] for i in used]
        if normals is not None:
            normals = [normals[i] for i in used]
        faces = [tuple(remap[i] for i in f) for f in faces]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(map(float, v)) for v in verts], [], faces)
    mesh.update()
    layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            layer.data[li].uv = uvs[mesh.loops[li].vertex_index]
    if smooth:
        mesh.shade_smooth()
    if normals is not None:
        # the same surface direction at every point whichever piece it's in, so shading flows across the joins
        mesh.normals_split_custom_set_from_vertices([tuple(map(float, n)) for n in normals])
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    if material_name not in bpy.data.materials:
        bpy.data.materials.new(material_name)
    obj.data.materials.append(bpy.data.materials[material_name])
    obj.select_set(True)
    obj.rotation_euler[2] = math.pi
    return obj, len(verts), len(faces)


def export(folder, name, verts, faces, uvs, smooth=False, normals=None, lods=()):
    """One model: the mesh, and any lower-detail versions (`lods`: (verts, faces, uvs, normals) each) as name_lod1,
    name_lod2..., which the engine's model import takes as the model's levels of detail."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    obj, nv, nf = _mesh_object(name, verts, faces, uvs, smooth, normals, name)
    for k, (lv, lf, lu, ln) in enumerate(lods, 1):
        _mesh_object(f"{name}_lod{k}", lv, lf, lu, smooth, ln, name)
    out = MODELS / folder / name
    out.mkdir(parents=True, exist_ok=True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(filepath=str(out / f"{name}.fbx"), use_selection=True, object_types={"MESH"},
                             path_mode="STRIP", axis_forward="-Y", axis_up="Z", apply_scale_options="FBX_SCALE_ALL")
    print(f"{folder}/{name}: {nv} vertices, {nf} faces" + (f", {len(lods)} lower levels" if lods else ""))


class Mesh:
    """Boxes, prisms and cylinders gathered into one mesh, with box-projected UVs in metres."""

    def __init__(self, uv_scale=1.0):
        self.v, self.f, self.u = [], [], []
        self.s = uv_scale

    def quad(self, a, b, c, d):
        n = len(self.v)
        pts = [np.array(p, float) for p in (a, b, c, d)]
        normal = np.cross(pts[1] - pts[0], pts[2] - pts[0])
        axis = int(np.argmax(np.abs(normal)))
        keep = [i for i in range(3) if i != axis]
        for p in pts:
            self.v.append(tuple(p))
            self.u.append((p[keep[0]] / self.s, p[keep[1]] / self.s))
        self.f.append((n, n + 1, n + 2, n + 3))

    def box(self, x0, x1, y0, y1, z0, z1):
        q = self.quad
        q((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1))  # top
        q((x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0))  # bottom
        q((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1))
        q((x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1))
        q((x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1))
        q((x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1))

    def section(self, x0, x1, outline):
        """A prism along x through a closed outline of (y, z) points, counter-clockwise seen from +x."""
        n = len(outline)
        for i in range(n):
            (ya, za), (yb, zb) = outline[i], outline[(i + 1) % n]
            self.quad((x0, ya, za), (x1, ya, za), (x1, yb, zb), (x0, yb, zb))
        # end caps as fans
        for x, rev in ((x0, True), (x1, False)):
            base = len(self.v)
            for y, z in outline:
                self.v.append((x, y, z))
                self.u.append((y / self.s, z / self.s))
            idx = list(range(base, base + n))
            self.f.append(tuple(reversed(idx)) if rev else tuple(idx))

    def section_y(self, y0, y1, outline):
        """A prism across the track through a closed outline of (x, z) points, counter-clockwise seen from -y."""
        n = len(outline)
        for i in range(n):
            (xa, za), (xb, zb) = outline[i], outline[(i + 1) % n]
            self.quad((xa, y1, za), (xb, y1, zb), (xb, y0, zb), (xa, y0, za))
        for y, rev in ((y0, False), (y1, True)):
            base = len(self.v)
            for x, z in outline:
                self.v.append((x, y, z))
                self.u.append((x / self.s, z / self.s))
            idx = list(range(base, base + n))
            self.f.append(tuple(reversed(idx)) if rev else tuple(idx))

    def cylinder_z(self, x, y, z0, z1, r, segs=20):
        """A fan or a stack: a cylinder standing up."""
        ring = [(x + r * math.cos(2 * math.pi * i / segs), y + r * math.sin(2 * math.pi * i / segs)) for i in range(segs)]
        for i in range(segs):
            (xa, ya), (xb, yb) = ring[i], ring[(i + 1) % segs]
            self.quad((xa, ya, z0), (xb, yb, z0), (xb, yb, z1), (xa, ya, z1))
        for z, rev in ((z1, False), (z0, True)):
            base = len(self.v)
            for xa, ya in ring:
                self.v.append((xa, ya, z))
                self.u.append((xa / self.s, ya / self.s))
            idx = list(range(base, base + segs))
            self.f.append(tuple(reversed(idx)) if rev else tuple(idx))

    def cylinder_x(self, y, z, x0, x1, r, segs=28):
        """A boiler or a cylinder: lying along the track."""
        ring = [(y + r * math.cos(2 * math.pi * i / segs), z + r * math.sin(2 * math.pi * i / segs)) for i in range(segs)]
        for i in range(segs):
            (ya, za), (yb, zb) = ring[i], ring[(i + 1) % segs]
            self.quad((x0, ya, za), (x1, ya, za), (x1, yb, zb), (x0, yb, zb))
        for x, rev in ((x1, False), (x0, True)):
            base = len(self.v)
            for ya, za in ring:
                self.v.append((x, ya, za))
                self.u.append((ya / self.s, za / self.s))
            idx = list(range(base, base + segs))
            self.f.append(tuple(idx) if rev else tuple(reversed(idx)))

    def cylinder_y(self, x, z, y0, y1, r, segs=16):
        """A wheel or axle: a cylinder across the track."""
        ring = [(x + r * math.cos(2 * math.pi * i / segs), z + r * math.sin(2 * math.pi * i / segs)) for i in range(segs)]
        for i in range(segs):
            (xa, za), (xb, zb) = ring[i], ring[(i + 1) % segs]
            self.quad((xa, y0, za), (xb, y0, zb), (xb, y1, zb), (xa, y1, za))
        for y, rev in ((y0, False), (y1, True)):
            base = len(self.v)
            for xa, za in ring:
                self.v.append((xa, y, za))
                self.u.append((xa / self.s, za / self.s))
            idx = list(range(base, base + segs))
            self.f.append(tuple(reversed(idx)) if rev else tuple(idx))

    def save(self, folder, name, smooth=False):
        export(folder, name, self.v, self.f, self.u, smooth)


# ---------------------------------------------------------------- the track panel

def track(PANEL=10.0, suffix=""):
    rng = random.Random(7)
    # Rails: a 136 lb-style section (185 mm tall): head, web, base. The top of the rail is z = 0.
    rails = Mesh(0.5)
    for side in (-1, 1):
        c = side * RAIL_CENTRE
        outline = [(-0.076, -0.185), (0.076, -0.185), (0.076, -0.170), (0.009, -0.150), (0.009, -0.045),
                   (0.037, -0.040), (0.037, -0.004), (0.030, 0.0), (-0.030, 0.0), (-0.037, -0.004),
                   (-0.037, -0.040), (-0.009, -0.045), (-0.009, -0.150), (-0.076, -0.170)]
        rails.section(0.0, PANEL, [(c + y, z) for y, z in outline])
    rails.save("Track", "TrackRails" + suffix, smooth=False)

    # Ties: 8 ft 6 in by 9 in by 7 in, at 19.5 in, each a little off true like real track, with tie plates.
    ties = Mesh(1.0)
    spacing = 0.495
    count = int(PANEL / spacing)
    for i in range(count):
        x = (i + 0.5) * PANEL / count + rng.uniform(-0.02, 0.02)
        skew = rng.uniform(-0.015, 0.015)
        top = -0.185 - 0.016
        ties.box(x - 0.115 + skew, x + 0.115 + skew, -1.295, 1.295, top - 0.178 + rng.uniform(-0.01, 0.005), top)
        for side in (-1, 1):
            c = side * RAIL_CENTRE
            ties.box(x - 0.09, x + 0.09, c - 0.18, c + 0.18, top, top + 0.016)  # tie plate
    ties.save("Track", "TrackTies" + suffix)

    # Ballast: crushed rock, a shoulder each side, filled to just below the tie tops, a little uneven.
    ballast = Mesh(1.0)
    top = -0.185 - 0.016 - 0.03
    toe = top - 0.178 - 0.30
    steps = 10
    # with a skirt each side reaching 1.2 m down past the toe, into the ground (the ground under the track sits lower
    # than the toe, Mountain.ground), so no gap shows under the ballast's edge
    profile = [(-4.4, toe - 1.2), (-3.3, toe), (-1.9, top - 0.05), (-1.3, top), (1.3, top), (1.9, top - 0.05),
               (3.3, toe), (4.4, toe - 1.2)]
    for k in range(steps):
        x0, x1 = PANEL * k / steps, PANEL * (k + 1) / steps
        for (ya, za), (yb, zb) in zip(profile, profile[1:]):
            j = lambda: rng.uniform(-0.01, 0.01)
            # wound to face up (it faced down before, Dec 2, so the ballast was culled and never seen from above)
            ballast.quad((x0, ya, za + (0 if abs(ya) > 3 else j())), (x1, ya, za), (x1, yb, zb), (x0, yb, zb))
    ballast.save("Track", "TrackBallast" + suffix)


# ---------------------------------------------------------------- the mountain

FORMATION_DROP = 0.185 + 0.016 + 0.03 + 0.178 + 0.30  # top of rail down to the foot of the ballast
TUNNEL_COVER = 14.0      # rock this far above the rails, over at least MIN_TUNNEL, makes a tunnel
MIN_TUNNEL = 60.0
CROWN = 7.2              # tunnel crown above the top of rail
PORTAL_HEIGHT = 13.0     # a headwall's top above the top of rail
PORTAL_THICK = 2.4       # a headwall's thickness, its middle at the mouth
PORTAL_WIDTH = 9.0       # a headwall's half width
HALF_WIDTH = 2.9


def value_noise(x, y, seed, scale):
    """Gradient (Perlin) noise, about -1..1, turned to a different angle for each seed so layers never line up."""
    rng = np.random.default_rng(seed)
    angle = rng.uniform(0, 2 * np.pi)
    ca, sa = np.cos(angle), np.sin(angle)
    gx = (x * ca - y * sa) / scale + rng.uniform(0, 256)
    gy = (x * sa + y * ca) / scale + rng.uniform(0, 256)
    perm = rng.permutation(256)
    perm = np.concatenate([perm, perm])
    theta = rng.uniform(0, 2 * np.pi, 256)
    grads = np.stack([np.cos(theta), np.sin(theta)], 1)
    x0, y0 = np.floor(gx).astype(int), np.floor(gy).astype(int)
    fx, fy = gx - x0, gy - y0
    x0 %= 256
    y0 %= 256

    def dot(ix, iy, dx, dy):
        g = grads[perm[perm[ix] + iy]]
        return g[..., 0] * dx + g[..., 1] * dy

    u = fx * fx * fx * (fx * (fx * 6 - 15) + 10)
    v = fy * fy * fy * (fy * (fy * 6 - 15) + 10)
    n00 = dot(x0, y0, fx, fy)
    n10 = dot((x0 + 1) % 256, y0, fx - 1, fy)
    n01 = dot(x0, (y0 + 1) % 256, fx, fy - 1)
    n11 = dot((x0 + 1) % 256, (y0 + 1) % 256, fx - 1, fy - 1)
    return ((n00 + (n10 - n00) * u) * (1 - v) + (n01 + (n11 - n01) * u) * v) * 1.41


class Mountain:
    """The ground before the railway was built: a smooth surface through the line's heights (so the line runs along
    the mountainside), peaks along the crest, valleys either side, rock spurs coming down where the tunnels go, and
    roughness that grows away from the line."""

    PEAKS = [(-3600, 3000, 720), (-1800, 3200, 790), (100, 3350, 700), (3400, 3300, 660), (3600, 5200, 480),
             (3700, 1200, 520), (-6400, 3100, 430), (-5600, 1300, 380), (-2000, -300, 300)]
    VALLEYS = [(x, 8600, 0) for x in range(-11000, 6001, 1000)] + [(x, -6200, 0) for x in range(-11000, 6001, 1000)] + \
              [(-10500, y, 0) for y in range(-5000, 8001, 1000)] + [(6800, y, 180) for y in range(-5000, 8001, 1000)]
    SPURS = [220, 470, 700, 1180, 1450,   # stations (line points, 20 m apart) where a rock spur crosses the line
             2245, 2345]                  # on the way home, along the foothills (between the canyons)
    # Canyons the foothills' creeks have cut across the line on the way home (the owner, Dec 4: "bridges ... over a
    # few canyons"): (line point, depth below the rails at the line m, floor half width m, wall slope (rise per m)).
    # Each runs square across the line, wandering, its floor falling west to the valley and rising east into the
    # mountain till it runs out.
    CANYONS = [(2195, 42.0, 14.0, 2.2), (2295, 34.0, 32.0, 1.1), (2400, 48.0, 10.0, 3.0)]

    def __init__(self, pts, terrain_z=None):
        from scipy.interpolate import RBFInterpolator
        self.pts = pts
        # The land is shaped round the line as it was first laid out (mountain.json's terrain_points): where the rails
        # were later raised above the floods (Tools/flood_grade.py) the land stays where it was and the difference is
        # the bank (or the bridge).
        tz = terrain_z if terrain_z is not None else line_terrain_z(len(pts))
        tz = np.asarray(pts)[:, 2] if tz is None else np.asarray(tz, float)
        self.terrain_z = tz
        # on the valley floors the ground is just under the ballast; up the mountainside the line is cut into the slope
        controls = [(p[0], p[1], z + (-0.8 if z < 8 else 2.0)) for p, z in zip(pts[::10], tz[::10])]
        controls += self.PEAKS + self.VALLEYS
        c = np.array(controls, float)
        self.base = RBFInterpolator(c[:, :2], c[:, 2], kernel="thin_plate_spline", smoothing=2.0, degree=1)
        # spurs: a ridge of rock on the uphill side of the line, running down across it
        self.spurs = []
        for i in self.SPURS:
            p = pts[i]
            grad = self.gradient(p[0], p[1])
            up = grad / (np.linalg.norm(grad) + 1e-9)
            self.spurs.append((p[0] + up[0] * 60, p[1] + up[1] * 60, 38.0 + (i % 3) * 6, up))
        dense = []
        for a, b in zip(pts, pts[1:]):
            for t in np.linspace(0, 1, 5, endpoint=False):
                dense.append(a + (b - a) * t)
        dense.append(pts[-1])
        self.dense = np.array(dense)
        self.canyons = []
        for i, depth, half, wall in self.CANYONS:
            if i + 1 >= len(pts):
                continue
            p = pts[i]
            d = pts[i + 1, :2] - pts[i - 1, :2]
            d /= np.linalg.norm(d)
            across = np.array([d[1], -d[0]])       # the line's right
            if across[0] > 0:                      # point it west (downhill, to the valley)
                across = -across
            self.canyons.append((p[:2].copy(), across, tz[i] - depth, half, wall, i))
        self.station = np.arange(len(self.dense)) * (STEP_M / 5)

    def gradient(self, x, y, h=20.0):
        q = np.array([[x + h, y], [x - h, y], [x, y + h], [x, y - h]])
        v = self.base(q)
        return np.array([(v[0] - v[1]) / (2 * h), (v[2] - v[3]) / (2 * h)])

    def natural(self, P, ledge=True):
        """The mountain as it is. ledge=False: as if the railway had never been there, the mountainside's ridges and
        gullies running right across where the line is (the water's own ways, for the culverts: make_flood_map.py)."""
        h = self.base(P)
        h = np.where(h < 0, h * 0.05, h)  # valley floors stay level
        dist, z, _ = self.nearest(P)
        # Mountain relief: ridged noise with its coordinates warped (sharp crests, gullies, nothing in rows). It
        # fades in with distance from the line (continuous everywhere, so no seams between the legs of the line),
        # leaving a clear ledge for the railway; the uphill-downhill shape comes from the surface through the line.
        wx = P[:, 0] + value_noise(P[:, 0], P[:, 1], 31, 900) * 260
        wy = P[:, 1] + value_noise(P[:, 0], P[:, 1], 32, 900) * 260
        relief = np.zeros(len(P))
        weight = 1.0
        for k, scale in enumerate((1300.0, 600.0, 280.0, 130.0, 60.0)):
            n = 1.0 - np.abs(value_noise(wx, wy, 11 + k, scale))
            relief += weight * n * n
            weight *= 0.48
        relief /= 1.87
        height_share = np.clip(h / 160.0 + 0.15, 0.08, 1.0)
        fade = np.clip((dist - 22.0) / 260.0, 0, 1) if ledge else np.ones(len(P))
        fade = fade * fade * (3 - 2 * fade)
        h = h + (relief - 0.32) * 300.0 * fade * height_share + relief * np.clip(dist - 300, 0, 2000) * 0.12 * height_share
        for sx, sy, height, up in self.spurs:
            d = P - np.array([sx, sy])
            along = d @ up           # up the mountainside is +
            across = d @ np.array([-up[1], up[0]])
            downhill = np.exp(-np.maximum(-along - 40, 0) ** 2 / 120.0 ** 2)
            uphill = np.exp(-np.maximum(along - 450, 0) ** 2 / 250.0 ** 2)
            h = h + height * np.exp(-(across / 90.0) ** 2) * downhill * uphill
        for c, axis, floor0, half, wall, seed in self.canyons:
            d = P - c
            u = d @ axis                              # along the canyon: + west, down to the valley
            v = d @ np.array([-axis[1], axis[0]])     # across it
            v = v - value_noise(u, u * 0 + seed, 60 + seed % 7, 240) * 70.0   # it wanders
            floor = floor0 - np.clip(u, 0, None) * 0.012 + np.clip(-u, 0, None) * 0.035
            rough = value_noise(P[:, 0], P[:, 1], 80 + seed % 5, 14) * 1.5
            walls = floor + np.maximum(np.abs(v) - half, 0) * wall + rough
            reach = np.clip((1800.0 - np.abs(u)) / 300.0, 0, 1)   # fades out 1.8 km either side
            h = np.where(walls < h, h + (walls - h) * reach, h)
        return h

    def nearest(self, P):
        if not hasattr(self, "tree"):
            from scipy.spatial import cKDTree
            self.tree = cKDTree(self.dense[:, :2])
        dist, m = self.tree.query(P)
        return dist, self.dense[m, 2], self.station[m]

    def tunnels(self):
        cover = self.natural(self.dense[:, :2]) - self.dense[:, 2]
        inside = cover > TUNNEL_COVER
        spans, start = [], None
        for i, flag in enumerate(np.append(inside, False)):
            if flag and start is None:
                start = i
            elif not flag and start is not None:
                if self.station[i - 1] - self.station[start] >= MIN_TUNNEL:
                    spans.append((float(self.station[start]), float(self.station[i - 1])))
                start = None
        return spans

    def ground(self, P, spans):
        """The finished ground: the railway's formation and its cuttings and embankments near the line, the
        mountain over the tunnels, rough rock and snow away from it."""
        nat = self.natural(P)
        dist, z, st = self.nearest(P)
        rough = (value_noise(P[:, 0], P[:, 1], 3, 60) * 3 + value_noise(P[:, 0], P[:, 1], 5, 18) * 0.9) * \
            np.clip((dist - 12) / 120, 0, 1) + value_noise(P[:, 0], P[:, 1], 7, 9) * 0.25
        nat = nat + rough
        formation = z - FORMATION_DROP
        # The roadbed: the ballast's foot, then a level shelf (ditches, the plowed snow) out to SHELF m, wide enough
        # that the 10 m ground grid can never reach over the rails; then rock cuts above or embankments below.
        SHELF = 14.5
        cut = np.maximum(dist - SHELF, 0) * 1.6     # rock cuts, steep
        fill = np.maximum(dist - SHELF, 0) * 0.6    # embankments, 1 in 1.7
        shelf = formation - np.clip((dist - 3.3) / 4.0, 0, 1) * 0.25
        # under the ballast itself the ground drops a further 0.4 m (the ballast's skirt reaches down into it), so the
        # 4 m height cells, smoothed between, never come up over the ballast to the ties (Dec 2: the ties stood on grass)
        shelf = shelf - np.clip((5.0 - dist) / 1.8, 0, 1) * 0.4
        h = np.where(dist <= SHELF, shelf, shelf + np.clip(nat - shelf, -fill, cut))
        in_tunnel = np.zeros(len(P), bool)
        for s0, s1 in spans:
            in_tunnel |= (st > s0) & (st < s1) & (dist < 80.0)   # over the bore only, not out to the edge
        # The mountain starts right behind each headwall (whose middle is at the mouth) and is never thinner over the
        # bore than the headwall is tall, so the wall's top meets rock and nothing shows through.
        # Out to the sides it falls away like a ridge, so low ground beside the hill isn't lifted.
        cover = z + PORTAL_HEIGHT + 0.5 - np.maximum(dist - (PORTAL_WIDTH + 3.0), 0) * 1.2
        h = np.where(in_tunnel, np.maximum(nat, cover), h)
        # under a bridge (Tools/make_bridges.py) the valley stays as it is: no fill, the piers stand on the ground
        bridged = np.zeros(len(P), bool)
        for b0, b1 in bridge_spans():
            bridged |= (st > b0 + 6.0) & (st < b1 - 6.0) & (dist < 60.0)
        if bridged.any():
            h = np.where(bridged, np.minimum(h, nat), h)
        h = lake_bed(P, h, dist, bridged)
        h = road_beds(P, h)
        h = town_beds(P, h, dist)
        h = spur_beds(P, h, dist)
        h = pads(P, h)
        return h, dist, z, st


# ---------------------------------------------------------------- the crossing roads

_ROADS = None
_BRIDGES = None

# Level ground for the engine terminal beside the west valley yard (the owner, Dec 4: "make me a train yard that we
# start out at with a few roundhouses filled with each locomotive"): the turntable and its roundhouses stand on it.
# (centre x, y, radius m, height m); the edge blends back to the ground over 50 m.
PADS = [(-7300.0, 5420.0, 100.0, -0.75),   # cut into the foot of the hill south of the yard, a terrace
        (-6200.0, -3850.0, 100.0, -0.6)]    # Redrock's engine terminal, outside the valley curve (Dec 5)


_SPURS = None


def _spur_dense():
    """Every spur's and transit line's centre every 0.5 m: (tree over x, y; z; True where the ground is left alone
    under a bridge)."""
    from scipy.spatial import cKDTree
    data = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    xy, z, free = [], [], []
    for item in data.get("spurs", []) + data.get("transit", []):
        sp = np.array(item["points"])
        seg = np.hypot(*np.diff(sp[:, :2], axis=0).T)
        along = np.concatenate([[0], np.cumsum(seg)])
        s = np.arange(0, along[-1], 0.5)
        d = np.stack([np.interp(s, along, sp[:, k]) for k in range(3)], 1)
        f = np.zeros(len(s), bool)
        for a, b in item.get("bridges", []):
            f |= (s >= a) & (s <= b)
        xy.append(d[:, :2]); z.append(d[:, 2]); free.append(f)
    xy, z, free = np.concatenate(xy), np.concatenate(z), np.concatenate(free)
    return cKDTree(xy), z, free


def spur_beds(P, h, main_dist):
    """Every spur's and transit line's roadbed (Tools/make_network.py): the same ballast foot, shelf and cut or fill
    slopes as the main line's, at each line's own rail height, wherever a point is nearer it than the main; left as it
    is under bridges (the river, the transit flyovers)."""
    global _SPURS
    if _SPURS is None:
        _SPURS = _spur_dense()
    tree, zs, free = _SPURS
    SHELF = 14.5
    d, m = tree.query(P, distance_upper_bound=120.0)
    near = np.isfinite(d) & (d < main_dist)
    if not near.any():
        return h
    m = np.minimum(m, len(zs) - 1)
    near &= ~free[m]
    if not near.any():
        return h
    dn, zn, hn = d[near], zs[m[near]], h[near]
    formation = zn - FORMATION_DROP
    shelf = formation - np.clip((dn - 3.3) / 4.0, 0, 1) * 0.25 - np.clip((5.0 - dn) / 1.8, 0, 1) * 0.4
    cut = np.maximum(dn - SHELF, 0) * 1.6
    fill = np.maximum(dn - SHELF, 0) * 0.6
    h = h.copy()
    h[near] = np.where(dn <= SHELF, shelf, shelf + np.clip(hn - shelf, -fill, cut))
    return h


_TOWNS = None


def town_beds(P, h, main_dist):
    """The towns' benches (Tools/make_town_sites.py, Dec 6): each town's site graded to its gentle bench, blending back
    to the ground over 60 m past its edge; the main line's own grading left alone within 40 m of it (the spurs and city
    lines regrade their own beds after this), and where the bench would cut or fill more than ~30 m, the mountain stays."""
    global _TOWNS
    if _TOWNS is None:
        f = ROOT / "Assets" / "World" / "town_sites.json"
        _TOWNS = json.load(open(f)) if f.exists() else []
        for t in _TOWNS:
            t["G"] = np.array(t["ground"], np.float64).reshape(t["nv"], t["nu"])
    for t in _TOWNS:
        c, s = math.cos(t["angle"]), math.sin(t["angle"])
        dx, dy = P[:, 0] - t["x"], P[:, 1] - t["y"]
        u, v = dx * c + dy * s, -dx * s + dy * c
        U = t["reach"][0]
        vlo, vhi = t["v0"], t["v0"] + (t["nv"] - 1) * t["grid"]
        out = np.maximum(np.abs(u) - U, 0.0) + np.maximum(vlo - v, 0.0) + np.maximum(v - vhi, 0.0)
        near = out < 60.0
        if not near.any():
            continue
        g = t["grid"]
        fu = np.clip((u[near] - t["u0"]) / g, 0, t["nu"] - 1.001)
        fv = np.clip((v[near] - t["v0"]) / g, 0, t["nv"] - 1.001)
        iu, iv = fu.astype(int), fv.astype(int)
        au, av = fu - iu, fv - iv
        G = t["G"]
        target = (G[iv, iu] * (1 - au) * (1 - av) + G[iv, iu + 1] * au * (1 - av) +
                  G[iv + 1, iu] * (1 - au) * av + G[iv + 1, iu + 1] * au * av)
        w = np.clip((60.0 - out[near]) / 60.0, 0, 1)
        w = w * w * (3 - 2 * w)
        w *= np.clip((main_dist[near] - 22.0) / 18.0, 0, 1)
        hn = h[near]
        w *= np.clip((50.0 - np.abs(target - hn)) / 20.0, 0, 1)
        h = h.copy()
        h[near] = hn + (target - hn) * w
    return h


def pads(P, h):
    for x, y, r, z in PADS:
        d = np.hypot(P[:, 0] - x, P[:, 1] - y)
        w = np.clip((r + 50.0 - d) / 50.0, 0, 1)
        w = w * w * (3 - 2 * w)
        h = h + (z - h) * w
    return h


def bridge_spans():
    global _BRIDGES
    if _BRIDGES is None:
        import make_bridges as mb
        _BRIDGES = mb.read_spans()
    return _BRIDGES


def road_beds(P, h):
    """The county roads that cross the line at grade (Tools/make_crossings.py): each road's bed graded to its profile,
    a shoulder each side, then cut or fill slopes back to the ground, and the grading fading out past the road's ends.
    The track's own ballast and ditches (within 5 m of the rails) are left as they are: the crossing panels cover them."""
    import make_crossings as mc
    global _ROADS
    if _ROADS is None:
        _ROADS = mc.roads()
    for c, n, hw, length, prof in _ROADS:
        d = np.array([n[1], -n[0]])                     # along the track
        rel = P - c
        along = rel @ n
        across = np.abs(rel @ d)
        near = (np.abs(along) < length + 25.0) & (across < hw + 20.0)
        if not near.any():
            continue
        ys = np.arange(-length, length + 0.1, mc.STEP)
        bed = np.interp(along[near], ys, prof) - 0.08
        e = np.maximum(across[near] - (hw + 2.0), 0.0)
        hn = h[near]
        graded = bed + np.clip(hn - bed, -e * 0.5, e * 0.6)
        w = np.clip((length + 20.0 - np.abs(along[near])) / 20.0, 0, 1) * np.clip((np.abs(along[near]) - 4.5) / 1.5, 0, 1)
        h[near] = hn + (graded - hn) * w
    return h


# ---------------------------------------------------------------- the lake

LAKE_CENTRE = (-6100.0, 6330.0)   # on the valley floor, its south shore 100-200 m from the line's first 3 km
LAKE_AXES = (1400.0, 560.0)       # about 2.8 km long and 1.1 km across
LAKE_TURN = 0.06                  # radians, its long axis a little off east-west, along the valley
LAKE_LEVEL = -2.5                 # the water's surface, m (the line along it runs 2 m above, on the valley floor)
LAKE_DEPTH = 24.0                 # the deepest water, m (a valley-floor mountain lake)


# The river that drains the lake west to the valley (the owner, Dec 4: "bridges over water"): the loop's last
# stretch home crosses it. Its water is at the lake's level; how far inside it a point is counts as inside the lake.
RIVER = [(-7350.0, 6250.0), (-7900.0, 5900.0), (-8500.0, 5500.0), (-9200.0, 5150.0), (-9900.0, 4800.0),
         (-10600.0, 4500.0), (-11400.0, 4300.0)]
RIVER_HALF = 26.0


def river_inside(P):
    from scipy.spatial import cKDTree
    pts = []
    for a, b in zip(RIVER, RIVER[1:]):
        for t in np.linspace(0, 1, 60, endpoint=False):
            pts.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    pts.append(RIVER[-1])
    pts = np.array(pts)
    wob_x = value_noise(pts[:, 0], pts[:, 1], 77, 500) * 60.0
    wob_y = value_noise(pts[:, 0], pts[:, 1], 78, 500) * 60.0
    pts = pts + np.c_[wob_x, wob_y]
    dist = cKDTree(pts).query(P)[0]
    width = RIVER_HALF * (1.0 + 0.25 * value_noise(P[:, 0], P[:, 1], 79, 300))
    return width - dist


def lake_shore(P):
    """How far inside the lake (or its river) each point is, in metres (negative outside): an ellipse along the valley
    with its shore pushed in and out by noise, so it has bays and points like a real lake."""
    return np.maximum(lake_only(P), river_inside(P))


def lake_only(P):
    d = P - np.array(LAKE_CENTRE)
    c, s = np.cos(LAKE_TURN), np.sin(LAKE_TURN)
    u, v = d[:, 0] * c + d[:, 1] * s, -d[:, 0] * s + d[:, 1] * c
    r = np.sqrt((u / LAKE_AXES[0]) ** 2 + (v / LAKE_AXES[1]) ** 2)
    wobble = value_noise(P[:, 0], P[:, 1], 71, 700) * 0.22 + value_noise(P[:, 0], P[:, 1], 72, 220) * 0.10 + \
        value_noise(P[:, 0], P[:, 1], 73, 70) * 0.03
    return (1.0 + wobble - r) * LAKE_AXES[1]


def lake_bed(P, h, dist, bridged=None):
    """The ground with the lake in it: a bed that shelves down from the shore to LAKE_DEPTH, and banks that come
    gently down to the water (a narrow beach of gravel just above it). Never near the railway's own ground."""
    inside = lake_shore(P)
    bed = LAKE_LEVEL - np.minimum(LAKE_DEPTH, 0.6 + np.maximum(inside, 0) * 0.09)
    bank = LAKE_LEVEL + 0.4 + np.maximum(-inside, 0) * 0.22
    lowered = np.where(inside > 0, np.minimum(h, bed), np.minimum(h, bank))
    keep = np.clip((dist - 40.0) / 40.0, 0, 1)   # the line's shelf and cuttings stay as they are
    if bridged is not None:
        keep = np.where(bridged, 1.0, keep)       # except under a bridge: the water runs under it
    return h + (lowered - h) * keep


def water_normal(size=1024, seed=9, name="water_normal", wind_angle=0.5, longest=2):
    """A tiling ripple normal map: wind waves from a spectrum (longer waves stronger, mostly one way), so it repeats
    seamlessly and has no pattern a viewer can pick out."""
    from PIL import Image
    rng = np.random.default_rng(seed)
    k = np.fft.fftfreq(size) * size
    KX, KY = np.meshgrid(k, k)
    K = np.hypot(KX, KY) + 1e-6
    wind = np.array([np.cos(wind_angle), np.sin(wind_angle)])
    facing = np.abs((KX * wind[0] + KY * wind[1]) / K) ** 2
    amp = K ** -1.9 * (0.25 + facing) * (K > longest) * np.exp(-(K / 150.0) ** 2)
    spec = amp * np.exp(2j * np.pi * rng.random((size, size)))
    height = np.real(np.fft.ifft2(spec))
    height /= np.abs(height).max()
    gy, gx = np.gradient(height)
    n = np.dstack([-gx * 30, -gy * 30, np.ones_like(height)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    Image.fromarray(((n * 0.5 + 0.5) * 255).astype(np.uint8)).save(ROOT / "Assets" / "Textures" / f"{name}.png")


def lake_water():
    """The water's surface: a grid over the lake at LAKE_LEVEL, cells inside the shore (and a little past it, so the
    shore line comes from the ground meeting the water, not from the mesh's edge)."""
    pts = line_points()
    m = Mountain(pts)
    step = 20.0
    span = max(LAKE_AXES) * 1.35
    rx, ry = [p[0] for p in RIVER], [p[1] for p in RIVER]
    xs = np.arange(min(LAKE_CENTRE[0] - span, min(rx) - 200), max(LAKE_CENTRE[0] + span, max(rx) + 200) + step, step)
    ys = np.arange(min(LAKE_CENTRE[1] - span, min(ry) - 200), max(LAKE_CENTRE[1] + span, max(ry) + 200) + step, step)
    X, Y = np.meshgrid(xs, ys)
    P = np.c_[X.ravel(), Y.ravel()]
    wet = (m.ground(P, [])[0] < LAKE_LEVEL + 0.6).reshape(X.shape) & (lake_shore(P) > -80).reshape(X.shape)
    verts, faces, uvs, index = [], [], [], {}

    def vid(i, j):
        if (i, j) not in index:
            index[(i, j)] = len(verts)
            verts.append((xs[j], ys[i], LAKE_LEVEL))
            uvs.append((xs[j] / 8.0, ys[i] / 8.0))
        return index[(i, j)]

    for i in range(len(ys) - 1):
        for j in range(len(xs) - 1):
            if wet[i:i + 2, j:j + 2].any():
                faces.append((vid(i, j), vid(i, j + 1), vid(i + 1, j + 1), vid(i + 1, j)))
    export("Water", "Lake", verts, faces, uvs, normals=[(0, 0, 1)] * len(verts))
    print("lake water:", len(faces), "cells of", step, "m;", int(wet.sum() * step * step / 1e4), "ha")


def portal_cutouts(dist, z, st, h, spans):
    """Faces to leave out over each tunnel mouth (the headwall stands there instead)."""
    out = np.zeros(len(h), bool)
    for s0, s1 in spans:
        for s, inward in ((s0, 1), (s1, -1)):
            near = (np.abs(st - (s + inward * 10)) < 22) & (dist < HALF_WIDTH + 5)
            out |= near & (h > z - 0.2) & (h < z + CROWN + 6)
    return out


def terrain(pts):
    m = Mountain(pts)
    spans = m.tunnels()
    print("tunnels:", [(round(a), round(b), round(b - a)) for a, b in spans])
    tile = 480.0
    block = tile * 4
    lo = np.floor((pts[:, :2].min(0) - 2400) / block) * block
    hi = np.ceil((pts[:, :2].max(0) + 2400) / block) * block
    tiles = []

    def build(name, x0, y0, size, cell, skip=None):
        n = int(round(size / cell)) + 1
        xs = x0 + np.arange(n) * cell
        ys = y0 + np.arange(n) * cell
        X, Y = np.meshgrid(xs, ys, indexing="ij")
        P = np.stack([X.ravel(), Y.ravel()], 1)
        h, dist, z, st = m.ground(P, spans)
        hole = portal_cutouts(dist, z, st, h, spans).reshape(n, n)
        Z = h.reshape(n, n)
        verts = [(xs[a], ys[b], Z[a, b]) for a in range(n) for b in range(n)]
        uvs = [(xs[a] / 4.0, ys[b] / 4.0) for a in range(n) for b in range(n)]
        gx, gy = np.gradient(Z, cell, cell)
        nrm = np.stack([-gx, -gy, np.ones_like(Z)], -1)
        nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True)
        normals = [tuple(nrm[a, b]) for a in range(n) for b in range(n)]
        snow, rock = [], []
        for a in range(n - 1):
            for b in range(n - 1):
                if hole[a, b] or hole[a + 1, b + 1]:
                    continue
                if skip is not None and skip((xs[a] + xs[a + 1]) / 2, (ys[b] + ys[b + 1]) / 2):
                    continue
                v0 = a * n + b
                # two triangles per square, each snow or bare rock by its own steepness (only near the line: far
                # off, the coarse squares would show as blocks, so it's all snow there)
                for tri in ((v0, v0 + n, v0 + n + 1), (v0, v0 + n + 1, v0 + 1)):
                    zs = [verts[i][2] for i in tri]
                    steep = (max(zs) - min(zs)) / cell
                    (rock if cell <= 10.0 and steep > 0.95 else snow).append(tri)
        skirt = []
        if skip is None:  # a skirt round a detailed tile hides the seam where it meets the coarse ground
            edges = [(a * n, (a + 1) * n) for a in range(n - 1)] + [(a * n + n - 1, (a + 1) * n + n - 1) for a in range(n - 1)] + \
                    [(b, b + 1) for b in range(n - 1)] + [((n - 1) * n + b, (n - 1) * n + b + 1) for b in range(n - 1)]
            for p, q in edges:
                k = len(verts)
                verts.append((verts[p][0], verts[p][1], verts[p][2] - 12))
                verts.append((verts[q][0], verts[q][1], verts[q][2] - 12))
                uvs += [uvs[p], uvs[q]]
                normals += [normals[p], normals[q]]
                skirt.append((p, q, k + 1, k))
                skirt.append((p, k, k + 1, q))
        if snow:
            export("Terrain", name + "_Snow", verts, snow + skirt, uvs, smooth=True, normals=normals)
        if rock:
            export("Terrain", name + "_Rock", verts, rock, uvs, smooth=True, normals=normals)
        if snow or rock:
            tiles.append({"name": name, "snow": bool(snow), "rock": bool(rock), "cell": cell})

    # Detailed tiles (10 m) along the line, then the far mountains in big coarse blocks (60 m) around them.
    fine = set()
    for x0 in np.arange(lo[0], hi[0], tile):
        for y0 in np.arange(lo[1], hi[1], tile):
            if m.nearest(np.array([[x0 + tile / 2, y0 + tile / 2]]))[0][0] < 650:
                fine.add((int(round(x0)), int(round(y0))))
                build(f"Near_{int(x0)}_{int(y0)}".replace("-", "m"), x0, y0, tile, 10.0)
    for x0 in np.arange(lo[0], hi[0], block):
        for y0 in np.arange(lo[1], hi[1], block):
            def skip(x, y):
                key = (int(np.floor(x / tile) * tile), int(np.floor(y / tile) * tile))
                return key in fine
            build(f"Far_{int(x0)}_{int(y0)}".replace("-", "m"), x0, y0, block, 60.0, skip)
    json.dump({"tiles": tiles, "tunnels": spans}, open(MODELS / "Terrain" / "tiles.json", "w"), indent=1)
    tunnel_models(pts, m, spans)
    write_world_header(tiles, spans, mouth_grounds(pts, m, spans))
    return spans


def write_world_header(tiles, spans, mouths=()):
    """What the game spawns: Gem/Source/Game/WorldAssets.h."""
    rows = ",\n".join('        {"%s", %s, %s}' % (t["name"].lower(), str(t["snow"]).lower(), str(t["rock"]).lower()) for t in tiles)
    mrows = ",\n".join('        {"%s", %s, %s}' % (t["name"], str(t["snow"]).lower(), str(t["rock"]).lower()) for t in mouths)
    (ROOT / "Gem" / "Source" / "Game" / "WorldAssets.h").write_text(
        "#pragma once\n// Made by Tools/make_world.py: the mountain's terrain tiles and tunnels. Don't edit by hand.\n\n"
        "namespace IronHorizon::World\n{\n    struct Tile { const char* name; bool snow; bool rock; };\n"
        f"    inline constexpr Tile Tiles[] = {{\n{rows}\n    }};\n"
        f"    inline constexpr int TunnelCount = {len(spans)};\n"
        "    // the fine ground round each tunnel mouth (Tunnels/<name>_snow and _rock)\n"
        f"    inline constexpr Tile Mouths[] = {{\n{mrows}\n    }};\n}}\n")


def station_point(pts, s):
    i = min(int(s // STEP_M), len(pts) - 2)
    t = (s - i * STEP_M) / STEP_M
    return pts[i] + (pts[i + 1] - pts[i]) * t, pts[i + 1] - pts[i]


def tunnel_models(pts, m, spans):
    """Each tunnel's lining (in world coordinates) and a concrete headwall at each mouth."""
    arch = []
    for k in range(13):  # the cross-section: walls up to 4.6 m, then a round arch to the crown
        a = math.pi * k / 12
        arch.append((HALF_WIDTH * math.cos(a), 4.6 + (CROWN - 4.6) * math.sin(a)))
    profile = [(HALF_WIDTH, -FORMATION_DROP)] + arch + [(-HALF_WIDTH, -FORMATION_DROP)]
    for n, (s0, s1) in enumerate(spans):
        mesh = Mesh(2.0)
        s = s0 - 2
        while s < s1 + 2:
            s_next = min(s + 5.0, s1 + 2)
            (a, fa), (b, fb) = station_point(pts, s), station_point(pts, s_next)
            for p0, p1 in zip(profile, profile[1:]):
                quad = []
                for base, f in ((a, fa), (b, fb)):
                    side = np.array([-f[1], f[0], 0.0])
                    side /= np.linalg.norm(side) + 1e-9
                    quad.append((base, side))
                (ba, sa), (bb, sb) = quad
                v = [ba + sa * p0[0] + np.array([0, 0, p0[1]]), bb + sb * p0[0] + np.array([0, 0, p0[1]]),
                     bb + sb * p1[0] + np.array([0, 0, p1[1]]), ba + sa * p1[0] + np.array([0, 0, p1[1]])]
                mesh.quad(*[tuple(x) for x in v])  # faces inward, seen from inside
            # the floor under the ballast, so the bore is closed all round
            fl = [a + np.array([-fa[1], fa[0], 0.0]) / (np.hypot(fa[0], fa[1]) + 1e-9) * w + np.array([0, 0, -FORMATION_DROP])
                  for w in (HALF_WIDTH, -HALF_WIDTH)]
            fr = [b + np.array([-fb[1], fb[0], 0.0]) / (np.hypot(fb[0], fb[1]) + 1e-9) * w + np.array([0, 0, -FORMATION_DROP])
                  for w in (HALF_WIDTH, -HALF_WIDTH)]
            mesh.quad(tuple(fl[0]), tuple(fl[1]), tuple(fr[1]), tuple(fr[0]))
            s = s_next
        mesh.save("Tunnels", f"Tunnel{n + 1}_Lining")
        for end, s in (("A", s0), ("B", s1)):
            wall = Mesh(1.0)
            centre, f = station_point(pts, s)
            fwd = np.array([f[0], f[1], 0.0])
            fwd /= np.linalg.norm(fwd)
            side = np.array([-fwd[1], fwd[0], 0.0])
            local = []
            W, H, T = PORTAL_WIDTH, PORTAL_HEIGHT, PORTAL_THICK
            def put(y0, y1, z0, z1):
                local.append((y0, y1, z0, z1))
            put(-W, -HALF_WIDTH, -3.0, H)
            put(HALF_WIDTH, W, -3.0, H)
            put(-HALF_WIDTH, HALF_WIDTH, CROWN, H)
            for k in range(6):  # fill the corners above the arch
                y = HALF_WIDTH * (1 - (k + 1) / 7)
                ztop = 4.6 + (CROWN - 4.6) * math.sqrt(max(0, 1 - (y / HALF_WIDTH) ** 2))
                put(y, HALF_WIDTH * (1 - k / 7), ztop, CROWN)
                put(-HALF_WIDTH * (1 - k / 7), -y, ztop, CROWN)
            for y0, y1, z0, z1 in local:
                corners = []
                for dy, dz, dx in ((y0, z0, -T / 2), (y1, z0, -T / 2), (y1, z1, -T / 2), (y0, z1, -T / 2),
                                   (y0, z0, T / 2), (y1, z0, T / 2), (y1, z1, T / 2), (y0, z1, T / 2)):
                    corners.append(tuple(centre + side * dy + fwd * dx + np.array([0, 0, dz])))
                c = corners
                for face in ((0, 1, 2, 3), (5, 4, 7, 6), (4, 0, 3, 7), (1, 5, 6, 2), (3, 2, 6, 7), (4, 5, 1, 0)):
                    wall.quad(*[c[i] for i in reversed(face)])  # outward
            wall.save("Tunnels", f"Tunnel{n + 1}_Portal{end}")


HEIGHTMAP_PIXELS = 4096   # the terrain's height map, pixels across (Tools/make_heightmap.py)


def heightmap_grid(pts, pixels=HEIGHTMAP_PIXELS):
    """Where the terrain's height map lies: its south-west corner, size and cell (each pixel's height is taken at its
    cell's middle)."""
    block = 480.0 * 4
    lo = np.floor((pts[:, :2].min(0) - 2400) / block) * block
    hi = np.ceil((pts[:, :2].max(0) + 2400) / block) * block
    size = float((hi - lo).max())                 # square: the image is square, so its cells are too
    return lo, np.array([size, size]), size / pixels


def terrain_surface(P, m, spans, pts):
    """The terrain's own surface at points P, as the engine draws it from the height map (bilinear between the cell
    middles), so the fine pieces can meet it exactly."""
    lo, _, cell = heightmap_grid(pts)
    f = (P - lo) / cell - 0.5
    i = np.floor(f)
    t = f - i
    corners = [(0, 0), (1, 0), (0, 1), (1, 1)]
    Q = np.concatenate([lo + (i + np.array(c) + 0.5) * cell for c in corners])
    hq = m.ground(Q, spans)[0].reshape(4, len(P))
    a, b, c, d = hq
    return (a * (1 - t[:, 0]) + b * t[:, 0]) * (1 - t[:, 1]) + (c * (1 - t[:, 0]) + d * t[:, 0]) * t[:, 1]


MOUTH_CELL = 0.5          # the fine ground round each tunnel mouth
MOUTH_BLEND = 8.0         # its last this-many metres blend into the terrain round it
MOUTH_OVERLAP = 3.5       # the terrain's hole stops this far inside it (the terrain cuts holes in whole 2 m squares)
MOUTH_ALONG = (-18.0, 14.0)   # from this far out in front of the headwall to this far in behind it
MOUTH_SIDE = 46.0         # and this far either side of the line


def value_noise3(P, seed, scale):
    """Smooth 3D value noise, about -1..1, at points P (n x 3)."""
    rng = np.random.default_rng(seed)
    lattice = rng.uniform(-1, 1, (64, 64, 64))
    g = P / scale + rng.uniform(0, 64, 3)
    i = np.floor(g).astype(int)
    f = g - i
    f = f * f * (3 - 2 * f)
    out = 0.0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                wgt = (f[:, 0] if dx else 1 - f[:, 0]) * (f[:, 1] if dy else 1 - f[:, 1]) * (f[:, 2] if dz else 1 - f[:, 2])
                out = out + wgt * lattice[(i[:, 0] + dx) % 64, (i[:, 1] + dy) % 64, (i[:, 2] + dz) % 64]
    return out


def mouth_grounds(pts, m, spans):
    """The ground round each tunnel mouth, built as a real volume of rock and earth (not a height map) and meshed:
    the rock cut ends in a blasted face over the headwall, with ledges, lumps and overhangs, the bore cut through
    it. The first piece of the real volumetric ground (plan item 10). The terrain leaves a hole where each piece
    lies (its box, along the world's axes), written to Assets/Models/Tunnels/mouths.json for
    Tools/make_heightmap.py. Returns the pieces made."""
    from skimage.measure import marching_cubes
    c_ = MOUTH_CELL
    made = []
    for n, (s0, s1) in enumerate(spans):
        for end, s, inward in (("A", s0, 1), ("B", s1, -1)):
            corners = []
            for along in MOUTH_ALONG:
                p, d = station_point(pts, s + inward * along)
                fwd = np.array([d[0], d[1]]) / np.hypot(d[0], d[1])
                side = np.array([-fwd[1], fwd[0]])
                for w in (-1, 1):
                    corners.append(p[:2] + side * w * MOUTH_SIDE)
            c = np.array(corners)
            x0, y0 = np.floor(c.min(0) / c_) * c_
            x1, y1 = np.ceil(c.max(0) / c_) * c_
            xs = np.arange(x0, x1 + 1e-6, c_)
            ys = np.arange(y0, y1 + 1e-6, c_)
            nx, ny = len(xs), len(ys)
            X, Y = np.meshgrid(xs, ys, indexing="ij")
            P = np.stack([X.ravel(), Y.ravel()], 1)
            # the columns: the ground with the tunnel's mountain over it, without it (the cut), and the terrain's own
            h_full, dist, zr, st = m.ground(P, spans)
            h_out = m.ground(P, [])[0]
            terr = terrain_surface(P, m, spans, pts)
            edge = np.minimum.reduce([P[:, 0] - x0, x1 - P[:, 0], P[:, 1] - y0, y1 - P[:, 1]])
            w = np.clip(edge / MOUTH_BLEND, 0, 1)
            w = w * w * (3 - 2 * w)
            gx, gy = np.gradient(h_out.reshape(nx, ny), c_, c_)
            slope = np.hypot(gx, gy).ravel()
            z0 = float(min(terr.min(), h_out.min())) - 4.0
            z1 = float(max(terr.max(), h_full.max())) + 4.0
            zs = np.arange(z0, z1 + 1e-6, c_)
            nz = len(zs)
            vol = np.empty((nx * ny, nz), np.float32)
            # how far in behind the mouth, measured straight along the line there (the stations of the nearest
            # point come in steps, which would set the face in steps too)
            pm, dm = station_point(pts, s)
            fm = np.array([dm[0], dm[1]]) / np.hypot(dm[0], dm[1])
            behind = inward * ((P - pm[:2]) @ fm)
            for k, zk in enumerate(zs):
                Q = np.column_stack([P, np.full(len(P), zk)])
                rough = value_noise3(Q, 21, 3.5) * 0.7 + value_noise3(Q, 22, 1.2) * 0.3
                zrel = zk - zr
                # the cut's sides: blasted rock where steep
                d_out = h_out - zk + rough * 0.6 * np.clip((slope - 0.9) / 0.6, 0, 1) * np.minimum(slope, 3.0)
                # the face over the mouth: never in front of the headwall where the wall stands against it
                at_wall = (dist < PORTAL_WIDTH + 0.5) & (zrel < PORTAL_HEIGHT + 0.3)
                # benches every few metres up where the face was blasted in lifts, lumps and hollows over them
                lift = (zrel / 4.2) % 1.0
                bench = np.clip((lift - 0.8) / 0.2, 0, 1) * 1.1
                big = value_noise3(Q, 23, 7.0)
                face_rough = rough * 1.3 + big * 1.4 + bench
                off = np.where(at_wall, PORTAL_THICK / 2 + 0.05 + np.abs(rough) * 0.3, PORTAL_THICK / 2 + 0.4 + face_rough)
                d_face = np.minimum(h_full - zk, behind - off)
                d = np.maximum(d_out, d_face)
                # the bore, cut through from the headwall's face in
                arch = np.where(dist < HALF_WIDTH + 0.3,
                                4.6 + (CROWN - 4.6) * np.sqrt(np.clip(1 - (dist / (HALF_WIDTH + 0.3)) ** 2, 0, 1)), -9.0)
                bore = np.minimum.reduce([HALF_WIDTH + 0.3 - dist, arch + 0.3 - zrel, zrel + FORMATION_DROP + 0.05,
                                          behind + PORTAL_THICK / 2])
                d = np.minimum(d, -bore)
                vol[:, k] = w * d + (1 - w) * (terr - zk)
            vol = vol.reshape(nx, ny, nz)
            verts, faces, normals, _ = marching_cubes(vol, level=0.0, spacing=(c_, c_, c_), gradient_direction="descent")
            verts = verts + np.array([x0, y0, z0])
            # keep the faces turned outward (to the air)
            fn = np.cross(verts[faces[:, 1]] - verts[faces[:, 0]], verts[faces[:, 2]] - verts[faces[:, 0]])
            if (np.einsum("ij,ij->i", fn, normals[faces[:, 0]]) < 0).mean() > 0.5:
                faces = faces[:, ::-1]
                fn = -fn
            up = fn[:, 2] / (np.linalg.norm(fn, axis=1) + 1e-12)
            steep_v = np.abs(normals[:, 2]) < 0.6
            uvs = [((v[0] + v[1]) * 0.7071 / 4.0, v[2] / 4.0) if st_ else (v[0] / 4.0, v[1] / 4.0)
                   for v, st_ in zip(verts, steep_v)]
            vlist = [tuple(map(float, v)) for v in verts]
            snow = [tuple(map(int, f)) for f, u in zip(faces, up) if u > 0.72]
            rock = [tuple(map(int, f)) for f, u in zip(faces, up) if u <= 0.72]
            name = f"Tunnel{n + 1}_Mouth{end}"
            if snow:
                export("Tunnels", name + "_Snow", vlist, snow, uvs, smooth=True)
            if rock:
                export("Tunnels", name + "_Rock", vlist, rock, uvs, smooth=True)
            made.append({"name": name.lower(), "snow": bool(snow), "rock": bool(rock),
                         "min": [float(x0) + MOUTH_OVERLAP, float(y0) + MOUTH_OVERLAP, round(z0 - 20.0, 2)],
                         "max": [float(x1) - MOUTH_OVERLAP, float(y1) - MOUTH_OVERLAP, round(z1 + 20.0, 2)]})
    json.dump(made, open(MODELS / "Tunnels" / "mouths.json", "w"), indent=1)
    return made


# ---------------------------------------------------------------- placeholder rolling stock (until Hearth Forge)

def diesel():
    """Iron Horizon Rail's modern wide-cab AC freight diesel: our own design in the class of today's 4,400 hp six-axle
    road units (74 ft over the couplers, 10 ft 3 in wide, 15 ft 5 in tall): a safety cab with a sloped nose, a long
    hood with the dynamic brake behind the cab and the radiator section with its wings and fans at the back, a big fuel
    tank between the trucks, walkways with handrails, steps at the corners, a plow on the front. Built around its
    centre, front toward +x; z = 0 is the top of the rail."""
    L, W = 22.6, 1.56          # half width 1.56 m (10 ft 3 in)
    deck = 1.65                 # walkway height
    front, back = L / 2, -L / 2
    paint, stripe, black, grille, glass = Mesh(1.0), Mesh(1.0), Mesh(1.0), Mesh(1.0), Mesh(1.0)

    # underframe, walkways, pilots and the plow
    black.box(back + 0.35, front - 0.35, -W, W, deck - 0.32, deck)
    black.box(front - 0.35, front, -W, W, 0.80, deck)
    black.box(back, back + 0.35, -W, W, 0.80, deck)
    black.section(front - 0.10, front + 0.25, [(-W, 0.25), (W, 0.25), (W, 0.80), (-W, 0.80)])
    for x in (front + 0.05, back - 0.05):
        black.box(x - 0.32, x + 0.32, -0.16, 0.16, 0.78, 1.08)          # couplers
    # fuel tank, rounded along its length
    tank = [(-1.25, 0.95), (-1.20, 0.75), (-1.0, 0.62), (1.0, 0.62), (1.20, 0.75), (1.25, 0.95), (1.25, 1.33), (-1.25, 1.33)]
    black.section(-3.7, 3.7, tank)
    # steps at the four corners
    for x0, x1 in ((front - 1.45, front - 0.45), (back + 0.45, back + 1.45)):
        for side in (-1, 1):
            for k, z in enumerate((0.55, 0.95)):
                black.box(x0, x1, side * W - 0.04 - (0.06 if side > 0 else 0), side * W + 0.02, z, z + 0.05)

    # the safety cab
    cab0, cab1 = 4.9, 8.35
    paint.box(cab0, cab1, -W, W, deck, 4.35)
    roof = [(-W + 0.05, 4.35), (W - 0.05, 4.35), (W - 0.20, 4.52), (W - 0.60, 4.62), (-W + 0.60, 4.62), (-W + 0.20, 4.52)]
    paint.section(cab0, cab1 + 0.05, roof[::-1])
    # the nose, sloping down to the front, with the cab's windshield above it
    nose = [(cab1, deck), (front - 0.40, deck), (front - 0.40, 2.62), (front - 1.30, 3.05), (cab1, 3.18)]
    paint.section_y(-W + 0.08, W - 0.08, nose[::-1])
    # windshield (two panes, a centre post), side windows
    for y0, y1 in ((-1.38, -0.08), (0.08, 1.38)):
        glass.box(cab1 - 0.01, cab1 + 0.03, y0, y1, 3.32, 4.15)
    for side in (-1, 1):
        y = side * (W + 0.005)
        glass.box(cab0 + 0.45, cab0 + 1.55, y - 0.01, y + 0.01, 3.30, 4.10)
        glass.box(cab0 + 1.80, cab1 - 0.35, y - 0.01, y + 0.01, 3.30, 4.10)
    # cream nose band wrapping the nose and the cab sides
    stripe.section_y(-W + 0.07, W - 0.07, [(cab1 - 0.02, 2.20), (front - 0.39, 2.20), (front - 0.39, 2.48), (cab1 - 0.02, 2.48)][::-1])
    for side in (-1, 1):
        y = side * (W + 0.004)
        stripe.box(cab0, cab1, y - 0.006, y + 0.006, 2.20, 2.48)
    # headlight housing on the nose and the number boards
    black.box(front - 1.05, front - 0.70, -0.42, 0.42, 2.86, 3.00)

    # the long hood, narrower than the cab, with rounded top edges
    h0, h1 = back + 0.45, cab0
    hood = [(-1.32, deck), (1.32, deck), (1.32, 4.18), (1.22, 4.32), (-1.22, 4.32), (-1.32, 4.18)]
    paint.section(h0, h1, hood[::-1])
    for side in (-1, 1):                                                  # a thin cream line along the hood
        y = side * 1.325
        stripe.box(h0, h1, y - 0.006, y + 0.006, 2.20, 2.32)
    # the dynamic brake behind the cab: a raised section with grilles each side and two fans
    paint.box(h1 - 3.2, h1, -1.32, 1.32, 4.32, 4.58)
    for side in (-1, 1):
        grille.box(h1 - 3.0, h1 - 0.2, side * 1.33 - 0.01, side * 1.33 + 0.01, 3.70, 4.25)
    for x in (h1 - 2.4, h1 - 0.9):
        grille.cylinder_z(x, 0.0, 4.58, 4.64, 0.55)
    # engine room doors along the hood (dark seams)
    for x in np.arange(h0 + 6.5, h1 - 3.4, 1.05):
        for side in (-1, 1):
            grille.box(x, x + 0.03, side * 1.325 - 0.005, side * 1.325 + 0.005, 1.85, 3.95)
    # exhaust stack and the inertial air intake
    black.box(-1.6, -0.9, -0.35, 0.35, 4.32, 4.62)
    # the radiator section at the back: wider "wings", angled radiator grilles each side, two big fans on top
    r0, r1 = h0, h0 + 4.2
    wing = [(-W + 0.02, 3.05), (W - 0.02, 3.05), (W - 0.02, 4.20), (1.30, 4.52), (-1.30, 4.52), (-W + 0.02, 4.20)]
    paint.section(r0, r1, wing[::-1])
    for side in (-1, 1):
        grille.box(r0 + 0.2, r1 - 0.2, side * (W - 0.015) - 0.01, side * (W - 0.015) + 0.01, 3.20, 4.12)
    for x in (r0 + 1.1, r0 + 3.1):
        grille.cylinder_z(x, 0.0, 4.52, 4.60, 0.80)
    # handrails along the walkways, with posts
    for side in (-1, 1):
        y = side * (W - 0.06)
        black.box(h0 + 0.2, cab0 - 0.1, y - 0.018, y + 0.018, deck + 0.98, deck + 1.02)
        for x in np.arange(h0 + 0.2, cab0, 1.6):
            black.box(x - 0.018, x + 0.018, y - 0.018, y + 0.018, deck, deck + 1.0)
        black.box(cab1 + 0.1, front - 0.45, y - 0.018, y + 0.018, deck + 0.98, deck + 1.02)
    # the ditch lights on the pilot and the cab's sun visors
    for side in (-1, 1):
        black.box(front - 0.05, front + 0.12, side * 1.20 - 0.14, side * 1.20 + 0.14, 1.12, 1.40)
    paint.save("Stock", "DieselBody")
    stripe.save("Stock", "DieselStripe")
    black.save("Stock", "DieselFrame")
    grille.save("Stock", "DieselGrille")
    glass.save("Stock", "DieselGlass")

    # a three-axle high-adhesion truck: 42 in wheels, side frames, spring sets, brake cylinders
    truck = Mesh(0.5)
    for side in (-1, 1):
        y = side * (GAUGE / 2 + 0.17)
        truck.box(-2.55, 2.55, y - 0.09, y + 0.09, 0.40, 0.95)
        for x in (-1.04, 1.04):
            truck.box(x - 0.30, x + 0.30, y - 0.12, y + 0.12, 0.62, 0.90)   # spring sets
        for x in (-2.08, 0.0, 2.08):
            truck.box(x - 0.24, x + 0.24, y - 0.13, y + 0.13, 0.36, 0.70)   # journal boxes
    for x in (-2.08, 0.0, 2.08):
        truck.cylinder_y(x, 0.533, -0.80, 0.80, 0.09)
        for side in (-1, 1):
            y = side * (GAUGE / 2 - 0.05)
            truck.cylinder_y(x, 0.533, y - 0.07, y + 0.07, 0.533, 24)
        truck.box(x - 0.35, x + 0.35, -0.45, 0.45, 0.60, 1.05)              # traction motor
    truck.box(-0.7, 0.7, -1.05, 1.05, 0.95, 1.30)                            # bolster
    truck.save("Stock", "DieselTruck")


def steam():
    """Iron Horizon Rail's 4-8-8-4 articulated freight steam engine, our own design in the class of the biggest American
    steam: a long boiler on two engines of eight 70 in drivers each (four cylinders), a two-axle pilot truck, a two-axle
    trailing truck under the firebox, twin stacks, domes, an all-weather cab, and a twelve-wheel tender. Engine 85 ft,
    tender 70 ft. Built around each one's centre, front toward +x; z = 0 is the top of the rail."""
    black, smokebox, steel, glass = Mesh(1.0), Mesh(1.0), Mesh(0.5), Mesh(1.0)
    G = GAUGE / 2
    # wheels: pilot truck, front engine, rear engine, trailing truck
    pilot = [(11.05, 0.457), (9.85, 0.457)]
    front = [(7.45 - 2.03 * k, 0.889) for k in range(4)]
    rear = [(-0.95 - 2.03 * k, 0.889) for k in range(4)]
    trail = [(-9.95, 0.533), (-11.15, 0.533)]
    for x, r in pilot + front + rear + trail:
        steel.cylinder_y(x, r, -G - 0.06, G + 0.06, 0.10)                       # axle
        for side in (-1, 1):
            y = side * (G - 0.04)
            black.cylinder_y(x, r, y - 0.07, y + 0.07, r, 28)                      # wheel
            steel.cylinder_y(x, r, side * (G + 0.07) - 0.02, side * (G + 0.07) + 0.02, r * 0.35, 12)  # crank boss
    # side rods and main rods on each engine, on the outside of the wheels
    for drivers, cyl_x in ((front, 9.05), (rear, 1.25)):
        xs = [x for x, _ in drivers]
        for side in (-1, 1):
            y = side * (G + 0.13)
            steel.box(min(xs) - 0.1, max(xs) + 0.1, y - 0.03, y + 0.03, 0.80, 0.96)    # side rod
            steel.box(xs[1], cyl_x - 0.6, y + side * 0.06 - 0.03, y + side * 0.06 + 0.03, 0.86, 0.98)  # main rod
            # the cylinders, outside the frames, and the valve chest above each
            black.cylinder_x(side * 1.30, 1.02, cyl_x - 0.75, cyl_x + 0.75, 0.44)
            black.box(cyl_x - 0.7, cyl_x + 0.7, side * 1.30 - 0.28, side * 1.30 + 0.28, 1.42, 1.80)
    # frames
    black.box(-9.4, 12.2, -0.62, 0.62, 0.70, 1.55)
    # the pilot (cowcatcher) and front coupler
    black.section(12.2, 13.0, [(-1.45, 0.18), (1.45, 0.18), (1.45, 1.05), (-1.45, 1.05)])
    black.box(12.9, 13.1, -0.16, 0.16, 0.80, 1.10)
    # running boards along each side
    for side in (-1, 1):
        black.box(-8.4, 11.6, side * 1.58 - 0.22, side * 1.58 + 0.02 if side < 0 else side * 1.58 + 0.22, 2.05, 2.12)
    # the boiler: one long barrel, the smokebox at the front, the firebox under the cab
    black.cylinder_x(0.0, 3.30, -6.8, 8.6, 1.18)
    smokebox.cylinder_x(0.0, 3.30, 8.6, 11.9, 1.24)
    smokebox.cylinder_x(0.0, 3.30, 11.9, 11.98, 1.0)                              # smokebox door
    black.box(-10.4, -6.8, -1.42, 1.42, 1.90, 4.35)                                # firebox
    # twin stacks, the domes, the bell, the headlight and its bracket, the air pumps on the smokebox
    for x in (10.35, 11.05):
        black.cylinder_z(x, 0.0, 4.35, 5.05, 0.30)
    black.cylinder_z(4.0, 0.0, 4.30, 4.95, 0.62)                                    # steam dome
    for x in (6.6, -1.6, -4.4):
        black.cylinder_z(x, 0.0, 4.30, 4.80, 0.55)                                 # sand domes
    steel.cylinder_z(2.4, 0.0, 4.40, 4.72, 0.22)                                    # bell
    black.box(11.75, 12.25, -0.32, 0.32, 3.95, 4.55)                                # headlight
    for side in (-1, 1):
        black.cylinder_z(10.6, side * 1.38, 2.2, 3.3, 0.24)                        # air pumps
    # the cab, with its windows, over the firebox
    black.box(-13.0, -9.6, -1.62, 1.62, 2.25, 4.75)
    black.section(-13.05, -9.55, [(-1.66, 4.75), (1.66, 4.75), (1.45, 5.00), (0.5, 5.12), (-0.5, 5.12), (-1.45, 5.00)][::-1])
    for side in (-1, 1):
        y = side * 1.625
        glass.box(-12.6, -11.6, y - 0.01, y + 0.01, 3.5, 4.35)
        glass.box(-11.3, -10.1, y - 0.01, y + 0.01, 3.5, 4.35)
    for y0, y1 in ((-1.3, -0.5), (0.5, 1.3)):
        glass.box(-9.62, -9.58, y0, y1, 4.25, 4.65)
    black.box(-13.0, -12.85, -0.16, 0.16, 0.80, 1.10)                              # drawbar to the tender
    black.save("Stock", "SteamBody")
    smokebox.save("Stock", "SteamSmokebox")
    steel.save("Stock", "SteamRods")
    glass.save("Stock", "SteamGlass")

    # the tender: water tank, coal bunker at the front, on two three-axle trucks
    tender = Mesh(1.0)
    L = 21.5
    tender.box(-L / 2 + 0.3, L / 2 - 0.3, -1.55, 1.55, 1.25, 1.55)                 # frame
    tender.box(-L / 2 + 0.4, L / 2 - 2.0, -1.60, 1.60, 1.55, 4.30)                 # water tank
    tender.section_y(-1.6, 1.6, [(L / 2 - 2.0, 1.55), (L / 2 - 0.6, 1.55), (L / 2 - 0.6, 3.6), (L / 2 - 2.0, 4.6)][::-1])  # coal bunker
    tender.box(L / 2 - 6.5, L / 2 - 2.0, -1.62, 1.62, 4.30, 4.75)                  # coal boards
    for x in (-L / 2 + 0.05, L / 2 - 0.05):
        tender.box(x - 0.3, x + 0.3, -0.16, 0.16, 0.80, 1.10)
    tender.save("Stock", "TenderBody")
    truck = Mesh(0.5)
    for side in (-1, 1):
        y = side * (G + 0.16)
        truck.box(-2.2, 2.2, y - 0.08, y + 0.08, 0.32, 0.82)
    for x in (-1.6, 0.0, 1.6):
        truck.cylinder_y(x, 0.457, -0.80, 0.80, 0.07)
        for side in (-1, 1):
            y = side * (G - 0.05)
            truck.cylinder_y(x, 0.457, y - 0.07, y + 0.07, 0.457, 20)
    truck.box(-0.6, 0.6, -1.0, 1.0, 0.82, 1.20)
    truck.save("Stock", "TenderTruck")


def signal():
    """A color-light block signal, our own simple design: a mast, a black head with three lenses (green over yellow
    over red) and a hood over each, a ladder, a base. The game lights one lens at a time (SignalLamp). Built with the
    mast at the origin, facing an oncoming train along -x (the train comes from -x)."""
    mast, lamp = Mesh(0.5), Mesh(0.5)
    mast.box(-0.45, 0.45, -0.45, 0.45, -0.6, 0.15)                       # concrete base
    mast.cylinder_z(0.0, 0.0, 0.15, 6.2, 0.09, 12)                        # mast
    mast.box(-0.18, -0.12, -0.25, 0.25, 0.4, 5.0)                        # ladder rails (one piece)
    mast.box(-0.42, -0.18, -0.45, 0.45, 4.9, 4.98)                       # platform
    mast.box(-0.36, -0.10, -0.32, 0.32, 4.98, 6.05)                      # the head (backplate behind the lenses)
    mast.box(-0.10, -0.02, -0.55, 0.55, 4.92, 6.11)                      # the target: the black plate behind the head
    for z in (5.82, 5.52, 5.22):                                          # hoods over the lenses
        mast.box(-0.62, -0.36, -0.13, 0.13, z + 0.12, z + 0.14)
    mast.save("Signals", "SignalMast")
    lamp.cylinder_x(0.0, 0.0, -0.38, -0.36, 0.11, 16)                     # one lens, at z = 0; placed three times
    lamp.save("Signals", "SignalLamp")


def freight():
    # A 50 ft boxcar: high box, sliding doors, a roof with a slight crown.
    L = 17.4
    body = Mesh(1.0)
    body.box(-L / 2 + 0.4, L / 2 - 0.4, -1.45, 1.45, 1.10, 1.35)                   # underframe
    body.box(-L / 2 + 0.5, L / 2 - 0.5, -1.42, 1.42, 1.35, 4.40)                   # box
    body.box(-L / 2 + 0.5, L / 2 - 0.5, -1.30, 1.30, 4.40, 4.55)                   # roof
    for side in (-1, 1):
        body.box(-1.8, 1.8, side * 1.42 - 0.04, side * 1.42 + 0.04, 1.40, 4.20)   # doors
    for x in (-L / 2 + 0.05, L / 2 - 0.05):
        body.box(x - 0.3, x + 0.3, -0.15, 0.15, 0.75, 1.05)
    body.save("Stock", "BoxcarBody")

    # A covered hopper: three bays narrowing to outlets underneath, a round-shouldered top.
    L = 18.0
    hop = Mesh(1.0)
    hop.box(-L / 2 + 0.4, L / 2 - 0.4, -0.35, 0.35, 1.10, 1.40)                    # centre sill
    hop.box(-L / 2 + 0.8, L / 2 - 0.8, -1.55, 1.55, 2.2, 4.30)                     # upper body
    hop.box(-L / 2 + 1.0, L / 2 - 1.0, -1.30, 1.30, 4.30, 4.55)                    # roof
    for x in (-5.0, 0.0, 5.0):
        hop.section(x - 2.2, x + 2.2, [(-1.55, 2.2), (-0.35, 0.95), (0.35, 0.95), (1.55, 2.2)][::-1])
    for x in (-L / 2 + 0.05, L / 2 - 0.05):
        hop.box(x - 0.3, x + 0.3, -0.15, 0.15, 0.75, 1.05)
    hop.save("Stock", "HopperBody")

    truck = Mesh(0.5)
    for side in (-1, 1):
        y = side * (GAUGE / 2 + 0.15)
        truck.box(-1.3, 1.3, y - 0.07, y + 0.07, 0.30, 0.75)
    for x in (-0.89, 0.89):
        truck.cylinder_y(x, 0.4572, -0.80, 0.80, 0.06)
        for side in (-1, 1):
            y = side * (GAUGE / 2 - 0.05)
            truck.cylinder_y(x, 0.4572, y - 0.07, y + 0.07, 0.4572, 20)            # 36 in wheels
    truck.box(-0.45, 0.45, -1.0, 1.0, 0.75, 1.05)
    truck.save("Stock", "FreightTruck")


STOCK_TYPE = "IHTypes/IHWind.materialtype"   # Dec 4: our wind type (no wind on stock) so snow settles on roofs and rain wets the paint


def materials():
    material("TrackRails", "metal_basecolor.png", (0.42, 0.36, 0.31), rough=0.55, metal=0.85, normal="metal_normal.png")
    material("TrackTies", "wood_basecolor.png", (0.36, 0.30, 0.25), rough=0.9, normal="wood_normal.png")
    # ballast: the photo-scanned crushed stone (gravel_stones, 2 m across), so it reads as stones, not a grey road
    g = "Scanned/gravel_stones/gravel_stones"
    material("TrackBallast", f"{g}_diff.png", (1.0, 1.0, 1.0), rough=1.0, normal=f"{g}_nor.png", tile=0.5,
             extra={"roughness.textureMap": f"../Textures/{g}_rough.png",
                    "occlusion.diffuseTextureMap": f"../Textures/{g}_ao.png",
                    "parallax.textureMap": f"../Textures/{g}_disp.png", "parallax.factor": 0.04})
    # TerrainSnow and TerrainRock come from photo-scanned sets now: Tools/make_scanned_materials.py
    material("TunnelLining", "concrete_basecolor.png", (0.55, 0.54, 0.52), rough=0.9, normal="concrete_normal.png")
    material("TunnelPortal", "concrete_basecolor.png", (0.68, 0.66, 0.62), rough=0.85, normal="concrete_normal.png")
    # Iron Horizon Rail's own scheme: deep green with a cream nose; black frames; dark glass.
    material("DieselBody", None, (0.06, 0.20, 0.12), rough=0.42, material_type=STOCK_TYPE, version=6)
    material("DieselStripe", None, (0.85, 0.80, 0.62), rough=0.45, material_type=STOCK_TYPE, version=6)
    material("DieselGrille", None, (0.05, 0.055, 0.06), rough=0.6, metal=0.4)
    material("DieselFrame", None, (0.02, 0.02, 0.02), rough=0.7, material_type=STOCK_TYPE, version=6)
    # see-through cab glass (the engineer has to see the road): a light tint, reflections kept
    material("DieselGlass", None, (0.02, 0.03, 0.035), rough=0.05, metal=0.0,
             extra={"opacity.mode": "Blended", "opacity.factor": 0.14, "opacity.alphaSource": "None",
                    "opacity.alphaAffectsSpecular": 1.0, "general.doubleSided": True})
    material("StockTruck", None, (0.03, 0.028, 0.026), rough=0.8, metal=0.3, material_type=STOCK_TYPE, version=6)
    material("SteamBody", None, (0.018, 0.018, 0.02), rough=0.38, material_type=STOCK_TYPE, version=6)
    material("SteamSmokebox", None, (0.20, 0.20, 0.21), rough=0.65, metal=0.2, material_type=STOCK_TYPE, version=6)
    material("SteamRods", None, (0.55, 0.55, 0.56), rough=0.3, metal=0.95)
    material("TenderBody", None, (0.018, 0.018, 0.02), rough=0.4, material_type=STOCK_TYPE, version=6)
    material("SignalMast", None, (0.03, 0.03, 0.03), rough=0.6, metal=0.3)
    # the lenses: lit (glowing) or dark
    for name, col in (("SignalGreen", (0.10, 1.0, 0.45)), ("SignalYellow", (1.0, 0.78, 0.10)), ("SignalRed", (1.0, 0.08, 0.05))):
        material(name, None, tuple(c * 0.3 for c in col), rough=0.2,
                 extra={"emissive.enable": True, "emissive.color": [*col, 1.0], "emissive.intensity": 7.0})
    material("SignalDark", None, (0.03, 0.03, 0.035), rough=0.15)
    # the lake: dark clear water, mirror-smooth with small wind ripples, the bed showing through near the shore
    # Two ripple layers at sizes that never line up (37 m and 6.3 m, the small one turned 37 degrees, from different
    # seeds): one 8 m picture over the whole lake showed as a lattice from any height. (The mesh's UVs are 8 m.)
    material("LakeWater", None, (0.025, 0.05, 0.055), rough=0.05, normal="water_normal.png", tile=round(8 / 37, 4),
             extra={"opacity.mode": "Blended", "opacity.factor": 0.82, "opacity.alphaSource": "None",
                    "opacity.alphaAffectsSpecular": 1.0, "normal.factor": 0.3,
                    "detailLayerGroup.enableDetailLayer": True, "detailLayerGroup.enableNormals": True,
                    "detailLayerGroup.normalDetailMap": "../Textures/water_fine_normal.png",
                    "detailLayerGroup.normalDetailStrength": 0.6,
                    "detailLayerGroup.detailUV.tileU": round(8 / 6.3, 4), "detailLayerGroup.detailUV.tileV": round(8 / 6.3, 4), "detailLayerGroup.detailUV.rotateDegrees": 37.0})
    material("BoxcarBody", None, (0.33, 0.11, 0.07), rough=0.7, material_type=STOCK_TYPE, version=6)
    material("HopperBody", None, (0.55, 0.56, 0.56), rough=0.6, material_type=STOCK_TYPE, version=6)


if __name__ == "__main__":
    what = set(sys.argv[1:]) or {"track", "terrain", "stock", "materials", "signals"}
    if "materials" in what:
        materials()
    if "track" in what:
        track()
        track(30.0, "30")
    if "signals" in what or "stock" in what:
        signal()
    if "stock" in what:
        diesel()
        steam()
        freight()
    if "terrain" in what:
        terrain(line_points())
    if "lake" in what:
        water_normal()
        water_normal(seed=31, name="water_fine_normal", wind_angle=1.1, longest=4)
        lake_water()
    elif "tunnels" in what:   # just the tunnels and their mouths (the terrain gem draws the rest)
        pts = line_points()
        m = Mountain(pts)
        spans = m.tunnels()
        tiles = json.load(open(MODELS / "Terrain" / "tiles.json"))["tiles"]
        tunnel_models(pts, m, spans)
        write_world_header(tiles, spans, mouth_grounds(pts, m, spans))
