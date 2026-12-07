//! Running a single-track railway with trains both ways (Railway.h/.cpp).
//!
//! Signals stand at every block boundary facing both ways. Each siding is a passing place: around it (its zone) the
//! main and the siding are separate blocks. Between the sidings the single track runs in stretches, and a stretch can
//! only be used one way at a time: the first train to ask for it gets it for its direction, and the signals at the
//! other end show Stop to anything going the other way until that train is clear of the stretch (like absolute
//! permissive block). So two trains meet at a siding: one is lined into it and waits at its far signal while the
//! other goes by on the main.
//!
//! Every train runs along its own route (its own copy of the line, lined through the sidings it takes; a westbound
//! train runs along that route turned round), and all of them are placed on the one railway by main-line distance.
//!
//! One change from the C++: the railway doesn't keep pointers to the trains and their routes (they change every step).
//! The caller hands it the movements, always in the same order, each time it asks: a movement's number is its index.

use crate::signals::{lower_bound, upper_bound, Aspect, AutoDriver};
use crate::track::{Place, Track, TrackNetwork};
use crate::train::{Controls, Train};

/// A train on the railway: its own route (lined for the sidings it takes), and which way it runs. A westbound train's
/// own distances run along a ReversedTrack of that route.
#[derive(Clone, Copy)]
pub struct Movement<'a> {
    pub train: &'a Train,
    pub route: &'a TrackNetwork,
    pub westbound: bool,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Ahead {
    pub valid: bool,
    /// along the train's own route, m
    pub distance: f64,
    pub after_distance: f64,
    pub aspect: Aspect,
    pub after: Aspect,
    /// which signal (its main-line position)
    pub id: f64,
}

impl Default for Ahead {
    fn default() -> Self {
        Self { valid: false, distance: 0.0, after_distance: 0.0, aspect: Aspect::Clear, after: Aspect::Clear, id: 0.0 }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SignalInfo {
    pub main: f64,
    pub westbound: bool,
    pub aspect: Aspect,
    /// the siding beside it, or -1
    pub zone_siding: i32,
}

#[derive(Clone, Copy, Debug)]
struct Zone {
    start: f64,
    end: f64,
    siding: usize,
}

#[derive(Clone, Copy, Debug)]
struct Span {
    siding: i32,
    a: f64,
    b: f64,
}

#[derive(Clone, Debug)]
pub struct Railway {
    main_length: f64,
    main_closed: bool,
    /// block boundaries, main-line distance
    bounds: Vec<f64>,
    zones: Vec<Zone>,
    stretches: Vec<(f64, f64)>,
    /// occupancy: which movements are in each main block and each siding
    block_users: Vec<Vec<usize>>,
    siding_users: Vec<Vec<usize>>,
    /// the direction holding each stretch (+1 east, -1 west), or 0
    stretch_holder: Vec<i32>,
    /// blocks with water over the rail
    fouled: Vec<bool>,
    clash: bool,
}

fn add_user(users: &mut Vec<usize>, m: usize) {
    if !users.contains(&m) {
        users.push(m);
    }
}

impl Railway {
    pub fn new(line: &TrackNetwork, spacing: f64) -> Self {
        let length = line.main().length();
        // Each siding's zone: from just before its west points to just past its east points.
        // signals just inside the points on both tracks, so a train waiting at them is clear of the other track
        let mut zones: Vec<Zone> = (0..line.siding_count())
            .map(|i| {
                let s = line.siding(i);
                Zone { start: (s.from + 60.0).max(1.0), end: (s.to - 60.0).min(length - 1.0), siding: i }
            })
            .collect();
        zones.sort_by(|a, b| a.start.partial_cmp(&b.start).unwrap());
        // Block boundaries: one about every `spacing`, never inside a zone or too close to one, and both ends of each
        // zone.
        let mut bounds = vec![];
        let mut x = spacing;
        while x < length - 200.0 {
            let ok = zones.iter().all(|z| !(x > z.start - spacing * 0.4 && x < z.end + spacing * 0.4));
            if ok {
                bounds.push(x);
            }
            x += spacing;
        }
        for z in &zones {
            bounds.push(z.start);
            bounds.push(z.end);
        }
        bounds.sort_by(|a, b| a.partial_cmp(b).unwrap());
        // The single-track stretches between the zones.
        let mut stretches = vec![];
        let mut from = 0.0;
        for z in &zones {
            if z.start > from + 1.0 {
                stretches.push((from, z.start));
            }
            from = z.end;
        }
        if length > from + 1.0 {
            stretches.push((from, length));
        }
        Self {
            main_length: length,
            main_closed: line.main().closed(),
            block_users: vec![vec![]; bounds.len() + 1],
            siding_users: vec![vec![]; line.siding_count()],
            stretch_holder: vec![0; stretches.len()],
            bounds,
            zones,
            stretches,
            fouled: vec![],
            clash: false,
        }
    }

    fn place_of(m: &Movement, route_distance: f64) -> Place {
        m.route.locate(if m.westbound { m.route.length() - route_distance } else { route_distance })
    }

    /// Where a train is, by main-line distance, and on which siding (-1: main) its head is.
    pub fn head_place(&self, moves: &[Movement], movement: usize) -> Place {
        let m = &moves[movement];
        Self::place_of(m, m.train.head_position() + m.train.cars()[0].spec.length * 0.5)
    }

    fn block_at(&self, main: f64) -> i32 {
        upper_bound(&self.bounds, main) as i32
    }

    fn zone_of_block(&self, block: i32) -> i32 {
        if block <= 0 || block >= self.bounds.len() as i32 {
            return -1;
        }
        let b = block as usize;
        for (i, z) in self.zones.iter().enumerate() {
            if (z.start - self.bounds[b - 1]).abs() < 0.01 && (z.end - self.bounds[b]).abs() < 0.01 {
                return i as i32;
            }
        }
        -1
    }

    fn stretch_of_block(&self, block: i32) -> i32 {
        let lo = if block > 0 { self.bounds[block as usize - 1] } else { 0.0 };
        let hi = if block < self.bounds.len() as i32 { self.bounds[block as usize] } else { self.main_length };
        let mid = (lo + hi) * 0.5;
        for (i, s) in self.stretches.iter().enumerate() {
            if mid > s.0 && mid < s.1 {
                return i as i32;
            }
        }
        -1
    }

    pub fn update(&mut self, moves: &[Movement]) {
        for users in &mut self.block_users {
            users.clear();
        }
        for users in &mut self.siding_users {
            users.clear();
        }
        let nb = self.block_users.len() as i32;
        let mut spans: Vec<Vec<Span>> = vec![vec![]; moves.len()];
        for (mi, m) in moves.iter().enumerate() {
            if m.train.cars().is_empty() {
                continue;
            }
            for car in m.train.cars() {
                let half = car.spec.length * 0.5;
                let p0 = Self::place_of(m, car.position - half);
                let p1 = Self::place_of(m, car.position + half);
                for p in [p0, p1] {
                    if p.siding >= 0 {
                        add_user(&mut self.siding_users[p.siding as usize], mi);
                    }
                }
                if p0.spur >= 0 && p0.spur == p1.spur {
                    // wholly on a spur: that track of its own (Dec 5: cars stored on a yard track aren't on the main at
                    // the spur's switch, where every passing train would run into them)
                    spans[mi].push(Span { siding: -1000 - p0.spur, a: p0.along.min(p1.along), b: p0.along.max(p1.along) });
                    continue;
                }
                if p0.siding < 0 || p1.siding < 0 {
                    // on the main (or across the points): every block it covers
                    let a = p0.main.min(p1.main);
                    let b = p0.main.max(p1.main);
                    let lap = self.main_length;
                    if self.main_closed && b - a > 0.5 * lap {
                        // a car across the loop's seam (MP 32.3 = MP 0): two short pieces, not the whole line between
                        // (Dec 5: every train "collided" with the train standing across the seam)
                        for k in self.block_at(b)..nb {
                            add_user(&mut self.block_users[k as usize], mi);
                        }
                        let mut k = 0;
                        while k <= self.block_at(a) && k < nb {
                            add_user(&mut self.block_users[k as usize], mi);
                            k += 1;
                        }
                        spans[mi].push(Span { siding: -1, a: b, b: lap });
                        spans[mi].push(Span { siding: -1, a: 0.0, b: a });
                    } else {
                        let mut k = self.block_at(a);
                        while k <= self.block_at(b) && k < nb {
                            add_user(&mut self.block_users[k as usize], mi);
                            k += 1;
                        }
                        spans[mi].push(Span { siding: -1, a, b });
                    }
                }
                if p0.siding >= 0 || p1.siding >= 0 {
                    spans[mi].push(Span {
                        siding: if p0.siding >= 0 { p0.siding } else { p1.siding },
                        a: p0.main.min(p1.main),
                        b: p0.main.max(p1.main),
                    });
                }
            }
        }
        // a collision: two trains' cars on the same track at the same place
        self.clash = false;
        'outer: for a in 0..spans.len() {
            for b in a + 1..spans.len() {
                for x in &spans[a] {
                    for y in &spans[b] {
                        if x.siding == y.siding && x.a < y.b && y.a < x.b {
                            self.clash = true;
                            break 'outer;
                        }
                    }
                }
            }
        }

        // The stretches: held one way at a time. A train asks for the stretch it is in or about to enter (its next
        // signal leads into it); it gets it if nobody going the other way holds it or is in it. Released when no train
        // going the holder's way is in it or asking for it.
        let ns = self.stretches.len();
        let mut want = vec![0i32; ns]; // +1 east, -1 west, 2 both
        let mut inside = vec![0i32; ns];
        for (mi, m) in moves.iter().enumerate() {
            if m.train.cars().is_empty() {
                continue;
            }
            let dir = if m.westbound { -1 } else { 1 };
            for k in 0..nb {
                if !self.block_users[k as usize].contains(&mi) {
                    continue;
                }
                let s = self.stretch_of_block(k);
                if s >= 0 {
                    let v = &mut inside[s as usize];
                    *v = if *v == 0 || *v == dir { dir } else { 2 };
                }
            }
            let x = self.head_place(moves, mi).main;
            let block = self.block_at(x) + if dir > 0 { 1 } else { -1 }; // the block beyond the next signal
            if block >= 0 && block < nb {
                let s = self.stretch_of_block(block);
                let edge = if dir > 0 {
                    if block > 0 {
                        self.bounds[block as usize - 1]
                    } else {
                        0.0
                    }
                } else if block < self.bounds.len() as i32 {
                    self.bounds[block as usize]
                } else {
                    0.0
                };
                if s >= 0 && (edge - x).abs() < 3000.0 {
                    let v = &mut want[s as usize];
                    *v = if *v == 0 || *v == dir { dir } else { 2 };
                }
            }
        }
        for s in 0..ns {
            let holder = &mut self.stretch_holder[s];
            if *holder != 0 && inside[s] != *holder && inside[s] != 2 && !(want[s] == *holder || want[s] == 2) {
                *holder = 0; // the holder's trains are through
            }
            if *holder == 0 {
                if inside[s] == 1 || inside[s] == -1 {
                    *holder = inside[s];
                } else if want[s] == 1 || want[s] == -1 {
                    *holder = want[s];
                } else if want[s] == 2 {
                    *holder = 1; // both asked at once: eastbound first
                }
            }
        }
    }

    /// Two trains on the same track at the same place: a collision.
    pub fn clash(&self) -> bool {
        self.clash
    }

    // Track circuits shorted by water over the rail (Dec 4: floods): a block with water standing over its rails reads
    // as occupied, so the signals into it show Stop, as real track circuits do in high water.
    pub fn block_count(&self) -> i32 {
        self.bounds.len() as i32 + 1
    }
    /// the stretch of main line a block covers, m
    pub fn block_range(&self, block: i32) -> (f64, f64) {
        let from = if block <= 0 { 0.0 } else { self.bounds[block as usize - 1] };
        let to = if block >= self.bounds.len() as i32 { self.main_length } else { self.bounds[block as usize] };
        (from, to)
    }
    pub fn set_fouled(&mut self, block: i32, fouled: bool) {
        if block < 0 {
            return;
        }
        let count = self.block_count() as usize;
        if self.fouled.len() < count {
            self.fouled.resize(count, false);
        }
        if (block as usize) < self.fouled.len() {
            self.fouled[block as usize] = fouled;
        }
    }
    pub fn fouled(&self, block: i32) -> bool {
        block >= 0 && (block as usize) < self.fouled.len() && self.fouled[block as usize]
    }

    fn aspect_for(&self, moves: &[Movement], movement: i32, boundary: i32, westbound: bool, depth: i32) -> Aspect {
        let block = if westbound { boundary } else { boundary + 1 };
        if block < 0 || block >= self.block_users.len() as i32 {
            return Aspect::Clear;
        }
        let dir = if westbound { -1 } else { 1 };
        let zone = self.zone_of_block(block);
        let mut lined = false;
        if zone >= 0 && movement >= 0 {
            lined = moves[movement as usize].route.lined(self.zones[zone as usize].siding);
        }
        if !lined && self.fouled(block) {
            return Aspect::Stop; // water over the rails shorts the track circuit
        }
        let users =
            if lined { &self.siding_users[self.zones[zone as usize].siding] } else { &self.block_users[block as usize] };
        if users.iter().any(|&u| u as i32 != movement) {
            return Aspect::Stop;
        }
        let s = self.stretch_of_block(block);
        if s >= 0 {
            if self.stretch_holder[s as usize] == -dir {
                return Aspect::Stop;
            }
            // anyone going the other way in it
            for k in 0..self.block_users.len() as i32 {
                if self.stretch_of_block(k) != s {
                    continue;
                }
                for &u in &self.block_users[k as usize] {
                    if u as i32 != movement && (if moves[u].westbound { -1 } else { 1 }) == -dir {
                        return Aspect::Stop;
                    }
                }
            }
        }
        if depth == 0 {
            let beyond = if westbound { boundary - 1 } else { boundary + 1 };
            if beyond >= 0
                && beyond < self.bounds.len() as i32
                && self.aspect_for(moves, movement, beyond, westbound, 1) == Aspect::Stop
            {
                return Aspect::Approach;
            }
        }
        Aspect::Clear
    }

    pub fn signals_ahead(&self, moves: &[Movement], movement: usize) -> Ahead {
        let mut out = Ahead::default();
        let m = &moves[movement];
        let x = self.head_place(moves, movement).main;
        let mut b: i32 = -1;
        if !m.westbound {
            let i = upper_bound(&self.bounds, x + 1.0);
            if i != self.bounds.len() {
                b = i as i32;
            }
        } else {
            b = lower_bound(&self.bounds, x - 1.0) as i32 - 1;
        }
        if b < 0 || b >= self.bounds.len() as i32 {
            return out;
        }
        out.valid = true;
        out.id = self.bounds[b as usize];
        out.distance = (self.bounds[b as usize] - x).abs();
        out.aspect = self.aspect_for(moves, movement as i32, b, m.westbound, 0);
        let b2 = if m.westbound { b - 1 } else { b + 1 };
        if b2 >= 0 && b2 < self.bounds.len() as i32 {
            out.after_distance = (self.bounds[b2 as usize] - x).abs();
            out.after = self.aspect_for(moves, movement as i32, b2, m.westbound, 0);
        } else {
            out.after_distance = -1.0;
        }
        out
    }

    /// every signal and what it shows to a train lined along the main
    pub fn signals(&self, moves: &[Movement]) -> Vec<SignalInfo> {
        let mut out = vec![];
        for b in 0..self.bounds.len() {
            let mut siding = -1;
            for z in &self.zones {
                if (z.start - self.bounds[b]).abs() < 0.01 || (z.end - self.bounds[b]).abs() < 0.01 {
                    siding = z.siding as i32;
                }
            }
            let bi = b as i32;
            out.push(SignalInfo {
                main: self.bounds[b],
                westbound: false,
                aspect: self.aspect_for(moves, -1, bi, false, 0),
                zone_siding: siding,
            });
            out.push(SignalInfo {
                main: self.bounds[b],
                westbound: true,
                aspect: self.aspect_for(moves, -1, bi, true, 0),
                zone_siding: siding,
            });
        }
        out
    }
}

/// The AI driver, for a train on a Railway.
pub fn drive_on_railway(
    driver: &mut AutoDriver,
    railway: &Railway,
    moves: &[Movement],
    movement: usize,
    speed_limit: f64,
    dt: f64,
) -> Controls {
    let train = moves[movement].train;
    let a = railway.signals_ahead(moves, movement);
    if !a.valid {
        return driver.drive_to(train, -1.0, Aspect::Clear, -1.0, Aspect::Clear, -1.0, speed_limit, dt);
    }
    driver.drive_to(train, a.distance, a.aspect, a.after_distance, a.after, a.id, speed_limit, dt)
}
