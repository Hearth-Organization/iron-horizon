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


def write(path, positions, triangles, uvs=None, normals=None, name="part"):
    """positions [(x,y,z)], triangles [(a,b,c)] counter-clockwise seen from outside, uvs [(u,v)] with v up."""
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
    views, offset, binary = [], 0, b""
    for i, blob in enumerate(blobs):
        blob = _pad(blob)
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(blob),
                      "target": 34963 if i == 3 else 34962})
        binary += blob
        offset += len(blob)
    lo = [min(p[k] for p in pos) for k in range(3)] if pos else [0, 0, 0]
    hi = [max(p[k] for p in pos) for k in range(3)] if pos else [0, 0, 0]
    doc = {
        "asset": {"version": "2.0", "generator": "Iron Horizon content importer"},
        "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0, "name": name}],
        "materials": [{"name": name, "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.8, 0.8, 1.0]}}],
        "meshes": [{"name": name, "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                                  "indices": 3, "material": 0}]}],
        "buffers": [{"byteLength": len(binary)}],
        "bufferViews": views,
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": lo, "max": hi},
            {"bufferView": 1, "componentType": 5126, "count": len(pos), "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": len(pos), "type": "VEC2"},
            {"bufferView": 3, "componentType": 5125 if big else 5123, "count": len(idx), "type": "SCALAR"},
        ],
    }
    js = _pad(json.dumps(doc, separators=(",", ":")).encode(), b" ")
    total = 12 + 8 + len(js) + 8 + len(binary)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<I4s", len(js), b"JSON") + js)
        f.write(struct.pack("<I4s", len(binary), b"BIN\0") + binary)
