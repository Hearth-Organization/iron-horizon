"""Stations (Dec 5, the owner's list: "stations, platforms and town buildings"): where every station is, from the map
plan (hearth-workspace iron-horizon/mockups/2026-12-05-map-plan/features.py), and the models they're built from.

  - a combination depot in each of the 8 towns on the main, with a low platform along the track
  - Redrock Union Station on the main (depot and a long low platform)
  - the Lakeport Circle Line's 10 stations, the commuter lines' stops and their terminals at the loop, the Redrock
    metro lines' stops: high-level platforms (48 in over the rail) with shelters
  - streetcar and interurban stops every quarter mile or so: a low platform and a small shelter

Writes Gem/Source/Sim/StationData.h (name, line, distance along it, side, kind, length). The game lays the models
(TestLineComponent::LayStations) and the trains on the city lines stop at these platforms.

Models (station frame: x along the track, y out from the track's centre to the platform side, z up, z = 0 the rail top):
  Stations/PlatformSlab, PlatformEdge   a 10 m length of high platform and its yellow edge strip
  Stations/LowSlab                      a 10 m length of low (8 in) platform, for depots and streetcar stops
  Stations/ShelterFrame, ShelterRoof    a 12 m platform canopy on steel posts
  Stations/StopShelter                  a streetcar stop's small glass shelter (frame), StopShelterGlass its glass
  Stations/DepotWalls, DepotRoof, DepotWindows, DepotTrim, DepotBase   a combination depot, our own plain design:
                                        board-and-batten walls, a hipped roof with deep eaves on brackets, an operator's
                                        bay toward the track, a freight-room end with a wide door

Run from the repo root with Blender's Python: python3 Tools/make_stations.py
"""
import json
import math
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_world as mw  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
MILE = 1609.344

# kinds (StationData.h)
DEPOT, HIGH, STREET, UNION = 0, 1, 2, 3


def polyline(p):
    p = np.asarray(p, float)[:, :2]
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
    return p, s


def project(p, s, q):
    """Distance along the polyline (p, s) of its nearest point to q, and how far off it is."""
    q = np.asarray(q, float)
    a, b = p[:-1], p[1:]
    d = b - a
    t = np.clip(((q - a) * d).sum(1) / np.maximum((d * d).sum(1), 1e-9), 0, 1)
    c = a + d * t[:, None]
    e = np.hypot(*(c - q).T)
    i = int(np.argmin(e))
    return float(s[i] + t[i] * np.hypot(*d[i])), float(e[i])


def stations():
    data = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    main, ms = polyline(data["points"])
    L = float(ms[-1])
    transit = {t["name"]: (i, *polyline(t["points"])) for i, t in enumerate(data["transit"])}

    def main_at(s):
        s = s % L
        return np.array([np.interp(s, ms, main[:, 0]), np.interp(s, ms, main[:, 1])])

    def main_off(s, off):
        a, b = main_at(s - 5), main_at(s + 5)
        f = (b - a) / np.linalg.norm(b - a)
        return main_at(s) + np.array([-f[1], f[0]]) * off

    def on_ellipse(cx, cy, rx, ry, rot, deg):
        a = math.radians(deg)
        c, s_ = math.cos(rot), math.sin(rot)
        x, y = rx * math.cos(a), ry * math.sin(a)
        return np.array([cx + x * c - y * s_, cy + x * s_ + y * c])

    out = []

    def add(name, line, along, side, kind, length):
        out.append({"name": name, "line": line, "along": round(along, 1), "side": side, "kind": kind, "length": length})

    # towns on the main (the plan's TOWNS) and Redrock Union Station
    towns = [("Hollis", 3300, -1), ("Timber Ridge", 5000, 1), ("Pinecrest", 11300, 1), ("Saddleback", 19500, -1),
             ("Granite Gap", 26400, 1), ("Fourmile", 31700, -1), ("Juniper Flats", 41000, -1), ("Three Canyons", 46000, -1)]
    for name, s, side in towns:
        add(name, -1, s, side, DEPOT, 60)
    add("Redrock Union Station", -1, 37350, -1, UNION, 120)   # on the valley side (the cut is on the other)

    # the Circle Line's stations (the plan's angles on its loop)
    loop = (-8700, 7200, 1550, 880, 0.1)
    loop_stations = [("Union Station", 245), ("Riverside", 285), ("Lakefront", 330), ("Harbor", 10), ("Civic Center", 50),
                     ("North Hill", 95), ("Park Avenue", 135), ("Westgate", 175), ("Mill Street", 210),
                     ("Market Street", 265)]
    li, lp, ls = transit["Lakeport Circle Line"]
    for name, deg in loop_stations:
        a, _ = project(lp, ls, on_ellipse(*loop, deg))
        add(f"{name} (Circle Line)", li, a, 1, HIGH, 100)

    # the commuter lines: their stops, and a terminal platform at the end that meets the loop
    stops = [("Northgate", (-8500, 9200)), ("Westbrook", (-11900, 7600)), ("Elm Park", (-11200, 7350)),
             ("Riverbend", (-10200, 5650)), ("Paper Mill Road", (-11200, 5200)), ("Shoreview", (-6000, 7850)),
             ("East Shore", (-4500, 7450))]
    commuter = ["North Line", "Westbrook Line", "Copper River Line", "North Shore Line"]
    for name, q in stops:
        best = min(((project(transit[c][1], transit[c][2], q), c) for c in commuter), key=lambda x: x[0][1])
        (a, off), c = best
        if off < 250:
            add(name, transit[c][0], a, 1, HIGH, 130)
    centre = np.array(loop[:2])
    for c in commuter:
        i, p, s = transit[c]
        near_start = np.hypot(*(p[0] - centre)) < np.hypot(*(p[-1] - centre))
        a = 80.0 if near_start else float(s[-1]) - 80.0
        add(f"{c} terminal", i, a, 1, HIGH, 130)

    # Redrock's metro lines (the plan's stops, projected on the lines as built)
    m1 = [("Redrock West", (-6150, -4250)), ("West New Town", (-5450, -4500)), ("Fairgrounds", main_off(38900, 1700)),
          ("Downtown", main_off(37200, 1500)), ("Courthouse", main_off(36100, 1600)), ("Eastside", main_off(34900, 1500)),
          ("Airport", main_off(33300, 1800))]
    m2 = [("Union Station", main_off(37350, 40)), ("Yard District", main_off(37250, 700)), ("Downtown", main_off(37200, 1500)),
          ("College", main_off(37000, 2300)), ("South Gate", main_off(36800, 3100))]
    for line, stops_ in (("Redrock Metro Line 1", m1), ("Redrock Metro Line 2", m2)):
        i, p, s = transit[line]
        for name, q in stops_:
            a, off = project(p, s, q)
            a = float(np.clip(a, 60.0, s[-1] - 60.0))
            if off < 400 and all(abs(a - o["along"]) > 250 for o in out if o["line"] == i):
                add(f"{name} ({line.replace('Redrock ', '')})", i, a, 1, HIGH, 100)

    # streetcar and interurban stops: about every quarter mile, the first and last near the ends
    for line in ("Lakefront streetcar", "Crosstown streetcar", "Juniper Flats interurban"):
        i, p, s = transit[line]
        n = max(2, int(round(s[-1] / 420.0)) + 1)
        for k in range(n):
            a = 30.0 + (s[-1] - 60.0) * k / (n - 1)
            add(f"{line.replace(' streetcar', '').replace(' interurban', '')} stop {k + 1}", i, a, 1, STREET, 20)
    return out


def write_header(st):
    rows = ",\n".join('        {"%s", %d, %.1f, %d, %d, %.0f}' % (s["name"], s["line"], s["along"], s["side"], s["kind"], s["length"])
                      for s in st)
    (ROOT / "Gem" / "Source" / "Sim" / "StationData.h").write_text(
        "#pragma once\n// Made by Tools/make_stations.py from the map plan: every station. Don't edit by hand.\n\n"
        "namespace IronHorizon::Sim::StationData\n{\n"
        "    // line: -1 the main, else a city transit line (TestLineData::Transits); along: m along it, the platform's\n"
        "    // middle; side: 1 on the left going along, -1 the right; kind: 0 town depot, 1 high platform, 2 streetcar stop,\n"
        "    // 3 union station; length: the platform's (m)\n"
        "    struct Station { const char* name; int line; double along; int side; int kind; double length; };\n"
        "    inline constexpr Station Stations[] = {\n" + rows + "\n    };\n"
        f"    inline constexpr int Count = {len(st)};\n}}\n")


# ---------------------------------------------------------------- models

EDGE = 1.75        # the platform's edge, out from the track's centre (a car is ~10.5 ft wide)
HIGH_Z = 1.22      # 48 in over the rail: level boarding for the bilevels and EMUs
LOW_Z = 0.20


def platforms():
    m = mw.Mesh(0.5)
    m.box(0.0, 10.0, EDGE + 0.6, EDGE + 4.0, -3.0, HIGH_Z)            # the slab, down into the ground
    m.box(0.0, 10.0, EDGE + 0.02, EDGE + 0.6, -3.0, HIGH_Z - 0.02)    # under the edge strip
    m.save("Stations", "PlatformSlab")
    e = mw.Mesh(0.5)
    e.box(0.0, 10.0, EDGE, EDGE + 0.6, HIGH_Z - 0.02, HIGH_Z)          # the yellow tactile strip
    e.box(0.0, 10.0, EDGE, EDGE + 0.04, -0.6, HIGH_Z - 0.02)          # its nosing down the face
    e.save("Stations", "PlatformEdge")
    lo = mw.Mesh(0.5)
    lo.box(0.0, 10.0, EDGE - 0.1, EDGE + 3.0, -2.0, LOW_Z)
    lo.save("Stations", "LowSlab")


def shelter():
    f = mw.Mesh(1.0)
    yc = EDGE + 2.6
    for x in (1.0, 6.0, 11.0):
        f.box(x - 0.08, x + 0.08, yc - 0.08, yc + 0.08, HIGH_Z, HIGH_Z + 3.4)               # posts
        f.box(x - 0.06, x + 0.06, EDGE + 0.9, yc + 1.4, HIGH_Z + 3.25, HIGH_Z + 3.45)      # cantilever arms
    f.box(0.0, 12.0, yc - 0.1, yc + 0.1, HIGH_Z + 3.3, HIGH_Z + 3.5)                       # spine
    f.box(1.5, 10.5, yc + 0.2, yc + 0.35, HIGH_Z + 0.45, HIGH_Z + 0.55)                    # bench seat
    f.save("Stations", "ShelterFrame")
    r = mw.Mesh(0.5)
    r.box(-0.2, 12.2, EDGE + 0.7, yc + 1.6, HIGH_Z + 3.45, HIGH_Z + 3.6)                   # roof deck
    r.save("Stations", "ShelterRoof")
    # the streetcar stop: a small three-sided glass shelter on the low platform
    s = mw.Mesh(1.0)
    y0, y1, x0, x1, z0, z1 = EDGE + 1.6, EDGE + 2.8, 2.0, 6.0, LOW_Z, LOW_Z + 2.4
    for x in (x0, x1):
        for y in (y0, y1):
            s.box(x - 0.04, x + 0.04, y - 0.04, y + 0.04, z0, z1)
    s.box(x0 - 0.15, x1 + 0.15, y0 - 0.3, y1 + 0.15, z1, z1 + 0.08)                         # roof
    s.box(x0 + 0.3, x1 - 0.3, y1 - 0.35, y1 - 0.2, z0 + 0.45, z0 + 0.5)                     # bench
    s.save("Stations", "StopShelter")
    g = mw.Mesh(1.0)
    g.box(x0, x1, y1 - 0.01, y1 + 0.01, z0 + 0.15, z1 - 0.05)                              # back pane
    for x in (x0, x1):
        g.box(x - 0.01, x + 0.01, y0 + 0.4, y1, z0 + 0.15, z1 - 0.05)                       # end panes
    g.save("Stations", "StopShelterGlass")


def depot():
    """A combination depot (waiting room, agent's office with its bay, freight room), 66 x 24 ft, set back from the
    track behind the low platform."""
    x0, x1 = -10.0, 10.0                  # 66 ft along the track, centred on the station
    y0, y1 = EDGE + 3.0, EDGE + 3.0 + 7.3   # 24 ft deep
    zf, ze, zr = LOW_Z, LOW_Z + 3.7, LOW_Z + 6.4   # floor, eaves, ridge
    base = mw.Mesh(0.5)
    base.box(x0 - 0.2, x1 + 0.2, y0 - 0.2, y1 + 0.2, -2.5, zf)
    base.save("Stations", "DepotBase")
    w = mw.Mesh(0.5)
    t = 0.15
    w.box(x0, x1, y0, y0 + t, zf, ze)          # track side
    w.box(x0, x1, y1 - t, y1, zf, ze)          # back
    w.box(x0, x0 + t, y0, y1, zf, ze)          # ends
    w.box(x1 - t, x1, y0, y1, zf, ze)
    # the operator's bay: three sides out toward the track, at the middle
    w.box(-1.6, 1.6, y0 - 1.0, y0 - 0.85, zf, ze)
    w.box(-1.6, -1.45, y0 - 1.0, y0, zf, ze)
    w.box(1.45, 1.6, y0 - 1.0, y0, zf, ze)
    w.save("Stations", "DepotWalls")
    tr = mw.Mesh(0.5)
    # battens every 2 ft on the long walls, corner boards, a belt course, the freight door's frame
    for x in np.arange(x0 + 0.3, x1, 0.6):
        if -1.7 < x < 1.7:
            continue
        tr.box(x - 0.03, x + 0.03, y0 - 0.03, y0, zf, ze)
        tr.box(x - 0.03, x + 0.03, y1, y1 + 0.03, zf, ze)
    for y in np.arange(y0 + 0.3, y1, 0.6):
        tr.box(x0 - 0.03, x0, y - 0.03, y + 0.03, zf, ze)
        tr.box(x1, x1 + 0.03, y - 0.03, y + 0.03, zf, ze)
    tr.box(x0 - 0.05, x1 + 0.05, y0 - 0.06, y0, zf + 1.0, zf + 1.1)
    tr.box(x0 - 0.05, x1 + 0.05, y1, y1 + 0.06, zf + 1.0, zf + 1.1)
    # brackets under the eaves
    for x in np.arange(x0 + 1.0, x1, 2.0):
        for y, d in ((y0, -1), (y1, 1)):
            tr.box(x - 0.06, x + 0.06, min(y, y + d * 1.1), max(y, y + d * 1.1), ze - 0.7, ze - 0.55)
            tr.box(x - 0.05, x + 0.05, min(y, y + d * 0.5), max(y, y + d * 0.5), ze - 1.4, ze - 0.7)
    # the freight room's sliding door (track side, the east end), and the passenger doors
    tr.box(5.0, 8.0, y0 - 0.08, y0, zf, zf + 2.9)
    for x in (-6.0, 3.0):
        tr.box(x, x + 1.0, y0 - 0.06, y0, zf, zf + 2.3)
    tr.save("Stations", "DepotTrim")
    g = mw.Mesh(1.0)
    for x in (-8.0, -4.2, 3.9):
        if x == 3.9:
            continue
        g.box(x, x + 1.0, y0 - 0.02, y0 + 0.02, zf + 1.0, zf + 2.6)
        g.box(x, x + 1.0, y1 - 0.02, y1 + 0.02, zf + 1.0, zf + 2.6)
    g.box(-1.3, 1.3, y0 - 1.02, y0 - 0.98, zf + 1.0, zf + 2.6)       # the bay's windows
    for x in (-1.6, 1.6):
        g.box(x - 0.02, x + 0.02, y0 - 0.85, y0 - 0.15, zf + 1.0, zf + 2.6)
    g.save("Stations", "DepotWindows")
    r = mw.Mesh(0.25)
    ov = 1.2                                # deep eaves over the platform
    a0, a1, b0, b1 = x0 - ov, x1 + ov, y0 - ov, y1 + ov
    ym = (y0 + y1) / 2
    hx = (b1 - b0) / 2
    # hipped: two long slopes and two hip ends, to a ridge
    ra, rb = a0 + hx, a1 - hx
    r.quad((a0, b0, ze), (a1, b0, ze), (rb, ym, zr), (ra, ym, zr))
    r.quad((a1, b1, ze), (a0, b1, ze), (ra, ym, zr), (rb, ym, zr))
    r.quad((a0, b1, ze), (a0, b0, ze), (ra, ym, zr), (ra, ym, zr))
    r.quad((a1, b0, ze), (a1, b1, ze), (rb, ym, zr), (rb, ym, zr))
    r.quad((a0, b0, ze - 0.12), (a0, b1, ze - 0.12), (a1, b1, ze - 0.12), (a1, b0, ze - 0.12))   # soffit
    r.box(-0.4, 0.4, ym - 0.4, ym + 0.4, zr - 0.5, zr + 1.0)          # chimney
    r.save("Stations", "DepotRoof")


def materials():
    mw.material("PlatformConcrete", "concrete_basecolor.png", (0.70, 0.68, 0.64), rough=0.9, normal="concrete_normal.png", tile=0.5)
    mw.material("PlatformYellow", None, (0.85, 0.66, 0.08), rough=0.7)
    mw.material("ShelterSteel", "metal_basecolor.png", (0.12, 0.20, 0.17), rough=0.55, metal=0.5)
    mw.material("ShelterRoof", None, (0.30, 0.31, 0.32), rough=0.6, metal=0.3, extra={"general.doubleSided": True})
    mw.material("StationGlass", None, (0.10, 0.13, 0.14), rough=0.05, metal=0.1, extra={"general.doubleSided": True})
    mw.material("DepotSiding", "wood_basecolor.png", (0.78, 0.66, 0.44), rough=0.8)
    mw.material("DepotTrim", "wood_basecolor.png", (0.30, 0.17, 0.10), rough=0.75)
    mw.material("DepotRoof", "gravel_basecolor.png", (0.22, 0.14, 0.11), rough=0.9, tile=0.25, extra={"general.doubleSided": True})


if __name__ == "__main__":
    st = stations()
    write_header(st)
    print(f"{len(st)} stations:", ", ".join(s["name"] for s in st))
    if "--data" not in sys.argv:
        materials()
        platforms()
        shelter()
        depot()
