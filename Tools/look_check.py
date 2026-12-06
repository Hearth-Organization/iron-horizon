"""The look check (Dec 6, the owner: "Ok" to using the world-taste method, github.com/StarKnightt/world-taste, MIT):
the same fixed shots every time, measured, laid next to real photos of the same kind of place, so what looks fake
shows up. Ours runs on the game's own screenshots (ClaudeBridge shots, taken with the HUD off).

usage: python3 Tools/look_check.py OUT.jpg SHOT.png[=refdir] ...
  each shot is measured; with =refdir, the photos in that folder (jpg/png/webp) are measured and shown beside it,
  and the shot's numbers are compared with theirs.

What it measures (all 0..1 or %):
  light     mean brightness (perceived luminance)
  contrast  spread of brightness (standard deviation)
  colour    mean saturation
  black %   pixels crushed to near black;  white %  pixels blown to near white
  near      fine detail in the bottom third of the frame (edge density): the ground close to the camera needs
            something to look at (world-taste: "ground must have detail within a few meters")
  sky       brightness of the top fifth against the bottom: a flat, overcast-looking frame has little difference
Flags, when there are photos: the shot's number is outside the photos' range by a margin.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

W, H = 640, 360


def measure(img):
    a = np.asarray(img.convert("RGB").resize((480, 270)), dtype=np.float32) / 255.0
    lum = 0.2126 * a[..., 0] + 0.7152 * a[..., 1] + 0.0722 * a[..., 2]
    mx, mn = a.max(axis=2), a.min(axis=2)
    sat = np.where(mx > 1e-4, (mx - mn) / np.maximum(mx, 1e-4), 0.0)
    g = Image.fromarray((lum * 255).astype(np.uint8)).filter(ImageFilter.FIND_EDGES)
    e = np.asarray(g, dtype=np.float32) / 255.0
    h = lum.shape[0]
    return {
        "light": float(lum.mean()),
        "contrast": float(lum.std()),
        "colour": float(sat.mean()),
        "black %": float((lum < 0.03).mean() * 100),
        "white %": float((lum > 0.97).mean() * 100),
        "near": float((e[int(h * 2 / 3):] > 0.12).mean()),
        "sky": float(lum[: h // 5].mean() - lum[int(h * 4 / 5):].mean()),
    }


def load_refs(folder):
    out = []
    for p in sorted(Path(folder).glob("*")):
        if p.suffix.lower() in (".jpg", ".jpeg", ".png", ".webp"):
            try:
                out.append((p.name, Image.open(p).convert("RGB")))
            except OSError:
                pass
    return out


def flags(m, refs):
    if not refs:
        return []
    out = []
    margin = {"light": 0.05, "contrast": 0.03, "colour": 0.05, "black %": 2.0, "white %": 2.0, "near": 0.02, "sky": 0.05}
    words = {"light": ("too dark", "too bright"), "contrast": ("flat", "harsh"), "colour": ("grey", "oversaturated"),
             "black %": ("", "crushed blacks"), "white %": ("", "blown highlights"), "near": ("bare foreground", ""),
             "sky": ("flat sky/ground", "")}
    for k, (lo_w, hi_w) in words.items():
        vals = [r[k] for r in refs]
        lo, hi = min(vals) - margin[k], max(vals) + margin[k]
        if m[k] < lo and lo_w:
            out.append(f"{lo_w} ({m[k]:.2f} vs {min(vals):.2f}-{max(vals):.2f})")
        if m[k] > hi and hi_w:
            out.append(f"{hi_w} ({m[k]:.2f} vs {min(vals):.2f}-{max(vals):.2f})")
    return out


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return
    out = Path(sys.argv[1])
    rows = []
    for arg in sys.argv[2:]:
        shot, _, refdir = arg.partition("=")
        img = Image.open(shot).convert("RGB")
        refs = load_refs(refdir) if refdir else []
        rows.append((Path(shot).stem, img, measure(img), [(n, r, measure(r)) for n, r in refs]))
    cols = 1 + max((len(r[3]) for r in rows), default=0)
    cols = min(cols, 4)
    font = ImageFont.load_default()
    try:
        font = ImageFont.truetype("DejaVuSans.ttf", 15)
        small = ImageFont.truetype("DejaVuSans.ttf", 13)
    except OSError:
        small = font
    rh = H + 92
    sheet = Image.new("RGB", (cols * (W + 8) + 8, len(rows) * rh + 8), (24, 26, 28))
    d = ImageDraw.Draw(sheet)
    report = []
    for i, (name, img, m, refs) in enumerate(rows):
        y = 8 + i * rh
        tiles = [("OURS " + name, img, m)] + [("ref " + n, r, rm) for n, r, rm in refs[: cols - 1]]
        for j, (label, im, mm) in enumerate(tiles):
            x = 8 + j * (W + 8)
            fit = im.copy()
            fit.thumbnail((W, H))
            sheet.paste(fit, (x + (W - fit.width) // 2, y))
            d.text((x, y + H + 4), label[:70], fill=(240, 240, 230) if j == 0 else (170, 175, 180), font=font)
            d.text((x, y + H + 24), "  ".join(f"{k} {v:.2f}" for k, v in mm.items() if k in ("light", "contrast", "colour")),
                   fill=(170, 175, 180), font=small)
            d.text((x, y + H + 42), "  ".join(f"{k} {v:.2f}" for k, v in mm.items() if k not in ("light", "contrast", "colour")),
                   fill=(170, 175, 180), font=small)
        f = flags(m, [rm for _, _, rm in refs])
        d.text((8, y + H + 62), ("CHECK: " + "; ".join(f)) if f else ("ok against the photos" if refs else "no photos to compare yet"),
               fill=(255, 150, 90) if f else (120, 220, 140), font=font)
        report.append(f"{name}: " + ", ".join(f"{k} {v:.2f}" for k, v in m.items()) + ((" | " + "; ".join(f)) if f else ""))
    sheet.save(out, quality=88)
    print("\n".join(report))


if __name__ == "__main__":
    main()
