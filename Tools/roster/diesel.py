"""Diesel locomotives for the roster, built part by part like the real thing (Dec 4, the owner: "make them look almost
like real life"). Our own designs in the classes US railroads run, with every part a real one has: trucks with side
frames, springs, roller-bearing caps and brake cylinders; wheels with tread and flange; a deep frame with diamond-
tread walkways, pilots, plows, couplers, air hoses and MU cables; steps, grab irons and handrails with stanchions; a
fuel tank with its sight glasses and air reservoirs; the cab with windshields, wipers, sun visors, doors and number
boards; the hood with its doors, hinges and latches, engine air intakes, exhaust stacks, dynamic brake grids and fans,
radiators with their wings and fans, horns, bell, antennas, headlights and ditch lights.

Every road switcher is one function, road_switcher(spec), and a spec says which kind: 4 or 6 axles, standard or wide
(safety) cab, hood heights, where the radiators and dynamic brake are, the era's details.
"""
import math

from kit import FT, IN, Mesh, Vehicle

GAUGE_Y = 0.7175          # half the gauge, tread centres about there
WHEEL_W = 0.14


def wheelset(r, y_inner=0.678):
    """Two wheels and their axle: a real wheel's section (tread, flange, plate, hub), round the axle at (0, 0)."""
    m = Mesh(0.5)
    for side in (-1, 1):
        a, b = y_inner, y_inner + WHEEL_W
        prof = [(0.11, a - 0.02), (0.17, a - 0.02), (0.20, a + 0.01), (r - 0.07, a + 0.03), (r + 0.028, a), (r + 0.029, a + 0.012),
                (r + 0.012, a + 0.026), (r, a + 0.035), (r - 0.004, b), (r - 0.05, b), (r - 0.06, b - 0.035),
                (0.22, b - 0.04), (0.17, b + 0.01), (0.11, b + 0.01)]
        if side < 0:
            prof = [(rr, -y) for rr, y in reversed(prof)]
        m.revolve_y(prof, 0.0, 0.0, 40)
    m.revolve_y([(0.0, -0.95), (0.085, -0.95), (0.085, -0.75), (0.105, -0.70), (0.105, 0.70), (0.085, 0.75),
                 (0.085, 0.95), (0.0, 0.95)], 0.0, 0.0, 20)                              # the axle and its journals
    return m


def truck(axles, spacing, r, frame_mat, detail):
    """A diesel truck around its pivot (x = 0, z at the pivot height `pz`): two side frames outside the wheels, joined
    by the bolster; a journal with its roller-bearing cap at every axle end, coil springs over them, a brake cylinder and
    shoes at each wheel, sand pipes in front of the lead wheels."""
    pz = r + 0.28
    m = Mesh(0.5)
    xs = [(i - (axles - 1) / 2) * spacing for i in range(axles)]
    span = xs[-1] - xs[0]
    for side in (-1, 1):
        y = side * 1.02
        yo = y + side * 0.07
        lo, hi = sorted((y - 0.08, y + 0.08))
        # the side frame: top chord, arched bottom between the axles, pedestals round each journal
        m.box(xs[0] - 0.55, xs[-1] + 0.55, lo, hi, r + 0.08 - pz, r + 0.30 - pz)
        for xa, xb in zip(xs, xs[1:]):
            mid = (xa + xb) / 2
            m.box(mid - 0.35, mid + 0.35, lo, hi, r - 0.20 - pz, r + 0.08 - pz)
        for x in xs:
            m.box(x - 0.26, x - 0.18, lo, hi, -0.02 - pz + r * 0.35, r + 0.10 - pz)       # pedestal legs
            m.box(x + 0.18, x + 0.26, lo, hi, -0.02 - pz + r * 0.35, r + 0.10 - pz)
            for dx in (-0.12, 0.12):                                                  # spring nest over the journal
                for k in range(5):
                    z0 = r + 0.10 - pz + 0.04 * k
                    m.revolve_z([(0.075, z0), (0.08, z0 + 0.02), (0.075, z0 + 0.04)], x + dx, yo - side * 0.07, 14)
            if detail:
                lo2, hi2 = sorted((side * 0.86, side * 0.95))
                m.box(x + 0.30, x + 0.40, lo2, hi2, -0.35 - pz + r, 0.05 - pz + r)    # brake shoe hanger and shoe
                m.cylinder_y(x + 0.42, 0.25 - pz + r, min(y, y + side * 0.22), max(y, y + side * 0.22), 0.09, 14)
        # the bearing caps out on the frame face, each with its bolt ring
        for x in xs:
            yy = side * 1.12
            m.cylinder_y(x, r - pz, min(yy, yy + side * 0.06), max(yy, yy + side * 0.06), 0.11, 18)
            m.cylinder_y(x, r - pz, min(yy, yy + side * 0.09), max(yy, yy + side * 0.09), 0.05, 10)
        if detail:   # sand pipe to the front of the lead wheel
            m.tube([(xs[-1] + 0.55, y, r + 0.2 - pz), (xs[-1] + 0.62, side * 0.72, 0.05 - pz)], 0.012, 6)
    # the bolster across the middle, and the traction motors' backs between the wheels
    m.box(-0.35, 0.35, -1.0, 1.0, r - 0.05 - pz, r + 0.22 - pz)
    for xa, xb in zip(xs, xs[1:]):
        m.cylinder_y((xa + xb) / 2, r * 0.7 - pz, -0.55, 0.55, 0.36, 20)
    return m, pz, xs, span


def road_switcher(spec):
    """A hood unit (road switcher) to `spec`; returns the Vehicle."""
    L = spec["length_ft"] * FT                 # over the couplers
    W = spec.get("width_ft", 10.25) * FT / 2
    axles = spec["axles"]
    r = spec.get("wheel_in", 40 if axles == 4 else 42) * IN / 2
    deck = spec.get("deck", 1.62)
    tc = spec["truck_centres_ft"] * FT
    wide = spec.get("cab", "wide") == "wide"
    v = Vehicle(spec["id"], spec["name"], "engine", engine_type="electric" if spec.get("electric") else "diesel", length=round(L, 3), width=round(2 * W, 3),
                height=round(spec.get("height_ft", 15.4) * FT, 3), wheel_radius=round(r, 4), truck_centres=round(tc, 3),
                mass=spec["mass_t"] * 1000.0, max_power=spec["hp"] * 745.7, max_force=spec["te_lbf"] * 4.448,
                era=spec.get("era", ""), axles=axles)
    c = spec["colors"]
    paint = v.material("paint", c["body"], rough=0.42)
    paint2 = v.material("paint2", c["stripe"], rough=0.42)
    black = v.material("black", (0.035, 0.035, 0.035), rough=0.65, tex="grime")
    frame = v.material("frame", c.get("frame", (0.04, 0.04, 0.04)), rough=0.6)
    steel = v.material("steel", (0.30, 0.29, 0.28), rough=0.45, metal=0.9, tex="grime", stock=False)
    wheelmat = v.material("wheels", (0.22, 0.20, 0.19), rough=0.5, metal=0.85, tex="grime", stock=False)
    grillem = v.material("grille", (0.05, 0.05, 0.05), rough=0.55, metal=0.5, tex="grime")
    yellow = v.material("safety", (0.85, 0.65, 0.05), rough=0.5)
    glass = v.material("glass", (0.02, 0.025, 0.03), rough=0.04, tex=None, stock=False,
                       extra={"opacity.mode": "Blended", "opacity.factor": 0.25, "opacity.alphaSource": "None",
                              "opacity.alphaAffectsSpecular": 1.0, "general.doubleSided": True})
    lamp = v.material("lamp", (0.9, 0.9, 0.85), rough=0.1, tex=None, stock=False,
                      extra={"emissive.enable": True, "emissive.color": [1.0, 0.95, 0.85, 1.0], "emissive.intensity": 6.0})
    rubber = v.material("rubber", (0.02, 0.02, 0.02), rough=0.8, tex=None, stock=False)

    front, back = L / 2, -L / 2
    P, S, B, F, ST, G, Y, GL, LP, R = (Mesh(1.0) for _ in range(10))
    end_f, end_b = front - 0.42, back + 0.42     # the frame's ends (the couplers stick out past them)

    # ---- the frame: deep side sills, walkway, end plates, pilots, plow
    F.box(end_b, end_f, -W, W, deck - 0.36, deck - 0.02)
    B.box(end_b, end_f, -W + 0.02, W - 0.02, deck - 0.02, deck)                  # the walkway plate (tread)
    for x0, x1, s in ((end_f - 0.06, end_f, 1), (end_b, end_b + 0.06, -1)):
        F.box(x0, x1, -W, W, 0.72, deck)                                          # end plate / pilot face
        Y.box(x1 if s > 0 else x0 - 0.004, x1 + 0.004 if s > 0 else x0, -W, W, 0.72, 0.80)    # yellow edge
    if spec.get("plow", True):
        # a V plow: two plates meeting at a point out front, raked back from the rail to the pilot's foot
        for y0, y1, tip0, tip1 in ((-W + 0.15, 0.0, 0.0, 0.32), (0.0, W - 0.15, 0.32, 0.0)):
            steps = 6
            for k in range(steps):
                ya, yb = y0 + (y1 - y0) * k / steps, y0 + (y1 - y0) * (k + 1) / steps
                ta = tip0 + (tip1 - tip0) * k / steps
                tb = tip0 + (tip1 - tip0) * (k + 1) / steps
                t = (ta + tb) / 2
                B.section_y(ya, yb, [(end_f, 0.16), (end_f + 0.04 + t, 0.16), (end_f + 0.02 + t * 0.2, 0.74), (end_f, 0.74)])
    # couplers: shank, knuckle and the cut levers across the ends; air hoses with glad hands; MU receptacles
    for x, s in ((front - 0.42, 1), (back + 0.42, -1)):
        B.box(min(x, x + s * 0.45), max(x, x + s * 0.45), -0.10, 0.10, 0.82, 0.98)
        B.box(min(x + s * 0.40, x + s * 0.62), max(x + s * 0.40, x + s * 0.62), -0.16, 0.18, 0.78, 1.02)
        B.box(min(x + s * 0.60, x + s * 0.66), max(x + s * 0.60, x + s * 0.66), 0.05, 0.20, 0.80, 1.00)
        ST.tube([(x + s * 0.05, -W + 0.2, 1.25), (x + s * 0.08, 0.15, 1.25), (x + s * 0.08, 0.15, 1.05)], 0.013, 6)
        for y in (-0.45, 0.45, -0.75, 0.75):
            R.tube([(x, y, 1.05), (x + s * 0.12, y, 0.85), (x + s * 0.18, y * 0.9, 0.62)], 0.022, 8)   # air hoses
            B.box(min(x + s * 0.16, x + s * 0.21), max(x + s * 0.16, x + s * 0.21), y * 0.9 - 0.04, y * 0.9 + 0.04, 0.56, 0.62)
        for y in (-1.15, 1.15):
            B.box(min(x, x + s * 0.12), max(x, x + s * 0.12), y - 0.10, y + 0.10, 1.25, 1.42)  # MU receptacles
    # steps: two treads in a yellow-edged stirrup at each corner, and the grab irons beside them
    for xc, s in ((end_f - 0.95, 1), (end_b + 0.95, -1)):
        for side in (-1, 1):
            ys = side * W
            lo, hi = sorted((ys, ys - side * 0.30))
            for side_x in (xc - 0.45, xc + 0.45):
                F.box(side_x - 0.025, side_x + 0.025, lo, hi, 0.28, deck - 0.36)
            for z in (0.32, 0.74):
                B.box(xc - 0.45, xc + 0.45, lo, hi, z, z + 0.035)
                Y.box(xc - 0.45, xc + 0.45, (hi if side > 0 else lo) - 0.006, (hi if side > 0 else lo) + 0.006, z, z + 0.035)
            Y.tube([(xc - 0.5, ys + side * 0.03, 0.40), (xc - 0.5, ys + side * 0.03, 1.45)], 0.016, 6)
            Y.tube([(xc + 0.5, ys + side * 0.03, 0.40), (xc + 0.5, ys + side * 0.03, 1.45)], 0.016, 6)

    # ---- trucks and the fuel tank
    tm, pz, xs, span = truck(axles // 2, spec.get("axle_spacing_ft", 6.83 if axles == 6 else 9.0) * FT, r, frame, True)
    ws = wheelset(r)                       # one mesh for every wheelset, so they share one bake
    for name, x in (("truck_front", tc / 2), ("truck_rear", -tc / 2)):
        v.add(name, "truck", tm, frame, (x, 0.0, pz))
        for i, ax in enumerate(xs):
            v.add(f"{name}_wheels{i}", "wheels", ws, wheelmat, (x + ax, 0.0, r), name, wheel_radius=round(r, 4))
    gal = spec.get("fuel_gal", 5000)
    tank_len = min(tc - span - 2 * r - 0.7, gal * 0.003785 / (2.4 * 1.0))
    tl = tank_len / 2
    tank = [(-1.30, deck - 0.95), (-1.25, deck - 1.12), (-1.05, deck - 1.25), (1.05, deck - 1.25), (1.25, deck - 1.12),
            (1.30, deck - 0.95), (1.30, deck - 0.36), (-1.30, deck - 0.36)]
    F.section(-tl, tl, tank)
    for side in (-1, 1):
        y = side * 1.305
        for x in (-tl * 0.5, tl * 0.5):
            ST.cylinder_y(x, deck - 0.70, min(y, y + side * 0.04), max(y, y + side * 0.04), 0.07, 16)   # sight glass
            GL.cylinder_y(x, deck - 0.70, min(y, y + side * 0.045), max(y, y + side * 0.045), 0.05, 16)
        F.cylinder_y(tl * 0.8, deck - 0.55, min(y, y + side * 0.08), max(y, y + side * 0.08), 0.09, 14)    # filler
    for x in (-tl - 0.45, tl + 0.45):                                              # main reservoirs under the frame
        F.cylinder_x(0.55, deck - 0.62, x - 0.40, x + 0.40, 0.20, 18)
        F.cylinder_x(-0.55, deck - 0.62, x - 0.40, x + 0.40, 0.20, 18)

    # ---- the cab
    nose_len = spec.get("nose_ft", 9.0 if wide else 6.5) * FT
    cab_len = spec.get("cab_ft", 11.5) * FT
    cab1 = end_f - nose_len
    cab0 = cab1 - cab_len
    cw = W - 0.03                                         # the cab is full width
    croof = spec.get("cab_roof", 4.55)
    P.box(cab0, cab1, -cw, cw, deck, croof - 0.18)
    roof = [(-cw, croof - 0.18), (cw, croof - 0.18), (cw - 0.12, croof - 0.06), (cw - 0.45, croof), (-cw + 0.45, croof),
            (-cw + 0.12, croof - 0.06)]
    P.section(cab0, cab1 + 0.04, roof)
    # cab doors at the back corners, and side windows with their sliding sashes and rain gutters
    for side in (-1, 1):
        y = side * cw
        P.panel_door(cab0 + 0.10, cab0 + 0.85, deck + 0.10, croof - 0.35, y, side)
        GL.box(cab0 + 0.25, cab0 + 0.70, min(y, y + side * 0.01), max(y, y + side * 0.01), 3.45, 4.05)
        GL.box(cab0 + 1.05, cab1 - 0.35, min(y, y + side * 0.01), max(y, y + side * 0.01), 3.25, 4.05)
        B.box(cab0 + 1.0, cab1 - 0.30, min(y, y + side * 0.02), max(y, y + side * 0.02), 4.05, 4.09)
        B.box(cab0 + 1.0, cab1 - 0.30, min(y, y + side * 0.02), max(y, y + side * 0.02), 3.21, 3.25)
        B.box((cab0 + cab1) / 2 + 0.25, (cab0 + cab1) / 2 + 0.29, min(y, y + side * 0.02), max(y, y + side * 0.02), 3.25, 4.05)
        B.box(cab0 + 0.9, cab1 - 0.25, min(y, y + side * 0.06), max(y, y + side * 0.06), croof - 0.24, croof - 0.21)  # gutter
        Y.tube([(cab0 + 0.92, y + side * 0.05, deck + 0.4), (cab0 + 0.92, y + side * 0.05, croof - 0.5)], 0.016, 6)  # grab
    if wide:
        # the safety cab's nose: a full-width crash-post nose with its sloped top, the windshields above it
        nose_top = spec.get("nose_top", 3.05)
        prof = [(cab1, deck), (end_f - 0.35, deck), (end_f - 0.35, nose_top - 0.45), (end_f - 1.25, nose_top),
                (cab1, nose_top + 0.10)]
        P.section_y(-cw + 0.06, cw - 0.06, prof)
        # the windshield wall leaning back a little, two panes, a centre post, wipers, sun visors
        ws = [(cab1, nose_top + 0.10), (cab1 + 0.05, nose_top + 0.10), (cab1 - 0.06, croof - 0.18), (cab1 - 0.10, croof - 0.18)]
        P.section_y(-cw, cw, ws)
        for y0, y1 in ((-cw + 0.12, -0.08), (0.08, cw - 0.12)):
            GL.box(cab1 - 0.02, cab1 + 0.04, y0, y1, nose_top + 0.25, croof - 0.32)
            B.tube([((cab1 + 0.05), (y0 + y1) / 2, nose_top + 0.30), (cab1 + 0.02, (y0 + y1) / 2 + 0.35, croof - 0.45)], 0.008, 4)
            B.box(cab1 + 0.04, cab1 + 0.20, y0, y1, croof - 0.30, croof - 0.27)
        # headlights low on the nose, number boards up on the cab front, the nose door
        for y in (-0.30, 0.30):
            B.cylinder_x(y, nose_top - 0.62, end_f - 0.37, end_f - 0.30, 0.11, 18)
            LP.cylinder_x(y, nose_top - 0.62, end_f - 0.31, end_f - 0.29, 0.085, 18)
        for y in (-cw + 0.25, cw - 0.55):
            LP.box(cab1 + 0.03, cab1 + 0.06, y, y + 0.30, croof - 0.26, croof - 0.12)
    else:
        # a standard cab: the short hood in front of it, narrower than the cab, with its headlight and number boards
        sh = [(-1.05, deck), (1.05, deck), (1.05, 3.05), (0.95, 3.18), (-0.95, 3.18), (-1.05, 3.05)]
        P.section(cab1, end_f - 0.35, sh)
        for y0, y1 in ((-cw + 0.15, -0.10), (0.10, cw - 0.15)):
            GL.box(cab1 - 0.01, cab1 + 0.03, y0, y1, 3.40, croof - 0.35)
        B.cylinder_x(0.0, 2.85, end_f - 0.37, end_f - 0.30, 0.12, 18)
        LP.cylinder_x(0.0, 2.85, end_f - 0.31, end_f - 0.29, 0.09, 18)
        for y in (-0.75, 0.45):
            LP.box(end_f - 0.36, end_f - 0.33, y, y + 0.30, 2.95, 3.10)
    # ditch lights on the pilot posts
    if spec.get("ditch_lights", True):
        for y in (-W + 0.35, W - 0.35):
            Y.box(end_f - 0.10, end_f + 0.02, y - 0.03, y + 0.03, deck, deck + 0.55)
            B.cylinder_x(y, deck + 0.60, end_f - 0.06, end_f + 0.06, 0.08, 14)
            LP.cylinder_x(y, deck + 0.60, end_f + 0.05, end_f + 0.07, 0.06, 14)
    # the cab roof: air conditioner, horn, bell, antennas
    P.box(cab0 + 0.6, cab0 + 1.5, -0.55, 0.55, croof, croof + 0.18)
    G.grille_side(cab0 + 0.7, cab0 + 1.4, croof + 0.02, croof + 0.16, 0.55, 1, horizontal=False)
    hx = cab0 + 2.0
    for k, (dx, dy, ln) in enumerate(((0.0, -0.25, 0.32), (0.12, -0.10, 0.40), (0.0, 0.05, 0.28), (0.12, 0.20, 0.45),
                                      (0.0, 0.35, 0.36))):
        a = 1 if k % 2 else -1
        ST.revolve_x([(0.0, hx + dx), (0.03, hx + dx), (0.035, hx + dx + a * ln * 0.7), (0.07, hx + dx + a * ln),
                      (0.0, hx + dx + a * ln)] if a > 0 else
                     [(0.0, hx + dx + a * ln), (0.07, hx + dx + a * ln), (0.035, hx + dx + a * ln * 0.7), (0.03, hx + dx),
                      (0.0, hx + dx)], dy, croof + 0.22, 14)
    ST.box(hx - 0.25, hx + 0.25, -0.35, 0.45, croof, croof + 0.18)
    for x in (cab0 + 0.3, cab1 - 0.5):
        B.tube([(x, cw - 0.3, croof), (x, cw - 0.3, croof + 0.45)], 0.01, 6)
        B.box(x - 0.08, x + 0.08, cw - 0.38, cw - 0.22, croof + 0.45, croof + 0.48)

    # ---- the long hood: doors all along, intakes, the dynamic brake, the radiators at the back
    hw = spec.get("hood_half", 1.30)
    htop = spec.get("hood_top", 4.30)
    h0, h1 = end_b + spec.get("rear_deck", 0.55), cab0
    hood = [(-hw, deck), (hw, deck), (hw, htop - 0.12), (hw - 0.10, htop), (-hw + 0.10, htop), (-hw, htop - 0.12)]
    rad_len = spec.get("radiator_ft", 16.0) * FT
    rad0 = h0
    rad1 = h0 + rad_len
    flared = spec.get("flared", wide)
    P.section(rad1 if flared else h0, h1, hood)
    for side in (-1, 1):
        y = side * hw
        # doors in a row along the engine room, between the radiators and the cab (2.2 ft wide, near full height)
        x = rad1 + 0.15
        while x + 0.62 < h1 - 0.15:
            P.panel_door(x, x + 0.62, deck + 0.15, htop - 0.22, y, side)
            x += 0.68
        # the engine air intake behind the cab (inertial filter grilles)
        G.grille_side(h1 - 2.4, h1 - 0.3, htop - 0.95, htop - 0.30, y, side)
        # a road stripe down the hood and cab
        S.box(rad0, h1, min(y, y + side * 0.003), max(y, y + side * 0.003), deck + 0.55, deck + 0.80)
        S.box(cab0, cab1, min(side * cw, side * cw + side * 0.003), max(side * cw, side * cw + side * 0.003), deck + 0.55,
              deck + 0.80)
        # handrail along the walkway, with stanchions every few feet
        yr = side * (W - 0.06)
        pts = [(end_b + 0.15, yr, deck + 1.0), (h1 - 0.1, yr, deck + 1.0)]
        stan = [((xx, yr, deck + 1.0), (xx, yr, deck)) for xx in [end_b + 0.15 + k * 1.5 for k in range(int((h1 - end_b) / 1.5) + 1)]]
        Y.handrail(pts, stan)
    if flared:
        # the radiator section: wider than the hood, flared out at the top, with its cores showing through grilles
        rw = W - 0.10
        rad = [(-hw, deck), (hw, deck), (hw, htop - 0.95), (rw, htop - 0.55), (rw, htop), (-rw, htop), (-rw, htop - 0.55),
               (-hw, htop - 0.95)]
        P.section(rad0, rad1, rad)
        for side in (-1, 1):
            G.grille_side(rad0 + 0.25, rad1 - 0.25, htop - 0.52, htop - 0.05, side * rw, side, horizontal=False)
        top_w = rw
    else:
        for side in (-1, 1):
            G.grille_side(rad0 + 0.25, rad1 - 0.25, htop - 1.0, htop - 0.2, side * hw, side, horizontal=True)
        top_w = hw
    fans = spec.get("radiator_fans", 3)
    for k in range(fans):
        x = rad0 + rad_len * (k + 0.5) / fans
        G.fan_top(x, 0.0, htop, min(0.62, top_w - 0.15))
    # dynamic brake: grids in a hatch just behind the cab (modern) or mid-hood (older), with its fans
    if spec.get("dynamic", True):
        d0 = h1 - spec.get("dynamic_ft", 10.0) * FT if spec.get("dynamic_at", "cab") == "cab" else (rad1 + h1) / 2 - 1.5
        d1 = d0 + spec.get("dynamic_ft", 10.0) * FT
        P.box(d0, d1, -hw + 0.06, hw - 0.06, htop, htop + 0.22)
        for side in (-1, 1):
            G.grille_side(d0 + 0.15, d1 - 0.15, htop + 0.02, htop + 0.20, side * (hw - 0.06), side, horizontal=False, depth=0.02)
        for k in range(spec.get("dynamic_fans", 2)):
            G.fan_top(d0 + (d1 - d0) * (k + 0.5) / spec.get("dynamic_fans", 2), 0.0, htop + 0.22, 0.42)
    if spec.get("electric"):
        # an electric (Dec 5, the owner: "40 electrics"): pantographs on the hood roof for the overhead wire, their
        # insulators and the roof bus bar between them, the transformer's cooling louvres; no exhaust stacks
        for px in (h0 + 2.2, h1 - 2.2):
            ST.box(px - 0.9, px + 0.9, -0.62, 0.62, htop, htop + 0.12)               # base frame
            for y in (-0.5, 0.5):
                for x in (px - 0.75, px + 0.75):
                    ST.cylinder_z(x, y, htop + 0.12, htop + 0.32, 0.06, 10)        # insulators
            B.tube([(px - 0.7, 0.0, htop + 0.34), (px + 0.1, 0.0, htop + 1.25), (px - 0.5, 0.0, htop + 1.95)], 0.035, 6)
            B.tube([(px + 0.7, 0.0, htop + 0.34), (px - 0.1, 0.0, htop + 1.25), (px + 0.5, 0.0, htop + 1.95)], 0.025, 6)
            B.box(px - 0.06, px + 0.06, -0.85, 0.85, htop + 1.95, htop + 2.0)       # the pan head
            B.box(px - 0.04, px + 0.04, -0.95, 0.95, htop + 1.92, htop + 1.96)
        ST.tube([(h0 + 2.2, 0.0, htop + 0.36), (h1 - 2.2, 0.0, htop + 0.36)], 0.025, 6)   # roof bus bar
        for side in (-1, 1):
            G.grille_side(h0 + 0.6, h0 + 3.0, htop - 1.0, htop - 0.3, side * hw, side, horizontal=True)
    # exhaust stacks and the engine's roof hatches
    for k in range(0 if spec.get("electric") else spec.get("stacks", 1)):
        sx = (rad1 + h1) / 2 + (k - (spec.get("stacks", 1) - 1) / 2) * 0.8
        B.box(sx - 0.22, sx + 0.22, -0.30, 0.30, htop, htop + 0.12)
        B.box(sx - 0.10, sx + 0.10, -0.22, 0.22, htop + 0.12, htop + 0.20)
    for x0 in (rad1 + 0.5, (rad1 + h1) / 2 + 1.0):
        P.box(x0, x0 + 1.4, -hw + 0.12, hw - 0.12, htop, htop + 0.035)
    # the rear: hood end with headlight, number boards, a ladder of grab irons up the end
    B.cylinder_x(0.0, htop - 0.45, h0 - 0.08, h0, 0.12, 18)
    LP.cylinder_x(0.0, htop - 0.45, h0 - 0.10, h0 - 0.08, 0.09, 18)
    for y in (-0.95, 0.65):
        LP.box(h0 - 0.03, h0, y, y + 0.30, htop - 0.30, htop - 0.15)
    for k in range(4):
        Y.tube([(h0 - 0.06, -0.25, deck + 0.4 + 0.35 * k), (h0 - 0.12, -0.25, deck + 0.4 + 0.35 * k),
                (h0 - 0.12, 0.25, deck + 0.4 + 0.35 * k), (h0 - 0.06, 0.25, deck + 0.4 + 0.35 * k)], 0.014, 6)
    # sand fillers near each end
    for x in (end_f - 0.5, end_b + 0.4):
        for y in (-W + 0.25, W - 0.25):
            B.cylinder_z(x, y, deck, deck + 0.12, 0.06, 12)

    for name, mesh, mat in (("body", P, paint), ("stripe", S, paint2), ("black", B, black), ("frame", F, frame),
                            ("steel", ST, steel), ("grille", G, grillem), ("safety", Y, yellow), ("glass", GL, glass),
                            ("lamps", LP, lamp), ("rubber", R, rubber)):
        v.add(name, "body", mesh, mat)
    return v
