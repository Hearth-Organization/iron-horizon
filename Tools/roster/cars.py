"""Freight cars and cabooses for the roster (Dec 4, the owner: "make hi-details trains, train cars"): our own designs in
the classes US railroads run, built to real sizes, with what a real one has: three-piece trucks (cast side frames, a
spring group, the bolster, roller-bearing adapters, 36 in or 33 in wheels), a centre sill and bolsters, draft gear and
couplers with their cut levers, an air brake (reservoir, valve, cylinder, the hand brake wheel on the B end), ladders,
grab irons, sill steps, and each type's own body: a 60 ft high-cube boxcar with its plug door and posts; a three-bay
covered hopper with its trough hatches and outlet gates; a 30,000 gal tank car with its jacket, heads, valve housing
and walkway; a 52 ft mill gondola; a bay-window caboose.

Every car is one function per type, each taking a spec (id, name, paint, numbers).
"""
import math

from kit import FT, IN, Mesh, Vehicle
from diesel import wheelset

DECK = 1.10          # the top of the centre sill / floor over the rail on a modern car (about 3 ft 7 in)


def freight_truck(r):
    """A three-piece freight truck round its pivot: two cast side frames (with the bolster window and the spring group
    in it), the bolster across, roller-bearing adapters and their end caps, the brake beams."""
    wb = 5 * FT + 10 * IN                        # 70 in wheelbase
    pz = r + 0.20
    m = Mesh(0.5)
    xs = [-wb / 2, wb / 2]
    for side in (-1, 1):
        y = side * 1.0
        lo, hi = sorted((y - 0.07, y + 0.07))
        # the side frame: top member, sloping compression members down to the journals, the bottom tension member
        m.box(-0.55, 0.55, lo, hi, r + 0.13 - pz, r + 0.24 - pz)                 # top over the bolster window
        for s in (-1, 1):
            x0 = s * 0.55
            x1 = s * (wb / 2 + 0.12)
            m.box(min(x0, x1), max(x0, x1), lo, hi, r + 0.02 - pz, r + 0.16 - pz)
            m.box(s * 0.30 - 0.05, s * 0.30 + 0.05, lo, hi, r - 0.28 - pz, r + 0.15 - pz)   # window columns
        m.box(-0.55, 0.55, lo, hi, r - 0.36 - pz, r - 0.25 - pz)                 # bottom of the window
        for k in range(3):                                                       # the spring group in the window
            m.revolve_z([(0.06, r - 0.25 - pz), (0.065, r - 0.06 - pz), (0.06, r + 0.12 - pz)],
                        -0.16 + 0.16 * k, y, 12)
        for x in xs:                                                             # pedestal jaws and the bearing caps
            m.box(x - 0.16, x + 0.16, lo, hi, r - 0.06 - pz, r + 0.12 - pz)
            yy = side * 1.08
            m.cylinder_y(x, r - pz, min(yy, yy + side * 0.08), max(yy, yy + side * 0.08), 0.10, 18)
            m.cylinder_y(x, r - pz, min(yy, yy + side * 0.11), max(yy, yy + side * 0.11), 0.045, 10)
    m.box(-0.20, 0.20, -1.0, 1.0, r - 0.05 - pz, r + 0.17 - pz)                   # bolster
    m.box(-0.30, 0.30, -0.30, 0.30, r + 0.17 - pz, r + 0.20 - pz)                 # centre plate
    for x in xs:                                                                  # brake beams inside the wheels
        m.box(x - math.copysign(0.42, x) - 0.04, x - math.copysign(0.42, x) + 0.04, -0.85, 0.85, r - 0.15 - pz, r - 0.05 - pz)
    return m, pz, xs


def underframe(v, B, L, W, tc, r, axles=4, deck=DECK, brake_end=-1):
    """Couplers and draft gear at each end, the centre sill, body bolsters, the brake gear under the floor, the hand
    brake on the B end, sill steps and grab irons at the corners; the trucks with their wheelsets."""
    end = L / 2 - 0.42
    B.box(-end, end, -0.22, 0.22, deck - 0.55, deck - 0.05)                      # centre sill
    for s in (-1, 1):
        x = s * tc / 2
        B.box(x - 0.35, x + 0.35, -W + 0.1, W - 0.1, deck - 0.40, deck - 0.05)    # body bolster
        # coupler: shank, head and knuckle, the uncoupling lever across the end
        ce = s * (L / 2)
        B.box(min(s * end, ce - s * 0.25), max(s * end, ce - s * 0.25), -0.10, 0.10, 0.78, 0.94)
        B.box(min(ce - s * 0.30, ce), max(ce - s * 0.30, ce), -0.17, 0.15, 0.72, 1.00)
        B.tube([(s * (end + 0.05), -W + 0.15, 1.05), (s * (end + 0.10), 0.0, 1.05)], 0.015, 6)
        # air hose and angle cock
        B.tube([(s * (end - 0.05), 0.30, 0.95), (s * (end + 0.12), 0.32, 0.80), (s * (end + 0.20), 0.26, 0.62)], 0.022, 8)
        for side in (-1, 1):                                                      # sill steps and grab irons
            y = side * (W - 0.02)
            B.box(s * (end - 0.45) - 0.03, s * (end - 0.45) + 0.03, min(y, y - side * 0.30), max(y, y - side * 0.30), 0.42, 0.46)
            B.tube([(s * (end - 0.25), y, 0.46), (s * (end - 0.25), y, deck - 0.05)], 0.012, 4)
    # brake: reservoir and control valve and the cylinder, under the floor
    B.cylinder_x(0.55, deck - 0.45, -1.4, 0.2, 0.26, 16)
    B.box(0.4, 0.8, -0.65, -0.35, deck - 0.70, deck - 0.30)
    B.cylinder_x(-0.4, deck - 0.40, 0.6, 1.3, 0.18, 14)
    tm, pz, xs = freight_truck(r)
    ws = wheelset(r)                       # one mesh for every wheelset, so they share one bake
    for name, x in (("truck_front", tc / 2), ("truck_rear", -tc / 2)):
        v.add(name, "truck", tm, v.frame_mat, (x, 0.0, pz))
        for i, ax in enumerate(xs):
            v.add(f"{name}_wheels{i}", "wheels", ws, v.wheel_mat, (x + ax, 0.0, r), name, wheel_radius=round(r, 4))


def new_car(spec, kind="car"):
    L = spec["length_ft"] * FT
    W = spec.get("width_ft", 10.5) * FT / 2
    r = spec.get("wheel_in", 36) * IN / 2
    tc = spec["truck_centres_ft"] * FT
    v = Vehicle(spec["id"], spec["name"], kind, length=round(L, 3), width=round(2 * W, 3),
                height=round(spec.get("height_ft", 15.5) * FT, 3), wheel_radius=round(r, 4), truck_centres=round(tc, 3),
                mass=spec["tare_t"] * 1000.0, load=spec.get("capacity_t", 100) * 1000.0, axles=4, era=spec.get("era", ""))
    v.frame_mat = v.material("frame", (0.035, 0.032, 0.030), rough=0.65, tex="grime")
    v.wheel_mat = v.material("wheels", (0.22, 0.20, 0.19), rough=0.5, metal=0.85, tex="grime", stock=False)
    return v, L, W, r, tc


def ladder(M, x, y, side, z0, z1, rungs=None, axis="y"):
    """Side ladder: two stiles and rungs every 16 in, standing off the body."""
    n = rungs or max(2, int((z1 - z0) / (16 * IN)))
    out = y + side * 0.10
    for dx in (-0.22, 0.22):
        M.tube([(x + dx, y, z0), (x + dx, out, z0 + 0.02), (x + dx, out, z1)], 0.012, 4)
    for k in range(n + 1):
        z = z0 + (z1 - z0) * k / n
        M.tube([(x - 0.22, out, z), (x + 0.22, out, z)], 0.011, 4)


def boxcar(spec):
    """A 60 ft high-cube boxcar: exterior posts down the sides, a 10 ft plug door with its tracks and locking bars,
    corrugated ends, a low roof with its seams, ladders on the corners, the hand brake on the B end."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.55)
    P, B = Mesh(1.0), Mesh(1.0)
    body0, body1 = -L / 2 + 0.50, L / 2 - 0.50
    top = spec.get("height_ft", 17.0) * FT - 0.25
    P.box(body0, body1, -W + 0.06, W - 0.06, DECK, top)                         # the body
    roof = [(-W + 0.03, top), (W - 0.03, top), (W - 0.10, top + 0.12), (-W + 0.10, top + 0.12)]
    P.section(body0 - 0.03, body1 + 0.03, roof)
    x = body0 + 0.45
    while x < body1 - 0.3:                                                       # side posts (hat sections)
        if abs(x) > 1.9:
            for side in (-1, 1):
                y = side * (W - 0.06)
                P.box(x - 0.06, x + 0.06, min(y, y + side * 0.05), max(y, y + side * 0.05), DECK + 0.05, top - 0.05)
        x += 0.95
    for xr in (body0 + 1.0, body1 - 1.0):                                        # roof seams
        pass
    k = body0 + 0.6
    while k < body1:
        P.box(k - 0.02, k + 0.02, -W + 0.10, W - 0.10, top + 0.12, top + 0.15)
        k += 1.3
    for side in (-1, 1):                                                         # the plug door, tracks, locking bars
        y = side * (W - 0.06)
        P.box(-1.55, 1.55, min(y, y + side * 0.08), max(y, y + side * 0.08), DECK + 0.08, top - 0.25)
        B.box(-1.75, 1.75, min(y, y + side * 0.12), max(y, y + side * 0.12), top - 0.25, top - 0.15)
        B.box(-1.75, 1.75, min(y, y + side * 0.12), max(y, y + side * 0.12), DECK + 0.02, DECK + 0.10)
        for xb in (-0.9, -0.3, 0.3, 0.9):
            B.tube([(xb, y + side * 0.12, DECK + 0.25), (xb, y + side * 0.12, top - 0.35)], 0.02, 6)
        for s in (-1, 1):
            ladder(B, s * (body1 - 0.35), y, side, 0.50, top - 0.3)
    for s in (-1, 1):                                                            # corrugated ends
        x0 = s * body1
        for kk in range(9):
            z = DECK + 0.3 + kk * (top - DECK - 0.5) / 8
            P.box(min(x0, x0 + s * 0.07), max(x0, x0 + s * 0.07), -W + 0.15, W - 0.15, z - 0.10, z + 0.10)
    B.cylinder_x(0.0, top - 0.9, -L / 2 + 0.38, -L / 2 + 0.42, 0.28, 20)          # hand brake wheel, B end
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    return v


def covered_hopper(spec):
    """A three-bay covered hopper: round-sided body over slope sheets down to three outlet gates, a long trough hatch
    down the roof with its running board, end platforms with ladders."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.5)
    P, B = Mesh(1.0), Mesh(1.0)
    body0, body1 = -L / 2 + 1.0, L / 2 - 1.0
    top = spec.get("height_ft", 15.4) * FT
    belly = DECK + 0.25
    prof = []
    for k in range(13):                                                          # round sides over a flat roof
        a = math.pi * k / 12
        prof.append((-math.cos(a) * (W - 0.05), belly + 1.0 + math.sin(a) * (top - belly - 1.0)))
    prof = [(W - 0.05, belly + 0.4)] + prof[::-1] + [(-W + 0.05, belly + 0.4)]
    P.section(body0, body1, [(y, z) for y, z in prof][::-1])
    for k in range(3):                                                           # bays: slope sheets to the gates
        xc = body0 + (body1 - body0) * (k + 0.5) / 3
        P.section(xc - 2.1, xc + 2.1, [(-W + 0.1, belly + 0.4), (-0.4, belly - 0.55), (0.4, belly - 0.55), (W - 0.1, belly + 0.4)][::-1])
        B.box(xc - 0.45, xc + 0.45, -0.55, 0.55, belly - 0.75, belly - 0.55)     # the outlet gate
        B.cylinder_y(xc, belly - 0.66, -0.75, 0.75, 0.05, 10)                    # its operating shaft
    B.box(body0 + 0.6, body1 - 0.6, -0.35, 0.35, top + 0.02, top + 0.12)         # trough hatch
    B.box(body0 + 0.6, body1 - 0.6, -0.30, 0.30, top + 0.12, top + 0.15)         # running board
    for s in (-1, 1):                                                            # end platforms and ladders
        x0 = s * body1
        B.box(min(x0, x0 + s * 0.55), max(x0, x0 + s * 0.55), -W + 0.1, W - 0.1, DECK, DECK + 0.05)
        ladder(B, x0 + s * 0.35, 0.0, s, DECK, top, axis="x")
        P.box(min(x0, x0 + s * 0.02), max(x0, x0 + s * 0.02), -W + 0.1, W - 0.1, belly + 0.4, top - 0.2)
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    return v


def tank_car(spec):
    """A 30,000 gal general-service tank car: a jacketed tank on stub sills, its heads, the valve housing and its
    platform on top, a ladder each side, head shields."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.45)
    P, B = Mesh(1.0), Mesh(1.0)
    R = spec.get("tank_dia_ft", 10.0) * FT / 2
    zc = DECK + R + 0.05
    t0, t1 = -L / 2 + 0.9, L / 2 - 0.9
    P.cylinder_x(0.0, zc, t0, t1, R, 36)
    for s in (-1, 1):                                                            # elliptical heads
        x0 = s * t1 if s > 0 else t0
        prof = [(R * math.cos(a), s * 0.45 * math.sin(a)) for a in [math.pi / 2 * k / 8 for k in range(9)]]
        P.revolve_x([(rr, x0 + dx) for rr, dx in prof] if s > 0 else [(rr, x0 + dx) for rr, dx in prof[::-1]], 0.0, zc, 36)
        B.box(min(s * (tc / 2 + 1.5), s * (L / 2 - 0.42)), max(s * (tc / 2 + 1.5), s * (L / 2 - 0.42)), -0.22, 0.22,
              DECK - 0.55, DECK - 0.05)                                          # stub sill
        B.box(min(s * (L / 2 - 0.6), s * (L / 2 - 0.42)), max(s * (L / 2 - 0.6), s * (L / 2 - 0.42)), -W + 0.1, W - 0.1,
              DECK - 0.05, DECK + 0.02)                                          # end platform
    for k in range(5):                                                           # jacket bands
        x = t0 + (t1 - t0) * (k + 0.5) / 5
        P.cylinder_x(0.0, zc, x - 0.04, x + 0.04, R + 0.012, 36)
    B.cylinder_z(0.0, 0.0, zc + R - 0.1, zc + R + 0.45, 0.45, 20)                # valve housing (protective)
    B.box(-1.1, 1.1, -0.9, 0.9, zc + R - 0.02, zc + R + 0.03)                    # its platform
    for side in (-1, 1):
        ladder(B, 0.0, side * (R + 0.02), side, DECK + 0.1, zc + R, axis="y")
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    return v


def gondola(spec):
    """A 52 ft mill gondola: low sides with their posts and top chord, a floor, ends with a ladder."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.6)
    P, B = Mesh(1.0), Mesh(1.0)
    b0, b1 = -L / 2 + 0.5, L / 2 - 0.5
    side_h = spec.get("side_ft", 4.5) * FT
    P.box(b0, b1, -W + 0.06, W - 0.06, DECK - 0.05, DECK + 0.02)                  # floor
    for side in (-1, 1):
        y = side * (W - 0.06)
        P.box(b0, b1, min(y, y - side * 0.05), max(y, y - side * 0.05), DECK, DECK + side_h)
        P.box(b0, b1, min(y, y + side * 0.10), max(y, y + side * 0.10), DECK + side_h - 0.12, DECK + side_h)   # top chord
        x = b0 + 0.3
        while x < b1:
            P.box(x - 0.05, x + 0.05, min(y, y + side * 0.08), max(y, y + side * 0.08), DECK, DECK + side_h)
            x += 1.5
    for s in (-1, 1):
        x0 = s * b1
        P.box(min(x0, x0 - s * 0.05), max(x0, x0 - s * 0.05), -W + 0.06, W - 0.06, DECK, DECK + side_h)
        ladder(B, x0 + s * 0.08, W - 0.5, s, DECK - 0.4, DECK + side_h, axis="x")
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    return v


def caboose(spec):
    """A steel bay-window caboose: the body with its windows, bay windows each side, end platforms with railings and
    steps, smoke jack, marker lights."""
    v, L, W, r, tc = new_car(spec, kind="car")
    paint = v.material("paint", spec["color"], rough=0.5)
    trim = v.material("trim", spec.get("trim", (0.75, 0.62, 0.05)), rough=0.5)
    glass = v.material("glass", (0.02, 0.025, 0.03), rough=0.05, tex=None, stock=False)
    P, T, B, G = Mesh(1.0), Mesh(1.0), Mesh(1.0), Mesh(1.0)
    b0, b1 = -L / 2 + 1.4, L / 2 - 1.4
    top = DECK + 2.75
    P.box(b0, b1, -W + 0.15, W - 0.15, DECK, top)
    P.section(b0 - 0.05, b1 + 0.05, [(-W + 0.10, top), (W - 0.10, top), (W - 0.30, top + 0.18), (-W + 0.30, top + 0.18)])
    for side in (-1, 1):
        y = side * (W - 0.15)
        P.box(-0.9, 0.9, min(y, y + side * 0.30), max(y, y + side * 0.30), DECK + 0.6, top - 0.1)   # bay window
        G.box(-0.6, 0.6, min(y + side * 0.30, y + side * 0.31), max(y + side * 0.30, y + side * 0.31), DECK + 1.5, DECK + 2.2)
        for x in (b0 + 0.8, b1 - 0.8):
            G.box(x - 0.30, x + 0.30, min(y, y + side * 0.01), max(y, y + side * 0.01), DECK + 1.5, DECK + 2.1)
        T.box(b0, b1, min(y, y + side * 0.012), max(y, y + side * 0.012), DECK + 0.35, DECK + 0.45)   # safety stripe
    for s in (-1, 1):                                                            # end platforms: railings, steps
        x0, x1 = sorted((s * b1, s * (L / 2 - 0.45)))
        B.box(x0, x1, -W + 0.1, W - 0.1, DECK - 0.05, DECK + 0.02)
        for y in (-W + 0.15, W - 0.15):
            T.tube([(s * (L / 2 - 0.5), y, DECK), (s * (L / 2 - 0.5), y, DECK + 1.05), (s * b1, y, DECK + 1.05)], 0.02, 6)
            B.box(s * (L / 2 - 0.9) - 0.25, s * (L / 2 - 0.9) + 0.25, y - 0.15, y + 0.15, 0.45, 0.50)
        T.tube([(s * (L / 2 - 0.5), -W + 0.15, DECK + 1.05), (s * (L / 2 - 0.5), W - 0.15, DECK + 1.05)], 0.02, 6)
        G.box(min(s * b1, s * b1 + s * 0.01), max(s * b1, s * b1 + s * 0.01), -0.3, 0.3, DECK + 0.3, DECK + 2.0)   # door glass
        for y in (-W + 0.35, W - 0.35):                                          # marker lights
            B.box(s * (b1 + 0.02) - 0.08, s * (b1 + 0.02) + 0.08, y - 0.08, y + 0.08, top - 0.35, top - 0.15)
    B.cylinder_z(b0 + 1.4, 0.4, top + 0.1, top + 0.9, 0.08, 10)                  # smoke jack
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("trim", "body", T, trim)
    v.add("black", "body", B, v.frame_mat)
    v.add("glass", "body", G, glass)
    return v
