"""Iron Horizon's roster (Dec 4, the owner: high-detail locomotives and cars, "as many as possible", "make them look
almost like real life"): every engine and car we build ourselves, with its numbers. Our own designs and our own
railroad's paint, in the classes of the real ones.

Run from the repo root: python3 Tools/roster/roster.py [ids...]   (writes Assets/Content/<id>/, remade by this script)
"""
import sys

import kit
from diesel import road_switcher

# Iron Horizon Rail: deep green with a cream band (our own scheme)
IHR = {"body": (0.010, 0.050, 0.025), "stripe": (0.62, 0.55, 0.36)}   # linear colours: a deep green, a cream

DIESELS = [
    dict(id="ih_ac44w", name="IHR AC44W (6-axle wide-cab AC, 4,400 hp)", length_ft=73.2, axles=6, cab="wide",
         truck_centres_ft=46.2, mass_t=196, hp=4400, te_lbf=180000, fuel_gal=5000, colors=IHR, era="1994-today",
         radiator_ft=17.0, radiator_fans=3, dynamic_fans=2, height_ft=15.4),
]


def main(ids):
    kit.textures()
    for spec in DIESELS:
        if ids and spec["id"] not in ids:
            continue
        road_switcher(spec).save()


if __name__ == "__main__":
    main(sys.argv[1:])
