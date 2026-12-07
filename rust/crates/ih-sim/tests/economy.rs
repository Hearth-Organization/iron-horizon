//! SimTests.cpp's industry, detector, towns-and-industry checks, and the world data.
mod common;

use common::Checks;
use ih_sim::detector::scan_train;
use ih_sim::economy::*;
use ih_sim::industry::{next_spot, work, Industry, Spotting};
use ih_sim::math::Vec3;
use ih_sim::track::TrackSpline;
use ih_sim::train::*;
use ih_sim::world_data;

fn flat() -> TrackSpline {
    TrackSpline::new(vec![Vec3::new(0.0, 0.0, 0.0), Vec3::new(10000.0, 0.0, 0.0), Vec3::new(20000.0, 0.0, 0.0)], 0.5)
}

#[test]
fn a_quarry_loads_hoppers_a_plant_empties_them() {
    let mut k = Checks::new();
    let mut train = Train::new();
    train.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
    for _ in 0..5 {
        train.add_car(covered_hopper(false));
    }
    train.add_car(boxcar(false)); // not a hopper: the chute passes it by
    train.place_at(2000.0);
    let mut quarry = Industry::new("Granite quarry", "crushed stone", true, 1500.0, 458.0, 2.0e6, 4.0e6, 83.0);
    let before = train.total_mass() + quarry.stock;
    let mut t = 0.0;
    let mut spotted = 0;
    // spot each car in turn: move the train so the car's under the chute (here, by placing it), let it fill
    let mut next = next_spot(&quarry, &train);
    while next > -1e8 && t < 7200.0 {
        train.place_at(next);
        spotted += 1;
        let mut s = Spotting::default();
        let mut n = 0;
        while n < 20000 && !s.done {
            s = work(&mut quarry, &mut train, 0.1);
            t += 0.1;
            n += 1;
        }
        next = next_spot(&quarry, &train);
    }
    k.check_v(spotted == 5, "the quarry loads each of the five hoppers in turn, not the boxcar", spotted as f64);
    let full = train.cars().iter().filter(|c| c.spec.bulk).all(|c| c.spec.load_mass >= c.spec.capacity - 1.0);
    k.check(full, "every hopper leaves full (110 tons each)");
    k.check_v(t > 5.0 * 200.0 && t < 5.0 * 260.0, "about 4 minutes a car under the chute (s for five)", t);
    k.check(
        (train.total_mass() + quarry.stock - before - 83.0 * t).abs() < 1000.0,
        "what goes into the cars came off the pile (and the crusher kept going)",
    );
    let mut plant = Industry::new("Ready-mix plant", "crushed stone", false, 1500.0, 300.0, 0.0, 1.0e6, 11.0);
    t = 0.0;
    let mut next = next_spot(&plant, &train);
    while next > -1e8 && t < 7200.0 {
        train.place_at(next);
        let mut s = Spotting::default();
        let mut n = 0;
        while n < 20000 && !s.done {
            s = work(&mut plant, &mut train, 0.1);
            t += 0.1;
            n += 1;
        }
        next = next_spot(&plant, &train);
    }
    let empty = train.cars().iter().filter(|c| c.spec.bulk).all(|c| c.spec.load_mass <= 1.0);
    k.check(empty, "the plant empties every hopper");
    k.check_v(
        plant.stock > 4.0e5 && plant.stock < 5.5e5,
        "and has the stone in its bins, less what it's used (t)",
        plant.stock / 907.2,
    );
    k.done();
}

fn work_out(industry: &mut Industry, train: &mut Train, mut each: impl FnMut(&Spotting)) {
    let mut s = Spotting::default();
    let mut n = 0;
    while n < 20000 && !s.done {
        s = work(industry, train, 0.1);
        each(&s);
        n += 1;
    }
}

#[test]
fn industries_carry_the_economys_cargo() {
    let mut k = Checks::new();
    let mut train = Train::new();
    train.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
    let mut hopper = covered_hopper(false);
    hopper.kind = car_kind_of_id("ih_ohop1").into();
    let mut flatcar = boxcar(false);
    flatcar.kind = car_kind_of_id("ih_flat60_cbr").into();
    train.add_car(hopper);
    train.add_car(flatcar.clone());
    train.add_car(flatcar);
    train.place_at(2000.0);
    let mut camp = Industry::new("Logging camp", "logs", true, 1500.0, 300.0, 2.0e5, 4.0e5, 0.0);
    camp.cargo = Cargo::Logs as i32;
    camp.x = 100.0;
    camp.y = 200.0;
    camp.clock = 50.0;
    let mut loaded = 0;
    let mut next = next_spot(&camp, &train);
    while next > -1e8 && loaded < 10 {
        train.place_at(next);
        loaded += 1;
        work_out(&mut camp, &mut train, |_| {});
        next = next_spot(&camp, &train);
    }
    k.check_v(
        loaded == 2 && train.cars()[1].spec.load_mass < 1.0,
        "logs go on the two flatcars, not in the hopper",
        loaded as f64,
    );
    let c2 = &train.cars()[2].spec;
    k.check(
        c2.cargo == Cargo::Logs as i32 && c2.loaded_x == 100.0 && c2.loaded_at == 50.0,
        "a loaded car remembers its cargo and where and when it was loaded",
    );
    let mut stone = Industry::new("Ready-mix plant", "stone", false, 1500.0, 300.0, 0.0, 1.0e6, 0.0);
    stone.cargo = Cargo::Stone as i32;
    k.check(next_spot(&stone, &train) < -1e8, "a stone pit has nothing to take from cars of logs");
    let mut mill = Industry::new("Sawmill", "logs", false, 1500.0, 300.0, 0.0, 1.0e6, 0.0);
    mill.cargo = Cargo::Logs as i32;
    let (mut tons, mut from_x) = (0.0, 0.0);
    let mut next = next_spot(&mill, &train);
    while next > -1e8 && tons < 1e6 {
        train.place_at(next);
        work_out(&mut mill, &mut train, |s| {
            tons += s.moved / 907.2;
            if s.car >= 0 {
                from_x = s.from_x;
            }
        });
        next = next_spot(&mill, &train);
    }
    k.check_v(
        (tons - 2.0 * 85000.0 / 907.2).abs() < 1.0 && from_x == 100.0,
        "the sawmill takes in both cars of logs and knows where they came from",
        tons,
    );
    k.check(train.cars()[2].spec.cargo == -1, "an emptied car is free for another load");
    k.check(
        carries("centerbeam", Cargo::Lumber)
            && carries("tank car", Cargo::Oil)
            && !carries("tank car", Cargo::Coal)
            && default_cargo("covered hopper") == Cargo::Grain,
        "which cars carry what",
    );
    k.done();
}

#[test]
fn a_flood_loadout() {
    let mut k = Checks::new();
    // research: hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-dust (0.1-0.7 mph, 60-180 s a car)
    let _ = flat();
    let mut train = Train::new();
    train.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
    let mut hopper = covered_hopper(false);
    hopper.kind = car_kind_of_id("ih_ohop1").into();
    for _ in 0..5 {
        train.add_car(hopper.clone());
    }
    let mut mine = Industry::new("Coal mine", "coal", true, 3000.0, 1220.0, 1.0e7, 2.0e7, 0.0);
    mine.cargo = Cargo::Coal as i32;
    mine.flood = true;
    let creep = 0.5 * 0.44704; // 0.5 mph
    train.place_at(1000.0);
    let mut head = next_spot(&mine, &train) - hopper.length * 0.5 - 2.0; // the first car's leading end just short of the chute
    train.place_at(head);
    let (mut seconds, mut first_full) = (0.0, -1.0);
    for _ in 0..20000 {
        head += creep * 0.1; // pulling through, the first car first
        train.place_at(head);
        train.set_speed(creep);
        work(&mut mine, &mut train, 0.1);
        seconds += 0.1;
        let c1 = &train.cars()[1].spec;
        if first_full < 0.0 && c1.load_mass >= c1.capacity - 1.0 {
            first_full = seconds;
        }
        if train.cars()[5].position > mine.spot + hopper.length {
            break;
        }
    }
    let all_full = (1..=5).all(|c| train.cars()[c].spec.load_mass >= train.cars()[c].spec.capacity - 1.0);
    k.check_v(all_full, "a flood loadout fills every car without the train stopping", seconds);
    k.check_v(
        first_full > 40.0 && first_full < 180.0,
        "a car fills in about a minute at half a mile an hour (60-180 s at real loadouts)",
        first_full,
    );
    k.done();
}

#[test]
fn defect_detectors() {
    let mut k = Checks::new();
    let mut t = Train::new();
    let loco = CarSpec { axles: 6, ..CarSpec::default() };
    let car = CarSpec { axles: 4, ..CarSpec::default() };
    t.add_locomotive(loco, LocomotiveSpec::default());
    t.add_car(car.clone());
    t.add_car(car);
    let ok = scan_train(&t, 8.24, 47.6);
    let mut pass = ok.axles == 14 && ok.hot_wheels.is_empty() && ok.mph == 48;
    pass = pass && ok.text == "Iron Horizon detector, milepost 8.2. No defects. Total axles 14. Train speed 48.";
    t.cars_mut()[2].handbrake = true; // the last car's handbrake left on
    let hot = scan_train(&t, 8.24, 40.0);
    pass = pass && hot.hot_wheels.len() == 4 && hot.hot_wheels[0] == 11 && hot.text.contains("Hot wheel, axle 11.");
    k.check(pass, "a detector counts the axles, reads the speed, and calls a braked car's hot wheels by axle");
    k.done();
}

fn build(linked: bool) -> World {
    let mut w = World::default();
    let a = add_station(&mut w, "Hollis", 0.0, 0.0);
    let b = add_station(&mut w, "Pinecrest", 16093.0, 0.0);
    seed_town(&mut w, "Hollis", a, 0.0, 2, 9, 9, 9);
    seed_town(&mut w, "Pinecrest", b, 0.0, 2, 9, 9, 9);
    if linked {
        w.linked[a as usize][b as usize] = 1;
        w.linked[b as usize][a as usize] = 1;
    }
    w
}

#[test]
fn towns_and_industry() {
    let mut k = Checks::new();
    let mut w = build(false);
    k.check_v(
        w.towns.len() == 2 && w.roads.len() > 8 && w.lots.len() > 40,
        "a seeded town lays a street grid with lots",
        w.lots.len() as f64,
    );
    let built = w.lots.iter().filter(|l| l.level > 0).count();
    let shops = w.lots.iter().filter(|l| l.zone == Zone::Commercial).count();
    let homes = w.lots.iter().filter(|l| l.zone == Zone::Residential).count();
    k.check_v(built > 10 && shops > 0 && homes > shops, "it starts built up, with homes and a main street of shops", built as f64);
    tick(&mut w);
    k.check_v(
        w.towns[0].population > 50 && w.towns[0].population < 2000,
        "a size-2 town starts with a few hundred people",
        w.towns[0].population as f64,
    );

    // industry: a farm makes grain and livestock, a food plant makes food only once it gets both
    {
        let mut f = World::default();
        let s1 = add_station(&mut f, "Farm siding", 0.0, 0.0);
        let s2 = add_station(&mut f, "Plant siding", 32186.0, 0.0); // 20 miles
        let farm = add_plant(&mut f, IndustryKind::Farm, "Kessler Farms", 0.0, 0.0, s1, 1) as usize;
        let mill = add_plant(&mut f, IndustryKind::FoodPlant, "Valley Foods", 32186.0, 0.0, s2, 1) as usize;
        for _ in 0..1440 {
            tick(&mut f); // an hour of real time
        }
        let grain = f.plants[farm].stock[Cargo::Grain as usize];
        k.check_v(grain > 190.0 && grain < 300.0, "a farm grows about 210 tons of grain an hour (a bit more as it grows)", grain);
        k.check(f.plants[mill].stock[Cargo::Food as usize] == 0.0, "a food plant with nothing coming in makes nothing");
        let g = collect(&mut f, s1, Cargo::Grain, 100.0);
        let l = collect(&mut f, s1, Cargo::Livestock, 43.0);
        k.check_v((g - 100.0).abs() < 1e-6 && l > 40.0, "cars load what the farm has on hand", g + l);
        let pay = deliver(&mut f, s2, Cargo::Grain, g, 0.0, 0.0, 1.0);
        deliver(&mut f, s2, Cargo::Livestock, l, 0.0, 0.0, 1.0);
        k.check_v(pay > 100.0 && pay < 140.0, "100 tons of grain 20 miles on time pays about $120", pay);
        let late = deliver(&mut f, s2, Cargo::Grain, 0.0, 0.0, 0.0, 1.0);
        k.check(late == 0.0, "an empty delivery pays nothing");
        for _ in 0..200 {
            tick(&mut f);
        }
        let food = f.plants[mill].stock[Cargo::Food as usize];
        k.check_v(food > 25.0, "with both delivered the food plant makes food", food);
        k.check(deliver(&mut f, s2, Cargo::Coal, 50.0, 0.0, 0.0, 1.0) == 0.0, "nobody at the food plant takes coal: no pay");
        // a load that takes too long pays less (livestock: fresh 4 hours)
        let mut f2 = f.clone();
        let quick = deliver(&mut f, s2, Cargo::Livestock, 10.0, 0.0, 0.0, 2.0);
        let slow = deliver(&mut f2, s2, Cargo::Livestock, 10.0, 0.0, 0.0, 10.0);
        k.check_v(slow < quick * 0.6, "livestock 10 hours on the way pays much less than in 2", slow / quick);
        // a farm nobody serves piles up and shrinks; one whose grain is carried away grows
        let mut idle = f.clone();
        let mut busy = f.clone();
        idle.plants[farm].level = 2;
        busy.plants[farm].level = 2;
        for _ in 0..1440 * 14 {
            // 14 hours: the idle farm's piles fill in about 6
            tick(&mut idle);
            tick(&mut busy);
            collect(&mut busy, s1, Cargo::Grain, 1e9);
            collect(&mut busy, s1, Cargo::Livestock, 1e9);
        }
        k.check_v(idle.plants[farm].level == 1, "a farm nobody serves shrinks", idle.plants[farm].level as f64);
        k.check_v(busy.plants[farm].level >= 3, "a farm whose output is carried away grows", busy.plants[farm].level as f64);
    }

    // towns: one served well and fed grows; one with no trains stalls
    {
        let mut served = build(true);
        let mut lonely = build(false);
        let (a, b) = (0, 1);
        tick(&mut served);
        tick(&mut lonely);
        let start = served.towns[0].population;
        for day in 0..1800 {
            // 75 minutes of real time; a train each way every 15 minutes, with food, goods, fuel, lumber and concrete
            if day % 360 == 0 {
                for s in [a, b] {
                    stopped(&mut served, s);
                    for c in [Cargo::Food, Cargo::Goods, Cargo::Fuel, Cargo::Lumber, Cargo::Concrete] {
                        deliver(&mut served, s, c, 120.0, 30000.0, 0.0, 1.0);
                    }
                }
            }
            tick(&mut served);
            tick(&mut lonely);
        }
        let grown = served.towns[0].population;
        let stalled = lonely.towns[0].population;
        k.check_v(served.towns[0].served() > 0.5, "four trains an hour is good service", served.towns[0].served());
        k.check_v(grown as f64 > start as f64 * 1.5, "a served, supplied town grows", grown as f64 / start as f64);
        k.check_v(
            grown as f64 > stalled as f64 * 1.3,
            "it outgrows a town with no trains",
            grown as f64 / stalled.max(1) as f64,
        );
        let big = served.lots.iter().filter(|l| l.town == 0 && l.level >= 3).count();
        k.check_v(big > 5, "its buildings level up to 3 and more near the station", big as f64);
        k.check_v(
            served.towns[0].ring >= 3 || served.towns[1].ring >= 3,
            "a growing town lays new streets by itself",
            served.towns[0].ring as f64,
        );
        // riders: none between unlinked towns, plenty between linked ones
        k.check(lonely.stations[0].waiting[Cargo::Passengers as usize] == 0.0, "no riders where no train links the towns");
        k.check_v(served.stations[0].riders_to[1] > 5.0, "riders wait for the linked town", served.stations[0].riders_to[1]);
        let mut aboard = vec![];
        let got = board(&mut served, a, &[b], 40, &mut aboard);
        k.check_v(got > 0 && got <= 40 && aboard[0] == got, "a train boards riders up to its seats", got as f64);
        let before = served.money;
        let fare_paid = fare(&mut served, a, b, got, 0.5);
        k.check_v(
            fare_paid > 0.0 && (served.money - before - fare_paid).abs() < 1e-6,
            "fares go to the company",
            fare_paid,
        );
    }

    // the player: a road lays lots, zoning paints them, they build when there's demand, bulldozing clears
    {
        let mut p = build(true);
        let before = p.lots.len();
        let r = add_road(&mut p, &[[-300.0, 900.0], [300.0, 900.0]], 9.0);
        k.check_v(
            r >= 0 && p.roads[r as usize].built && p.lots.len() >= before + 60,
            "a player road gets lots along both sides",
            (p.lots.len() - before) as f64,
        );
        k.check(p.roads[r as usize].town == 0, "the road joins the nearest town");
        let z = zone_area(&mut p, 0.0, 900.0, 400.0, Zone::Residential);
        k.check_v(z >= 60, "zoning paints the road's lots", z as f64);
        p.towns[0].demand[Zone::Residential as usize] = 1.0;
        for _ in 0..400 {
            p.towns[0].stock = [500.0; NEED_COUNT];
            tick(&mut p);
            let d = &mut p.towns[0].demand[Zone::Residential as usize];
            *d = d.max(0.5);
        }
        let up = p.lots[before..].iter().filter(|l| l.level > 0).count();
        k.check_v(up > 10, "zoned lots build when the town wants homes", up as f64);
        let cleared = bulldoze(&mut p, 0.0, 900.0, 50.0, false);
        k.check_v(cleared > 0, "bulldozing clears buildings", cleared as f64);
        let roads = bulldoze(&mut p, 300.0, 900.0, 5.0, true);
        k.check(roads == 1 && p.roads[r as usize].points.is_empty(), "bulldozing a road's end removes it");
    }

    // the same seed grows the same towns
    {
        let mut x = build(true);
        let mut y = build(true);
        for _ in 0..300 {
            stopped(&mut x, 0);
            stopped(&mut y, 0);
            tick(&mut x);
            tick(&mut y);
        }
        let same = x.lots.len() == y.lots.len() && x.lots.iter().zip(&y.lots).all(|(a, b)| a.level == b.level);
        k.check(same, "the same seed grows the same town");
    }
    k.done();
}

#[test]
fn world_data_reads() {
    let mut k = Checks::new();
    k.check(world_data::stations().len() == 57 && world_data::stations()[0].name == "Hollis", "57 stations, Hollis first");
    let b = world_data::bridges();
    k.check(b.bridges.len() == 6 && b.spans.len() == 29 && b.piers.len() == 23, "the main line's 6 bridges");
    let s = world_data::bridge_styles();
    k.check(s.bridges.len() == 57 && s.ground.len() == 2954, "57 styled bridges and their ground");
    k.check(
        world_data::crossings().len() == 5 && world_data::crossings()[0].profile.len() == world_data::CROSSING_HEIGHTS,
        "5 grade crossings with their road profiles",
    );
    k.check(world_data::town_sites().len() == 19 && world_data::town_sites()[0].size == 4, "19 town sites");
    k.done();
}
