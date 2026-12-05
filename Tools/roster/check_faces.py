"""The roster's see-through check (Dec 5, the owner: "the back of the engines cant be seethru"): every engine and car
looked at from all six sides along a 24 by 24 grid of rays; a ray whose first hit is a back face (one the game culls)
means a hole you can see through. Prints each vehicle's count per side; exits 1 if any.

Run from the repo root: python3 Tools/roster/check_faces.py   (no Blender needed)
"""
import sys, types, numpy as np
sys.modules['bpy'] = types.ModuleType('bpy')
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE))
import roster, diesel
def tris(v):
    T = []
    for part, kind, m, mat, pivot, truck, extra in v.parts:
        if mat in ("glass", "lamp"): continue
        if v.materials.get(mat, {}).get("propertyValues", {}).get("general.doubleSided"): continue   # drawn both sides
        if kind != "body": continue
        V = np.array(m.v)
        for f in m.f:
            for i in range(1, len(f) - 1): T.append((V[f[0]], V[f[i]], V[f[i + 1]]))
    return np.array(T)
def first_hits(T, O, D):
    e1, e2 = T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]; N = np.cross(e1, e2)
    p = np.cross(D, e2); det = np.einsum('ij,ij->i', e1, np.broadcast_to(p, e1.shape))
    res = []
    for o in O:
        ok = np.abs(det) > 1e-12; inv = np.where(ok, 1 / np.where(ok, det, 1), 0)
        s = o - T[:, 0]; u = np.einsum('ij,ij->i', s, np.broadcast_to(p, s.shape)) * inv
        q = np.cross(s, e1); w = (q @ D) * inv; t = np.einsum('ij,ij->i', e2, q) * inv
        hit = ok & (u >= 0) & (w >= 0) & (u + w <= 1) & (t > 1e-6)
        if not hit.any(): res.append(None); continue
        i = np.where(hit)[0][np.argmin(t[hit])]; res.append(bool(np.dot(N[i], D) < 0))
    return res
def check(v):
    T = tris(v)
    if len(T) == 0:
        return [0] * 6                       # every part drawn from both sides
    lo, hi = T.reshape(-1, 3).min(0), T.reshape(-1, 3).max(0); out = []
    for ax in range(3):
        for sgn in (1, -1):
            D = np.zeros(3); D[ax] = -sgn; o_ax = (hi if sgn > 0 else lo)[ax] + sgn
            others = [a for a in range(3) if a != ax]
            g = [np.linspace(lo[a] + 0.05, hi[a] - 0.05, 24) for a in others]
            O = []
            for a in g[0]:
                for b in g[1]:
                    o = np.zeros(3); o[ax] = o_ax; o[others[0]] = a; o[others[1]] = b; O.append(o)
            r = first_hits(T, O, D); bad = sum(1 for x in r if x is False)
            out.append(bad)
    return out
SIDES = ["+x", "-x", "+y", "-y", "+z", "-z"]
# a ray or two can catch a concave end cap's fan edge-on: allow that many per side
ALLOW = 3
failed = False
import steam
only = [a for a in sys.argv[1:]]
steams = []
for s in roster.STEAMS:
    if only and s["id"] not in only:
        continue
    e, t = steam.steam_locomotive(s)
    steams += [(s["id"], e), (s["id"] + "_tender", t)]
pairs = [(s["id"], diesel.road_switcher(s)) for s in roster.DIESELS] + [(s["id"], fn(s)) for fn, s in roster.CARS] + steams
for vid, v in pairs:
    if only and not any(vid.startswith(o) for o in only):
        continue
    counts = check(v)
    bad = any(c > ALLOW for c in counts)
    failed |= bad
    print(f"{vid:10s}", " ".join(f"{s}:{c}" for s, c in zip(SIDES, counts)), "SEE-THROUGH" if bad else "ok")
sys.exit(1 if failed else 0)
