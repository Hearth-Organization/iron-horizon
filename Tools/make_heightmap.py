"""The mountain line's ground as a heightmap for Hearth Engine's terrain (the Terrain gem), from the same Mountain that
make_world.py builds its ground meshes from: the railway's formation, cuttings and embankments, the tunnels' mountains.

usage: python3 Tools/make_heightmap.py [cell metres, default 4]

Writes Assets/Terrain/mountainline/:
  height_gsi.png 16-bit greyscale, one pixel per cell, north (+y) up (_gsi: the engine keeps it as gradient data)
  rock_gsi.png, snow_gsi.png  where bare rock shows (steep ground) and where snow lies (the rest), 0..1
  macro_basecolor.png  the ground's colour from afar (snow, rock, a little shading by height)
  terrain.json   where it lies (min corner, size), the heights 0 and 65535 stand for, the cell, and a hole box at
                 each tunnel mouth (the terrain leaves a gap there for the portal and the bore)
Needs numpy, scipy and Pillow (the engine's Python has them).
"""
import json
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import make_world as mw  # noqa: E402

OUT = mw.ROOT / "Assets" / "Terrain" / "mountainline"


def main(cell=4.0):
    from PIL import Image
    pts = mw.line_points()
    m = mw.Mountain(pts)
    spans = m.tunnels()
    block = 480.0 * 4
    lo = np.floor((pts[:, :2].min(0) - 2400) / block) * block
    hi = np.ceil((pts[:, :2].max(0) + 2400) / block) * block
    nx, ny = int(round((hi[0] - lo[0]) / cell)) + 1, int(round((hi[1] - lo[1]) / cell)) + 1
    print("area %.0f x %.0f m, %d x %d cells of %.1f m, tunnels %d" % (hi[0] - lo[0], hi[1] - lo[1], nx, ny, cell, len(spans)),
          flush=True)
    xs = lo[0] + np.arange(nx) * cell
    heights = np.zeros((ny, nx), np.float32)
    for j in range(ny):                      # a row at a time keeps memory down
        y = lo[1] + j * cell
        P = np.stack([xs, np.full(nx, y)], 1)
        heights[j] = m.ground(P, spans)[0]
        if j % 200 == 0:
            print("row", j, "of", ny, flush=True)
    zmin, zmax = float(heights.min()) - 1.0, float(heights.max()) + 1.0
    q = np.round((heights - zmin) / (zmax - zmin) * 65535).astype(np.uint16)
    OUT.mkdir(parents=True, exist_ok=True)
    Image.fromarray(q[::-1]).save(OUT / "height_gsi.png")   # image rows run top (north) down
    # Steep ground is bare rock, the rest snow (as the old ground meshes did, slope over 0.95), blended over a band so
    # the edge isn't a line; the railway's shelf stays snow.
    gy, gx = np.gradient(heights, cell, cell)
    steep = np.hypot(gx, gy)
    rock = np.clip((steep - 0.75) / 0.4, 0.0, 1.0)
    rock = rock * rock * (3 - 2 * rock)
    for name, mask in (("rock", rock), ("snow", 1.0 - rock)):
        Image.fromarray(np.round(mask * 255).astype(np.uint8)[::-1]).save(OUT / (name + "_gsi.png"))
    snow_colour, rock_colour = np.array([0.90, 0.92, 0.96]), np.array([0.33, 0.31, 0.29])
    colour = snow_colour * (1 - rock[..., None]) + rock_colour * rock[..., None]
    colour *= (0.94 + 0.06 * (heights / max(zmax, 1.0)))[..., None]
    side = 4096
    Image.fromarray(np.round(np.clip(colour, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)[::-1]).resize(
        (side, side), Image.LANCZOS).save(OUT / "macro_basecolor.png")
    # A hole in the ground just behind each tunnel mouth's headwall (which stands 1.6 m thick at the mouth), where the
    # ground climbs over the bore: from the back of the wall 9 m in, as wide as the bore and a little more. The engine's
    # holes are boxes along the world's axes, so each is the box round that turned rectangle.
    holes = []
    for s0, s1 in spans:
        for s, inward in ((s0, 1), (s1, -1)):
            corners = []
            for along in (0.8, 9.8):
                p, d = mw.station_point(pts, s + inward * along)
                fwd = np.array([d[0], d[1]]) / np.hypot(d[0], d[1])
                side = np.array([-fwd[1], fwd[0]])
                for w in (-1, 1):
                    corners.append(p[:2] + side * w * (mw.HALF_WIDTH + 0.6))
            c = np.array(corners)
            p, _ = mw.station_point(pts, s)
            holes.append({"min": [round(float(c[:, 0].min()), 2), round(float(c[:, 1].min()), 2), round(float(p[2]) - 6.0, 2)],
                          "max": [round(float(c[:, 0].max()), 2), round(float(c[:, 1].max()), 2), round(float(p[2]) + 40.0, 2)]})
    meta = {"min": [float(lo[0]), float(lo[1])], "size": [float(hi[0] - lo[0]), float(hi[1] - lo[1])],
            "cell": cell, "pixels": [nx, ny], "height_min": zmin, "height_max": zmax, "tunnels": spans, "holes": holes}
    json.dump(meta, open(OUT / "terrain.json", "w"), indent=1)
    print("heights %.1f .. %.1f m, written to %s" % (zmin, zmax, OUT))


if __name__ == "__main__":
    main(float(sys.argv[1]) if len(sys.argv) > 1 else 4.0)
