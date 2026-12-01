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


# ---------------------------------------------------------------- export helpers

def material(name, base, color=(1, 1, 1), rough=0.8, metal=0.0, normal=None, tile=1.0, extra=None):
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
    json.dump({"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
               "materialTypeVersion": 5, "propertyValues": values}, open(MATERIALS / f"{name}.material", "w"), indent=4)


def export(folder, name, verts, faces, uvs, smooth=False):
    # Keep only the vertices these faces use.
    used = sorted({i for f in faces for i in f})
    if len(used) < len(verts):
        remap = {old: new for new, old in enumerate(used)}
        verts = [verts[i] for i in used]
        uvs = [uvs[i] for i in used]
        faces = [tuple(remap[i] for i in f) for f in faces]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(map(float, v)) for v in verts], [], faces)
    mesh.update()
    layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            layer.data[li].uv = uvs[mesh.loops[li].vertex_index]
    if smooth:
        mesh.shade_smooth()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.data.materials.append(bpy.data.materials.new(name))
    out = MODELS / folder / name
    out.mkdir(parents=True, exist_ok=True)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    obj.rotation_euler[2] = math.pi
    bpy.ops.export_scene.fbx(filepath=str(out / f"{name}.fbx"), use_selection=True, object_types={"MESH"},
                             path_mode="STRIP", axis_forward="-Y", axis_up="Z", apply_scale_options="FBX_SCALE_ALL")
    print(f"{folder}/{name}: {len(verts)} vertices, {len(faces)} faces")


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
    profile = [(-3.3, toe), (-1.9, top - 0.05), (-1.3, top), (1.3, top), (1.9, top - 0.05), (3.3, toe)]
    for k in range(steps):
        x0, x1 = PANEL * k / steps, PANEL * (k + 1) / steps
        for (ya, za), (yb, zb) in zip(profile, profile[1:]):
            j = lambda: rng.uniform(-0.01, 0.01)
            ballast.quad((x0, ya, za + (0 if abs(ya) > 3 else j())), (x0, yb, zb), (x1, yb, zb),
                         (x1, ya, za))
    ballast.save("Track", "TrackBallast" + suffix)


# ---------------------------------------------------------------- the mountain

FORMATION_DROP = 0.185 + 0.016 + 0.03 + 0.178 + 0.30  # top of rail down to the foot of the ballast
TUNNEL_COVER = 14.0      # rock this far above the rails, over at least MIN_TUNNEL, makes a tunnel
MIN_TUNNEL = 60.0
CROWN = 7.2              # tunnel crown above the top of rail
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
    SPURS = [220, 470, 700, 1180, 1450]   # stations (line points, 20 m apart) where a rock spur crosses the line

    def __init__(self, pts):
        from scipy.interpolate import RBFInterpolator
        self.pts = pts
        controls = [(p[0], p[1], p[2] + 2.5) for p in pts[::10]]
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
        self.station = np.arange(len(self.dense)) * (STEP_M / 5)

    def gradient(self, x, y, h=20.0):
        q = np.array([[x + h, y], [x - h, y], [x, y + h], [x, y - h]])
        v = self.base(q)
        return np.array([(v[0] - v[1]) / (2 * h), (v[2] - v[3]) / (2 * h)])

    def natural(self, P):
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
        fade = np.clip((dist - 22.0) / 260.0, 0, 1)
        fade = fade * fade * (3 - 2 * fade)
        h = h + (relief - 0.32) * 300.0 * fade * height_share + relief * np.clip(dist - 300, 0, 2000) * 0.12 * height_share
        for sx, sy, height, up in self.spurs:
            d = P - np.array([sx, sy])
            along = d @ up           # up the mountainside is +
            across = d @ np.array([-up[1], up[0]])
            downhill = np.exp(-np.maximum(-along - 40, 0) ** 2 / 120.0 ** 2)
            uphill = np.exp(-np.maximum(along - 450, 0) ** 2 / 250.0 ** 2)
            h = h + height * np.exp(-(across / 90.0) ** 2) * downhill * uphill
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
        cut = np.maximum(dist - 3.3, 0) * 1.6     # rock cuts, steep
        fill = np.maximum(dist - 3.3, 0) * 0.6    # embankments, 1 in 1.7
        h = np.where(dist <= 3.3, formation, formation + np.clip(nat - formation, -fill, cut))
        in_tunnel = np.zeros(len(P), bool)
        for s0, s1 in spans:
            in_tunnel |= (st > s0 + 4) & (st < s1 - 4)
        h = np.where(in_tunnel, np.maximum(nat, z + CROWN + 3.0), h)
        return h, dist, z, st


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
        snow, rock = [], []
        for a in range(n - 1):
            for b in range(n - 1):
                if hole[a, b] or hole[a + 1, b + 1]:
                    continue
                if skip is not None and skip((xs[a] + xs[a + 1]) / 2, (ys[b] + ys[b + 1]) / 2):
                    continue
                v0 = a * n + b
                dz = max(abs(Z[a + 1, b] - Z[a, b]), abs(Z[a, b + 1] - Z[a, b]), abs(Z[a + 1, b + 1] - Z[a, b]) / 1.414)
                (rock if dz / cell > 0.75 else snow).append((v0, v0 + n, v0 + n + 1, v0 + 1))
        skirt = []
        if skip is None:  # a skirt round a detailed tile hides the seam where it meets the coarse ground
            edges = [(a * n, (a + 1) * n) for a in range(n - 1)] + [(a * n + n - 1, (a + 1) * n + n - 1) for a in range(n - 1)] + \
                    [(b, b + 1) for b in range(n - 1)] + [((n - 1) * n + b, (n - 1) * n + b + 1) for b in range(n - 1)]
            for p, q in edges:
                k = len(verts)
                verts.append((verts[p][0], verts[p][1], verts[p][2] - 12))
                verts.append((verts[q][0], verts[q][1], verts[q][2] - 12))
                uvs += [uvs[p], uvs[q]]
                skirt.append((p, q, k + 1, k))
                skirt.append((p, k, k + 1, q))
        if snow:
            export("Terrain", name + "_Snow", verts, snow + skirt, uvs, smooth=True)
        if rock:
            export("Terrain", name + "_Rock", verts, rock, uvs, smooth=True)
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
    write_world_header(tiles, spans)
    tunnel_models(pts, m, spans)
    return spans


def write_world_header(tiles, spans):
    """What the game spawns: Gem/Source/Game/WorldAssets.h."""
    rows = ",\n".join('        {"%s", %s, %s}' % (t["name"].lower(), str(t["snow"]).lower(), str(t["rock"]).lower()) for t in tiles)
    (ROOT / "Gem" / "Source" / "Game" / "WorldAssets.h").write_text(
        "#pragma once\n// Made by Tools/make_world.py: the mountain's terrain tiles and tunnels. Don't edit by hand.\n\n"
        "namespace IronHorizon::World\n{\n    struct Tile { const char* name; bool snow; bool rock; };\n"
        f"    inline constexpr Tile Tiles[] = {{\n{rows}\n    }};\n"
        f"    inline constexpr int TunnelCount = {len(spans)};\n}}\n")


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
                mesh.quad(*[tuple(x) for x in v][::-1])  # faces inward, seen from inside
            s = s_next
        mesh.save("Tunnels", f"Tunnel{n + 1}_Lining")
        for end, s in (("A", s0), ("B", s1)):
            wall = Mesh(1.0)
            centre, f = station_point(pts, s)
            fwd = np.array([f[0], f[1], 0.0])
            fwd /= np.linalg.norm(fwd)
            side = np.array([-fwd[1], fwd[0], 0.0])
            local = []
            W, H, T = 9.0, 13.0, 1.6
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
                    wall.quad(*[c[i] for i in face])
            wall.save("Tunnels", f"Tunnel{n + 1}_Portal{end}")


# ---------------------------------------------------------------- placeholder rolling stock (until Hearth Forge)

def diesel():
    """A six-axle road diesel of our own design: long hood behind a wide-nose cab, 73 ft over the couplers.
    Body built around its centre; z = 0 is the top of the rail."""
    L = 22.3
    deck = 1.55
    paint, black, glass = Mesh(1.0), Mesh(1.0), Mesh(1.0)
    black.box(-L / 2 + 0.3, L / 2 - 0.3, -1.55, 1.55, deck - 0.30, deck)          # the frame and walkways
    black.box(-3.2, 3.2, -1.25, 1.25, 0.75, deck - 0.30)                           # fuel tank
    paint.box(-L / 2 + 0.9, L / 2 - 6.4, -1.40, 1.40, deck, deck + 2.75)          # the long hood
    paint.box(L / 2 - 6.4, L / 2 - 2.6, -1.55, 1.55, deck, deck + 3.05)           # the cab
    paint.box(L / 2 - 6.35, L / 2 - 2.65, -1.50, 1.50, deck + 3.05, deck + 3.20)  # cab roof
    paint.box(L / 2 - 2.6, L / 2 - 0.9, -1.45, 1.45, deck, deck + 1.55)           # the nose
    black.box(L / 2 - 0.9, L / 2 - 0.3, -1.55, 1.55, deck - 0.8, deck)            # pilot
    black.box(-L / 2 + 0.3, -L / 2 + 0.9, -1.55, 1.55, deck - 0.8, deck)
    black.box(-2.5, 2.5, -0.6, 0.6, deck + 2.75, deck + 3.25)                     # radiator fans housing
    for x in (-L / 2 + 0.05, L / 2 - 0.05):
        black.box(x - 0.3, x + 0.3, -0.15, 0.15, 0.75, 1.05)                       # couplers
    # windows: the windshield and side windows, dark glass set just proud of the paint
    glass.box(L / 2 - 2.62, L / 2 - 2.58, -1.3, -0.15, deck + 1.9, deck + 2.75)
    glass.box(L / 2 - 2.62, L / 2 - 2.58, 0.15, 1.3, deck + 1.9, deck + 2.75)
    for side in (-1, 1):
        y = side * 1.56
        glass.box(L / 2 - 5.9, L / 2 - 3.2, y - 0.01, y + 0.01, deck + 1.9, deck + 2.7)
    # handrails along the walkways
    for side in (-1, 1):
        y = side * 1.5
        black.box(-L / 2 + 1.0, L / 2 - 6.5, y - 0.02, y + 0.02, deck + 0.95, deck + 1.0)
    paint.save("Stock", "DieselBody")
    black.save("Stock", "DieselFrame")
    glass.save("Stock", "DieselGlass")

    truck = Mesh(0.5)
    for side in (-1, 1):
        y = side * (GAUGE / 2 + 0.15)
        truck.box(-2.1, 2.1, y - 0.08, y + 0.08, 0.35, 0.85)                       # side frames
    for x in (-1.75, 0.0, 1.75):
        truck.cylinder_y(x, 0.508, -0.80, 0.80, 0.07)                              # axles
        for side in (-1, 1):
            y = side * (GAUGE / 2 - 0.05)
            truck.cylinder_y(x, 0.508, y - 0.07, y + 0.07, 0.508, 20)             # 40 in wheels
    truck.box(-0.6, 0.6, -1.0, 1.0, 0.85, 1.15)                                    # bolster
    truck.save("Stock", "DieselTruck")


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


def materials():
    material("TrackRails", "metal_basecolor.png", (0.42, 0.36, 0.31), rough=0.55, metal=0.85, normal="metal_normal.png")
    material("TrackTies", "wood_basecolor.png", (0.36, 0.30, 0.25), rough=0.9, normal="wood_normal.png")
    material("TrackBallast", "rock_basecolor.png", (0.62, 0.60, 0.57), rough=0.95, normal="rock_normal.png", tile=1.5)
    material("TerrainSnow", "snow_basecolor.png", (0.93, 0.95, 1.0), rough=0.55, normal="snow_normal.png", tile=0.6)
    material("TerrainRock", "rock_basecolor.png", (0.42, 0.42, 0.44), rough=0.9, normal="rock_normal.png", tile=0.5)
    material("TunnelLining", "concrete_basecolor.png", (0.55, 0.54, 0.52), rough=0.9, normal="concrete_normal.png")
    material("TunnelPortal", "concrete_basecolor.png", (0.68, 0.66, 0.62), rough=0.85, normal="concrete_normal.png")
    # Iron Horizon Rail's own scheme: deep green with a cream nose; black frames; dark glass.
    material("DieselBody", None, (0.06, 0.20, 0.12), rough=0.45)
    material("DieselFrame", None, (0.02, 0.02, 0.02), rough=0.7)
    material("DieselGlass", None, (0.01, 0.015, 0.02), rough=0.08, metal=0.0)
    material("StockTruck", None, (0.03, 0.028, 0.026), rough=0.8, metal=0.3)
    material("BoxcarBody", None, (0.33, 0.11, 0.07), rough=0.7)
    material("HopperBody", None, (0.55, 0.56, 0.56), rough=0.6)


if __name__ == "__main__":
    what = set(sys.argv[1:]) or {"track", "terrain", "stock", "materials"}
    if "materials" in what:
        materials()
    if "track" in what:
        track()
        track(30.0, "30")
    if "stock" in what:
        diesel()
        freight()
    if "terrain" in what:
        terrain(line_points())
