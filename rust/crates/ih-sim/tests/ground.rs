//! SimTests.cpp's real-ground, ground cover, erosion and pond checks.
mod common;

use common::Checks;
use ih_sim::cover::Cover;
use ih_sim::ground::{info, Cell, Ground, Material};
use ih_sim::ponds::{Basin, Ponds, LEVELS};

const K_PI: f64 = 3.14159265358979;

/// the slope of a pile's flank along +x, between a quarter and three quarters of the way to its foot
fn flank(g: &Ground, c: i32, floor: f64) -> f64 {
    let mut foot = c;
    while foot < g.nx() - 1 && g.surface(foot, c) > floor + 0.01 {
        foot += 1;
    }
    let a = c + (foot - c) / 4;
    let b = c + 3 * (foot - c) / 4;
    ((g.surface(a, c) - g.surface(b, c)) / ((b - a) as f64 * g.cell_size())).atan() * 180.0 / K_PI
}

fn cell(material: Material, fill: f32, water: f32, density: f32, bond: f32) -> Cell {
    Cell { material, fill, water, density, bond }
}

#[test]
fn piles() {
    let mut k = Checks::new();
    let piles = [
        (Material::Sand, 31.0, 37.0, "dry sand piles at its angle of repose, 34 deg"),
        (Material::Gravel, 37.0, 43.0, "gravel piles at about 40 deg"),
        (Material::Snow, 34.0, 42.0, "fresh snow piles at about 38 deg"),
        (Material::Dirt, 33.0, 45.0, "dumped dirt piles at 35 to 45 deg"),
        (Material::Mud, 6.0, 16.0, "mud slumps flat, about 12 deg"),
        (Material::Coal, 35.0, 41.0, "dumped coal piles at about 38 deg (the yards' piles)"),
        (Material::Ore, 33.0, 39.0, "crushed ore piles at about 36 deg"),
    ];
    for (m, lo, hi, what) in piles {
        let mut g = Ground::new(41, 41, 40, 0.1);
        g.fill_to(0.3, Material::Bedrock);
        let before = g.mass();
        g.pour(20, 20, m, 0.12, true);
        let f = flank(&g, 20, 0.3);
        k.check_v(f > lo && f < hi, what, f);
        let off = g.mass() - before - 0.12 * info(m).density;
        k.check_v(off.abs() < 0.5, &format!("pouring {} makes and loses nothing (kg off)", info(m).name), off);
    }
    k.done();
}

#[test]
fn cuts_and_packing() {
    let mut k = Checks::new();
    // undisturbed dirt holds a vertical cut up to its critical height (about 2.9 m), not beyond
    let cut = |depth: f64| {
        let mut g = Ground::new(40, 4, 36, 0.25);
        g.fill_to(8.0, Material::Dirt);
        for j in 0..4 {
            for i in 20..40 {
                for kk in ((8.0 - depth) / 0.25) as i32..36 {
                    *g.at_mut(i, j, kk) = Cell::default();
                }
            }
        }
        g.settle(4000);
        g.surface(19, 1) - g.surface(21, 1) // the step at the cut's edge
    };
    let c2 = cut(2.0);
    k.check_v(c2 > 1.9, "a 2 m vertical cut in undisturbed dirt stands", c2);
    let c5 = cut(5.0);
    k.check_v(c5 < 3.4, "a 5 m vertical cut in dirt fails back to about its critical height", c5);

    // damp sand holds a small vertical face (a sandcastle), dry sand doesn't
    let sand_hole = |water: f64| {
        let mut g = Ground::new(30, 4, 20, 0.1);
        g.fill_to(1.0, Material::Sand);
        g.wet(0, 29, 0, 3, water, true);
        for j in 0..4 {
            for i in 15..30 {
                for kk in 7..20 {
                    *g.at_mut(i, j, kk) = Cell::default();
                }
            }
        }
        g.settle(4000);
        g.surface(14, 1) - g.surface(16, 1)
    };
    let damp = sand_hole(0.3);
    k.check_v(damp > 0.25, "damp sand holds a 0.3 m vertical face", damp);
    let dry = sand_hole(0.0);
    k.check_v(dry < 0.15, "dry sand won't: it slides to its slope", dry);

    // fresh snow packs down hard under a load, keeping its mass
    {
        let mut g = Ground::new(6, 6, 40, 0.05);
        g.fill_to(0.2, Material::Bedrock);
        for kk in 4..24 {
            for j in 0..6 {
                for i in 0..6 {
                    *g.at_mut(i, j, kk) = cell(Material::Snow, 1.0, 0.0, 100.0, 0.3);
                }
            }
        }
        let mass = g.mass();
        let depth = g.surface(3, 3) - 0.2;
        g.press(0, 5, 0, 5, 100e3, true); // a loaded wheel or a plow's weight on it
        let after = g.surface(3, 3) - 0.2;
        k.check_v(after < depth * 0.4, "1 m of fresh snow packs to under 0.4 m under 100 kPa (m)", after);
        k.check_v((g.mass() - mass).abs() < 0.01 * mass, "packing snow keeps its mass (kg)", g.mass() - mass);
        let hc = Ground::critical_height(g.at(3, 3, 5));
        k.check_v(hc > 3.0, "packed snow stands a tall vertical face (m)", hc);
    }

    // pressing snow on dirt packs both, and the snow stays a layer on top (it doesn't vanish into the dirt)
    {
        let mut g = Ground::new(4, 4, 20, 0.25);
        g.fill_to(0.5, Material::Bedrock);
        for j in 0..4 {
            for i in 0..4 {
                for kk in 2..10 {
                    *g.at_mut(i, j, kk) = cell(Material::Dirt, 1.0, 0.1, 1400.0, 1.0);
                }
                *g.at_mut(i, j, 10) = cell(Material::Snow, 1.0, 0.0, 250.0, 0.6);
            }
        }
        g.press(0, 3, 0, 3, 150e3, true);
        k.check(g.top_material(1, 1) == Material::Snow, "pressed snow stays on top of the dirt");
    }

    // soaked dirt turns to mud and slumps out
    {
        let mut g = Ground::new(41, 41, 30, 0.1);
        g.fill_to(0.3, Material::Bedrock);
        g.pour(20, 20, Material::Dirt, 0.1, true);
        let steep = flank(&g, 20, 0.3);
        g.wet(0, 40, 0, 40, 1.0, true);
        k.check(g.top_material(20, 20) == Material::Mud, "soaked dirt turns to mud");
        let f = flank(&g, 20, 0.3);
        k.check_v(f < steep - 15.0, "and the pile slumps out flat (deg)", f);
    }
    k.done();
}

#[test]
fn digging() {
    let mut k = Checks::new();
    // digging beside piles on layered ground comes to rest, and nothing spreads into slivers up the air
    {
        let mut g = Ground::new(24, 24, 24, 0.25);
        g.fill_to(1.0, Material::Bedrock);
        for j in 0..24 {
            for i in 0..24 {
                for kk in 4..11 {
                    *g.at_mut(i, j, kk) = if kk < 10 {
                        cell(Material::Dirt, 1.0, 0.1, 1400.0, 1.0)
                    } else {
                        cell(Material::Snow, 1.0, 0.0, 250.0, 0.6)
                    };
                }
            }
        }
        g.pour(7, 12, Material::Sand, 0.8, false);
        g.pour(16, 12, Material::Gravel, 0.8, false);
        g.settle(4000);
        let before = g.mass();
        let dug = g.dig(12.5, 6.5, 8.0, 1.0, false);
        let passes = g.settle(4000);
        let mut top: f64 = 0.0;
        for kk in 0..24 {
            for j in 0..24 {
                for i in 0..24 {
                    if g.at(i, j, kk).material != Material::Air {
                        top = top.max((kk + 1) as f64 * 0.25);
                    }
                }
            }
        }
        k.check_v(passes < 4000, "a dig beside two piles comes to rest (passes)", passes as f64);
        k.check_v(top < 3.6, "and nothing climbs into the air (highest m)", top);
        k.check_v((g.mass() + dug - before).abs() < 1.0, "and the mass adds up (kg off)", g.mass() + dug - before);
    }

    // rock holds an overhang; loose ground with nothing under it falls in
    {
        let mut g = Ground::new(20, 4, 20, 0.25);
        g.fill_to(3.0, Material::Sand);
        g.fill_box(0, 19, 0, 3, 12, 13, Material::Rock); // a rock layer 3.0 to 3.5 m up
        g.fill_box(0, 19, 0, 3, 14, 15, Material::Sand); // sand on top of it
        g.dig(10.0, 2.0, 8.0, 0.75, true); // dig a hole in the sand just under the rock
        k.check(g.at(10, 1, 12).material == Material::Rock, "the rock over the hole stays up (an overhang)");
        let mut h = Ground::new(20, 4, 20, 0.25);
        h.fill_to(4.0, Material::Sand);
        let mass = h.mass();
        let dug = h.dig(10.0, 2.0, 6.0, 1.0, true); // a hole deep in sand
        let pocket = (0..15)
            .any(|kk| h.at(10, 1, kk).material == Material::Air && h.at(10, 1, kk + 1).material == Material::Sand);
        k.check(!pocket, "sand over a hole falls in: no pocket left under it");
        k.check_v(
            (h.mass() + dug - mass).abs() < 1.0,
            "what's dug out plus what's left is what was there (kg off)",
            h.mass() + dug - mass,
        );
    }
    k.done();
}

#[test]
fn living_ground_cover() {
    let mut k = Checks::new();
    let mut cover = Cover::new();
    cover.set_base(&vec![255u8; 64 * 64], 64, 0.0, 0.0, 4.0); // a full meadow, 256 m across
    cover.set_day(150.0); // the end of May
    k.check((cover.grass(100.0, 100.0) - 1.0).abs() < 1e-9, "untouched meadow stands full");
    cover.clear(100.0, 100.0, 3.0);
    k.check(cover.grass(100.0, 100.0) < 1e-6, "dug ground is bare");
    k.check(cover.grass(110.0, 100.0) > 0.999, "a few metres off the hole the grass is untouched");
    let once = cover.take_changes().len() == 1;
    k.check(once && cover.take_changes().is_empty(), "the change is reported once");
    cover.set_day(150.0 + 14.0);
    let two_weeks = cover.grass(100.0, 100.0);
    k.check_v(two_weeks > 0.35 && two_weeks < 0.6, "about half back two weeks into summer", two_weeks);
    cover.set_day(150.0 + 60.0);
    k.check_v(cover.grass(100.0, 100.0) > 0.9, "nearly all back after two summer months", cover.grass(100.0, 100.0));
    let mut winter = Cover::new();
    winter.set_base(&vec![255u8; 64 * 64], 64, 0.0, 0.0, 4.0);
    winter.set_day(340.0); // early December
    winter.clear(50.0, 50.0, 2.0);
    winter.set_day(340.0 + 60.0); // early February
    k.check_v(winter.grass(50.0, 50.0) < 0.01, "nothing grows back over the winter", winter.grass(50.0, 50.0));
    winter.set_day(340.0 + 200.0); // the next June
    k.check_v(winter.grass(50.0, 50.0) > 0.3, "it comes back the next spring", winter.grass(50.0, 50.0));
    let season = Cover::growing_days(0.0, 365.0);
    k.check_v(season > 120.0 && season < 200.0, "a growing season of four to six months", season);
    let mut trodden = Cover::new();
    trodden.set_base(&vec![128u8; 64 * 64], 64, 0.0, 0.0, 4.0); // a thin meadow
    trodden.trample(30.0, 30.0, 1.0, 0.6);
    let t = trodden.grass(30.25, 30.25);
    k.check_v(t > 0.15 && t < 0.3, "trampling flattens most of what stands, in proportion", t);
    k.check(
        trodden.any_patch_in(20.0, 20.0, 40.0, 40.0) && !trodden.any_patch_in(100.0, 100.0, 120.0, 120.0),
        "patches only where something happened",
    );
    k.done();
}

struct StormResult {
    lost: f64,
    mass_error: f64,
    water_error: f64,
    foot_rise: f64,
}

/// a 10 m ramp at 1 in 5 of the given material on bedrock, open at its foot, in an inch-an-hour storm for a quarter of
/// an hour of real time with a gully's stream (~2.5 gal a second) coming in at its top
fn storm(m: Material, open_foot: bool) -> StormResult {
    let mut g = Ground::new(40, 3, 16, 0.25);
    for i in 0..40 {
        let top = 0.5 + 0.2 * (i as f64 * 0.25); // rises 1 in 5 to the east
        g.fill_box(i, i, 0, 2, 0, 0, Material::Bedrock);
        let kk = (top / 0.25) as i32;
        g.fill_box(i, i, 0, 2, 1, kk - 1, m);
        for j in 0..3 {
            g.pour(i, j, m, (top - kk as f64 * 0.25) * 0.0625, false); // a smooth slope
        }
    }
    g.set_open_edges(open_foot);
    let mass0 = g.mass();
    let (mut upper0, mut foot0) = (0.0, 0.0);
    for i in 20..40 {
        upper0 += g.surface(i, 1);
    }
    for i in 0..20 {
        foot0 += g.surface(i, 1);
    }
    let inch_per_second = 0.0254 / 3600.0;
    let mut rained = 0.0;
    for _ in 0..900 {
        g.rain(inch_per_second * 1.0);
        rained += inch_per_second * 40.0 * 3.0 * 0.0625;
        // a stream from up the hill coming in at the top end (the ground above drains here)
        for j in 0..3 {
            g.add_water(39, j, 0.05);
        }
        rained += 3.0 * 0.05 * 0.0625;
        g.flow_step(1.0);
    }
    let (mut upper, mut foot) = (0.0, 0.0);
    for i in 20..40 {
        upper += g.surface(i, 1);
    }
    for i in 0..20 {
        foot += g.surface(i, 1);
    }
    StormResult {
        lost: (upper0 - upper) / 20.0,
        mass_error: (g.mass() + g.sediment() + g.sediment_exported() - mass0).abs() / mass0,
        water_error: (g.water_volume() + g.water_soaked() + g.water_exported() - rained).abs() / rained,
        foot_rise: (foot - foot0) / 20.0,
    }
}

#[test]
fn erosion() {
    let mut k = Checks::new();
    let sand = storm(Material::Sand, true);
    let gravel = storm(Material::Gravel, true);
    let rock = storm(Material::Rock, true);
    let dirt = storm(Material::Dirt, true);
    let basin = storm(Material::Sand, false);
    k.check_v(sand.mass_error < 1e-6, "erosion makes and loses no ground (held + carried + carried off)", sand.mass_error);
    k.check_v(sand.water_error < 1e-6, "no water made or lost (standing + soaked in + run off)", sand.water_error);
    k.check_v(sand.lost > 0.005, "running water cuts into a sand slope (m off the upper half)", sand.lost);
    k.check_v(dirt.lost < sand.lost, "dirt holds better than sand (cohesion)", dirt.lost);
    k.check_v(gravel.lost < sand.lost * 0.5, "gravel needs far faster water to move", gravel.lost);
    k.check_v(rock.lost.abs() < 1e-9 && rock.mass_error < 1e-9, "rock doesn't wash away", rock.lost);
    k.check_v(
        basin.foot_rise > 0.0,
        "what the stream cuts from the slope settles where it meets standing water (m built up under the pond)",
        basin.foot_rise,
    );
    k.done();
}

#[test]
fn ponds() {
    let mut k = Checks::new();
    // a bowl 100 m across and 3 m deep (a cone), with 10 acres of slope draining into it
    let mut bowl = Basin { bottom: 100.0, brim: 103.0, catchment: 40000.0, ..Basin::default() };
    for kk in 0..LEVELS {
        let d = 3.0 * kk as f64 / (LEVELS - 1) as f64;
        let r = 50.0 * d / 3.0;
        bowl.area[kk] = (3.14159 * r * r) as f32;
        bowl.volume[kk] = (3.14159 * r * r * d / 3.0) as f32;
    }
    let mut ponds = Ponds::new();
    ponds.add(bowl);
    let (inch, hour) = (0.0254, 3600.0);
    // an inch an hour of heavy rain for an hour, half of it running off the slope (real numbers, real clock)
    ponds.step(hour, 0.5 * inch / hour, inch / hour, 0.0);
    let after = ponds.water(0);
    k.check_v((after - (0.5 * inch * (40000.0 - 0.0) + 0.0)).abs() < 30.0, "a storm's run-off gathers in the hollow, by volume", after);
    k.check_v(
        ponds.level(0) > 100.0 && ponds.level(0) < 103.0,
        "it stands as a pond part way up",
        (ponds.level(0) - 100.0) as f64,
    );
    // keep it raining: it fills to the brim, and everything past that spills on downstream (none is lost or made)
    let mut inflow = after;
    for _ in 0..30 {
        let a = ponds.area(0);
        inflow += 0.5 * inch * (40000.0 - a) + inch * a;
        ponds.step(hour, 0.5 * inch / hour, inch / hour, 0.0);
    }
    let spilled = ponds.take_spilled();
    k.check_v(ponds.full() == 1, "a long wet spell fills it to the brim", ponds.water(0) / ponds.capacity(0));
    k.check_v(
        (inflow - (ponds.water(0) + spilled)).abs() < inflow * 0.03,
        "water in = water held + water spilled",
        (ponds.water(0) + spilled) / inflow,
    );
    // dry weather: a quarter inch a day from its surface; a 3 ft deep pond lasts months, not hours
    let mut days = 0;
    while ponds.wet() > 0 && days < 2000 {
        ponds.step(86400.0, 0.0, 0.0, 0.25 * inch / 86400.0);
        days += 1;
    }
    k.check_v(days > 60 && days < 1500, "a brim-full pond dries out over months of dry weather", days as f64);
    k.done();
}
