"""Iron Horizon's own trees (the owner, Dec 2 2026: our own generator, not Hearth Forge, so they have real needles and
leaves and change with the seasons; then "research how the trees actually look and make them look like them", and
"add oak trees and the other common ones"). Each kind is grown from its real form, from US forestry and university
tree guides (hearth-workspace iron-horizon/research/2026-12-02-tree-species): crown shape, how its branches grow,
its bark, its needles or leaves and its autumn colour. Bark, needles and leaves are our own textures, drawn here from
noise and shapes (no photos, no one else's art).

usage: python3 Tools/make_trees.py textures      bark, needle, leaf and twig textures and the tree materials
       python3 Tools/make_trees.py samples       three of each kind as models (Assets/Models/Trees/<Kind><n>_Wood/_Foliage)
       python3 Tools/make_trees.py ground        just the shrubs and boulders (juniper, serviceberry, boulder)
Seasons: broadleaf trees have Spring, Summer and Autumn leaves and bare twigs in Winter; conifers have their needles,
or needles under snow in Winter. Each tree is two parts, wood and foliage, so the foliage material is what the season
changes. Needs numpy, scipy and Pillow; the models need Blender's Python module (bpy).
"""
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
TEX = ROOT / "Assets" / "Textures" / "Trees"
MAT = ROOT / "Assets" / "Materials" / "Trees"
SEASONS = ("Spring", "Summer", "Autumn", "Winter")

# ---------------------------------------------------------------- the kinds, from the research
# slender: height over the trunk's radius at breast height (real DBH: lodgepole 0.3-0.6 m, ponderosa 0.6-1.2,
#   spruce 0.4-0.9, Douglas-fir 0.5-1.5, aspen 0.2-0.5, birch 0.25-0.5, red oak 0.6-0.9, white oak 0.6-1.2,
#   sugar maple 0.5-0.9, red maple 0.3-0.75, cottonwood 0.9-1.8)
# crown: the crown's outline, radius against height through the crown (f 0 at its base, 1 at the top), times H
# conifer: whorl spacing (m), branches per whorl, droop of the lowest and the highest branches (rise per unit out)
# broadleaf: excurrent (the trunk runs to the top, as aspen and birch) or decurrent (it splits into big limbs: oaks,
#   maples, cottonwood); leaves: the leaf shape drawn on the cards; cluster: card size (m); fill: how dense the crown is
SPECIES = {
    "Lodgepole": dict(conifer=True, H=(18, 28), slender=115, crown_base=(0.5, 0.65),
                      crown=lambda f: 0.075 * (1 - f) ** 0.55 * min(1.0, 0.6 + 2.0 * f) + 0.01,   # narrow cone
                      whorl=0.55, per_whorl=(6, 9), droop=(-0.05, 0.25), needles="lodgepole", bark="lodgepole",
                      spray_w=1.4, density=1.0),
    "Ponderosa": dict(conifer=True, H=(24, 36), slender=75, crown_base=(0.55, 0.7),
                      crown=lambda f: 0.12 * max(0.0, 1 - (1.7 * f - 0.65) ** 2) ** 0.5 + 0.03,
                      whorl=0.75, per_whorl=(5, 8), droop=(-0.15, 0.35), needles="ponderosa", bark="ponderosa",
                      spray_w=1.4, density=1.0, tufts=True),
    "Spruce": dict(conifer=True, H=(20, 34), slender=90, crown_base=(0.03, 0.1),
                   crown=lambda f: 0.13 * (1 - f) ** 1.05 + 0.01,
                   whorl=0.5, per_whorl=(5, 7), droop=(-0.45, 0.05), needles="spruce", bark="spruce",
                   spray_w=0.85, density=1.25),
    "DouglasFir": dict(conifer=True, H=(25, 40), slender=70, crown_base=(0.2, 0.4),
                       crown=lambda f: 0.15 * (1 - f) ** 0.9 + 0.01,
                       whorl=0.6, per_whorl=(6, 9), droop=(-0.35, 0.3), needles="douglasfir", bark="douglasfir",
                       spray_w=1.9, density=1.0),
    "Aspen": dict(conifer=False, H=(12, 22), slender=113, crown_base=(0.5, 0.65), excurrent=True,
                  crown=lambda f: 0.12 * math.sin(math.pi * (0.12 + 0.88 * f)) ** 0.75,
                  limbs=(14, 22), rise=1.1, leaves="aspen", bark="aspen", cluster=(1.1, 1.3), fill=1.0),
    "Birch": dict(conifer=False, H=(12, 20), slender=90, crown_base=(0.35, 0.5), excurrent=True, stems=(1, 3),
                  crown=lambda f: 0.17 * math.sin(math.pi * (0.1 + 0.9 * f)) ** 0.7,
                  limbs=(12, 20), rise=0.55, leaves="birch", bark="birch", cluster=(1.1, 1.3), fill=0.9),
    "RedOak": dict(conifer=False, H=(18, 25), slender=55, crown_base=(0.3, 0.4), excurrent=False,
                   crown=lambda f: 0.3 * math.sin(math.pi * (0.08 + 0.92 * f)) ** 0.55,
                   limbs=(5, 7), rise=0.75, leaves="redoak", bark="redoak", cluster=(1.1, 1.3), fill=1.1),
    "WhiteOak": dict(conifer=False, H=(16, 24), slender=45, crown_base=(0.22, 0.3), excurrent=False,
                     crown=lambda f: 0.42 * math.sin(math.pi * (0.1 + 0.9 * f)) ** 0.45 * (1 - 0.25 * f),
                     limbs=(5, 7), rise=0.35, leaves="whiteoak", bark="whiteoak", cluster=(1.1, 1.3), fill=1.0),
    "SugarMaple": dict(conifer=False, H=(18, 25), slender=60, crown_base=(0.3, 0.4), excurrent=False,
                       crown=lambda f: 0.26 * math.sin(math.pi * (0.06 + 0.94 * f)) ** 0.6,
                       limbs=(5, 7), rise=0.95, leaves="sugarmaple", bark="sugarmaple", cluster=(1.1, 1.3), fill=1.3),
    "RedMaple": dict(conifer=False, H=(12, 18), slender=60, crown_base=(0.3, 0.4), excurrent=False,
                     crown=lambda f: 0.3 * math.sin(math.pi * (0.06 + 0.94 * f)) ** 0.65,
                     limbs=(4, 6), rise=1.0, leaves="redmaple", bark="redmaple", cluster=(1.1, 1.3), fill=1.2),
    "Cottonwood": dict(conifer=False, H=(20, 28), slender=40, crown_base=(0.25, 0.35), excurrent=False,
                       crown=lambda f: 0.4 * math.sin(math.pi * (0.1 + 0.9 * f)) ** 0.5,
                       limbs=(4, 6), rise=0.85, leaves="cottonwood", bark="cottonwood", cluster=(1.1, 1.3), fill=0.95),
    # Low growth on the open slopes, so a hillside isn't a bare lawn from the train (Rocky Mountain meadows and rocky
    # ground): common juniper, a sprawling evergreen 0.5-2 m tall and wider than it is high; serviceberry, a
    # many-stemmed shrub 2-4 m with small round leaves (white in spring, orange-red in autumn); and boulders.
    "Juniper": dict(conifer=True, shrub=True, H=(0.8, 1.8), spread=1.6, stems=(6, 10), needles="spruce",
                    bark="spruce", cluster=(0.5, 0.75), fill=1.2),
    "Serviceberry": dict(conifer=False, shrub=True, H=(2.0, 3.8), spread=0.8, stems=(5, 9), leaves="aspen",
                         bark="birch", cluster=(0.6, 0.85), fill=1.0),
    "Boulder": dict(conifer=False, boulder=True, H=(0.6, 2.2), bark="boulder"),
    # On the forest floor: fallen trunks (3-9 m, bark peeling, half sunk in duff), stumps, and bracken fern (fronds to
    # about 1 m, green spring and summer, gold-brown in autumn, dead brown and flattened in winter).
    "Log": dict(conifer=False, log=True, H=(3.0, 9.0), bark="ponderosa"),
    "Stump": dict(conifer=False, stump=True, H=(0.3, 0.9), bark="ponderosa"),
    "Fern": dict(conifer=False, fern=True, H=(0.6, 1.1)),
}
KINDS = tuple(SPECIES)
SCANNED_ROCK = "rock_face_03"     # the boulders' photo-scanned rock

# leaf colours by season (sRGB), from the research: aspen gold, birch light yellow, red oak dark red to brown,
# white oak red-brown to burgundy, sugar maple yellow to orange to red (uneven), red maple bright red, cottonwood gold
LEAF_COLOURS = {
    "Spring": [(150, 190, 70), (165, 200, 85), (135, 178, 62)],
    "Summer": {"aspen": [(78, 128, 42), (92, 140, 50)], "birch": [(70, 115, 40), (84, 128, 46)],
               "redoak": [(58, 92, 38), (68, 104, 44)], "whiteoak": [(66, 98, 44), (78, 110, 50)],
               "sugarmaple": [(60, 100, 36), (72, 112, 42)], "redmaple": [(70, 110, 42), (82, 120, 48)],
               "cottonwood": [(76, 118, 46), (90, 132, 52)]},
    "Autumn": {"aspen": [(238, 188, 40), (226, 170, 32), (246, 205, 66)],
               "birch": [(226, 206, 96), (214, 190, 80), (232, 214, 110)],
               "redoak": [(150, 45, 30), (125, 58, 34), (165, 70, 40)],
               "whiteoak": [(130, 55, 42), (110, 50, 38), (150, 75, 45)],
               "sugarmaple": [(236, 160, 30), (220, 80, 30), (244, 196, 52), (200, 50, 30)],
               "redmaple": [(212, 40, 30), (190, 30, 26), (226, 70, 36)],
               "cottonwood": [(222, 182, 50), (210, 165, 40), (232, 198, 70)]},
}


# ---------------------------------------------------------------- textures

def periodic_noise(rng, n, scale_px, aspect=1.0):
    """Tileable noise; aspect > 1 stretches the features up and down (along the trunk, v)."""
    white = rng.standard_normal((n, n))
    f = np.fft.fftfreq(n)
    fx, fy = np.meshgrid(f, f)
    k = np.hypot(fx * scale_px, fy * scale_px * aspect)
    out = np.real(np.fft.ifft2(np.fft.fft2(white) * np.exp(-(k ** 2) * 4.0)))
    return out / (np.abs(out).max() + 1e-9)


def plates(rng, n, count, stretch):
    """Tileable plates (bark plates), stretched up the trunk: distance to the edge of each cell, and the cell's id."""
    from scipy.spatial import cKDTree
    pts = rng.uniform(0, n, (count, 2))
    tiled = np.concatenate([pts + (dx, dy) for dx in (-n, 0, n) for dy in (-n, 0, n)])
    ids = np.tile(np.arange(count), 9)
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
    q = np.stack([xx.ravel(), yy.ravel() / stretch], 1)
    tree = cKDTree(np.stack([tiled[:, 0], tiled[:, 1] / stretch], 1))
    d, i = tree.query(q, k=2)
    edge = ((d[:, 1] - d[:, 0]) * 0.5).reshape(n, n)
    return edge, ids[i[:, 0]].reshape(n, n)


def normal_from_height(h, strength):
    gy, gx = np.gradient(h)
    nrm = np.stack([-gx * strength, -gy * strength, np.ones_like(h)], -1)
    nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True)
    return Image.fromarray(((nrm * 0.5 + 0.5) * 255).astype(np.uint8))


def srgb(rgb):
    return Image.fromarray((np.clip(rgb, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8))


def bark(style, rng, n=512):
    lin = lambda *c: np.array(c) ** 2.2
    fine = periodic_noise(rng, n, 2)
    if style == "lodgepole":      # thin, small close scales, grey-brown with some orange-brown
        sc = periodic_noise(rng, n, 7, 1.6)
        h = sc * 0.6 + fine * 0.2
        c = lin(0.40, 0.33, 0.27) * (0.8 + 0.25 * sc[..., None])
        c = np.where((sc > 0.5)[..., None], lin(0.55, 0.40, 0.28), c)
    elif style == "ponderosa":    # big orange plates, jigsaw, black furrows
        edge, owner = plates(rng, n, 70, 2.5)
        shade = rng.uniform(0.8, 1.15, 70)[owner]
        h = np.clip(edge / 9, 0, 1) + fine * 0.1
        c = lin(0.72, 0.42, 0.24) * shade[..., None] * (0.9 + 0.1 * fine[..., None])
        c = np.where((edge < 3.5)[..., None], lin(0.10, 0.08, 0.07), c)
    elif style == "spruce":       # thin, loose rounded scales, grey-brown with a little red
        edge, owner = plates(rng, n, 700, 1.3)
        h = np.clip(edge / 4, 0, 1) * 0.8 + fine * 0.2
        c = lin(0.42, 0.33, 0.28) * rng.uniform(0.8, 1.15, 700)[owner][..., None]
        c = np.where((edge < 1.2)[..., None], c * 0.55, c)
    elif style == "douglasfir":   # thick, corky, deeply furrowed red-brown ridges
        ridge = periodic_noise(rng, n, 18, 6.0)
        h = np.tanh(ridge * 3) + fine * 0.15
        c = lin(0.42, 0.26, 0.18) * (0.75 + 0.3 * (h[..., None] * 0.5 + 0.5))
        c = np.where((ridge < -0.25)[..., None], lin(0.16, 0.10, 0.08), c)
    elif style == "aspen":        # smooth chalky white to greenish, black eyes where limbs were
        base = periodic_noise(rng, n, 40)
        h = base * 0.2 + fine * 0.05
        c = lin(0.84, 0.85, 0.76) * (0.9 + 0.08 * base[..., None])
        yy, xx = np.mgrid[0:n, 0:n]
        for _ in range(6):
            cx, cy = rng.uniform(0, n, 2)
            dx = np.minimum(np.abs(xx - cx), n - np.abs(xx - cx))
            dy = np.minimum(np.abs(yy - cy), n - np.abs(yy - cy))
            eye = (dx / 28) ** 2 + (dy / 12) ** 2 < 1
            c = np.where(eye[..., None], lin(0.14, 0.12, 0.10), c)
            h = np.where(eye, h - 0.5, h)
    elif style == "birch":        # white, papery, peeling in strips round the trunk, dark lenticels
        base = periodic_noise(rng, n, 40)
        lent = np.abs(periodic_noise(rng, n, 5, 0.12)) > 0.62      # short dark dashes running round the trunk
        peel = periodic_noise(rng, n, 25, 0.25) > 0.55               # curls of peeled bark, orange-brown under
        h = base * 0.15 - lent * 0.4 + peel * 0.3
        c = lin(0.92, 0.90, 0.86) * (0.92 + 0.08 * base[..., None])
        c = np.where(lent[..., None], lin(0.18, 0.15, 0.13), c)
        c = np.where(peel[..., None], lin(0.78, 0.60, 0.45), c)
    elif style == "redoak":       # grey ridges with flat smooth tops ("ski trails"), shallow dark furrows
        ridge = periodic_noise(rng, n, 14, 7.0)
        top = ridge > 0.05
        h = np.where(top, 0.6 + fine * 0.05, ridge) + fine * 0.05
        c = np.where(top[..., None], lin(0.55, 0.54, 0.52), lin(0.25, 0.22, 0.20)) * (0.92 + 0.1 * fine[..., None])
    elif style == "whiteoak":     # light ash-grey, scaly, blocky
        edge, owner = plates(rng, n, 260, 1.6)
        h = np.clip(edge / 5, 0, 1) + fine * 0.15
        c = lin(0.62, 0.60, 0.56) * rng.uniform(0.85, 1.12, 260)[owner][..., None]
        c = np.where((edge < 1.5)[..., None], c * 0.5, c)
    elif style == "sugarmaple":   # grey, furrowed into long irregular plates curling at the edges
        edge, owner = plates(rng, n, 120, 4.0)
        h = np.clip(edge / 6, 0, 1) + fine * 0.12
        c = lin(0.50, 0.47, 0.43) * rng.uniform(0.85, 1.1, 120)[owner][..., None]
        c = np.where((edge < 2.0)[..., None], lin(0.22, 0.20, 0.18), c)
    elif style == "redmaple":     # smooth light grey, a little plating
        base = periodic_noise(rng, n, 30, 3.0)
        h = base * 0.3 + fine * 0.08
        c = lin(0.62, 0.62, 0.60) * (0.88 + 0.12 * base[..., None])
    else:                         # cottonwood: thick grey bark in deep furrows that cross in diamonds
        a = periodic_noise(rng, n, 16, 5.0)
        b = periodic_noise(rng, n, 16, 5.0)
        h = np.tanh((a + b) * 2) + fine * 0.1
        c = lin(0.50, 0.48, 0.45) * (0.8 + 0.2 * (h[..., None] * 0.5 + 0.5))
        c = np.where((h < -0.4)[..., None], lin(0.18, 0.17, 0.16), c)
    return srgb(c), normal_from_height(h, 3.0)


NEEDLE_CARD_M = {"spruce": 1.0, "douglasfir": 1.0, "lodgepole": 1.0, "ponderosa": 1.5}   # metres of branch a card shows
LEAF_CARD_M = 1.2                                                                         # metres a leaf card spans


def needle_card(style, rng, snow=False, n=512):
    """A sprig on a twig running up the middle of the card (v 0 at the branch end), drawn as the real needles grow,
    at their real size on a card that shows NEEDLE_CARD_M metres of branch: spruce ~2.5 cm, Douglas-fir ~3 cm,
    lodgepole ~5 cm, ponderosa ~18 cm."""
    px = n / (NEEDLE_CARD_M[style] * 100)   # pixels per cm
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    twig = (80, 58, 40, 255)
    main = [(n / 2 + 8 * math.sin(t * 3.0), n * (1 - t)) for t in np.linspace(0.02, 0.98, 30)]
    d.line(main, fill=twig, width=6)
    shoots = [main]
    for t in np.linspace(0.1, 0.88, {"spruce": 12, "douglasfir": 10, "lodgepole": 6, "ponderosa": 3}[style]):
        x0, y0 = main[int(t * 29)]
        for side in (-1, 1):
            reach = n * rng.uniform(0.22, 0.36) * (1 - 0.35 * t)
            end = (x0 + side * reach, y0 - reach * (0.25 if style == "douglasfir" else 0.45))
            sp = [(x0 + (end[0] - x0) * s, y0 + (end[1] - y0) * s) for s in np.linspace(0, 1, 10)]
            d.line(sp, fill=twig, width=3)
            shoots.append(sp)

    def needle(x, y, a, L, col, w):
        d.line([(x, y), (x + L * math.cos(a), y + L * math.sin(a))], fill=col, width=w)
    if style in ("spruce", "douglasfir"):
        # spruce: stiff 4-sided needles ~2.5 cm all round the twig, blue-green; Douglas-fir: soft flat needles in a
        # bottle-brush, a little longer, and its hanging cones
        green = (40, 70, 64) if style == "spruce" else (46, 82, 58)
        L0 = (2.0 * px, 3.0 * px) if style == "spruce" else (2.5 * px, 3.8 * px)
        for path in shoots:
            for (x, y) in path:
                for _ in range(14 if style == "spruce" else 11):
                    g = rng.uniform(0.72, 1.15)
                    needle(x, y, rng.uniform(0, 2 * math.pi), rng.uniform(*L0),
                           (int(green[0] * g), int(green[1] * g), int(green[2] * g), 255), 3)
        if style == "douglasfir":
            for _ in range(3):
                x, y = shoots[rng.integers(1, len(shoots))][-1]
                d.ellipse([x - 11, y, x + 11, y + 42], fill=(120, 84, 52, 255))
                for k in range(5):
                    d.line([(x - 10, y + 6 + k * 8), (x + 10, y + 10 + k * 8)], fill=(92, 62, 38, 255), width=2)
    else:
        # pines: needles in bundles; lodgepole short (3-7 cm) twisted yellow-green all along the shoots,
        # ponderosa very long (12-25 cm) in big tufts at the shoot ends
        green = (70, 96, 46) if style == "lodgepole" else (64, 92, 40)
        for path in shoots:
            pts = path if style == "lodgepole" else path[-4:]
            for (x, y) in pts:
                for _ in range(14 if style == "lodgepole" else 26):
                    g = rng.uniform(0.75, 1.15)
                    a = rng.uniform(-math.pi, 0) + rng.normal(0, 0.35)
                    L = rng.uniform(3.5, 6.5) * px if style == "lodgepole" else rng.uniform(13, 23) * px
                    needle(x, y, a, L, (int(green[0] * g), int(green[1] * g), int(green[2] * g), 255), 4)
    # a real branch is many sprigs deep: lay turned copies of the sprig over it so it reads as a mass of needles
    # (each needle stays its real size)
    layers = {"spruce": 4, "douglasfir": 3, "lodgepole": 3, "ponderosa": 1}[style]
    base = img.copy()
    for k in range(1, layers):
        turned = base.rotate((-1) ** k * (12 + 8 * k), resample=Image.BICUBIC, center=(n / 2, n * 0.95))
        img.alpha_composite(turned)
        d = ImageDraw.Draw(img)
    if snow:
        alpha = np.array(img)[..., 3] > 0
        ys, xs = np.nonzero(alpha)
        for i in rng.choice(len(xs), size=min(len(xs), 260), replace=False):
            r = rng.uniform(2.0, 4.5) * px
            d.ellipse([xs[i] - r, ys[i] - r * 0.6, xs[i] + r, ys[i] + r * 0.6], fill=(235, 240, 248, 255))
    return img.filter(ImageFilter.SMOOTH)


def leaf_outline(shape, w, h):
    """The leaf's outline as points round its centre (pointing up), in pixels."""
    pts = []
    for t in np.linspace(0, 2 * math.pi, 96, endpoint=False):
        if shape == "aspen":        # nearly round, short point, fine round teeth
            r = 1 + 0.12 * max(0, math.cos(t - math.pi / 2)) ** 10 + 0.025 * math.sin(t * 28)
            x, y = math.cos(t) * r, math.sin(t) * r * 0.95
        elif shape == "birch":      # oval, pointed, double-toothed
            r = 1 + 0.03 * math.sin(t * 24) + 0.02 * math.sin(t * 12)
            x, y = math.cos(t) * 0.62 * r, math.sin(t) * r * (1 + 0.35 * max(0, math.sin(t)) ** 3)
        elif shape == "redoak":     # 7-11 pointed, bristle-tipped lobes, sinuses a third to halfway in
            lobe = abs(math.sin(t * 4.5)) ** 0.6
            r = 0.55 + 0.45 * lobe
            x, y = math.cos(t) * r * 0.6, math.sin(t) * r * 1.1
        elif shape == "whiteoak":   # rounded lobes
            lobe = 0.5 + 0.5 * math.cos(t * 9)
            r = 0.62 + 0.38 * lobe ** 0.5
            x, y = math.cos(t) * r * 0.62, math.sin(t) * r * 1.05
        elif shape in ("sugarmaple", "redmaple"):   # palmate: 5 pointed lobes, smooth (sugar) or toothed (red), notch at the stalk
            lobe = max(0.0, math.cos((t - math.pi / 2) * 5)) ** 2.5
            r = 0.42 + 0.58 * lobe + (0.04 * math.sin(t * 40) if shape == "redmaple" else 0)
            if abs(t - 1.5 * math.pi) < 0.35:
                r *= 0.5
            x, y = math.cos(t) * r, math.sin(t) * r
        else:                       # cottonwood: a broad triangle, flat-based, pointed tip, round teeth
            pts.append(None)
            continue
        pts.append((x * w, -y * h))
    if shape == "cottonwood":
        corners = [(0.0, 1.15), (-0.95, -0.55), (0.95, -0.55)]
        pts = []
        for a, b in zip(corners, corners[1:] + corners[:1]):
            for t in np.linspace(0, 1, 32, endpoint=False):
                x, y = a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
                bulge = 0.12 * math.sin(math.pi * t) + 0.02 * math.sin(t * 60)
                cx, cy = x * (1 + bulge), y * (1 + bulge)
                pts.append((cx * w, -cy * h))
        return pts
    return pts


def fern_card(colours, rng, n=512):
    """A bracken frond seen from above: a stalk up the middle (v 0 at its base), about 22 pairs of leaflets, longest a
    third of the way up and shrinking to the tip; each leaflet a tapered blade with scalloped edges (its lobes),
    angled toward the tip and overlapping its neighbours as real bracken does."""
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    stalk = (96, 88, 54, 255)
    for t in np.linspace(0.06, 0.97, 22):
        y = n * (1 - t)
        L = n * 0.47 * math.sin(math.pi * min(1.0, 0.22 + t * 0.92)) * (1.2 - t * 0.7)
        for side in (-1, 1):
            col = colours[int(rng.integers(0, len(colours)))]
            g = rng.uniform(0.85, 1.12)
            c = (int(col[0] * g), int(col[1] * g), int(col[2] * g), 255)
            ang = math.radians(rng.uniform(18, 30))       # leaflets sweep toward the tip
            dx, dy = side * math.cos(ang), -math.sin(ang)
            px_, py_ = -dy * side, dx * side                # across the leaflet
            w0 = max(4.0, L * 0.16)
            left, right = [], []
            steps = 14
            for k in range(steps + 1):
                u = k / steps
                cx, cy = n / 2 + dx * L * u, y + dy * L * u
                lobe = 0.75 + 0.25 * abs(math.sin(u * math.pi * 7))   # the scallops
                w = w0 * (1 - u) ** 0.8 * lobe
                left.append((cx + px_ * w, cy + py_ * w))
                right.append((cx - px_ * w, cy - py_ * w))
            d.polygon(left + right[::-1], fill=c)
            d.line([(n / 2, y), (n / 2 + dx * L * 0.9, y + dy * L * 0.9)], fill=(int(c[0] * 0.8), int(c[1] * 0.8), int(c[2] * 0.7), 255), width=2)
    d.line([(n / 2, n * 0.99), (n / 2, n * 0.02)], fill=stalk, width=5)
    return img


def leaf_card(shape, season, rng, n=512):
    """A cluster of leaves on twigs, or (winter) the bare twigs."""
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    twig = (78, 66, 56, 255) if season != "Winter" else (84, 74, 66, 255)
    tips = []
    for _ in range(9 if season != "Winter" else 7):
        a = rng.uniform(-2.7, -0.45)
        L = rng.uniform(0.28, 0.5) * n
        x1, y1 = n / 2 + L * math.cos(a), n * 0.95 + L * math.sin(a) * 1.6
        d.line([(n / 2, n * 0.97), (x1, y1)], fill=twig, width=6 if season == "Winter" else 4)
        if season == "Winter":      # finer twigs forking off each, and off those (the owner, Dec 7: bare trees
            # read thin up close; a real bare crown is a haze of fine twigs)
            def fork(x, y, a, L, w, depth):
                for s in np.linspace(0.35, 0.9, 3 if depth == 0 else 2):
                    px, py = x + L * math.cos(a) * s, y + L * math.sin(a) * s
                    b = a + rng.choice([-1.0, 1.0]) * rng.uniform(0.35, 0.8)
                    l2 = L * rng.uniform(0.35, 0.55)
                    d.line([(px, py), (px + l2 * math.cos(b), py + l2 * math.sin(b))], fill=twig, width=w)
                    if depth < 2:
                        fork(px, py, b, l2, max(2, w - 1), depth + 1)
            # thick enough to survive the picture's smaller copies far off (thin lines vanish under the cut-out)
            fork(n / 2, n * 0.97, a, math.hypot(x1 - n / 2, y1 - n * 0.97), 4, 0)
        tips += [(n / 2 + (x1 - n / 2) * s, n * 0.97 + (y1 - n * 0.97) * s) for s in np.linspace(0.3, 1, 5)]
    if season == "Winter":
        return img
    palette = LEAF_COLOURS["Spring"] if season == "Spring" else LEAF_COLOURS[season][shape]
    # real leaf lengths (cm): aspen 6, birch 8, red oak 16, white oak 15, sugar maple 11, red maple 9, cottonwood 9
    length_cm = {"aspen": 6, "birch": 8, "redoak": 16, "whiteoak": 15, "sugarmaple": 11, "redmaple": 9, "cottonwood": 9}[shape]
    size = length_cm * n / (LEAF_CARD_M * 100) / 2
    if season == "Spring":
        size *= 0.75   # leaves still opening
    per_tip = int(np.clip(3 * (25 / size) ** 2, 3, 14))
    for (x, y) in tips:
        for _ in range(per_tip):
            cx, cy = x + rng.normal(0, 18), y + rng.normal(0, 18)
            col = palette[rng.integers(len(palette))]
            g = rng.uniform(0.85, 1.1)
            w = size * rng.uniform(0.85, 1.15)
            box = int(w * 3)
            leaf = Image.new("RGBA", (box, box), (0, 0, 0, 0))
            ld = ImageDraw.Draw(leaf)
            outline = [(box / 2 + px, box / 2 + py) for px, py in leaf_outline(shape, w, w)]
            ld.polygon(outline, fill=tuple(int(c * g * 0.8) for c in col) + (255,))
            inner = [(box / 2 + (px - box / 2) * 0.75, box / 2 + (py - box / 2) * 0.75 - 2) for px, py in outline]
            ld.polygon(inner, fill=tuple(min(255, int(c * g * 1.05)) for c in col) + (255,))
            ld.line([(box / 2, box / 2 + w), (box / 2, box / 2 - w)], fill=tuple(int(c * 0.6) for c in col) + (255,), width=2)
            leaf = leaf.filter(ImageFilter.SMOOTH).rotate(rng.uniform(0, 360))
            img.alpha_composite(leaf, (int(cx - box / 2) % (n - box), int(cy - box / 2) % (n - box)))
    return img


SCANNED = Path(__file__).resolve().parents[1] / "Assets" / "Textures" / "Scanned"
SCANNED_BARK = {"Lodgepole": "pine_bark", "Ponderosa": "pine_bark", "RedOak": "jolcham_oak_bark_01",
                "WhiteOak": "jolcham_oak_bark_01"}   # photo-scanned bark where we have a real match


WIND_TREE = {"wind.bend": 0.0004, "wind.flutter": 0.03}   # a 30 m crown's top sways ~0.35 m in a full gust
GROUND_MAP = {"groundBlend.map": "../../Terrain/mountainline/macro_basecolor.png",   # the terrain's colour map
              "groundBlend.mapMin": [-11520.0, -7680.0], "groundBlend.mapSize": [17280.0, 17280.0]}   # its terrain.json
# the same sway, so the leaves stay on their branches; the trunk's foot takes the ground's colour (Frostbite's blend)
WIND_WOOD = dict({"wind.bend": 0.0004, "wind.flutter": 0.0, "groundBlend.height": 0.6, "groundBlend.offset": 0.3}, **GROUND_MAP)
ROCK = dict({"groundBlend.height": 0.15, "groundBlend.offset": 0.3}, **GROUND_MAP)       # boulders: no wind


def write_material(name, values, enhanced=False, wind=None):
    """A material file; enhanced: the engine's EnhancedPBR type, which lets light through thin things (leaves); wind:
    our own wind type (Tools/make_wind_type.py, EnhancedPBR that the wind moves) with these wind values."""
    MAT.mkdir(parents=True, exist_ok=True)
    if wind:
        m = {"materialType": "../IHTypes/IHWind.materialtype", "materialTypeVersion": 6,
             "propertyValues": dict(values, **wind)}
        (MAT / f"{name}.material").write_text(json.dumps(m, indent=4) + "\n")
        return
    kind = "EnhancedPBR" if enhanced else "StandardPBR"
    m = {"materialType": f"@gemroot:Atom_Feature_Common@/Assets/Materials/Types/{kind}.materialtype",
         "materialTypeVersion": 6 if enhanced else 5, "propertyValues": values}
    (MAT / f"{name}.material").write_text(json.dumps(m, indent=4) + "\n")


FOLIAGE = {"opacity.mode": "Cutout", "opacity.alphaSource": "Packed", "opacity.factor": 0.5,
           "general.doubleSided": True, "roughness.factor": 0.92, "metallic.factor": 0.0,
           # needles and leaves are dark: at the engine's usual shine their reflection of the brown ground and the sun
           # outshone their own colour and whole sprays came out tan-orange
           "specularF0.factor": 0.12,
           # sunlight comes through leaves and needles (why a real crown glows rather than going black inside), kept
           # gentle and yellow-green like real backlit needles
           "subsurfaceScattering.transmissionMode": "ThinObject", "subsurfaceScattering.thickness": 0.15,
           "subsurfaceScattering.transmissionTint": [0.32, 0.5, 0.12], "subsurfaceScattering.transmissionScale": 0.6,
           # the engine fades light coming through by the scatter colour, per channel: any colour other than white
           # loses blue first and turned sunlit cards orange (its skin default red-orange)
           "subsurfaceScattering.scatterColor": [1.0, 1.0, 1.0]}


SHADES = (1.0, 0.82, 0.66, 0.52)   # foliage cards from the sunlit outside of a crown to its shaded heart


def shade_atlas(img):
    """The card picture four times side by side, each darker: a crown's inner cards use the darker copies (see
    shade_cards), so a tree is dark inside and bright at its edges, as real crowns are (light can't get in), with
    one material and no extra cost."""
    from PIL import Image
    img = img.convert("RGBA")
    w, h = img.size
    out = Image.new("RGBA", (w * len(SHADES), h))
    a = np.asarray(img).astype(np.float32)
    # Fill the see-through pixels with the colour of the needles/leaves next to them, outwards: the engine's smaller
    # mip levels average them in, and left black they give every tree a brown-black fringe from a distance.
    from scipy.ndimage import distance_transform_edt
    solid = a[..., 3] > 8
    if solid.any() and not solid.all():
        _, (iy, ix) = distance_transform_edt(~solid, return_indices=True)
        a[..., :3] = np.where(solid[..., None], a[..., :3], a[iy, ix, :3])
    for k, f in enumerate(SHADES):
        b = a.copy()
        b[..., :3] *= f
        out.paste(Image.fromarray(b.clip(0, 255).astype(np.uint8)), (k * w, 0))
    return out


def shade_cards(leaf, H):
    """Moves each foliage card onto its shade in the atlas: deeper inside the crown and lower down is darker."""
    if not leaf.f:
        return
    V = np.array(leaf.v)
    cents = np.array([V[list(f)].mean(0) for f in leaf.f])
    r = np.hypot(cents[:, 0], cents[:, 1])
    z = cents[:, 2]
    bins = np.clip((z / max(H, 1e-3) * 12).astype(int), 0, 12)
    rmax = np.zeros(13)
    for b in range(13):
        sel = r[bins == b]
        rmax[b] = np.percentile(sel, 90) if len(sel) else 1.0
    depth = 1.0 - np.clip(r / np.maximum(rmax[bins], 0.3), 0, 1)       # 0 at the outside, 1 at the trunk
    below = 1.0 - np.clip(z / max(H, 1e-3), 0, 1)                       # low cards get less sky
    occl = np.clip(depth * 0.85 + below * 0.45 - 0.15, 0, 0.999)
    level = (occl * len(SHADES)).astype(int)
    uv = [list(t) for t in leaf.uv]
    for k, f in enumerate(leaf.f):
        for i in f:
            u, v = leaf.uv[i]
            uv[i] = ((level[k] + min(max(u, 0.0), 1.0)) / len(SHADES), v)
    leaf.uv = [tuple(t) for t in uv]


def foliage_texture(kind, season):
    """The texture a kind's foliage wears in a season (file stem)."""
    s = SPECIES[kind]
    if s.get("fern"):
        return {"Spring": "fern_green", "Summer": "fern_green", "Autumn": "fern_autumn", "Winter": "fern_dead"}[season]
    if s["conifer"]:
        return f"needles_{s['needles']}" + ("_snow" if season == "Winter" else "")
    return f"leaves_{s['leaves']}_{season.lower()}" if season != "Winter" else f"twigs_{s['leaves']}"


def textures():
    rng = np.random.default_rng(1871)
    TEX.mkdir(parents=True, exist_ok=True)
    for old in TEX.glob("*.png"):
        if not old.name.startswith("far_"):    # the far stand-ins are make_impostors.py's
            old.unlink()
    for old in MAT.glob("*.material"):
        if not old.name.startswith("FarTrees"):
            old.unlink()
    done = set()
    for kind, s in SPECIES.items():
        if s.get("boulder"):
            size = float((SCANNED / SCANNED_ROCK / "size.txt").read_text())
            write_material(f"Bark{kind}", {
                "baseColor.textureMap": f"../../Textures/Scanned/{SCANNED_ROCK}/{SCANNED_ROCK}_diff.png",
                "normal.textureMap": f"../../Textures/Scanned/{SCANNED_ROCK}/{SCANNED_ROCK}_nor.png",
                "roughness.textureMap": f"../../Textures/Scanned/{SCANNED_ROCK}/{SCANNED_ROCK}_rough.png",
                "occlusion.diffuseTextureMap": f"../../Textures/Scanned/{SCANNED_ROCK}/{SCANNED_ROCK}_ao.png",
                "metallic.factor": 0.0, "uv.tileU": round(1.0 / size, 4), "uv.tileV": round(1.0 / size, 4)}, wind=ROCK)
            continue
        if s.get("log") or s.get("stump"):
            size = float((SCANNED / "pine_bark" / "size.txt").read_text())
            write_material(f"Bark{kind}", {
                "baseColor.textureMap": "../../Textures/Scanned/pine_bark/pine_bark_diff.png",
                "normal.textureMap": "../../Textures/Scanned/pine_bark/pine_bark_nor.png",
                "roughness.textureMap": "../../Textures/Scanned/pine_bark/pine_bark_rough.png",
                "occlusion.diffuseTextureMap": "../../Textures/Scanned/pine_bark/pine_bark_ao.png",
                # a fallen trunk is grey and weathered, not the living tree's orange
                "baseColor.color": [0.62, 0.6, 0.56, 1.0], "baseColor.textureBlendMode": "Multiply",
                "metallic.factor": 0.0, "uv.tileU": round(0.5 / size, 4), "uv.tileV": round(2.0 / size, 4)},
                wind=dict({"groundBlend.height": 0.25, "groundBlend.offset": 0.0}, **GROUND_MAP))
            continue
        if s.get("fern"):
            for stem, colours in (("fern_green", [(58, 104, 38), (70, 118, 44)]), ("fern_autumn", [(176, 128, 56), (150, 98, 44)]),
                                  ("fern_dead", [(110, 84, 58), (96, 74, 52)])):
                if stem not in done:
                    shade_atlas(fern_card(colours, rng)).save(TEX / f"{stem}.png")
                    done.add(stem)
            for season in SEASONS:
                write_material(f"Foliage{kind}{season}", dict(FOLIAGE, **{
                    "baseColor.textureMap": f"../../Textures/Trees/{foliage_texture(kind, season)}.png"}), enhanced=True,
                    wind={"wind.bend": 0.06, "wind.flutter": 0.02})
            continue
        if s.get("shrub"):
            # shrubs share a tree's bark and foliage pictures (juniper the spruce's blue-green needles,
            # serviceberry the aspen's small round leaves), with their own materials so seasons swap the same way
            write_material(f"Bark{kind}", {"baseColor.textureMap": f"../../Textures/Trees/bark_{s['bark']}.png",
                                           "normal.textureMap": f"../../Textures/Trees/bark_{s['bark']}_normal.png",
                                           "roughness.factor": 0.9, "metallic.factor": 0.0}, wind=WIND_WOOD)
            for season in SEASONS:
                write_material(f"Foliage{kind}{season}", dict(FOLIAGE, **{
                    "baseColor.textureMap": f"../../Textures/Trees/{foliage_texture(kind, season)}.png"}), enhanced=True,
                    wind=WIND_TREE)
            continue
        col, nrm = bark(s["bark"], rng)
        col.save(TEX / f"bark_{s['bark']}.png")
        nrm.save(TEX / f"bark_{s['bark']}_normal.png")
        scanned = SCANNED_BARK.get(kind)
        if scanned and (SCANNED / scanned / f"{scanned}_diff.png").exists():
            # photo-scanned bark (Tools/get_scanned_textures.py), at its real size: the trunk's UVs run one unit per
            # 0.5 m round and per 2 m up (see tube()), the scan is about 2 m across
            size = float((SCANNED / scanned / "size.txt").read_text())
            write_material(f"Bark{kind}", {
                "baseColor.textureMap": f"../../Textures/Scanned/{scanned}/{scanned}_diff.png",
                "normal.textureMap": f"../../Textures/Scanned/{scanned}/{scanned}_nor.png",
                "roughness.textureMap": f"../../Textures/Scanned/{scanned}/{scanned}_rough.png",
                "occlusion.diffuseTextureMap": f"../../Textures/Scanned/{scanned}/{scanned}_ao.png",
                "metallic.factor": 0.0, "uv.tileU": round(0.5 / size, 4), "uv.tileV": round(2.0 / size, 4)}, wind=WIND_WOOD)
        else:
            write_material(f"Bark{kind}", {"baseColor.textureMap": f"../../Textures/Trees/bark_{s['bark']}.png",
                                           "normal.textureMap": f"../../Textures/Trees/bark_{s['bark']}_normal.png",
                                           "roughness.factor": 0.9, "metallic.factor": 0.0}, wind=WIND_WOOD)
        for season in SEASONS:
            stem = foliage_texture(kind, season)
            if stem not in done:
                if s["conifer"]:
                    card_img = needle_card(s["needles"], rng, snow=season == "Winter")
                else:
                    card_img = leaf_card(s["leaves"], season, rng)
                shade_atlas(card_img).save(TEX / f"{stem}.png")
                done.add(stem)
            write_material(f"Foliage{kind}{season}", dict(FOLIAGE, **{"baseColor.textureMap": f"../../Textures/Trees/{stem}.png"}),
                           enhanced=True, wind=WIND_TREE)
    print("written textures and materials for", len(SPECIES), "kinds")


# ---------------------------------------------------------------- growing

class Part:
    """Vertices, faces, UVs and normals of one part of a tree (wood or foliage)."""

    def __init__(self):
        self.v, self.f, self.uv, self.n = [], [], [], []
        self.pieces = []   # (first face, end face, thickest radius) of each tube, for the lower levels of detail

    def add(self, verts, faces, uvs, normals):
        base = len(self.v)
        self.v += [tuple(map(float, p)) for p in verts]
        self.uv += [tuple(map(float, t)) for t in uvs]
        self.n += [tuple(map(float, x)) for x in normals]
        self.f += [tuple(base + i for i in face) for face in faces]


def tube(part, path, radii, sides, v_per_m=0.5):
    path = np.asarray(path, float)
    rings = []
    for i, p in enumerate(path):
        d = path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)]
        d /= np.linalg.norm(d) + 1e-9
        a = np.cross(d, [0, 0, 1]) if abs(d[2]) < 0.95 else np.cross(d, [1, 0, 0])
        a /= np.linalg.norm(a)
        b = np.cross(d, a)
        rings.append([(p + radii[i] * (math.cos(t) * a + math.sin(t) * b), math.cos(t) * a + math.sin(t) * b)
                      for t in np.linspace(0, 2 * math.pi, sides + 1)])
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    verts, uvs, normals, faces = [], [], [], []
    for i, ring in enumerate(rings):
        wraps = max(1.0, round(2 * math.pi * max(radii[i], 0.02) / 0.5))
        for j, (p, n) in enumerate(ring):
            verts.append(p)
            normals.append(n)
            uvs.append((j / sides * wraps, length[i] * v_per_m))
    for i in range(len(rings) - 1):
        for j in range(sides):
            a, b = i * (sides + 1) + j, (i + 1) * (sides + 1) + j
            faces.append((a, a + 1, b + 1, b))
    first = len(part.f)
    part.add(verts, faces, uvs, normals)
    part.pieces.append((first, len(part.f), float(max(radii))))


def card(part, base, along, width_dir, length, width, normal):
    """A foliage card from `base` out along `along`; its normals are the given one (out from the crown), so the
    crown shades softly as a mass of needles or leaves, not as flat boards."""
    along, width_dir = np.asarray(along, float), np.asarray(width_dir, float)
    along /= np.linalg.norm(along) + 1e-9
    width_dir /= np.linalg.norm(width_dir) + 1e-9
    base = np.asarray(base, float)
    p = [base - width_dir * width / 2, base + width_dir * width / 2,
         base + along * length + width_dir * width / 2, base + along * length - width_dir * width / 2]
    part.add(p, [(0, 1, 2, 3)], [(0, 0), (1, 0), (1, 1), (0, 1)], [normal] * 4)


def crown_normal(p, centre, up=0.35):
    n = np.asarray(p, float) - centre
    n[2] *= 0.6
    n = n / (np.linalg.norm(n) + 1e-9) + np.array([0, 0, up])
    return n / np.linalg.norm(n)


def grow_shrub(s, rng):
    """A shrub: several stems from one root fanning up and out, foliage clusters along their outer parts and a skin of
    cards over a rounded crown wider than it is tall."""
    wood, leaf = Part(), Part()
    H = rng.uniform(*s["H"])
    R = H * s["spread"] / 2
    centre = np.array([0, 0, H * 0.5])
    tips = []
    for k in range(int(rng.integers(*s["stems"]))):
        a = k / s["stems"][0] * 2 * math.pi + rng.normal(0, 0.4)
        base = np.array([rng.normal(0, 0.06), rng.normal(0, 0.06), -0.05])
        out = R * rng.uniform(0.5, 1.0)
        tip = np.array([math.cos(a) * out, math.sin(a) * out, H * rng.uniform(0.55, 1.0)])
        mid = base + (tip - base) * 0.45 + np.array([0, 0, H * 0.12])
        tube(wood, [base, mid, tip], [0.03, 0.02, 0.01], 4, 1.0)
        tips.append((base, mid, tip))
    lo, hi = s["cluster"]
    for k in range(int(len(tips) * 6 * s["fill"])):
        b, m, t = tips[k % len(tips)]
        p = m + (t - m) * rng.uniform(0.0, 1.1) + rng.normal(0, 0.12, 3)
        nrm = crown_normal(p, centre)
        size = rng.uniform(lo, hi)
        d = nrm + rng.normal(0, 0.3, 3)
        w = np.cross(d, [0, 0, 1]) + 1e-3
        card(leaf, p - d / np.linalg.norm(d) * size * 0.4, d, w, size, size, nrm)
        card(leaf, p - d / np.linalg.norm(d) * size * 0.4, d, np.cross(d, w), size, size, nrm)
    for _ in range(int(60 * s["fill"] * max(1.0, R))):
        a = rng.uniform(0, 2 * math.pi)
        e = rng.uniform(-0.1, 1.0)                     # from just above the ground to the top
        p = np.array([math.cos(a) * R * math.cos(e * 1.2) * rng.uniform(0.7, 1.0),
                      math.sin(a) * R * math.cos(e * 1.2) * rng.uniform(0.7, 1.0), H * (0.15 + 0.8 * max(e, 0))])
        nrm = crown_normal(p, centre)
        size = rng.uniform(lo, hi)
        w = np.cross(nrm, [0, 0, 1]) + 1e-3
        card(leaf, p - nrm * size * 0.3, nrm + rng.normal(0, 0.25, 3), w, size, size, nrm)
    shade_cards(leaf, H)
    return wood, leaf, H


def grow_deadwood(s, rng):
    """A fallen trunk lying along x, half sunk in the duff, with broken branch stubs; or a stump with a sawn or broken
    top. Ends are closed (the cut wood shows the bark texture, darker)."""
    wood = Part()
    if s.get("log"):
        L = rng.uniform(*s["H"])
        r0 = rng.uniform(0.14, 0.34)
        xs = np.linspace(-L / 2, L / 2, 8)
        path = [(x, 0.03 * math.sin(x * 0.9), r0 * 0.55 + 0.02 * rng.normal()) for x in xs]
        radii = [r0 * (1.0 - 0.35 * (x + L / 2) / L) for x in xs]
        tube(wood, path, radii, 9)
        for x in rng.uniform(-L / 3, L / 2.2, int(rng.integers(2, 6))):   # stubs of branches, snapped off
            a = rng.uniform(0, 2 * math.pi)
            base = np.array([x, 0.0, r0 * 0.55])
            tip = base + np.array([0.15, math.cos(a), max(0.2, math.sin(a))]) * rng.uniform(0.25, 0.6)
            tube(wood, [base, tip], [r0 * 0.22, 0.02], 5, 1.0)
        H = r0 * 1.1
        ends = ((path[0], radii[0], -1), (path[-1], radii[-1], 1))
    else:
        H = rng.uniform(*s["H"])
        r0 = rng.uniform(0.2, 0.42)
        tube(wood, [(0, 0, -0.1), (0, 0, H * 0.5), (0, 0, H)], [r0 * 1.25, r0 * 1.05, r0], 10)
        ends = (((0, 0, H), r0, 2),)
    for c, r, way in ends:   # close the ends with a fan (a cut face)
        c = np.array(c, float)
        n = 10
        ring = [c + r * (np.array([0, math.cos(t), math.sin(t)]) if abs(way) == 1 else np.array([math.cos(t), math.sin(t), 0]))
                for t in np.linspace(0, 2 * math.pi, n, endpoint=False)]
        normal = (np.array([way, 0, 0]) if abs(way) == 1 else np.array([0, 0, 1.0]))
        verts = [c] + ring
        faces = [(0, 1 + i, 1 + (i + 1) % n) if way > 0 else (0, 1 + (i + 1) % n, 1 + i) for i in range(n)]
        wood.add([tuple(v) for v in verts], faces, [(0.5, 0.5)] + [(0.5 + 0.2 * math.cos(t), 0.5 + 0.2 * math.sin(t))
                 for t in np.linspace(0, 2 * math.pi, n, endpoint=False)], [tuple(normal)] * (n + 1))
    return wood, Part(), H


def grow_fern(s, rng):
    """A bracken clump: fronds arching out and over from one root, each a few cards along its curve."""
    leaf = Part()
    H = rng.uniform(*s["H"])
    for k in range(int(rng.integers(7, 13))):
        a = k * 2.39996 + rng.normal(0, 0.3)
        out = np.array([math.cos(a), math.sin(a), 0.0])
        side = np.array([-math.sin(a), math.cos(a), 0.0])
        L = H * rng.uniform(0.75, 1.25)
        rise, segs = rng.uniform(0.9, 1.4), 3
        pts = [np.array([0, 0, 0.0]) + out * (L * t) * 0.85 + np.array([0, 0, L * (rise * t - 0.95 * rise * t * t)])
               for t in np.linspace(0, 1, segs + 1)]
        for i in range(segs):
            along = pts[i + 1] - pts[i]
            normal = np.cross(along, side)
            normal = normal / (np.linalg.norm(normal) + 1e-9)
            if normal[2] < 0:
                normal = -normal
            # each card shows its part of the frond: v from i/segs to (i+1)/segs
            base = len(leaf.v)
            w = L * 0.55 * (1.1 - i / segs * 0.5)
            p0, p1 = pts[i], pts[i + 1]
            quad = [p0 - side * w / 2, p0 + side * w / 2, p1 + side * w / 2, p1 - side * w / 2]
            v0, v1 = i / segs, (i + 1) / segs
            leaf.add([tuple(q) for q in quad], [(0, 1, 2, 3)], [(0, v0), (1, v0), (1, v1), (0, v1)], [tuple(normal)] * 4)
    shade_cards(leaf, H)
    return Part(), leaf, H


def icosphere(subdivisions):
    t = (1 + 5 ** 0.5) / 2
    V = [np.array(v, float) for v in ((-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t),
                                      (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1))]
    V = [v / np.linalg.norm(v) for v in V]
    F = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6),
         (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7),
         (9, 8, 1)]
    for _ in range(subdivisions):
        cache, F2 = {}, []

        def midpoint(a, b):
            key = (min(a, b), max(a, b))
            if key not in cache:
                m = V[a] + V[b]
                V.append(m / np.linalg.norm(m))
                cache[key] = len(V) - 1
            return cache[key]
        for a, b, c in F:
            ab, bc, ca = midpoint(a, b), midpoint(b, c), midpoint(c, a)
            F2 += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        F = F2
    return np.array(V), F


def boulder_levels(s, rng):
    """A boulder: a lumpy, flattened rock sunk into the ground, photo-scanned rock at its real size (UVs in metres
    round and up); the same lumps at three levels of detail (1280, 320 and 80 triangles). Returns ([Part], size)."""
    D = rng.uniform(*s["H"])
    axes = D / 2 * np.array([rng.uniform(0.9, 1.3), rng.uniform(0.7, 1.0), rng.uniform(0.45, 0.75)])
    lumps = []
    for k, (n, amp) in enumerate(((5, 0.18), (14, 0.07))):
        for _ in range(n):
            d = rng.normal(0, 1, 3)
            lumps.append((d / np.linalg.norm(d), amp * rng.choice([-1, 1]), 0.6 if k == 0 else 0.85, 0.4 if k == 0 else 0.15))
    parts = []
    for sub in (3, 2, 1):
        U, F = icosphere(sub)
        bump = sum(amp * np.clip(U @ d - edge, 0, None) / width for d, amp, edge, width in lumps)
        P = U * (1 + bump)[:, None] * axes
        P[:, 2] -= axes[2] * 0.15        # bedded in a little (the forest also sets every stem 0.3 m down)
        N = U / axes
        N /= np.linalg.norm(N, axis=1, keepdims=True)
        uv = np.c_[np.arctan2(U[:, 1], U[:, 0]) / (2 * math.pi) * (2 * math.pi * axes[:2].mean()), P[:, 2]]
        part = Part()
        part.add([tuple(p) for p in P], F, [tuple(x) for x in uv], [tuple(n) for n in N])
        parts.append(part)
    return parts, D


def grow(kind, seed):
    """One tree standing at the origin: (wood, foliage, height)."""
    s = SPECIES[kind]
    rng = np.random.default_rng(seed)
    if s.get("shrub"):
        return grow_shrub(s, rng)
    if s.get("boulder"):
        parts, D = boulder_levels(s, rng)
        return parts[0], Part(), D
    if s.get("log") or s.get("stump"):
        return grow_deadwood(s, rng)
    if s.get("fern"):
        return grow_fern(s, rng)
    wood, leaf = Part(), Part()
    H = rng.uniform(*s["H"])
    r0 = H / s["slender"]
    cb = H * rng.uniform(*s["crown_base"])
    stems = 1 if "stems" not in s else int(rng.integers(s["stems"][0], s["stems"][1] + 1))
    for stem in range(stems):
        lean = rng.normal(0, 0.015, 2)
        if stems > 1:   # birch clumps: stems leaning apart from one root
            lean = lean + np.array([math.cos(stem * 2.1), math.sin(stem * 2.1)]) * 0.06
        h = H * (1 if stem == 0 else rng.uniform(0.75, 0.95))
        zs = np.linspace(0, h, int(h) + 2)
        trunk = [(lean[0] * z + 0.06 * math.sin(z * 0.7 + seed), lean[1] * z, z) for z in zs]
        rad = [max(0.03, (r0 if stem == 0 else r0 * 0.75) * (1 - z / h) ** 0.8 + (0.3 * r0 if z < 0.7 else 0)) for z in zs]
        tube(wood, trunk, rad, 8 if r0 > 0.15 else 6)
        at = lambda z, trunk=trunk: np.array(trunk[min(int(z), len(trunk) - 1)], float) + np.array([0, 0, z - int(z)])
        centre = np.array([lean[0] * (cb + h) / 2, lean[1] * (cb + h) / 2, (cb + h) / 2])
        if s["conifer"]:
            z = cb
            while z < h - 0.8:
                f = (z - cb) / max(h - cb, 1)
                L = s["crown"](f) * H + 0.3
                droop = s["droop"][0] + (s["droop"][1] - s["droop"][0]) * f
                for _ in range(int(rng.integers(*s["per_whorl"]))):
                    if rng.uniform() > s["density"]:
                        continue
                    a = rng.uniform(0, 2 * math.pi)
                    out = np.array([math.cos(a), math.sin(a), droop + rng.normal(0, 0.07)])
                    out /= np.linalg.norm(out)
                    base = at(z)
                    tip = base + out * L
                    if L > 1.0:
                        tube(wood, [base, tip], [max(0.025, r0 * 0.22 * (1 - f)), 0.012], 4, 1.0)
                    side = np.array([-math.sin(a), math.cos(a), 0.0])
                    nrm = crown_normal(tip, centre)
                    seg = NEEDLE_CARD_M[s["needles"]]
                    t = 0.0
                    while t < L:
                        # a card for each stretch of the branch, a little wider toward the trunk
                        w = seg * s["spray_w"] * (0.75 + 0.35 * (1 - t / L))
                        p = base + out * t
                        card(leaf, p, out, side, seg * 1.05, w, nrm)
                        card(leaf, p, out, side * 0.5 + np.array([0, 0, 0.85]), seg, w * 0.8, nrm)
                        # fuller (the owner, Dec 7: thin and sparse up close): the other tilt, and side sprays
                        # reaching forward off the branch, so a branch reads as a mass of needles from any side
                        card(leaf, p, out, side * 0.5 - np.array([0, 0, 0.85]), seg * 0.9, w * 0.7, nrm)
                        if rng.uniform() < 0.6 and t < L * 0.85:
                            for sgn in (-1.0, 1.0):
                                lat = out * 0.6 + side * sgn * 0.8 + np.array([0, 0, droop * 0.3])
                                card(leaf, p, lat, np.cross(lat, [0, 0, 1]) + 1e-3, seg * 0.9, w * 0.7, nrm)
                        t += seg * 0.8
                    if s.get("tufts"):
                        # ponderosa: big tufts of long needles at the branch ends
                        for _ in range(6):
                            d = out + rng.normal(0, 0.45, 3)
                            card(leaf, tip - d * 0.3 - out * rng.uniform(0, 1.5), d, np.cross(d, [0, 0, 1]) + 1e-3, 1.5, 1.5, nrm)
                z += s["whorl"] * rng.uniform(0.8, 1.2)
            top = at(h - 1.0)
            for side in ((1, 0, 0), (0, 1, 0)):
                card(leaf, top, (0, 0, 1), side, 1.2, 0.7, np.array([0, 0, 1.0]))
        else:
            # limbs: from the trunk inside the crown out to the crown's edge; excurrent kinds keep their trunk to the
            # top, the others split into a few big limbs that carry the crown
            limbs = int(rng.integers(*s["limbs"])) if stem == 0 else max(4, int(rng.integers(*s["limbs"])) // 2)
            tips = []
            for li in range(limbs):
                if s["excurrent"]:
                    z = cb + (h - cb) * (li + rng.uniform(0, 1)) / limbs
                else:
                    z = cb + (h - cb) * rng.uniform(0.0, 0.35)
                f = (z - cb) / max(h - cb, 1)
                a = rng.uniform(0, 2 * math.pi) if s["excurrent"] else (li / limbs) * 2 * math.pi + rng.normal(0, 0.3)
                base = at(z)
                reach = s["crown"](min(0.95, f + 0.15)) * H
                if s["excurrent"]:
                    out = np.array([math.cos(a), math.sin(a), s["rise"]])
                    out /= np.linalg.norm(out)
                    tip = base + out * reach * 1.1
                    mid = (base + tip) / 2 + np.array([0, 0, 0.15 * reach])
                    if kind == "Birch":
                        tip = tip + np.array([0, 0, -0.25 * reach])   # birch twigs hang
                else:
                    # a big limb rising and spreading to the crown's edge, high up
                    zt = cb + (h - cb) * rng.uniform(0.55, 0.9)
                    rt = s["crown"]((zt - cb) / (h - cb)) * H * rng.uniform(0.7, 0.95)
                    tip = np.array([centre[0] + math.cos(a) * rt, centre[1] + math.sin(a) * rt, zt])
                    mid = base + (tip - base) * 0.5 + np.array([0, 0, -0.08 * (h - cb)]) * (1 - s["rise"])
                rl = r0 * (0.32 if s["excurrent"] else 0.55)
                tube(wood, [base, mid, tip], [max(0.03, rl), max(0.02, rl * 0.6), 0.02], 5, 1.0)
                tips.append((base, mid, tip))
                # side branches off each limb, to fill the crown out
                for _ in range(2 if s["excurrent"] else 5):
                    p0 = mid + (tip - mid) * rng.uniform(-0.6, 0.6)
                    d = rng.normal(0, 1, 3)
                    d[2] = abs(d[2]) * 0.5
                    d /= np.linalg.norm(d)
                    p1 = p0 + d * reach * rng.uniform(0.3, 0.5)
                    tube(wood, [p0, p1], [max(0.015, rl * 0.3), 0.01], 4, 1.0)
                    tips.append((p0, (p0 + p1) / 2, p1))
            # leaf clusters on the branches' outer parts, as dense as the kind is
            lo, hi = s["cluster"]
            for k in range(int(len(tips) * 7 * s["fill"])):
                b, m, t = tips[k % len(tips)]
                p = m + (t - m) * rng.uniform(0.1, 1.15) + rng.normal(0, 0.35, 3)
                nrm = crown_normal(p, centre)
                size = rng.uniform(lo, hi)
                d = nrm + rng.normal(0, 0.3, 3)
                w = np.cross(d, [0, 0, 1]) + 1e-3
                card(leaf, p - d / np.linalg.norm(d) * size * 0.4, d, w, size, size, nrm)
                card(leaf, p - d / np.linalg.norm(d) * size * 0.4, d, np.cross(d, w), size, size, nrm)
            # and the crown's skin, so it reads as a full crown from a distance
            for _ in range(int(400 * s["fill"] * (H / 18) ** 2)):
                f = rng.uniform(0.05, 0.97)
                z = cb + f * (h - cb)
                a = rng.uniform(0, 2 * math.pi)
                r = s["crown"](f) * H * rng.uniform(0.55, 1.0) ** 0.5
                p = np.array([centre[0] + math.cos(a) * r, centre[1] + math.sin(a) * r, z])
                nrm = crown_normal(p, centre)
                size = rng.uniform(lo, hi)
                w = np.cross(nrm, [0, 0, 1]) + 1e-3
                card(leaf, p - nrm * size * 0.3, nrm + rng.normal(0, 0.25, 3), w, size, size, nrm)
    shade_cards(leaf, H)
    return wood, leaf, H


LOD_KEEP = (0.3, 0.08)          # share of foliage cards each lower level keeps (made bigger to cover the same crown)
LOD_WOOD = (0.035, 0.11)        # the thinnest branch each lower level keeps, m radius


def lods(wood, leaf, seed):
    """The lower levels of detail of a tree, for far away: fewer, bigger foliage cards and only the thicker wood.
    Returns ([wood levels], [foliage levels]) as (verts, faces, uvs, normals)."""
    rng = np.random.default_rng(seed)
    pick = rng.random(len(leaf.f))
    wl, fl = [], []
    for keep, rmin in zip(LOD_KEEP, LOD_WOOD):
        v, f, uv, n = [], [], [], []
        for k, face in enumerate(leaf.f):
            if pick[k] >= keep:
                continue
            quad = np.array([leaf.v[i] for i in face])
            c = quad.mean(0)
            grow_by = 1.0 / math.sqrt(keep) * 0.8   # a little less than the full area: far crowns look see-through
            base = len(v)
            v += [tuple(c + (q - c) * grow_by) for q in quad]
            uv += [leaf.uv[i] for i in face]
            n += [leaf.n[i] for i in face]
            f.append(tuple(range(base, base + len(face))))
        fl.append((v, f, uv, n))
        faces = [face for a, b, r in wood.pieces if r >= rmin for face in wood.f[a:b]]
        wl.append((wood.v, faces, wood.uv, wood.n))
    return wl, fl


def samples(only=None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import make_world as mw
    made = []
    for k, kind in enumerate(KINDS):
        if only and kind not in only:
            continue
        for n in range(3):
            if SPECIES[kind].get("boulder"):
                parts, H = boulder_levels(SPECIES[kind], np.random.default_rng(100 * k + n))
                wood, leaf = parts[0], Part()
                wl, fl = [(p.v, p.f, p.uv, p.n) for p in parts[1:]], []
            else:
                wood, leaf, H = grow(kind, 100 * k + n)
                wl, fl = lods(wood, leaf, 100 * k + n)
            for part, what, low in ((wood, "Wood", wl), (leaf, "Foliage", fl)):
                if part.f:   # boulders have no foliage
                    mw.export("Trees", f"{kind}{n}_{what}", part.v, part.f, part.uv, smooth=True, normals=part.n, lods=low)
            made.append((kind, n, round(H, 1), len(wood.f) + len(leaf.f)))
    print("trees:", made)


if __name__ == "__main__":
    what = set(sys.argv[1:]) or {"textures", "samples"}
    if "textures" in what:
        textures()
    if "samples" in what:
        samples()
    if "ground" in what:      # just the shrubs, boulders and forest-floor kinds
        samples([k for k, v in SPECIES.items() if any(v.get(f) for f in ("shrub", "boulder", "log", "stump", "fern"))])
