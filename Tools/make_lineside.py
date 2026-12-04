"""Lineside equipment and signs (Dec 4, the owner: "do everything else that can be placed in trainz 22"; track plan
step 3). Our own plain designs of what US railroads put beside the track, no railroad's markings:

  Signs/YardLimit, Signs/YardLimitPost   a white board, YARD LIMIT in black, where yard limits start (facing -x)
  Lineside/DetectorHut                   a defect detector's equipment bungalow (8 by 10 ft, on a concrete pad)
  Lineside/DetectorMast                  its radio mast and antenna (the detector talks to the crew on the road channel)
  Lineside/DetectorHeads                 the scanners on the ties outside each rail (hot box, hot wheel) and the
                                         dragging-equipment paddles between the rails, the track frame (x along it)
Placed by the game at the yard's ends and at the detectors' mileposts (Sim/Detector.h).

Run from the repo root with Blender's Python: python3 Tools/make_lineside.py
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "roster"))
import make_world as mw  # noqa: E402
import kit  # noqa: E402
import make_crossings as mc  # noqa: E402

TEX = mw.ROOT / "Assets" / "Textures" / "Signs"
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
HALF = (1.435 + 0.074) / 2
RAIL_H = 7.3125 * 0.0254


def yard_limit():
    w, h = 512, 512
    img = Image.new("RGB", (w, h), (236, 236, 230))
    d = ImageDraw.Draw(img)
    d.rectangle([6, 6, w - 7, h - 7], outline=(15, 15, 15), width=12)
    font = ImageFont.truetype(FONT, 118)
    for k, word in enumerate(("YARD", "LIMIT")):
        box = d.textbbox((0, 0), word, font=font)
        d.text(((w - (box[2] - box[0])) / 2 - box[0], 95 + k * 190 - box[1]), word, fill=(15, 15, 15), font=font)
    mc.write_tex("yard_limit", img)
    post = kit.Mesh(0.5)
    post.cylinder_z(0.06, 0.0, -0.6, 3.0, 0.045, 10)
    post.box(0.0, 0.03, -0.46, 0.46, 2.04, 2.96)
    post.save("Signs", "YardLimitPost")
    face = kit.Mesh(1.0)
    x = -0.002
    mc.uvquad(face, ((x, 0.45, 2.05), (x, -0.45, 2.05), (x, -0.45, 2.95), (x, 0.45, 2.95)))   # facing -x
    face.save("Signs", "YardLimit")


def detector():
    """The bungalow faces the track (-y); x along the track."""
    hut = kit.Mesh(1.0)
    hut.box(-1.7, 1.7, -1.35, 1.35, -0.3, 0.15)                  # concrete pad
    hut.box(-1.52, 1.52, -1.22, 1.22, 0.15, 2.60)                # the walls (galvanised sheet)
    hut.box(-1.62, 1.62, -1.32, 1.32, 2.60, 2.70)                # the roof's overhang
    hut.box(-0.45, 0.45, -1.25, -1.22, 0.20, 2.20)               # the door
    hut.box(0.9, 1.3, -1.30, -1.22, 1.6, 2.0)                    # the air conditioner on the end
    hut.box(-1.3, -0.9, -1.24, -1.22, 1.5, 1.9)                  # the meter box
    hut.save("Lineside", "DetectorHut")
    mast = kit.Mesh(0.5)
    mast.cylinder_z(1.9, 0.6, 0.0, 9.0, 0.05, 10)               # the mast beside the hut
    mast.box(1.86, 1.94, 0.56, 0.64, 9.0, 9.8)                   # the antenna's whip mount
    mast.cylinder_z(1.9, 0.6, 9.8, 11.2, 0.012, 6)              # the whip
    for z in (3.0, 6.0):
        mast.box(1.5, 1.9, 0.58, 0.62, z, z + 0.05)              # stays to the hut
    mast.save("Lineside", "DetectorMast")
    heads = kit.Mesh(0.5)
    for side in (-1, 1):
        y = side * (HALF + 0.20)
        for x in (-0.6, 0.6):                                    # bearing and wheel scanners, angled up at the axles
            heads.box(x - 0.14, x + 0.14, y - 0.10, y + 0.10, -RAIL_H - 0.02, -RAIL_H + 0.17)
        heads.box(-1.2, 1.2, y - 0.03, y + 0.03, -RAIL_H - 0.02, -RAIL_H + 0.03)   # their cable trough
    for x in (1.8, 2.1):                                         # dragging-equipment paddles across the gauge
        heads.box(x - 0.02, x + 0.02, -HALF + 0.1, HALF - 0.1, -RAIL_H, -0.05)
    heads.save("Lineside", "DetectorHeads")


def materials():
    mw.material("YardLimit", "Signs/yard_limit.png", (1, 1, 1), rough=0.6)
    mw.material("DetectorHut", "metal_basecolor.png", (0.70, 0.71, 0.70), rough=0.45, metal=0.7)
    mw.material("DetectorHeads", "metal_basecolor.png", (0.18, 0.19, 0.20), rough=0.6, metal=0.3)


if __name__ == "__main__":
    materials()
    yard_limit()
    detector()
