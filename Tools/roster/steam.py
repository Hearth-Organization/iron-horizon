"""Steam locomotives and their tenders for the roster (Dec 5, the owner: "40 steams", "as for the generator for the steam
do what you thinks best"). One generator for every US wheel arrangement, built part by part like the real thing:

  the engine   frame and pilot (a pilot beam with a footboard, or the old slatted cowcatcher), cylinders with their steam
               chests, crossheads on their guides, main and side rods on the crank pins (quartered: the left side leads
               by 90 degrees), driving wheels with spokes, counterweights and tires, the pony and trailing trucks, the
               boiler (smokebox, tapered or straight barrel, firebox), smokebox front with its door and number plate,
               stack (straight, capped or the old diamond), steam and sand domes, bell, whistle, headlight, air pumps,
               feedwater heater, running boards and handrails, the cab with its windows, roof and side doors
  the tender   tank with its coal bunker (flared on the old ones) or a rectangular modern one, coal load, water hatch,
               two or three-axle trucks (or the big six-wheel ones), steps and a backup light

The rods and crossheads move as the game's content rods do (TestLineComponent: "rod" parts with crank, axle and
guide): side rods ride their crank pins, the main rod links the pin to the crosshead, the crosshead slides.

Specs come from ARRANGEMENTS x variants in roster.py (our own designs, our own railroads' names and paint).
"""
import math

from kit import FT, IN, Mesh, Vehicle
from diesel import wheelset


def driver_wheel(r, spokes, y_in, w=0.14, counter=0.0):
    """One driving wheel round its axle at (0, y, 0): tire with flange, rim, spokes, hub, crank boss and a counterweight
    filling between the spokes on the crank's far side."""
    m = Mesh(0.5)
    side = 1 if y_in > 0 else -1
    a, b = sorted((y_in, y_in + side * w))
    m.revolve_y([(r - 0.12, a + 0.02), (r - 0.07, a + 0.02), (r - 0.07, b - 0.02), (r - 0.12, b - 0.02)], 0, 0, 48)   # rim
    m.revolve_y([(r - 0.07, a), (r + 0.028, a), (r + 0.028, b), (r - 0.07, b)], 0, 0, 48)                           # tire
    if side > 0:
        m.revolve_y([(r + 0.028, a), (r + 0.06, a), (r + 0.06, a + 0.03), (r + 0.028, a + 0.03)], 0, 0, 48)          # flange
    else:
        m.revolve_y([(r + 0.028, b - 0.03), (r + 0.06, b - 0.03), (r + 0.06, b), (r + 0.028, b)], 0, 0, 48)
    hub = 0.16 + r * 0.12
    m.revolve_y([(0.0, a + 0.01), (hub, a + 0.01), (hub, b - 0.01), (0.0, b - 0.01)], 0, 0, 24)
    yc = (a + b) / 2
    for k in range(spokes):
        t = 2 * math.pi * k / spokes
        p0 = (hub * 0.9 * math.cos(t), yc, hub * 0.9 * math.sin(t))
        p1 = ((r - 0.10) * math.cos(t), yc, (r - 0.10) * math.sin(t))
        m.tube([p0, p1], 0.035, 6, caps=False)
    if counter > 0:
        # the counterweight: a crescent between rim and hub opposite the crank pin (the pin at angle 0, up the +z axis)
        steps = 10
        for k in range(steps):
            t0 = math.pi / 2 + math.pi - counter / 2 + counter * k / steps
            t1 = t0 + counter / steps
            q = [((r - 0.11) * math.cos(t0), (r - 0.11) * math.sin(t0)), ((r - 0.11) * math.cos(t1), (r - 0.11) * math.sin(t1)),
                 (hub * 1.3 * math.cos(t1), hub * 1.3 * math.sin(t1)), (hub * 1.3 * math.cos(t0), hub * 1.3 * math.sin(t0))]
            m.section_y(a + 0.025, b - 0.025, [(x, z) for x, z in q])
    return m


def steam_locomotive(spec):
    """Returns (engine, tender) Vehicles."""
    lead, drivers, trail = spec["arrangement"]
    groups = spec.get("groups", 1)                       # 2 for the articulated ones (two sets of drivers)
    dr = spec["driver_in"] * IN / 2
    pony_r = spec.get("pony_in", 33) * IN / 2
    trail_r = spec.get("trail_in", 42 if trail else 36) * IN / 2
    spacing = 2 * dr + 0.18                              # driver centres
    gap = spec.get("group_gap", 2.6)
    # driver axles, x = 0 the middle of the whole driver wheelbase
    xs = []
    for g in range(groups):
        base = g * (drivers * spacing + gap)
        xs += [base + i * spacing for i in range(drivers)]
    mid = (xs[0] + xs[-1]) / 2
    xs = [x - mid for x in xs[::-1]]                     # front (+x) first
    front_driver, rear_driver = xs[0], xs[-1]
    boiler_r = spec["boiler_ft"] * FT / 2
    boiler_z = spec.get("boiler_z", max(dr + boiler_r + 0.35, 2.55))
    cyl_r = spec.get("cyl_in", 26) * IN / 2
    stroke = spec.get("stroke_in", 30) * IN
    crank = stroke / 2
    cyl_x = front_driver + spacing * 0.5 + 0.9 + cyl_r + stroke
    pony = [cyl_x + 0.2 - k * (2 * pony_r + 0.3) for k in range(lead)]   # the pony or engine truck's axles
    trailx = [rear_driver - spacing * 0.6 - trail_r - 0.9 - k * (2 * trail_r + 0.3) for k in range(trail)]
    front = (max(pony) if pony else cyl_x) + spec.get("pilot_m", 1.7)
    cab_back = (min(trailx) - trail_r - 0.5) if trailx else rear_driver - dr - 1.4
    fire_front = rear_driver + dr * 0.2 if not trail else rear_driver - dr - 0.2
    cab_front = cab_back + spec.get("cab_m", 3.2)
    back = cab_back - 0.45
    L = front - back
    v = Vehicle(spec["id"], spec["name"], "engine", engine_type="steam", tender=spec["id"] + "_tender",
                length=round(L, 3), width=3.2, height=round(spec.get("height_ft", 15.5) * FT, 3),
                wheel_radius=round(dr, 4), truck_centres=round(front_driver - rear_driver, 3),
                mass=spec["mass_t"] * 1000.0, max_power=spec["hp"] * 745.7, max_force=spec["te_lbf"] * 4.448,
                era=spec.get("era", ""), axles=lead + drivers * groups + trail,
                arrangement=f"{lead}-{'-'.join([str(drivers)] * groups)}-{trail}",
                pivots={"front": round(front_driver, 3), "rear": round(rear_driver, 3)})
    c = spec["colors"]
    _material = v.material

    def two_sided(name, color, **k):
        # the turned shapes (boiler, domes, stack, bell) are seen from both sides: no back faces culled
        k["extra"] = dict(k.get("extra") or {}, **{"general.doubleSided": True})
        return _material(name, color, **k)
    v.material = two_sided
    black = v.material("black", (0.025, 0.025, 0.025), rough=0.55, tex="grime")
    jacket = v.material("jacket", c.get("jacket", (0.03, 0.03, 0.03)), rough=0.45)
    smoke = v.material("smokebox", (0.06, 0.06, 0.06), rough=0.85, tex="grime")
    trim = v.material("trim", c.get("trim", (0.62, 0.55, 0.36)), rough=0.45)
    cab_m = v.material("cab", c.get("cab", (0.03, 0.03, 0.03)), rough=0.45)
    steel = v.material("steel", (0.32, 0.31, 0.30), rough=0.4, metal=0.9, tex="grime", stock=False)
    rods_m = v.material("rods", (0.55, 0.54, 0.52), rough=0.3, metal=1.0, tex="grime", stock=False)
    wheelmat = v.material("wheels", c.get("wheels", (0.05, 0.05, 0.05)), rough=0.55, metal=0.3, tex="grime")
    tires = v.material("tires", (0.38, 0.37, 0.36), rough=0.35, metal=0.9, tex="grime", stock=False)
    brass = v.material("brass", (0.55, 0.40, 0.12), rough=0.3, metal=1.0, tex=None, stock=False)
    glass = v.material("glass", (0.02, 0.025, 0.03), rough=0.04, tex=None, stock=False,
                       extra={"opacity.mode": "Blended", "opacity.factor": 0.25, "opacity.alphaSource": "None",
                              "opacity.alphaAffectsSpecular": 1.0, "general.doubleSided": True})
    lamp = v.material("lamp", (0.9, 0.9, 0.85), rough=0.1, tex=None, stock=False,
                      extra={"emissive.enable": True, "emissive.color": [1.0, 0.92, 0.75, 1.0], "emissive.intensity": 6.0})
    old = spec.get("old", False)
    B, J, SM, T, CB, ST, BR, GL, LP = (Mesh(1.0) for _ in range(9))

    # ---- frame, running boards, pilot
    deck = dr + 0.55
    B.box(back + 0.3, front - 0.3, -0.55, -0.40, dr - 0.25, deck - 0.1)
    B.box(back + 0.3, front - 0.3, 0.40, 0.55, dr - 0.25, deck - 0.1)
    for x in xs:                                                          # frame cross ties between the drivers
        B.box(x - 0.08, x + 0.08, -0.55, 0.55, dr + 0.05, dr + 0.25)
    rb_z = boiler_z - boiler_r * 0.55
    for side in (-1, 1):                                                  # running boards along the boiler
        y0, y1 = sorted((side * (boiler_r + 0.05), side * (boiler_r + 0.55)))
        B.box(cab_front - 0.1, cyl_x + 0.6, y0, y1, rb_z - 0.04, rb_z)
        B.box(cab_front - 0.1, cyl_x + 0.6, y1 - 0.03 if side > 0 else y0, y1 if side > 0 else y0 + 0.03, rb_z - 0.18, rb_z)
        ST.tube([(cyl_x + 0.4, side * (boiler_r + 0.12), boiler_z + 0.2), (cab_front + 0.2, side * (boiler_r + 0.12), boiler_z + 0.2)],
                0.015, 6)                                                 # handrail along the boiler
    B.box(front - 0.35, front - 0.05, -1.45, 1.45, 0.75, 1.25)            # pilot beam
    if old:
        # the slatted cowcatcher, raked forward to a point at the rail
        for k in range(9):
            y = -1.3 + 2.6 * k / 8
            B.tube([(front - 0.2, y, 1.0), (front + 0.85, y * 0.15, 0.12)], 0.035, 6)
        B.tube([(front + 0.85, -0.2, 0.12), (front + 0.85, 0.2, 0.12)], 0.04, 6)
    else:
        for side in (-1, 1):                                              # footboards and steps
            y0, y1 = sorted((side * 0.35, side * 1.4))
            B.box(front - 0.05, front + 0.35, y0, y1, 0.55, 0.6)
        B.box(front - 0.1, front + 0.05, -1.3, 1.3, 0.15, 0.75)           # plate pilot
    B.box(front - 0.05, front + 0.4, -0.12, 0.12, 0.82, 0.98)             # coupler
    B.box(front + 0.35, front + 0.55, -0.18, 0.18, 0.78, 1.02)

    # ---- boiler: smokebox, barrel (tapered on the big ones), firebox; cab
    sm_front = cyl_x + spec.get("smokebox_m", 0.9)
    sm_back = cyl_x - 1.8
    SM.revolve_x([(0.0, sm_front + 0.06), (boiler_r * 0.95, sm_front + 0.06), (boiler_r + 0.03, sm_front), (boiler_r + 0.03, sm_back),
                  (0.0, sm_back)], 0.0, boiler_z, 40)
    SM.revolve_x([(0.0, sm_front + 0.14), (boiler_r * 0.55, sm_front + 0.14), (boiler_r * 0.6, sm_front + 0.06), (0.0, sm_front + 0.06)],
                 0.0, boiler_z, 32)                                       # the smokebox door
    for a in (-0.35, 0.35):                                               # its dogs and hinge straps
        SM.box(sm_front + 0.06, sm_front + 0.12, -0.04, 0.04, boiler_z + a * boiler_r - 0.02, boiler_z + a * boiler_r + 0.02)
    BR.box(sm_front + 0.13, sm_front + 0.16, -0.22, 0.22, boiler_z - 0.08, boiler_z + 0.08)   # number plate
    taper = spec.get("taper", 0.0)
    J.revolve_x([(boiler_r, sm_back), (boiler_r * (1 + taper * 0.5), sm_back - 2.5), (boiler_r * (1 + taper), fire_front + 0.4),
                 (boiler_r * (1 + taper), cab_front + 0.05)], 0.0, boiler_z, 40)
    for x in [sm_back - 0.05] + [sm_back - k * 1.5 for k in range(1, int((sm_back - cab_front) / 1.5))]:
        T.revolve_x([(boiler_r * (1 + taper * min(1.0, (sm_back - x) / max(sm_back - fire_front, 1))) + 0.012, x),
                     (boiler_r * (1 + taper * min(1.0, (sm_back - x) / max(sm_back - fire_front, 1))) + 0.012, x - 0.05)], 0.0, boiler_z, 40)
    fb_w = 1.1 if trail else 0.75                                         # the firebox, wide over a trailing truck
    J.box(cab_front - 0.05, fire_front, -fb_w, fb_w, boiler_z - boiler_r * 1.15, boiler_z + boiler_r * 0.6)
    # stack, domes, bell, whistle, headlight
    st_x = sm_front - 0.55
    top = boiler_z + boiler_r
    if old and spec.get("diamond", False):
        SM.revolve_z([(0.22, top - 0.05), (0.22, top + 0.4), (0.62, top + 1.05), (0.62, top + 1.25), (0.35, top + 1.35)], st_x, 0.0, 24)
    else:
        hstack = spec.get("stack_m", 0.75)
        SM.revolve_z([(0.32, top - 0.05), (0.27, top + 0.15), (0.26, top + hstack), (0.31, top + hstack + 0.06), (0.31, top + hstack + 0.12),
                      (0.22, top + hstack + 0.12)], st_x, 0.0, 24)
    for dx, h, rr in ((-(sm_back - cab_front) * 0.35, 0.55, 0.42), (-(sm_back - cab_front) * 0.6, 0.45, 0.36)):
        J.revolve_z([(rr + 0.1, top - 0.2), (rr, top + 0.05), (rr, top + h * 0.8), (rr * 0.7, top + h), (0.0, top + h + 0.03)],
                    sm_back + dx, 0.0, 28)                                # steam dome, sand dome
    bx = sm_back - (sm_back - cab_front) * 0.18
    BR.revolve_z([(0.0, top + 0.62), (0.09, top + 0.62), (0.2, top + 0.27), (0.22, top + 0.22), (0.0, top + 0.22)], bx, 0.0, 20)   # the bell
    B.box(bx - 0.04, bx + 0.04, -0.26, 0.26, top - 0.05, top + 0.12)      # its yoke on the boiler top
    B.box(bx - 0.04, bx + 0.04, -0.26, -0.2, top + 0.1, top + 0.5)
    B.box(bx - 0.04, bx + 0.04, 0.2, 0.26, top + 0.1, top + 0.5)
    BR.revolve_z([(0.05, top + 0.15), (0.05, top + 0.6), (0.07, top + 0.65), (0.0, top + 0.68)], cab_front + 0.5, 0.25, 12)   # whistle
    hl_z = top + 0.2 if old else boiler_z + 0.15
    hl_x = sm_front - (0.25 if old else -0.05)
    if old:
        B.box(hl_x - 0.3, hl_x + 0.3, -0.35, 0.35, hl_z, hl_z + 0.7)       # oil lamp box
        LP.box(hl_x + 0.3, hl_x + 0.32, -0.22, 0.22, hl_z + 0.12, hl_z + 0.58)
    else:
        B.cylinder_x(0.0, hl_z + boiler_r * 0.75, hl_x, hl_x + 0.45, 0.24, 20)
        LP.cylinder_x(0.0, hl_z + boiler_r * 0.75, hl_x + 0.45, hl_x + 0.47, 0.19, 20)
    if not old:
        for side in (-1, 1):                                              # air pumps on the left, feedwater on the right
            y = side * (boiler_r + 0.35)
            B.cylinder_z(sm_back - 0.6, y, rb_z, rb_z + 1.0, 0.22 if side < 0 else 0.26, 16)
        ST.tube([(sm_front - 0.25, 0.35, top - 0.12), (sm_front - 0.25, 0.35, top + 0.02), (sm_back - 1.2, 0.35, top + 0.02),
                 (sm_back - 1.2, 0.35, top - 0.1)], 0.05, 8)               # the dry pipe to the feedwater heater
    # the cab: walls with windows, a roof overhanging both ends, side doors open on the gangway
    cab_w = 1.55
    cz0, cz1 = deck, boiler_z + boiler_r + 0.55
    CB.box(cab_back, cab_front, -cab_w, -cab_w + 0.06, cz0, cz1)
    CB.box(cab_back, cab_front, cab_w - 0.06, cab_w, cz0, cz1)
    CB.box(cab_front - 0.06, cab_front, -cab_w, cab_w, cz0 + 1.2, cz1)
    for side in (-1, 1):
        yw = side * cab_w
        GL.box(cab_front - 1.4, cab_front - 0.5, yw - 0.004 if side < 0 else yw, yw if side < 0 else yw + 0.004, cz1 - 1.1, cz1 - 0.35)
        GL.box(cab_back + 0.4, cab_back + 1.2, yw - 0.004 if side < 0 else yw, yw if side < 0 else yw + 0.004, cz1 - 1.1, cz1 - 0.35)
        GL.box(cab_front, cab_front + 0.004, side * 0.55 - 0.3, side * 0.55 + 0.3, cz1 - 0.9, cz1 - 0.35)
    for k in range(8):                                                    # the arched roof in slats
        y0 = -cab_w - 0.15 + (2 * cab_w + 0.3) * k / 8
        y1 = -cab_w - 0.15 + (2 * cab_w + 0.3) * (k + 1) / 8
        ym = (y0 + y1) / 2
        zr = cz1 + 0.28 * (1 - (ym / (cab_w + 0.15)) ** 2)
        CB.box(cab_back - 0.3, cab_front + 0.35, y0, y1, zr - 0.05, zr)
    T.box(cab_back, cab_front, -cab_w - 0.01, cab_w + 0.01, cz0 + 0.9, cz0 + 1.0)   # the cab's lettering band

    # ---- cylinders and valve chests, guides
    cyl_z = dr + 0.15
    guide_x0, guide_x1 = cyl_x - cyl_r - 0.1, front_driver + dr + 0.25
    for side in (-1, 1):
        y = side * 1.18
        J.cylinder_x(y, cyl_z, cyl_x - cyl_r - 0.05, cyl_x + cyl_r + 0.25, cyl_r, 24)
        J.box(cyl_x - cyl_r, cyl_x + cyl_r + 0.2, y - 0.25, y + 0.25, cyl_z + cyl_r, cyl_z + cyl_r + 0.45)   # steam chest
        B.box(guide_x1, guide_x0, y - 0.03, y + 0.03, cyl_z + 0.16, cyl_z + 0.22)                       # guides
        B.box(guide_x1, guide_x0, y - 0.03, y + 0.03, cyl_z - 0.22, cyl_z - 0.16)
    if groups > 1:                                                        # the rear engine's cylinders too
        rc = xs[drivers] + spacing * 0.5 + cyl_r + 0.6
        for side in (-1, 1):
            J.cylinder_x(side * 1.18, cyl_z, rc - cyl_r, rc + cyl_r, cyl_r, 24)

    for name, mesh, mat in (("frame", B, black), ("boiler", J, jacket), ("smokebox", SM, smoke), ("trim", T, trim),
                            ("cab", CB, cab_m), ("pipes", ST, steel), ("brass", BR, brass), ("glass", GL, glass),
                            ("lamps", LP, lamp)):
        v.add(name, "body", mesh, mat)

    # ---- wheels: drivers (spokes, counterweights, tires), pony and trailing trucks, all turning
    spokes = max(10, int(dr / 0.07))
    for i, x in enumerate(xs):
        for side in (-1, 1):
            w = driver_wheel(dr, spokes, side * 0.678, counter=1.4 if i % drivers == drivers - 2 or drivers == 1 else 0.9)
            v.add(f"driver{i}_{'l' if side > 0 else 'r'}", "wheels", w, wheelmat, (x, 0.0, dr), wheel_radius=round(dr, 4))
        ax = Mesh(0.5)
        ax.revolve_y([(0.0, -0.75), (0.1, -0.75), (0.1, 0.75), (0.0, 0.75)], 0.0, 0.0, 16)
        v.add(f"axle{i}", "wheels", ax, tires, (x, 0.0, dr), wheel_radius=round(dr, 4))
    for i, x in enumerate(pony):
        v.add(f"pony{i}", "wheels", wheelset(pony_r), tires, (x, 0.0, pony_r), wheel_radius=round(pony_r, 4))
    for i, x in enumerate(trailx):
        v.add(f"trail{i}", "wheels", wheelset(trail_r), tires, (x, 0.0, trail_r), wheel_radius=round(trail_r, 4))
    if trailx:                                                            # the trailing truck's frame
        TF = Mesh(1.0)
        for side in (-1, 1):
            y0, y1 = sorted((side * 0.95, side * 1.08))
            TF.box(min(trailx) - trail_r - 0.2, max(trailx) + trail_r + 0.6, y0, y1, trail_r - 0.1, trail_r + 0.25)
        v.add("trailframe", "body", TF, black)

    # ---- rods: per side, the side rod on the crank pins and the main rod to the crosshead, the crosshead sliding
    main_axle = xs[1] if drivers >= 3 else xs[0]
    for g in range(groups):
        gx = xs[g * drivers:(g + 1) * drivers]
        for side in (-1, 1):
            y = side * 1.02
            # quartered: the right side's pins at the top, the left's leading by 90 degrees (forward)
            cr = (0.0, 0.0, crank) if side < 0 else (crank, 0.0, 0.0)
            SR = Mesh(1.0)
            for xa, xb in zip(gx, gx[1:]):
                SR.box(xb + cr[0] - 0.06, xa + cr[0] + 0.06, y - 0.03, y + 0.03, dr + cr[2] - 0.07, dr + cr[2] + 0.07)
            for x in gx:
                SR.cylinder_y(x + cr[0], dr + cr[2], min(y - 0.05, y + 0.05), max(y - 0.05, y + 0.05), 0.075, 12)
            v.add(f"siderod{g}_{'l' if side > 0 else 'r'}", "rod", SR, rods_m, (0.0, 0.0, 0.0),
                  wheel_radius=round(dr, 4), crank=[round(cr[0], 4), 0.0, round(cr[2], 4)])
            if g == 0:
                ma = main_axle
                cx_ = cyl_x - cyl_r - 0.1 - stroke * 0.5                    # the crosshead at mid-stroke
                pin0 = (ma + cr[0], y + side * 0.06, dr + cr[2])
                guide = (cx_, y + side * 0.06, cyl_z)
                MR = Mesh(1.0)
                MR.tube([pin0, guide], 0.06, 8)
                v.add(f"mainrod_{'l' if side > 0 else 'r'}", "rod", MR, rods_m, (0.0, 0.0, 0.0), wheel_radius=round(dr, 4),
                      crank=[round(cr[0], 4), 0.0, round(cr[2], 4)], motion="link",
                      axle=[round(ma, 4), round(y + side * 0.06, 4), round(dr, 4)],
                      guide=[round(guide[0], 4), round(guide[1], 4), round(guide[2], 4)])
                XH = Mesh(1.0)
                XH.box(cx_ - 0.18, cx_ + 0.18, y - 0.06, y + 0.06, cyl_z - 0.16, cyl_z + 0.16)
                XH.cylinder_x(y, cyl_z, cx_, cyl_x - cyl_r, 0.045, 10)      # the piston rod into the cylinder
                v.add(f"crosshead_{'l' if side > 0 else 'r'}", "rod", XH, steel, (0.0, 0.0, 0.0), wheel_radius=round(dr, 4),
                      crank=[round(cr[0], 4), 0.0, round(cr[2], 4)], motion="slide", gain=1.0,
                      axle=[round(ma, 4), round(y + side * 0.06, 4), round(dr, 4)],
                      guide=[round(guide[0], 4), round(guide[1], 4), round(guide[2], 4)])

    tender = steam_tender(spec, c)
    return v, tender


def steam_tender(spec, c):
    """The tender: tank and coal bunker on two trucks (or a long modern one on six-wheel trucks)."""
    axles = spec.get("tender_axles", 4)
    per = 3 if axles >= 12 or axles == 6 else 2
    trucks = max(2, axles // per)
    r = 36 * IN / 2
    L = spec.get("tender_ft", 50) * FT
    H = spec.get("tender_h_ft", 11.0) * FT
    W = 1.55
    water = spec.get("water_gal", 15000)
    coal = spec.get("coal_t", 20)
    t = Vehicle(spec["id"] + "_tender", spec["name"] + " tender", "tender", length=round(L, 3), width=3.1,
                height=round(H + 1.2, 3), wheel_radius=round(r, 4), truck_centres=round(L * 0.62, 3),
                mass=(spec.get("tender_t", 60) + water * 3.785 / 1000 * 0.9 + coal * 0.6) * 1000.0,
                water_gal=water, coal_t=coal, era=spec.get("era", ""), axles=axles)
    black = t.material("black", (0.025, 0.025, 0.025), rough=0.55, tex="grime")
    body = t.material("body", c.get("tender", c.get("cab", (0.03, 0.03, 0.03))), rough=0.45)
    trim = t.material("trim", c.get("trim", (0.62, 0.55, 0.36)), rough=0.45)
    coal_m = t.material("coal", (0.02, 0.02, 0.022), rough=0.9, tex="grime")
    tires = t.material("tires", (0.38, 0.37, 0.36), rough=0.35, metal=0.9, tex="grime", stock=False)
    lamp = t.material("lamp", (0.9, 0.9, 0.85), rough=0.1, tex=None, stock=False,
                      extra={"emissive.enable": True, "emissive.color": [1.0, 0.92, 0.75, 1.0], "emissive.intensity": 4.0})
    B, BD, T, C, LP = (Mesh(1.0) for _ in range(5))
    f, b = L / 2 - 0.3, -L / 2 + 0.3
    deck = r + 0.75
    B.box(b, f, -W, W, deck - 0.35, deck)                                 # the frame
    old = spec.get("old", False)
    bunk = f - L * 0.3
    if old:
        BD.box(b + 0.2, bunk, -W, W, deck, deck + H * 0.62)               # the tank (U-shaped round the bunker)
        for side in (-1, 1):
            y0, y1 = sorted((side * W, side * (W - 0.35)))
            BD.box(bunk, f - 0.3, y0, y1, deck, deck + H * 0.62)
            yf0, yf1 = sorted((side * (W - 0.05), side * (W + 0.15)))
            BD.box(bunk, f - 0.3, yf0, yf1, deck + H * 0.62, deck + H * 0.78)   # the flared coal boards
        C.box(bunk + 0.1, f - 0.4, -W + 0.3, W - 0.3, deck + H * 0.3, deck + H * 0.72)
    else:
        BD.box(b + 0.2, f - 0.2, -W, W, deck, deck + H)
        C.box(bunk, f - 0.4, -W + 0.12, W - 0.12, deck + H - 0.1, deck + H + 0.25)   # coal heaped in the bunker
        for k in range(6):
            x = bunk + (f - 0.4 - bunk) * (k + 0.5) / 6
            C.box(x - 0.3, x + 0.3, -W + 0.4, W - 0.4, deck + H + 0.25, deck + H + 0.25 + 0.25 * math.sin(math.pi * (k + 0.5) / 6))
        BD.box(f - 0.4, f - 0.2, -W, W, deck + H, deck + H + 0.6)          # the coal board at the front
    T.box(b + 0.2, f - 0.2, -W - 0.01, W + 0.01, deck + 0.35, deck + 0.42)   # the lettering band
    B.cylinder_z(b + 1.2, 0.0, deck + (H * 0.62 if old else H), deck + (H * 0.62 if old else H) + 0.15, 0.45, 20)   # water hatch
    B.cylinder_x(0.0, deck + 1.4, b - 0.05, b + 0.2, 0.18, 16)            # backup light
    LP.cylinder_x(0.0, deck + 1.4, b - 0.07, b - 0.05, 0.14, 16)
    for x, s in ((f + 0.3, 1), (b - 0.3, -1)):
        B.box(min(x, x + s * 0.45), max(x, x + s * 0.45), -0.10, 0.10, 0.82, 0.98)   # couplers
    for x in (f - 0.4, b + 0.4):                                          # steps at the corners
        for side in (-1, 1):
            y0, y1 = sorted((side * (W - 0.1), side * (W + 0.05)))
            B.box(x - 0.25, x + 0.25, y0, y1, 0.45, 0.5)
    for name, mesh, mat in (("frame", B, black), ("body", BD, body), ("trim", T, trim), ("coal", C, coal_m), ("lamps", LP, lamp)):
        t.add(name, "body", mesh, mat)
    tc = L * 0.62
    spacing = 2 * r + 0.25
    for k, tx in enumerate((tc / 2, -tc / 2)):
        name = "front" if k == 0 else "rear"
        TF = Mesh(1.0)
        n = per
        xs = [(i - (n - 1) / 2) * spacing for i in range(n)]
        for side in (-1, 1):
            y0, y1 = sorted((side * 0.95, side * 1.1))
            TF.box(xs[0] - 0.5, xs[-1] + 0.5, y0, y1, r - 0.15 - (r + 0.25), r + 0.2 - (r + 0.25))
        TF.box(-0.25, 0.25, -1.0, 1.0, r - 0.05 - (r + 0.25), r + 0.15 - (r + 0.25))
        t.add(name, "truck", TF, black, (tx, 0.0, r + 0.25))
        for i, ax in enumerate(xs):
            t.add(f"{name}_wheels{i}", "wheels", wheelset(r), tires, (tx + ax, 0.0, r), name, wheel_radius=round(r, 4))
    return t
