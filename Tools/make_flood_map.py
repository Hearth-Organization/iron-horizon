"""The map the flood water reads (Dec 4, the owner: "the longer it rains the more water builds up and makes rivers,
flooded areas etc, make it realistic").

Rain that falls runs downhill, gathers in the hollows first, then in the gullies and valleys, and the bigger the
ground draining into a valley, the higher its water rises. This is the way real flood maps are drawn (HAND, height
above nearest drainage): every spot is given how high it stands above the stream or hollow its water runs to; when
the water in that stream stands higher than that, the spot is under water.

Writes Assets/Textures/Grass/flood_map_lutrgba8.png over exactly the same ground as the grass map (same texels, so
the shader finds a spot in both with the same numbers):
  R, G  height above the stream its water runs to, 16 bits over -16..+48 m
  B     how much ground drains there (0 a hilltop, 1 the biggest valley on the map): the water rises faster there
  A     0 on and round the lake (its water there stands at the lake's own level, which the game moves: rain fills it,
        long dry spells and towns drawing water empty it), 255 elsewhere
and Assets/Textures/Grass/pond_map_lutrgba8.png (R, G: which closed hollow a spot lies in, 0 none) with
Assets/World/ponds.bin (each hollow's brim, bottom, the ground draining into it, and its water's area and volume at 17
levels), for Sim/Ponds.
Run from the repo root: python3 Tools/make_flood_map.py   (needs pysheds: pip install pysheds)
"""
import json
from pathlib import Path
import numpy as np
import png
from PIL import Image
from scipy.ndimage import maximum_filter, gaussian_filter
if not hasattr(np, "in1d"):
    np.in1d = np.isin   # pysheds still calls it (gone from numpy 2.4)
from pysheds.grid import Grid
from pysheds.sview import Raster, ViewFinder
from affine import Affine

ROOT = Path(__file__).resolve().parent.parent
TER = ROOT / "Assets/Terrain/mountainline"
meta = json.load(open(next(TER.glob("*.json"))))
ox, oy = meta["min"]; cell = meta["cell"]; N = meta["pixels"][0]
zmin, zmax = meta["height_min"], meta["height_max"]
gm = json.load(open(ROOT / "Assets/World/grass_map.json"))

q = np.array(Image.open(TER / "height_gsi16.tif"))[::-1].astype(np.float64)   # rows south to north
dem = zmin + q / 65535.0 * (zmax - zmin)
# the lake (Tools/make_world.py): its water counts as the ground here (the game draws and moves the lake itself), and
# the ground round it that drains into it follows the lake's level
LAKE_LEVEL = -2.5
X, Y = np.meshgrid(ox + (np.arange(N) + 0.5) * cell, oy + (np.arange(N) + 0.5) * cell)
import sys; sys.path.insert(0, str(ROOT / "Tools"))
from make_world import lake_shore
inside = lake_shore(np.stack([X.ravel(), Y.ravel()], 1)).reshape(N, N)
lake = (inside > -80) & (dem < LAKE_LEVEL + 0.6)   # where the lake's own water mesh lies
dem = np.where(lake, LAKE_LEVEL, dem)
near_lake = (inside > -400) & (dem < LAKE_LEVEL + 20)
# Culverts (Dec 5, the owner: "Have a huge flooding issue ... need to fix draining"): a real railroad puts a culvert
# under the line at every gully and ditches that turn out every few hundred feet, so the slope's water crosses under
# the track and follows the land's own streams. Without them the level shelf the line is cut into caught the whole
# mountainside's run-off and the model made a river of the ditch (the line flooded 17-26 ft on the mountain). So the
# water's way is worked out on the land as it lies (the natural ground in a corridor along every track, blended out
# to the finished ground), and how deep it stands is measured against the finished ground.
line_json = json.load(open(ROOT / "Assets/Lines/mountain.json"))
from make_world import Mountain
from scipy.spatial import cKDTree as _KD
_tr = [np.array(line_json["points"])[:, :2]] + [np.array(s_["points"])[:, :2] for s_ in line_json.get("spurs", []) + line_json.get("transit", [])]
_dense = []
for t_ in _tr:
    seg_ = np.hypot(*np.diff(t_, axis=0).T); al_ = np.r_[0, np.cumsum(seg_)]
    st_ = np.arange(0, al_[-1] + 0.1, 4.0)
    _dense.append(np.c_[np.interp(st_, al_, t_[:, 0]), np.interp(st_, al_, t_[:, 1])])
_dense = np.concatenate(_dense)
CORRIDOR, BLEND = 30.0, 16.0
_d, _ = _KD(_dense).query(np.stack([X.ravel(), Y.ravel()], 1), distance_upper_bound=CORRIDOR + BLEND)
_d = _d.reshape(N, N)
_near = np.isfinite(_d) & ~lake
_mtn = Mountain(np.array(line_json["points"]))
_nat = _mtn.natural(np.stack([X[_near], Y[_near]], 1))
_nat = np.where(lake_shore(np.stack([X[_near], Y[_near]], 1)) > 0, np.minimum(_nat, LAKE_LEVEL), _nat)
_w = np.clip((CORRIDOR + BLEND - _d[_near]) / BLEND, 0, 1)
hdem = dem.copy()
hdem[_near] = dem[_near] + (_nat - dem[_near]) * _w
print("culvert corridor cells:", int(_near.sum()), "mean lowered/raised", round(float((hdem - dem)[_near].mean()), 2), "m", flush=True)
# pysheds wants rows north to south
vf = ViewFinder(affine=Affine(cell, 0, ox, 0, -cell, oy + N * cell), shape=dem.shape, nodata=np.nan)
r = Raster(hdem[::-1].copy(), viewfinder=vf)
grid = Grid(viewfinder=vf)
pits = grid.fill_pits(r)
filled = grid.fill_depressions(pits)
flat = grid.resolve_flats(filled)
fdir = grid.flowdir(flat)
acc = grid.accumulation(fdir)
streams = acc > 1500          # about 6.6 acres draining to it: a gully that runs in rain
hand = np.asarray(grid.compute_hand(fdir, r, streams), dtype=np.float64)
hand = np.nan_to_num(hand, nan=48.0)
height = np.clip(hand, 0.0, 48.0)   # above the stream on the land's own drainage
acc = np.asarray(acc, dtype=np.float64)
# the water's rise along a valley follows the size of the ground draining to it, spread over its floodplain
big = maximum_filter(np.log10(acc + 1.0), size=31)
big = gaussian_filter(big, 6.0)
gain = np.clip((big - np.log10(1500)) / (np.log10(acc.max()) - np.log10(1500)), 0.0, 1.0)
filled = np.asarray(filled, dtype=np.float64)
# Steep water runs fast and shallow (Dec 5, realism: Manning's equation, depth ~ slope^-0.3 for the same flow): a
# flood stands deep in a flat valley, but a channel down a 2% mountainside carries the same water at a third the depth.
# The game's rise is 1 + 35 g^1.5; its part above 1 is scaled by (S0 / slope)^0.3 (the valley's slope over ~100 m,
# S0 a flat valley floor's), and g given back accordingly, so the shader and the train read the same water.
_sl = gaussian_filter(filled, 5.0)
_gy, _gx = np.gradient(_sl, cell)
slope = np.maximum(np.hypot(_gx, _gy), 1e-4)
S0 = 0.0012
_m = np.clip((S0 / slope) ** 0.3, 0.2, 1.0)
gain = ((35.0 * gain ** 1.5 * _m) / 35.0) ** (2.0 / 3.0)

height = height[::-1]; gain = gain[::-1]; acc = acc[::-1]; filled = filled[::-1]   # back to south to north
# against the finished ground: a bank stands higher than the land's own drainage. A cut doesn't stand lower: its ditches
# carry what runs into it out to the cut's ends, so in a cut the water's measured from the land as it was (Dec 5: the
# gullies down the mountainside over the deep cuts read as water standing 100 ft over the rails)
height = np.clip(height + np.maximum(dem - hdem, 0.0), -16.0, 48.0)
height = np.where(near_lake, dem - LAKE_LEVEL, height)    # round the lake: how high above the lake's water
height = np.where(lake, 48.0, height)                     # the lake itself: its own mesh draws that water
i0 = int(round((gm["min"][0] - ox) / cell)); j0 = int(round((gm["min"][1] - oy) / cell))
w, h = gm["pixels"]
E = height[j0:j0 + h, i0:i0 + w]; G = gain[j0:j0 + h, i0:i0 + w]
e16 = np.clip(np.round((E + 16.0) / 64.0 * 65535.0), 0, 65535).astype(np.uint32)
out = np.zeros((h, w, 4), np.uint8)
out[..., 0] = e16 >> 8
out[..., 1] = e16 & 255
out[..., 2] = np.round(G * 255)
out[..., 3] = np.where(near_lake[j0:j0 + h, i0:i0 + w], 0, 255)

# ---- the hollows (Dec 4, the owner: "water that gets trapped in areas makes new ponds, possibly eventually a lake if
# it lasts long enough"). Each closed hollow is a basin of its own: the game keeps the water in each one (Sim/Ponds):
# the run-off from the ground draining into it fills it, the sun and the soil take it back, and once it's full to
# its brim the rest spills on downstream. A small hollow with a big slope above it fills in one storm; a big basin
# with little ground round it takes many storms, and keeps its water as a lake.
from scipy import ndimage
from scipy.spatial import cKDTree
import re
depth = filled - hdem
mask = (depth > 0.02) & ~lake & ~near_lake
labels, n = ndimage.label(mask)
idx = np.arange(1, n + 1)
area = ndimage.sum(mask, labels, idx)
deepest = ndimage.maximum(depth, labels, idx)
keep = (area >= 4) & (deepest >= 0.3)      # a puddle of under ~70 sq ft or 1 ft deep isn't a pond
# culverts (real railroads put one under the line at every gully, so water dammed by the embankment drains through):
# hollows the line runs along are not ponds
text = open(ROOT / "Gem/Source/Sim/TestLineData.h").read()
trip = r"\{(-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\}"
pts = np.array([[float(a), float(b)] for a, b, _ in re.findall(trip, text[text.index("Points[Count]"):])])
# the spurs (the engine terminal lead): their own points, before the main line's in the header
spur_pts = np.array([[float(a), float(b)] for a, b, _ in re.findall(trip, text[text.index("SpurPoints["):text.index("Points[Count]")])]) if "SpurPoints[" in text else np.zeros((0, 2))
seg = np.diff(pts, axis=0); along = np.concatenate([[0], np.cumsum(np.hypot(*seg.T))])
ds = np.arange(0, along[-1], 2.0)
track = np.stack([np.interp(ds, along, pts[:, 0]), np.interp(ds, along, pts[:, 1])], 1)
track_all = np.concatenate([track, spur_pts]) if len(spur_pts) else track   # the culvert check takes the spur too
jj, ii = np.nonzero(mask)
lab = labels[jj, ii]
near, _ = cKDTree(track_all).query(np.stack([ox + (ii + 0.5) * cell, oy + (jj + 0.5) * cell], 1), distance_upper_bound=15.0)
by_track = np.unique(lab[np.isfinite(near)])
keep[by_track - 1] = False
ids = np.zeros(n + 1, np.int32)
kept = idx[keep]
ids[kept] = np.arange(1, len(kept) + 1)
B = ids[labels]                                         # 0: no pond; else the basin's number
# per basin: its brim, its bottom, how much ground drains into it, and its water's area and volume at 17 levels
order = np.argsort(B[B > 0], kind="stable")
cells_b = B[B > 0][order]; dem_b = hdem[B > 0][order]; acc_b = acc[B > 0][order]; brim_b = filled[B > 0][order]
starts = np.searchsorted(cells_b, np.arange(1, len(kept) + 1))
ends = np.searchsorted(cells_b, np.arange(1, len(kept) + 1), side="right")
LEVELS = 17
rec = []
A = cell * cell
for k in range(len(kept)):
    z = dem_b[starts[k]:ends[k]]
    brim = float(brim_b[starts[k]:ends[k]].max()); bottom = float(z.min())
    catch = float(acc_b[starts[k]:ends[k]].max()) * A
    lv = np.linspace(bottom, brim, LEVELS)
    under = np.clip(lv[:, None] - z[None, :], 0, None)
    vol = under.sum(1) * A
    ar = (under > 0).sum(1) * A
    rec.append((brim, bottom, max(catch, ar[-1]), ar, vol))
import struct
with open(ROOT / "Assets/World/ponds.bin", "wb") as f:
    f.write(b"IHPD"); f.write(struct.pack("<ii", 1, len(rec)))
    for brim, bottom, catch, ar, vol in rec:
        f.write(struct.pack("<fff", brim, bottom, catch))
        f.write(struct.pack(f"<{LEVELS}f", *ar)); f.write(struct.pack(f"<{LEVELS}f", *vol))
Bw = B[j0:j0 + h, i0:i0 + w].astype(np.uint32)
bmap = np.zeros((h, w, 4), np.uint8)
bmap[..., 0] = Bw >> 8; bmap[..., 1] = Bw & 255; bmap[..., 3] = 255
with open(ROOT / "Assets/Textures/Grass/pond_map_lutrgba8.png", "wb") as f:
    Image.fromarray(np.ascontiguousarray(bmap, dtype=np.uint8), 'RGBA').save(f, 'PNG', compress_level=9)   # adaptive row filters: a third smaller than pypng's unfiltered rows (Dec 5: under the 25 MB a file can be sent to the PC)
vols = np.array([r[4][-1] for r in rec])
print("ponds:", len(rec), "hollows (", len(by_track), "by the line drained by culverts); total brim-full volume",
      round(vols.sum() / 1233.5), "acre-ft; biggest", round(vols.max() / 1233.5), "acre-ft; ids up to 65535:", len(rec) < 65536)
dst = ROOT / "Assets/Textures/Grass/flood_map_lutrgba8.png"
with open(dst, "wb") as f:
    Image.fromarray(np.ascontiguousarray(out, dtype=np.uint8), 'RGBA').save(f, 'PNG', compress_level=9)   # adaptive row filters: a third smaller than pypng's unfiltered rows (Dec 5: under the 25 MB a file can be sent to the PC)
print(dst, w, h, dst.stat().st_size // 1024, "KB",
      "share under water at 1 ft / 3 ft / 10 ft of stage:",
      [round(float((E < s * (1.0 + 5.0 * G)).mean()), 3) for s in (0.3, 0.9, 3.0)])   # the shader's stage: level x (1 + 5 x drainage)

# ---- the line itself (Dec 4: water over the rail stops a train): every 5 m along the main line and the sidings, what
# the water there would stand at, for the game to check against the rail head (Sim::Weather::waterOverRail):
#   x, y; the level of the stream or hollow the spot drains to (m); how big a valley it is (0..1); 1 if the lake's
#   level rules there instead; and the closed hollow it's in (0 none)
drain_z = dem - height                                   # the drainage's own level (round the lake: the lake's)
samples = [track]
for name, a, b, off in re.findall(r'\{"([^"]+)", ([\d.]+), ([\d.]+), (-?[\d.]+)\}', text):
    a, b, off = float(a), float(b), float(off)
    sx = np.arange(a, b, 5.0)
    x = np.interp(sx, along, pts[:, 0]); y = np.interp(sx, along, pts[:, 1])
    dx = np.gradient(x); dy = np.gradient(y); l = np.hypot(dx, dy) + 1e-9
    samples.append(np.stack([x - dy / l * off, y + dx / l * off], 1))
# in the tunnels the ground above is the mountain, not the line's: no flood water there (their portals' approaches
# are open-air and stay in)
in_tunnel = np.zeros(len(track), bool)
for a, b in meta.get("tunnels", []):
    in_tunnel |= (ds >= a) & (ds <= b)
samples[0] = track[~in_tunnel]
T = np.concatenate(samples)
ti = np.clip(((T[:, 0] - ox) / cell).astype(int), 0, N - 1); tj = np.clip(((T[:, 1] - oy) / cell).astype(int), 0, N - 1)
# the lowest drainage level within ~15 m either side (the line crosses gullies on culverts and bridges)
low = drain_z   # the same spot the flood water drawn there reads (the shader), so what you see is what the train feels
with open(ROOT / "Assets/World/track_water.bin", "wb") as f:
    f.write(b"IHTW"); f.write(struct.pack("<ii", 1, len(T)))
    for k in range(len(T)):
        j_, i_ = tj[k], ti[k]
        f.write(struct.pack("<fffffi", T[k, 0], T[k, 1], float(low[j_, i_]), float(gain[j_, i_]),
                            1.0 if near_lake[j_, i_] else 0.0, int(B[j_, i_])))
print("track water samples:", len(T), "lowest drainage under the line", round(float(low[tj, ti].min()), 1), "m")

