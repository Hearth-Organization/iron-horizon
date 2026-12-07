#!/usr/bin/env python3
"""Steam, smoke and dust puffs baked from real 3D billows (Dec 7; research: hearth-workspace
iron-horizon/research/2026-12-07-steam-exhaust, the owner: "steam from the steam engine looks like crap").

A real exhaust puff is a turbulent cloud: lumpy "cauliflower" billows on billows (sizes spread log-normally), a sharp
lumpy outline, brilliant on its sunny side and in its own shade on the other. A flat soft blur can't look like that,
so each picture here is made from a 3D cloud:

1. a cauliflower: a big ball with smaller balls on its surface, smaller again on theirs (three generations, each
   about half its parent), the whole thing broken up by noise so no two billows are alike;
2. looked through from the front, the light it stops at each point (Beer-Lambert: 1 - exp(-integral of sigma rho));
3. the surface the eye sees (where the light stopped reaches 1 - 1/e), its slope turned into a normal map, so the game's
   own lighting puts the sun on the billows and shade between them; and how deep each point sits in its cavities,
   darkening the colour there (light gets into the folds less).

16 frames in a 4 x 4 sheet, from a whisper (top left) to as thick as a puff gets: frame k blocks MEANS[k] of the light
on average over its square, so the game can pick the frame the puff's real dust or water says. Every frame is its own
cloud.

Writes Assets/Textures/puff_normal.png (shared) and, for each kind, Assets/Textures/puff_<kind>.png (its colour, the
cavities darker, and the alpha) and Assets/Materials/Puff<Kind>.material (the project's wind type with no wind: EnhancedPBR,
blended, the sun showing through thin parts as it does through a cloud).

Run: python3 Tools/make_exhaust.py
"""
from pathlib import Path
import json
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
CELL, GRID, N = 128, 4, 72          # picture size, sheet, the cloud's volume (N^3)
MEANS = [0.004 * (0.36 / 0.004) ** (k / 15.0) for k in range(GRID * GRID)]


def noise3(rng, n, scale):
    """smooth 3D noise: a coarse random grid trilinearly blown up"""
    m = int(np.ceil(n / scale)) + 2
    g = rng.random((m, m, m))
    c = np.arange(n) / scale
    i0 = c.astype(int)
    f = c - i0
    f = f * f * (3 - 2 * f)
    def lerp_axis(a, axis):
        idx0 = np.take(a, i0, axis=axis)
        idx1 = np.take(a, i0 + 1, axis=axis)
        shape = [1, 1, 1]
        shape[axis] = n
        w = f.reshape(shape)
        return idx0 * (1 - w) + idx1 * w
    a = lerp_axis(g, 0)
    a = lerp_axis(a, 1)
    a = lerp_axis(a, 2)
    return a


def cauliflower(rng):
    """a billowy 3D cloud in [-1, 1]^3: balls on balls on balls, soft edged, torn by noise"""
    balls = [(np.zeros(3), 0.5)]
    frontier = list(balls)
    for gen in range(3):
        nxt = []
        for (c, r) in frontier:
            for _ in range(rng.integers(4, 8) if gen < 2 else rng.integers(3, 6)):
                d = rng.normal(size=3)
                d /= np.linalg.norm(d)
                rr = r * rng.uniform(0.38, 0.62)
                cc = c + d * r * rng.uniform(0.8, 1.05)
                if np.max(np.abs(cc)) + rr < 0.98:
                    nxt.append((cc, rr))
        balls += nxt
        frontier = nxt
    ax = np.linspace(-1, 1, N)
    z, y, x = np.meshgrid(ax, ax, ax, indexing="ij")
    rho = np.zeros((N, N, N), np.float32)
    for (c, r) in balls:
        d2 = ((x - c[0]) ** 2 + (y - c[1]) ** 2 + (z - c[2]) ** 2) / (r * r)
        rho = np.maximum(rho, np.clip(1.0 - d2, 0, 1) ** 0.6)     # each ball firm inside, soft at its skin
    turb = sum(noise3(rng, N, N / f) * w for f, w in ((4, 0.5), (8, 0.3), (16, 0.2)))
    turb = (turb - turb.min()) / (turb.max() - turb.min())
    rho *= np.clip(0.35 + 1.1 * turb, 0, 1.3)
    return rho


def look(rho, sigma):
    """through the cloud from the front (along z): light stopped, the seen surface's depth and the cavities"""
    step = 2.0 / N
    tau = np.cumsum(rho * sigma * step, axis=0)                   # optical depth from the front
    alpha = 1.0 - np.exp(-tau[-1])
    seen = tau >= 1.0
    depth = np.where(seen.any(axis=0), seen.argmax(axis=0), N - 1).astype(np.float32) / N   # where the eye stops
    return alpha, depth


def main():
    rng = np.random.default_rng(11)
    shape = (CELL * GRID, CELL * GRID)
    alpha_sheet = np.zeros(shape, np.float32)
    normal_sheet = np.zeros(shape + (3,), np.float32)
    shade_sheet = np.zeros(shape, np.float32)
    for k in range(GRID * GRID):
        rho = cauliflower(rng)
        # the cloud's sigma scaled till the frame's average light stopped is MEANS[k]
        lo, hi = 0.01, 400.0
        for _ in range(30):
            mid = (lo * hi) ** 0.5
            a, _ = look(rho, mid)
            if a.mean() < MEANS[k]: lo = mid
            else: hi = mid
        alpha, depth = look(rho, (lo * hi) ** 0.5)
        # the seen surface's slope: a thick puff's billows; a thin one's (no surface) lies flat toward the eye
        _, dsurf = look(rho, 40.0)
        for _ in range(3):   # smoothed a little: no terraces from the volume's steps
            dsurf = (dsurf + np.roll(dsurf, 1, 0) + np.roll(dsurf, -1, 0) + np.roll(dsurf, 1, 1) + np.roll(dsurf, -1, 1)) / 5.0
        gy, gx = np.gradient(dsurf * 2.0)
        gx, gy = np.clip(gx * N * 0.5, -2.5, 2.5), np.clip(gy * N * 0.5, -2.5, 2.5)   # (the rim leans out, not past it)
        nrm = np.stack([-gx, -gy, np.ones_like(gx)], -1)   # x along the picture (u), y down it (v), as the sprite's frame
        nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True)
        # cavities: points deeper than the surface around them (light reaches the folds less)
        from_around = sum(np.roll(np.roll(dsurf, dy, 0), dx, 1) for dy in (-4, 0, 4) for dx in (-4, 0, 4)) / 9.0
        cavity = np.clip(1.0 - (dsurf - from_around) * 6.0, 0.55, 1.0)
        # down to the picture's size
        def fit(a):
            img = Image.fromarray(a.astype(np.float32), "F").resize((CELL, CELL), Image.BILINEAR)
            return np.asarray(img)
        row, col = divmod(k, GRID)
        sl = (slice(row * CELL, (row + 1) * CELL), slice(col * CELL, (col + 1) * CELL))
        alpha_sheet[sl] = np.clip(fit(alpha), 0, 1)
        shade_sheet[sl] = fit(cavity)
        for ch in range(3):
            normal_sheet[sl + (ch,)] = fit(nrm[..., ch])
        print(f"frame {k}: mean {alpha_sheet[sl].mean():.4f} (want {MEANS[k]:.4f})")
    # the normal map (tangent space, y up in the picture)
    n = normal_sheet / np.maximum(np.linalg.norm(normal_sheet, axis=-1, keepdims=True), 1e-6)
    Image.fromarray(((n * 0.5 + 0.5) * 255 + 0.5).astype(np.uint8), "RGB").save(ROOT / "Assets" / "Textures" / "puff_normal.png")
    kinds = {"Steam": (0.86, 0.87, 0.89), "Smoke": (0.035, 0.033, 0.032), "Coal": (0.055, 0.050, 0.046),
             "Stone": (0.60, 0.58, 0.54), "Ore": (0.36, 0.17, 0.09)}
    for name, colour in kinds.items():
        rgba = np.zeros(shape + (4,), np.float32)
        for ch in range(3):
            rgba[..., ch] = (colour[ch] * shade_sheet) ** (1 / 2.2)   # sRGB in the file
        rgba[..., 3] = alpha_sheet
        Image.fromarray((rgba * 255 + 0.5).astype(np.uint8), "RGBA").save(ROOT / "Assets" / "Textures" / f"puff_{name.lower()}.png")
        thin = name in ("Steam", "Stone")
        material = {
            "materialType": "IHTypes/IHWind.materialtype",
            "materialTypeVersion": 6,
            "propertyValues": {
                "baseColor.textureMap": f"../Textures/puff_{name.lower()}.png",
                "normal.textureMap": "../Textures/puff_normal.png",
                "normal.factor": 1.0,
                "roughness.factor": 1.0,
                "metallic.factor": 0.0,
                "specularF0.factor": 0.0,
                "opacity.mode": "Blended",
                "opacity.alphaSource": "Packed",
                "opacity.factor": 1.0,
                # (Dec 7, FPS) a puff always faces the eye; it takes the sun but no shadows, lamps or area lights:
                # thousands of layers each paying for those cost ~10 ms of the frame
                "general.doubleSided": False,
                "general.enableShadows": False,
                "general.enablePunctualLights": False,
                "general.enableAreaLights": False,
                # the sun through it, as through a cloud: water droplets and pale dust let a lot through, soot little
                "subsurfaceScattering.transmissionMode": "ThinObject",
                "subsurfaceScattering.thickness": 0.3,
                "subsurfaceScattering.transmissionTint": [1.0, 0.97, 0.92] if thin else [0.25, 0.22, 0.2],
                "subsurfaceScattering.transmissionScale": 1.2 if thin else 0.3,
                "wind.bend": 0.0,
                "wind.flutter": 0.0,
            },
        }
        (ROOT / "Assets" / "Materials" / f"Puff{name}.material").write_text(json.dumps(material, indent=4) + "\n")
        print("wrote", f"Puff{name}")


if __name__ == "__main__":
    main()
