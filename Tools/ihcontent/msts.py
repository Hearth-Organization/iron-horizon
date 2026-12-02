"""Iron Horizon content compatibility: Microsoft Train Simulator / Open Rails shapes (.s).

Reads a .s shape (the text kind, UTF-16 or ASCII; the binary kind is read by msts_binary.py into the same tree) and
gives back its parts: one mesh per matrix (the body, each wheelset, each truck, the rods ...) in that part's own space,
the parts' hierarchy and rest positions, and which texture each piece of mesh uses.

MSTS axes: x to the left of the vehicle seen from behind it... in practice x across, y up, z forward, left-handed.
Iron Horizon: x forward, y left, z up, right-handed; metres both. So ours = (z, -x, y), and the triangle winding flips.
"""
import math
import os
import re

TOKEN = re.compile(r'"(?:[^"\\]|\\.)*"|\(|\)|[^\s()"]+')


LABELLED = {"matrix", "prim_state"}   # "matrix WHEELS11 (" and "prim_state 02_-_Default (": a type and a label


class Node:
    __slots__ = ("name", "label", "items")

    def __init__(self, name, label=""):
        self.name = name.lower()
        self.label = label
        self.items = []

    def nodes(self, name=None):
        return [i for i in self.items if isinstance(i, Node) and (name is None or i.name == name)]

    def node(self, name):
        for i in self.items:
            if isinstance(i, Node) and i.name == name:
                return i
        return None

    def values(self):
        return [i for i in self.items if not isinstance(i, Node)]

    def floats(self):
        return [float(v) for v in self.values()]


def read_text(path):
    raw = open(path, "rb").read()
    if raw[:2] in (b"\xff\xfe", b"\xfe\xff"):
        text = raw.decode("utf-16")
    else:
        text = raw.decode("latin-1")
    if text.startswith("SIMISA@"):
        text = text[text.index("\n") + 1:] if "\n" in text else text[32:]
    return text


def parse(text):
    """Text shape to a tree of Nodes."""
    root = Node("root")
    stack = [root]
    pending = None
    for m in TOKEN.finditer(text):
        tok = m.group(0)
        if tok == "(":
            items = stack[-1].items
            name, label = "", ""
            if pending is not None:
                items.pop()                      # the name was added as a value; take it back
                name = pending
                if items and not isinstance(items[-1], Node) and str(items[-1]).lower() in LABELLED:
                    label, name = name, items.pop()
            node = Node(name, label)
            items.append(node)
            stack.append(node)
            pending = None
        elif tok == ")":
            if len(stack) > 1:
                stack.pop()
            pending = None
        else:
            if tok.startswith('"'):
                tok = tok[1:-1]
            stack[-1].items.append(tok)
            pending = tok
    return root


def load_tree(path):
    """A .s shape, text or binary, as a Node tree."""
    raw = open(path, "rb").read()
    import msts_binary
    if msts_binary.is_binary(raw):
        return msts_binary.parse(raw)
    return parse(read_text(path))


def to_ours(x, y, z):
    return (z, -x, y)


def mat_from(values):
    """MSTS matrix ( m11 m12 m13 m21 m22 m23 m31 m32 m33 tx ty tz ): rows are the part's x, y, z axes, then where it is."""
    v = [float(a) for a in values[:12]]
    return [v[0:3], v[3:6], v[6:9], v[9:12]]


def mat_mul(a, b):
    """a then b (row-vector convention: p' = p * a * b)."""
    r = [[0.0] * 3 for _ in range(3)]
    for i in range(3):
        for j in range(3):
            r[i][j] = sum(a[i][k] * b[k][j] for k in range(3))
    t = [sum(a[3][k] * b[k][j] for k in range(3)) + b[3][j] for j in range(3)]
    return r + [t]


def apply(m, p):
    return [p[0] * m[0][j] + p[1] * m[1][j] + p[2] * m[2][j] + m[3][j] for j in range(3)]


class Shape:
    def __init__(self, path):
        self.path = path
        tree = load_tree(path)
        shape = tree.node("shape") or tree
        self.points = [n.floats() for n in shape.node("points").nodes("point")]
        self.uvs = [n.floats() for n in shape.node("uv_points").nodes("uv_point")]
        self.normals = [n.floats() for n in shape.node("normals").nodes("vector")]
        self.matrix_names = []
        self.matrices = []
        for m in shape.node("matrices").nodes("matrix"):
            self.matrix_names.append(m.label.lower())
            self.matrices.append(mat_from(m.values()))
        self.images = [n.values()[0] for n in shape.node("images").nodes()] if shape.node("images") else []
        self.textures = [int(n.values()[0]) for n in shape.node("textures").nodes("texture")] if shape.node("textures") else []
        self.shaders = [n.values()[0] for n in shape.node("shader_names").nodes()] if shape.node("shader_names") else []
        # prim_state: flags shader tex_idxs(...) zbias vtx_state alphatest lightcfg zbufmode
        self.prim_states = []
        for ps in shape.node("prim_states").nodes("prim_state"):
            vals = ps.values()
            tex = ps.node("tex_idxs")
            texs = [int(v) for v in tex.values()[1:]] if tex else []
            # after the name (optional) come flags, shader index, then (tex_idxs), then zbias, vtx_state, alphatest, ...
            nums = [v for v in vals if re.match(r"^-?[0-9a-fA-F.e+-]+$", v)]
            shader = int(nums[1]) if len(nums) > 1 else 0
            tail = nums[2:]
            vtx_state = int(float(tail[1])) if len(tail) > 1 else 0
            alpha = int(float(tail[2])) if len(tail) > 2 else 0
            self.prim_states.append({"shader": shader, "tex": texs, "vtx_state": vtx_state, "alphatest": alpha})
        self.vtx_states = []
        for vs in shape.node("vtx_states").nodes("vtx_state"):
            nums = vs.values()
            self.vtx_states.append({"matrix": int(nums[1]) if len(nums) > 1 else 0})
        # the most detailed distance level
        lods = shape.node("lod_controls").nodes("lod_control")[0]
        levels = lods.node("distance_levels").nodes("distance_level")
        level = levels[0]
        hdr = level.node("distance_level_header")
        self.parents = [int(v) for v in hdr.node("hierarchy").values()[1:]]
        self.sub_objects = level.node("sub_objects").nodes("sub_object")
        self.animations = shape.node("animations")

    def world_matrix(self, i):
        m = self.matrices[i]
        p = self.parents[i] if i < len(self.parents) else -1
        guard = 0
        while p >= 0 and guard < 64:
            m = mat_mul(m, self.matrices[p])
            p = self.parents[p] if p < len(self.parents) else -1
            guard += 1
        return m

    def texture_file(self, prim_state):
        texs = self.prim_states[prim_state]["tex"]
        if not texs:
            return None
        t = texs[0]
        if t >= len(self.textures):
            return None
        img = self.textures[t]
        return self.images[img] if img < len(self.images) else None

    def meshes(self):
        """{matrix index: {texture file: (positions, normals, uvs, triangles)}} with positions in that part's own space,
        already in Iron Horizon axes."""
        out = {}
        for so in self.sub_objects:
            verts = so.node("vertices").nodes("vertex")
            vdata = []
            for v in verts:
                nums = v.values()
                point, normal = int(nums[1]), int(nums[2])
                uvn = v.node("vertex_uvs")
                uv = int(uvn.values()[1]) if uvn and len(uvn.values()) > 1 else -1
                vdata.append((point, normal, uv))
            current = 0
            for item in so.node("primitives").items:
                if not isinstance(item, Node):
                    continue
                if item.name == "prim_state_idx":
                    current = int(item.values()[0])
                elif item.name == "indexed_trilist":
                    idx = [int(v) for v in item.node("vertex_idxs").values()[1:]]
                    ps = self.prim_states[current]
                    vs = self.vtx_states[ps["vtx_state"]] if ps["vtx_state"] < len(self.vtx_states) else {"matrix": 0}
                    tex = self.texture_file(current)
                    part = out.setdefault(vs["matrix"], {})
                    shader = self.shaders[ps["shader"]].lower() if ps["shader"] < len(self.shaders) else ""
                    see_through = bool(ps["alphatest"]) or shader.startswith("blend")
                    pos, nrm, uvs, tris = part.setdefault((tex, see_through), ([], [], [], []))
                    remap = {}
                    for k in range(0, len(idx) - 2, 3):
                        tri = []
                        for vi in idx[k:k + 3]:
                            if vi not in remap:
                                p, n, u = vdata[vi]
                                remap[vi] = len(pos)
                                x, y, z = self.points[p]
                                pos.append(to_ours(x, y, z))
                                nx, ny, nz = self.normals[n] if n < len(self.normals) else (0, 1, 0)
                                nrm.append(to_ours(nx, ny, nz))
                                uvs.append(tuple(self.uvs[u]) if 0 <= u < len(self.uvs) else (0.0, 0.0))
                            tri.append(remap[vi])
                        tris.append((tri[0], tri[2], tri[1]))   # handedness flips, so does the winding
        return out

    def rest_position(self, i):
        """Where part i sits on the vehicle (its origin), in Iron Horizon axes."""
        m = self.world_matrix(i)
        return to_ours(*m[3])

    def part_axes(self, i):
        """Part i's rotation in Iron Horizon axes, as 3 basis vectors (its x, y, z) in vehicle space."""
        m = self.world_matrix(i)
        # MSTS rows are the part's own x (across), y (up), z (forward) axes; ours: x = its z, y = -its x, z = its y
        fx, fy, fz = to_ours(*m[2]), [-c for c in to_ours(*m[0])], to_ours(*m[1])
        return fx, fy, fz
