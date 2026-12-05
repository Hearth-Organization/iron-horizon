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
from steam import steam_locomotive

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

# more railroads of our own (Dec 5: the bigger roster)
CBR = {"body": (0.45, 0.10, 0.008), "stripe": (0.02, 0.02, 0.02)}     # Copper Basin Railway: orange and black
GPS = {"body": (0.18, 0.18, 0.19), "stripe": (0.45, 0.03, 0.02)}      # Great Plains Southern: grey with a red band
NWC = {"body": (0.09, 0.015, 0.02), "stripe": (0.60, 0.42, 0.08)}     # Northwoods Central: maroon and gold
ROADS = {"IHR": IHR, "PRW": PRW, "LKN": LKN, "CBR": CBR, "GPS": GPS, "NWC": NWC}


def diesel_variants():
    """35 more diesels (Dec 5, the owner: "40 diesels"): every class of US road diesel from the 1950s on, ours, in each
    railroad's paint. (code, axles, cab, ft, truck ft, tons, hp, te lbf, gal, radiator ft, fans, dyn fans, high ft, era)"""
    classes = [
        ("GS9", 4, "standard", 56.2, 31.0, 112, 1750, 55000, 1600, 8.0, 2, 1, 15.0, "1954-1990"),
        ("GS15", 4, "standard", 56.2, 31.0, 115, 1500, 56000, 1800, 8.0, 2, 1, 15.0, "1955-1995"),
        ("GS18", 4, "standard", 56.2, 31.0, 116, 1800, 57000, 2000, 9.0, 2, 1, 15.1, "1959-2000"),
        ("GS35", 4, "standard", 56.2, 31.0, 120, 2500, 61000, 2600, 10.0, 3, 1, 15.1, "1963-2005"),
        ("GS38", 4, "standard", 59.2, 34.0, 124, 2000, 62000, 3200, 10.0, 3, 1, 15.1, "1966-today"),
        ("GS40", 4, "standard", 59.2, 34.0, 126, 3000, 63000, 3200, 11.0, 3, 1, 15.1, "1966-today"),
        ("GS50", 4, "standard", 62.6, 37.0, 130, 3500, 64000, 3600, 12.0, 3, 1, 15.1, "1980-today"),
        ("GS60", 4, "wide", 62.6, 37.0, 132, 3800, 65000, 3600, 12.0, 3, 1, 15.3, "1985-today"),
        ("SD9", 6, "standard", 60.7, 35.0, 165, 1750, 75000, 2400, 9.0, 2, 1, 15.3, "1954-1995"),
        ("SD24", 6, "standard", 60.7, 35.0, 170, 2400, 78000, 3000, 10.0, 3, 1, 15.3, "1958-1995"),
        ("SD35", 6, "standard", 60.7, 35.0, 172, 2500, 80000, 3400, 10.0, 3, 1, 15.4, "1964-2000"),
        ("SD40", 6, "standard", 68.8, 40.0, 176, 3000, 83000, 4000, 13.0, 3, 2, 15.6, "1966-today"),
        ("SD45", 6, "standard", 65.8, 40.0, 182, 3600, 85000, 4400, 14.0, 3, 2, 15.6, "1965-2005"),
        ("SD50", 6, "standard", 71.2, 43.5, 186, 3500, 88000, 4400, 14.0, 3, 2, 15.6, "1980-2015"),
        ("SD60W", 6, "wide", 71.2, 43.5, 186, 3800, 100000, 4600, 15.0, 3, 2, 15.8, "1985-today"),
        ("SD70W", 6, "wide", 72.3, 45.0, 190, 4000, 113000, 4900, 16.0, 3, 2, 15.8, "1993-today"),
        ("SD90W", 6, "wide", 80.2, 52.0, 200, 4300, 160000, 5800, 18.0, 3, 2, 16.0, "1995-today"),
        ("ES44", 6, "wide", 73.2, 46.2, 196, 4400, 180000, 5000, 17.0, 3, 2, 15.4, "2004-today"),
        ("ET44", 6, "wide", 74.6, 47.0, 198, 4400, 185000, 5000, 18.0, 3, 2, 15.4, "2015-today"),
        ("U25", 4, "standard", 60.2, 35.0, 124, 2500, 62000, 3000, 12.0, 2, 1, 15.2, "1959-1995"),
        ("U33", 6, "standard", 67.2, 40.2, 178, 3300, 80000, 4000, 14.0, 2, 2, 15.5, "1967-2000"),
        ("C30", 6, "standard", 67.2, 40.2, 182, 3000, 84000, 4000, 14.0, 2, 2, 15.5, "1976-2010"),
    ]
    paint = ["IHR", "PRW", "LKN", "CBR", "GPS", "NWC"]
    out = []
    n = 0
    for code, axles, cab, ft, tc, t, hp, te, gal, rad, fans, dyn, h, era in classes:
        for k in range(2 if n < 26 else 1):
            road = paint[(n + 2 * k) % len(paint)]
            vid = f"ih_{code.lower()}_{road.lower()}"
            out.append(dict(id=vid, name=f"{road} {code} ({axles}-axle, {hp:,} hp)", length_ft=ft, axles=axles, cab=cab,
                            truck_centres_ft=tc, mass_t=t, hp=hp, te_lbf=te, fuel_gal=gal, colors=ROADS[road], era=era,
                            radiator_ft=rad, radiator_fans=fans, dynamic_fans=dyn, height_ft=h, wheel_in=40))
            n += 1
    return out[:35]


def electric_variants():
    """40 electrics (Dec 5, the owner: "40 electrics ect"): hood-type freight electrics (like the 1970s-80s ones built
    on diesel frames) and full-width box-cab passenger and freight motors, all with pantographs for overhead wire."""
    classes = [
        # code, axles, body (hood|box), ft, truck ft, tons, hp, te, high ft, era
        ("E44H", 6, "hood", 68.0, 40.0, 180, 4400, 90000, 15.6, "1963-2000"),
        ("E50H", 6, "hood", 69.0, 40.0, 182, 5000, 96000, 15.6, "1968-2005"),
        ("E60H", 6, "hood", 71.0, 43.5, 190, 6000, 110000, 15.8, "1972-2010"),
        ("E60W", 6, "wide", 71.0, 43.5, 192, 6000, 112000, 15.8, "1980-today"),
        ("E32H", 4, "hood", 60.0, 35.0, 130, 3200, 68000, 15.3, "1966-2005"),
        ("E40W", 4, "wide", 62.0, 37.0, 132, 4000, 70000, 15.4, "1985-today"),
        ("B44", 4, "box", 51.0, 31.0, 100, 4400, 52000, 15.1, "1980-today"),
        ("B60", 4, "box", 66.0, 42.0, 104, 6000, 54000, 15.3, "1999-today"),
        ("B70", 6, "box", 71.0, 46.0, 135, 7000, 70000, 15.4, "2005-today"),
        ("BX4", 4, "box", 56.0, 34.0, 120, 3000, 60000, 15.2, "1925-1975"),
        ("BX6", 6, "box", 62.0, 38.0, 160, 4000, 80000, 15.4, "1930-1980"),
        ("BX8", 6, "box", 76.0, 50.0, 210, 5000, 95000, 15.6, "1938-1985"),
    ]
    paint = ["IHR", "LKN", "GPS", "NWC", "PRW", "CBR"]
    out = []
    n = 0
    while len(out) < 40:
        code, axles, body, ft, tc, t, hp, te, h, era = classes[n % len(classes)]
        road = paint[(n + n // len(classes)) % len(paint)]
        vid = f"ih_el_{code.lower()}_{road.lower()}"
        if any(o["id"] == vid for o in out):
            vid += f"_{n}"
        spec = dict(id=vid, name=f"{road} {code} electric ({axles}-axle, {hp:,} hp)", length_ft=ft, axles=axles,
                    cab="standard" if body == "hood" else "wide", truck_centres_ft=tc, mass_t=t, hp=hp, te_lbf=te,
                    fuel_gal=0, colors=ROADS[road], era=era, radiator_ft=6.0, radiator_fans=1, dynamic_fans=1,
                    height_ft=h, electric=True, wheel_in=42 if axles == 4 else 40, plow=body != "box")
        if body == "box":
            # the full-width carbody: the hood as wide and as tall as the cab, windshields at both ends
            spec.update(hood_half=1.50, hood_top=4.45, flared=False, rear_deck=0.15, nose_ft=1.6, nose_top=3.9, dynamic=False)
        out.append(spec)
        n += 1
    return out


DIESELS += diesel_variants()
ELECTRICS = electric_variants()

# Steam (Dec 5, the owner: "40 steams"): every US wheel arrangement from the 1870s to the last big ones, our own designs
# to real sizes. (arrangement, groups, name, driver in, boiler ft, cylinder in x stroke in, tons, hp, tractive lbf,
# tender axles, water gal, coal t, tender ft, era, old (cowcatcher, oil lamp), taper)
STEAM_CLASSES = [
    ("4-4-0", (2, 2, 0), 1, "American", 63, 4.6, (17, 24), 42, 750, 14500, 4, 3500, 7, 34, "1870-1920", True, 0.0),
    ("4-4-0", (2, 2, 0), 1, "American (high wheels)", 69, 4.8, (18, 24), 46, 900, 15800, 4, 4000, 8, 36, "1885-1925", True, 0.0),
    ("2-6-0", (1, 3, 0), 1, "Mogul", 57, 5.0, (19, 26), 58, 1000, 24000, 4, 5000, 10, 40, "1880-1935", True, 0.05),
    ("4-6-0", (2, 3, 0), 1, "Ten-Wheeler", 63, 5.4, (20, 26), 68, 1200, 27000, 4, 6000, 10, 42, "1885-1940", True, 0.05),
    ("4-6-0", (2, 3, 0), 1, "Ten-Wheeler (passenger)", 69, 5.6, (21, 28), 74, 1400, 28500, 4, 7000, 12, 44, "1900-1950", False, 0.08),
    ("0-6-0", (0, 3, 0), 1, "Six-wheel switcher", 51, 5.2, (21, 28), 72, 900, 33000, 4, 6000, 10, 36, "1900-1955", False, 0.0),
    ("0-8-0", (0, 4, 0), 1, "Eight-wheel switcher", 51, 6.0, (25, 28), 105, 1300, 51000, 4, 8000, 14, 40, "1915-1957", False, 0.05),
    ("2-6-2", (1, 3, 1), 1, "Prairie", 69, 5.8, (22, 28), 95, 1600, 32000, 4, 7000, 12, 44, "1900-1950", False, 0.08),
    ("2-8-0", (1, 4, 0), 1, "Consolidation", 57, 6.0, (22, 30), 98, 1600, 45000, 4, 8000, 14, 46, "1890-1957", True, 0.08),
    ("2-8-0", (1, 4, 0), 1, "Consolidation (heavy)", 61, 6.4, (25, 30), 112, 1900, 52000, 4, 10000, 16, 50, "1905-1957", False, 0.10),
    ("4-4-2", (2, 2, 1), 1, "Atlantic", 79, 5.8, (21, 28), 92, 1800, 26000, 4, 8000, 13, 50, "1900-1950", False, 0.10),
    ("4-6-2", (2, 3, 1), 1, "Pacific", 75, 6.4, (25, 28), 140, 2800, 42000, 4, 10000, 16, 56, "1905-1957", False, 0.12),
    ("4-6-2", (2, 3, 1), 1, "Pacific (heavy)", 79, 6.8, (27, 28), 152, 3200, 45000, 6, 13000, 18, 62, "1920-1957", False, 0.14),
    ("2-8-2", (1, 4, 1), 1, "Mikado", 63, 7.0, (27, 30), 146, 2600, 55000, 4, 10000, 16, 58, "1910-1957", False, 0.12),
    ("2-8-2", (1, 4, 1), 1, "Mikado (heavy)", 63, 7.3, (28, 32), 160, 2900, 63000, 6, 14000, 20, 64, "1918-1957", False, 0.14),
    ("2-10-0", (1, 5, 0), 1, "Decapod", 52, 7.0, (27, 30), 150, 2500, 65000, 4, 10000, 16, 58, "1915-1957", False, 0.10),
    ("2-10-2", (1, 5, 1), 1, "Santa Fe type", 63, 7.6, (30, 32), 190, 3500, 75000, 6, 15000, 20, 66, "1915-1957", False, 0.14),
    ("4-8-2", (2, 4, 1), 1, "Mountain", 69, 7.3, (28, 30), 170, 3600, 60000, 6, 15000, 20, 66, "1915-1957", False, 0.14),
    ("4-8-2", (2, 4, 1), 1, "Mountain (passenger)", 73, 7.4, (27, 30), 172, 3900, 56000, 6, 16000, 22, 68, "1925-1957", False, 0.15),
    ("2-8-4", (1, 4, 2), 1, "Berkshire", 69, 7.6, (26, 34), 200, 4500, 69000, 6, 22000, 25, 72, "1925-1958", False, 0.16),
    ("4-6-4", (2, 3, 2), 1, "Hudson", 79, 7.4, (25, 28), 165, 4300, 43000, 6, 18000, 28, 72, "1927-1957", False, 0.15),
    ("4-8-4", (2, 4, 2), 1, "Northern", 74, 8.0, (27, 32), 215, 5500, 64000, 6, 22000, 27, 78, "1927-1959", False, 0.16),
    ("4-8-4", (2, 4, 2), 1, "Northern (fast passenger)", 80, 8.1, (25, 32), 222, 6000, 63000, 6, 24000, 28, 80, "1937-1959", False, 0.16),
    ("2-10-4", (1, 5, 2), 1, "Texas type", 70, 8.2, (31, 34), 230, 5800, 84000, 6, 23000, 28, 80, "1925-1959", False, 0.16),
    ("2-6-6-2", (1, 3, 1), 2, "Mallet (2-6-6-2)", 57, 6.8, (22, 32), 190, 2800, 70000, 4, 10000, 16, 60, "1906-1957", False, 0.10),
    ("2-8-8-2", (1, 4, 1), 2, "Articulated (2-8-8-2)", 57, 7.6, (25, 32), 270, 4500, 106000, 6, 16000, 22, 70, "1910-1959", False, 0.12),
    ("4-6-6-4", (2, 3, 2), 2, "Articulated (4-6-6-4)", 69, 8.4, (21, 32), 285, 6000, 97000, 6, 25000, 28, 82, "1936-1959", False, 0.16),
    ("4-8-8-4", (2, 4, 2), 2, "Articulated (4-8-8-4)", 68, 8.6, (24, 32), 345, 6300, 135000, 6, 25000, 28, 86, "1941-1959", False, 0.16),
]
# whose engine it is: IHR green cab and cream striping; PRW boxcar-red cab; LKN blue cab and yellow; and a few old ones in
# Russia-iron blue-grey jackets with brass
STEAM_ROADS = {
    "ihr": dict(cab=(0.012, 0.050, 0.025), tender=(0.012, 0.050, 0.025), trim=(0.62, 0.55, 0.36)),
    "prw": dict(cab=(0.105, 0.022, 0.012), tender=(0.03, 0.03, 0.03), trim=(0.70, 0.70, 0.70)),
    "lkn": dict(cab=(0.008, 0.020, 0.075), tender=(0.008, 0.020, 0.075), trim=(0.80, 0.55, 0.02)),
    "old": dict(jacket=(0.10, 0.13, 0.17), cab=(0.11, 0.035, 0.015), tender=(0.11, 0.035, 0.015), trim=(0.70, 0.52, 0.15),
                wheels=(0.30, 0.04, 0.02)),
}


def steam_specs():
    """The 40 steam engines: each class, in one or two railroads' paint (the old ones in Russia iron too)."""
    out = []
    picks = {"4-4-0": ["old", "ihr"], "2-8-0": ["prw", "ihr"], "4-6-2": ["ihr", "lkn"], "2-8-2": ["prw", "lkn"],
             "4-8-4": ["ihr", "lkn"], "4-6-0": ["old", "prw"], "2-6-0": ["old", "lkn"], "2-10-2": ["ihr", "lkn"],
             "4-8-2": ["ihr", "prw"], "2-8-4": ["ihr", "lkn"], "4-6-4": ["ihr", "lkn"], "2-8-8-2": ["ihr", "prw"]}
    seen = set()
    for arr, wheels, groups, cls, d, boiler, (cyl, stroke), t, hp, te, tax, gal, coal, tft, era, old, taper in STEAM_CLASSES:
        roads = picks.get(arr, ["ihr"])
        if arr in seen:
            roads = roads[1:2] or roads[:1]          # the second class of an arrangement: the other railroad's
        seen.add(arr)
        for road in roads:
            sid = f"ih_st_{arr.replace('-', '')}_{road}"
            while any(o["id"] == sid for o in out):
                sid += "b"
            name = f"{road.upper() if road != 'old' else 'IHR heritage'} {arr} {cls}"
            out.append(dict(id=sid, name=name, arrangement=wheels, groups=groups, driver_in=d, boiler_ft=boiler, cyl_in=cyl,
                            stroke_in=stroke, mass_t=t, hp=hp, te_lbf=te, tender_axles=tax, water_gal=gal, coal_t=coal,
                            tender_ft=tft, era=era, old=old or road == "old", diamond=road == "old" and d < 66, taper=taper,
                            colors=STEAM_ROADS[road], height_ft=15.0 + (boiler - 6.0) * 0.4,
                            tender_t=20 + tft * 0.5))
    return out[:40]


STEAMS = steam_specs()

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


def more_cars():
    """87 more car types (Dec 5, the owner: "as for cars lets aim for 100"): every common kind in our railroads' and
    our own lessors' colours, each to its real size."""
    R = {"IHR": (0.012, 0.045, 0.022), "PRW": BOXCAR_RED, "LKN": (0.008, 0.020, 0.075), "CBR": (0.45, 0.10, 0.008),
         "GPS": (0.18, 0.18, 0.19), "NWC": (0.09, 0.015, 0.02)}
    out = []

    def add(fn, vid, name, **k):
        out.append((fn, dict(id=vid, name=name, **k)))
    for road, ft, tc, h, era in (("PRW", 40.5, 30.0, 14.0, "1930-1985"), ("IHR", 50.5, 40.0, 15.5, "1960-today"),
                                 ("LKN", 50.5, 40.0, 15.5, "1960-today"), ("GPS", 60.75, 46.25, 17.0, "1975-today"),
                                 ("NWC", 60.75, 46.25, 17.0, "1975-today"), ("CBR", 86.5, 64.0, 17.0, "1965-2010"),
                                 ("IHR", 86.5, 64.0, 17.0, "1965-2010"), ("PRW", 50.5, 40.0, 15.5, "1960-today")):
        add(cars.boxcar, f"ih_box{int(ft)}_{road.lower()}", f"{road} {int(ft)} ft boxcar", length_ft=ft + 3.5,
            truck_centres_ft=tc, tare_t=24 + ft * 0.15, capacity_t=70 if ft < 45 else 95, height_ft=h, color=R[road], era=era)
    for k, (ft, col, era) in enumerate(((50, (0.85, 0.85, 0.82), "1960-today"), (57, (0.90, 0.88, 0.80), "1970-today"),
                                        (64, (0.86, 0.86, 0.84), "1980-today"), (72, (0.88, 0.87, 0.85), "1995-today"),
                                        (50, (0.80, 0.62, 0.10), "1950-1990"), (57, (0.55, 0.08, 0.04), "1965-2005"))):
        add(cars.reefer, f"ih_reefer{ft}_{k}", f"{ft} ft mechanical reefer", length_ft=ft + 4, truck_centres_ft=ft * 0.72,
            tare_t=40 + ft * 0.2, capacity_t=90, height_ft=16.8, color=col, era=era)
    for k, (ft, h, cap, col, bays) in enumerate(((39, 13.5, 85, (0.55, 0.55, 0.53), 2), (47, 15.4, 100, (0.36, 0.36, 0.35), 3),
                                                 (54, 15.5, 110, (0.62, 0.62, 0.60), 3), (62, 15.6, 114, (0.30, 0.30, 0.31), 4),
                                                 (59, 15.4, 111, (0.20, 0.30, 0.45), 3), (55, 15.4, 108, (0.45, 0.12, 0.05), 3))):
        add(cars.covered_hopper, f"ih_chop{ft}_{k}", f"{bays}-bay covered hopper ({ft} ft)", length_ft=ft,
            truck_centres_ft=ft * 0.77, tare_t=28, capacity_t=cap, height_ft=h, color=col, era="1965-today")
    for k, (gal, dia, ft, col) in enumerate(((10000, 8.5, 42, (0.02, 0.02, 0.02)), (20000, 9.5, 52, (0.75, 0.75, 0.73)),
                                             (23500, 10.0, 57, (0.02, 0.02, 0.02)), (33000, 10.5, 66, (0.80, 0.80, 0.78)),
                                             (17000, 9.0, 50, (0.12, 0.25, 0.12)))):
        add(cars.tank_car, f"ih_tank{gal // 1000}k_{k}", f"{gal:,} gal tank car", length_ft=ft, truck_centres_ft=ft * 0.8,
            tare_t=30 + gal / 1000, capacity_t=95, height_ft=15.0, tank_dia_ft=dia, color=col, era="1960-today")
    for road, ft, side, era in (("PRW", 41, 3.5, "1930-1980"), ("IHR", 52, 4.5, "1955-today"), ("CBR", 65, 4.5, "1960-today"),
                                ("GPS", 53, 8.5, "1980-today"), ("NWC", 48, 5.5, "1955-2000"), ("LKN", 65, 5.0, "1970-today")):
        add(cars.gondola, f"ih_gon{ft}_{road.lower()}", f"{road} {ft} ft gondola", length_ft=ft + 4,
            truck_centres_ft=ft * 0.8, tare_t=26 + ft * 0.1, capacity_t=100, height_ft=side + 4.5, side_ft=side,
            color=R[road], era=era)
    for road, bays, ft, loaded in (("IHR", 3, 45, True), ("PRW", 2, 35, True), ("CBR", 4, 54, True), ("NWC", 3, 45, False),
                                   ("LKN", 3, 45, True), ("GPS", 4, 54, False)):
        add(cars.open_hopper, f"ih_ohop{bays}_{road.lower()}", f"{road} {bays}-bay open hopper{'' if loaded else ' (empty)'}",
            length_ft=ft, truck_centres_ft=ft * 0.75, tare_t=25 + bays * 3, capacity_t=100, height_ft=10.5 + bays * 0.4,
            bays=bays, loaded=loaded, color=R[road], era="1950-today")
    for road, ft, load in (("IHR", 60, None), ("PRW", 60, "lumber"), ("LKN", 89, None), ("CBR", 60, "plate"),
                           ("GPS", 68, "machine"), ("NWC", 53, "lumber")):
        add(cars.flatcar, f"ih_flat{ft}_{road.lower()}", f"{road} {ft} ft flatcar{(' with ' + load) if load else ''}",
            length_ft=ft + 3, truck_centres_ft=ft * 0.72, tare_t=28 + ft * 0.15, capacity_t=90, height_ft=12.0,
            load=load, color=R[road], era="1955-today",
            load_color={"lumber": (0.55, 0.40, 0.22), "plate": (0.30, 0.29, 0.28), "machine": (0.30, 0.45, 0.30)}.get(load, (0.4, 0.3, 0.2)))
    for k, (road, loaded) in enumerate((("IHR", True), ("NWC", True), ("GPS", False))):
        add(cars.centerbeam, f"ih_cbeam_{road.lower()}", f"{road} centerbeam lumber flat{'' if loaded else ' (empty)'}",
            length_ft=80, truck_centres_ft=62, tare_t=32, capacity_t=100, height_ft=17.0, loaded=loaded, color=R[road],
            era="1985-today")
    for k, (b1c, b2c, b40) in enumerate((((0.55, 0.12, 0.05), (0.05, 0.18, 0.35), True), ((0.10, 0.30, 0.15), (0.70, 0.70, 0.68), True),
                                         ((0.75, 0.55, 0.05), (0.55, 0.05, 0.05), False), ((0.20, 0.20, 0.22), (0.05, 0.25, 0.45), True),
                                         ((0.60, 0.30, 0.05), (0.08, 0.08, 0.08), False))):
        add(cars.well_car, f"ih_well_{k}", "intermodal well car with containers", length_ft=72, truck_centres_ft=56,
            tare_t=33, capacity_t=60, height_ft=19.5, color=(0.25, 0.25, 0.26), box1=b1c, box2=b2c, bottom40=b40,
            era="1990-today")
    for road, h in (("IHR", 20.2), ("LKN", 20.2), ("PRW", 19.0), ("GPS", 20.2), ("CBR", 19.0)):
        add(cars.autorack, f"ih_rack_{road.lower()}", f"{road} enclosed autorack", length_ft=93, truck_centres_ft=66,
            tare_t=50, capacity_t=30, height_ft=h, color=R[road], era="1975-today")
    for road, col, trim in (("PRW", (0.10, 0.012, 0.008), (0.78, 0.62, 0.05)), ("LKN", (0.008, 0.020, 0.075), (0.80, 0.55, 0.02)),
                            ("CBR", (0.45, 0.10, 0.008), (0.02, 0.02, 0.02)), ("NWC", (0.09, 0.015, 0.02), (0.60, 0.42, 0.08))):
        add(cars.caboose, f"ih_cab_{road.lower()}", f"{road} bay-window caboose", length_ft=37, truck_centres_ft=25,
            tare_t=24, capacity_t=0, height_ft=14.5, wheel_in=33, color=col, trim=trim, era="1950-1990")
    pas = [("coach", 85, 59.5, 14.5, 55, (0.40, 0.41, 0.42), R["GPS"], "GPS intercity coach"),
           ("coach", 85, 59.5, 14.5, 55, (0.012, 0.045, 0.022), (0.62, 0.55, 0.36), "IHR heritage coach (green)"),
           ("coach", 80, 56.0, 14.0, 52, (0.10, 0.015, 0.02), (0.60, 0.42, 0.08), "NWC coach (maroon)"),
           ("coach", 72, 50.0, 13.8, 48, (0.20, 0.20, 0.20), (0.45, 0.03, 0.02), "GPS short coach"),
           ("coach", 85, 59.5, 14.5, 56, (0.45, 0.46, 0.47), (0.008, 0.020, 0.075), "LKN coach (stainless)"),
           ("coach", 85, 59.5, 14.5, 56, (0.45, 0.46, 0.47), (0.45, 0.10, 0.008), "CBR coach (stainless)"),
           ("coach", 80, 56.0, 14.0, 52, (0.11, 0.035, 0.015), (0.70, 0.52, 0.15), "IHR heritage coach (red)"),
           ("bilevel", 85, 59.5, 15.8, 60, (0.44, 0.44, 0.45), (0.05, 0.18, 0.35), "Redrock Commuter bilevel coach"),
           ("bilevel", 85, 59.5, 15.8, 60, (0.44, 0.44, 0.45), (0.10, 0.35, 0.12), "North Shore bilevel coach"),
           ("bilevel", 85, 59.5, 15.8, 62, (0.44, 0.44, 0.45), (0.05, 0.18, 0.35), "Redrock Commuter bilevel cab car"),
           ("bilevel", 85, 59.5, 15.8, 62, (0.44, 0.44, 0.45), (0.10, 0.35, 0.12), "North Shore bilevel cab car"),
           ("metro", 75, 52.0, 12.0, 38, (0.40, 0.41, 0.43), (0.05, 0.40, 0.10), "Lakeport Transit metro car (Green Line)"),
           ("metro", 75, 52.0, 12.0, 38, (0.40, 0.41, 0.43), (0.70, 0.45, 0.02), "Lakeport Transit metro car (Gold Line)"),
           ("metro", 60, 42.0, 11.5, 32, (0.42, 0.42, 0.43), (0.35, 0.05, 0.40), "Redrock Metro car (short)"),
           ("metro", 75, 52.0, 12.0, 38, (0.85, 0.85, 0.83), (0.02, 0.08, 0.35), "Redrock Metro car (white)"),
           ("streetcar", 52, 30.0, 11.8, 30, (0.05, 0.25, 0.10), (0.80, 0.78, 0.72), "Lakeport streetcar (green)"),
           ("streetcar", 52, 30.0, 11.8, 30, (0.02, 0.10, 0.35), (0.80, 0.78, 0.72), "Lakeport streetcar (blue)"),
           ("streetcar", 66, 38.0, 11.8, 36, (0.55, 0.06, 0.03), (0.80, 0.78, 0.72), "Lakeport streetcar (long)"),
           ("streetcar", 52, 30.0, 11.8, 30, (0.70, 0.55, 0.05), (0.10, 0.10, 0.10), "Juniper Flats interurban car"),
           ("emu", 85, 59.5, 14.0, 65, (0.42, 0.42, 0.43), (0.05, 0.25, 0.45), "Westbrook electric multiple unit"),
           ("emu", 85, 59.5, 14.0, 65, (0.42, 0.42, 0.43), (0.45, 0.03, 0.02), "North Line electric multiple unit"),
           ("emu", 85, 59.5, 14.0, 65, (0.42, 0.42, 0.43), (0.10, 0.35, 0.12), "North Shore electric multiple unit"),
           ("coach", 85, 59.5, 14.5, 56, (0.012, 0.045, 0.022), (0.62, 0.55, 0.36), "IHR intercity coach (green)"),
           ("coach", 85, 59.5, 14.5, 56, (0.008, 0.020, 0.075), (0.80, 0.55, 0.02), "LKN intercity coach (blue)"),
           ("coach", 85, 59.5, 14.5, 56, BOXCAR_RED, (0.30, 0.30, 0.30), "PRW intercity coach"),
           ("coach", 72, 50.0, 13.8, 46, (0.45, 0.10, 0.008), (0.02, 0.02, 0.02), "CBR short coach"),
           ("coach", 72, 50.0, 13.8, 46, (0.09, 0.015, 0.02), (0.60, 0.42, 0.08), "NWC short coach")]
    for k, (style, ft, tc, h, t, col, band, name) in enumerate(pas):
        add(passenger.passenger_car, f"ih_pas{k:02d}_{style}", name, style=style, length_ft=ft, truck_centres_ft=tc,
            tare_t=t, capacity_t=10, height_ft=h, wheel_in=26 if style == "streetcar" else 34 if style == "metro" else 36,
            color=col, band=band, cab="cab car" in name, era="1950-today")
    return out[:87]


CARS += more_cars()


def main(ids):
    kit.textures()
    for spec in DIESELS + ELECTRICS:
        if ids and spec["id"] not in ids:
            continue
        loco = road_switcher(spec)
        if "--quick" in sys.argv:
            loco.bake = False
        loco.samples = 8
        loco.save()
    for spec in STEAMS:
        if ids and spec["id"] not in ids:
            continue
        engine, tender = steam_locomotive(spec)
        for vh in (engine, tender):
            if "--quick" in sys.argv:
                vh.bake = False
            vh.samples = 8
            vh.save()
    for build, spec in CARS:
        if ids and spec["id"] not in ids:
            continue
        v = build(spec)
        if "--quick" in sys.argv:
            v.bake = False
        v.save()


if __name__ == "__main__":
    main([a for a in sys.argv[1:] if not a.startswith('--')])
