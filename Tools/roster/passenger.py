"""Passenger and transit cars for the roster (Dec 5, the owner: trains on all the new lines to watch, "aim for 100" car
types): our own designs in the classes US railroads and transit systems run, built to real sizes. One builder for
the family, by style:

  coach      a single-level intercity / commuter coach: a long window band, vestibule doors at the ends, a round roof
  bilevel    a commuter bilevel (gallery): two rows of windows, the lower deck dropped between the trucks
  metro      a heavy-rail metro car: flat sides, three sliding doors a side, a window band, cab ends (third-rail shoes)
  streetcar  a modern low-floor streetcar: short, glazed nearly floor to roof, two doors a side, a pantograph
  emu        an electric commuter multiple unit: like a coach with doors at the quarter points and a pantograph

Each is one spec (id, name, style, length, paint) like the freight cars in cars.py.
"""
from kit import FT, IN, Mesh
from cars import new_car, underframe


def _profile(W, floor, eave, roof_rise, flat=False):
    """The car's cross-section (y, z): straight sides up to the eave, then a curved (or nearly flat) roof."""
    pts = [(-W, floor), (W, floor), (W, eave)]
    steps = 6
    for k in range(1, steps):
        t = k / steps
        y = W * (1 - 2 * t)
        bulge = 1 - (2 * t - 1) ** 2
        pts.append((y * (0.97 if not flat else 0.99), eave + roof_rise * (bulge if not flat else min(1.0, bulge * 3))))
    pts.append((-W, eave))
    return pts


def passenger_car(spec):
    style = spec.get("style", "coach")
    v, L, W, r, tc = new_car(spec)
    paint = v.material("paint", spec["color"], rough=0.35, metal=0.2)
    band = v.material("band", spec.get("band", (0.55, 0.50, 0.40)), rough=0.4)
    glass = v.material("glass", (0.015, 0.02, 0.025), rough=0.05, tex=None, stock=False)
    P, T, B, G = Mesh(1.0), Mesh(1.0), Mesh(1.0), Mesh(1.0)
    floor = spec.get("floor", 1.25 if style != "streetcar" else 0.40)
    height = spec.get("height_ft", 14.5) * FT
    eave = height - (0.55 if style in ("coach", "emu", "bilevel") else 0.30)
    b0, b1 = -L / 2 + 0.35, L / 2 - 0.35
    # the body: one extruded section, end walls closing it
    P.section(b0, b1, _profile(W - 0.02, floor, eave, height - eave, flat=style in ("metro", "streetcar")))
    # windows
    def window_row(z0, z1, x0, x1, pitch, gap, skip=()):
        x = x0
        while x + pitch <= x1 + 1e-6:
            if not any(a <= x + pitch / 2 <= b for a, b in skip):
                for side in (-1, 1):
                    y = side * (W - 0.005)
                    G.box(x + gap / 2, x + pitch - gap / 2, min(y, y + side * 0.02), max(y, y + side * 0.02), z0, z1)
            x += pitch
    doors = []
    if style == "metro":
        n = 3
        for k in range(n):
            xc = b0 + (b1 - b0) * (k + 0.5) / n
            doors.append((xc - 0.70, xc + 0.70))
    elif style == "streetcar":
        doors = [(-L * 0.25 - 0.65, -L * 0.25 + 0.65), (L * 0.25 - 0.65, L * 0.25 + 0.65)]
    elif style == "emu":
        doors = [(-L * 0.25 - 0.6, -L * 0.25 + 0.6), (L * 0.25 - 0.6, L * 0.25 + 0.6)]
    else:
        doors = [(b0 + 0.25, b0 + 1.25), (b1 - 1.25, b1 - 0.25)]
    if style == "bilevel":
        window_row(floor + 0.75, floor + 1.45, b0 + 1.6, b1 - 1.6, 1.25, 0.18, doors)           # lower deck
        window_row(floor + 2.25, eave - 0.10, b0 + 2.4, b1 - 2.4, 1.25, 0.18, doors)            # upper deck
    elif style == "streetcar":
        window_row(floor + 0.85, eave - 0.10, b0 + 0.8, b1 - 0.8, 1.6, 0.10, doors)
    else:
        window_row(floor + 0.95, eave - 0.30, b0 + 1.4, b1 - 1.4, 1.35 if style != "metro" else 1.5, 0.20, doors)
    # doors: the leaves (and their glass) proud of the side
    for a, b in doors:
        for side in (-1, 1):
            y = side * (W - 0.005)
            T.box(a, b, min(y, y + side * 0.03), max(y, y + side * 0.03), floor + 0.02, eave - 0.12)
            G.box(a + 0.12, (a + b) / 2 - 0.05, min(y + side * 0.03, y + side * 0.04), max(y + side * 0.03, y + side * 0.04), floor + 1.0, eave - 0.35)
            G.box((a + b) / 2 + 0.05, b - 0.12, min(y + side * 0.03, y + side * 0.04), max(y + side * 0.03, y + side * 0.04), floor + 1.0, eave - 0.35)
    # the band (railroad's colours) along the sides, under the windows
    for side in (-1, 1):
        y = side * (W - 0.002)
        T.box(b0 + 0.1, b1 - 0.1, min(y, y + side * 0.012), max(y, y + side * 0.012), floor + 0.55, floor + 0.80)
    # the ends: diaphragms (coaches) or cab ends with windscreen and lights (metro, streetcar, emu cab cars)
    cab = spec.get("cab", style in ("metro", "streetcar", "emu"))
    for s in (-1, 1):
        x = s * b1
        if cab:
            G.box(min(x, x + s * 0.02), max(x, x + s * 0.02), -W + 0.35, W - 0.35, floor + 1.05, eave - 0.15)    # windscreen
            for y in (-W + 0.35, W - 0.35):
                B.box(min(x, x + s * 0.04), max(x, x + s * 0.04), y - 0.12, y + 0.12, floor + 0.35, floor + 0.55)   # head/tail lights
        else:
            B.box(min(x, x + s * 0.30), max(x, x + s * 0.30), -0.75, 0.75, floor + 0.05, eave - 0.10)   # diaphragm
    # roof gear: a pantograph (overhead wire), or AC units and vents
    if style in ("streetcar", "emu") or spec.get("pantograph"):
        z = height
        B.box(-0.8, 0.8, -0.6, 0.6, z - 0.02, z + 0.12)
        B.tube([(-0.7, 0.0, z + 0.12), (0.0, 0.0, z + 0.95), (0.7, 0.0, z + 0.12)], 0.03, 6)      # the arms
        B.box(-0.05, 0.05, -0.75, 0.75, z + 0.95, z + 1.0)                                       # the pan head
    for x in (b0 + 2.5, b1 - 2.5):
        B.box(x - 0.9, x + 0.9, -0.6, 0.6, height - 0.02, height + 0.28)                         # AC units
    if style == "metro":
        for s in (-1, 1):                                                                        # third-rail shoes
            for side in (-1, 1):
                B.box(s * tc / 2 - 0.3, s * tc / 2 + 0.3, side * (W - 0.05) - 0.06, side * (W - 0.05) + 0.06, 0.18, 0.28)
    # under the floor: the equipment boxes between the trucks
    if style != "streetcar":
        for x0, x1 in ((-tc / 2 + 1.6, -1.0), (1.0, tc / 2 - 1.6)):
            B.box(x0, x1, -W + 0.4, W - 0.4, floor - 0.65, floor - 0.02)
    underframe(v, B, L, W, tc, r, deck=floor if style != "streetcar" else 1.0)
    v.add("body", "body", P, paint)
    v.add("band", "body", T, band)
    v.add("black", "body", B, v.frame_mat)
    v.add("glass", "body", G, glass)
    return v
