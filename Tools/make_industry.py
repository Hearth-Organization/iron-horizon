"""The line's first industries (Dec 4): our own plain designs, at real sizes.

- Granite quarry loadout (West yard track 2): a steel frame straddling the track carrying a surge bin, its chute
  coming down over the car's hatches (the train passes under at about 20 ft clear), a stockpile of crushed stone
  beside it (a cone ~150 ft across, ~45 ft high) and a crusher house with a conveyor up to the bin.
- Ready-mix concrete plant (Summit siding): a pit shed over the track (the hoppers empty through their bottom gates
  into the pit), a conveyor up to two aggregate silos, and the batch house.
- Dec 6, the economy's industries (Sim/Economy): a coal mine (tipple over the track, coal pile, headframe), a logging
  camp and a sawmill's log yard (a log loader crane beside the track and log decks), a sawmill (mill shed, lumber
  stacks, a teepee burner and a loading dock), a grain elevator (concrete bins, headhouse and its spout over the
  track), a power plant (boiler house, stack and coal pile, unloading through the pit shed) and a food plant (plant
  building and its silos, a dock for boxcars and reefers). The concrete plant ships precast from a dock too.
Built with the track running along x through the origin, rail top at z = 0; the game places them at the chute / pit.
Run from the repo root: python3 Tools/make_industry.py
"""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_world as mw  # noqa: E402


def cone(mesh, cx, cy, z0, r, h, segs=40):
    """a pile at its angle of repose (crushed stone ~40 deg: h/r ~ 0.84)"""
    top = (cx, cy, z0 + h)
    for k in range(segs):
        a0, a1 = 2 * math.pi * k / segs, 2 * math.pi * (k + 1) / segs
        p0 = (cx + r * math.cos(a0), cy + r * math.sin(a0), z0)
        p1 = (cx + r * math.cos(a1), cy + r * math.sin(a1), z0)
        mesh.quad(p0, p1, top, top)


def incline(mesh, x0, y0, z0, x1, y1, z1, w=1.2, t=0.9):
    """a conveyor gallery from one point up to another (a box swept along the line)"""
    dx, dy = x1 - x0, y1 - y0
    L = math.hypot(dx, dy)
    nx, ny = -dy / L * w / 2, dx / L * w / 2
    a = [(x0 + nx, y0 + ny), (x0 - nx, y0 - ny), (x1 - nx, y1 - ny), (x1 + nx, y1 + ny)]
    lo = [(p[0], p[1], z) for p, z in zip(a, (z0, z0, z1, z1))]
    hi = [(p[0], p[1], z + t) for p, z in zip(a, (z0, z0, z1, z1))]
    q = mesh.quad
    q(hi[0], hi[1], hi[2], hi[3]); q(lo[3], lo[2], lo[1], lo[0])
    q(lo[0], lo[3], hi[3], hi[0]); q(lo[2], lo[1], hi[1], hi[2])
    q(lo[1], lo[0], hi[0], hi[1]); q(lo[3], lo[2], hi[2], hi[3])
    # legs every ~12 m
    n = int(L // 12)
    for k in range(1, n + 1):
        t_ = k / (n + 1)
        x, y, z = x0 + dx * t_, y0 + dy * t_, z0 + (z1 - z0) * t_
        mesh.box(x - 0.15, x + 0.15, y - 0.15, y + 0.15, -0.5, z)


def quarry():
    steel, pile, house = mw.Mesh(1.0), mw.Mesh(4.0), mw.Mesh(2.0)
    # the loadout frame: the industry track is only 14 ft from the main, so the legs stand on the outer side only and
    # the deck reaches out over the track (cantilevered), clear of trains on the main
    for x in (-4.0, 4.0):
        for y in (3.0, 7.5):
            steel.box(x - 0.2, x + 0.2, y - 0.2, y + 0.2, -0.6, 14.0)
        steel.box(x - 0.15, x + 0.15, 3.0, 7.5, 6.0, 6.3)      # bracing
    steel.box(-4.4, 4.4, -2.0, 7.9, 13.8, 14.2)          # deck
    steel.box(-3.5, 3.5, -3.5, 3.5, 14.2, 20.0)          # surge bin
    steel.section(-3.5, 3.5, [(-3.5, 14.2), (-0.6, 10.0), (0.6, 10.0), (3.5, 14.2)][::-1])   # the bin's hopper bottom
    steel.box(-0.5, 0.5, -0.5, 0.5, 6.6, 10.0)           # the chute down to ~20 ft over the rail
    steel.box(-4.4, 4.4, -2.0, -1.7, 14.2, 15.3)         # railings
    steel.box(-4.4, 4.4, 7.5, 7.9, 14.2, 15.3)
    incline(steel, 0.0, 42.0, 1.0, 0.0, 4.0, 19.0)       # conveyor from the crusher up to the bin
    steel.save("Industry", "QuarryLoadout")
    cone(pile, 0.0, 70.0, -1.0, 24.0, 20.0)              # crushed stone, ~160 ft across, ~65 ft high
    pile.save("Industry", "QuarryPile")
    house.box(-8.0, 8.0, 36.0, 50.0, -0.5, 11.0)          # crusher house
    house.box(-8.5, 8.5, 35.5, 50.5, 11.0, 11.6)
    house.save("Industry", "QuarryHouse")


def plant():
    steel, conc = mw.Mesh(1.0), mw.Mesh(2.0)
    # the pit shed over the track (14 ft from the main): posts on the outer side, the roof reaching out over the track
    for x in (-6.0, 0.0, 6.0):
        for y in (3.0, 8.0):
            steel.box(x - 0.15, x + 0.15, y - 0.15, y + 0.15, -0.4, 6.5)
    steel.box(-6.4, 6.4, -2.0, 8.4, 6.5, 6.8)              # roof
    steel.box(-6.4, 6.4, 7.9, 8.1, 1.0, 6.5)               # back cladding
    incline(steel, 0.0, 4.0, -1.5, 0.0, 30.0, 22.0)        # conveyor from the pit up to the silos
    steel.save("Industry", "PlantShed")
    for x in (-4.5, 4.5):
        conc.cylinder_z(x, 34.0, -0.5, 24.0, 3.6, 28)      # aggregate silos, ~24 ft across, ~80 ft high
    conc.box(-9.0, 9.0, 40.0, 54.0, -0.5, 12.0)             # batch house
    conc.box(-3.0, 3.0, 40.0, 46.0, 12.0, 18.0)            # the mixer tower
    conc.save("Industry", "PlantSilos")


def gable(mesh, x0, x1, y0, y1, z0, walls, pitch=0.25):
    """a shed: walls to `walls` m, a gable roof along x"""
    mid = (y0 + y1) / 2
    ridge = walls + (y1 - y0) / 2 * pitch
    mesh.box(x0, x1, y0, y1, z0, walls)
    mesh.section(x0 - 0.5, x1 + 0.5, [(y0 - 0.6, walls - 0.15), (y0 - 0.6, walls + 0.05), (mid, ridge + 0.2),
                                      (y1 + 0.6, walls + 0.05), (y1 + 0.6, walls - 0.15), (mid, ridge)][::-1])


def coal_mine():
    tipple, house, head, pile = mw.Mesh(1.0), mw.Mesh(2.0), mw.Mesh(1.0), mw.Mesh(4.0)
    # the tipple: a steel bin house up on legs on the outer side, reaching out over the track with its chute
    for x in (-5.0, 5.0):
        for y in (3.2, 9.0):
            tipple.box(x - 0.22, x + 0.22, y - 0.22, y + 0.22, -0.6, 11.0)
        tipple.box(x - 0.15, x + 0.15, 3.2, 9.0, 5.5, 5.8)
    tipple.box(-0.5, 0.5, -0.5, 0.5, 6.6, 11.0)               # the chute
    tipple.box(-6.0, 6.0, -2.0, 9.6, 11.0, 21.0)              # the bin house
    tipple.section(-6.4, 6.4, [(-2.6, 20.8), (-2.6, 21.2), (3.8, 23.0), (10.2, 21.2), (10.2, 20.8)][::-1])
    incline(tipple, -10.0, 40.0, 1.0, 0.0, 9.6, 18.0)         # the belt up from the pile
    tipple.save("Industry", "CoalTipple")
    # the headframe over the shaft (stood on its own ground, 57 m out) and the hoist house (76 m out)
    for x in (-3.0, 3.0):
        for y in (54.0, 60.0):
            head.box(x - 0.3, x + 0.3, y - 0.3, y + 0.3, -0.5, 30.0)
        for z in (8.0, 16.0, 24.0):
            head.box(x - 0.2, x + 0.2, 54.0, 60.0, z, z + 0.3)
    for y in (54.0, 60.0):
        for z in (8.0, 16.0, 24.0):
            head.box(-3.0, 3.0, y - 0.2, y + 0.2, z, z + 0.3)
    head.box(-3.6, 3.6, 53.4, 60.6, 30.0, 31.0)
    head.cylinder_x(57.0, 32.5, -2.2, -1.8, 2.4)              # the sheave wheels
    head.cylinder_x(57.0, 32.5, 1.8, 2.2, 2.4)
    head.save("Industry", "MineHead")
    house.box(-9.0, 9.0, 68.0, 84.0, -0.5, 9.0)
    house.section(-9.5, 9.5, [(67.4, 8.8), (67.4, 9.2), (76.0, 11.5), (84.6, 9.2), (84.6, 8.8)][::-1])
    house.save("Industry", "MineHouse")
    cone(pile, -10.0, 40.0, -1.0, 22.0, 15.0)                 # run-of-mine coal (~38 deg)
    pile.save("Industry", "CoalPile")


def logs():
    loader, deck = mw.Mesh(1.0), mw.Mesh(1.5)
    # a log loader: a crane on a steel pedestal beside the track, its boom out over the cars
    loader.cylinder_z(0.0, 7.0, -0.5, 4.0, 1.2, 16)
    loader.box(-1.8, 1.8, 5.2, 8.8, 4.0, 6.5)                 # the turret and cab
    loader.box(-0.4, 0.4, -1.0, 7.0, 9.2, 9.8)                # the boom out over the track
    loader.box(-0.3, 0.3, 6.6, 7.4, 6.5, 9.8)
    loader.box(-0.15, 0.15, -1.0, -0.6, 6.4, 9.2)             # the grapple's cable
    loader.box(-0.9, 0.9, -1.4, -0.2, 5.8, 6.4)               # the grapple
    loader.save("Industry", "LogLoader")
    # log decks: 40-60 ft logs stacked in pyramids on the landing beyond
    for cx, n in ((-14.0, 6), (6.0, 7), (26.0, 5)):
        for row in range(n):
            for k in range(n - row):
                y = 14.0 + (k - (n - row - 1) / 2) * 0.62 + 4.0
                deck.cylinder_x(y, 0.31 + row * 0.54, cx - 8.0, cx + 8.0, 0.31, 10)
    deck.save("Industry", "LogDeck")


def sawmill():
    shed, wood, steel = mw.Mesh(2.0), mw.Mesh(1.2), mw.Mesh(1.0)
    gable(shed, -32.0, 32.0, 26.0, 46.0, -0.5, 9.0)           # the mill
    gable(shed, 32.0, 52.0, 30.0, 44.0, -0.5, 7.0)            # the planer shed
    shed.save("Industry", "MillShed")
    # lumber stacks (16 ft lifts with stickers between)
    for cx in (-24.0, -12.0, 0.0, 12.0):
        for cy in (54.0, 60.0):
            for lift in range(3):
                z = lift * 1.25
                wood.box(cx - 2.5, cx + 2.5, cy - 1.2, cy + 1.2, z + 0.1, z + 1.15)
                for sx in (-2.0, 0.0, 2.0):
                    wood.box(cx + sx - 0.05, cx + sx + 0.05, cy - 1.2, cy + 1.2, z, z + 0.1)
    wood.save("Industry", "LumberStacks")
    # the teepee burner (a wigwam burner): a steel cone with a screen cap
    cone(steel, 48.0, 62.0, -0.5, 8.0, 18.0, segs=32)
    steel.cylinder_z(48.0, 62.0, 16.5, 19.5, 1.6, 16)
    steel.save("Industry", "TeepeeBurner")


def dock():
    conc, steel = mw.Mesh(2.0), mw.Mesh(1.0)
    # a loading dock beside the industry track (boxcar floor height, 4 ft), and a canopy over it
    conc.box(-22.0, 22.0, 2.1, 10.0, -0.5, 1.15)
    conc.box(-22.0, 22.0, 10.0, 18.0, -0.5, 6.0)              # the warehouse behind it
    conc.save("Industry", "LoadingDock")
    for x in (-21.0, -7.0, 7.0, 21.0):
        steel.box(x - 0.12, x + 0.12, 9.6, 9.84, 1.15, 5.6)
    steel.box(-22.0, 22.0, 1.6, 10.0, 5.6, 5.8)               # the canopy, out to the cars' doors
    steel.save("Industry", "DockCanopy")


def elevator():
    conc, steel = mw.Mesh(2.0), mw.Mesh(1.0)
    # a country elevator: two rows of slip-formed concrete bins, a headhouse over them, a spout down to the cars
    for x in (-14.0, -5.0, 4.0, 13.0):
        for y in (18.0, 26.5):
            conc.cylinder_z(x, y, -0.5, 36.0, 4.4, 28)
    conc.box(-17.0, -9.0, 15.0, 30.0, 36.0, 48.0)             # the headhouse
    conc.box(-14.0, 18.0, 16.0, 29.0, 36.0, 38.5)             # the gallery over the bins
    conc.save("Industry", "GrainElevator")
    for x in (-4.0, 4.0):
        steel.box(x - 0.15, x + 0.15, 3.4, 3.7, -0.4, 6.4)
    steel.box(-4.4, 4.4, -1.6, 4.0, 6.4, 6.6)                 # the loading shelter's roof
    incline(steel, -13.0, 15.0, 44.0, 0.0, 1.0, 7.0, w=0.6, t=0.6)   # the loading spout
    steel.save("Industry", "GrainSpout")


def power_plant():
    brick, stack, pile = mw.Mesh(2.0), mw.Mesh(2.0), mw.Mesh(4.0)
    brick.box(-30.0, 30.0, 48.0, 80.0, -0.5, 34.0)           # the boiler house
    brick.box(-30.0, -6.0, 80.0, 104.0, -0.5, 16.0)          # the turbine hall
    brick.box(-6.0, 30.0, 80.0, 92.0, -0.5, 12.0)            # switchyard house
    brick.save("Industry", "BoilerHouse")
    stack.cylinder_z(18.0, 112.0, -0.5, 106.0, 5.0, 32)      # a 350 ft stack
    stack.cylinder_z(18.0, 112.0, 106.0, 108.0, 5.4, 32)
    stack.save("Industry", "PlantStack")
    cone(pile, -10.0, 28.0, -1.0, 18.0, 12.0)                # the coal pile, fed from the pit
    pile.save("Industry", "PowerCoalPile")


def food_plant():
    brick, conc = mw.Mesh(2.0), mw.Mesh(2.0)
    brick.box(-34.0, 34.0, 22.0, 56.0, -0.5, 14.0)           # the plant
    brick.box(-20.0, 4.0, 30.0, 46.0, 14.0, 22.0)            # the process floor above
    brick.save("Industry", "FoodBuilding")
    for x in (-16.0, -8.0, 0.0):
        conc.cylinder_z(x, 64.0, -0.5, 26.0, 3.6, 28)        # the grain silos it draws from
    conc.save("Industry", "FoodSilos")


def chute_stream():
    """the loadout's telescoping spout (Dec 7; research: hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-
    dust): a 7 ft square steel sleeve the game lowers to the car's rim while it loads (the coal heaps straight out of its
    mouth into the car, hardly any free fall) and lifts between trains. Its local z 0 is the mouth."""
    m = mw.Mesh(0.5)
    o, t, h = 1.07, 0.1, 3.6          # half its outside (7 ft square), wall, height
    m.box(-o, o, -o, -o + t, 0.0, h)
    m.box(-o, o, o - t, o, 0.0, h)
    m.box(-o, -o + t, -o, o, 0.0, h)
    m.box(o - t, o, -o, o, 0.0, h)
    for z in (0.0, 1.2, 2.4):          # stiffening bands
        m.box(-o - 0.06, o + 0.06, -o - 0.06, o + 0.06, z, z + 0.14)
    m.box(-o - 0.25, o + 0.25, -o - 0.25, o + 0.25, h - 0.12, h)   # the flange it slides in
    m.save("Industry", "ChuteStream")


def materials():
    mw.material("IndustrySteel", "metal_basecolor.png", (0.74, 0.72, 0.66), rough=0.55, metal=0.45, normal="metal_normal.png")   # weathered galvanised steel
    mw.material("IndustryConcrete", "concrete_basecolor.png", (0.78, 0.76, 0.72), rough=0.9)
    g = "Scanned/gravel_stones/gravel_stones"
    def scanned(name, tex, color, rough=0.9, metal=0.0, tile=1.0):
        t = f"Scanned/{tex}/{tex}"
        mw.material(name, f"{t}_diff.png", color, rough=rough, metal=metal, normal=f"{t}_nor.png", tile=tile,
                    extra={"roughness.textureMap": f"../Textures/{t}_rough.png"})
    scanned("IndustrySiding", "corrugated_iron_02", (0.78, 0.76, 0.72), rough=0.6, metal=0.5)
    scanned("IndustryBrick", "large_red_bricks", (0.92, 0.86, 0.82), tile=0.5)
    scanned("SiloConcrete", "concrete_wall_004", (0.9, 0.88, 0.84))
    scanned("LogBark", "pine_bark", (0.9, 0.86, 0.8), tile=0.5)
    scanned("LumberWood", "brown_planks_05", (1.0, 0.86, 0.66), rough=0.85)
    scanned("CoalPile", "gravel_stones", (0.11, 0.105, 0.10), rough=0.55, tile=0.25)
    scanned("OrePile", "gravel_stones", (0.45, 0.24, 0.16), rough=0.8, tile=0.25)   # iron ore, red-brown
    mw.material("QuarryStone", f"{g}_diff.png", (0.85, 0.83, 0.8), rough=1.0, normal=f"{g}_nor.png", tile=0.25,
                extra={"roughness.textureMap": f"../Textures/{g}_rough.png"})


if __name__ == "__main__":
    quarry()
    plant()
    coal_mine()
    logs()
    sawmill()
    dock()
    elevator()
    power_plant()
    food_plant()
    chute_stream()
    materials()
