"""The small things on the ground round the camera (the living ground plan): wildflower clumps, pebbles, and pine cones
with fallen twigs. Game/Forest.cpp scatters them with the grass, out to about 50 m: flowers in patches in the meadows
in spring and summer, pebbles, cones and twigs where the grass is thin (forest floor, stony ground).

Wildflowers of the Rocky Mountain meadows: arrowleaf balsamroot (yellow, broad leaves), lupine (purple spikes), yarrow
(white flat heads). Pebbles in the photo-scanned river stones at their real size; cones and twigs in pine bark.
usage: python3 Tools/make_litter.py   (Assets/Models/Litter/*, Assets/Textures/litter_flowers.png, materials)
Needs numpy, Pillow, and Blender's Python module (bpy) for the models."""
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_trees as mt   # noqa: E402
import make_world as mw   # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
TEX = ROOT / "Assets" / "Textures"
MAT = ROOT / "Assets" / "Materials"
SPECIES = ("balsamroot", "lupine", "yarrow")


def flower_picture(kind, rng, w=256, h=512):
    """One plant, side on, on a transparent card (base at the bottom): stem, leaves, flower head."""
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    leaf = (64, 104, 44, 255) if kind != "balsamroot" else (92, 118, 70, 255)   # balsamroot's leaves are grey-green
    stems = {"balsamroot": 3, "lupine": 2, "yarrow": 3}[kind]
    for s in range(stems):
        x0 = w / 2 + rng.normal(0, 14)
        top = h * rng.uniform(0.12, 0.3)
        x1 = x0 + rng.normal(0, 20)
        d.line([(x0, h), (x1, top)], fill=(70, 98, 46, 255), width=4)
        if kind == "balsamroot":   # big arrow-shaped leaves at the base, a yellow daisy on top
            for side in (-1, 1):
                d.polygon([(x0, h - 10), (x0 + side * 60, h - 150), (x0 + side * 20, h - 60)], fill=leaf)
            for k in range(14):
                a = k / 14 * 2 * math.pi
                d.ellipse([x1 + 26 * math.cos(a) - 9, top + 12 * math.sin(a) - 5, x1 + 26 * math.cos(a) + 9, top + 12 * math.sin(a) + 5],
                          fill=(238, 196, 40, 255))
            d.ellipse([x1 - 10, top - 6, x1 + 10, top + 6], fill=(150, 104, 30, 255))
        elif kind == "lupine":     # palm-like leaves low down, a tapering spike of purple-blue pea flowers
            for k in range(7):
                a = -math.pi / 2 + (k - 3) * 0.35
                d.line([(x0, h - 90), (x0 + 50 * math.cos(a), h - 90 + 50 * math.sin(a))], fill=leaf, width=7)
            for k in range(16):
                t = k / 16
                y = top + t * (h - top) * 0.45
                r = 6 + 9 * t
                for side in (-1, 1):
                    d.ellipse([x1 + side * r - 6, y - 5, x1 + side * r + 6, y + 5], fill=(110 + int(rng.integers(0, 30)), 80, 196, 255))
        else:                      # yarrow: feathery leaves, a flat head of many small white flowers
            for k in range(5):
                y = h - 60 - k * 50
                for side in (-1, 1):
                    d.line([(x0 + (x1 - x0) * (1 - y / h), y), (x0 + side * 30, y - 20)], fill=leaf, width=3)
            for k in range(30):
                px, py = x1 + rng.normal(0, 18), top + rng.normal(0, 5)
                d.ellipse([px - 5, py - 4, px + 5, py + 4], fill=(236, 234, 222, 255))
    return img


def textures():
    rng = np.random.default_rng(31)
    atlas = Image.new("RGBA", (256 * len(SPECIES), 512))
    for k, kind in enumerate(SPECIES):
        atlas.paste(flower_picture(kind, rng), (256 * k, 0))
    atlas.save(TEX / "litter_flowers.png")
    wind = {"wind.bend": 0.3, "wind.flutter": 0.012}
    mats = {
        "LitterFlowers": dict({"baseColor.textureMap": "../Textures/litter_flowers.png", "opacity.mode": "Cutout",
                               "opacity.alphaSource": "Packed", "opacity.factor": 0.5, "general.doubleSided": True,
                               "roughness.factor": 0.85, "specularF0.factor": 0.15, "metallic.factor": 0.0}, **wind),
        "LitterRock": {"baseColor.textureMap": "../Textures/Scanned/river_small_rocks/river_small_rocks_diff.png",
                       "normal.textureMap": "../Textures/Scanned/river_small_rocks/river_small_rocks_nor.png",
                       "roughness.factor": 0.85, "metallic.factor": 0.0, "uv.tileU": 2.0, "uv.tileV": 2.0},
        "LitterWood": {"baseColor.textureMap": "../Textures/Scanned/pine_bark/pine_bark_diff.png",
                       "normal.textureMap": "../Textures/Scanned/pine_bark/pine_bark_nor.png",
                       "baseColor.color": [0.55, 0.5, 0.44, 1.0], "baseColor.textureBlendMode": "Multiply",
                       "roughness.factor": 0.9, "metallic.factor": 0.0, "uv.tileU": 4.0, "uv.tileV": 4.0},
    }
    for name, values in mats.items():
        (MAT / f"{name}.material").write_text(json.dumps({"materialType": "IHTypes/IHWind.materialtype",
                                                           "materialTypeVersion": 6, "propertyValues": values}, indent=4) + "\n")


def flowers():
    for k, kind in enumerate(SPECIES):
        rng = np.random.default_rng(500 + k)
        part = mt.Part()
        for _ in range(int(rng.integers(4, 8))):
            r, a = math.sqrt(rng.random()) * 0.35, rng.uniform(0, 2 * math.pi)
            base = np.array([math.cos(a) * r, math.sin(a) * r, -0.02])
            hgt = rng.uniform(0.3, 0.7) * (1.3 if kind == "lupine" else 1.0)
            yaw = rng.uniform(0, math.pi)
            for turn in (0, math.pi / 2):   # crossed cards
                side = np.array([math.cos(yaw + turn), math.sin(yaw + turn), 0.0])
                quad = [base - side * hgt * 0.25, base + side * hgt * 0.25, base + side * hgt * 0.25 + [0, 0, hgt],
                        base - side * hgt * 0.25 + [0, 0, hgt]]
                u0, u1 = k / len(SPECIES), (k + 1) / len(SPECIES)
                part.add([tuple(q) for q in quad], [(0, 1, 2, 3)], [(u0, 0), (u1, 0), (u1, 1), (u0, 1)],
                         [(0.0, 0.0, 1.0)] * 4)
        mw.export("Litter", f"Flower{k}", part.v, part.f, part.uv, normals=part.n)


def pebbles():
    for n in range(3):
        rng = np.random.default_rng(600 + n)
        part = mt.Part()
        for _ in range(int(rng.integers(3, 8))):
            U, F = mt.icosphere(1)
            size = rng.uniform(0.04, 0.2)
            axes = size * np.array([1.0, rng.uniform(0.6, 0.9), rng.uniform(0.35, 0.6)])
            P = U * axes * (1 + 0.15 * rng.normal(size=(len(U), 1)))
            r, a = math.sqrt(rng.random()) * 0.5, rng.uniform(0, 2 * math.pi)
            P += [math.cos(a) * r, math.sin(a) * r, -axes[2] * 0.3]
            N = U / axes
            N /= np.linalg.norm(N, axis=1, keepdims=True)
            uv = P[:, :2] + rng.random(2)
            part.add([tuple(p) for p in P], F, [tuple(x) for x in uv], [tuple(x) for x in N])
        mw.export("Litter", f"Pebbles{n}", part.v, part.f, part.uv, smooth=True, normals=part.n)


def cones_and_twigs():
    for n in range(2):
        rng = np.random.default_rng(700 + n)
        part = mt.Part()
        for _ in range(int(rng.integers(2, 5))):   # twigs lying on the ground, a little bent
            a = rng.uniform(0, 2 * math.pi)
            c = rng.normal(0, 0.35, 2)
            L = rng.uniform(0.25, 0.8)
            d = np.array([math.cos(a), math.sin(a), 0.0])
            p0 = np.array([c[0], c[1], 0.01]) - d * L / 2
            mid = p0 + d * L / 2 + np.array([-d[1], d[0], 0]) * rng.normal(0, 0.05) + [0, 0, 0.01]
            mt.tube(part, [p0, mid, p0 + d * L], [0.008, 0.006, 0.004], 4, 2.0)
        for _ in range(int(rng.integers(2, 5))):   # pine cones: lumpy ellipsoids lying on their side
            U, F = mt.icosphere(1)
            L = rng.uniform(0.05, 0.1)
            axes = np.array([L, L * 0.45, L * 0.45])
            a = rng.uniform(0, 2 * math.pi)
            rot = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
            P = (U * axes * (1 + 0.12 * np.sign(np.sin(U[:, :1] * 40)))) @ rot.T
            c = rng.normal(0, 0.35, 2)
            P += [c[0], c[1], L * 0.35]
            N = (U / axes) @ rot.T
            N /= np.linalg.norm(N, axis=1, keepdims=True)
            part.add([tuple(p) for p in P], F, [tuple(x) for x in P[:, :2] * 4], [tuple(x) for x in N])
        mw.export("Litter", f"Debris{n}", part.v, part.f, part.uv, smooth=True, normals=part.n)


if __name__ == "__main__":
    textures()
    flowers()
    pebbles()
    cones_and_twigs()
    print("litter models and materials written")
