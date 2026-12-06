"""Town sites (Dec 6, the owner: "ok get it fixed", the mountain towns' lots too steep to build on): where each town
is, its grid's heading and its size, and the ground it's graded to, so a town sits on a bench, not a mountainside.

From Gem/Source/Sim/StationData.h and Assets/Lines/mountain.json, the same towns the game seeds (Towns::Build):
  - the city round each union station (size 4)
  - a town round each depot on the main (size 2)
  - a neighbourhood at a commuter or metro stop with no town within 1400 m (size 1)
Each town's site reaches as far as it can grow (Sim/Economy: a ring a step, up to size + 2), and its ground is graded
there to a gentle bench: the site's best-fit plane, with up to 30% of the natural rise and fall kept (it still rolls a
little; less on a mountainside), the plane's own grade held under 5%. Where that would mean cutting or filling more than
about 30 m (a town in a pass), the grading gives out and the mountain stays: the town fills the bench it gets. make_world.py's town_beds() lays it into the height map, make_forest.py keeps
trees off it.

Writes Assets/World/town_sites.json and Gem/Source/Sim/TownSites.h. Run from the repo root (needs bpy-free numpy,
scipy): python3 Tools/make_town_sites.py
"""
import json
import math
import re
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools"))

BLOCK, CORRIDOR = 120.0, 40.0     # Sim/Economy.cpp: a block 400 ft, Front Street 40 m off the track
GRID = 30.0                       # the graded ground's sample spacing (m)
KEEP = 0.30                       # how much of the natural relief stays
MAX_GRADE = 0.05


def read_stations():
    text = (ROOT / "Gem" / "Source" / "Sim" / "StationData.h").read_text()
    rows = re.findall(r'\{"([^"]+)", (-?\d+), ([\d.]+), (-?\d+), (\d+), ([\d.]+), (\d+), "([^"]*)"\}', text)
    return [{"name": r[0], "line": int(r[1]), "along": float(r[2]), "side": int(r[3]), "kind": int(r[4]),
             "building": int(r[6])} for r in rows]


def polyline(points):
    p = np.array(points)[:, :2]
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
    return p, s


def at(line, s):
    p, ls = line
    s = float(np.clip(s, 0, ls[-1]))
    i = int(np.clip(np.searchsorted(ls, s), 1, len(p) - 1))
    f = p[i] - p[i - 1]
    f /= max(np.linalg.norm(f), 1e-9)
    return p[i - 1] + f * (s - ls[i - 1]), math.atan2(f[1], f[0])


def sites():
    data = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    lines = {-1: polyline(data["points"])}
    for i, t in enumerate(data["transit"]):
        lines[i] = polyline(t["points"])
    st = read_stations()
    out = []

    def add(k, size):
        s = st[k]
        xy, ang = at(lines[s["line"]], s["along"])
        out.append({"name": s["name"], "station": k, "x": float(xy[0]), "y": float(xy[1]), "angle": ang, "size": size})

    for k, s in enumerate(st):
        if s["line"] in lines and s["building"] and (s["kind"] == 3 or "Union Station" in s["name"]):
            add(k, 4)
    for k, s in enumerate(st):
        if s["line"] in lines and s["kind"] == 0 and not (s["building"] and "Union Station" in s["name"]):
            add(k, 2)
    for k, s in enumerate(st):
        if s["line"] not in lines or s["kind"] != 1 or (s["building"] and "Union Station" in s["name"]):
            continue
        xy, _ = at(lines[s["line"]], s["along"])
        if all(math.hypot(t["x"] - xy[0], t["y"] - xy[1]) >= 1400.0 for t in out):
            add(k, 1)
    return out


def grade(towns):
    """each site's graded ground: samples every GRID m over its reach, in the town's frame (u along the track)"""
    import make_world as mw
    mw._TOWNS = []          # the natural ground: no benches from an earlier run under it
    pts = mw.line_points()
    m = mw.Mountain(pts)
    spans = m.tunnels()
    from scipy.ndimage import gaussian_filter
    for t in towns:
        R = min(t["size"] + 2, 6)
        c, s = math.cos(t["angle"]), math.sin(t["angle"])

        def bench_for(Dn, Dp, U):
            """the bench over u in +-U, v from -(Dn blocks) to +(Dp blocks) (a side with 0 blocks: just the corridor)"""
            vlo = -(CORRIDOR + Dn * BLOCK + 20.0) if Dn else -CORRIDOR
            vhi = (CORRIDOR + Dp * BLOCK + 20.0) if Dp else CORRIDOR
            us = np.arange(-U, U + 0.1, GRID)
            vs = np.arange(vlo, vhi + 0.1, GRID)
            UU, VV = np.meshgrid(us, vs)
            X = t["x"] + UU * c - VV * s
            Y = t["y"] + UU * s + VV * c
            h = m.ground(np.stack([X.ravel(), Y.ravel()], 1), spans)[0].reshape(UU.shape)
            # the best-fit plane, its grade held down, through the site's middle height
            A = np.stack([UU.ravel(), VV.ravel(), np.ones(UU.size)], 1)
            gu, gv, z0 = np.linalg.lstsq(A, h.ravel(), rcond=None)[0]
            g = math.hypot(gu, gv)
            if g > MAX_GRADE:
                gu, gv = gu * MAX_GRADE / g, gv * MAX_GRADE / g
            plane = z0 + gu * UU + gv * VV
            z0 = z0 + float(np.median(h - plane))           # as much cut as fill
            plane = z0 + gu * UU + gv * VV
            smooth = gaussian_filter(h, sigma=2.0, mode="nearest")
            # keep 30% of the rise and fall, or less on a mountainside: no more than ~30 m of it across the site
            keep = min(KEEP, 30.0 / max(float(np.ptp(smooth - plane)), 1.0))
            bench = plane + keep * (smooth - plane)
            # how much cutting or filling it takes away from the track (where the town actually stands)
            off = np.abs(VV) > CORRIDOR
            cut = float(np.percentile(np.abs(bench - h)[off], 90)) if off.any() else 0.0
            return us, vs, h, bench, keep, cut

        # On a mountainside a town is a shelf along the line (Dec 6): each side of the track reaches back only as many
        # blocks as can be graded without cutting or filling more than ~35 m over most of it (none on a cliff side);
        # it grows along the line instead.
        def depths(U):
            d = {}
            for side in (1, -1):
                d[side] = 0
                for D in range(R, 0, -1):
                    if bench_for(D if side < 0 else 0, D if side > 0 else 0, U)[5] <= 35.0:
                        d[side] = D
                        break
            if d[1] == 0 and d[-1] == 0:
                cuts = {side: bench_for(1 if side < 0 else 0, 1 if side > 0 else 0, U)[5] for side in (1, -1)}
                d[min(cuts, key=cuts.get)] = 1
            return d

        # how far along the line: as far as it can grow (further for a shelf town), but no further than the bench holds
        result = None
        for blocks in range(min(R + 3, 9), 0, -1):
            U = (blocks + 0.5) * BLOCK + 20.0
            depth = depths(U)
            if blocks > R and min(depth.values()) >= R:
                continue                                    # a town with room both sides doesn't need the extra length
            us, vs, h, bench, keep, cut = bench_for(depth[-1], depth[1], U)
            result = (U, depth, us, vs, h, bench, keep, cut)
            if cut <= 40.0:
                break
        U, depth, us, vs, h, bench, keep, cut = result
        t.update({"along": int(round((U - 20.0) / BLOCK - 0.5)), "depth": [depth[-1], depth[1]], "reach": [U, float(max(-vs[0], vs[-1]))], "grid": GRID, "u0": float(us[0]),
                  "v0": float(vs[0]), "nu": len(us), "nv": len(vs), "ground": [round(float(z), 2) for z in bench.ravel()],
                  "relief_before": round(float(h.max() - h.min()), 1), "relief_after": round(float(bench.max() - bench.min()), 1),
                  "keep": round(keep, 3), "cut90": round(cut, 1)})
    return towns


def write(towns):
    out = ROOT / "Assets" / "World" / "town_sites.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    json.dump(towns, open(out, "w"))
    rows = ",\n".join('        {"%s", %d, %.1f, %.1f, %.5f, %d, %d, %d, %d}' % (t["name"], t["station"], t["x"], t["y"], t["angle"],
                                                                            t["size"], t["depth"][1], t["depth"][0], t["along"])
                      for t in towns)
    (ROOT / "Gem" / "Source" / "Sim" / "TownSites.h").write_text(
        "#pragma once\n// Made by Tools/make_town_sites.py: the towns, at their stations (StationData index), their grid's\n"
        "// heading (radians, along the track) and starting size. The ground under each is graded to a bench to match\n"
        "// (make_world.py town_beds). Don't edit by hand.\n\n"
        "namespace IronHorizon::Sim::TownSites\n{\n"
        "    // left, right: how many blocks a town reaches back from the track on its left (+v) and right (-v) (a mountainside\n"
        "    // town is a shelf along the line, growing along it; 0: none that side); along: how many blocks each way along it\n"
        "    struct Site { const char* name; int station; double x, y, angle; int size; int left, right, along; };\n"
        "    inline constexpr Site Sites[] = {\n" + rows + "\n    };\n"
        f"    inline constexpr int Count = {len(towns)};\n}}\n")


if __name__ == "__main__":
    towns = grade(sites())
    write(towns)
    for t in towns:
        print("%-32s size %d along %d depth %s  relief %5.1f m -> %5.1f m  cut/fill (90%%) %4.1f m" % (t["name"], t["size"], t["along"], t["depth"],
              t["relief_before"], t["relief_after"], t["cut90"]))
