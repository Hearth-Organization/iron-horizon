"""Every planned rail line on the Mountain Line (Dec 5, the owner: "Lay ALL the rail lines", from the map plan in
hearth-workspace iron-horizon/mockups/2026-12-05-map-plan): branches, yards, industry and town tracks as spurs the
trains can run on (Sim/Track SpurSpec: each off the main or off another spur), extra passing sidings, and the city
transit lines (laid and graded, run later by electric trains).

make_line.py calls network(pts) and writes what it returns into Assets/Lines/mountain.json and Sim/TestLineData.h.

Geometry: a spur leaves its parent through a No. N turnout (its lead curve to the frog angle), then follows its
waypoints with curves no tighter than its minimum radius (a pursuit along the waypoints, 0.5 m steps); yard tracks
are exact offsets from the main (the turnout lead, the frog angle, a reverse curve to parallel). Profile: level
(yards, industry tracks) or the ground smoothed and held to the line's ruling grade, starting at the parent's height.
World coordinates are metres: x east, y north."""
import json
import math
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
STEP = 2.0


# ---------------------------------------------------------------- the ground and the main
class Ground:
    def __init__(self):
        from PIL import Image
        t = json.load(open(ROOT / "Assets/Terrain/mountainline/terrain.json"))
        im = np.array(Image.open(ROOT / "Assets/Terrain/mountainline/height_gsi16.tif"))[::-1].astype(np.float32)
        self.h = t["height_min"] + im / 65535 * (t["height_max"] - t["height_min"])
        self.min, self.cell = t["min"], t["cell"]

    def at(self, x, y):
        i = np.clip(((np.asarray(x) - self.min[0]) / self.cell).astype(int), 0, self.h.shape[1] - 1)
        j = np.clip(((np.asarray(y) - self.min[1]) / self.cell).astype(int), 0, self.h.shape[0] - 1)
        return self.h[j, i]


class Line:
    """A centre line (x, y, z points) with distance lookups."""

    def __init__(self, pts):
        self.p = np.asarray(pts, float)
        self.s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(self.p[:, :2], axis=0).T))])
        self.length = float(self.s[-1])

    def at(self, d):
        d = float(np.clip(d, 0, self.length))
        return np.array([np.interp(d, self.s, self.p[:, k]) for k in range(3)])

    def heading(self, d):
        a, b = self.at(max(0.0, d - 3)), self.at(min(self.length, d + 3))
        return math.atan2(b[1] - a[1], b[0] - a[0])

    def left(self, d):
        h = self.heading(d)
        return np.array([-math.sin(h), math.cos(h)])

    def off(self, d, o):
        return self.at(d)[:2] + self.left(d) * o

    def project(self, x, y):
        q = np.array([x, y])
        dd = np.hypot(*(self.p[:, :2] - q).T)
        i = int(np.argmin(dd))
        best, bd = self.s[i], dd[i]
        for j in (i - 1, i):
            if 0 <= j < len(self.p) - 1:
                a, b = self.p[j, :2], self.p[j + 1, :2]
                ab = b - a
                t = float(np.clip((q - a) @ ab / (ab @ ab + 1e-12), 0, 1))
                c = a + ab * t
                if np.hypot(*(q - c)) < bd:
                    bd, best = float(np.hypot(*(q - c))), self.s[j] + t * np.hypot(*ab)
        return float(best), float(bd)


def lead_radius(number):
    frog = 2.0 * math.atan(1.0 / (2.0 * number))
    gauge = 56.5 / 12.0
    return (gauge / (1.0 - math.cos(frog)) + gauge / 2.0) * 0.3048, frog


def diverge(number, offset, x):
    """The diverging track's centre this far out, x m past the points (as Turnout.cpp DivergeOffsetM)."""
    r, frog = lead_radius(number)
    th = frog
    bends = 2.0 * r * (1.0 - math.cos(th))
    st = 0.0
    if offset < bends:
        th = math.acos(1.0 - offset / (2.0 * r))
    else:
        st = (offset - bends) / math.sin(th)
    x1, y1 = r * math.sin(th), r * (1 - math.cos(th))
    x2 = x1 + st * math.cos(th)
    x3 = x2 + x1
    if x <= 0:
        return 0.0
    if x <= x1:
        return r - math.sqrt(max(0.0, r * r - x * x))
    if x <= x2:
        return y1 + (x - x1) * math.tan(th)
    if x <= x3:
        u = x3 - x
        return offset - (r - math.sqrt(max(0.0, r * r - u * u)))
    return offset


def diverge_length(number, offset):
    """How far past the points the diverging track is parallel again."""
    x = 0.0
    while diverge(number, offset, x) < offset - 1e-3 and x < 2000:
        x += 0.5
    return x


def resample(xy, step=STEP):
    xy = np.asarray(xy, float)
    keep = np.concatenate([[True], np.hypot(*np.diff(xy, axis=0).T) > 1e-6])
    xy = xy[keep]
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(xy, axis=0).T))])
    ss = np.arange(0, s[-1], step)
    if s[-1] - ss[-1] > 0.5:
        ss = np.append(ss, s[-1])
    return np.stack([np.interp(ss, s, xy[:, 0]), np.interp(ss, s, xy[:, 1])], 1)


def pursue(start, heading, side, number, waypoints, rmin, closed=False):
    """From the points at `start` (on the parent, heading along it): the turnout's lead curve to the `side`, then
    on through the waypoints, no curve tighter than rmin. Returns (x, y) every 0.5 m."""
    r, frog = lead_radius(number)
    x, y, h = float(start[0]), float(start[1]), heading
    out = [(x, y)]
    turned = 0.0
    ds = 0.5
    while turned < frog:
        dh = ds / r
        h += side * dh
        turned += dh
        x += ds * math.cos(h); y += ds * math.sin(h)
        out.append((x, y))
    wp = [np.array(w, float) for w in waypoints]
    i = 0
    walked = 0.0
    limit = 60000
    start_xy = np.array(start[:2], float)
    while i < len(wp) and limit > 0:
        limit -= 1
        t = wp[i]
        d = math.hypot(t[0] - x, t[1] - y)
        want = math.atan2(t[1] - y, t[0] - x)
        dh = (want - h + math.pi) % (2 * math.pi) - math.pi
        last = i == len(wp) - 1
        # a target inside the turning circle can't be reached: move on (or, for the last, stop here)
        unreachable = d < 2.0 * rmin * abs(math.sin(dh)) * 0.98 and abs(dh) > 0.05
        if not last and (d < max(25.0, 0.25 * rmin) or unreachable):
            i += 1
            continue
        if last and (d < 2.0 or unreachable or (abs(dh) > math.pi / 2 and d < rmin)):
            break
        mx = ds / rmin
        h += max(-mx, min(mx, dh))
        x += ds * math.cos(h); y += ds * math.sin(h)
        walked += ds
        out.append((x, y))
        if closed and walked > 500 and math.hypot(x - start_xy[0], y - start_xy[1]) < 30:
            break
    return np.array(out)


KEEP, KEEP_TRANSIT = {}, {}   # spurs / transit lines kept exactly as built, by name (make_line --keep-main)
FLOOD = None   # Tools/flood_grade.FloodLevel when the flood map's there: no line is laid below the design flood


def flood_floor(xy):
    if FLOOD is None:
        return np.full(len(xy), -np.inf)
    return FLOOD.floor(np.asarray(xy, float), reach=8)


def profile(xy, z0, ground, grade, level=False, hold=80.0):
    """Rail heights along xy: level at z0, or the ground smoothed over 300 m and held to `grade` (first `hold` m at z0),
    never below the design flood (Dec 5: the rails above the floods)."""
    n = len(xy)
    if level or grade is None:
        return np.full(n, z0)
    g = ground.at(xy[:, 0], xy[:, 1]).astype(float)
    w = max(1, int(150 / STEP))
    k = np.ones(2 * w + 1) / (2 * w + 1)
    gs = np.convolve(np.pad(g, w, mode="edge"), k, mode="valid")
    gs = np.maximum(gs, flood_floor(xy))
    seg = np.concatenate([[0], np.hypot(*np.diff(xy, axis=0).T)])
    along = np.cumsum(seg)
    z = np.empty(n)
    z[0] = z0
    for i in range(1, n):
        if along[i] < hold:
            z[i] = z0
            continue
        lim = grade * seg[i]
        z[i] = min(max(gs[i], z[i - 1] - lim), z[i - 1] + lim)
    if FLOOD is not None:
        # then up over the floods both ways (a valley ahead needs the climb to start before it), the switch end held
        import flood_grade as fg
        z = fg.raise_to(z, flood_floor(xy), seg, ramp=min(grade, 0.02), ruling=grade, pin=along < max(hold, 1.0))
    return z


# ---------------------------------------------------------------- the plan
def plan(main, terrain_line_off):
    """The spurs, in parent-first order: dicts with name, parent (name or None), branch point, waypoints and kind.
    terrain_line_off(station, offset) gives a world (x, y) beside the main (offset + to the left of the way it runs)."""
    M = terrain_line_off
    S = []

    def spur(name, parent, branch, waypoints, kind="freight", rmin=200.0, grade=0.025, number=10, level=False, closed=False):
        S.append(dict(name=name, parent=parent, branch=branch, waypoints=waypoints, kind=kind, rmin=rmin, grade=grade,
                      number=number, level=level, closed=closed))

    # Lakeport: the branch off West Valley's west end over the river to Union Station; the docks; the Belt Railway
    union = (-9272.0, 6341.0)          # Union Station on the Circle Line (the map plan, Dec 5)
    # Dec 5 (the owner: the layout by the roundhouse "makes no scense"): the branch leaves the main where it turns east
    # at the foot of the valley and runs straight on north into the city, instead of looping back round over the yard
    spur("Lakeport branch", None, M(49650, 0), [(-9705, 5050), (-9640, 5600), (-9470, 6020), union, (-9200, 6520)],
         rmin=300, grade=0.02)
    spur("Lakeport Belt Railway", "Lakeport branch", (-9660, 5450), [(-10100, 6050), (-11000, 6500), (-11500, 7300),
         (-11200, 8200), (-10200, 8700), (-8800, 8800), (-7600, 8550), (-6900, 8050), (-6950, 7400)], rmin=250, grade=0.02)
    # the docks (Dec 5, onto the map plan): off the Belt Railway's south end along the harbor, as the plan has it
    spur("Lakeport docks", "Lakeport Belt Railway", (-6935, 7700), [(-7300, 7250), (-7150, 7050), (-7050, 6950)],
         rmin=180, grade=0.02)
    spur("Paper mill spur", None, M(49450, 0), [(-9480, 4640), (-9300, 4760)], kind="industry", rmin=150, grade=0.03)
    spur("Cement plant spur", None, M(1450, 0), [M(1650, 45), M(1900, 45)], kind="industry", rmin=150, level=True)
    spur("Power plant spur", None, M(2950, 0), [(-4520, 6190), (-4380, 6330)] + _loop((-4250, 6400), 150, 110, 0.5, start_deg=200),
         kind="industry", rmin=110, grade=0.02)
    spur("Timber Ridge sawmill", None, M(5700, 0), [(-2180, 6720), (-2150, 6930)], kind="industry", rmin=150, grade=0.03)
    spur("Juniper Flats stockyard", None, M(41200, 0), [(-7080, -3280), (-7200, -3420)], kind="industry", rmin=150, grade=0.02)
    # interchanges: east along the low ground near the south edge (Prairie & Western); south-west (Lakeshore & Northern)
    spur("East interchange", None, M(33100, 0), [(-200, -2600), (300, -3600), (900, -5000), (2400, -6200), (3600, -6350),
         (4480, -6300)], rmin=300, grade=0.015)
    spur("Black Peak coal branch", "East interchange", (2400, -6200), [(3000, -5950), (3500, -5750)]
         + _loop((3800, -5650), 220, 150, 0.4, start_deg=200), rmin=180, grade=0.03)
    spur("South interchange", None, M(38900, 0), [(-5300, -3700), (-6150, -4250), (-6400, -5200), (-6600, -6790)],
         rmin=300, grade=0.015)
    # Redrock: the industrial belt behind the yard district, the elevator/ethanol spur, the intermodal ramp, the shops
    # the map plan's belt (Dec 5): round behind the district from its east end by the main to the far side
    spur("Redrock industrial belt", None, M(33950, 0), [(-704, -1331), (-759, -1845), (-1730, -2565), (-3124, -3351),
         (-4542, -4094), (-5438, -3998)], rmin=250, grade=0.02)
    # Redrock's engine terminal (Dec 5, the owner: "both needs a few round houses"): a turntable and two roundhouses on
    # the flat outside the valley curve, the lead off the main past the departure yard, straight into the table from
    # the north-east and on across it into the stall opposite (through_table)
    t45 = (RR_TABLE[0] + 130 * math.cos(math.radians(45)), RR_TABLE[1] + 130 * math.sin(math.radians(45)))
    t22 = (RR_TABLE[0] + 24 * math.cos(math.radians(45)), RR_TABLE[1] + 24 * math.sin(math.radians(45)))
    spur("Redrock engine terminal lead", None, M(39400, 0), [(-5960, -3700), t45, t22], kind="yard", rmin=150,
         level=True)
    spur("Elevator and ethanol spur", None, M(39800, 0), [M(40000, 150), M(40300, 330), M(40500, 380)], kind="industry",
         rmin=150, level=True)
    spur("Intermodal ramp", "Redrock industrial belt", M(34600, 640), [M(34900, 420), M(35400, 420)], kind="industry",
         rmin=150, level=True)
    spur("Diesel and car shops", "Redrock industrial belt", M(38300, 1010), [M(38450, 700), M(38700, 560)], kind="industry",
         rmin=150, level=True)
    return S


RR_TABLE = (-6200.0, -3850.0)      # Redrock's turntable (make_world PADS, TestLineComponent::LayTerminal)


def through_table(points, centre, depth=83.0):
    """A terminal lead run on straight across its turntable (lined for it) into the stall opposite, `depth` m past the
    table's centre (Dec 5: engines stand in that stall and drive out)."""
    p = np.array(points, float)
    c = np.array(centre, float)
    end = p[-1, :2]
    u = (c - end) / np.linalg.norm(c - end)
    extra = [np.r_[end + u * t, p[-1, 2]] for t in np.arange(2.0, np.linalg.norm(c - end) + depth, 2.0)]
    return np.vstack([p, np.array(extra)])


def _loop(c, rx, ry, rot, start_deg=0, n=24):
    out = []
    for k in range(n + 1):
        a = math.radians(start_deg + 360.0 * k / n)
        x, y = rx * math.cos(a), ry * math.sin(a)
        out.append((c[0] + x * math.cos(rot) - y * math.sin(rot), c[1] + x * math.sin(rot) + y * math.cos(rot)))
    return out


# the Redrock hump yard: exact offsets from the main, on its southeast side (left of the way it runs down the valley)
TRACK = 4.6     # 15 ft track centres
YARDS = [  # name, lead from (station), lead offset, first track at, track spacing along the lead, tracks, end station
    ("Redrock receiving", 35450.0, 12.0, 35560.0, 24.0, 9, 36300.0),
    ("Redrock departure", 37950.0, 12.0, 38060.0, 24.0, 7, 38900.0),
]
BOWL = dict(lead_from=36330.0, lead_off=20.0, groups=5, per_group=8, group_from=36450.0, group_gap=30.0,
            track_gap=22.0, end=37900.0)


def yard_spurs(main):
    """The yard ladders: a lead off the main, then tracks off the lead (and, in the bowl, group leads off the hump lead).
    As in a real ladder, the track that branches first goes farthest out, so no track crosses another."""
    out = []

    def track(name, parent, base, s0, o_from, o_to, s_end, number=8):
        ss = np.append(np.arange(s0, s_end, STEP), s_end)
        xy = [base.off(s, o_from + diverge(number, abs(o_to - o_from), s - s0) * (1 if o_to > o_from else -1)) for s in ss]
        out.append(dict(name=name, parent=parent, xy=np.array(xy), kind="yard", number=number,
                        side=1.0 if o_to > o_from else -1.0))

    for name, lead_from, lead_off, first, gap, n, end in YARDS:
        track(f"{name} track 1", None, main, lead_from, 0.0, lead_off, end)
        for k in range(1, n + 1):
            a = max(first, lead_from + diverge_length(8, lead_off) + 10) + (k - 1) * gap
            here = diverge(8, lead_off, a - lead_from)
            track(f"{name} track {k + 1}", f"{name} track 1", main, a, here, lead_off + (n + 1 - k) * TRACK, end)
    b = BOWL
    track("Redrock hump lead", None, main, b["lead_from"], 0.0, b["lead_off"], b["end"])
    width = b["per_group"] * TRACK
    for g in range(b["groups"]):
        go = b["lead_off"] + (b["groups"] - g) * width
        gs = b["group_from"] + g * b["group_gap"]
        # the hump lead's own centre here (it is still diverging from the main), and its heading
        o_here = diverge(8, b["lead_off"], gs - b["lead_from"])
        a = main.off(gs, o_here)
        a2 = main.off(gs + 1.0, diverge(8, b["lead_off"], gs + 1.0 - b["lead_from"]))
        h = math.atan2(a2[1] - a[1], a2[0] - a[0])
        wp = [main.off(gs + 60 + go * 3.2, go), main.off(b["end"], go)]
        xy = resample(pursue(np.array([a[0], a[1], 0.0]), h, 1.0, 8, wp, 180.0))
        out.append(dict(name=f"Redrock bowl group {g + 1}", parent="Redrock hump lead", xy=xy, kind="yard", number=8, side=1.0))
        gl = Line(np.column_stack([xy, np.zeros(len(xy))]))
        g_on, _ = gl.project(*main.off(gs + 60 + go * 3.2 + 40, go))
        for j in range(1, b["per_group"]):
            d0 = g_on + (j - 1) * b["track_gap"]
            ss = np.append(np.arange(d0, gl.length - 2, STEP), gl.length - 2)
            o_to = (b["per_group"] - j) * TRACK
            txy = np.array([gl.off(d, diverge(8, o_to, d - d0)) for d in ss])
            out.append(dict(name=f"Redrock bowl {g * b['per_group'] + j + 1}", parent=f"Redrock bowl group {g + 1}", xy=txy,
                            kind="yard", number=8, side=1.0))
    return out


def ladder(parent_line, parent_name, name, s0, n, side, gap=24.0, end=None, lead_off=12.0, number=8):
    """A small flat yard beside a line: a lead off it, then n tracks off the lead (first branch farthest out)."""
    out = []
    end = parent_line.length - 20 if end is None else end

    def track(nm, par, a, o_from, o_to):
        ss = np.append(np.arange(a, end, STEP), end)
        xy = [parent_line.off(s, side * (o_from + diverge(number, o_to - o_from, s - a))) for s in ss]
        out.append(dict(name=nm, parent=par, xy=np.array(xy), kind="yard", number=number, side=float(side)))
    track(f"{name} track 1", parent_name, s0, 0.0, lead_off)
    for k in range(1, n + 1):
        a = s0 + diverge_length(number, lead_off) + 10 + (k - 1) * gap
        here = diverge(number, lead_off, a - s0)          # the lead's own offset where this track leaves it
        track(f"{name} track {k + 1}", f"{name} track 1", a, here, lead_off + (n + 1 - k) * TRACK)
    return out


# extra passing sidings, the second main through the valley, and a team track at every town
SIDINGS = [
    {"name": "Timber Ridge siding", "from": 6000.0, "to": 7200.0, "offset": 4.27},
    {"name": "Pinecrest siding", "from": 11400.0, "to": 12600.0, "offset": -4.27},
    {"name": "Granite Gap siding", "from": 25800.0, "to": 27000.0, "offset": -4.27},
    {"name": "Fourmile siding", "from": 31800.0, "to": 33000.0, "offset": 4.27},
    {"name": "Valley second main", "from": 33500.0, "to": 39700.0, "offset": -4.27},
]
TOWNS = [("Hollis", 3150, -1), ("Timber Ridge", 5000, 1), ("Pinecrest", 11300, 1), ("Saddleback", 19500, -1),
         ("Granite Gap", 26400, 1), ("Fourmile", 31700, -1), ("Juniper Flats", 41000, 1), ("Three Canyons", 46300, -1)]


# city transit (laid and graded now; electric trains later): world waypoints
def _ellipse(cx, cy, rx, ry, rot, n=96, start=0.0):
    out = []
    for k in range(n + 1):
        a = math.radians(start + 360.0 * k / n)
        x, y = rx * math.cos(a), ry * math.sin(a)
        out.append((cx + x * math.cos(rot) - y * math.sin(rot), cy + x * math.sin(rot) + y * math.cos(rot)))
    return out


def _on(cx, cy, rx, ry, rot, deg):
    a = math.radians(deg)
    x, y = rx * math.cos(a), ry * math.sin(a)
    return (cx + x * math.cos(rot) - y * math.sin(rot), cy + x * math.sin(rot) + y * math.cos(rot))


LOOP = (-8700, 7200, 1550, 880, 0.1)


def transit(M):
    T = [("Lakeport Circle Line", "metro", _ellipse(*LOOP), 120, True),
         ("North Line", "commuter", [_on(*LOOP, 95), (-8600, 8600), (-8500, 9200), (-8450, 9780)], 250, False),
         ("Westbrook Line", "commuter", [_on(*LOOP, 175), (-11200, 7350), (-11900, 7600), (-12980, 7700)], 250, False),
         ("Copper River Line", "commuter", [_on(*LOOP, 245), (-9300, 6150), (-10200, 5650), (-11200, 5200), (-12980, 4800)], 250, False),
         ("North Shore Line", "commuter", [_on(*LOOP, 50), (-6900, 7800), (-6000, 7850), (-5100, 7700), (-4500, 7450)], 250, False),
         ("Lakefront streetcar", "streetcar", [_on(*LOOP, 330), (-7480, 6650), (-7560, 6250), (-7560, 5950), (-7520, 5720)], 40, False),
         ("Crosstown streetcar", "streetcar", [(-10300, 6700), (-9400, 6900), (-8700, 7200), (-8000, 7650), (-7400, 8200)], 40, False),
         ("Redrock Metro Line 1", "metro", [(-6150, -4250), (-5450, -4500), M(38900, 1700), M(37200, 1500), M(36100, 1600),
                                            M(34900, 1500), M(33300, 1800)], 200, False),
         ("Redrock Metro Line 2", "metro", [M(37250, 700), M(37200, 1500), M(37000, 2300), M(36800, 3100)], 200, False),
         ("Juniper Flats interurban", "streetcar", [(-6150, -4250), (-6700, -3900), (-7250, -3400)], 60, False)]
    return T


# ---------------------------------------------------------------- build it
def network(pts):
    global FLOOD
    ground = Ground()
    try:
        import flood_grade as fg
        if (ROOT / "Assets/Textures/Grass/flood_map_lutrgba8.png").exists():
            FLOOD = fg.FloodLevel()
    except Exception as e:   # no flood map yet: lay as before
        print("no design flood:", e)
    main = Line(pts)
    M = lambda s, o: tuple(main.off(s, o))
    lines = {}           # name -> Line (for children)
    spurs = []

    def add(name, parent, xy, number, side, kind, level, grade, from_d):
        if name in KEEP:
            # as already built (the ground was made round it): kept exactly (Dec 5, make_line --keep-main)
            k = KEEP[name]
            lines[name] = Line(np.array(k["points"], float))
            spurs.append({"name": name, "parent": parent, "from": k["from"], "number": k["number"], "side": k["side"],
                          "kind": k["kind"], "points": k["points"], "bridges": k.get("bridges", []), "kept": True})
            if k.get("loop_at") is not None:
                spurs[-1]["loop_at"] = k["loop_at"]       # its end loop too
            return
        par = main if parent is None else lines[parent]
        z0 = float(par.at(from_d)[2])
        xy = resample(xy)
        z = profile(xy, z0, ground, grade, level)
        line = Line(np.column_stack([xy, z]))
        lines[name] = line
        spurs.append({"name": name, "parent": parent, "from": round(from_d, 2), "number": number, "side": side,
                      "kind": kind, "points": [[round(float(a), 3) for a in q] for q in line.p]})

    # the engine terminal lead (make_line.spurs) is spur 0; it stays first so its index doesn't move
    for sp in plan(main, M):
        par = main if sp["parent"] is None else lines[sp["parent"]]
        d, miss = par.project(*sp["branch"])
        h = par.heading(d)
        a = par.at(d)
        first = np.array(sp["waypoints"][0], float)
        rel = first - a[:2]
        side = 1.0 if (math.cos(h) * rel[1] - math.sin(h) * rel[0]) > 0 else -1.0
        xy = pursue(a, h, side, sp["number"], sp["waypoints"], sp["rmin"], sp["closed"])
        add(sp["name"], sp["parent"], xy, sp["number"], side, sp["kind"], sp["level"], sp["grade"], d)
    for sp in spurs:
        if sp["name"] == "Redrock engine terminal lead" and not sp.get("kept"):
            p = through_table(sp["points"], RR_TABLE)
            sp["points"] = [[round(float(a), 3) for a in q] for q in p]
            lines[sp["name"]] = Line(p)
    belt = lines["Lakeport Belt Railway"]
    bs, _ = belt.project(-10150, 6070)
    for y in yard_spurs(main) + ladder(belt, "Lakeport Belt Railway", "Lakeport belt yard", bs, 4, -1, end=bs + 650):
        par = main if y["parent"] is None else lines[y["parent"]]
        d, _ = par.project(*y["xy"][0])
        add(y["name"], y["parent"], y["xy"], y["number"], y["side"], y["kind"], True, None, d)
    # Lakeport storage (Dec 5, the owner: "trains stored on the lines"): a ladder of stub tracks off the main at the
    # east end of Lakeport yard, on the south side
    for y in ladder(main, None, "Lakeport storage", 1090.0, 4, -1, end=1760.0):
        d, _ = main.project(*y["xy"][0]) if y["parent"] is None else lines[y["parent"]].project(*y["xy"][0])
        add(y["name"], y["parent"], y["xy"], y["number"], y["side"], y["kind"], True, None, d)
    for name, st, sd in TOWNS:
        ss = np.append(np.arange(st - 150, st + 160, STEP), st + 160)
        xy = [main.off(s, sd * diverge(8, 4.6, s - (st - 150))) for s in ss]
        add(f"{name} team track", None, xy, 8, float(sd), "town", True, None, st - 150.0)
    tr = []
    for name, kind, wp, rmin, closed in transit(M):
        if name in KEEP_TRANSIT:
            tr.append(dict(KEEP_TRANSIT[name], kept=True))
            continue
        start = np.array(wp[0], float)
        nxt = np.array(wp[1], float)
        h = math.atan2(nxt[1] - start[1], nxt[0] - start[0])
        xy = pursue(start, h, 1.0, 30, wp[1:], rmin, closed)[1:]
        xy = resample(xy)
        z0 = max(float(ground.at(xy[0, 0], xy[0, 1])), float(flood_floor(xy[:1])[0]))
        z = profile(xy, z0, ground, 0.03 if kind != "streetcar" else 0.05, False, hold=0.0)
        spans = []
        others = [main] + list(lines.values())
        al = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(xy, axis=0).T))])
        for o in others:
            for dc, zc in _crossings(xy, al, o):
                spans.append((dc - 15.0, dc + 15.0))
                top = zc + 7.0
                z = np.maximum(z, top - 0.04 * np.maximum(np.abs(al - dc) - 15.0, 0.0))
        tr.append({"name": name, "kind": kind, "closed": closed, "bridges": [[round(a, 1), round(b, 1)] for a, b in spans],
                   "points": [[round(float(a), 3) for a in q] for q in np.column_stack([xy, z])]})
    # The connections (Dec 5, the owner: "finish laying all the tracks and connect them"): every transit line joined to
    # the freight network by a track of its own, as real systems keep one to bring their cars in and out: off the
    # nearest freight track (a proper turnout there) to where it meets the transit line, graded between the two
    from scipy.spatial import cKDTree as _KD
    freight = [("__main__", main)] + [(sp["name"], lines[sp["name"]]) for sp in spurs if sp["kind"] in ("freight", "yard")
                                      and sp["name"] in lines and "terminal" not in sp["name"] and "storage" not in sp["name"]]
    for t in tr:
        TIGHT = None if t["name"] != "Copper River Line" else True   # it starts right beside the Lakeport branch (Dec 5)
        tp = np.array(t["points"])
        tal = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(tp[:, :2], axis=0).T))])
        inner = (tal > (80 if TIGHT is None else 30)) & (tal < tal[-1] - (80 if TIGHT is None else 30))
        if not inner.any():
            continue
        tree = _KD(tp[inner, :2])
        ttree = _KD(tp[:, :2])
        cands, extra = [], []
        for pname, line in freight:
            q = line.p[::3, :2]
            dd, ii = tree.query(q)
            for k in np.argsort(dd)[:40]:
                if (150.0 if TIGHT is None else 60.0) <= dd[k] <= 3500.0:
                    cands.append((float(dd[k]), pname, line, q[k], tp[inner][ii[k]]))
            # and places on the transit line ahead of the freight track, within 50 degrees of the way it runs (Dec 5:
            # the nearest place can be off behind it, so the track would have to loop round to reach it)
            ti = tp[inner]
            for k in np.argsort(dd)[:60]:
                dk, _ = line.project(*q[k])
                hk = line.heading(dk)
                for j in tree.query_ball_point(q[k], 1200.0)[::6]:
                    v = ti[j, :2] - q[k]
                    r = float(np.hypot(*v))
                    if r < 150.0:
                        continue
                    off = (math.atan2(v[1], v[0]) - hk + math.pi) % (2 * math.pi) - math.pi
                    if abs(off) < math.radians(50.0):
                        extra.append((r, pname, line, q[k], ti[j]))
        cands.sort(key=lambda c: c[0])
        extra.sort(key=lambda c: c[0])
        cands = cands[:60] + extra[:400]          # the nearest places first, then the ones ahead
        WHY = {}
        limit = {"streetcar": 0.05, "metro": 0.045}.get(t["kind"], 0.035)   # metros climb up to ~4.5%
        found = None
        tried = 0
        for dist, pname, line, a_xy, b in cands:
            tried += 1
            if tried > 460:
                break
            d, _ = line.project(*a_xy)
            h = line.heading(d)
            a = line.at(d)
            # it joins the transit line through a turnout (Dec 5, real working track): it comes in alongside the
            # transit line and meets it at a turnout's angle (tried both ways along it, from a few approach places)
            jb = int(np.argmin(np.hypot(*(tp[:, :2] - b[:2]).T)))
            j0, j1 = max(0, jb - 3), min(len(tp) - 1, jb + 3)
            u0 = tp[j1, :2] - tp[j0, :2]
            u0 = u0 / np.linalg.norm(u0)
            first = 1 if float(u0 @ (b[:2] - a[:2])) >= 0 else -1
            z0, z1 = float(a[2]), float(tp[jb, 2])
            got = None
            for dirn in (first, -first):
                u = u0 * dirn
                nrm = np.array([-u[1], u[0]])
                offside = 1.0 if float(nrm @ (a[:2] - b[:2])) > 0 else -1.0
                for D, off, lead in ((260.0, 20.0, 0.0), (200.0, 14.0, 0.0), (340.0, 28.0, 0.0), (160.0, 10.0, 0.0),
                                     (260.0, 20.0, 260.0), (340.0, 28.0, 400.0), (200.0, 14.0, 500.0)):
                    approach = b[:2] - u * D + nrm * offside * off
                    # a lead-in further back along the transit line (wider out), so it's already lined up
                    wps = ([tuple(b[:2] - u * (D + lead) + nrm * offside * (off + lead * 0.25))] if lead > 0 else []) + [tuple(approach)]
                    if np.hypot(*(approach - a[:2])) < 100.0:
                        WHY["close"] = WHY.get("close", 0) + 1
                        continue
                    rel = approach - a[:2]
                    side = 1.0 if (math.cos(h) * rel[1] - math.sin(h) * rel[0]) > 0 else -1.0
                    rel = np.array(wps[0]) - a[:2]
                    side = 1.0 if (math.cos(h) * rel[1] - math.sin(h) * rel[0]) > 0 else -1.0
                    xy = np.asarray(pursue(a, h, side, 10, wps + [tuple(b[:2])], 150.0))
                    if len(xy) < 3 or np.hypot(*(xy[-1] - b[:2])) > 6.0:
                        WHY["reach"] = WHY.get("reach", 0) + 1
                        continue                      # couldn't swing round to it from here
                    hd = np.unwrap(np.arctan2(*np.diff(xy[::8], axis=0).T[::-1]))
                    if float(np.abs(np.diff(hd)).sum()) > math.radians(220.0):
                        WHY["turn"] = WHY.get("turn", 0) + 1
                        continue                      # it would loop round to get there (Dec 5): another place
                    last = xy[-1] - xy[max(0, len(xy) - 20)]
                    if abs(math.atan2(u[0] * last[1] - u[1] * last[0], u @ last)) > math.radians(9.0):
                        WHY["angle"] = WHY.get("angle", 0) + 1
                        continue                      # not coming in alongside: no turnout fits
                    # and it mustn't run over the transit line itself on the way in
                    near = float(ttree.query(xy[:-260:4])[0].min()) if len(xy) > 264 else 99.0
                    if near < 4.0:
                        WHY["over"] = WHY.get("over", 0) + 1
                        continue
                    xy = resample(xy)
                    L = float(np.hypot(*np.diff(xy, axis=0).T).sum())
                    if L < 60 or abs(z1 - z0) / L > limit:
                        WHY["grade"] = WHY.get("grade", 0) + 1
                        continue
                    got = (side, xy, L, dirn)
                    break
                if got:
                    break
            if got is None:
                continue
            side, xy, L, dirn = got
            found = (pname, d, side, xy, L, z0, z1, jb, dirn)
            break
        if found is None and t["name"] == "Copper River Line" and "Lakeport branch" in lines:
            # The Copper River Line starts beside the Lakeport branch but runs back the other way, so a train off the
            # branch would have to reverse onto it (Dec 5, the owner said yes to a wye): the connection leaves the
            # branch beyond Union Station, swings round to the west and comes back in alongside the Copper River Line
            # through a turnout, so trains come and go both ways without reversing.
            br = lines["Lakeport branch"]
            tal_ = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(tp[:, :2], axis=0).T))])
            du, _ = br.project(*tp[0, :2])
            for b_al in (500.0, 700.0, 900.0, 1100.0, 1400.0):
                jb = int(np.argmin(np.abs(tal_ - b_al)))
                b = tp[jb]
                u = tp[min(jb + 3, len(tp) - 1), :2] - tp[max(jb - 3, 0), :2]
                u = u / np.linalg.norm(u)
                for dd in (150.0, 250.0, 350.0, 500.0):
                    d = du + dd
                    if d > br.length - 30:
                        continue
                    h = br.heading(d)
                    a = br.at(d)
                    left = np.array([-math.sin(h), math.cos(h)])
                    for swing in (350.0, 500.0, 250.0):
                        mid = (a[:2] + b[:2]) / 2 + left * swing
                        nrm = np.array([-u[1], u[0]])
                        offside = 1.0 if float(nrm @ (mid - b[:2])) > 0 else -1.0
                        approach = b[:2] - u * 260.0 + nrm * offside * 20.0
                        xy = np.asarray(pursue(a, h, 1.0, 10, [tuple(mid), tuple(approach), tuple(b[:2])], 150.0))
                        if len(xy) < 3 or np.hypot(*(xy[-1] - b[:2])) > 6.0:
                            continue
                        last = xy[-1] - xy[max(0, len(xy) - 20)]
                        if abs(math.atan2(u[0] * last[1] - u[1] * last[0], u @ last)) > math.radians(9.0):
                            continue
                        hd = np.unwrap(np.arctan2(*np.diff(xy[::8], axis=0).T[::-1]))
                        if float(np.abs(np.diff(hd)).sum()) > math.radians(330.0):
                            continue
                        xy = resample(xy)
                        L = float(np.hypot(*np.diff(xy, axis=0).T).sum())
                        z0, z1 = float(a[2]), float(b[2])
                        if abs(z1 - z0) / L > limit:
                            continue
                        found = ("Lakeport branch", d, 1.0, xy, L, z0, z1, jb, 1)
                        break
                    if found:
                        break
                if found:
                    print(f"  (Copper River Line: joined by a turning connection from the Lakeport branch)")
                    break
        if found is None and not t["closed"]:
            # no room for a turnout along it: join it end-on instead (the city line's own track runs on into the
            # connection at one of its ends), coming in lined up with the line
            for jb in (0, len(tp) - 1):
                inward = tp[min(jb + 4, len(tp) - 1), :2] - tp[jb, :2] if jb == 0 else tp[jb - 4, :2] - tp[jb, :2]
                u = inward / np.linalg.norm(inward)
                tries = []
                for pname, line in freight:
                    q = line.p[::3, :2]
                    dd = np.hypot(*(q - tp[jb, :2]).T)
                    for k in np.argsort(dd)[:30]:
                        if 90.0 <= dd[k] <= 3500.0:
                            tries.append((float(dd[k]), pname, line, q[k]))
                tries.sort(key=lambda c: c[0])
                for dist, pname, line, a_xy in tries[:80]:
                    d, _ = line.project(*a_xy)
                    h = line.heading(d)
                    a = line.at(d)
                    for D in (200.0, 320.0, 140.0, 90.0, 60.0):
                        wps = [tuple(tp[jb, :2] - u * D)]
                        if np.hypot(*(np.array(wps[0]) - a[:2])) < 40.0:
                            continue
                        rel = np.array(wps[0]) - a[:2]
                        side = 1.0 if (math.cos(h) * rel[1] - math.sin(h) * rel[0]) > 0 else -1.0
                        xy = np.asarray(pursue(a, h, side, 10, wps + [tuple(tp[jb, :2])], 150.0))
                        if len(xy) < 3 or np.hypot(*(xy[-1] - tp[jb, :2])) > 6.0:
                            continue
                        hd = np.unwrap(np.arctan2(*np.diff(xy[::8], axis=0).T[::-1]))
                        if float(np.abs(np.diff(hd)).sum()) > math.radians(220.0):
                            continue
                        last = xy[-1] - xy[max(0, len(xy) - 20)]
                        if abs(math.atan2(u[0] * last[1] - u[1] * last[0], u @ last)) > math.radians(6.0):
                            continue
                        if len(xy) > 64 and float(ttree.query(xy[:-40:4])[0].min()) < 4.0:
                            continue
                        xy = resample(xy)
                        L = float(np.hypot(*np.diff(xy, axis=0).T).sum())
                        z0, z1 = float(a[2]), float(tp[jb, 2])
                        if L < 60 or abs(z1 - z0) / L > limit:
                            continue
                        found = (pname, d, side, xy, L, z0, z1, jb, 1 if jb == 0 else -1)
                        break
                    if found:
                        break
                if found:
                    print(f"  ({t['name']}: joined end-on)")
                    break
        if found is None:
            print(f"no connection for {t['name']} ({len(cands)} places tried)", WHY)
            continue
        pname, d, side, xy, L, z0, z1, jb, dirn = found
        al = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(xy, axis=0).T))])
        z = z0 + (z1 - z0) * al / al[-1]
        own = np.column_stack([xy, z])
        # and on along the transit line's own rails (not laid again: rails_to) to its end, or round a loop line and
        # back into itself (loop_at), so a train lined onto the connection runs out onto the city line
        if t["closed"]:
            on = np.vstack([tp[jb:], tp[:jb + 1]]) if dirn > 0 else np.vstack([tp[jb::-1], tp[:jb - 1:-1]])
        else:
            on = tp[jb:] if dirn > 0 else tp[jb::-1]
        on = on[1:]
        on = on[np.hypot(*(on[:, :2] - own[-1, :2]).T) > 0.5] if not t["closed"] else on
        pts_all = np.vstack([own, on]) if len(on) else own
        lines[f"{t['name']} connection"] = Line(pts_all)
        item = {"name": f"{t['name']} connection", "parent": None if pname == "__main__" else pname,
                "from": round(d, 2), "number": 10, "side": side, "kind": "freight", "rails_to": round(L, 2),
                "points": [[round(float(u), 3) for u in q] for q in pts_all]}
        if t["closed"] and len(on):
            item["loop_at"] = round(L, 2)
        spurs.append(item)
        print(f"connection: {t['name']} <- {pname.replace('__main__', 'main line')}, {L:.0f} m, {abs(z1 - z0) / L:.1%}")
    # End loops (Dec 5, the owner: "make sure it dosnt end"): the long branches end in a loop that runs back into the
    # branch itself, so a train lined onto one goes round and round. A full circle tangent to the branch's end, on
    # whichever side is clear of every other track; where there's no room, the end stays a plain one.
    from scipy.spatial import cKDTree as _KD2
    LOOPED = ("Redrock industrial belt", "East interchange", "South interchange", "Black Peak coal branch",
              "Lakeport Belt Railway", "Lakeport docks")
    every = [main.p[:, :2]] + [np.array(sp["points"])[:, :2] for sp in spurs] + [np.array(t["points"])[:, :2] for t in tr]
    for sp in spurs:
        if sp["name"] not in LOOPED or sp.get("loop_at") is not None:
            continue
        p = np.array(sp["points"], float)
        if sp["name"] == "Black Peak coal branch":
            # it already ended in a rough loop by the mine: cut that off where it began, and close it properly
            cut = int(np.argmin(np.hypot(*(p[:, :2] - np.array([3500.0, -5750.0])).T)))
            p = p[:cut + 1]
        mine = p[:-80, :2] if len(p) > 120 else p[:1, :2]      # its own track too, short of its last 160 m
        others = _KD2(np.concatenate([q for q, own in zip(every, [None] + spurs + tr) if own is not sp] + [mine]))
        end = p[-1]
        h = math.atan2(p[-1, 1] - p[-6, 1], p[-1, 0] - p[-6, 0])
        best = None
        for R in (180.0, 220.0, 260.0, 150.0):
            for side in (1.0, -1.0):
                c = end[:2] + R * np.array([-math.sin(h), math.cos(h)]) * side
                a0 = math.atan2(end[1] - c[1], end[0] - c[0])
                n = int(2 * math.pi * R / STEP)
                th = a0 + side * np.linspace(0, 2 * math.pi, n + 1)[1:]
                ring = np.c_[c[0] + R * np.cos(th), c[1] + R * np.sin(th)]
                inside = (ring[:, 0] > ground.min[0] + 60) & (ring[:, 1] > ground.min[1] + 60) & \
                         (ring[:, 0] < ground.min[0] + ground.cell * ground.h.shape[1] - 60) & \
                         (ring[:, 1] < ground.min[1] + ground.cell * ground.h.shape[0] - 60)
                clear = float(others.query(ring)[0].min())
                if inside.all() and clear > 25.0 and (best is None or clear > best[0]):
                    best = (clear, ring)
            if best:
                break
        if not best:
            print(f"end loop: no room at the end of {sp['name']}")
            continue
        ring = best[1]
        L0 = float(np.hypot(*np.diff(p[:, :2], axis=0).T).sum())
        loop = np.c_[ring, np.full(len(ring), p[-1, 2])]
        sp["points"] = [[round(float(u), 3) for u in q] for q in np.vstack([p, loop])]
        sp["loop_at"] = round(L0, 2)
        sp.pop("kept", None)                          # its bridges are worked out again with the loop
        lines[sp["name"]] = Line(np.array(sp["points"], float))
        print(f"end loop: {sp['name']} (radius {np.hypot(*(ring[0] - ring[len(ring) // 2])) / 2:.0f} m)")
    # bridges: wherever a line is over water (the river, the lake's edge), plus the transit flyovers
    import make_world as mw
    for item in spurs + tr:
        if item.pop("kept", False):
            continue                                   # as built: its bridges too
        p = np.array(item["points"])
        al = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p[:, :2], axis=0).T))])
        wet = mw.lake_shore(p[:, :2]) > -12.0
        # a bank over 9 m (30 ft) high is a bridge on a real railroad (as make_bridges.pick does for the main): the
        # valley stays as it is under it and the flood runs through
        wet |= (p[:, 2] - ground.at(p[:, 0], p[:, 1])) > 9.0
        spans = [tuple(b) for b in item.get("bridges", [])]
        i = 0
        while i < len(wet):
            if wet[i]:
                j = i
                while j + 1 < len(wet) and wet[j + 1]:
                    j += 1
                spans.append((max(0.0, al[i] - 12.0), min(al[-1], al[j] + 12.0)))
                i = j + 1
            else:
                i += 1
        spans.sort()
        merged = []
        for a, b in spans:
            if merged and a <= merged[-1][1] + 5:
                merged[-1] = (merged[-1][0], max(merged[-1][1], b))
            else:
                merged.append((a, b))
        own = item.get("rails_to", al[-1] + 1.0)        # a connection's run along a transit line is that line's track
        item["bridges"] = [[round(a, 1), round(min(b, own), 1)] for a, b in merged if a < own - 1.0]
    return spurs, SIDINGS, tr


def _crossings(xy, al, other):
    """Where the polyline xy (distances al) crosses the Line other: [(distance along xy, other's rail height)]."""
    out = []
    B = other.p[:, :2]
    lo, hi = xy.min(0) - 5, xy.max(0) + 5
    near = np.nonzero((B[:, 0] > lo[0]) & (B[:, 0] < hi[0]) & (B[:, 1] > lo[1]) & (B[:, 1] < hi[1]))[0]
    if len(near) == 0:
        return out
    j0, j1 = max(0, near.min() - 1), min(len(B) - 1, near.max() + 1)
    q, sv = B[j0:j1], B[j0 + 1:j1 + 1] - B[j0:j1]
    for i in range(0, len(xy) - 1):
        p, r = xy[i], xy[i + 1] - xy[i]
        den = r[0] * sv[:, 1] - r[1] * sv[:, 0]
        ok = np.abs(den) > 1e-9
        t = ((q[:, 0] - p[0]) * sv[:, 1] - (q[:, 1] - p[1]) * sv[:, 0]) / np.where(ok, den, 1)
        u = ((q[:, 0] - p[0]) * r[1] - (q[:, 1] - p[1]) * r[0]) / np.where(ok, den, 1)
        for k in np.nonzero(ok & (t >= 0) & (t < 1) & (u >= 0) & (u <= 1))[0]:
            jj = j0 + k
            zc = other.p[jj, 2] + (other.p[min(jj + 1, len(B) - 1), 2] - other.p[jj, 2]) * u[k]
            out.append((al[i] + t[k] * np.hypot(*r), float(zc)))
    return out
