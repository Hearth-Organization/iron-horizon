"""The line's first industries (Dec 4): our own plain designs, at real sizes.

- Granite quarry loadout (West yard track 2): a steel frame straddling the track carrying a surge bin, its chute
  coming down over the car's hatches (the train passes under at about 20 ft clear), a stockpile of crushed stone
  beside it (a cone ~150 ft across, ~45 ft high) and a crusher house with a conveyor up to the bin.
- Ready-mix concrete plant (Summit siding): a pit shed over the track (the hoppers empty through their bottom gates
  into the pit), a conveyor up to two aggregate silos, and the batch house.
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


def materials():
    mw.material("IndustrySteel", "metal_basecolor.png", (0.74, 0.72, 0.66), rough=0.55, metal=0.45, normal="metal_normal.png")   # weathered galvanised steel
    mw.material("IndustryConcrete", "concrete_basecolor.png", (0.78, 0.76, 0.72), rough=0.9)
    g = "Scanned/gravel_stones/gravel_stones"
    mw.material("QuarryStone", f"{g}_diff.png", (0.85, 0.83, 0.8), rough=1.0, normal=f"{g}_nor.png", tile=0.25,
                extra={"roughness.textureMap": f"../Textures/{g}_rough.png"})


if __name__ == "__main__":
    quarry()
    plant()
    materials()
