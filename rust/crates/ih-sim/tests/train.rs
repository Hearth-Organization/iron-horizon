//! SimTests.cpp's train and steam checks: pulling, the climb, braking, the air brake, wheel slip, leaf film, the
//! sander, the easy controls, and the 4-8-8-4.
mod common;

use common::{mph, Checks};
use ih_sim::line_data::test_line_points;
use ih_sim::math::Vec3;
use ih_sim::steam::SteamEngine;
use ih_sim::track::{Track, TrackSpline};
use ih_sim::train::*;

/// Runs until done() or the time runs out; returns the time taken.
fn run(
    train: &mut Train,
    track: &dyn Track,
    mut controls: impl FnMut(&Train, f64) -> Controls,
    mut done: impl FnMut(&Train) -> bool,
    limit: f64,
    weather: &Weather,
) -> f64 {
    let mut t = 0.0;
    while t < limit && !done(train) {
        let c = controls(train, t);
        train.step(track, 0.05, &c, weather);
        t += 0.05;
    }
    t
}

fn make_train(cars: i32, loaded: bool, head: f64) -> Train {
    let mut train = Train::new();
    train.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
    for i in 0..cars {
        train.add_car(if i % 2 == 1 { boxcar(loaded) } else { covered_hopper(loaded) });
    }
    train.place_at(head);
    train
}

fn level() -> TrackSpline {
    TrackSpline::new(vec![Vec3::new(0.0, 0.0, 0.0), Vec3::new(10000.0, 0.0, 0.0), Vec3::new(20000.0, 0.0, 0.0)], 0.5)
}

fn line() -> TrackSpline {
    TrackSpline::new(test_line_points(), 0.5)
}

fn none() -> Weather<'static> {
    Weather::default()
}

#[test]
fn pulling_on_the_level() {
    let mut k = Checks::new();
    let level = level();
    let mut train = make_train(20, true, 700.0);
    let c = Controls { reverser: Reverser::Forward, throttle: 8, ..Controls::default() };
    let t = run(&mut train, &level, |_, _| c, |t| t.speed() > 8.94, 900.0, &none());
    k.check_v(t > 40.0 && t < 600.0, "20 loaded cars reach 20 mph on the level in notch 8 (s)", t);
    let ordered = train.cars().windows(2).all(|w| {
        let gap = (w[0].position - w[1].position) - (w[0].spec.length + w[1].spec.length) * 0.5;
        gap.abs() < 0.2
    });
    k.check(ordered, "couplers stay inside their slack and springs");
    k.check_v(train.amps() > 200.0 && train.amps() < 1300.0, "the load meter reads amps", train.amps());
    println!("     train: {:.0} t", train.total_mass() / 1000.0);
    k.done();
}

#[test]
fn the_climb() {
    let mut k = Checks::new();
    let line = line();
    let c = Controls { reverser: Reverser::Forward, throttle: 8, sand: true, ..Controls::default() };
    let on_the_grade = 2600.0; // well up the climb, the whole train on 2%
    let mut heavy = make_train(40, true, on_the_grade);
    run(&mut heavy, &line, |_, _| c, |_| false, 300.0, &none());
    k.check_v(
        heavy.head_position() < on_the_grade + 100.0,
        "40 loaded cars stall on the 2% with one unit (m gained)",
        heavy.head_position() - on_the_grade,
    );
    let mut light = make_train(10, false, on_the_grade);
    run(&mut light, &line, |_, _| c, |t| t.head_position() > on_the_grade + 1500.0, 900.0, &none());
    k.check_v(light.head_position() > on_the_grade + 1500.0, "10 empty cars climb it", light.head_position() - on_the_grade);
    k.check_v(mph(light.speed()) > 10.0, "and keep moving at a fair speed (mph)", mph(light.speed()));
    k.done();
}

#[test]
fn braking() {
    let mut k = Checks::new();
    let level = level();
    let stopping_distance = |emergency: bool| {
        let mut train = make_train(20, true, 300.0);
        train.set_speed(17.88); // 40 mph
        let c = Controls {
            reverser: Reverser::Forward,
            train_brake: if emergency { 0.0 } else { 1.0 },
            emergency,
            ..Controls::default()
        };
        let start = train.head_position();
        run(&mut train, &level, |_, _| c, |t| t.speed() <= 0.0, 600.0, &none());
        train.head_position() - start
    };
    let service = stopping_distance(false);
    let emergency = stopping_distance(true);
    k.check_v(service > 400.0 && service < 2000.0, "full service stop from 40 mph, 20 loaded cars (m)", service);
    k.check_v(emergency < service, "an emergency stop is shorter", emergency);
    k.done();
}

#[test]
fn the_air_brake() {
    let mut k = Checks::new();
    let level = level();
    let w = none();
    let mut train = make_train(30, true, 900.0);
    let mut c = Controls { train_brake: 0.5, ..Controls::default() };
    let (mut first_at, mut last_at, mut t) = (-1.0, -1.0, 0.0);
    while t < 30.0 {
        train.step(&level, 0.05, &c, &w);
        t += 0.05;
        if first_at < 0.0 && train.cars()[0].cylinder > 5.0 {
            first_at = t;
        }
        if last_at < 0.0 && train.cars().last().unwrap().cylinder > 5.0 {
            last_at = t;
        }
    }
    k.check_v(
        first_at >= 0.0 && last_at > first_at + 1.0,
        "the last car's brakes set after the first's (s later)",
        last_at - first_at,
    );
    let before = train.cars().last().unwrap().cylinder;
    c.train_brake = 0.0;
    run(&mut train, &level, |_, _| c, |_| false, 15.0, &w); // a short release
    c.train_brake = 1.0;
    run(&mut train, &level, |_, _| c, |_| false, 30.0, &w); // then straight back on, full
    let again = train.cars().last().unwrap().cylinder;
    c.train_brake = 0.0;
    run(&mut train, &level, |_, _| c, |_| false, 15.0, &w);
    let mut fresh = make_train(30, true, 900.0);
    let full = Controls { train_brake: 1.0, ..Controls::default() };
    run(&mut fresh, &level, |_, _| full, |_| false, 30.0, &w);
    let fresh_cyl = fresh.cars().last().unwrap().cylinder;
    k.check_v(again < fresh_cyl - 3.0, "braking again before the reservoirs recharge gives less", fresh_cyl - again);
    k.check_v(before > 15.0 && before < 45.0, "a half application sets about 30 psi", before);
    k.done();
}

#[test]
fn wheel_slip() {
    let mut k = Checks::new();
    let level = level();
    let mut train = make_train(24, true, 700.0);
    let mut c = Controls { reverser: Reverser::Forward, throttle: 8, ..Controls::default() };
    let wet = Weather { wet_rail: true, ..Weather::default() };
    let mut slipped = false;
    run(
        &mut train,
        &level,
        |_, _| c,
        |t| {
            slipped = slipped || t.slipping();
            slipped
        },
        30.0,
        &wet,
    );
    k.check(slipped, "notch 8 from a stand on wet rail slips");
    let mut sanded = make_train(24, true, 700.0);
    c.sand = true;
    run(&mut train, &level, |_, _| Controls { sand: false, ..c }, |_| false, 60.0, &wet);
    run(&mut sanded, &level, |_, _| c, |_| false, 90.0, &wet);
    let dry = train.speed();
    let sanded_speed = sanded.speed();
    k.check_v(sanded_speed >= dry * 0.95, "sanding helps on wet rail (mph)", mph(sanded_speed));
    k.done();
}

#[test]
fn leaf_film() {
    let mut k = Checks::new();
    let level = level();
    let stop_from_40 = |film: f64, loaded: bool| {
        let mut train = make_train(24, loaded, 700.0);
        train.set_speed(17.88);
        // damp leaves: the worst of it
        let w = Weather { wet_rail: true, rail_film: Some(Box::new(move |_| film)), ..Weather::default() };
        let c = Controls { reverser: Reverser::Forward, train_brake: 1.0, ..Controls::default() };
        let from = train.head_position();
        run(&mut train, &level, |_, _| c, |t| t.speed() <= 0.01, 600.0, &w);
        train.head_position() - from
    };
    let clean = stop_from_40(0.0, false);
    let slick = stop_from_40(1.0, false);
    k.check_v(
        slick > clean * 1.4,
        &format!(
            "a leaf film on the rail stretches a train of empties' stop from 40 mph (ft, clean {})",
            (clean * 3.281) as i32
        ),
        slick * 3.281,
    );
    let loaded_clean = stop_from_40(0.0, true);
    let loaded_slick = stop_from_40(1.0, true);
    k.check_v(
        loaded_slick / loaded_clean < slick / clean,
        &format!(
            "a loaded freight's stop stretches far less than the empties' (ft, clean {})",
            (loaded_clean * 3.281) as i32
        ),
        loaded_slick * 3.281,
    );
    let mut train = make_train(24, true, 700.0);
    let mut c = Controls { reverser: Reverser::Forward, throttle: 5, ..Controls::default() };
    let w = Weather { rail_film: Some(Box::new(|_| 1.0)), ..Weather::default() };
    let mut slipped = false;
    run(
        &mut train,
        &level,
        |_, _| c,
        |t| {
            slipped = slipped || t.slipping();
            slipped
        },
        30.0,
        &w,
    );
    k.check(slipped, "notch 5 from a stand on a leaf-slick rail slips");
    let mut sanded = make_train(24, true, 700.0);
    c.sand = true;
    run(&mut sanded, &level, |_, _| c, |_| false, 30.0, &w);
    k.check_v(sanded.speed() > train.speed(), "sanding gets it moving faster on the leaves (mph)", mph(sanded.speed()));
    k.done();
}

#[test]
fn the_sander() {
    let mut k = Checks::new();
    let level = level();
    let start = |auto_sand: bool| {
        let mut train = make_train(24, true, 700.0);
        for car in train.cars_mut().iter_mut().filter(|c| c.is_locomotive) {
            car.loco.auto_sand = auto_sand;
        }
        let c = Controls { reverser: Reverser::Forward, throttle: 8, ..Controls::default() };
        let w = Weather { rail_film: Some(Box::new(|_| 1.0)), ..Weather::default() };
        let mut sanded = false;
        run(
            &mut train,
            &level,
            |_, _| c,
            |t| {
                sanded = sanded || t.cars().iter().any(|car| car.sanding);
                false
            },
            60.0,
            &w,
        );
        (train.speed(), sanded)
    };
    let with_sander = start(true);
    let without = start(false);
    k.check(with_sander.1, "the slip control drops sand when the wheels slip on the leaves");
    k.check_v(
        with_sander.0 > without.0,
        "and the train gets going faster for it (mph after a minute)",
        mph(with_sander.0),
    );
    let mut train = make_train(24, true, 700.0);
    for car in train.cars_mut().iter_mut().filter(|c| c.is_locomotive) {
        car.loco.sand_capacity = 20.0; // 20 kg: dry in under a minute
    }
    let c = Controls { reverser: Reverser::Forward, sand: true, ..Controls::default() };
    run(&mut train, &level, |_, _| c, |_| false, 120.0, &none());
    let locos: Vec<_> = train.cars().iter().filter(|c| c.is_locomotive).collect();
    let dry = locos.iter().all(|c| c.sand_left <= 0.0);
    let sanding_dry = locos.iter().any(|c| c.sanding);
    k.check(dry && !sanding_dry, "held on, the sand boxes run dry and the sanding stops");
    k.done();
}

#[test]
fn the_easy_controls() {
    let mut k = Checks::new();
    let level = level();
    let mut train = make_train(15, true, 700.0);
    let mut easy = EasyDriver::new();
    run(&mut train, &level, |t, _| easy.drive(t, 13.41, 0.0, 0.05), |_| false, 400.0, &none());
    k.check_v((train.speed() - 13.41).abs() < 1.0, "the easy lever holds 30 mph (mph)", mph(train.speed()));
    run(&mut train, &level, |t, _| easy.drive(t, 0.0, 0.0, 0.05), |t| t.speed() <= 0.0, 900.0, &none());
    k.check(train.speed() <= 0.01, "and brings the train to a stop");
    k.done();
}

#[test]
fn steam_the_4_8_8_4() {
    let mut k = Checks::new();
    let line = line();
    let boiler = SteamEngine::default();
    let te = boiler.starting_effort();
    k.check_v(
        te > 520e3 && te < 640e3,
        "the 4-8-8-4's rated tractive effort is about 130,000 lbf (kN)",
        te / 1000.0,
    );

    let steam_train = |cars: i32, head: f64| {
        let mut t = Train::new();
        t.add_steam_locomotive(articulated_steam(), articulated_steam_spec(), steam_tender());
        for i in 0..cars {
            t.add_car(if i % 3 == 2 { boxcar(true) } else { covered_hopper(true) });
        }
        t.place_at(head);
        t
    };
    // standing with the fire up and the regulator shut: the safety valves lift
    let mut standing = steam_train(0, 700.0);
    let mut idle = Controls::default();
    idle.steam.auto_fireman = false;
    idle.steam.firing = 0.8;
    let mut lifted = false;
    run(
        &mut standing,
        &line,
        |_, _| idle,
        |t| {
            lifted = t.steam().unwrap().safety_valves();
            lifted
        },
        600.0,
        &none(),
    );
    k.check(lifted, "standing with a hot fire, the safety valves lift");

    // working hard with the fire low: pressure falls
    let mut hard = steam_train(15, 700.0);
    let mut work = Controls::default();
    work.steam.auto_fireman = false;
    work.steam.firing = 0.3;
    work.steam.regulator = 1.0;
    work.steam.cutoff = 0.6;
    run(&mut hard, &line, |_, _| work, |_| false, 240.0, &none());
    let hs = hard.steam().unwrap();
    k.check_v(hs.boiler_pressure() < 250.0, "worked hard on a low fire, boiler pressure falls (psi)", hs.boiler_pressure());
    // no injector: the water glass drops
    k.check_v(hs.water_glass() < 73.0, "without the injector the water glass drops from 75% (%)", hs.water_glass());

    // with the fireman: she climbs the 2% with 12 loaded cars and holds her steam
    let mut climb = steam_train(12, 2600.0);
    let mut easy = EasyDriver::new();
    run(&mut climb, &line, |t, _| easy.drive(t, 8.0, 0.0, 0.05), |t| t.head_position() > 2600.0 + 2000.0, 1200.0, &none());
    k.check_v(
        climb.head_position() > 2600.0 + 2000.0,
        "with the fireman, 12 loaded cars go up the 2% (m)",
        climb.head_position() - 2600.0,
    );
    let cs = climb.steam().unwrap();
    k.check_v(cs.boiler_pressure() > 200.0, "and the fireman keeps the steam up (psi)", cs.boiler_pressure());
    k.check_v(cs.water_glass() > 40.0, "and the water in the glass (%)", cs.water_glass());
    k.check(cs.tender_coal() < articulated_steam_spec().tender_coal, "coal is used from the tender");

    // too many cars for one engine on the 2%
    let mut heavy = steam_train(36, 2600.0);
    let mut full = Controls { sand: true, ..Controls::default() };
    full.steam.regulator = 1.0;
    full.steam.cutoff = 0.75;
    run(&mut heavy, &line, |_, _| full, |_| false, 300.0, &none());
    k.check_v(
        heavy.head_position() < 2600.0 + 150.0,
        "36 loaded cars stall her on the 2% (m)",
        heavy.head_position() - 2600.0,
    );

    // down a 2% with the easy lever at 30 mph: she's held there on the train brake, not run away
    let down = TrackSpline::new(
        vec![Vec3::new(0.0, 0.0, 0.0), Vec3::new(6000.0, 0.0, -120.0), Vec3::new(12000.0, 0.0, -240.0)],
        0.5,
    );
    let downhill = |head: f64| {
        let mut t = Train::new();
        t.add_steam_locomotive(articulated_steam(), articulated_steam_spec(), steam_tender());
        for _ in 0..16 {
            t.add_car(covered_hopper(true));
        }
        t.place_at(head);
        t
    };
    let mut fall = downhill(1500.0);
    let mut lever = EasyDriver::new();
    let mut fastest: f64 = 0.0;
    run(
        &mut fall,
        &down,
        |t, _| {
            fastest = fastest.max(t.speed());
            lever.drive(t, 13.41, 0.0, 0.05)
        },
        |t| t.head_position() > 9000.0,
        1500.0,
        &none(),
    );
    k.check_v(
        fastest < 13.41 + 3.6,
        "down the 2% the easy lever holds her near 30 mph on the train brake, never 8 mph over (top mph)",
        mph(fastest),
    );
    k.check_v(fall.head_position() > 9000.0, "and she still gets down the hill (m)", fall.head_position());
    // then told to stop on the hill: she stops
    let mut halt = downhill(4000.0);
    halt.set_speed(17.9); // 40 mph
    let mut stopper = EasyDriver::new();
    run(&mut halt, &down, |t, _| stopper.drive(t, 0.0, 0.0, 0.05), |t| t.speed().abs() < 0.1, 400.0, &none());
    k.check_v(halt.speed().abs() < 0.5, "set to 0 at 40 mph down the 2%, she stops (mph)", mph(halt.speed()));
    k.done();
}

#[test]
fn floods_over_the_line() {
    let mut k = Checks::new();
    let level = level();
    // a flooded valley floor from 1,500 m to 3,500 m (over a mile); a 20-car train coming at it in notch 8
    let through = |over_rail: f64| {
        let mut train = make_train(20, true, 1000.0);
        let w = Weather {
            water_over_rail: Some(Box::new(move |p: &Vec3| if p.x > 1500.0 && p.x < 3500.0 { over_rail } else { -1.0 })),
            ..Weather::default()
        };
        let c = Controls { reverser: Reverser::Forward, throttle: 8, ..Controls::default() };
        train.set_speed(8.0);
        run(&mut train, &level, |_, _| c, |t| t.tail_position() > 3550.0, 1800.0, &w);
        train
    };
    let shallow = through(-0.05);
    let deep = through(0.15);
    k.check_v(shallow.tail_position() > 3550.0, "water just under the rail head: the train wades through", shallow.tail_position());
    k.check_v(
        deep.head_position() < 3500.0 && deep.speed() < 0.1,
        "6 in over the rail: the diesel's motors cut out and it coasts to a stand in the water",
        deep.head_position(),
    );
    k.done();
}

#[test]
fn snow_on_the_track() {
    let mut k = Checks::new();
    let flat = level();
    // two diesels and 20 loaded cars at 30 mph into a stretch of snow from 1,500 m on
    let into = |depth: f64| {
        let mut train = Train::new();
        train.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
        train.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
        for _ in 0..20 {
            train.add_car(boxcar(true));
        }
        train.place_at(1000.0);
        train.set_speed(13.4);
        let w = Weather { snow_on_track: Some(Box::new(move |s| if s > 1500.0 { depth } else { 0.0 })), ..Weather::default() };
        let c = Controls { reverser: Reverser::Forward, throttle: 8, ..Controls::default() };
        let mut t = 0.0;
        while t < 600.0 && train.head_position() < 4000.0 {
            train.step(&flat, 0.05, &c, &w);
            t += 0.05;
        }
        train
    };
    let dusting = into(0.1);
    let deep = into(0.9);
    let drift = into(3.0);
    k.check_v(dusting.head_position() >= 4000.0, "4 in of snow: no trouble", dusting.head_position());
    k.check_v(
        deep.head_position() >= 4000.0 && mph(deep.speed()) < mph(dusting.speed()) - 5.0,
        "3 ft of snow: it gets through, slower (mph)",
        mph(deep.speed()),
    );
    k.check_v(drift.head_position() < 4000.0 && drift.speed() < 0.5, "a 10 ft drift stops it (m in)", drift.head_position() - 1500.0);
    k.done();
}
