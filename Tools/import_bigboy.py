"""Brings dailerob's free Union Pacific 4-8-8-4 "Big Boy" (BlendSwap 14538, CC-BY, private build only) into Iron Horizon.

usage: python3 Tools/import_bigboy.py BLEND_FILE OUT_DIR

Drops the floor and the display track, turns it to face +x, scales it to the real engine and tender (132 ft 9 7/8 in
over both, Union Pacific's 4014 fact sheet), splits the engine from the tender, puts each around its own centre with
z = 0 on top of the rail (the game's rule for every car), joins the hundreds of parts into one mesh each, shrinks the
8K paint maps to 4K, and writes OUT_DIR/bigboyengine/bigboyengine.fbx and OUT_DIR/bigboytender/bigboytender.fbx with
their textures beside them. Prints each part's length so the sim's car lengths can match.
"""
import math
import os
import sys

import bpy
import mathutils

# Each of the model's 2015 Cycles node materials, as a plain PBR one the FBX file can carry: (colour, metallic,
# roughness, painted map or None, opacity). The painted maps carry the lettering and number.
LOOKS = {
    'black': ((0.02, 0.02, 0.02), 0.0, 0.6, None, 1.0),
    'black pipe': ((0.02, 0.02, 0.02), 0.2, 0.45, None, 1.0),
    'bell\\': ((0.70, 0.55, 0.22), 1.0, 0.3, None, 1.0),
    'cabin': ((1, 1, 1), 0.0, 0.5, 'cabin', 1.0),
    'connecting rod': ((0.45, 0.45, 0.46), 0.9, 0.35, None, 1.0),
    'generic': ((0.22, 0.22, 0.23), 0.6, 0.5, None, 1.0),
    'glass': ((0.05, 0.07, 0.08), 0.0, 0.05, None, 0.25),
    'mapped_tank': ((1, 1, 1), 0.0, 0.45, 'backTankPaint', 1.0),
    'mapped_tankback': ((0.03, 0.03, 0.03), 0.0, 0.45, None, 1.0),
    'mapped_tankfront': ((1, 1, 1), 0.0, 0.45, 'Tank_front', 1.0),
    'mapped_tender': ((1, 1, 1), 0.0, 0.45, 'Tank_paint2', 1.0),
    'rough black': ((0.03, 0.03, 0.03), 0.0, 0.85, None, 1.0),
    'tank back': ((0.02, 0.02, 0.02), 0.0, 0.5, None, 1.0),
    'tankfront': ((0.33, 0.33, 0.34), 0.3, 0.45, None, 1.0),
    'wheel base color': ((0.04, 0.04, 0.04), 0.2, 0.6, None, 1.0),
    'wheel rim': ((0.50, 0.50, 0.52), 0.9, 0.3, None, 1.0),
    'white_paint': ((0.85, 0.85, 0.85), 0.0, 0.5, None, 1.0),
}


def plain_materials(tex_dir):
    for m in bpy.data.materials:
        look = LOOKS.get(m.name.lower())
        if not look or not m.use_nodes:
            continue
        colour, metal, rough, image, alpha = look
        nt = m.node_tree
        nt.nodes.clear()
        out = nt.nodes.new('ShaderNodeOutputMaterial')
        bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
        nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
        bsdf.inputs['Base Color'].default_value = (*colour, 1.0)
        bsdf.inputs['Metallic'].default_value = metal
        bsdf.inputs['Roughness'].default_value = rough
        bsdf.inputs['Alpha'].default_value = alpha
        if image:
            tex = nt.nodes.new('ShaderNodeTexImage')
            path = os.path.join(tex_dir, image + '.png')
            tex.image = bpy.data.images.load(path, check_existing=True)
            nt.links.new(tex.outputs['Color'], bsdf.inputs['Base Color'])


REAL_LENGTH = 40.47      # m, engine and tender over the couplers
MAX_TEXTURE = 4096


def world_bounds(objs):
    lo = mathutils.Vector((1e9, 1e9, 1e9))
    hi = -lo
    for o in objs:
        for c in o.bound_box:
            w = o.matrix_world @ mathutils.Vector(c)
            lo = mathutils.Vector(map(min, lo, w))
            hi = mathutils.Vector(map(max, hi, w))
    return lo, hi


def centre(o):
    lo, hi = world_bounds([o])
    return (lo + hi) / 2


def prepare(blend, out_dir):
    """Opens the model, cleans it, turns and scales it, splits engine from tender and readies the textures and
    materials. Gives back (engine objects, tender objects, rail top height, texture folder)."""
    bpy.ops.wm.open_mainfile(filepath=blend)
    scene = bpy.context.scene
    for o in list(scene.objects):
        if o.type != 'MESH':
            if o.type in ('CAMERA', 'LIGHT', 'EMPTY'):
                bpy.data.objects.remove(o)
            continue
    meshes = [o for o in scene.objects if o.type == 'MESH']
    # the floor and the display track: anything wearing the track material, and flat planes far bigger than any part
    lo, hi = world_bounds(meshes)
    span = (hi - lo)
    drop = []
    for o in meshes:
        names = {m.name.lower() for m in o.data.materials if m}
        olo, ohi = world_bounds([o])
        size = ohi - olo
        flat = size.z < 0.02 * max(size.x, size.y, 1e-6)
        if 'tracks' in names or (flat and max(size.x, size.y) > 0.6 * max(span.x, span.y)) or not o.visible_get():
            drop.append(o)
    for o in drop:
        bpy.data.objects.remove(o)
    meshes = [o for o in scene.objects if o.type == 'MESH']
    print('dropped', len(drop), 'kept', len(meshes))

    # long axis and which way is the front: the tender is at the back
    lo, hi = world_bounds(meshes)
    span = hi - lo
    axis = 0 if span.x > span.y else 1
    tender_objs = [o for o in meshes if any(m and 'tender' in m.name.lower() for m in o.data.materials)]
    tender_c = sum((centre(o)[axis] for o in tender_objs), 0.0) / max(1, len(tender_objs))
    mid = (lo[axis] + hi[axis]) / 2
    sign = -1.0 if tender_c > mid else 1.0           # +1: the front is toward +axis
    # turn so the front is +x: rotate about z
    angle = {(0, 1.0): 0.0, (0, -1.0): math.pi, (1, 1.0): -math.pi / 2, (1, -1.0): math.pi / 2}[(axis, sign)]
    scale = REAL_LENGTH / span[axis]
    print('axis', 'xy'[axis], 'front', sign, 'model length', round(span[axis], 3), 'scale', round(scale, 4))
    turn = mathutils.Matrix.Rotation(angle, 4, 'Z') @ mathutils.Matrix.Scale(scale, 4)
    for o in meshes:
        o.matrix_world = turn @ o.matrix_world
    bpy.context.view_layer.update()
    # the display track's sleepers: low, flat blocks lying across the track
    ties = []
    for o in meshes:
        olo, ohi = world_bounds([o])
        size = ohi - olo
        if size.z < 0.35 and size.y > 2.0 and size.x < 0.6:
            ties.append(o)
    lowest = min(world_bounds([o])[0].z for o in meshes if o not in ties)
    ties += [o for o in meshes if o not in ties and world_bounds([o])[1].z < lowest + 0.02]
    for o in ties:
        bpy.data.objects.remove(o)
    meshes = [o for o in scene.objects if o.type == 'MESH']
    print('sleepers dropped', len(ties), flush=True)
    lo, hi = world_bounds(meshes)
    again = REAL_LENGTH / (hi.x - lo.x)            # measured again without the sleepers
    for o in meshes:
        o.matrix_world = mathutils.Matrix.Scale(again, 4) @ o.matrix_world
    bpy.context.view_layer.update()
    lo, hi = world_bounds(meshes)
    print('length now', round(hi.x - lo.x, 2), flush=True)
    rail_top = lo.z                                     # the wheels stand on the rail

    # split: the engine and tender only meet at the drawbar, so the cut is where the fewest parts cover the length,
    # looked for between 21 and 30 m back from the front (the engine is about 26 m)
    spans = [(world_bounds([o])[0].x, world_bounds([o])[1].x) for o in meshes]
    front = hi.x
    best, cut = None, None
    x = front - 21.0
    while x > front - 30.0:
        cover = sum(1 for a, b in spans if a <= x <= b)
        if best is None or cover < best:
            best, cut = cover, x
        x -= 0.05
    print('cut at', round(front - cut, 2), 'm from the front, parts across it', best, flush=True)
    engine = [o for o in meshes if centre(o).x >= cut]
    tender = [o for o in meshes if centre(o).x < cut]

    # textures: unpack, shrink to 4K, save beside the models
    tex_dir = os.path.join(out_dir, 'bigboytextures')
    os.makedirs(tex_dir, exist_ok=True)
    from PIL import Image
    Image.MAX_IMAGE_PIXELS = None
    for img in bpy.data.images:
        if img.name in ('Render Result', 'Viewer Node') or not img.packed_file:
            continue
        base = os.path.splitext(os.path.basename(img.filepath or img.name))[0] or img.name
        path = os.path.join(tex_dir, base + '.png')
        raw = path + '.src'
        with open(raw, 'wb') as f:
            f.write(img.packed_file.data)           # the file as it was packed, never decoded here
        with Image.open(raw) as pic:
            if max(pic.size) > MAX_TEXTURE:
                f = MAX_TEXTURE / max(pic.size)
                pic = pic.resize((int(pic.size[0] * f), int(pic.size[1] * f)), Image.LANCZOS)
            pic.save(path)
        os.remove(raw)
        img.filepath = path

    print('STEP textures done', flush=True)
    plain_materials(tex_dir)
    return engine, tender, rail_top, tex_dir


def main(blend, out_dir):
    engine, tender, rail_top, tex_dir = prepare(blend, out_dir)
    results = {}
    for name, objs in (('bigboyengine', engine), ('bigboytender', tender)):
        plo, phi = world_bounds(objs)
        cx = (plo.x + phi.x) / 2
        cy = (plo.y + phi.y) / 2
        for o in objs:
            o.matrix_world = mathutils.Matrix.Translation((-cx, -cy, -rail_top)) @ o.matrix_world
        print('STEP exporting', name, len(objs), 'parts', flush=True)
        folder = os.path.join(out_dir, name)
        os.makedirs(folder, exist_ok=True)
        bpy.ops.object.select_all(action='DESELECT')
        for o in objs:
            o.select_set(True)
            # as Tools/make_world.py does: the engine reads these FBX files turned half round
            o.matrix_world = mathutils.Matrix.Rotation(math.pi, 4, 'Z') @ o.matrix_world
        bpy.context.view_layer.objects.active = objs[0]
        # the parts stay separate (joining 800 of them needs more memory than this machine has); the engine's model
        # builder merges the ones that share a material
        bpy.ops.export_scene.fbx(filepath=os.path.join(folder, name + '.fbx'), use_selection=True,
                                 axis_forward='-Y', axis_up='Z', apply_scale_options='FBX_SCALE_ALL', path_mode='RELATIVE',
                                 object_types={'MESH'}, mesh_smooth_type='FACE', use_tspace=True)
        tris = sum(len(p.vertices) - 2 for o in objs for p in o.data.polygons)
        results[name] = (phi.x - plo.x, phi.y - plo.y, phi.z - rail_top, tris)
        for o in objs:
            o.hide_set(True)
    for name, (length, width, height, tris) in results.items():
        print('PART', name, 'length %.2f width %.2f height %.2f tris %d' % (length, width, height, tris))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
