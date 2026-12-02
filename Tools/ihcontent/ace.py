"""Iron Horizon content compatibility: Train Simulator .ace textures (plain or zlib "SIMISA@F").

Header (after decompression): int 1, options (1 = mipmaps, 16 = raw DXT blocks), width, height, surface format,
channel count, 128 bytes of notes, then per channel (uint64 bits, uint64 kind: 2 mask, 3 red, 4 green, 5 blue,
6 alpha). Uncompressed images then have a table of row offsets (every row of every mip level) and rows where each
channel is stored in turn: 8-bit channels as a byte per pixel, the 1-bit mask as packed bits.
"""
import io
import struct
import zlib

from PIL import Image

RED, GREEN, BLUE, MASK, ALPHA = 3, 4, 5, 2, 6
DXT = {0x12: b"DXT1", 0x14: b"DXT3", 0x16: b"DXT5"}


def _data(raw):
    if raw[:8] == b"SIMISA@F":
        return zlib.decompress(raw[16:])
    if raw[:8] == b"SIMISA@@":
        return raw[16:]
    return raw


def load(path):
    """The top mip level as an RGBA PIL image."""
    d = _data(open(path, "rb").read())
    _sig, options, w, h, fmt, count = struct.unpack_from("<6i", d, 0)
    pos = 24 + 128
    chans = []
    for _ in range(count):
        bits, kind = struct.unpack_from("<QQ", d, pos)
        chans.append((bits, kind))
        pos += 16
    if options & 16:                      # raw DXT blocks: wrap the first level in a DDS header for Pillow
        size = struct.unpack_from("<i", d, pos)[0]
        blocks = d[pos + 4:pos + 4 + size]
        return _dds(w, h, DXT.get(fmt, b"DXT1"), blocks)
    levels = [h]
    if options & 1:
        n = h
        while n > 1:
            n //= 2
            levels.append(n)
    rows = struct.unpack_from("<%di" % sum(levels), d, pos)
    planes = {k: bytearray(w * h) for k in (RED, GREEN, BLUE)}
    planes[ALPHA] = bytearray(b"\xff" * (w * h))
    has_alpha = any(k == ALPHA for _, k in chans)
    for y in range(h):
        p = rows[y]
        for bits, kind in chans:
            if bits == 8:
                line = d[p:p + w]
                p += w
                if kind in planes:
                    planes[kind][y * w:(y + 1) * w] = line
            elif bits == 1:
                nbytes = (w + 7) // 8
                line = d[p:p + nbytes]
                p += nbytes
                if kind == MASK and not has_alpha:
                    a = planes[ALPHA]
                    for x in range(w):
                        if not (line[x >> 3] >> (7 - (x & 7))) & 1:
                            a[y * w + x] = 0
    bands = [Image.frombytes("L", (w, h), bytes(planes[k])) for k in (RED, GREEN, BLUE, ALPHA)]
    return Image.merge("RGBA", bands)


def _dds(w, h, fourcc, blocks):
    header = struct.pack("<4sI", b"DDS ", 124)
    header += struct.pack("<6I", 0x1007 | 0x80000, h, w, len(blocks), 0, 1)
    header += b"\0" * 44
    header += struct.pack("<II4s5I", 32, 4, fourcc, 0, 0, 0, 0, 0)
    header += struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    return Image.open(io.BytesIO(header + blocks)).convert("RGBA")


def open_texture(path):
    """Any texture a Train Simulator / Open Rails vehicle uses (.ace, or .dds/.png Pillow reads itself)."""
    with open(path, "rb") as f:
        head = f.read(8)
    if head.startswith(b"SIMISA"):
        return load(path)
    return Image.open(path)
