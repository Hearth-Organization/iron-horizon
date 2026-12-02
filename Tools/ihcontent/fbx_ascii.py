"""Iron Horizon content compatibility: text (ASCII) FBX files, which Blender can't import.

Reads the node tree, then gives back every mesh in world space with its polygons, UVs and per-polygon materials, and
every material's colour and see-through-ness. The models' transforms (translation, rotation, scale, pre-rotation and
geometric offsets) and the scene's unit scale are applied; axes are left as the file has them (see scene()).
"""
import math
import re

import numpy as np

TOKEN = re.compile(r'"(?:[^"\\]|\\.)*"|[{}:,]|;[^\n]*|\*?[^\s{}:,";]+')


class Node:
    __slots__ = ("name", "props", "children")

    def __init__(self, name):
        self.name = name
        self.props = []
        self.children = []

    def child(self, name):
        for c in self.children:
            if c.name == name:
                return c
        return None

    def all(self, name):
        return [c for c in self.children if c.name == name]


def _value(tok):
    if tok.startswith('"'):
        return tok[1:-1]
    try:
        return int(tok)
    except ValueError:
        try:
            return float(tok)
        except ValueError:
            return tok


def parse(text):
    """Tokens to a tree. Each node: 'Name: v1, v2, ... { children }'; arrays '*N { a: 1,2,3 }' land as an 'a' child."""
    toks = [t for t in TOKEN.findall(text) if not t.startswith(";")]
    root = Node("root")
    stack = [root]
    i, n = 0, len(toks)
    current = None
    while i < n:
        t = toks[i]
        if t == "}":
            stack.pop()
            current = None
            i += 1
            continue
        if t == "{":
            if current is None:
                current = Node("")
                stack[-1].children.append(current)
            stack.append(current)
            current = None
            i += 1
            continue
        if i + 1 < n and toks[i + 1] == ":":
            current = Node(t)
            stack[-1].children.append(current)
            i += 2
            if t == "a":
                # a big number list: read straight to the closing brace
                j = i
                while j < n and toks[j] != "}":
                    j += 1
                nums = [x for x in toks[i:j] if x != ","]
                current.props = np.array(nums, dtype=np.float64)
                i = j
                current = None
            continue
        if t == ",":
            i += 1
            continue
        if current is not None:
            if t.startswith("*"):
                i += 1
                continue
            current.props.append(_value(t))
        i += 1
    return root


def _p70(node):
    out = {}
    p = node.child("Properties70") if node else None
    if p:
        for c in p.all("P"):
            if c.props:
                out[c.props[0]] = c.props[4:]
    return out


def _rot(deg):
    """Euler XYZ degrees (FBX's default order) as a 3x3 matrix applied as R @ v."""
    x, y, z = (math.radians(a) for a in deg)
    rx = np.array([[1, 0, 0], [0, math.cos(x), -math.sin(x)], [0, math.sin(x), math.cos(x)]])
    ry = np.array([[math.cos(y), 0, math.sin(y)], [0, 1, 0], [-math.sin(y), 0, math.cos(y)]])
    rz = np.array([[math.cos(z), -math.sin(z), 0], [math.sin(z), math.cos(z), 0], [0, 0, 1]])
    return rz @ ry @ rx


def _local(props):
    m = np.eye(4)
    t = props.get("Lcl Translation", [0, 0, 0])
    r = props.get("Lcl Rotation", [0, 0, 0])
    s = props.get("Lcl Scaling", [1, 1, 1])
    pre = props.get("PreRotation", [0, 0, 0])
    m[:3, :3] = _rot(pre) @ _rot(r) @ np.diag([float(v) for v in s])
    m[:3, 3] = [float(v) for v in t]
    return m


def _geometric(props):
    m = np.eye(4)
    t = props.get("GeometricTranslation", [0, 0, 0])
    r = props.get("GeometricRotation", [0, 0, 0])
    s = props.get("GeometricScaling", [1, 1, 1])
    m[:3, :3] = _rot(r) @ np.diag([float(v) for v in s])
    m[:3, 3] = [float(v) for v in t]
    return m


def scene(path):
    """{'unit': metres per file unit, 'up': axis index, 'meshes': [...], 'materials': {id: {...}}}.

    Each mesh: name, the path of model names above it, world positions (file axes, metres), polygons (lists of vertex
    indices), per-corner UVs (or None), per-polygon material ids.
    """
    tree = parse(open(path, encoding="utf-8", errors="replace").read())
    settings = _p70(tree.child("GlobalSettings"))
    unit = float(settings.get("UnitScaleFactor", [1.0])[0]) / 100.0       # FBX units are centimetres times this
    up = int(settings.get("UpAxis", [1])[0])
    objects = tree.child("Objects")
    models, geometries, materials = {}, {}, {}
    for c in objects.children:
        if not c.props:
            continue
        oid = c.props[0]
        if c.name == "Model":
            models[oid] = {"name": str(c.props[1]).split("::")[-1], "type": c.props[2], "props": _p70(c), "parent": None,
                           "geometry": None, "materials": []}
        elif c.name == "Geometry" and c.props[2] == "Mesh":
            geometries[oid] = c
        elif c.name == "Material":
            p = _p70(c)
            colour = [float(v) for v in p.get("DiffuseColor", p.get("Diffuse", [0.8, 0.8, 0.8]))[:3]]
            opacity = p.get("Opacity")
            transparency = float(p.get("TransparencyFactor", [0])[0])
            alpha = float(opacity[0]) if opacity and float(opacity[0]) > 0 else 1.0 - transparency
            materials[oid] = {"name": str(c.props[1]).split("::")[-1], "colour": colour, "alpha": max(0.0, min(1.0, alpha))}
    for c in tree.child("Connections").all("C"):
        if len(c.props) < 3 or c.props[0] != "OO":
            continue
        child, parent = c.props[1], c.props[2]
        if child in models and (parent in models or parent == 0):
            models[child]["parent"] = parent if parent else None
        elif child in geometries and parent in models:
            models[parent]["geometry"] = child
        elif child in materials and parent in models:
            models[parent]["materials"].append(child)

    def world(mid):
        m = models[mid]
        if "world" not in m:
            local = _local(m["props"])
            m["world"] = world(m["parent"]) @ local if m["parent"] in models else local
        return m["world"]

    def path_of(mid):
        names = []
        while mid in models:
            names.append(models[mid]["name"])
            mid = models[mid]["parent"]
        return list(reversed(names))

    meshes = []
    for mid, m in models.items():
        gid = m["geometry"]
        if gid is None:
            continue
        g = geometries[gid]
        verts = np.asarray(g.child("Vertices").child("a").props).reshape(-1, 3)
        index = np.asarray(g.child("PolygonVertexIndex").child("a").props).astype(np.int64)
        mat = world(mid) @ _geometric(m["props"])
        pos = (np.c_[verts, np.ones(len(verts))] @ mat.T)[:, :3] * unit
        polys, poly = [], []
        for k in index:
            if k < 0:
                poly.append(-k - 1)
                polys.append(poly)
                poly = []
            else:
                poly.append(int(k))
        uvs = None
        le = g.child("LayerElementUV")
        if le is not None and le.child("UV") is not None:
            uv = np.asarray(le.child("UV").child("a").props).reshape(-1, 2)
            mapping = le.child("MappingInformationType").props[0]
            ref = le.child("ReferenceInformationType").props[0]
            if ref == "IndexToDirect" and le.child("UVIndex") is not None:
                idx = np.asarray(le.child("UVIndex").child("a").props).astype(np.int64)
            else:
                idx = None
            if mapping == "ByPolygonVertex":
                uvs = uv[idx] if idx is not None else uv
            elif mapping in ("ByVertice", "ByVertex", "ByControlPoint"):
                flat = np.array([v for p in polys for v in p])
                uvs = (uv[idx] if idx is not None else uv)[flat]
        mats = [0] * len(polys)
        lm = g.child("LayerElementMaterial")
        if lm is not None and lm.child("Materials") is not None:
            a = np.asarray(lm.child("Materials").child("a").props).astype(np.int64)
            if lm.child("MappingInformationType").props[0] == "AllSame" or len(a) == 1:
                mats = [int(a[0])] * len(polys)
            else:
                mats = [int(v) for v in a[:len(polys)]]
        mat_ids = [m["materials"][i] if i < len(m["materials"]) else None for i in mats]
        meshes.append({"name": m["name"], "path": path_of(mid), "positions": pos, "polygons": polys, "uvs": uvs,
                       "materials": mat_ids})
    return {"unit": unit, "up": up, "meshes": meshes, "materials": materials}
