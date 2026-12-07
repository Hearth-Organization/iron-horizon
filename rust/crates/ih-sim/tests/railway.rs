//! SimTests.cpp's signal, meet and switching checks.
mod common;

use common::Checks;
use ih_sim::line_data::{test_line_points, test_line_sidings};
use ih_sim::math::Vec3;
use ih_sim::railway::{drive_on_railway, Movement, Railway};
use ih_sim::session::{Job, Session};
use ih_sim::signals::{Aspect, AutoDriver, SignalSystem};
use ih_sim::track::{ReversedTrack, Track, TrackNetwork, TrackSpline};
use ih_sim::train::*;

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

fn run(
    train: &mut Train,
    track: &dyn Track,
    mut controls: impl FnMut(&Train) -> Controls,
    mut done: impl FnMut(&Train) -> bool,
    limit: f64,
) -> f64 {
    let w = Weather::default();
    let mut t = 0.0;
    while t < limit && !done(train) {
        let c = controls(train);
        train.step(track, 0.05, &c, &w);
        t += 0.05;
    }
    t
}

#[test]
fn signals_follow_a_train() {
    let mut k = Checks::new();
    let level = level();
    let w = Weather::default();
    let mut signals = SignalSystem::new(SignalSystem::layout(level.length(), 2000.0, &[]));
    let mut leader = make_train(10, true, 9000.0); // standing, its block [8000, 10000) is occupied
    let mut follower = make_train(20, true, 600.0);
    let mut ai = AutoDriver::new();
    let hold = Controls { train_brake: 0.6, ..Controls::default() };
    let mut furthest: f64 = 0.0;
    let mut t = 0.0;
    while t < 1400.0 {
        signals.update(&[&leader, &follower]);
        let c = ai.drive(&follower, &signals, 17.9, 0.05); // 40 mph limit
        follower.step(&level, 0.05, &c, &w);
        leader.step(&level, 0.05, &hold, &w);
        furthest = furthest.max(follower.head_position());
        t += 0.05;
    }
    let red = signals.next(follower.head_position());
    k.check(
        signals.at(red) == 8000.0 && signals.aspect_of(red) == Aspect::Stop,
        "the signal behind the standing train shows red",
    );
    k.check_v(furthest < 8000.0, "the following train never passes the red signal (m short)", 8000.0 - furthest);
    k.check_v(
        follower.speed() == 0.0 && furthest > 7850.0,
        "it stops close up to it, not miles back (m short)",
        8000.0 - furthest,
    );
    // the leader moves off and out of the way: the signal clears and the follower goes on
    leader.place_at(17000.0);
    t = 0.0;
    while t < 600.0 && follower.head_position() < 9000.0 {
        signals.update(&[&leader, &follower]);
        let c = ai.drive(&follower, &signals, 17.9, 0.05);
        follower.step(&level, 0.05, &c, &w);
        t += 0.05;
    }
    k.check(follower.head_position() >= 9000.0, "when the block clears, it goes on past the signal");
    let ahead = signals.aspect_of(signals.next(follower.head_position()));
    k.check(ahead == Aspect::Approach || ahead == Aspect::Clear, "the next signal ahead shows yellow or green");
    k.done();
}

#[test]
fn a_meet_at_the_summit_siding() {
    let mut k = Checks::new();
    let w = Weather::default();
    let geometry = TrackNetwork::new(test_line_points(), &test_line_sidings(), &[]);
    let east_route = TrackNetwork::new(test_line_points(), &test_line_sidings(), &[]); // eastbound: the main all the way
    let mut west_route = TrackNetwork::new(test_line_points(), &test_line_sidings(), &[]); // westbound: into the summit siding
    west_route.line(0, true);
    let west_track = ReversedTrack { base: &west_route };
    let mut railway = Railway::new(&geometry, 2400.0);
    let top = geometry.siding(0).clone();
    let mut east = Train::new();
    east.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
    for _ in 0..8 {
        east.add_car(boxcar(true));
    }
    east.place_at(top.from - 4500.0); // climbing the north face, 2.8 mi below the top
    let mut west = Train::new();
    west.add_locomotive(six_axle_diesel(), six_axle_diesel_power());
    for _ in 0..8 {
        west.add_car(boxcar(true));
    }
    west.place_at(west_route.length() - (top.to + 2500.0)); // coming up the south face, 1.6 mi below the top
    let (e, wm) = (0usize, 1usize);
    let (mut east_driver, mut west_driver) = (AutoDriver::new(), AutoDriver::new());
    let (mut clash, mut west_waited, mut east_passed, mut west_on_after) = (false, false, false, false);
    let mut t = 0.0;
    macro_rules! moves {
        () => {
            [
                Movement { train: &east, route: &east_route, westbound: false },
                Movement { train: &west, route: &west_route, westbound: true },
            ]
        };
    }
    while t < 2400.0 && !west_on_after {
        railway.update(&moves!());
        clash = clash || railway.clash();
        let ce = drive_on_railway(&mut east_driver, &railway, &moves!(), e, 17.9, 0.1);
        east.step(&east_route, 0.1, &ce, &w);
        let cw = drive_on_railway(&mut west_driver, &railway, &moves!(), wm, 17.9, 0.1);
        west.step(&west_track, 0.1, &cw, &w);
        let wp = railway.head_place(&moves!(), wm);
        if wp.siding == 0 && west.speed().abs() < 0.05 && !east_passed {
            west_waited = true;
        }
        if railway.head_place(&moves!(), e).main > top.to + 200.0 {
            east_passed = true;
        }
        if east_passed && wp.siding < 0 && wp.main < top.from - 300.0 {
            west_on_after = true;
        }
        t += 0.1;
    }
    k.check(!clash, "the two trains never meet head-on or run into each other");
    k.check(west_waited, "the westbound waits in the summit siding");
    k.check(east_passed, "the eastbound goes by on the main and over the top");
    k.check_v(west_on_after, "then the westbound pulls out and heads down the north face (s)", t);
    k.done();
}

#[test]
fn switching() {
    let mut k = Checks::new();
    let level = level();
    let w = Weather::default();
    let mut train = make_train(10, true, 2000.0);
    let rear: Vec<i32> = train.cars()[7..].iter().map(|c| c.id).collect();
    let mut session = Session::new();
    session.add(Job {
        text: "Set out the last 4 cars between 6,000 and 6,400 m".into(),
        cars: rear,
        from: 6000.0,
        to: 6400.0,
        ..Job::default()
    });
    // pull down so the rear 4 sit inside the place, stop
    let mut c = Controls { reverser: Reverser::Forward, throttle: 3, ..Controls::default() };
    run(&mut train, &level, |_| c, |t| t.cars()[7].position + t.cars()[7].spec.length / 2.0 > 5560.0, 900.0);
    let stop = Controls { train_brake: 0.7, ..Controls::default() };
    run(&mut train, &level, |_| stop, |t| t.speed() == 0.0, 300.0);
    k.check(
        train.cars()[7].position < 6400.0 && train.cars().last().unwrap().position > 6000.0,
        "the train stops with the last 4 cars in the place",
    );
    let mut cut = train.uncouple(6);
    k.check(
        cut.cars().len() == 4 && train.cars().len() == 7,
        "uncoupled behind the 6th car: 4 cars stand on their own",
    );
    let cut_at = cut.cars()[0].position;
    // release and pull away; the cut's brakes hold it
    c.throttle = 4;
    let mut t = 0.0;
    while t < 75.0 {
        train.step(&level, 0.05, &c, &w);
        cut.step(&level, 0.05, &Controls::default(), &w);
        session.update(&[&train, &cut], t);
        t += 0.05;
    }
    k.check_v(
        (cut.cars()[0].position - cut_at).abs() < 0.5,
        "the cut stays put, its brakes on in emergency (m moved)",
        cut.cars()[0].position - cut_at,
    );
    k.check(train.head_position() > cut_at + 200.0, "the engine pulls away");
    run(&mut train, &level, |_| stop, |t| t.speed() == 0.0, 300.0);
    k.check(session.done() == 1, "the job is done: the cars are set out in the place");

    // back down and couple up again, gently
    let back = Controls { reverser: Reverser::Reverse, throttle: 2, ..Controls::default() };
    let ease = Controls { reverser: Reverser::Reverse, ..Controls::default() };
    let cut_front = cut.cars()[0].position + cut.cars()[0].spec.length / 2.0;
    run(
        &mut train,
        &level,
        |t| if t.speed().abs() < 1.2 { back } else { ease },
        |t| {
            let tail = t.cars().last().unwrap();
            tail.position - tail.spec.length / 2.0 < cut_front + 0.4
        },
        2400.0,
    );
    let joined = train.couple_behind(&mut cut, false);
    k.check(joined == Coupling::Coupled, "backing on gently, it couples");
    k.check(train.cars().len() == 11 && cut.cars().is_empty(), "the 4 cars are on the train again");
    // the brakes charge from the engine and come off; then it can pull them
    let mut wait = 0.0;
    while wait < 240.0 && train.cars().last().unwrap().cylinder > 3.0 {
        train.step(&level, 0.05, &Controls::default(), &w);
        wait += 0.05;
    }
    k.check_v(
        train.cars().last().unwrap().cylinder <= 3.0,
        "the brake pipe recharges and the cut's brakes release (s)",
        wait,
    );
    let pull = Controls { reverser: Reverser::Forward, throttle: 4, ..Controls::default() };
    let before = train.head_position();
    run(&mut train, &level, |_| pull, |_| false, 120.0);
    k.check_v(
        train.head_position() > before + 150.0,
        "and the whole train pulls away together (m)",
        train.head_position() - before,
    );

    // a hard coupling
    let mut a = make_train(2, false, 12000.0);
    let mut b = make_train(2, false, 11960.0);
    let _standing = b.uncouple(-1);
    a.set_speed(-3.0); // backing at nearly 7 mph
    let mut lone = Train::new();
    lone.add_car(boxcar(false));
    let tail = a.cars().last().unwrap();
    lone.place_at(tail.position - tail.spec.length / 2.0 - lone.cars()[0].spec.length / 2.0 - 0.2);
    k.check(a.couple_behind(&mut lone, false) == Coupling::Hard, "backing on at 7 mph is a hard coupling");
    k.done();
}

#[test]
fn high_water_shorts_the_track_circuits() {
    let mut k = Checks::new();
    let net = TrackNetwork::new(test_line_points(), &test_line_sidings(), &[]);
    let mut railway = Railway::new(&net, 2400.0);
    railway.update(&[]);
    let stops = |r: &Railway| r.signals(&[]).iter().filter(|s| s.aspect == Aspect::Stop).count() as i32;
    let before = stops(&railway);
    let block = railway.block_count() / 2;
    railway.set_fouled(block, true);
    railway.update(&[]);
    let during = stops(&railway);
    railway.set_fouled(block, false);
    railway.update(&[]);
    k.check_v(
        during >= before + 2 && stops(&railway) == before,
        "water over the rails in a block sets the signals into it to Stop, both ways (and clears after)",
        (during - before) as f64,
    );
    k.done();
}
