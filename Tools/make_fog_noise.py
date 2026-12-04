"""The fog's noise (Dec 4): the engine's deferred fog breaks its layer up with a cloudy noise texture, but its own
(CloudNoise_01.jpg) won't build here (the Asset Processor can't read .jpg files), which left the fog layer empty. This
makes our own: a tiling cloud noise, as a PNG.

usage: python3 Tools/make_fog_noise.py      (numpy, Pillow)

Writes Assets/Textures/fog_noise_lutrgba8.png, 512 x 512, grey, tiling (Render/Sky.cpp hands it to the fog).
"""
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
N = 512


def tiling_noise(cells, rng):
    """Smooth value noise that wraps at the edges (its grid repeats every `cells`)."""
    grid = rng.random((cells, cells))
    t = np.arange(N) / N * cells
    i0 = np.floor(t).astype(int)
    f = t - i0
    f = f * f * (3 - 2 * f)
    i1 = (i0 + 1) % cells
    a = grid[np.ix_(i0, i0)]
    b = grid[np.ix_(i0, i1)]
    c = grid[np.ix_(i1, i0)]
    d = grid[np.ix_(i1, i1)]
    fy, fx = f[:, None], f[None, :]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def main():
    rng = np.random.default_rng(1204)
    n = sum(tiling_noise(c, rng) * w for c, w in ((4, 0.5), (8, 0.25), (16, 0.13), (32, 0.07), (64, 0.05)))
    n = (n - n.min()) / (n.max() - n.min())
    n = np.clip(0.15 + 0.85 * n, 0, 1)          # never quite empty: thinner and thicker patches, no holes
    img = (np.repeat(n[..., None], 3, axis=2) * 255).astype(np.uint8)
    out = ROOT / "Assets" / "Textures" / "fog_noise_lutrgba8.png"
    Image.fromarray(img).save(out)
    print(out, "mean %.2f" % n.mean())


if __name__ == "__main__":
    main()
