"""Iron Horizon's first test line: up the side of a snowy mountain and back down (the owner, Dec 1 2026: "go up the
side of a mountain in snow, starts on the bottom and goes up thru some tunnels and then up on top of the mountain and
then back down it. 1 mile in game should be the same as 1 mile in real life").

Real scale throughout: metres, 1 m in the game is 1 m. Laid out like a surveyor would: stretches of a set length,
curve and grade, joined by easements, with mountain-railroad limits (2% ruling grade, curves no tighter than 300 m).

  - the west valley: a level yard to start in
  - the climb up the north face: a long pull east, a horseshoe curve, back west higher up, a second horseshoe, then
    east again to the top, through tunnels where rock spurs come down the mountainside
  - over the top: a level stretch across the saddle between two peaks
  - the descent down the south face, with its own horseshoes, to a level yard in the south valley

Writes:
  Assets/Lines/mountain.json        the line every 20 m (x, y, z), its stretches, tunnels, and the mountain's controls
  Gem/Source/Sim/TestLineData.h     the same points for the game and the physics checks (Track.cpp TestLinePoints)

usage: python3 Tools/make_line.py [--map out.png]
"""
import json
import math
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
STEP = 20.0
EASEMENT = 150.0
R = 300.0      # horseshoe radius, m (about a 6 degree curve, normal for mountain railroads)
GRADE = 0.02   # the ruling grade, 2%

# (length m, curvature 1/m (+ turns left), grade, name)
CLIMB = [
    (1000, 0, 0, "West valley yard"),
    (300, 0, GRADE * 0.5, "Easing onto the climb"),
    (1600, 1 / 3000, GRADE, "Up the valley side"),
    (1600, -1 / 2400, GRADE, "Along the north face"),
    (1600, 1 / 3500, GRADE, "Along the north face"),
    (math.pi * R, -1 / R, GRADE, "First horseshoe"),
    (1300, 1 / 3000, GRADE, "Back west, higher up"),
    (1300, -1 / 2800, GRADE, "Back west, higher up"),
    (1200, 0, GRADE, "Back west, higher up"),
    (math.pi * R, 1 / R, GRADE, "Second horseshoe"),
    (1600, -1 / 3200, GRADE, "East toward the top"),
    (1600, 1 / 2600, GRADE, "East toward the top"),
    (1600, 0, GRADE, "East toward the top"),
    (1400, -1 / 3000, GRADE, "Below the saddle"),
    (math.pi / 2 * 600, -1 / 600, GRADE * 0.6, "Turning up onto the saddle"),
]
TOP = [
    (1400, 0, 0, "Over the top"),
    (math.pi / 2 * 600, -1 / 600, -GRADE * 0.5, "Off the saddle"),
]
DESCENT = [
    (1600, 1 / 3000, -GRADE, "Down the south face"),
    (1600, -1 / 2800, -GRADE, "Down the south face"),
    (1500, 0, -GRADE, "Down the south face"),
    (math.pi * R, 1 / R, -GRADE, "Third horseshoe"),
    (1500, -1 / 3000, -GRADE, "East, lower down"),
    (1500, 1 / 2600, -GRADE, "East, lower down"),
    (1300, 0, -GRADE, "East, lower down"),
    (math.pi * R, -1 / R, -GRADE, "Fourth horseshoe"),
    (1600, 1 / 3000, -GRADE, "Down into the south valley"),
    (1600, 0, -GRADE, "Down into the south valley"),
    (None, 0, -GRADE, "Down to the valley floor"),  # as long as it takes to reach the valley floor at 2%
    (1000, 0, 0, "South valley yard"),
]
# The way home (the owner, Dec 4: "make the train line connect in a massive loop, have bridges over water, over a
# few canyons"): out of the south valley yard, round to the north-west and up into the western foothills, north along
# them over the canyons their rivers have cut (the bridges), through the spurs (tunnels), down across the river that
# drains the lake (a bridge over water) and east into the west valley yard again. The last stretch is worked out to
# meet the start exactly (closing()).
RETURN = [
    (math.radians(75) * 800, -1 / 800, 0.0, "Out of the south valley"),
    (600, 0, GRADE * 0.75, "Up into the western foothills"),
    (1600, 1 / 4000, GRADE * 0.75, "Up into the western foothills"),
    (math.radians(50) * 1000, -1 / 1000, GRADE * 0.5, "Turning north along the foothills"),
    (1800, -1 / 6000, 0.004, "North along the foothills"),
    (1800, 1 / 6000, -0.004, "North along the foothills"),
    (1800, -1 / 6000, 0.0, "North along the foothills"),
    (900, 0, -GRADE * 0.9, "Down toward the lake valley"),
]
START = (-7600.0, 5600.0, 0.0)


def lay(stretches, x, y, z, heading, curvature, grade, out, names):
    for length, want_c, want_g, name in stretches:
        c0, g0 = curvature, grade
        if length is None:
            length = max(STEP, z / GRADE - EASEMENT / 2)  # reach the valley floor at the ruling grade, easing out
        n = max(1, int(round(length / STEP)))
        step = length / n
        for i in range(1, n + 1):
            d = i * step
            e = min(1.0, d / EASEMENT)
            smooth = e * e * (3 - 2 * e)
            curvature = c0 + (want_c - c0) * smooth
            grade = g0 + (want_g - g0) * smooth
            heading += curvature * step
            x += math.cos(heading) * step
            y += math.sin(heading) * step
            z = z + grade * step
            out.append((x, y, z))
            names.append(name)
    return x, y, z, heading, curvature, grade


def closing(x, y, z, heading, out, names, name="Home to the west valley yard"):
    """From where the return leaves off to the start, meeting it level and heading east (so the loop has no kink): a
    cubic Hermite curve in plan, sampled finely and then every STEP m, its grade easing to level."""
    p0, p1 = np.array([x, y]), np.array(START[:2])
    d = np.linalg.norm(p1 - p0)
    t0 = np.array([math.cos(heading), math.sin(heading)]) * d * 0.9
    t1 = np.array([1.0, 0.0]) * d * 0.9
    u = np.linspace(0, 1, 4001)[:, None]
    h00, h10, h01, h11 = 2 * u ** 3 - 3 * u ** 2 + 1, u ** 3 - 2 * u ** 2 + u, -2 * u ** 3 + 3 * u ** 2, u ** 3 - u ** 2
    c = h00 * p0 + h10 * t0 + h01 * p1 + h11 * t1
    seg = np.r_[0, np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))]
    L = seg[-1]
    n = max(1, int(round(L / STEP)))
    for i in range(1, n + 1):
        s = L * i / n
        q = np.array([np.interp(s, seg, c[:, 0]), np.interp(s, seg, c[:, 1])])
        f = s / L
        out.append((float(q[0]), float(q[1]), z * (1 - f * f * (3 - 2 * f))))
        names.append(name)
    out[-1] = START                     # the loop closes exactly on the first point


def layout():
    pts, names = [START], ["West valley yard"]
    state = (*START, 0.0, 0.0, 0.0)
    for part in (CLIMB, TOP, DESCENT, RETURN):
        state = lay(part, *state, pts, names)
    closing(state[0], state[1], state[2], state[3], pts, names)
    return np.array(pts), names


def check(pts):
    """Mountain-railroad limits, and that no two parts of the line meet."""
    d = np.diff(pts, axis=0)
    run = np.hypot(d[:, 0], d[:, 1])
    grade = d[:, 2] / run
    heading = np.unwrap(np.arctan2(d[:, 1], d[:, 0]))
    curv = np.abs(np.diff(heading)) / STEP
    tight = 1 / max(curv.max(), 1e-9)
    # clearance between parts of the line more than 1 km apart along it
    n = len(pts)
    worst = 1e9
    for i in range(0, n, 5):
        j = np.arange(n)
        gap = np.abs(j - i)
        gap = np.minimum(gap, n - 1 - gap)          # a loop: along it either way
        far = gap * STEP > 1000
        if not far.any():
            continue
        dist = np.hypot(*(pts[far, :2] - pts[i, :2]).T)
        k = np.argmin(dist)
        worst = min(worst, dist[k])
    return {"length_m": float(run.sum()), "length_miles": float(run.sum() / 1609.344),
            "steepest_grade_pct": float(np.abs(grade).max() * 100), "tightest_curve_m": float(tight),
            "summit_m": float(pts[:, 2].max()), "closest_other_track_m": float(worst)}


def sidings(names):
    """A passing siding across the top (about 1.2 km, room for a 60-car train), one along the foothills on the way
    home, and a second track in the west yard."""
    top = [i for i, n in enumerate(names) if n == "Over the top"]
    foot = [i for i, n in enumerate(names) if n == "Up into the western foothills"]
    return [
        {"name": "Summit siding", "from": top[0] * STEP + 60.0, "to": top[-1] * STEP - 60.0, "offset": 4.27},
        {"name": "Foothills siding", "from": foot[0] * STEP + 100.0, "to": foot[0] * STEP + 1500.0, "offset": -4.27},
        # Lakeport yard (Dec 5): two through tracks beside the main east of the roundhouse lead, track 1 on the north
        # side (your train's cars wait there at the start), track 2 on the south side clear of the lead
        {"name": "Lakeport yard track 1", "from": 160.0, "to": 1060.0, "offset": 4.27},
        {"name": "Lakeport yard track 2", "from": 340.0, "to": 1060.0, "offset": -4.27},
    ] + __import__("make_network").SIDINGS


# The engine terminal's lead (Dec 5, the owner: the roundhouse has to join the yard): a spur off the main line at the
# west end of the yard through a No. 10 switch on the right, its lead curve, a 650 ft (200 m) curve round to southeast,
# then straight into the 120 ft turntable at (-7300, 5420) (Tools/make_terminal.py, TestLineComponent::LayTerminal),
# level with the yard all the way. The table's lead points northwest (135 degrees) at it.
TERMINAL = (-7300.0, 5420.0)
TERMINAL_LEAD_DEG = 135.0
SPUR_NUMBER = 10
SPUR_R = 200.0
TABLE_EDGE = 60 * 0.3048 + 0.35 + 0.6       # the pit's coping, where the lead's rails end
STALL_DEPTH = 83.0                          # the lead runs this far past the table's centre, to the stall's back wall


def _spur_path(x0, y0):
    """The spur's centre from the points at (x0, y0) (heading east on the straight main), every 2 m."""
    frog = 2.0 * math.atan(1.0 / (2.0 * SPUR_NUMBER))
    gauge = 56.5 / 12.0
    r1 = (gauge / (1.0 - math.cos(frog)) + gauge / 2.0) * 0.3048
    a_end = math.radians(TERMINAL_LEAD_DEG - 180.0)          # heading southeast, -45 degrees
    pts = []
    x, y, h = x0, y0, 0.0
    step = 0.5
    out = [(x, y)]
    walked = 0.0
    while h > a_end:
        r = r1 if -h < frog else SPUR_R
        dh = step / r
        x += step * math.cos(h - dh / 2); y += step * math.sin(h - dh / 2); h -= dh
        out.append((x, y))
    # then straight on toward the table
    d = (math.cos(a_end), math.sin(a_end))
    tx = TERMINAL[0] - math.cos(a_end) * TABLE_EDGE
    ty = TERMINAL[1] - math.sin(a_end) * TABLE_EDGE
    run = (tx - x) * d[0] + (ty - y) * d[1]
    n = int(run / step)
    for k in range(1, n + 1):
        out.append((x + d[0] * step * k, y + d[1] * step * k))
    out.append((x + d[0] * run, y + d[1] * run))
    # resample every 2 m
    arr = np.array(out)
    seg = np.hypot(*np.diff(arr, axis=0).T)
    along = np.concatenate([[0], np.cumsum(seg)])
    s2 = np.append(np.arange(0, along[-1], 2.0), along[-1])
    return np.stack([np.interp(s2, along, arr[:, 0]), np.interp(s2, along, arr[:, 1]), np.zeros(len(s2))], 1)


def spurs(pts):
    """The dead-end tracks off the main: the engine terminal's lead. Found where on the yard's straight (y = START's)
    the switch has to be for the straight end of the spur to point at the table's centre."""
    a_end = math.radians(TERMINAL_LEAD_DEG - 180.0)
    n = np.array([-math.sin(a_end), math.cos(a_end)])           # across the table's lead line

    def miss(x0):
        p = _spur_path(x0, START[1])
        return float((p[-1, :2] - np.array(TERMINAL)) @ n)
    lo, hi = START[0] + 5.0, START[0] + 400.0
    for _ in range(60):
        mid = (lo + hi) / 2
        if (miss(lo) < 0) == (miss(mid) < 0):
            lo = mid
        else:
            hi = mid
    x0 = (lo + hi) / 2
    path = _spur_path(x0, START[1])
    # on across the turntable (lined for it) and into the stall opposite, where the engines stand at the start (Dec 5,
    # the owner: "the engines pulling out of the round house")
    c = np.array(TERMINAL)
    end = path[-1, :2]
    u = (c - end) / np.linalg.norm(c - end)
    extra = [np.r_[end + u * t, path[-1, 2]] for t in np.arange(2.0, np.linalg.norm(c - end) + STALL_DEPTH, 2.0)]
    path = np.vstack([path, np.array(extra)])
    lead = {"name": "Engine terminal lead", "parent": None, "from": round(x0 - START[0], 2), "number": SPUR_NUMBER,
            "side": -1.0, "kind": "yard", "points": [[round(float(a), 3) for a in q] for q in path]}
    import make_network
    more, _, transit = make_network.network(pts)
    global TRANSIT
    TRANSIT = transit
    return [lead] + more


TRANSIT = []


def write(pts, names, info, terrain=None):
    lines = ROOT / "Assets" / "Lines"
    lines.mkdir(parents=True, exist_ok=True)
    sides = sidings(names)
    spur = spurs(pts)
    json.dump({"name": "Mountain test line", "step": STEP, "info": info, "sidings": sides, "spurs": spur, "transit": TRANSIT,
               "points": [[round(float(a), 3) for a in p] for p in pts], "names": names,
               "terrain_points": [[round(float(a), 3) for a in p] for p in (pts if terrain is None else terrain)]},
              open(lines / "mountain.json", "w"))
    header = ROOT / "Gem" / "Source" / "Sim" / "TestLineData.h"
    rows = ",\n".join("        {%.3f, %.3f, %.3f}" % tuple(p) for p in pts)
    header.write_text(
        "#pragma once\n// Made by Tools/make_line.py: the mountain test line every 20 m (x, y, z in metres). Don't edit by hand.\n"
        f"// {info['length_miles']:.1f} miles, summit {info['summit_m']:.0f} m, steepest grade {info['steepest_grade_pct']:.2f}%, "
        f"tightest curve {info['tightest_curve_m']:.0f} m.\n\n"
        "namespace IronHorizon::Sim::TestLineData\n{\n"
        "    struct Siding { const char* name; double from, to, offset; };\n"
        "    inline constexpr Siding Sidings[] = {\n" + ",\n".join(
            '        {"%s", %.1f, %.1f, %.2f}' % (x["name"], x["from"], x["to"], x["offset"]) for x in sides) + "\n    };\n"
        "    // dead-end tracks off the main (spurs): through a No. `number` switch on the left (side 1) or right (-1)\n"
        "    // parent: -1 off the main line, else the index of the spur it leaves; kind: 0 freight, 1 yard, 2 industry, 3 town\n"
        "    // loopAt: m along the spur where its end loop comes back into it (-1: a dead end)\n"
        "    // railsTo: m of its own rails; beyond, it runs on a city transit line's track (a connection; -1: all its own)\n"
        "    struct Spur { const char* name; double from; int number; double side; int parent; int kind; int first, count; double loopAt; double railsTo; };\n"
        "    inline constexpr Spur Spurs[] = {\n" + ",\n".join(
            '        {"%s", %.2f, %d, %.1f, %d, %d, %d, %d, %.2f, %.2f}' % (x["name"], x["from"], x["number"], x["side"],
                                                   -1 if x["parent"] is None else [y["name"] for y in spur].index(x["parent"]),
                                                   ["freight", "yard", "industry", "town"].index(x["kind"]),
                                                   sum(len(y["points"]) for y in spur[:k]), len(x["points"]),
                                                   x.get("loop_at", -1.0), x.get("rails_to", -1.0))
            for k, x in enumerate(spur)) + "\n    };\n"
        f"    inline constexpr int SpurPointCount = {sum(len(x['points']) for x in spur)};\n"
        "    inline constexpr double SpurPoints[SpurPointCount][3] = {\n" + ",\n".join(
            "        {%.3f, %.3f, %.3f}" % tuple(q) for x in spur for q in x["points"]) + "\n    };\n"
        "    // city transit lines (laid now; electric trains later): kind 0 metro, 1 commuter, 2 streetcar\n"
        "    struct Transit { const char* name; int kind; bool closed; int first, count; };\n"
        "    inline constexpr Transit Transits[] = {\n" + ",\n".join(
            '        {"%s", %d, %s, %d, %d}' % (x["name"], ["metro", "commuter", "streetcar"].index(x["kind"]),
                                             "true" if x["closed"] else "false",
                                             sum(len(y["points"]) for y in TRANSIT[:k]), len(x["points"]))
            for k, x in enumerate(TRANSIT)) + "\n    };\n"
        "    // bridges (over the river, and the transit lines over other tracks): line index, from, to (m along the line)\n"
        "    struct Span { int line; double from, to; };\n"
        "    inline constexpr Span SpurBridges[] = {\n" + ",\n".join(
            "        {%d, %.1f, %.1f}" % (k, a, b) for k, x in enumerate(spur) for a, b in x.get("bridges", [])) + ("" if any(x.get("bridges") for x in spur) else "        {-1, 0, 0}") + "\n    };\n"
        "    inline constexpr Span TransitBridges[] = {\n" + ",\n".join(
            "        {%d, %.1f, %.1f}" % (k, a, b) for k, x in enumerate(TRANSIT) for a, b in x.get("bridges", [])) + ("" if any(x.get("bridges") for x in TRANSIT) else "        {-1, 0, 0}") + "\n    };\n"
        f"    inline constexpr int TransitPointCount = {sum(len(x['points']) for x in TRANSIT)};\n"
        "    inline constexpr double TransitPoints[TransitPointCount][3] = {\n" + ",\n".join(
            "        {%.3f, %.3f, %.3f}" % tuple(q) for x in TRANSIT for q in x["points"]) + "\n    };\n"
        f"    inline constexpr int Count = {len(pts)};\n"
        "    inline constexpr double Points[Count][3] = {\n" + rows + "\n    };\n}\n")


def draw_map(pts, path):
    from PIL import Image, ImageDraw
    lo, hi = pts[:, :2].min(0) - 800, pts[:, :2].max(0) + 800
    scale = 1400 / (hi - lo).max()
    w, h = int((hi - lo)[0] * scale), int((hi - lo)[1] * scale)
    img = Image.new("RGB", (w, h), (232, 238, 244))
    g = ImageDraw.Draw(img)
    top = pts[:, 2].max()
    xy = [((p[0] - lo[0]) * scale, h - (p[1] - lo[1]) * scale) for p in pts]
    for a, b, p in zip(xy, xy[1:], pts):
        t = p[2] / top
        g.line([a, b], fill=(int(40 + 180 * t), int(60 + 40 * (1 - t)), int(160 * (1 - t))), width=4)
    img.save(path)


def above_floods(pts, names=None):
    """The line raised above the design flood (Tools/flood_grade.py), never in a tunnel; and the stretches raised."""
    import flood_grade as fg
    import make_world as mw
    if not (ROOT / "Assets/Textures/Grass/flood_map_lutrgba8.png").exists():
        return pts, []
    fl = fg.FloodLevel()
    need = fl.floor(pts[:, :2], reach=1)
    m = mw.Mountain(pts, terrain_z=pts[:, 2])
    cover = m.natural(pts[:, :2]) - pts[:, 2]
    need = np.where(cover > mw.TUNNEL_COVER * 0.5, -np.inf, need)        # in and by the tunnels the mountain's dry
    seg = np.r_[np.hypot(*(pts[0, :2] - pts[-1, :2])), np.hypot(*np.diff(pts[:, :2], axis=0).T)]
    pin = np.array([n == 'West valley yard' for n in names]) if names else None   # the west yard and engine terminal stay put (the lake's well below them)
    z = fg.raise_to(pts[:, 2], need, seg, closed=True, pin=pin)
    out = pts.copy()
    out[:, 2] = z
    raised, k = [], 0
    d = z - pts[:, 2]
    while k < len(d):
        if d[k] <= 0.05:
            k += 1
            continue
        j = k
        while j + 1 < len(d) and d[j + 1] > 0.05:
            j += 1
        raised.append((k * STEP, j * STEP, float(d[k:j + 1].max())))
        k = j + 1
    return out, raised


if __name__ == "__main__":
    pts, names = layout()
    terrain = pts.copy()
    raised = []
    old = json.load(open(ROOT / "Assets/Lines/mountain.json")) if (ROOT / "Assets/Lines/mountain.json").exists() else {}
    if "--keep-main" in sys.argv and len(old.get("points", [])) == len(pts) and "terrain_points" in old \
            and np.allclose(np.array(old["points"])[:, :2], pts[:, :2], atol=0.01):
        # the main line exactly as already built (the ground, bridges and tunnels were made round it): only the
        # spurs, connections and transit lines are worked out again (Dec 5)
        pts = np.array(old["points"], float)
        terrain = np.array(old["terrain_points"], float)
        print("keeping the main line as built, and every spur and transit line already there")
        import make_network
        make_network.KEEP = {sp["name"]: sp for sp in old.get("spurs", [])}
        # --redo A,B: lay these spurs again from the plan, with every spur that leaves them (Dec 5: onto the map plan)
        redo = set(next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--redo=")), "").split(",")) - {""}
        grew = True
        while grew:
            grew = False
            for sp in old.get("spurs", []):
                if sp["name"] not in redo and sp.get("parent") in redo:
                    redo.add(sp["name"]); grew = True
        for name in redo:
            make_network.KEEP.pop(name, None)
        if redo:
            print("laying again:", ", ".join(sorted(redo)))
        make_network.KEEP_TRANSIT = {t["name"]: t for t in old.get("transit", [])}
    elif "--no-flood" not in sys.argv:
        pts, raised = above_floods(pts, names)
        for a, b, top in raised:
            if top > 0.3:
                print(f"raised above the floods: mile {a / 1609.344:.2f}-{b / 1609.344:.2f}, up to {top / 0.3048:.0f} ft")
    info = check(pts)
    print(json.dumps(info, indent=1))
    write(pts, names, info, terrain)
    if "--map" in sys.argv:
        draw_map(pts, sys.argv[sys.argv.index("--map") + 1])
