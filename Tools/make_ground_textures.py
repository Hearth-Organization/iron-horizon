"""Tileable textures for the real ground's loose materials (plan item 10): dirt, sand, gravel and mud, each a base
colour and a normal map made from a height field, so the real-ground meshes look like the stuff they are. Our own,
made from noise; no photos or anyone else's textures.

usage: python3 Tools/make_ground_textures.py   (writes Assets/Textures/<name>_basecolor.png and _normal.png,
       and Assets/Materials/Ground<Name>.material)
Needs numpy and Pillow.
"""
import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
N = 1024
rng = np.random.default_rng(2026)


def periodic_noise(scale_px, n=N):
    """Smooth tileable noise, about -1..1, with features about scale_px across (white noise filtered in frequency)."""
    white = rng.standard_normal((n, n))
    f = np.fft.fftfreq(n)
    fx, fy = np.meshgrid(f, f)
    k = np.hypot(fx, fy) * scale_px
    spectrum = np.fft.fft2(white) * np.exp(-(k ** 2) * 4.0)
    out = np.real(np.fft.ifft2(spectrum))
    return out / (np.abs(out).max() + 1e-9)


def stones(count, size_px, n=N):
    """Tileable rounded stones: height and a per-stone shade, from the nearest of `count` random centres."""
    from scipy.spatial import cKDTree
    pts = rng.uniform(0, n, (count, 2))
    shade = rng.uniform(0, 1, count)
    radius = size_px * rng.uniform(0.6, 1.3, count)
    offsets = [(dx, dy) for dx in (-n, 0, n) for dy in (-n, 0, n)]
    tiled = np.concatenate([pts + o for o in offsets])
    ids = np.tile(np.arange(count), len(offsets))
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
    q = np.stack([xx.ravel(), yy.ravel()], 1)
    dist, idx = cKDTree(tiled).query(q, k=2)
    first = ids[idx[:, 0]]
    owner = first.reshape(n, n)
    # how far inside its stone a pixel is: half the gap to the next stone's edge, against the stone's size
    inside = ((dist[:, 1] - dist[:, 0]) * 0.5).reshape(n, n)
    r = radius[owner]
    t = np.clip(inside / (r * 1.8), 0, 1)
    height = np.sqrt(1 - (1 - t) ** 2)                 # domed stones
    gap = np.clip(inside / 1.5, 0, 1)                  # dark crevices between them
    return height, shade[owner], gap


def normal_map(height, strength):
    gy, gx = np.gradient(height)
    nx, ny, nz = -gx * strength, -gy * strength, np.ones_like(height)
    length = np.sqrt(nx * nx + ny * ny + nz * nz)
    rgb = np.stack([nx / length, ny / length, nz / length], -1) * 0.5 + 0.5
    return (rgb * 255).astype(np.uint8)


def save(name, colour, height, strength):
    tex = ROOT / "Assets" / "Textures"
    Image.fromarray((np.clip(colour, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)).save(tex / f"{name}_basecolor.png")
    Image.fromarray(normal_map(height, strength)).save(tex / f"{name}_normal.png")


def material(name, texture, roughness, tile):
    m = {"materialType": "@gemroot:Atom_Feature_Common@/Assets/Materials/Types/StandardPBR.materialtype",
         "materialTypeVersion": 5,
         "propertyValues": {"baseColor.color": [1.0, 1.0, 1.0, 1.0], "roughness.factor": roughness,
                            "metallic.factor": 0.0, "baseColor.textureMap": f"../Textures/{texture}_basecolor.png",
                            "normal.textureMap": f"../Textures/{texture}_normal.png", "uv.tileU": tile, "uv.tileV": tile}}
    (ROOT / "Assets" / "Materials" / f"{name}.material").write_text(json.dumps(m, indent=4) + "\n")


def blades(count, length_px, n=N, seed=5):
    """Tileable grass: `count` thin blades drawn as short strokes leaning every way, each with its own shade; returns
    (coverage 0..1, shade per pixel, height)."""
    from PIL import ImageDraw
    r = np.random.default_rng(seed)
    big = Image.new("L", (n * 3, n * 3), 0)
    shade_img = Image.new("L", (n * 3, n * 3), 0)
    d, ds = ImageDraw.Draw(big), ImageDraw.Draw(shade_img)
    for _ in range(count):
        x, y = r.uniform(0, n, 2)
        a = r.uniform(0, 2 * np.pi)
        L = length_px * r.uniform(0.5, 1.4)
        tone = int(r.uniform(60, 255))
        for ox in (0, n, 2 * n):
            for oy in (0, n, 2 * n):
                p0 = (x + ox, y + oy)
                p1 = (x + ox + np.cos(a) * L, y + oy + np.sin(a) * L)
                d.line([p0, p1], fill=int(r.uniform(150, 255)), width=2)
                ds.line([p0, p1], fill=tone, width=2)
    cov = np.asarray(big, np.float32)[n:2 * n, n:2 * n] / 255
    shade = np.asarray(shade_img, np.float32)[n:2 * n, n:2 * n] / 255
    return cov, shade


def meadow_and_forest_floor(lin):
    """The valley's ground in each season (the terrain's meadow and forest surfaces; Hearth swaps these in as the
    seasons turn): meadow grass, and the forest floor of needles, leaf litter and moss. Winter is the snow material."""
    cov, shade = blades(52000, 20)
    soil = periodic_noise(20)
    h = cov * 0.8 + soil * 0.3
    grass = {"Spring": (0.42, 0.56, 0.22), "Summer": (0.36, 0.48, 0.20), "Autumn": (0.62, 0.55, 0.32)}
    dry = {"Spring": (0.48, 0.45, 0.30), "Summer": (0.55, 0.50, 0.30), "Autumn": (0.58, 0.47, 0.30)}
    for season in grass:
        patch = (periodic_noise(80) * 0.5 + 0.5)[..., None]
        blade = lin(*grass[season]) * (1 - patch * 0.4) + lin(*dry[season]) * patch * 0.4
        c = lin(0.25, 0.20, 0.14) * (0.8 + 0.2 * soil[..., None])
        c = c * (1 - cov[..., None]) + blade * (0.55 + 0.6 * shade[..., None]) * cov[..., None]
        save(f"meadow_{season.lower()}", c, h, 3.0)
        material(f"TerrainMeadow{season}", f"meadow_{season.lower()}", 0.9, 0.35)
        (ROOT / "Assets" / "Textures" / f"meadow_{season.lower()}_normal.png").unlink()
    Image.fromarray(normal_map(h, 3.0)).save(ROOT / "Assets" / "Textures" / "meadow_normal.png")
    for season in grass:
        m = ROOT / "Assets" / "Materials" / f"TerrainMeadow{season}.material"
        m.write_text(m.read_text().replace(f"meadow_{season.lower()}_normal", "meadow_normal"))
    # forest floor: brown needles and old leaves over dark soil, moss patches; autumn has fresh fallen leaves
    needles, nshade = blades(40000, 9, seed=8)
    leaves_h, lshade, lgap = stones(9000, 3)
    moss = np.clip((periodic_noise(50) - 0.25) * 4, 0, 1)[..., None] * np.clip(periodic_noise(4) * 0.5 + 0.8, 0, 1)[..., None]
    h = needles * 0.5 + leaves_h * 0.4 + periodic_noise(12) * 0.3
    for season, leaf in (("Spring", (0.40, 0.30, 0.20)), ("Summer", (0.38, 0.29, 0.19)), ("Autumn", (0.62, 0.36, 0.14))):
        c = lin(0.20, 0.15, 0.10) * (0.8 + 0.3 * periodic_noise(6)[..., None])
        litter = lin(*leaf) * (0.5 + 0.7 * lshade[..., None]) * (0.5 + 0.5 * lgap[..., None])
        part = np.clip((leaves_h - 0.1) * 3, 0, 1)[..., None] * (periodic_noise(25) * 0.25 + 0.75)[..., None]
        c = c * (1 - part) + litter * part
        c = c * (1 - needles[..., None]) + lin(0.45, 0.33, 0.20) * (0.5 + 0.6 * nshade[..., None]) * needles[..., None]
        c = c * (1 - moss * 0.6) + lin(0.24, 0.32, 0.12) * (0.7 + 0.4 * nshade[..., None]) * moss * 0.6
        save(f"forestfloor_{season.lower()}", c, h, 3.0)
        material(f"TerrainForest{season}", f"forestfloor_{season.lower()}", 0.95, 0.35)
        (ROOT / "Assets" / "Textures" / f"forestfloor_{season.lower()}_normal.png").unlink()
        m = ROOT / "Assets" / "Materials" / f"TerrainForest{season}.material"
        m.write_text(m.read_text().replace(f"forestfloor_{season.lower()}_normal", "forestfloor_normal"))
    Image.fromarray(normal_map(h, 3.0)).save(ROOT / "Assets" / "Textures" / "forestfloor_normal.png")


def main():
    lin = lambda *c: np.array(c) ** 2.2   # colours given as sRGB, stored linear before the encode
    # Sand: fine grains and soft wind ripples, pale tan with a few darker grains.
    grain = periodic_noise(1.5)
    ripples = np.sin((np.mgrid[0:N, 0:N][0] / N) * 2 * np.pi * 9 + periodic_noise(60) * 3.0)
    h = grain * 0.25 + ripples * 0.6 + periodic_noise(25) * 0.3
    c = lin(0.80, 0.70, 0.52) * (0.9 + 0.12 * grain[..., None]) * (0.95 + 0.05 * ripples[..., None])
    c = np.where((periodic_noise(1.2) > 0.75)[..., None], c * 0.6, c)
    save("sand", c, h, 2.0)
    material("GroundSand", "sand", 0.92, 0.5)

    # Dirt: lumpy soil with small stones and roots of shade.
    lumps = periodic_noise(18)
    fine = periodic_noise(2.0)
    sh, sshade, sgap = stones(2200, 4)
    pebble = (periodic_noise(40) > 0.25) & (sshade > 0.55)   # pebbles in patches, not everywhere
    h = lumps * 0.6 + fine * 0.25 + np.where(pebble, sh, 0) * 0.7
    soil = lin(0.36, 0.26, 0.17) * (0.85 + 0.18 * lumps[..., None]) * (0.92 + 0.1 * fine[..., None])
    stone = lin(0.40, 0.34, 0.27) * (0.7 + 0.35 * sshade[..., None]) * (0.45 + 0.55 * sh[..., None])
    c = np.where((pebble & (sh > 0.35))[..., None], stone, soil)
    save("dirt", c, h, 3.0)
    material("GroundDirt", "dirt", 0.95, 0.5)

    # Gravel: packed rounded and broken stones, greys with a little brown.
    gh, gshade, ggap = stones(2600, 9)
    h = gh * ggap + periodic_noise(3) * 0.1
    tint = np.stack([0.50 + 0.10 * gshade, 0.48 + 0.08 * gshade, 0.44 + 0.06 * gshade], -1)
    c = tint ** 2.2 * (0.35 + 0.65 * ggap[..., None]) * (0.45 + 0.6 * gh[..., None]) * (0.85 + 0.3 * periodic_noise(6)[..., None]) * (0.9 + 0.1 * periodic_noise(2)[..., None])
    save("gravel", c, h, 5.0)
    material("GroundGravel", "gravel", 0.85, 0.5)

    # Mud: dark, smooth and glossy where wet, with ruts of water.
    smooth = periodic_noise(30)
    fine = periodic_noise(3)
    h = smooth * 0.5 + fine * 0.08
    c = lin(0.24, 0.18, 0.12) * (0.85 + 0.2 * smooth[..., None])
    c = np.where((smooth < -0.45)[..., None], lin(0.17, 0.14, 0.11), c)   # standing water darkens it
    save("mud", c, h, 1.5)
    material("GroundMud", "mud", 0.35, 0.5)
    # (the meadow and forest-floor terrain materials are photo-scanned now: Tools/make_scanned_materials.py)
    # wet and packed versions: the same surfaces, darker and shinier (wet) or greyer and icier (packed snow)
    def variant(name, base, colour, roughness):
        m = json.loads((ROOT / "Assets" / "Materials" / base).read_text())
        m["propertyValues"]["baseColor.color"] = colour + [1.0]
        m["propertyValues"]["roughness.factor"] = roughness
        (ROOT / "Assets" / "Materials" / name).write_text(json.dumps(m, indent=4) + "\n")
    variant("TerrainSnowPacked.material", "TerrainSnow.material", [0.80, 0.84, 0.90], 0.32)
    variant("TerrainSlush.material", "TerrainSnow.material", [0.55, 0.58, 0.62], 0.15)
    variant("GroundDirtWet.material", "GroundDirt.material", [0.58, 0.56, 0.55], 0.45)
    variant("GroundSandWet.material", "GroundSand.material", [0.68, 0.64, 0.60], 0.5)
    print("written dirt, sand, gravel and mud textures and materials, and the wet and packed ones")


if __name__ == "__main__":
    main()
