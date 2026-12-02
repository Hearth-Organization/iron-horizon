"""Iron Horizon content: writes one part's mesh as a binary glTF (.glb) the engine's asset processor reads.

Plain Python (no Blender), so the drop-in folder works on any PC with the engine's own Python. Positions come in
Iron Horizon axes (x forward, y left, z up, metres); glTF is y up. Turned half round about z (as the FBX files are)
and then to y up, they're written as (-x, z, y); the engine's import undoes both (checked in game, Dec 1 2026). Triangles share nothing across parts; normals are given or made flat per triangle.
"""
import json
import math
import struct


def _pad(data, fill=b"\0"):
    return data + fill * ((4 - len(data) % 4) % 4)


def _flat_normals(pos, tris):
    nrm = [None] * len(pos)
    for a, b, c in tris:
        ax, ay, az = pos[a]
        bx, by, bz = pos[b]
        cx, cy, cz = pos[c]
        ux, uy, uz = bx - ax, by - ay, bz - az
        vx, vy, vz = cx - ax, cy - ay, cz - az
        nx, ny, nz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
        length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
        n = (nx / length, ny / length, nz / length)
        for i in (a, b, c):
            if nrm[i] is None:
                nrm[i] = n
    return [n or (0.0, 0.0, 1.0) for n in nrm]


LOD_CELLS = (60.0, 18.0)   # lower levels: the part's size over this many cells across, vertices in a cell merged
LOD_MIN_TRIANGLES = 1500   # smaller parts are cheap enough as they are


def lower_detail(positions, triangles, uvs, normals, cells):
    """A cheaper version of a mesh for far away (vertex clustering): vertices in the same small cube become one, and
    triangles that collapse are dropped. Shape and size stay; fine detail goes."""
    import numpy as np
    P = np.asarray(positions, float)
    lo, hi = P.min(0), P.max(0)
    size = max(float(np.max(hi - lo)), 1e-6) / cells
    key = np.floor((P - lo) / size).astype(np.int64)
    key = (key[:, 0] * 1000003 + key[:, 1]) * 1000003 + key[:, 2]
    _, first, cluster = np.unique(key, return_index=True, return_inverse=True)
    count = np.bincount(cluster)
    centre = np.stack([np.bincount(cluster, P[:, k]) / count for k in range(3)], 1)
    T = cluster[np.asarray(triangles, np.int64)]
    keep = (T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])
    T = np.unique(T[keep], axis=0)
    pos = [tuple(c) for c in centre]
    uv = [tuple(uvs[i]) for i in first] if uvs else None
    nrm = [tuple(normals[i]) for i in first] if normals is not None else None
    return pos, [tuple(int(i) for i in t) for t in T], uv, nrm


def write(path, positions, triangles, uvs=None, normals=None, name="part"):
    """positions [(x,y,z)], triangles [(a,b,c)] counter-clockwise seen from outside, uvs [(u,v)] with v up.
    Parts with many triangles get lower levels of detail too (name_lod1, name_lod2), for far away."""
    levels = [(positions, triangles, uvs, normals)]
    if len(triangles) >= LOD_MIN_TRIANGLES:
        for cells in LOD_CELLS:
            low = lower_detail(positions, triangles, uvs, normals, cells)
            if 0 < len(low[1]) < len(levels[-1][1]) * 0.8:
                levels.append(low)
    _write_levels(path, levels, name)


def _write_levels(path, levels, name):
    nodes, meshes, accessors, views, binary = [], [], [], [], b""
    for level, (positions, triangles, uvs, normals) in enumerate(levels):
        part = name if level == 0 else f"{name}_lod{level}"
        acc, binary = _mesh(positions, triangles, uvs, normals, views, accessors, binary)
        meshes.append({"name": part, "primitives": [{"attributes": {"POSITION": acc, "NORMAL": acc + 1, "TEXCOORD_0": acc + 2},
                                                     "indices": acc + 3, "material": 0}]})
        nodes.append({"mesh": level, "name": part})
    doc = {
        "asset": {"version": "2.0", "generator": "Iron Horizon content importer"},
        "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}], "nodes": nodes,
        "materials": [{"name": name, "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.8, 0.8, 1.0]}}],
        "meshes": meshes, "buffers": [{"byteLength": len(binary)}], "bufferViews": views, "accessors": accessors,
    }
    js = _pad(json.dumps(doc, separators=(",", ":")).encode(), b" ")
    total = 12 + 8 + len(js) + 8 + len(binary)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<I4s", len(js), b"JSON") + js)
        f.write(struct.pack("<I4s", len(binary), b"BIN\0") + binary)


def _mesh(positions, triangles, uvs, normals, views, accessors, binary):
    """Adds one mesh's buffers and accessors; returns the index of its first accessor and the grown binary."""
    # turned half round about z first, as Tools/make_world.py turns its FBX files: the engine reads them that way
    pos = [(-float(x), float(z), float(y)) for x, y, z in positions]
    if normals is None:
        nrm = _flat_normals(pos, triangles)
    else:
        nrm = [(-float(x), float(z), float(y)) for x, y, z in normals]
        nrm = [(x / (math.sqrt(x * x + y * y + z * z) or 1), y / (math.sqrt(x * x + y * y + z * z) or 1),
                z / (math.sqrt(x * x + y * y + z * z) or 1)) for x, y, z in nrm]
    tex = [(float(u), 1.0 - float(v)) for u, v in (uvs or [(0.0, 0.0)] * len(pos))]   # glTF's v runs down
    big = len(pos) > 65535
    idx = [i for t in triangles for i in t]
    blobs = [
        b"".join(struct.pack("<3f", *p) for p in pos),
        b"".join(struct.pack("<3f", *n) for n in nrm),
        b"".join(struct.pack("<2f", *t) for t in tex),
        struct.pack("<%d%s" % (len(idx), "I" if big else "H"), *idx),
    ]
    first_view = len(views)
    for i, blob in enumerate(blobs):
        blob = _pad(blob)
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(blob),
                      "target": 34963 if i == 3 else 34962})
        binary += blob
    lo = [min(p[k] for p in pos) for k in range(3)] if pos else [0, 0, 0]
    hi = [max(p[k] for p in pos) for k in range(3)] if pos else [0, 0, 0]
    first = len(accessors)
    accessors += [
        {"bufferView": first_view, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": lo, "max": hi},
        {"bufferView": first_view + 1, "componentType": 5126, "count": len(pos), "type": "VEC3"},
        {"bufferView": first_view + 2, "componentType": 5126, "count": len(pos), "type": "VEC2"},
        {"bufferView": first_view + 3, "componentType": 5125 if big else 5123, "count": len(idx), "type": "SCALAR"},
    ]
    return first, binary
