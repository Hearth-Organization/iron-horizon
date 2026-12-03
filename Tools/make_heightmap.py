"""The mountain line's ground as a heightmap for Hearth Engine's terrain (the Terrain gem), from the same Mountain that
make_world.py builds its ground meshes from: the railway's formation, cuttings and embankments, the tunnels' mountains.

usage: python3 Tools/make_heightmap.py [pixels across, default 4096] [masks: keep the heights, redo the ground kinds]

Writes Assets/Terrain/mountainline/:
  height_gsi16.tif  16-bit greyscale heights, north (+y) up, deflate with a predictor (about 21 MB) (_gsi16: the engine keeps all 16 bits; a PNG or plain _gsi
                    came out 8-bit, terraced in 4 m steps). The engine wants a power of two across: 4096 by default.
  rock_gsi.png, snow_gsi.png, shore_gsi.png, forest_gsi.png, meadow_gsi.png  what the ground is where, 0..1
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


def main(pixels=4096, masks_only=False):
    from PIL import Image
    pts = mw.line_points()
    m = mw.Mountain(pts)
    spans = m.tunnels()
    lo, size, cell = mw.heightmap_grid(pts, pixels)   # each pixel covers a cell; its height is taken at its middle
    hi = lo + size
    nx = ny = int(pixels)
    print("area %.0f x %.0f m, %d x %d cells of %.1f m, tunnels %d" % (hi[0] - lo[0], hi[1] - lo[1], nx, ny, cell, len(spans)),
          flush=True)
    xs = lo[0] + (np.arange(nx) + 0.5) * cell
    heights = np.zeros((ny, nx), np.float32)
    if masks_only:   # the heights as they are: just what the ground is made of again
        import make_forest as mf
        heights = mf.load_heights()[0].astype(np.float32)
    for j in range(ny if masks_only else 0, ny):                      # a row at a time keeps memory down
        y = lo[1] + (j + 0.5) * cell
        P = np.stack([xs, np.full(nx, y)], 1)
        heights[j] = m.ground(P, spans)[0]
        if j % 200 == 0:
            print("row", j, "of", ny, flush=True)
    zmin, zmax = float(heights.min()) - 1.0, float(heights.max()) + 1.0
    if masks_only:   # the same scale the height file was written with
        old = json.load(open(OUT / "terrain.json"))
        zmin, zmax = old["height_min"], old["height_max"]
    q = np.round((heights - zmin) / (zmax - zmin) * 65535).astype(np.uint16)
    OUT.mkdir(parents=True, exist_ok=True)
    for old in ("height.png", "height_gsi.png"):
        (OUT / old).unlink(missing_ok=True)
    if not masks_only:
        Image.fromarray(q[::-1]).save(OUT / "height_gsi16.tif", compression="tiff_adobe_deflate", tiffinfo={317: 2})   # image rows run top (north) down
    # What the ground is: bare rock where steep; snow above the alpine line; forest floor under the trees
    # (Tools/make_forest.py's density); gravel on the lake's shore and bed; meadow grass everywhere else. Each blends
    # over a band so no edge is a line. (The seasons swap the meadow and forest materials, and snow covers all in winter.)
    import make_forest as mf
    density, _, dist, inside, steep = mf.fields(heights, lo, cell, pts)
    rock = mf.smooth((steep - 0.75) / 0.4)
    alpine = mf.smooth((heights - 850.0) / 90.0) * (1 - rock)
    shore = mf.smooth((inside + 5.0) / 3.0) * (1 - rock)   # a narrow beach, then the lake bed
    forest = mf.smooth((density - 0.15) / 0.3) * (1 - rock) * (1 - alpine) * (1 - shore)
    meadow = np.clip(1 - rock - alpine - shore - forest, 0, 1)
    masks = {"rock": rock, "snow": alpine, "shore": shore, "forest": forest, "meadow": meadow}
    for name, mask in masks.items():
        Image.fromarray(np.round(mask * 255).astype(np.uint8)[::-1]).save(OUT / (name + "_gsi.png"))
    # From afar (the colour map, Frostbite's "colormap"): each surface's own scanned colour, so near and far match,
    # with real variation laid over it: dry and green patches in the meadows, greener in the wet hollows and by the
    # water, darker under thick trees, lichen-dark and pale rock, and a large slow variation so no two hillsides match.
    scan = json.load(open(mw.ROOT / "Assets" / "World" / "scanned_colours.json"))
    c = lambda k: np.array(scan[k], np.float32)
    ny_, nx_ = heights.shape
    xs_ = (lo[0] + (np.arange(nx_) + 0.5) * cell).astype(np.float64)

    def noise(seed, scale):
        """value noise over the whole map, a band of rows at a time (all at once runs out of memory)"""
        out = np.zeros(heights.shape, np.float32)
        for j0 in range(0, ny_, 256):
            ys_ = lo[1] + (np.arange(j0, min(j0 + 256, ny_)) + 0.5) * cell
            X, Y = np.meshgrid(xs_, ys_)
            out[j0:j0 + len(ys_)] = mw.value_noise(X.ravel(), Y.ravel(), seed, scale).reshape(X.shape)
        return out
    dry = np.clip(noise(201, 260) * 1.5 + 0.2 - mf.smooth((inside + 300.0) / 300.0) * 0.6, 0, 1)
    # and smaller patches of each inside the big ones, and steep sunny slopes drier
    dry = np.clip(dry + 0.35 * noise(206, 60) + 0.12 * mf.smooth((steep - 0.35) / 0.4), 0, 1)[..., None]
    # Grass seen from afar is the blades, not the soil between them (which is what the close-up scan's average is:
    # it gave khaki-brown meadows): real summer mountain meadows, lush green to dry gold (sRGB 86,104,48 / 124,118,66)
    lin = lambda r, g, b: (np.array([r, g, b], np.float32) / 255) ** 2.2
    meadow_c = lin(86, 104, 48) * (1 - dry) + lin(124, 118, 66) * dry
    # a forest from afar is mostly canopy (dark green) with the floor showing through the gaps
    canopy = np.array([0.035, 0.06, 0.03], np.float32)
    thick = np.clip(density, 0, 1)[..., None]
    # needle litter and duff, browner than green; a little canopy shade (the far stand-in trees, out to 9 km, are the
    # canopy now: at full canopy colour the ground under the trees came out near black, and so did the trunks' feet)
    # (Dec 2: the floor near the camera takes this colour too, the scan only adding its detail, so it's the scans' own
    # warm needle-and-leaf brown; the grey-brown it was read navy under the blue sky in the shade)
    forest_c = (c("forest_leaves_04") * 0.55 + c("forest_ground_04") * 0.45) * (1 - thick * 0.15) + canopy * thick * 0.1
    rock_c = c("mossy_rock") * (0.85 + 0.3 * noise(202, 90))[..., None]
    tones = {"rock": rock_c, "snow": c("snow_02"), "shore": c("river_small_rocks"), "forest": forest_c, "meadow": meadow_c}
    colour = sum(np.broadcast_to(tones[k], heights.shape + (3,)) * masks[k][..., None] for k in masks)
    colour = colour * (0.85 + 0.3 * (noise(203, 1400) * 0.5 + 0.5))[..., None]   # whole hillsides a little lighter or darker
    # and patch to patch (tens of metres down to the map's own 4 m): what breaks up a meadow seen from the train
    colour = colour * (1.0 + 0.12 * noise(207, 120) + 0.14 * noise(204, 35) + 0.07 * noise(205, 10))[..., None]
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
    args = [a for a in sys.argv[1:] if a != "masks"]
    main(int(args[0]) if args else 4096, masks_only="masks" in sys.argv[1:])
