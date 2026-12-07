//! SimTests.cpp's track-kind, speed-limit, loop and turnout checks.
mod common;

use common::Checks;
use ih_sim::line_data::{test_line_points, test_line_sidings};
use ih_sim::line_plan::*;
use ih_sim::math::{Vec3, PI};
use ih_sim::track::{Track, TrackSpline};
use ih_sim::track_kind::*;
use ih_sim::turnout::*;

const G: f64 = 56.5;

#[test]
fn track_kinds() {
    let mut k = Checks::new();
    k.check(class_max_mph(4, false) == 60.0 && class_max_mph(4, true) == 80.0, "FRA Class 4: 60 mph freight, 80 passenger");
    k.check(class_max_mph(1, false) == 10.0 && class_max_mph(0, true) == 0.0, "Class 1 freight 10 mph; no passengers on excepted track");
    k.check((degree_of_curve(radius_for_degree(6.0)) - 6.0).abs() < 1e-6, "degree of curve and radius turn round");
    k.check_v((radius_for_degree(1.0) - 5729.65).abs() < 0.5, "a 1 degree curve is 5,730 ft radius (chord)", radius_for_degree(1.0));
    // our 300 m horseshoes: about a 5.8 degree curve; with 4 in of elevation and 3 in unbalance, about 41 mph
    let d = degree_of_curve(300.0 / 0.3048);
    k.check_v(d > 5.7 && d < 5.95, "300 m is about a 5.8 degree curve", d);
    let v = curve_max_mph(d, 4.0, 3.0);
    k.check_v(v > 39.0 && v < 43.0, "the horseshoe with 4 in elevation is good for about 41 mph", v);
    k.check_v(
        design_elevation_inches(1.0, 70.0) == 2.0,
        "a 1 degree curve at 70 mph gets 2 in (balanced 3.4 less 1.5)",
        design_elevation_inches(1.0, 70.0),
    );
    k.check(design_elevation_inches(10.0, 80.0) == 6.0, "elevation stops at 6 in");
    k.check_v(spiral_length_ft(4.0, 3.0, 40.0) >= 248.0, "a 4 in curve at 40 mph needs at least a 248 ft spiral", spiral_length_ft(4.0, 3.0, 40.0));
    let preset = |id: &str| find_preset(id).unwrap().spec.clone();
    k.check(track_max_mph(&preset("yard"), false) == 10.0, "yard track is restricted speed, 10 mph");
    k.check(track_max_mph(&preset("modern-main"), true) == 80.0, "a modern main (Class 4) is good for 80 passenger");
    k.check(rail_for(136).height > 7.2 && rail_for(90).height < 5.7, "136 lb rail stands 7 5/16 in, 90 lb 5 5/8 in");
    k.check_v(track_presets().len() >= 14, "at least 14 ready-made kinds of track", track_presets().len() as f64);
    // the ride: worn track lies far rougher than new, and never past the FRA limit for its class
    let mut good = preset("modern-main");
    let mut worn = good.clone();
    good.condition = 1.0;
    worn.condition = 0.0;
    let (mut rough_good, mut rough_worn, mut worst): (f64, f64, f64) = (0.0, 0.0, 0.0);
    let mut x = 0.0;
    while x < 5000.0 {
        rough_good = rough_good.max(lie_at(&good, x, 0).vertical_ft.abs());
        rough_worn = rough_worn.max(lie_at(&worn, x, 0).vertical_ft.abs());
        worst = worst.max(
            (lie_at(&worn, x, 0).vertical_ft
                - lie_at(&worn, x + 62.0, 0).vertical_ft * 0.5
                - lie_at(&worn, x - 62.0, 0).vertical_ft * 0.5)
                .abs()
                * 12.0,
        );
        x += 1.0;
    }
    k.check_v(rough_worn > 3.0 * rough_good, "worn track lies at least 3 times rougher than freshly surfaced", rough_worn / rough_good);
    k.check_v(
        worst <= surface_limit_inches(4) * 1.05,
        "even worn out it stays inside the Class 4 surface limit (2 in in 62 ft)",
        worst,
    );
    // jointed rail clicks every 19.5 ft (staggered 39 ft rails); welded never
    let (mut clicks, mut welded_clicks, mut was) = (0, 0, false);
    let fifties = preset("1950s-main");
    let mut x = 0.0;
    while x < 390.0 {
        let at = lie_at(&fifties, x, 0).at_joint;
        if at && !was {
            clicks += 1;
        }
        was = at;
        if lie_at(&good, x, 0).at_joint {
            welded_clicks += 1;
        }
        x += 0.1;
    }
    k.check_v((20..=21).contains(&clicks), "390 ft of jointed rail: 20 joints under a wheel", clicks as f64);
    k.check(welded_clicks == 0, "welded rail has no joints");
    // wear: 30 million tons takes a modern main from 85% to about 55%; a weedy branch wears many times faster
    let after = wear(&preset("modern-main"), 30e6);
    k.check_v(after > 0.5 && after < 0.6, "30 million gross tons wears a modern main to about 55%", after);
    let weedy = preset("weedy-branch");
    k.check(
        (weedy.condition - wear(&weedy, 1e6)) > 8.0 * (0.85 - wear(&preset("modern-main"), 1e6)),
        "a weedy branch wears many times faster",
    );
    println!("     {}", describe(&fifties));
    k.done();
}

#[test]
fn the_test_lines_speed_limits() {
    let mut k = Checks::new();
    let main = TrackSpline::new(test_line_points(), 0.5);
    let plan = test_line_plan(main.length(), &test_line_sidings());
    let zones = posted_speeds(&main, &plan, false);
    let (mut lo, mut hi, mut shortest_inside): (f64, f64, f64) = (1e9, 0.0, 1e9);
    for (i, z) in zones.iter().enumerate() {
        lo = lo.min(z.mph);
        hi = hi.max(z.mph);
        if i > 0 && i + 1 < zones.len() {
            shortest_inside = shortest_inside.min(z.to - z.from);
        }
        println!("     {:5.2} - {:5.2} mi: {:.0} mph", z.from / 1609.344, z.to / 1609.344, z.mph);
    }
    k.check(zone_mph(&zones, 100.0) == 10.0, "the yard is 10 mph");
    k.check_v(hi == 60.0, "the open main is Class 4 freight speed, 60 mph", hi);
    k.check_v(lo == 10.0, "nothing slower than the yards", lo);
    k.check_v(zones.len() >= 5 && zones.len() <= 30, "a timetable's worth of zones, not hundreds", zones.len() as f64);
    k.check_v(
        shortest_inside >= 0.4 * 1609.344 - 1.0 || zones.len() <= 2,
        "no posted zone shorter than 0.4 mi",
        shortest_inside / 1609.344,
    );
    // the 300 m horseshoes (5.8 degrees) are elevated 5 in for 40 mph: good for 44, posted 40
    let mut horseshoe40 = false;
    let mut s = 0.0;
    while s < main.length() {
        let p = main.at(s);
        if p.radius > 0.0 && p.radius < 320.0 {
            horseshoe40 = horseshoe40 || zone_mph(&zones, s) == 40.0;
            k.check(zone_mph(&zones, s) <= 40.0, "never faster than 40 on a horseshoe");
            let inches = p.bank.abs().sin() * 1.509 / 0.0254;
            k.check_v(inches > 4.5 && inches <= 6.0, "a horseshoe is elevated about 5 in", inches);
            break;
        }
        s += 50.0;
    }
    k.check(horseshoe40, "a horseshoe is posted 40 mph");
    // AREMA spirals: the line's 150 m easements are long enough for its tightest curves at their posted speed
    let degree = degree_of_curve(300.0 / 0.3048);
    let ea = design_elevation_inches(degree, 40.0);
    let eu = (0.0007 * degree * 40.0 * 40.0 - ea).max(0.0);
    k.check_v(
        150.0 / 0.3048 >= spiral_length_ft(ea, eu, 40.0),
        "150 m easements meet AREMA for the 5.8 degree curves",
        spiral_length_ft(ea, eu, 40.0),
    );
    // the timetable rule: a train slows for a lower limit before reaching it, and keeps to it until its rear clears
    let test = [
        SpeedZone { from: 0.0, to: 3000.0, mph: 60.0 },
        SpeedZone { from: 3000.0, to: 5000.0, mph: 40.0 },
        SpeedZone { from: 5000.0, to: 9000.0, mph: 60.0 },
    ];
    k.check(allowed_mph(&test, 1000.0, 0.0, 1, 0.11) == 60.0, "far from the curve: 60");
    let near = allowed_mph(&test, 2700.0, 1700.0, 1, 0.11);
    k.check_v(near > 40.0 && near < 45.0, "300 m short of a 40: braking down to it", near);
    k.check(allowed_mph(&test, 5300.0, 4500.0, 1, 0.11) == 40.0, "head past the end, rear still in it: 40");
    k.check(allowed_mph(&test, 6000.0, 5200.0, 1, 0.11) == 60.0, "rear clear: back to 60");
    k.check(allowed_mph(&test, 4900.0, 5700.0, -1, 0.11) == 40.0, "westbound in the 40 too");
    k.check(turnout_mph(10) == 20.0 && turnout_mph(20) == 40.0, "No. 10 turnout 20 mph, No. 20 40 mph");
    k.done();
}

#[test]
fn a_loop() {
    let mut k = Checks::new();
    let ring: Vec<Vec3> = (0..=72)
        .map(|i| Vec3::new(500.0 * (i as f64 * PI / 36.0).cos(), 500.0 * (i as f64 * PI / 36.0).sin(), 0.0))
        .collect();
    let lp = TrackSpline::new(ring, 0.5);
    let a = lp.at(5.0);
    let b = lp.at(lp.length() + 5.0);
    let c = lp.at(-lp.length() + 5.0);
    let j0 = lp.at(lp.length() - 0.5);
    let j1 = lp.at(0.5);
    k.check(
        lp.closed()
            && (a.position - b.position).length() < 1e-6
            && (a.position - c.position).length() < 1e-6
            && j0.forward.dot(j1.forward) > 0.9999
            && (lp.length() - 2.0 * PI * 500.0).abs() < 2.0,
        "a loop wraps its distances and runs through the join with no kink",
    );
    k.done();
}

#[test]
fn turnouts_by_number() {
    let mut k = Checks::new();
    let t10 = turnout_for(10, G);
    k.check_v((t10.frog_angle_deg - 5.725).abs() < 0.01, "a No. 10 frog is 5 deg 43 min", t10.frog_angle_deg);
    k.check_v(t10.lead_radius_ft > 850.0 && t10.lead_radius_ft < 1050.0, "a No. 10's lead curve is about 950 ft (6 degrees)", t10.lead_radius_ft);
    k.check(t10.diverging_mph == 20.0, "No. 10: 20 mph diverging");
    let mut last = 0.0;
    let mut gentler = true;
    for n in TURNOUT_NUMBERS {
        let t = turnout_for(n, G);
        gentler = gentler && t.lead_radius_ft > last;
        last = t.lead_radius_ft;
    }
    k.check(gentler, "each bigger number is a gentler curve");
    k.check(
        turnout_for(6, G).degree_of_curve > 10.0 && turnout_for(20, G).degree_of_curve < 2.5,
        "a No. 6 is a yard-tight curve, a No. 20 main-line gentle",
    );
    // the diverging rail reaches the gauge's width out at the frog
    let off = turnout_offset_ft(&t10, t10.lead_ft, G);
    k.check_v((off - 56.5 / 12.0).abs() < 0.15, "the diverging rail is a gauge out at the frog", off);
    let fouling = fouling_point_ft(&t10, 13.0, G);
    k.check_v(fouling > t10.lead_ft && fouling < 250.0, "a No. 10's fouling point is past the frog, under 250 ft", fouling);
    let x10 = crossover_length_ft(10, 14.0, G);
    k.check_v(x10 > 2.0 * t10.lead_ft && x10 < 300.0, "a No. 10 crossover between 14 ft centres is under 300 ft", x10);
    k.check(
        diamond_for(90.0) == DiamondKind::Rigid
            && diamond_for(8.0) == DiamondKind::MovablePoint
            && diamond_for(3.0) == DiamondKind::TooFlat,
        "rigid diamonds down to 14 degrees, movable points below, none flatter than about 5.5",
    );
    // the test line's 80 m siding turnouts: about what a No. 10 needs to reach 14 ft centres
    let reach = fouling_point_ft(&t10, 14.0, G);
    k.check_v(
        reach * 0.3048 > 55.0 && reach * 0.3048 < 90.0,
        "a No. 10 reaches 14 ft centres in about 80 m, as the test line's sidings do",
        reach * 0.3048,
    );
    k.done();
}
