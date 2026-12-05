"""The map the GPU grass reads (Dec 3, the owner: grass like Trainz 22's TurfFX, far out in front of the train).

Writes Assets/Textures/Grass/grass_map_lutrgba8.png (8 bits a channel, kept exact by the _lutrgba8 preset: the engine's
PNG reader drops 16-bit channels to 8 bits, so the height is split over two channels; Dec 4) and
Assets/World/grass_map.json (where it lies). Over the line and 700 m round it, one texel per terrain cell (4.22 m),
rows running south to north:
  R, G  the ground's height, the same 16-bit heights the terrain itself is made from (height_gsi16.tif): R the
        high byte, G the low byte (the shader reads the four texels round a spot and blends them itself)
  B  how much grass grows (grass.bin, the same cover the old per-clump grass used)
  A  mowing: 1 wild meadow, down to 0.4 on the mown right-of-way within ~45 ft of the track, 0 on the ballast
Run from the repo root: python3 Tools/make_grass_map.py
"""
import json, re, sys
from pathlib import Path
import numpy as np
import png
from PIL import Image
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent.parent
TER = ROOT / "Assets/Terrain/mountainline"
meta = json.load(open(next(TER.glob("*.json"))))
ox, oy = meta["min"]; cell = meta["cell"]; N = meta["pixels"][0]
zmin, zmax = meta["height_min"], meta["height_max"]

height = np.array(Image.open(TER / "height_gsi16.tif"))[::-1]          # rows south to north, like grass.bin
raw = open(ROOT / "Assets/World/grass.bin", "rb").read()
grass = np.frombuffer(raw, dtype=np.uint8, count=N * N, offset=24).reshape(N, N)

# the line and its sidings, a point every metre
text = open(ROOT / "Gem/Source/Sim/TestLineData.h").read()
trip = r"\{(-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\}"
pts = np.array([[float(a), float(b)] for a, b, _ in re.findall(trip, text[text.index("Points[Count]"):])])
# the spurs (the engine terminal lead): their own points, before the main line's in the header
spur_pts = np.array([[float(a), float(b)] for a, b, _ in re.findall(trip, text[text.index("SpurPoints["):text.index("Points[Count]")])]) if "SpurPoints[" in text else np.zeros((0, 2))
seg = np.diff(pts, axis=0); seglen = np.hypot(*seg.T); along = np.concatenate([[0], np.cumsum(seglen)])
dense_s = np.arange(0, along[-1], 1.0)
line = np.stack([np.interp(dense_s, along, pts[:, 0]), np.interp(dense_s, along, pts[:, 1])], 1)
side = []
for name, a, b, off in re.findall(r'\{"([^"]+)", ([\d.]+), ([\d.]+), (-?[\d.]+)\}', text):
    a, b, off = float(a), float(b), float(off)
    s = np.arange(a, b, 1.0)
    x = np.interp(s, along, pts[:, 0]); y = np.interp(s, along, pts[:, 1])
    dx = np.gradient(x); dy = np.gradient(y); l = np.hypot(dx, dy) + 1e-9
    side.append(np.stack([x - dy / l * off, y + dx / l * off], 1))   # left of the way the line runs (+ offset)
if len(spur_pts):                                  # the spurs and transit lines (points every 2 m, kept as points)
    side.append(spur_pts)
track = np.concatenate([line] + side)
tree = cKDTree(track)

margin = 700.0
x0, y0 = track.min(0) - margin; x1, y1 = track.max(0) + margin
i0, j0 = int((x0 - ox) / cell), int((y0 - oy) / cell)
i1, j1 = int(np.ceil((x1 - ox) / cell)), int(np.ceil((y1 - oy) / cell))
i0, j0 = max(i0, 0), max(j0, 0); i1, j1 = min(i1, N), min(j1, N)   # never past the terrain's edge (Dec 5: the transit reached within 700 m of it)
w, h = i1 - i0, j1 - j0
cx = ox + (np.arange(i0, i1) + 0.5) * cell; cy = oy + (np.arange(j0, j1) + 0.5) * cell
X, Y = np.meshgrid(cx, cy)
dist, _ = tree.query(np.stack([X.ravel(), Y.ravel()], 1), distance_upper_bound=40.0)
dist = np.minimum(dist, 40.0).reshape(h, w)

mow = np.where(dist >= 18, 1.0, np.where(dist <= 14, 0.4, 0.4 + 0.6 * (dist - 14) / 4))
mow = np.where(dist < 4.5, 0.0, np.where(dist < 6.5, mow * (dist - 4.5) / 2.0, mow))   # none on the ballast, thin on the shoulder
sys.path.insert(0, str(ROOT / "Tools"))
import make_crossings as mc  # noqa: E402
import make_world as mw  # noqa: E402
for px, py, pr, pz in mw.PADS:   # the engine terminal's level ground: gravel, no tall grass
    padd = np.hypot(X - px, Y - py)
    mow = np.where(padd < pr, 0.0, np.where(padd < pr + 15, np.minimum(mow, 0.4), mow))
rp, rh = mc.road_points()
if len(rp):   # none on the crossing roads, short on their shoulders
    rd, ri = cKDTree(rp).query(np.stack([X.ravel(), Y.ravel()], 1), distance_upper_bound=40.0)
    edge = (rd - rh[np.minimum(ri, len(rh) - 1)]).reshape(h, w)
    mow = np.where(edge < 0.3, 0.0, np.where(edge < 3.0, np.minimum(mow, 0.4), mow))
dens = grass[j0:j1, i0:i1] / 255.0

hq = height[j0:j1, i0:i1].astype(np.uint32)
out = np.zeros((h, w, 4), np.uint8)
out[..., 0] = hq >> 8
out[..., 1] = hq & 255
out[..., 2] = np.round(dens * 255)
out[..., 3] = np.round(mow * 255)
old16 = ROOT / "Assets/Textures/Grass/grass_map_lutrgba16.png"
if old16.exists():
    old16.unlink()
dst = ROOT / "Assets/Textures/Grass/grass_map_lutrgba8.png"
with open(dst, "wb") as f:
    Image.fromarray(np.ascontiguousarray(out, dtype=np.uint8), 'RGBA').save(f, 'PNG', compress_level=9)   # adaptive row filters: a third smaller than pypng's unfiltered rows (Dec 5: under the 25 MB a file can be sent to the PC)
info = {"min": [ox + i0 * cell, oy + j0 * cell], "size": [w * cell, h * cell], "pixels": [w, h],
        "height_min": zmin, "height_max": zmax, "rows": "south to north (v grows with y)"}
json.dump(info, open(ROOT / "Assets/World/grass_map.json", "w"), indent=1)
print(dst, w, h, dst.stat().st_size // 1024, "KB", info)

# Every material that reads this map carries where it lies (Dec 5: the map grew with the transit lines and the grass,
# flood water and lake read their heights from the wrong spot, grass floating in the air): set them here, every time.
import glob as _glob
for _f in _glob.glob(str(ROOT / "Assets/Materials/*.material")):
    _d = json.load(open(_f)); _pv = _d.get("propertyValues", {})
    if "wind.grassMapMin" not in _pv:
        continue
    _pv["wind.grassMapMin"] = info["min"]; _pv["wind.grassMapSize"] = info["size"]
    if "wind.grassHeights" in _pv:
        _pv["wind.grassHeights"] = [info["height_min"], info["height_max"]]
    json.dump(_d, open(_f, "w"), indent=4)
