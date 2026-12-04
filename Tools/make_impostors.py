"""Far-away trees: a picture of each kind of tree in each season, rendered from our own tree models (make_trees.py),
for the flat stand-ins the game draws past where the real trees stop (Gem/Source/Game/FarForest.cpp), as most games do.

usage: python3 Tools/make_impostors.py      (bpy, numpy, Pillow; after make_trees.py textures)

Writes Assets/Textures/Trees/far_<season>.png: an atlas, 4 across and 3 down of 256 x 512 cells (kinds in
make_forest.py's order), a tree standing on each cell's bottom edge, transparent round it; and
Assets/World/far_trees.json: each kind's height and width in metres, so the stand-ins are the trees' real size.
Also Assets/Materials/Trees/FarTrees<Season>.material.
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
         "RedMaple", "Cottonwood"]
SEASONS = ["Spring", "Summer", "Autumn", "Winter"]
CELL_W, CELL_H, COLS = 256, 512, 4


def material(tex, alpha, cache):
    if tex in cache:
        return cache[tex]
    m = bpy.data.materials.new(tex)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    img = nt.nodes.new("ShaderNodeTexImage")
    img.image = bpy.data.images.load(str(TEX / f"{tex}.png"))
    nt.links.new(img.outputs["Color"], bsdf.inputs["Base Color"])
    if alpha:
        cut = nt.nodes.new("ShaderNodeMath")
        cut.operation = "GREATER_THAN"
        cut.inputs[1].default_value = 0.5
        nt.links.new(img.outputs["Alpha"], cut.inputs[0])
        nt.links.new(cut.outputs[0], bsdf.inputs["Alpha"])
    bsdf.inputs["Roughness"].default_value = 0.8
    cache[tex] = m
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
    o = bpy.data.objects.new("t", me)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def render(kind, season, out):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    cache = {}
    wood, leaf, H = mt.grow(kind, 100 * KINDS.index(kind))   # the same tree make_trees.py samples as variant 0
    add(wood, material(f"bark_{mt.SPECIES[kind]['bark']}", False, cache))
    add(leaf, material(mt.foliage_texture(kind, season), True, cache))
    xs = np.array([v[0] for v in leaf.v + wood.v])
    ys = np.array([v[1] for v in leaf.v + wood.v])
    W = float(max(np.ptp(xs), np.ptp(ys)) * 1.05)
    size = max(H * 1.02, W * CELL_H / CELL_W)
    sc = bpy.context.scene
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    sc.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = size
    cam.location = (0, -200, size / 2)
    cam.rotation_euler = (math.radians(90), 0, 0)
    sc.camera = cam
    sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
    sun.data.energy = 4.0
    sun.rotation_euler = (math.radians(55), 0, math.radians(20))
    sc.collection.objects.link(sun)
    world = bpy.data.worlds.new("w")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.55, 0.65, 0.8, 1)
    world.node_tree.nodes["Background"].inputs[1].default_value = 1.0
    sc.world = world
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 24
    sc.cycles.device = "CPU"
    sc.cycles.transparent_max_bounces = 128
    sc.render.film_transparent = True
    sc.render.resolution_x, sc.render.resolution_y = CELL_W, CELL_H
    sc.render.image_settings.color_mode = "RGBA"
    sc.render.filepath = str(out)
    bpy.ops.render.render(write_still=True)
    return H, W, size


def main():
    from PIL import Image
    tmp = Path("/tmp/ih_impostors")
    tmp.mkdir(exist_ok=True)
    sizes = {}
    for season in SEASONS:
        atlas = Image.new("RGBA", (CELL_W * COLS, 2048), (0, 0, 0, 0))
        for k, kind in enumerate(KINDS):
            H, W, size = render(kind, season, tmp / f"{kind}_{season}.png")
            im = Image.open(tmp / f"{kind}_{season}.png").convert("RGBA")
            # colour bleeds out under the transparent edge, so mipmaps don't ring the trees in a dark halo
            a = np.asarray(im).astype(np.float32)
            rgb, alpha = a[..., :3], a[..., 3:] / 255
            from scipy.ndimage import grey_dilation
            fill = rgb.copy()
            for _ in range(8):
                grown = np.stack([grey_dilation(fill[..., c] * (alpha[..., 0] > 0.01), size=3) for c in range(3)], -1)
                fill = np.where(alpha > 0.01, rgb, grown)
            im = Image.fromarray(np.concatenate([fill, a[..., 3:]], -1).astype(np.uint8))
            atlas.paste(im, ((k % COLS) * CELL_W, (k // COLS) * CELL_H))
            # the picture covers `size` metres tall; the stand-in quad is that tall, and CELL_W/CELL_H of it wide
            sizes[kind] = {"height": round(size, 2), "width": round(size * CELL_W / CELL_H, 2), "tree": round(H, 2)}
        atlas.save(TEX / f"far_{season.lower()}.png")
        # StandardPBR (Dec 4, the FPS hunt): no light through cards miles off is missed, and the cheaper forward pass
        # takes a good part off the frame (the far forest was about a third of the GPU's frame)
        mt.write_material(f"FarTrees{season}", {k: v for k, v in dict(mt.FOLIAGE, **{"baseColor.textureMap": f"../../Textures/Trees/far_{season.lower()}.png"}).items()
                                                if not k.startswith("subsurfaceScattering")})
    out = ROOT / "Assets" / "World" / "far_trees.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    json.dump({"kinds": KINDS, "cell": [CELL_W, CELL_H], "cols": COLS, "atlas": [CELL_W * COLS, 2048], "sizes": sizes},
              open(out, "w"), indent=1)
    print("far tree pictures for", len(KINDS), "kinds x", len(SEASONS), "seasons")


if __name__ == "__main__":
    main()
