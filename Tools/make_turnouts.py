"""Turnouts, bumping posts and derails (Dec 4, the owner: "do everything else that can be placed in trainz 22"; track
plan step 2). Our own plain designs of the parts every US turnout has, built to the geometry in
Gem/Source/Sim/Turnout.cpp (a No. N lead curve, the frog angle, a reverse curve to parallel).

  Turnouts/TurnoutTies<N><L|R>   long switch ties under both routes, from the points to where the tracks part
  Turnouts/TurnoutSteel<N><L|R>  switch points, switch rods, the frog, the two guard rails
  Turnouts/SwitchStand           a hand-throw switch stand with its lever (placed beside the points)
  Turnouts/SwitchTarget          its target, a red disc: turned face-on when the switch is lined for the siding
  Turnouts/BumperSteel, Turnouts/BumperBlock   a welded-rail bumping post and its timber headblock
  Turnouts/Derail, Turnouts/DerailSignPost, Turnouts/DerailSign   a hinged derail on one rail, its yellow sign
Coordinates as the track panels (x along the straight route from the points, y left, z up, z = 0 the rail top);
L: the siding leaves to the left, R: to the right. Built for 136 lb rail (7 5/16 in), our main line's.

Run from the repo root: python3 Tools/make_turnouts.py
"""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_world as mw  # noqa: E402

IN = 0.0254
RAIL_H = 7.3125 * IN
HALF = (1.435 + 0.074) / 2          # rail centre from the track centre
SIDING_OFFSET = 4.27                # 14 ft centres
NUMBERS = (6, 8, 10, 12, 15, 20, 24)


def diverge(number, offset):
    """(r, theta, straight) as DivergeFor in Turnout.cpp."""
    frog = 2.0 * math.atan(1.0 / (2.0 * number))
    gauge = 56.5 / 12.0
    lead_r_ft = gauge / (1.0 - math.cos(frog)) + gauge / 2.0
    r = lead_r_ft * 0.3048
    theta = frog
    bends = 2.0 * r * (1.0 - math.cos(theta))
    if offset < bends:
        return r, math.acos(1.0 - offset / (2.0 * r)), 0.0
    return r, theta, (offset - bends) / math.sin(theta)


def offset_at(number, x, offset=SIDING_OFFSET):
    r, th, st = diverge(number, offset)
    x1, y1 = r * math.sin(th), r * (1 - math.cos(th))
    x2 = x1 + st * math.cos(th)
    x3 = x2 + x1
    if x <= 0:
        return 0.0
    if x <= x1:
        return r - math.sqrt(max(0.0, r * r - x * x))
    if x <= x2:
        return y1 + (x - x1) * math.tan(th)
    if x <= x3:
        u = x3 - x
        return offset - (r - math.sqrt(max(0.0, r * r - u * u)))
    return offset


def frog_at(number):
    lo, hi = 0.0, 200.0
    for _ in range(60):
        mid = (lo + hi) / 2
        if offset_at(number, mid, 100.0) < 2 * HALF:
            lo = mid
        else:
            hi = mid
    return hi


class Piece:
    """Pieces in plan, mirrored for a right-hand turnout."""

    def __init__(self, hand):
        self.m = mw.Mesh(1.0)
        self.h = hand

    def box(self, x0, x1, ya, yb, z0, z1):
        y0, y1 = sorted((ya * self.h, yb * self.h))
        self.m.box(min(x0, x1), max(x0, x1), y0, y1, min(z0, z1), max(z0, z1))

    def slab(self, x0, x1, lo0, hi0, lo1, hi1, z0, z1):
        """A box whose sides run from (lo0, hi0) at x0 to (lo1, hi1) at x1: a rail or tie set at an angle."""
        if self.h < 0:
            lo0, hi0, lo1, hi1 = -hi0, -lo0, -hi1, -lo1
        q = self.m.quad
        a, b, c, d = (x0, lo0), (x1, lo1), (x1, hi1), (x0, hi0)
        q((*a, z1), (*b, z1), (*c, z1), (*d, z1))          # top
        q((*d, z0), (*c, z0), (*b, z0), (*a, z0))          # bottom
        q((*a, z0), (*b, z0), (*b, z1), (*a, z1))          # the lo side
        q((*c, z0), (*d, z0), (*d, z1), (*c, z1))          # the hi side
        q((*d, z0), (*a, z0), (*a, z1), (*d, z1))          # the x0 end
        q((*b, z0), (*c, z0), (*c, z1), (*b, z1))          # the x1 end


def turnout(number, hand):
    tag = f"{number}{'L' if hand > 0 else 'R'}"
    frog = frog_at(number)
    # where the two tracks' own ties stop overlapping: the siding's centre 2.7 m out
    lo, hi = 0.0, 200.0
    for _ in range(60):
        mid = (lo + hi) / 2
        if offset_at(number, mid) < 2.7:
            lo = mid
        else:
            hi = mid
    tie_end = hi

    ties = Piece(hand)
    top = -RAIL_H - 0.016
    spacing = 19.5 * IN
    x = -1.2
    while x < tie_end:
        c = offset_at(number, x)
        ties.box(x - 0.115, x + 0.115, -1.295, c + 1.295, top - 0.178, top)
        x += spacing
    ties.m.save("Turnouts", f"TurnoutTies{tag}")

    steel = Piece(hand)
    head = 0.074
    # tie plates under every rail on every switch tie (a long plate across both rails near the points)
    x = -1.2
    while x < tie_end:
        c = offset_at(number, x)
        for y in {-HALF, HALF, c - HALF, c + HALF}:
            steel.box(x - 0.09, x + 0.09, y - 0.18, y + 0.18, top, top + 0.016)
        x += spacing
    # the switch points are their own pieces (point_rail below) so the game can swing them when the switch is thrown
    # switch rods and the head rod out to the stand
    for xr in (0.25, 0.85):
        steel.box(xr - 0.03, xr + 0.03, -HALF - 0.9, HALF, -RAIL_H - 0.01, -RAIL_H + 0.04)
    # the frog: a cast block where the siding's near rail crosses the straight route's far rail, with its heel
    # and toe rails bolted on
    fl = max(3.0, 0.55 * number)
    xf0, xf1 = frog - fl * 0.35, frog + fl * 0.65
    c0, c1 = offset_at(number, xf0), offset_at(number, xf1)
    steel.slab(xf0, xf1, HALF - 0.12, HALF + 0.12, min(HALF, c1 - HALF) - 0.14, max(HALF, c1 - HALF) + 0.14, -RAIL_H, -0.004)
    # guard rails: 15 ft opposite the frog, inside the other rail of each route, 1 7/8 in flangeway
    gl = 4.57
    gy = HALF - head / 2 - 0.048 - head / 2
    steel.slab(frog - gl / 2, frog + gl / 2, -gy - head / 2, -gy + head / 2, -gy - head / 2, -gy + head / 2, -RAIL_H * 0.8, -0.002)
    ca, cb = offset_at(number, frog - gl / 2), offset_at(number, frog + gl / 2)
    steel.slab(frog - gl / 2, frog + gl / 2, ca + gy - head / 2, ca + gy + head / 2, cb + gy - head / 2, cb + gy + head / 2,
               -RAIL_H * 0.8, -0.002)
    steel.m.save("Turnouts", f"TurnoutSteel{tag}")
    return frog, tie_end


POINT_LEN = {6: 3.35, 8: 4.12, 10: 5.03, 12: 5.94, 15: 7.16, 20: 9.14, 24: 11.89}
POINT_GAP = 0.12                    # an open point stands 4 3/4 in off its stock rail at the toe


def point_rail(number, side):
    """Turnouts/SwitchPoint<N><L|R>: one planed switch point, closed against the left (L) or right (R) stock rail,
    tapering from a knife edge at the toe to full head width. Saved round its heel (x = 0 the heel, the toe at
    x = -length; y = 0 the point's back, where it lies against the stock rail) so the game swings it about z by atan(gap / length)."""
    plen = POINT_LEN[number]
    head = 0.074
    m = Piece(1)
    for k in range(6):
        xa, xb = -plen + plen * k / 6, -plen + plen * (k + 1) / 6
        wa, wb = head * min(1.0, 0.15 + k / 5), head * min(1.0, 0.15 + (k + 1) / 5)
        # the back at y = 0 against the stock rail, the rail's width in toward the track centre (-y for the left point)
        lo0, hi0 = sorted((0.0, -side * wa))
        lo1, hi1 = sorted((0.0, -side * wb))
        m.slab(xa, xb, lo0, hi0, lo1, hi1, -RAIL_H * 0.75, -0.001)
    m.m.save("Turnouts", f"SwitchPoint{number}{'L' if side > 0 else 'R'}")


def stand():
    """A hand-throw switch stand, on its own two long ties' ends: base, mast, the lever lying down, the target on top.
    Faces +y (toward the track when placed on the right)."""
    m = mw.Mesh(0.5)
    m.box(-0.25, 0.25, -0.12, 0.12, -0.20, -0.10)       # base casting
    m.cylinder_z(0.0, 0.0, -0.10, 1.05, 0.045, 12)      # the mast
    m.box(-0.06, 0.06, -0.06, 0.06, 0.95, 1.10)         # the lamp/target spindle head
    m.box(-0.03, 0.03, 0.05, 0.85, -0.05, 0.0)          # the lever, latched down toward the track
    m.save("Turnouts", "SwitchStand")
    t = mw.Mesh(0.4)
    # a 16 in disc both sides, edge-on along the track when lined normal (seen face-on along the track when reversed)
    segs = 18
    for face in (-0.004, 0.004):
        for i in range(segs):
            a0, a1 = 2 * math.pi * i / segs, 2 * math.pi * (i + 1) / segs
            p0 = (face, 0.0, 1.32)
            p1 = (face, 0.2 * math.cos(a0), 1.32 + 0.2 * math.sin(a0))
            p2 = (face, 0.2 * math.cos(a1), 1.32 + 0.2 * math.sin(a1))
            if face > 0:
                t.quad(p0, p1, p2, p0)
            else:
                t.quad(p0, p2, p1, p0)
    t.cylinder_z(0.0, 0.0, 1.05, 1.12, 0.02, 8)
    t.save("Turnouts", "SwitchTarget")


def bumper():
    """A welded-rail bumping post at the end of track: two raked rail braces each side up to a timber headblock at
    coupler height (34.5 in). Faces -x (the train comes from -x)."""
    s = mw.Mesh(0.5)
    for side in (-1, 1):
        y = side * HALF
        s.box(0.0, 0.15, y - 0.04, y + 0.04, -RAIL_H, 0.95)                       # upright
        for k in range(8):                                                     # the raked brace, back down to the rail
            xa, xb = 0.15 + 1.6 * k / 8, 0.15 + 1.6 * (k + 1) / 8
            za, zb = 0.95 * (1 - k / 8), 0.95 * (1 - (k + 1) / 8)
            s.box(xa, xb, y - 0.035, y + 0.035, min(za, zb) - 0.06, max(za, zb))
    s.save("Turnouts", "BumperSteel")
    b = mw.Mesh(0.5)
    b.box(-0.30, 0.0, -0.95, 0.95, 0.70, 1.05)                                 # the headblock
    b.save("Turnouts", "BumperBlock")


def derail():
    d = mw.Mesh(0.3)
    d.box(-0.22, 0.22, -0.06, 0.08, -0.02, 0.10)          # the block, lying across the rail head (on: set to derail)
    d.box(-0.18, 0.18, -0.40, -0.06, -RAIL_H, -RAIL_H + 0.03)   # its base plate on the ties, hinged on the field side
    d.save("Turnouts", "Derail")
    p = mw.Mesh(0.5)
    p.box(0.0, 0.03, -0.02, 0.02, -0.3, 1.05)             # post
    p.box(0.0, 0.02, -0.226, 0.226, 0.59, 1.04)           # the board's back
    p.save("Turnouts", "DerailSignPost")
    s = mw.Mesh(0.45)                                    # one texture across the face, as the speed boards
    s.quad((-0.002, -0.225, 1.04), (-0.002, 0.225, 1.04), (-0.002, 0.225, 0.59), (-0.002, -0.225, 0.59))
    s.save("Turnouts", "DerailSign")


def derail_texture():
    """Yellow with DERAIL in black, laid out like Tools/make_signs.py's boards (mirrored, rolled half a width)."""
    import numpy as np
    from PIL import Image, ImageDraw, ImageFont
    size = 256
    img = Image.new("RGB", (size, size), (230, 190, 20))
    d = ImageDraw.Draw(img)
    d.rectangle([4, 4, size - 4, size - 4], outline=(20, 20, 20), width=8)
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 52)
    box = d.textbbox((0, 0), "DERAIL", font=font)
    d.text(((size - (box[2] - box[0])) / 2 - box[0], (size - (box[3] - box[1])) / 2 - box[1]), "DERAIL", fill=(15, 15, 15), font=font)
    a = np.asarray(img)[:, ::-1]
    a = np.roll(a, size // 2, axis=1)
    a = a[::-1]
    out = mw.ROOT / "Assets" / "Textures" / "Signs"
    out.mkdir(parents=True, exist_ok=True)
    Image.fromarray(np.ascontiguousarray(a)).save(out / "derail.png")


def materials():
    mw.material("SwitchStand", "metal_basecolor.png", (0.05, 0.05, 0.05), rough=0.6, metal=0.4)
    mw.material("SwitchTargetRed", None, (0.75, 0.05, 0.04), rough=0.45)
    mw.material("BumperBlockRed", "wood_basecolor.png", (0.55, 0.08, 0.06), rough=0.8)
    mw.material("DerailYellow", None, (0.85, 0.70, 0.05), rough=0.5, metal=0.3)
    derail_texture()
    mw.material("DerailSign", "Signs/derail.png", (1, 1, 1), rough=0.6)


if __name__ == "__main__":
    materials()
    for n in NUMBERS:
        for hand in (1, -1):
            f, e = turnout(n, hand)
            point_rail(n, hand)
        print(f"No. {n}: frog {f:.1f} m, switch ties to {e:.1f} m")
    stand()
    bumper()
    derail()
