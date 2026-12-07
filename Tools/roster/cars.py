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
    P.section(body0, body1, prof)
    for k in range(3):                                                           # bays: slope sheets to the gates
        xc = body0 + (body1 - body0) * (k + 0.5) / 3
        P.section(xc - 2.1, xc + 2.1, [(-W + 0.1, belly + 0.4), (-0.4, belly - 0.55), (0.4, belly - 0.55), (W - 0.1, belly + 0.4)])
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
    # a bulk load (coal, stone, ore) heaped above the sides; the game lowers it to the floor as the car empties
    coal = v.material("coal", (0.02, 0.02, 0.022), rough=0.9, tex="grime")
    C = Mesh(1.0)
    top = DECK + side_h
    C.box(b0 + 0.1, b1 - 0.1, -W + 0.14, W - 0.14, top - 0.35, top - 0.08)
    n = max(2, int((b1 - b0) / 2.2))
    for k in range(n):
        x = b0 + (b1 - b0) * (k + 0.5) / n
        C.box(x - 0.8, x + 0.8, -W + 0.45, W - 0.45, top - 0.08, top + 0.22)       # heaped
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    v.add("coal", "body", C, coal, fill_depth=round(side_h - 0.45, 3))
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


# ---------------------------------------------------------------- more types (Dec 5, the owner: "as for cars lets aim for
# 100"): flatcars, intermodal well cars, autoracks, open hoppers, centerbeams and reefers, each to its real size

def flatcar(spec):
    """A flatcar: a deep fish-belly centre sill, the deck with stake pockets along the sides, tie-down chains; an
    optional load (lumber, steel plate, a machine under a tarp) on the deck."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.6)
    P, B, LD = Mesh(1.0), Mesh(1.0), Mesh(1.0)
    b0, b1 = -L / 2 + 0.45, L / 2 - 0.45
    P.box(b0, b1, -W + 0.05, W - 0.05, DECK - 0.08, DECK + 0.05)                 # the deck
    steps = 12
    for k in range(steps):                                                       # the fish belly under it
        xa, xb = b0 + (b1 - b0) * k / steps, b0 + (b1 - b0) * (k + 1) / steps
        d = 0.35 + 0.45 * math.sin(math.pi * (k + 0.5) / steps)
        P.box(xa, xb, -0.30, 0.30, DECK - 0.08 - d, DECK - 0.08)
    for side in (-1, 1):
        x = b0 + 0.6
        while x < b1 - 0.3:
            P.box(x - 0.08, x + 0.08, min(side * (W - 0.05), side * (W + 0.05)), max(side * (W - 0.05), side * (W + 0.05)),
                  DECK - 0.2, DECK + 0.02)                                         # stake pockets
            x += 1.2
    load = spec.get("load")
    loadmat = v.material("load", spec.get("load_color", (0.35, 0.25, 0.14)), rough=0.8, tex="grime")
    if load == "lumber":
        for k in range(3):
            x0 = b0 + 0.4 + k * (b1 - b0 - 0.8) / 3
            LD.box(x0 + 0.1, x0 + (b1 - b0 - 0.8) / 3 - 0.1, -W + 0.15, W - 0.15, DECK + 0.05, DECK + 2.4)
            for x in (x0 + 0.5, x0 + (b1 - b0 - 0.8) / 3 - 0.5):
                B.box(x - 0.02, x + 0.02, -W + 0.1, W - 0.1, DECK + 2.4, DECK + 2.43)   # banding
    elif load == "plate":
        LD.box(b0 + 1.0, b1 - 1.0, -W + 0.3, W - 0.3, DECK + 0.05, DECK + 0.5)
    elif load == "machine":
        LD.box(-2.5, 2.5, -W + 0.2, W - 0.2, DECK + 0.05, DECK + 2.8)
        LD.revolve_x([(0.0, -2.6), (1.2, -2.6), (1.25, 0.0), (1.2, 2.6), (0.0, 2.6)], 0.0, DECK + 2.8, 20)
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    if load:
        v.add("load", "body", LD, loadmat)
    return v


def well_car(spec):
    """An intermodal well car: the well dropped between the trucks with its side girders, bulkhead ends, and a pair of
    containers stacked in it (the top one 53 ft, the bottom one 40 ft, in shipping lines' plain colours)."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.6)
    box1 = v.material("box1", spec.get("box1", (0.55, 0.12, 0.05)), rough=0.6, tex="paint_weathered")
    box2 = v.material("box2", spec.get("box2", (0.05, 0.18, 0.35)), rough=0.6, tex="paint_weathered")
    P, B, C1, C2 = Mesh(1.0), Mesh(1.0), Mesh(1.0), Mesh(1.0)
    b0, b1 = -L / 2 + 0.45, L / 2 - 0.45
    well = 0.40
    for side in (-1, 1):
        y = side * (W - 0.12)
        P.box(-tc / 2 + 1.4, tc / 2 - 1.4, min(y, y + side * 0.12), max(y, y + side * 0.12), well - 0.05, DECK + 0.6)   # side girders
    P.box(-tc / 2 + 1.4, tc / 2 - 1.4, -W + 0.1, W - 0.1, well - 0.05, well + 0.05)                     # well floor
    for s in (-1, 1):
        x = s * (tc / 2 - 1.4)
        P.box(min(x, x + s * 1.6), max(x, x + s * 1.6), -W + 0.05, W - 0.05, DECK - 0.4, DECK + 0.9)      # the ends over the trucks
    lb = 40 * FT if spec.get("bottom40", True) else 53 * FT
    lt = 53 * FT
    hb = 9.5 * FT
    C1.box(-lb / 2, lb / 2, -1.22, 1.22, well + 0.05, well + 0.05 + hb)
    C2.box(-lt / 2, lt / 2, -1.30, 1.30, well + 0.05 + hb, well + 0.05 + hb + 9.5 * FT)
    for C, l, z0 in ((C1, lb, well + 0.05), (C2, lt, well + 0.05 + hb)):
        for side in (-1, 1):                                                      # corrugation ribs
            x = -l / 2 + 0.3
            while x < l / 2 - 0.2:
                yy = side * (1.22 if C is C1 else 1.30)
                C.box(x, x + 0.08, min(yy, yy + side * 0.02), max(yy, yy + side * 0.02), z0 + 0.1, z0 + hb - 0.1)
                x += 0.3
    underframe(v, B, L, W, tc, r, deck=DECK)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    v.add("box1", "body", C1, box1)
    v.add("box2", "body", C2, box2)
    return v


def autorack(spec):
    """An enclosed autorack: tall ribbed side panels with their perforations, the curved roof, the end doors."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.55)
    P, B = Mesh(1.0), Mesh(1.0)
    b0, b1 = -L / 2 + 0.5, L / 2 - 0.5
    H = spec.get("height_ft", 20.2) * FT
    P.box(b0, b1, -W + 0.05, W - 0.05, DECK - 0.05, DECK + 0.05)
    for side in (-1, 1):
        y = side * (W - 0.05)
        P.box(b0, b1, min(y, y - side * 0.04), max(y, y - side * 0.04), DECK, H - 0.2)
        x = b0 + 0.2
        while x < b1:                                                             # the side posts
            P.box(x, x + 0.1, min(y, y + side * 0.06), max(y, y + side * 0.06), DECK, H - 0.2)
            x += 1.0
        for z in (DECK + 1.3, DECK + 3.3):                                         # the perforated panels' bands
            B.box(b0 + 0.2, b1 - 0.2, min(y, y + side * 0.03), max(y, y + side * 0.03), z, z + 0.6)
    roof = [(-W + 0.05, H - 0.2), (W - 0.05, H - 0.2), (W - 0.3, H - 0.05), (0.0, H), (-W + 0.3, H - 0.05)]
    P.section(b0, b1, roof)
    for s in (-1, 1):
        x0 = s * b1
        P.box(min(x0, x0 + s * 0.06), max(x0, x0 + s * 0.06), -W + 0.05, W - 0.05, DECK, H - 0.2)   # end doors
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    return v


def open_hopper(spec):
    """An open-top coal hopper: slope sheets down to two or three bays of gates, side stakes, ends with ladders, a coal
    load heaped in it."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.6)
    coal = v.material("coal", (0.02, 0.02, 0.022), rough=0.9, tex="grime")
    P, B, C = Mesh(1.0), Mesh(1.0), Mesh(1.0)
    b0, b1 = -L / 2 + 0.5, L / 2 - 0.5
    H = spec.get("height_ft", 11.0) * FT
    bays = spec.get("bays", 3)
    for side in (-1, 1):
        y = side * (W - 0.06)
        P.box(b0, b1, min(y, y - side * 0.05), max(y, y - side * 0.05), DECK - 0.1, H)
        P.box(b0, b1, min(y, y + side * 0.1), max(y, y + side * 0.1), H - 0.12, H)
        x = b0 + 0.3
        while x < b1:
            P.box(x - 0.05, x + 0.05, min(y, y + side * 0.08), max(y, y + side * 0.08), DECK - 0.1, H)
            x += 1.1
    bw = (b1 - b0) / bays
    for k in range(bays):                                                         # the bays: slope sheets to the gates
        x0 = b0 + k * bw
        prof = [(x0, DECK + 0.6), (x0 + bw * 0.45, 0.45), (x0 + bw * 0.55, 0.45), (x0 + bw, DECK + 0.6),
                (x0 + bw, DECK + 0.7), (x0, DECK + 0.7)]
        P.section_y(-W + 0.1, W - 0.1, prof)
        B.box(x0 + bw * 0.4, x0 + bw * 0.6, -0.8, 0.8, 0.38, 0.46)                # the gate
    for s in (-1, 1):
        x0 = s * b1
        P.box(min(x0, x0 - s * 0.05), max(x0, x0 - s * 0.05), -W + 0.06, W - 0.06, DECK - 0.1, H)
        ladder(B, x0 + s * 0.08, W - 0.5, s, DECK - 0.4, H, axis="x")
    C.box(b0 + 0.1, b1 - 0.1, -W + 0.12, W - 0.12, H - 0.5, H - 0.1)
    for k in range(bays * 2):
        x = b0 + (b1 - b0) * (k + 0.5) / (bays * 2)
        C.box(x - 0.9, x + 0.9, -W + 0.4, W - 0.4, H - 0.1, H + 0.25)             # heaped
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    # the load (Dec 6: every open hopper has one; the game sinks it into the car as it empties, down this far, and takes
    # on the look of what's in it: coal, stone, ore)
    v.add("coal", "body", C, coal, fill_depth=round(H - 0.5 - (DECK + 0.75), 3))
    return v


def centerbeam(spec):
    """A centerbeam lumber flat: the tall centre beam (a lattice of posts and diagonals) with bulkheads at the ends, and
    wrapped lumber bundles stacked either side of it."""
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.6)
    wood = v.material("wrap", spec.get("wrap", (0.70, 0.62, 0.45)), rough=0.8, tex="paint_weathered")
    P, B, LD = Mesh(1.0), Mesh(1.0), Mesh(1.0)
    b0, b1 = -L / 2 + 0.45, L / 2 - 0.45
    H = 16.5 * FT
    P.box(b0, b1, -W + 0.05, W - 0.05, DECK - 0.1, DECK + 0.05)
    P.box(b0, b1, -0.12, 0.12, H - 0.25, H)                                      # top chord
    x = b0
    while x < b1:
        P.box(x, x + 0.12, -0.08, 0.08, DECK, H)                                 # posts
        if x + 1.6 < b1:
            P.tube([(x + 0.06, 0.0, DECK + 0.1), (x + 1.66, 0.0, H - 0.3)], 0.05, 6)
        x += 1.6
    for s in (-1, 1):
        x0 = s * b1
        P.box(min(x0, x0 - s * 0.15), max(x0, x0 - s * 0.15), -W + 0.05, W - 0.05, DECK, H)   # bulkheads
    if spec.get("loaded", True):
        for side in (-1, 1):
            y0, y1 = sorted((side * 0.15, side * (W - 0.1)))
            for k in range(4):
                xa = b0 + 0.3 + k * (b1 - b0 - 0.6) / 4
                LD.box(xa + 0.05, xa + (b1 - b0 - 0.6) / 4 - 0.05, y0, y1, DECK + 0.05, H - 0.4)
    underframe(v, B, L, W, tc, r)
    v.add("body", "body", P, paint)
    v.add("black", "body", B, v.frame_mat)
    v.add("load", "body", LD, wood)
    return v


def reefer(spec):
    """A mechanical refrigerator car: a boxcar's body in white or yellow with the refrigeration unit's grilled housing
    at one end and plug doors."""
    v = boxcar(spec)
    B = Mesh(1.0)
    L = spec["length_ft"] * FT
    W = spec.get("width_ft", 10.5) * FT / 2
    x = L / 2 - 1.2
    for side in (-1, 1):
        y = side * (W + 0.01)
        B.box(x - 0.9, x + 0.5, min(y, y + side * 0.06), max(y, y + side * 0.06), DECK + 0.6, DECK + 2.0)   # the unit's grille
        for k in range(8):
            B.box(x - 0.85 + k * 0.17, x - 0.80 + k * 0.17, min(y, y + side * 0.08), max(y, y + side * 0.08), DECK + 0.65, DECK + 1.95)
    v.add("reefer", "body", B, v.frame_mat)
    return v
