"""Iron Horizon content compatibility: binary Train Simulator / Open Rails shapes (.s, "JINX0s1b", plain or zlib).

Turns a binary shape into the same Node tree msts.parse() makes from a text shape, so msts.Shape reads both. Only the
blocks the importer uses are decoded; everything else is skipped by its length.

A binary block: uint16 token, uint16 flags, uint32 length (of what follows), uint8 label length, the label in UTF-16,
then its contents. In the contents every number is 4 bytes and every string is a uint16 length plus UTF-16, so each
block type needs a layout: which values come first, where child blocks sit, which are lists of ints.
"""
import struct
import zlib

from msts import Node

# token number: (name, layout). Layout letters: i int, f float, x flags (written as hex), s string,
# C one child block, * child blocks to the end, I all remaining as ints (a counted int list).
BLOCKS = {
    71: ("shape", "*"),
    7: ("points", "i*"), 2: ("point", "fff"),
    9: ("uv_points", "i*"), 8: ("uv_point", "ff"),
    5: ("normals", "i*"), 3: ("vector", "fff"),
    66: ("matrices", "i*"), 65: ("matrix", "ffffffffffff"),
    14: ("images", "i*"), 13: ("image", "s"),
    16: ("textures", "i*"), 15: ("texture", "iif"),
    72: ("shader_names", "i*"), 129: ("named_shader", "s"),
    55: ("prim_states", "i*"), 54: ("prim_state", "xiCfiiii"), 61: ("tex_idxs", "I"),
    47: ("vtx_states", "i*"), 46: ("vtx_state", "xiiix"),
    31: ("lod_controls", "i*"), 32: ("lod_control", "*"),
    36: ("distance_levels", "i*"), 37: ("distance_level", "*"),
    34: ("distance_level_header", "*"), 35: ("dlevel_selection", "f"), 67: ("hierarchy", "I"),
    38: ("sub_objects", "i*"), 39: ("sub_object", "*"),
    50: ("vertices", "i*"), 48: ("vertex", "xiixx*"), 49: ("vertex_uvs", "I"),
    53: ("primitives", "i*"), 56: ("prim_state_idx", "i"),
    60: ("indexed_trilist", "*"), 63: ("vertex_idxs", "I"),
}


def is_binary(raw):
    return raw[:8] == b"SIMISA@F" or b"JINX0s1b" in raw[:40]


def _body(raw):
    if raw[:8] == b"SIMISA@F":
        raw = zlib.decompress(raw[16:])
    else:
        raw = raw[16:]
    if raw[:8] != b"JINX0s1b":
        raise ValueError("not a binary shape")
    return raw[16:]


def _string(data, pos):
    n = struct.unpack_from("<H", data, pos)[0]
    return data[pos + 2:pos + 2 + 2 * n].decode("utf-16-le", "replace"), pos + 2 + 2 * n


def _block(data, pos, end):
    """One block at pos; returns (Node or None, position after it)."""
    token, _flags, length = struct.unpack_from("<HHI", data, pos)
    pos += 8
    stop = min(pos + length, end)
    label_len = data[pos]
    label = data[pos + 1:pos + 1 + 2 * label_len].decode("utf-16-le", "replace")
    pos += 1 + 2 * label_len
    if token not in BLOCKS:
        return None, stop
    name, layout = BLOCKS[token]
    node = Node(name, label)
    try:
        _contents(node, layout, data, pos, stop)
    except struct.error:
        pass                              # a short block: keep what was read
    return node, stop


def _contents(node, layout, data, pos, stop):
    for kind in layout:
        if pos >= stop:
            return
        if kind == "i":
            node.items.append(str(struct.unpack_from("<i", data, pos)[0])); pos += 4
        elif kind == "x":
            node.items.append("%08x" % struct.unpack_from("<I", data, pos)[0]); pos += 4
        elif kind == "f":
            node.items.append(repr(struct.unpack_from("<f", data, pos)[0])); pos += 4
        elif kind == "s":
            text, pos = _string(data, pos)
            node.items.append(text)
        elif kind == "I":
            while pos + 4 <= stop:
                node.items.append(str(struct.unpack_from("<i", data, pos)[0])); pos += 4
        elif kind == "C":
            child, pos = _block(data, pos, stop)
            if child is not None:
                node.items.append(child)
        elif kind == "*":
            while pos + 9 <= stop:
                child, pos = _block(data, pos, stop)
                if child is not None:
                    node.items.append(child)


def parse(raw):
    data = _body(raw)
    root = Node("root")
    pos = 0
    while pos + 9 <= len(data):
        child, pos = _block(data, pos, len(data))
        if child is not None:
            root.items.append(child)
    return root
