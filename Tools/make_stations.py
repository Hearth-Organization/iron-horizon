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
sys.path.insert(0, str(Path(__file__).resolve().parent / "roster"))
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
    # Redrock Union Station: on the Metro Line 2 where it passes the plan's place beside the main (the yards and the
    # valley's second main leave no room along the main itself)
    i2, p2, s2 = transit["Redrock Metro Line 2"]
    a2, _ = project(p2, s2, main_off(37350, 40))
    add("Redrock Union Station", i2, float(np.clip(a2, 80, s2[-1] - 80)), 1, UNION, 120)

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


def place_buildings(st):
    """Which side each station's building goes on: the side asked for, or the other if a track runs through its
    footprint (sidings, spurs, other lines); none if both sides are taken. Fills "building" (0/1) and may flip "side"."""
    from scipy.spatial import cKDTree
    data = json.load(open(ROOT / "Assets" / "Lines" / "mountain.json"))
    main, ms = polyline(data["points"])
    lines = {-1: (main, ms)}
    for i, t in enumerate(data["transit"]):
        lines[i] = polyline(t["points"])
    pts = []
    for sd in data["sidings"]:
        for a in np.arange(sd["from"], sd["to"], 4.0):
            q = np.array([np.interp(a, ms, main[:, 0]), np.interp(a, ms, main[:, 1])])
            qa = np.array([np.interp(a + 2, ms, main[:, 0]), np.interp(a + 2, ms, main[:, 1])])
            f = (qa - q) / max(np.linalg.norm(qa - q), 1e-6)
            pts.append(q + np.array([-f[1], f[0]]) * sd["offset"])
    others = {}
    for sp in data["spurs"]:
        q = np.array(sp["points"])[:, :2]
        if sp.get("rails_to"):
            # a connection: only its own rails (beyond, it runs on a city line's track)
            al = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(q, axis=0).T))])
            q = q[al <= sp["rails_to"] - 5.0]
        pts.extend(q[::2])
    tracks_all = np.array(pts)
    for st_ in st:
        p, s = lines[st_["line"]]
        own = []
        for k, (q, q2) in lines.items():
            if k != st_["line"]:
                own.append(q[::2])
        tree = cKDTree(np.vstack([tracks_all] + own))
        st_["building"] = 0
        if st_["kind"] == STREET:
            continue
        a0 = st_["along"]
        # the place asked for first, then up to 250 m either way along the line (the platform moves with it)
        tries = [(d, sd, b) for b in (True, False) for d in ((0, 40, -40, 80, -80, 120, -120, 170, -170, 250, -250, 350, -350, 450, -450)
                                               + ((600, -600, 750, -750, 900, -900, 1100, -1100, 1300, -1300)
                                                  if st_["kind"] == UNION else ()))
                 for sd in (st_["side"], -st_["side"])]
        for shift, side, bigok in tries:
          big = (st_["kind"] == UNION or "Union Station" in st_["name"]) and bigok
          a = a0 + shift
          if a < 60 or a > s[-1] - 60:
              continue
          i = int(np.clip(np.searchsorted(s, a), 1, len(p) - 1))
          f = (p[i] - p[i - 1]) / np.linalg.norm(p[i] - p[i - 1])
          n = np.array([-f[1], f[0]])
          c = p[i - 1] + f * (a - s[i - 1])
          if True:
            # the footprint (26 m x 11 m, 6 m out; 48 x 18 for a union station) sampled every 2 m
            L_, D_ = (48.0, 18.0) if big else (26.0, 11.0)
            ok = True
            # (the platform's own line is fine; anything else within 4 m of the footprint isn't)
            for u in np.arange(-L_ / 2 - 2, L_ / 2 + 2.1, 2.0):
                for v in np.arange(2.5, 6.0 + D_ + 2.1, 2.0):
                    q = c + f * u + n * v * side
                    if tree.query(q)[0] < 4.0:
                        ok = False
                        break
                if not ok:
                    break
            if ok:
                st_["side"] = side
                st_["building"] = 1 if big or not (st_["kind"] == UNION or "Union Station" in st_["name"]) else 2
                st_["along"] = round(a, 1)
                break
        if st_["building"]:
            continue


def write_header(st):
    rows = ",\n".join('        {"%s", %d, %.1f, %d, %d, %.0f, %d, "%s"}' % (s["name"], s["line"], s["along"], s["side"], s["kind"],
                                                                     s["length"], s.get("building", 0), slug(s["name"]))
                      for s in st)
    (ROOT / "Gem" / "Source" / "Sim" / "StationData.h").write_text(
        "#pragma once\n// Made by Tools/make_stations.py from the map plan: every station. Don't edit by hand.\n\n"
        "namespace IronHorizon::Sim::StationData\n{\n"
        "    // line: -1 the main, else a city transit line (TestLineData::Transits); along: m along it, the platform's\n"
        "    // middle; side: 1 on the left going along, -1 the right; kind: 0 town depot, 1 high platform, 2 streetcar stop,\n"
        "    // 3 union station; length: the platform's (m); building: 1 with its station building (room for it on that\n"
        "    // side), 2 a union station with only room for the smaller house; board: its name board's material (StationName_<board>)\n"
        "    struct Station { const char* name; int line; double along; int side; int kind; double length; int building; const char* board; };\n"
        "    inline constexpr Station Stations[] = {\n" + rows + "\n    };\n"
        f"    inline constexpr int Count = {len(st)};\n}}\n")


def slug(name):
    return "".join(ch for ch in name.title() if ch.isalnum())


def name_boards(st):
    """Each station's name board: cream serif capitals on deep green inside a cream border (our own plain style)."""
    from PIL import Image, ImageDraw, ImageFont
    out = ROOT / "Assets" / "Textures" / "Signs"
    out.mkdir(parents=True, exist_ok=True)
    font_path = "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"
    done = set()
    for s_ in st:
        key = slug(s_["name"])
        if key in done:
            continue
        done.add(key)
        text = s_["name"].upper()
        for cut in (" (CIRCLE LINE)", " (METRO LINE 1)", " (METRO LINE 2)"):
            text = text.replace(cut, "")
        W, H = 1024, 154
        img = Image.new("RGB", (W, H), (26, 58, 40))
        d = ImageDraw.Draw(img)
        d.rectangle([6, 6, W - 7, H - 7], outline=(222, 210, 176), width=6)
        size = 96
        while size > 30:
            f = ImageFont.truetype(font_path, size)
            bb = d.textbbox((0, 0), text, font=f)
            if bb[2] - bb[0] < W - 70:
                break
            size -= 4
        bb = d.textbbox((0, 0), text, font=f)
        d.text(((W - (bb[2] - bb[0])) / 2 - bb[0], (H - (bb[3] - bb[1])) / 2 - bb[1]), text, font=f, fill=(232, 222, 190))
        a = np.asarray(img).astype(np.float32)
        a = np.clip(a * (0.94 + 0.06 * np.random.default_rng(len(key)).random(a.shape[:2]))[..., None].repeat(1, 2)
                    if False else a, 0, 255)
        img.save(out / f"station_{key}.png")
        mw.material(f"StationName_{key}", f"Signs/station_{key}.png", (1, 1, 1), rough=0.55)


def uvquad(m, pts, uvs):
    n = len(m.v)
    for p_, t in zip(pts, uvs):
        m.v.append(tuple(p_))
        m.u.append(tuple(t))
    m.f.append((n, n + 1, n + 2, n + 3))


# ---------------------------------------------------------------- models

EDGE = 1.75        # the platform's edge, out from the track's centre (a car is ~10.5 ft wide)
HIGH_Z = 1.22      # 48 in over the rail: level boarding for the bilevels and EMUs
LOW_Z = 0.20


def platforms():
    import kit
    # the high platform: concrete slab deck, a concrete face down to the ballast, the yellow warning strip and coping
    m = mw.Mesh(1.85)
    m.box(0.0, 10.0, EDGE + 0.6, EDGE + 4.2, -3.0, HIGH_Z)
    m.save("Stations", "PlatformSlab")
    face = mw.Mesh(1.0)
    face.box(0.0, 10.0, EDGE + 0.02, EDGE + 0.6, -0.9, HIGH_Z - 0.03)
    face.save("Stations", "PlatformFace")
    e = mw.Mesh(1.8)
    e.box(0.0, 10.0, EDGE + 0.08, EDGE + 0.6, HIGH_Z - 0.03, HIGH_Z)
    e.save("Stations", "PlatformEdge")
    c = mw.Mesh(1.0)
    c.box(0.0, 10.0, EDGE, EDGE + 0.08, -0.9, HIGH_Z + 0.005)                    # the white coping lip
    c.save("Stations", "PlatformCoping")
    # the low (town) platform: brick pavers, a concrete curb, the warning strip
    lo = mw.Mesh(2.0)
    lo.box(0.0, 10.0, EDGE + 0.75, EDGE + 4.4, -2.0, LOW_Z)
    lo.save("Stations", "LowSlab")
    lc = mw.Mesh(1.0)
    lc.box(0.0, 10.0, EDGE - 0.1, EDGE + 0.15, -0.8, LOW_Z + 0.01)
    lc.save("Stations", "LowCurb")
    le = mw.Mesh(1.8)
    le.box(0.0, 10.0, EDGE + 0.15, EDGE + 0.75, -0.3, LOW_Z)
    le.save("Stations", "LowEdge")


def shelter():
    import kit
    # the platform canopy: round steel columns on the platform's middle line every 10 m, cantilevered ribs, a
    # standing-seam roof pitched back to a gutter, a fascia, light fittings under it, a bench and a bin at each column
    yc = EDGE + 2.6
    zt = HIGH_Z + 3.6
    f = kit.Mesh(1.0)
    f.cylinder_z(5.0, yc, HIGH_Z, zt, 0.11, 16)
    f.cylinder_z(5.0, yc, HIGH_Z, HIGH_Z + 0.08, 0.2, 16)                         # base plate
    f.box(4.9, 5.1, EDGE + 0.55, EDGE + 4.3, zt - 0.05, zt + 0.25)                 # rib
    f.box(4.92, 5.08, yc - 1.4, yc, zt - 0.6, zt - 0.05)                          # knee brace
    f.box(0.0, 10.0, yc - 0.08, yc + 0.08, zt + 0.05, zt + 0.3)                   # purlin over the columns
    f.box(0.0, 10.0, EDGE + 0.45, EDGE + 0.6, zt + 0.15, zt + 0.55)               # fascia toward the track
    f.box(0.0, 10.0, EDGE + 4.25, EDGE + 4.45, zt - 0.05, zt + 0.15)              # gutter at the back
    f.cylinder_z(9.9, EDGE + 4.35, HIGH_Z, zt, 0.05, 8)                            # downpipe
    # bench (iron frame) and bin by the column
    for x in (2.0, 7.0):
        f.box(x - 0.9, x + 0.9, yc + 0.7, yc + 0.75, HIGH_Z + 0.44, HIGH_Z + 0.47)
        for xx in (x - 0.8, x + 0.8):
            f.box(xx - 0.03, xx + 0.03, yc + 0.45, yc + 0.95, HIGH_Z, HIGH_Z + 0.44)
            f.box(xx - 0.03, xx + 0.03, yc + 0.93, yc + 0.97, HIGH_Z + 0.44, HIGH_Z + 0.95)
    f.cylinder_z(5.6, yc + 0.6, HIGH_Z, HIGH_Z + 0.9, 0.22, 12)
    f.save("Stations", "ShelterFrame")
    w = kit.Mesh(1.0)
    for x in (2.0, 7.0):
        for k in range(3):
            w.box(x - 0.9, x + 0.9, yc + 0.48 + k * 0.1, yc + 0.56 + k * 0.1, HIGH_Z + 0.47, HIGH_Z + 0.5)
        for k in range(3):
            w.box(x - 0.9, x + 0.9, yc + 0.92, yc + 0.95, HIGH_Z + 0.58 + k * 0.12, HIGH_Z + 0.66 + k * 0.12)
    w.save("Stations", "ShelterWood")
    r = mw.Mesh(2.0)
    a0, a1 = (EDGE + 0.5, zt + 0.5), (EDGE + 4.35, zt + 0.15)
    r.quad((0.0, a0[0], a0[1]), (0.0, a1[0], a1[1]), (10.0, a1[0], a1[1]), (10.0, a0[0], a0[1]))
    r.save("Stations", "ShelterRoof")
    lt = kit.Mesh(1.0)
    for x in (2.5, 7.5):
        lt.box(x - 0.6, x + 0.6, EDGE + 1.3, EDGE + 1.45, zt - 0.12, zt - 0.05)    # strip lights under the canopy
    lt.save("Stations", "ShelterLight")
    # the streetcar stop: a small three-sided glass shelter on the low platform
    s_ = kit.Mesh(1.0)
    y0, y1, x0, x1, z0, z1 = EDGE + 1.6, EDGE + 3.6, 1.5, 6.5, LOW_Z, LOW_Z + 2.5
    for x in (x0, x1, (x0 + x1) / 2):
        for y in (y0, y1):
            s_.box(x - 0.04, x + 0.04, y - 0.04, y + 0.04, z0, z1)
    s_.box(x0 - 0.2, x1 + 0.2, y0 - 0.5, y1 + 0.15, z1, z1 + 0.1)
    for k in range(3):
        s_.box(x0 + 0.4, x1 - 0.4, y1 - 0.45 + k * 0.1, y1 - 0.37 + k * 0.1, z0 + 0.45, z0 + 0.48)
    s_.cylinder_z(x1 + 0.6, y0, z0, z0 + 3.0, 0.05, 8)                             # the stop's sign post
    s_.save("Stations", "StopShelter")
    g = mw.Mesh(1.0)
    g.box(x0, x1, y1 - 0.01, y1 + 0.01, z0 + 0.1, z1 - 0.05)
    for x in (x0, x1):
        g.box(x - 0.01, x + 0.01, y0 + 0.4, y1, z0 + 0.1, z1 - 0.05)
    g.save("Stations", "StopShelterGlass")
    # name boards (one texture across each): on a building's awning fascia, on a canopy, on a stop's post
    for name, w_, h_, y, z in (("NameBoardHouse", 4.0, 0.6, EDGE + 1.0 - 0.07, 0.0), ("NameBoardStop", 1.4, 0.21, EDGE + 1.55, LOW_Z + 2.55)):
        b_ = mw.Mesh(1.0)
        uvquad(b_, [(-w_ / 2, y, z), (w_ / 2, y, z), (w_ / 2, y, z + h_), (-w_ / 2, y, z + h_)], [(0, 0), (1, 0), (1, 1), (0, 1)])
        b_.save("Stations", name)
        back = mw.Mesh(1.0)
        back.box(-w_ / 2 - 0.03, w_ / 2 + 0.03, y + 0.002, y + 0.05, z - 0.03, z + h_ + 0.03)
        back.save("Stations", name + "Back")


def materials():
    S = "Scanned"

    def scanned(name, set_, color=(1, 1, 1), rough=0.85, extra=None, diff=None):
        g = f"{S}/{set_}/{set_}"
        e = {"roughness.textureMap": f"../Textures/{g}_rough.png", "occlusion.diffuseTextureMap": f"../Textures/{g}_ao.png"}
        e.update(extra or {})
        mw.material(name, diff or f"{g}_diff.png", color, rough=rough, normal=f"{g}_nor.png", extra=e)

    from PIL import Image
    # grey copies to tint: the warning strip yellow, the canopy roof a dark grey-green
    for set_, out in (("dashed_anti_skid_tiles", "grey"), ("box_profile_metal_sheet", "grey")):
        src = ROOT / "Assets" / "Textures" / S / set_ / f"{set_}_diff.png"
        # (named ..._diff so the engine reads it as a colour texture: a plain _grey name made it a one-channel red one)
        Image.open(src).convert("L").convert("RGB").save(src.with_name(f"{set_}_{out}_diff.png"))
    scanned("PlatformConcrete", "concrete_tiles", (1.05, 1.03, 1.0))
    mw.material("PlatformFace", "concrete_basecolor.png", (0.55, 0.53, 0.5), rough=0.9, normal="concrete_normal.png")
    mw.material("PlatformCoping", "concrete_basecolor.png", (0.92, 0.9, 0.86), rough=0.8, normal="concrete_normal.png")
    scanned("PlatformYellow", "dashed_anti_skid_tiles", (1.0, 0.78, 0.18), rough=0.8,
            diff=f"{S}/dashed_anti_skid_tiles/dashed_anti_skid_tiles_grey_diff.png")
    scanned("PlatformPavers", "brick_pavement_02", (1.15, 0.85, 0.75))
    scanned("ShelterRoof", "box_profile_metal_sheet", (0.42, 0.48, 0.45), rough=0.5,
            extra={"general.doubleSided": True, "metallic.factor": 0.6},
            diff=f"{S}/box_profile_metal_sheet/box_profile_metal_sheet_grey_diff.png")
    mw.material("ShelterSteel", "metal_basecolor.png", (0.10, 0.22, 0.17), rough=0.45, metal=0.6, normal="metal_normal.png")
    mw.material("StationGlass", None, (0.05, 0.06, 0.065), rough=0.03, metal=0.0,
                extra={"opacity.mode": "Blended", "opacity.factor": 0.2, "opacity.alphaSource": "None",
                       "opacity.alphaAffectsSpecular": 1.0, "general.doubleSided": True})


if __name__ == "__main__":
    st = stations()
    place_buildings(st)
    write_header(st)
    print(f"{len(st)} stations, {sum(s['building'] for s in st)} with buildings:",
          ", ".join(f"{s['name']}{'' if s['building'] or s['kind'] == STREET else ' (no room)'}" for s in st))
    if "--data" not in sys.argv:
        materials()
        name_boards(st)
        platforms()
        shelter()
        import make_station_buildings as sb
        sb.materials()
        sb.building("StationHouse", 26.0, 11.0, 6.0, 0.25, 2)
        sb.building("StationHouseHigh", 26.0, 11.0, EDGE + 4.2, HIGH_Z, 2)
        sb.building("UnionStation", 48.0, 18.0, 6.0, 0.25, 3, hall=22.0)
        sb.building("UnionStationHigh", 48.0, 18.0, EDGE + 4.2, HIGH_Z, 3, hall=22.0)
