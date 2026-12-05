"""The rails above the floods (Dec 5, the owner: "need to fix draining, or build the track up like a bridge on all the
flood points").

Real railroads set their grade above the worst flood they expect (with a couple of feet to spare), on a bank with
culverts through it, and bridge a valley where the bank would have to be very high. This gives the design water level
anywhere on the map, read from the same flood map the game's water reads (Tools/make_flood_map.py, which works the
water's way out with culverts under every track):

    level = drainage level + F * (1 + 35 * g^1.5)         (Forest::WaterLevelOnLine's own rise, g the valley's size)
    round the lake: the lake's level + its highest storm rise

with F the design flood: 0.25 m, a long storm on snowmelt, more than the weather makes by itself (a day-long downpour
brings it to about 0.18 m). Plus FREEBOARD between that water and the rail head.

make_line.py raises the main line to it (ramps of RAMP either way, never in a tunnel); make_network.py holds every
spur and transit line at or above it; make_bridges.py then turns a bank over 9 m (30 ft) into a bridge, and
make_world.py leaves the valley as it is under each bridge so the water runs through.
"""
import json
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
DESIGN_F = 0.25          # m: the design flood's stage in a small gully (the big valleys rise up to 36x that)
LAKE_LEVEL = -2.5        # make_world.LAKE_LEVEL
LAKE_RISE = 1.7          # m: the lake's highest storm rise (Weather: ~5 ft over its shore at most) and a little
FREEBOARD = 0.6          # m (2 ft) between the design water and the rail head
RAMP = 0.01              # the grade a raised stretch ramps up and down at (1%)


class FloodLevel:
    """Design water level (m) at any (x, y), -inf where the flood map doesn't reach."""

    def __init__(self):
        from PIL import Image
        ter = ROOT / "Assets/Terrain/mountainline"
        meta = json.load(open(next(ter.glob("*.json"))))
        self.ox, self.oy = meta["min"]
        self.cell = meta["cell"]
        q = np.array(Image.open(ter / "height_gsi16.tif"))[::-1].astype(np.float64)
        self.dem = meta["height_min"] + q / 65535.0 * (meta["height_max"] - meta["height_min"])
        gm = json.load(open(ROOT / "Assets/World/grass_map.json"))
        img = np.array(Image.open(ROOT / "Assets/Textures/Grass/flood_map_lutrgba8.png")).astype(np.float64)
        self.fh, self.fw = img.shape[:2]
        self.i0 = int(round((gm["min"][0] - self.ox) / self.cell))
        self.j0 = int(round((gm["min"][1] - self.oy) / self.cell))
        self.E = (img[..., 0] * 256 + img[..., 1]) / 65535.0 * 64.0 - 16.0     # height above its drainage
        self.G = img[..., 2] / 255.0                                            # how big a valley
        self.lake = img[..., 3] < 128                                           # round the lake: its level rules

    def level(self, x, y):
        x = np.atleast_1d(np.asarray(x, float)); y = np.atleast_1d(np.asarray(y, float))
        i = np.floor((x - self.ox) / self.cell).astype(int)
        j = np.floor((y - self.oy) / self.cell).astype(int)
        fi, fj = i - self.i0, j - self.j0
        ok = (fi >= 0) & (fj >= 0) & (fi < self.fw) & (fj < self.fh)
        fi = np.clip(fi, 0, self.fw - 1); fj = np.clip(fj, 0, self.fh - 1)
        i = np.clip(i, 0, self.dem.shape[1] - 1); j = np.clip(j, 0, self.dem.shape[0] - 1)
        drain = self.dem[j, i] - self.E[fj, fi]
        g = self.G[fj, fi]
        lv = drain + DESIGN_F * (1.0 + 35.0 * g * np.sqrt(g))
        lv = np.where(self.lake[fj, fi], LAKE_LEVEL + LAKE_RISE, lv)
        return np.where(ok, lv, -np.inf)

    def floor(self, xy, reach=6):
        """The rail head's lowest allowed height along a line of points: the design water + FREEBOARD, the highest
        within `reach` points either side (the bank is wider than a point)."""
        need = self.level(xy[:, 0], xy[:, 1]) + FREEBOARD
        from scipy.ndimage import maximum_filter1d
        return maximum_filter1d(need, size=2 * reach + 1, mode="nearest")


def raise_to(z, need, seg, ramp=RAMP, closed=False, ruling=0.02, pin=None):
    """z raised (never lowered) to at least `need`, ramping down from each raised stretch at `ramp` either way, and
    never steeper than `ruling` (where a ramp meets a climb the raise reaches further instead). seg[i]: the distance
    from point i-1 to i. pin: points that stay exactly where they are (the yards, level and straight)."""
    z0 = np.asarray(z, float)
    pin = np.zeros(len(z0), bool) if pin is None else np.asarray(pin, bool)
    need = np.where(pin, -np.inf, need)
    out = _raise(z0, need, seg, ramp, closed)
    k = np.ones(9) / 9.0
    pad = "wrap" if closed else "edge"
    smooth = lambda d: np.convolve(np.pad(d, 4, mode=pad), k, mode="valid")
    d = out - z0
    for _ in range(3):                      # fill the hollows between raised stretches and round the ramps' feet
        d = np.maximum(d, smooth(d))
    out = z0 + d
    if ruling:
        # no steeper than the ruling grade, with vertical curves (a kink in the heights makes the spline through them
        # overshoot): capped, rounded, capped again until it settles
        lim = np.maximum(ruling * 0.93, _steepest(z0, seg) * 0.995)
        for _ in range(14):
            out = _pinned(_cap(out, seg, lim, pin), z0, seg, lim, pin)
            out = z0 + smooth(out - z0)
            out[pin] = z0[pin]
        out = _pinned(_cap(out, seg, np.maximum(ruling * 0.95, _steepest(z0, seg)), pin), z0, seg, lim, pin)
        # trim the rounding's thin tails (a few inches of raise where nothing needs it, that can tip a kink in the
        # line's own grade over 2%); the raised banks keep their 2 ft freeboard less these 3 in
        out = z0 + np.maximum(out - z0 - 0.08, 0.0) * np.clip((out - z0) / 0.25, 0.0, 1.0)
    else:
        out[pin] = z0[pin]
    return out


def _pinned(z, z0, seg, limit, pin):
    """The pinned points back where they were, and the raise next to them eased down to them at `limit` (spreading
    out from each pin only as far as it has to; never below z0)."""
    z = z.copy()
    z[pin] = z0[pin]
    n = len(z)
    for order in (range(1, n), range(n - 2, -1, -1)):
        step = 1 if order.step == 1 else -1
        active = False
        for i in order:
            j = i - step
            if pin[i]:
                active = False
                continue
            if pin[j]:
                active = True
            if not active:
                continue
            s = seg[i] if step == 1 else seg[j]
            g0 = (z0[i] - z0[j]) / max(s, 1e-6)       # the line's own grade this way
            room = max(0.0, min(RAMP, 0.0186 - g0))    # the raise grows from the pin no faster than the grade allows
            top = (z[j] - z0[j]) + room * s
            if z[i] - z0[i] > top:
                z[i] = z0[i] + max(0.0, top)
            else:
                active = False
    return z


def _cap(z, seg, limit, pin=None):
    z = z.copy()
    n = len(z)
    free = np.ones(n, bool) if pin is None else ~pin
    for i in range(1, n):
        if free[i]:
            z[i] = max(z[i], z[i - 1] - limit[i] * seg[i])
    for i in range(n - 2, -1, -1):
        if free[i]:
            z[i] = max(z[i], z[i + 1] - limit[i + 1] * seg[i + 1])
    return z


def _steepest(z, seg):
    g = np.zeros(len(z))
    g[1:] = np.abs(np.diff(z)) / np.maximum(seg[1:], 1e-6)
    return g + 1e-9


def _raise(z, need, seg, ramp, closed):
    d = np.maximum(need - z, 0.0)          # the raise; its own slope is held to `ramp`, so the line keeps its shape
    n = len(z)
    for _ in range(2 if closed else 1):
        for i in range(1, n):
            d[i] = max(d[i], d[i - 1] - ramp * seg[i])
        if closed:
            d[0] = max(d[0], d[-1] - ramp * seg[0])
        for i in range(n - 2, -1, -1):
            d[i] = max(d[i], d[i + 1] - ramp * seg[i + 1])
        if closed:
            d[-1] = max(d[-1], d[0] - ramp * seg[0])
    return z + d
