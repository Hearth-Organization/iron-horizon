"""Lineside signs (Dec 4, the owner: "realism"): the speed boards and mileposts a US railroad puts beside its track.

- Speed board: a white board with the limit in big black numerals on a galvanised post, 2 ft by 2 ft with its foot
  about 8 ft above the rail, on the right of the track for the trains it's for. One mesh (SpeedBoard), one material
  per limit (SpeedBoard10 .. SpeedBoard80, every 5 mph).
- Milepost: a small white board on a short post with the mile number, every mile (MilePost, MilePost0 .. MilePost25).
The board faces -x (the train comes from -x). Our own plain design, no railroad's logo or lettering style.

Run from the repo root: python3 Tools/make_signs.py   (needs Blender's Python like the other make_* tools)
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_world as mw  # noqa: E402

TEX = mw.ROOT / "Assets" / "Textures" / "Signs"
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def board_texture(name, text, size=256, frame=10):
    """White with a thin black border and the text big and black, mirrored and rolled half a width so it reads right
    on the board's quad (its u runs right to left from the board's middle, seen from the front)."""
    img = Image.new("RGB", (size, size), (235, 235, 230))
    d = ImageDraw.Draw(img)
    d.rectangle([frame // 2, frame // 2, size - frame // 2, size - frame // 2], outline=(20, 20, 20), width=frame)
    pt = int(size * (0.62 if len(text) <= 2 else 0.45))
    font = ImageFont.truetype(FONT, pt)
    box = d.textbbox((0, 0), text, font=font)
    d.text(((size - (box[2] - box[0])) / 2 - box[0], (size - (box[3] - box[1])) / 2 - box[1]), text, fill=(15, 15, 15), font=font)
    a = np.asarray(img)[:, ::-1]                 # mirrored
    a = np.roll(a, size // 2, axis=1)            # u starts at the board's middle
    a = a[::-1]                                   # v grows upward
    TEX.mkdir(parents=True, exist_ok=True)
    Image.fromarray(np.ascontiguousarray(a)).save(TEX / f"{name}.png")


def meshes():
    # speed board: 0.6 m square, its bottom 2.6 m above the rail (UV: one texture across the board exactly)
    post = mw.Mesh(0.5)
    post.cylinder_z(0.05, 0.0, -0.6, 3.25, 0.045, 10)          # galvanised pipe post behind the board
    post.box(0.0, 0.03, -0.31, 0.31, 2.59, 3.21)                 # the board's back
    post.save("Signs", "SpeedBoardPost")
    face = mw.Mesh(0.6)
    face.quad((-0.002, -0.3, 3.0), (-0.002, 0.3, 3.0), (-0.002, 0.3, 2.4), (-0.002, -0.3, 2.4))   # facing -x
    face.save("Signs", "SpeedBoard")
    # milepost: 0.3 m square board 1.2 m up on a short post
    mpost = mw.Mesh(0.5)
    mpost.box(0.0, 0.08, -0.04, 0.04, -0.4, 1.55)
    mpost.box(0.0, 0.02, -0.16, 0.16, 1.19, 1.51)
    mpost.save("Signs", "MilePostPost")
    mface = mw.Mesh(0.3)
    mface.quad((-0.002, -0.15, 1.5), (-0.002, 0.15, 1.5), (-0.002, 0.15, 1.2), (-0.002, -0.15, 1.2))
    mface.save("Signs", "MilePost")


def materials():
    mw.material("SignPost", "metal_basecolor.png", (0.62, 0.64, 0.66), rough=0.5, metal=0.8)
    for limit in range(10, 85, 5):   # every 5 mph a timetable can post (Dec 4: limits come from the track)
        board_texture(f"speed_{limit}", str(limit))
        mw.material(f"SpeedBoard{limit}", f"Signs/speed_{limit}.png", (1, 1, 1), rough=0.6)
    for mile in range(0, 26):
        board_texture(f"mile_{mile}", str(mile), size=128, frame=6)
        mw.material(f"MilePost{mile}", f"Signs/mile_{mile}.png", (1, 1, 1), rough=0.6)


if __name__ == "__main__":
    meshes()
    materials()
