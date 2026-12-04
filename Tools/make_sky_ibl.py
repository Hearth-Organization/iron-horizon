"""Our own skies for the light from all round (the image-based light) and for reflections: a clear sky and an overcast
one, made from the same physics as the game's sky instead of a photo of somewhere else (Dec 4: the lake mirrored the
engine's desert photo, warm orange glints under a storm).

usage: python3 Tools/make_sky_ibl.py      (bpy, numpy)

Writes Assets/Sky/ihclear_iblglobalcm.exr and Assets/Sky/ihovercast_iblglobalcm.exr: equirectangular (latitude-
longitude) HDR images, 1024 x 512, which the Asset Processor turns into the specular and diffuse cubemaps the light
uses (the _iblglobalcm name picks that preset). Render/Sky.cpp swaps between them by the cloud.

- Clear: no sun disc (the sun is its own light), a deep blue zenith paling to a bright whitish horizon (a clear sky is
  2-3x brighter near the horizon than overhead, away from the sun), a little brighter all round the sun's side.
- Overcast: the CIE standard overcast sky, L = Lz (1 + 2 sin(elevation)) / 3: three times brighter overhead than at
  the horizon, grey with a faint cool tint.
- Below the horizon, the ground the sky lights: ~12% albedo earth and forest, lit by the sun too on a clear day.
Both are scaled so the light they give a level surface is the same as a full sky of radiance 1, so changing from one
to the other doesn't jump in brightness; the weather's own dimming (Render/Sky.cpp) does the rest.
"""
import math
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "Assets" / "Sky"
W, H = 1024, 512   # smooth gradients: no finer detail to hold


def directions():
    # rows top (up) to bottom (down), columns around from -pi
    v = (np.arange(H) + 0.5) / H
    u = (np.arange(W) + 0.5) / W
    elev = (0.5 - v) * math.pi          # +pi/2 straight up
    azim = (u - 0.5) * 2.0 * math.pi
    E, A = np.meshgrid(elev, azim, indexing="ij")
    return E, A


def irradiance_up(img, E):
    """The light a level surface gets from the image (cosine-weighted over the upper half)."""
    lum = img[..., 0] * 0.2126 + img[..., 1] * 0.7152 + img[..., 2] * 0.0722
    w = np.cos(E) * np.clip(np.sin(E), 0, None)     # solid angle (cos elev) x cosine to the zenith
    dA = (math.pi / H) * (2 * math.pi / W)
    return float((lum * w).sum() * dA)


def clear(E, A):
    s = np.clip(np.sin(E), 0, 1)
    t = s ** 0.45                                   # 0 at the horizon, 1 overhead
    zenith = np.array([0.14, 0.30, 0.78])
    horizon = np.array([0.70, 0.78, 0.90]) * 1.6
    sky = horizon[None, None, :] * (1 - t[..., None]) + zenith[None, None, :] * t[..., None]
    # the sun's side of the sky a little brighter (the sun itself is the directional light: azimuth 0 here, the
    # light's own turn is set by the game; this soft brightening is broad enough not to need to follow it closely)
    side = 1.0 + 0.35 * np.clip(np.cos(A), 0, None) * (1 - t)
    sky *= side[..., None]
    ground = np.array([0.10, 0.11, 0.075]) * 3.2      # sunlit earth and woods (sun ~5x the sky's light on the ground)
    below = E < 0
    fade = np.clip(-E / math.radians(2.0), 0, 1)[..., None]   # a soft horizon line
    img = np.where(below[..., None], sky * (1 - fade) + ground[None, None, :] * fade, sky)
    return img


def overcast(E):
    s = np.clip(np.sin(E), 0, 1)
    L = (1 + 2 * s) / 3.0
    tint = np.array([0.92, 0.94, 0.98])
    sky = L[..., None] * tint[None, None, :]
    ground = np.array([0.10, 0.11, 0.08]) * 0.75     # earth lit only by the grey sky
    below = E < 0
    fade = np.clip(-E / math.radians(2.0), 0, 1)[..., None]
    return np.where(below[..., None], sky * (1 - fade) + ground[None, None, :] * fade, sky)


def save_exr(path, img):
    import bpy
    rgba = np.concatenate([img, np.ones(img.shape[:2] + (1,))], -1).astype(np.float32)
    im = bpy.data.images.new(path.stem, width=W, height=H, alpha=True, float_buffer=True)
    im.pixels.foreach_set(rgba[::-1].ravel())      # Blender's rows run bottom to top
    im.filepath_raw = str(path)
    im.file_format = "OPEN_EXR"
    im.save()
    bpy.data.images.remove(im)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    E, A = directions()
    for name, img in (("ihclear", clear(E, A)), ("ihovercast", overcast(E))):
        img = img * (math.pi / irradiance_up(img, E))   # the same light on level ground as a uniform sky of radiance 1
        save_exr(OUT / f"{name}_iblglobalcm.exr", img)
        print(name, "zenith %.2f, horizon %.2f, ground %.2f" % (
            img[0, 0].mean(), img[H // 2 - 2, W // 4].mean(), img[-1, 0].mean()))


if __name__ == "__main__":
    main()
