"""Iron Horizon's roster (Dec 4, the owner: high-detail locomotives and cars, "as many as possible", "make them look
almost like real life"): every engine and car we build ourselves, with its numbers. Our own designs and our own
railroad's paint, in the classes of the real ones.

Run from the repo root: python3 Tools/roster/roster.py [ids...]   (writes Assets/Content/<id>/, remade by this script)
"""
import sys

import kit
from diesel import road_switcher
import cars
import passenger

# Iron Horizon Rail: deep green with a cream band (our own scheme)
IHR = {"body": (0.010, 0.050, 0.025), "stripe": (0.62, 0.55, 0.36)}   # linear colours: a deep green, a cream
# two more railroads of our own, for the interchange traffic and the heritage units
PRW = {"body": (0.105, 0.022, 0.012), "stripe": (0.30, 0.30, 0.30)}    # Prairie & Western: boxcar red, grey band
LKN = {"body": (0.008, 0.020, 0.075), "stripe": (0.80, 0.55, 0.02)}    # Lakeshore & Northern: deep blue, yellow band

DIESELS = [
    dict(id="ih_ac44w", name="IHR AC44W (6-axle wide-cab AC, 4,400 hp)", length_ft=73.2, axles=6, cab="wide",
         truck_centres_ft=46.2, mass_t=196, hp=4400, te_lbf=180000, fuel_gal=5000, colors=IHR, era="1994-today",
         radiator_ft=17.0, radiator_fans=3, dynamic_fans=2, height_ft=15.4),
    dict(id="ih_gs30", name="IHR GS30 (4-axle road switcher, 3,000 hp)", length_ft=59.2, axles=4, cab="standard",
         truck_centres_ft=34.0, mass_t=126, hp=3000, te_lbf=63000, fuel_gal=3200, colors=IHR, era="1966-today",
         radiator_ft=11.0, radiator_fans=3, dynamic_fans=1, height_ft=15.1, wheel_in=40),
    dict(id="ih_gs20", name="PRW GS20 (4-axle road switcher, 2,000 hp)", length_ft=59.2, axles=4, cab="standard",
         truck_centres_ft=34.0, mass_t=118, hp=2000, te_lbf=61000, fuel_gal=2600, colors=PRW, era="1972-today",
         radiator_ft=9.0, radiator_fans=2, dynamic_fans=1, height_ft=15.1, wheel_in=40),
    dict(id="ih_sd30", name="PRW SD30 (6-axle road switcher, 3,000 hp)", length_ft=68.8, axles=6, cab="standard",
         truck_centres_ft=40.0, mass_t=177, hp=3000, te_lbf=83000, fuel_gal=4000, colors=PRW, era="1966-today",
         radiator_ft=13.0, radiator_fans=3, dynamic_fans=2, height_ft=15.6),
    dict(id="ih_dc40w", name="LKN DC40W (6-axle wide-cab DC, 4,000 hp)", length_ft=74.0, axles=6, cab="wide",
         truck_centres_ft=50.3, mass_t=186, hp=4000, te_lbf=137000, fuel_gal=4900, colors=LKN, era="1993-today",
         radiator_ft=16.0, radiator_fans=3, dynamic_fans=2, height_ft=15.8),
]

BOXCAR_RED = (0.12, 0.030, 0.016)
CARS = [
    (cars.boxcar, dict(id="ih_box60", name="IHR 60 ft high-cube boxcar (plug door)", length_ft=64.0, truck_centres_ft=46.25,
                       tare_t=36, capacity_t=100, height_ft=17.0, color=(0.012, 0.045, 0.022), era="1975-today")),
    (cars.boxcar, dict(id="ih_box50", name="PRW 50 ft boxcar", length_ft=55.5, truck_centres_ft=40.0, tare_t=30,
                       capacity_t=90, height_ft=15.5, color=BOXCAR_RED, era="1960-today")),
    (cars.covered_hopper, dict(id="ih_hop3", name="LKN 3-bay covered hopper (grain)", length_ft=59.0, truck_centres_ft=45.8,
                               tare_t=29, capacity_t=111, height_ft=15.4, color=(0.36, 0.36, 0.35), era="1980-today")),
    (cars.tank_car, dict(id="ih_tank30", name="IHR 30,000 gal tank car", length_ft=60.0, truck_centres_ft=48.5,
                         tare_t=37, capacity_t=99, height_ft=15.4, tank_dia_ft=10.0, color=(0.015, 0.015, 0.015), era="1975-today")),
    (cars.gondola, dict(id="ih_gon52", name="PRW 52 ft mill gondola", length_ft=56.0, truck_centres_ft=43.5, tare_t=31,
                        capacity_t=100, height_ft=9.0, side_ft=4.5, color=(0.05, 0.035, 0.03), era="1955-today")),
    (cars.caboose, dict(id="ih_cab", name="IHR bay-window caboose", length_ft=37.0, truck_centres_ft=25.0, tare_t=24,
                        capacity_t=0, height_ft=14.5, wheel_in=33, color=(0.10, 0.012, 0.008),
                        trim=(0.78, 0.62, 0.05), era="1950-1990")),
    # passenger and transit (Dec 5: trains on the transit lines): our own cities' transit agencies' colours
    (passenger.passenger_car, dict(id="ih_metro_lk", name="Lakeport Transit metro car", style="metro", length_ft=75.0,
                                   truck_centres_ft=52.0, tare_t=38, capacity_t=12, height_ft=12.0, wheel_in=34,
                                   color=(0.42, 0.43, 0.44), band=(0.40, 0.03, 0.02), era="1990-today")),
    (passenger.passenger_car, dict(id="ih_metro_rr", name="Redrock Metro car", style="metro", length_ft=75.0,
                                   truck_centres_ft=52.0, tare_t=38, capacity_t=12, height_ft=12.0, wheel_in=34,
                                   color=(0.40, 0.41, 0.43), band=(0.02, 0.08, 0.35), era="2000-today")),
    (passenger.passenger_car, dict(id="ih_street", name="Lakeport streetcar", style="streetcar", length_ft=52.0,
                                   truck_centres_ft=30.0, tare_t=30, capacity_t=10, height_ft=11.8, wheel_in=26,
                                   color=(0.55, 0.06, 0.03), band=(0.80, 0.78, 0.72), era="2010-today")),
    (passenger.passenger_car, dict(id="ih_coach", name="IHR intercity coach", style="coach", length_ft=85.0,
                                   truck_centres_ft=59.5, tare_t=55, capacity_t=8, height_ft=14.5, wheel_in=36,
                                   color=(0.40, 0.41, 0.42), band=(0.010, 0.050, 0.025), era="1970-today")),
    (passenger.passenger_car, dict(id="ih_bilevel", name="Lakeport Commuter bilevel coach", style="bilevel", length_ft=85.0,
                                   truck_centres_ft=59.5, tare_t=60, capacity_t=12, height_ft=15.8, wheel_in=36,
                                   color=(0.44, 0.44, 0.45), band=(0.40, 0.03, 0.02), era="1975-today")),
    (passenger.passenger_car, dict(id="ih_bilevel_cab", name="Lakeport Commuter bilevel cab car", style="bilevel", cab=True,
                                   length_ft=85.0, truck_centres_ft=59.5, tare_t=62, capacity_t=11, height_ft=15.8,
                                   wheel_in=36, color=(0.44, 0.44, 0.45), band=(0.40, 0.03, 0.02), era="1975-today")),
    (passenger.passenger_car, dict(id="ih_emu", name="Copper River electric multiple unit", style="emu", length_ft=85.0,
                                   truck_centres_ft=59.5, tare_t=65, capacity_t=12, height_ft=14.0, wheel_in=36,
                                   color=(0.42, 0.42, 0.43), band=(0.70, 0.40, 0.04), era="1985-today")),
]


def main(ids):
    kit.textures()
    for spec in DIESELS:
        if ids and spec["id"] not in ids:
            continue
        road_switcher(spec).save()
    for build, spec in CARS:
        if ids and spec["id"] not in ids:
            continue
        v = build(spec)
        if "--quick" in sys.argv:
            v.bake = False
        v.save()


if __name__ == "__main__":
    main([a for a in sys.argv[1:] if not a.startswith('--')])
