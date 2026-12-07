//! SimTests.cpp: "Track: the mountain line", the engine terminal's lead, branches off branches, sidings and switches
//! (the parts without trains; those come with the trains).

mod common;
use common::Checks;
use ih_sim::line_data::{test_line_points, test_line_sidings, test_line_spurs};
use ih_sim::track::{Track, TrackNetwork, TrackSpline};

#[test]
fn the_mountain_line() {
    let mut c = Checks::new();
    let line = TrackSpline::new(test_line_points(), 0.5);
    let miles = line.length() / 1609.344;
    c.check_v(miles > 31.0 && miles < 34.0 && line.closed(), "the mountain line is a loop of about 32 real miles", miles);
    let (mut top, mut steepest, mut tightest) = (-1e9_f64, 0.0_f64, 1e9_f64);
    let mut s = 0.0;
    while s < line.length() {
        let p = line.at(s);
        top = top.max(p.position.z);
        steepest = steepest.max(p.grade.abs());
        if p.radius > 0.0 {
            tightest = tightest.min(p.radius);
        }
        s += 10.0;
    }
    c.check_v(top > 330.0 && top < 360.0, "it tops out about 348 m (1,142 ft) above the valleys", top);
    c.check_v(steepest < 0.0205, "no grade steeper than 2%", steepest * 100.0);
    c.check_v(tightest > 280.0 && tightest < 330.0, "the horseshoes are about 300 m radius", tightest);
    c.check(line.at(300.0).radius == 0.0 && line.at(300.0).grade == 0.0, "the west valley yard is level and straight");
    c.check((line.at(1500.0).forward.length() - 1.0).abs() < 1e-6, "forward is a unit vector");
    let horseshoe = line.at(306.0 * 20.0 + 470.0);
    c.check_v(
        horseshoe.bank.abs() > 0.01 && horseshoe.bank.abs() <= (0.1524 / TrackSpline::GAUGE).asin() + 1e-9,
        "curves are banked, at most 6 inches",
        horseshoe.bank.abs(),
    );
    c.done();
}

#[test]
fn the_engine_terminal_lead() {
    let mut c = Checks::new();
    let mut net = TrackNetwork::new(test_line_points(), &test_line_sidings(), &test_line_spurs());
    c.check_v(net.spur_count() > 40 && net.spur(0).name == "Engine terminal lead", "the line has its spurs, the engine terminal lead first", net.spur_count() as f64);
    let loop_length = net.length();
    let sp = net.spur(0).clone();
    let spur_len = net.spur_track(0).length();
    c.check_v(spur_len > 300.0 && spur_len < 500.0, "the terminal lead is about 1,300 ft long, across the table into its stall (m)", spur_len);
    let start = net.spur_track(0).at(0.0).position;
    let on_main = net.main().at(sp.from).position;
    c.check_v((start - on_main).length() < 0.05, "the spur starts on the main at its switch (m)", (start - on_main).length());
    let end = net.spur_track(0).at(spur_len).position;
    let to_table = (end.x + 7300.0).hypot(end.y - 5420.0);
    c.check_v(to_table > 80.0 && to_table < 86.0, "it ends at the stall's back wall, about 270 ft past the table's centre (m)", to_table);
    let mut tight = 1e9_f64;
    let mut s = 5.0;
    while s < spur_len - 5.0 {
        let p = net.spur_track(0).at(s);
        if p.radius > 0.0 {
            tight = tight.min(p.radius);
        }
        s += 2.0;
    }
    c.check_v(tight > 180.0, "no curve on the lead tighter than about 600 ft (m)", tight);
    let before = net.at(10.0).position;
    net.line_spur(0, true, false);
    c.check_v(!net.route_closed() && (net.length() - (sp.from + spur_len)).abs() < 0.5, "lined for the spur, the route ends at the turntable (m)", net.length());
    c.check((net.at(10.0).position - before).length() < 1e-6, "west of the switch nothing moves");
    let a = net.at(net.spur_route_from(0) - 0.01).position;
    let b = net.at(net.spur_route_from(0) + 0.01).position;
    c.check((a - b).length() < 0.1, "no jump at the spur's points");
    c.check(net.locate(net.length() - 5.0).spur == 0 && net.locate(5.0).spur < 0, "the route knows where the spur is");
    let far = 20000.0;
    let far_before = net.main().at(far).position;
    net.line_spur(0, true, true);
    c.check_v(
        (net.length() - (loop_length + sp.from + spur_len)).abs() < 1.0 && (net.at(far).position - far_before).length() < 1e-6,
        "lined round the loop: a lap, then the spur; a train already past keeps its place (m)",
        net.length(),
    );
    net.line_spur(0, false, false);
    c.check(net.route_closed() && (net.length() - loop_length).abs() < 1e-6, "back to the main: the loop again");
    c.done();
}

#[test]
fn branches_off_branches() {
    let mut c = Checks::new();
    let mut net = TrackNetwork::new(test_line_points(), &test_line_sidings(), &test_line_spurs());
    let find = |net: &TrackNetwork, name: &str| (0..net.spur_count()).find(|&i| net.spur(i).name == name).map(|i| i as i32).unwrap_or(-1);
    let branch = find(&net, "Lakeport branch");
    let belt = find(&net, "Lakeport Belt Railway");
    let docks = find(&net, "Lakeport docks");
    let bowl = find(&net, "Redrock bowl 2");
    c.check(
        branch >= 0 && belt >= 0 && docks >= 0 && net.spur(docks as usize).parent == belt && net.spur(belt as usize).parent == branch,
        "the docks track leaves the Belt Railway, which leaves the Lakeport branch",
    );
    let (mut chained, mut apart) = (true, true);
    for i in 0..net.spur_count() {
        let sp = net.spur(i);
        let a = net.spur_track(i).at(0.0).position;
        let b = if sp.parent < 0 { net.main().at(sp.from).position } else { net.spur_track(sp.parent as usize).at(sp.from).position };
        chained = chained && sp.parent < i as i32;
        apart = apart && (a - b).length() < 0.6;
    }
    c.check(chained && apart, "every spur starts on its parent, at its switch");
    c.check(!net.spur_reachable(docks as usize), "the docks switch can't be reached with the branch lined for the main");
    net.line_spur(docks, true, false);
    c.check(
        net.spur_lined(branch as usize) && net.spur_lined(belt as usize) && net.spur_lined(docks as usize),
        "lining the docks lines the branch and the belt up to it",
    );
    let want = net.spur(branch as usize).from + net.spur(belt as usize).from + net.spur(docks as usize).from + net.spur_track(docks as usize).length();
    c.check_v((net.length() - want).abs() < 1.0, "the route runs the main, the branch, the belt to the docks switch, then the docks (m)", net.length());
    let a = net.at(net.spur_route_from(docks as usize) - 0.01).position;
    let b = net.at(net.spur_route_from(docks as usize) + 0.01).position;
    c.check((a - b).length() < 0.1 && net.locate(net.length() - 5.0).spur == docks, "no jump at the docks switch; the route knows it's on the docks");
    net.line_spur(branch, false, false);
    c.check(!net.spur_lined(docks as usize) && net.route_closed(), "the branch back to the main puts the docks back too");
    net.line_spur(bowl, true, false);
    let mut depth = 0;
    let mut k = bowl;
    while k >= 0 {
        depth += 1;
        k = net.spur(k as usize).parent;
    }
    c.check_v(depth == 3 && net.locate(net.length() - 5.0).spur == bowl, "a bowl track three switches deep: hump lead, group lead, track", depth as f64);
    c.done();
}

#[test]
fn sidings_and_switches() {
    let mut c = Checks::new();
    let mut net = TrackNetwork::new(test_line_points(), &test_line_sidings(), &[]);
    c.check_v(net.siding_count() == 9, "the line has its nine sidings (summit, foothills, Lakeport yard 1 and 2, four more, the valley second main)", net.siding_count() as f64);
    let main_length = net.length();
    let top = net.siding(0).clone();
    c.check_v(top.to - top.from > 1000.0, "the summit siding holds a long train (m)", top.to - top.from);
    let change = net.line(0, true);
    c.check_v(change > 0.0 && change < 2.0, "lined for the siding, the route is a little longer (m)", change);
    let mid = net.route_from(0) + (net.route_to(0) - net.route_from(0)) / 2.0;
    let on_siding = net.at(mid).position;
    let on_main = net.main().at(top.from + (top.to - top.from) / 2.0).position;
    c.check_v(((on_siding - on_main).length() - 4.27).abs() < 0.05, "the siding runs 14 ft from the main (m)", (on_siding - on_main).length());
    let a = net.at(net.route_from(0) - 0.01).position;
    let b = net.at(net.route_from(0) + 0.01).position;
    c.check((a - b).length() < 0.1, "no jump at the points going in");
    let a = net.at(net.route_to(0) - 0.01).position;
    let b = net.at(net.route_to(0) + 0.01).position;
    c.check((a - b).length() < 0.1, "no jump at the points coming out");
    net.line(0, false);
    c.check((net.length() - main_length).abs() < 1e-6, "lined back to the main, the route is the main line again");
    c.done();
}
