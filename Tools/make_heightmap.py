"""The mountain line's ground as a heightmap for Hearth Engine's terrain (the Terrain gem), from the same Mountain that
make_world.py builds its ground meshes from: the railway's formation, cuttings and embankments, the tunnels' mountains.

usage: python3 Tools/make_heightmap.py [pixels across, default 4096]

Writes Assets/Terrain/mountainline/:
  height_gsi16.tif  16-bit greyscale heights, north (+y) up, deflate with a predictor (about 21 MB) (_gsi16: the engine keeps all 16 bits; a PNG or plain _gsi
                    came out 8-bit, terraced in 4 m steps). The engine wants a power of two across: 4096 by default.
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


def main(pixels=4096):
    from PIL import Image
    pts = mw.line_points()
    m = mw.Mountain(pts)
    spans = m.tunnels()
    block = 480.0 * 4
    lo = np.floor((pts[:, :2].min(0) - 2400) / block) * block
    hi = np.ceil((pts[:, :2].max(0) + 2400) / block) * block
    nx = ny = int(pixels)
    size = hi - lo
    cell = float(size[0]) / nx                # each pixel covers a cell; its height is taken at the cell's middle
    print("area %.0f x %.0f m, %d x %d cells of %.1f m, tunnels %d" % (hi[0] - lo[0], hi[1] - lo[1], nx, ny, cell, len(spans)),
          flush=True)
    xs = lo[0] + (np.arange(nx) + 0.5) * cell
    heights = np.zeros((ny, nx), np.float32)
    for j in range(ny):                      # a row at a time keeps memory down
        y = lo[1] + (j + 0.5) * cell
        P = np.stack([xs, np.full(nx, y)], 1)
        heights[j] = m.ground(P, spans)[0]
        if j % 200 == 0:
            print("row", j, "of", ny, flush=True)
    zmin, zmax = float(heights.min()) - 1.0, float(heights.max()) + 1.0
    q = np.round((heights - zmin) / (zmax - zmin) * 65535).astype(np.uint16)
    OUT.mkdir(parents=True, exist_ok=True)
    for old in ("height.png", "height_gsi.png"):
        (OUT / old).unlink(missing_ok=True)
    Image.fromarray(q[::-1]).save(OUT / "height_gsi16.tif", compression="tiff_adobe_deflate", tiffinfo={317: 2})   # image rows run top (north) down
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
    Image.fromarray(np.round(np.clip(colour, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)[::-1]).save(OUT / "macro_basecolor.png")
    # A hole in the ground round each tunnel mouth, where make_world.py's fine mouth ground lies instead (the rock cut
    # ends in a sheer face over the headwall, finer than this grid can draw). The engine's holes are boxes along the
    # world's axes, as the mouth pieces are.
    holes = [{"min": t["min"], "max": t["max"]} for t in json.load(open(mw.MODELS / "Tunnels" / "mouths.json"))]
    meta = {"min": [float(lo[0]), float(lo[1])], "size": [float(size[0]), float(size[1])],
            "cell": cell, "pixels": [nx, ny], "height_min": zmin, "height_max": zmax, "tunnels": spans, "holes": holes}
    json.dump(meta, open(OUT / "terrain.json", "w"), indent=1)
    print("heights %.1f .. %.1f m, written to %s" % (zmin, zmax, OUT))


if __name__ == "__main__":
    main(int(sys.argv[1]) if len(sys.argv) > 1 else 4096)
