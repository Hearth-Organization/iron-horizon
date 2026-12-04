"""Middle-distance trees as impostors (Dec 3, 2026), the way big open-world games (and Trainz) draw forests past the
first few hundred feet: each kind of tree photographed from 4 sides (every 45 degrees), with its colour and which way
each bit of it faces (a normal map), so a far tree lit by the game's sun looks like the real model at a fraction of
the cost. The game stands 4 crossed cards per tree (8 triangles), each showing the side it faces; the back of each
card shows the opposite side, so 8 directions in all.

usage: python3 Tools/make_tree_impostors.py      (bpy, numpy, scipy, Pillow; after make_trees.py textures)

Writes, per season, Assets/Textures/Trees/impostor_<season>.png (colour, transparent round the tree) and
impostor_<season>_normal.png (tangent-space normals: x along the card, y up, z out of it), an atlas of 256 x 512 cells,
8 across (two kinds a row, 4 views each); Assets/Materials/Trees/Impostor<Season>.material; and
Assets/World/impostors.json (kinds, views, the cell layout, each kind's card height and width in metres).
"""
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import make_trees as mt  # noqa: E402

ROOT = HERE.parent
TEX = ROOT / "Assets" / "Textures" / "Trees"
KINDS = ["Lodgepole", "Ponderosa", "Spruce", "DouglasFir", "Aspen", "Birch", "RedOak", "WhiteOak", "SugarMaple",
         "RedMaple", "Cottonwood"]   # make_forest.py's first 11 kinds, in its order
SEASONS = ["Spring", "Summer", "Autumn", "Winter"]
VIEWS = 4
CELL_W, CELL_H, COLS = 256, 512, 8
ROWS = math.ceil(len(KINDS) * VIEWS / COLS)


def shader(tex, alpha, kind_of_pass, view_axes):
    """Unlit: the texture's own colour ("colour"), or which way the surface faces in the card's frame ("normal")."""
    m = bpy.data.materials.new(f"{tex}_{kind_of_pass}")
    m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    emit = nt.nodes.new("ShaderNodeEmission")
    img = nt.nodes.new("ShaderNodeTexImage")
    img.image = bpy.data.images.load(str(TEX / f"{tex}.png"), check_existing=True)
    if kind_of_pass == "colour":
        nt.links.new(img.outputs["Color"], emit.inputs["Color"])
    else:
        geo = nt.nodes.new("ShaderNodeNewGeometry")
        # a leaf card seen from behind faces the other way (they're two-sided)
        flip = nt.nodes.new("ShaderNodeVectorMath")
        flip.operation = "SCALE"
        nt.links.new(geo.outputs["Normal"], flip.inputs[0])
        sign = nt.nodes.new("ShaderNodeMath")
        sign.operation = "MULTIPLY_ADD"     # 1 - 2 * backfacing
        sign.inputs[1].default_value = -2.0
        sign.inputs[2].default_value = 1.0
        nt.links.new(geo.outputs["Backfacing"], sign.inputs[0])
        nt.links.new(sign.outputs[0], flip.inputs["Scale"])
        comps = []
        for axis in view_axes:   # tangent (card x), up, toward the camera
            dot = nt.nodes.new("ShaderNodeVectorMath")
            dot.operation = "DOT_PRODUCT"
            nt.links.new(flip.outputs[0], dot.inputs[0])
            dot.inputs[1].default_value = axis
            half = nt.nodes.new("ShaderNodeMath")
            half.operation = "MULTIPLY_ADD"
            half.inputs[1].default_value = 0.5
            half.inputs[2].default_value = 0.5
            nt.links.new(dot.outputs["Value"], half.inputs[0])
            comps.append(half)
        rgb = nt.nodes.new("ShaderNodeCombineXYZ")
        for i, c in enumerate(comps):
            nt.links.new(c.outputs[0], rgb.inputs[i])
        nt.links.new(rgb.outputs[0], emit.inputs["Color"])
    if alpha:
        cut = nt.nodes.new("ShaderNodeMath")
        cut.operation = "GREATER_THAN"
        cut.inputs[1].default_value = 0.5
        nt.links.new(img.outputs["Alpha"], cut.inputs[0])
        mix = nt.nodes.new("ShaderNodeMixShader")
        clear = nt.nodes.new("ShaderNodeBsdfTransparent")
        nt.links.new(cut.outputs[0], mix.inputs["Fac"])
        nt.links.new(clear.outputs[0], mix.inputs[1])
        nt.links.new(emit.outputs[0], mix.inputs[2])
        nt.links.new(mix.outputs[0], out.inputs["Surface"])
    else:
        nt.links.new(emit.outputs[0], out.inputs["Surface"])
    return m


def add(part, mat):
    me = bpy.data.meshes.new("t")
    me.from_pydata([tuple(v) for v in part.v], [], part.f)
    me.update()
    uv = me.uv_layers.new()
    for poly in me.polygons:
        poly.use_smooth = True
        for li in poly.loop_indices:
            uv.data[li].uv = part.uv[me.loops[li].vertex_index]
    if getattr(part, "n", None) is not None and len(part.n) == len(part.v):
        try:
            me.normals_split_custom_set_from_vertices([tuple(n) for n in part.n])
        except Exception:
            pass
    o = bpy.data.objects.new("t", me)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def frame(wood, leaf, H):
    pts = np.array([v for v in leaf.v + wood.v])
    W = float(max(np.ptp(pts[:, 0]), np.ptp(pts[:, 1])) * 1.05)
    return max(H * 1.02, W * CELL_H / CELL_W)


def render(kind, season, view, kind_of_pass, out, grown):
    wood, leaf, H, size = grown
    bpy.ops.wm.read_factory_settings(use_empty=True)
    a = math.radians(45 * view)
    d = (math.cos(a), math.sin(a), 0.0)           # the camera looks along d at the tree
    right = (math.sin(a), -math.cos(a), 0.0)       # the screen's +x
    toward = (-d[0], -d[1], 0.0)
    axes = [right, (0.0, 0.0, 1.0), toward]
    add(wood, shader(f"bark_{mt.SPECIES[kind]['bark']}", False, kind_of_pass, axes))
    if leaf.f:
        add(leaf, shader(mt.foliage_texture(kind, season), True, kind_of_pass, axes))
    sc = bpy.context.scene
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    sc.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = size
    cam.location = (-d[0] * 200, -d[1] * 200, size / 2)
    cam.rotation_euler = (math.radians(90), 0, a - math.radians(90))
    sc.camera = cam
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 8
    sc.cycles.device = "CPU"
    sc.cycles.transparent_max_bounces = 128
    sc.cycles.max_bounces = 0
    sc.render.film_transparent = True
    sc.render.resolution_x, sc.render.resolution_y = CELL_W, CELL_H
    sc.render.image_settings.color_mode = "RGBA"
    sc.view_settings.view_transform = "Standard" if kind_of_pass == "colour" else "Raw"
    sc.render.filepath = str(out)
    bpy.ops.render.render(write_still=True)


def bleed(im):
    """Colour carried out under the transparent edge, so mipmaps don't ring the trees in a dark (or wrong) halo."""
    from PIL import Image
    from scipy.ndimage import grey_dilation
    a = np.asarray(im.convert("RGBA")).astype(np.float32)
    rgb, alpha = a[..., :3], a[..., 3:] / 255
    fill = rgb.copy()
    for _ in range(10):
        grown = np.stack([grey_dilation(fill[..., c] * (alpha[..., 0] > 0.01), size=3) for c in range(3)], -1)
        fill = np.where(alpha > 0.01, rgb, grown)
    return Image.fromarray(np.concatenate([fill, a[..., 3:]], -1).astype(np.uint8))


def main():
    from PIL import Image
    only = set(sys.argv[1:])
    tmp = Path("/tmp/ih_tree_impostors")
    tmp.mkdir(exist_ok=True)
    sizes = {}
    grown = {}
    for kind in KINDS:
        wood, leaf, H = mt.grow(kind, 100 * mt.KINDS.index(kind))   # the tree make_trees.py samples as variant 0
        size = frame(wood, leaf, H)
        grown[kind] = (wood, leaf, H, size)
        sizes[kind] = {"height": round(size, 2), "width": round(size * CELL_W / CELL_H, 2), "tree": round(H, 2)}
    for season in SEASONS:
        if only and season not in only:
            continue
        atlases = {p: Image.new("RGBA", (CELL_W * COLS, CELL_H * ROWS), (0, 0, 0, 0)) for p in ("colour", "normal")}
        for k, kind in enumerate(KINDS):
            for view in range(VIEWS):
                for p in ("colour", "normal"):
                    out = tmp / f"{kind}_{season}_{view}_{p}.png"
                    render(kind, season, view, p, out, grown[kind])
                    cell = k * VIEWS + view
                    atlases[p].paste(bleed(Image.open(out)), ((cell % COLS) * CELL_W, (cell // COLS) * CELL_H))
            print(season, kind, flush=True)
        atlases["colour"].save(TEX / f"impostor_{season.lower()}.png")
        # the normal map keeps no alpha (the colour picture's is the one used)
        atlases["normal"].convert("RGB").save(TEX / f"impostor_{season.lower()}_normal.png")
        # a whole crown, not one leaf: no light through it, so the cheaper StandardPBR (Dec 4, the FPS hunt)
        mt.write_material(f"Impostor{season}", {k: v for k, v in dict(mt.FOLIAGE, **{
            "baseColor.textureMap": f"../../Textures/Trees/impostor_{season.lower()}.png",
            "normal.textureMap": f"../../Textures/Trees/impostor_{season.lower()}_normal.png"}).items()
            if not k.startswith("subsurfaceScattering")})
    out = ROOT / "Assets" / "World" / "impostors.json"
    json.dump({"kinds": KINDS, "views": VIEWS, "cell": [CELL_W, CELL_H], "cols": COLS, "atlas": [CELL_W * COLS, CELL_H * ROWS],
               "sizes": sizes}, open(out, "w"), indent=1)
    print("impostors for", len(KINDS), "kinds,", VIEWS, "views")


if __name__ == "__main__":
    main()
