//! Track geometry (Track.h/.cpp). A track is a smooth curve through control points (Catmull-Rom, cubic pieces),
//! sampled into an arc-length table so anything on it is placed by distance along the rails: a car's centre at s
//! metres, its heading, the grade under it and how tight the curve is. Metres; z up.

use crate::math::{clamp, Vec3, PI};
use crate::track_kind::{degree_of_curve, design_elevation_inches};
use crate::turnout::diverge_offset_m;

/// What the rails are like at one point.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct TrackPoint {
    /// centre of the track, top of rail
    pub position: Vec3,
    /// unit, along increasing distance
    pub forward: Vec3,
    /// rise over run (0.015 = 1.5%)
    pub grade: f64,
    /// curve radius in metres; 0 = straight
    pub radius: f64,
    /// superelevation, radians (outer rail higher)
    pub bank: f64,
}

/// Anything a train can run along, measured by distance.
pub trait Track {
    fn length(&self) -> f64;
    /// Clamped to [0, length()].
    fn at(&self, distance: f64) -> TrackPoint;
}

#[derive(Clone, Debug)]
pub struct TrackSpline {
    points: Vec<Vec3>,
    sample_distance: Vec<f64>,
    sample_piece: Vec<i32>,
    sample_t: Vec<f64>,
    length: f64,
    closed: bool,
    /// 40 mph: the mountain line's curves are elevated for its freight (LinePlan)
    design_speed: f64,
}

impl TrackSpline {
    /// US standard gauge, 4 ft 8.5 in.
    pub const GAUGE: f64 = 1.435;

    /// Control points the curve passes through, in order (at least two). A line whose last point is its first (within
    /// a metre) is a loop: distances wrap round it, and it runs on through the join with no kink.
    pub fn new(points: Vec<Vec3>, sample_step: f64) -> Self {
        let mut s = Self {
            points,
            sample_distance: vec![],
            sample_piece: vec![],
            sample_t: vec![],
            length: 0.0,
            closed: false,
            design_speed: 17.88,
        };
        if s.points.len() < 2 {
            s.points = vec![Vec3::new(0.0, 0.0, 0.0), Vec3::new(1.0, 0.0, 0.0)];
        }
        if s.points.len() > 3 && (*s.points.last().unwrap() - s.points[0]).length() < 1.0 {
            s.closed = true;
            let first = s.points[0];
            *s.points.last_mut().unwrap() = first;
        }
        let pieces = s.points.len() as i32 - 1;
        let mut last = s.evaluate(0, 0.0);
        s.sample_distance.push(0.0);
        s.sample_piece.push(0);
        s.sample_t.push(0.0);
        for piece in 0..pieces {
            let chord = (s.points[piece as usize + 1] - s.points[piece as usize]).length();
            let steps = 4.max((chord / sample_step.max(0.05)).ceil() as i32 * 2);
            for i in 1..=steps {
                let t = i as f64 / steps as f64;
                let p = s.evaluate(piece, t);
                s.length += (p - last).length();
                last = p;
                s.sample_distance.push(s.length);
                s.sample_piece.push(piece);
                s.sample_t.push(t);
            }
        }
        s
    }

    pub fn closed(&self) -> bool {
        self.closed
    }

    /// A distance on a loop brought into [0, length()) (unchanged on a line with ends).
    pub fn wrap(&self, distance: f64) -> f64 {
        if !self.closed || self.length <= 0.0 {
            return distance;
        }
        let mut s = distance % self.length;
        if s < 0.0 {
            s += self.length;
        }
        s
    }

    fn evaluate(&self, piece: i32, t: f64) -> Vec3 {
        // Catmull-Rom through points piece and piece+1, with the ends mirrored (on a loop, the points either side of
        // the join)
        let n = self.points.len() as i32;
        let p1 = self.points[piece as usize];
        let p2 = self.points[piece as usize + 1];
        let p0 = if piece > 0 {
            self.points[piece as usize - 1]
        } else if self.closed {
            self.points[n as usize - 2]
        } else {
            p1 * 2.0 - p2
        };
        let p3 = if piece + 2 < n {
            self.points[piece as usize + 2]
        } else if self.closed {
            self.points[1]
        } else {
            p2 * 2.0 - p1
        };
        let t2 = t * t;
        let t3 = t2 * t;
        (p1 * 2.0 + (p2 - p0) * t + (p0 * 2.0 - p1 * 5.0 + p2 * 4.0 - p3) * t2 + (p1 * 3.0 - p0 - p2 * 3.0 + p3) * t3) * 0.5
    }

    /// Bank for a curve designed for this speed (m/s): US practice, at most 6 inches of superelevation.
    pub fn bank_for(radius: f64, design_speed: f64) -> f64 {
        if radius <= 0.0 {
            return 0.0;
        }
        let degree = degree_of_curve(radius / 0.3048);
        let inches = design_elevation_inches(degree, design_speed * 2.23694);
        (inches * 0.0254 / 1.509).asin()
    }

    fn position_at(&self, s: f64) -> Vec3 {
        let s = if self.closed { self.wrap(s) } else { clamp(s, 0.0, self.length) };
        // lower_bound
        let idx = self.sample_distance.partition_point(|&d| d < s);
        let mut i = idx.max(1);
        i = i.min(self.sample_distance.len() - 1);
        let d0 = self.sample_distance[i - 1];
        let d1 = self.sample_distance[i];
        let f = if d1 > d0 { (s - d0) / (d1 - d0) } else { 0.0 };
        let piece = self.sample_piece[i];
        let t0 = if self.sample_piece[i - 1] == piece { self.sample_t[i - 1] } else { 0.0 };
        let t = t0 + (self.sample_t[i] - t0) * f;
        self.evaluate(piece, t)
    }
}

impl Track for TrackSpline {
    fn length(&self) -> f64 {
        self.length
    }

    fn at(&self, distance: f64) -> TrackPoint {
        let s = if self.closed { self.wrap(distance) } else { clamp(distance, 0.0, self.length) };
        let mut out = TrackPoint { position: self.position_at(s), ..Default::default() };
        let h = 1.0;
        let a = self.position_at(s - h);
        let b = self.position_at(s + h);
        let along = b - a;
        out.forward = along.normalized();
        let run = (along.x * along.x + along.y * along.y).sqrt();
        out.grade = if run > 1e-9 { along.z / run } else { 0.0 };
        // how tight the curve is: the turn of the level heading over 20 m
        let w = 10.0;
        let f0 = self.position_at(s) - self.position_at(s - w);
        let f1 = self.position_at(s + w) - self.position_at(s);
        let h0 = f0.y.atan2(f0.x);
        let h1 = f1.y.atan2(f1.x);
        let mut turn = h1 - h0;
        while turn > PI {
            turn -= 2.0 * PI;
        }
        while turn < -PI {
            turn += 2.0 * PI;
        }
        let span = s.min(w) + (self.length - s).min(w);
        let curvature = if span > 1.0 { turn.abs() / (span * 0.5 + 1e-9) } else { 0.0 };
        out.radius = if curvature > 1.0 / 20000.0 { 1.0 / curvature } else { 0.0 };
        out.bank = TrackSpline::bank_for(out.radius, self.design_speed) * if turn >= 0.0 { 1.0 } else { -1.0 };
        out
    }
}

/// A siding beside the main line: it leaves the main through a switch at `from`, runs alongside at `offset` metres (+
/// to the left of the direction of travel), and comes back through a second switch at `to`.
#[derive(Clone, Debug)]
pub struct SidingSpec {
    pub name: String,
    pub from: f64,
    pub to: f64,
    /// 14 ft track centres
    pub offset: f64,
    /// its turnouts' number
    pub number: i32,
}

impl Default for SidingSpec {
    fn default() -> Self {
        Self { name: String::new(), from: 0.0, to: 0.0, offset: 4.27, number: 10 }
    }
}

/// A spur: a dead-end track off the main line (or off another spur), along its own centre line `points` (the first
/// point on its parent at `from`).
#[derive(Clone, Debug)]
pub struct SpurSpec {
    pub name: String,
    /// the switch's points, m along its parent
    pub from: f64,
    pub number: i32,
    /// 1: leaves to the left; -1: to the right
    pub side: f64,
    pub points: Vec<Vec3>,
    /// -1: off the main line; else the spur it leaves
    pub parent: i32,
    /// 0 freight, 1 yard, 2 industry, 3 town
    pub kind: i32,
    /// spans carried on bridges (m along the spur)
    pub bridges: Vec<(f64, f64)>,
    /// an end loop: the spur's end runs back into the spur itself this far along it (negative: a plain dead end)
    pub loop_at: f64,
    /// a connection to a city transit line: its own rails this far, then on along the transit line's track (-1: all its own)
    pub rails_to: f64,
}

impl Default for SpurSpec {
    fn default() -> Self {
        Self { name: String::new(), from: 0.0, number: 10, side: -1.0, points: vec![], parent: -1, kind: 0, bridges: vec![], loop_at: -1.0, rails_to: -1.0 }
    }
}

/// A city transit line (metro, commuter, streetcar): laid and graded, not yet part of the network the trains run on.
#[derive(Clone, Debug, Default)]
pub struct TransitSpec {
    pub name: String,
    /// 0 metro, 1 commuter, 2 streetcar
    pub kind: i32,
    pub closed: bool,
    pub points: Vec<Vec3>,
    pub bridges: Vec<(f64, f64)>,
}

/// Where a point along the route is on the railway.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Place {
    /// which siding (-1: the main line)
    pub siding: i32,
    /// how far along the main line it is level with
    pub main: f64,
    pub spur: i32,
    /// m along the spur, on one
    pub along: f64,
}

impl Default for Place {
    fn default() -> Self {
        Self { siding: -1, main: 0.0, spur: -1, along: 0.0 }
    }
}

#[derive(Clone, Debug)]
struct SidingState {
    spec: SidingSpec,
    track: TrackSpline,
    lined: bool,
}

#[derive(Clone, Debug)]
struct SpurState {
    spec: SpurSpec,
    track: TrackSpline,
    lined: bool,
    lap: bool,
}

/// Which track a piece of the route runs on.
#[derive(Clone, Copy, Debug, PartialEq)]
enum On {
    Main,
    Siding(usize),
    Spur(usize),
}

#[derive(Clone, Copy, Debug)]
struct Piece {
    on: On,
    route_start: f64,
    /// the piece runs over [from, to] on its own track
    from: f64,
    to: f64,
}

#[derive(Clone, Copy, Debug)]
struct Table {
    spur: i32,
    cx: f64,
    cy: f64,
    from: f64,
    angle: f64,
}

/// The line as a train sees it: the main line, and through each siding whose switches are lined for it. A passing
/// siding's two switches are worked together.
#[derive(Clone, Debug)]
pub struct TrackNetwork {
    main: TrackSpline,
    sidings: Vec<SidingState>,
    spurs: Vec<SpurState>,
    pieces: Vec<Piece>,
    length: f64,
    route_closed: bool,
    loop_start: f64,
    tables: Vec<Table>,
}

impl TrackNetwork {
    pub fn new(main: Vec<Vec3>, sidings: &[SidingSpec], spurs: &[SpurSpec]) -> Self {
        let mut net = Self {
            main: TrackSpline::new(main, 0.5),
            sidings: vec![],
            spurs: vec![],
            pieces: vec![],
            length: 0.0,
            route_closed: false,
            loop_start: 0.0,
            tables: vec![],
        };
        for spec in spurs {
            if spec.points.len() < 2 {
                continue;
            }
            let mut spec = spec.clone();
            // a station's team track runs beside the main line at its grade (laid level, the main climbing past it, it
            // was 20 ft below it at its end, 15 ft away)
            if spec.kind == 3 && spec.parent < 0 {
                for q in spec.points.iter_mut() {
                    let mut best = (f64::MAX, q.z);
                    let mut d = spec.from - 60.0;
                    while d <= spec.from + 500.0 {
                        let p = net.main.at(if net.main.closed() { d } else { clamp(d, 0.0, net.main.length()) }).position;
                        let dd = (p.x - q.x).powi(2) + (p.y - q.y).powi(2);
                        if dd < best.0 {
                            best = (dd, p.z);
                        }
                        d += 1.0;
                    }
                    q.z = best.1;
                }
            }
            let track = TrackSpline::new(spec.points.clone(), 0.25);
            // where the switch is along the parent as this spline measures it: the nearest point to the spur's first
            // point near `from`
            let parent: Option<&TrackSpline> = if spec.parent < 0 {
                Some(&net.main)
            } else if (spec.parent as usize) < net.spurs.len() {
                Some(&net.spurs[spec.parent as usize].track)
            } else {
                None
            };
            if let Some(parent) = parent {
                let start = spec.points[0];
                let mut best = spec.from;
                let mut best_d = 1e18;
                let dist2 = |q: f64| {
                    let p = parent.at(q).position;
                    (p.x - start.x) * (p.x - start.x) + (p.y - start.y) * (p.y - start.y)
                };
                let mut d = spec.from - 80.0;
                while d <= spec.from + 80.0 {
                    let q = if parent.closed() { d } else { clamp(d, 0.0, parent.length()) };
                    let dd = dist2(q);
                    if dd < best_d {
                        best_d = dd;
                        best = q;
                    }
                    d += 0.5;
                }
                let mut step = 0.25;
                while step > 0.001 {
                    for q in [best - step, best + step] {
                        let qq = if parent.closed() { q } else { clamp(q, 0.0, parent.length()) };
                        let dd = dist2(qq);
                        if dd < best_d {
                            best_d = dd;
                            best = qq;
                        }
                    }
                    step *= 0.5;
                }
                spec.from = best;
            }
            net.spurs.push(SpurState { spec, track, lined: false, lap: false });
        }
        for spec in sidings {
            // the siding's own curve: the main line's centre moved sideways, out through the turnout and back in
            let mut points = Vec::new();
            let step = 2.0;
            let mut s = spec.from;
            while s <= spec.to + 1e-6 {
                let p = net.main.at(s);
                let left = Vec3::new(0.0, 0.0, 1.0).cross(p.forward).normalized();
                let out = diverge_offset_m(spec.number, spec.offset.abs(), s - spec.from)
                    .min(diverge_offset_m(spec.number, spec.offset.abs(), spec.to - s));
                points.push(p.position + left * if spec.offset < 0.0 { -out } else { out });
                s += step;
            }
            net.sidings.push(SidingState { spec: spec.clone(), track: TrackSpline::new(points, 0.25), lined: false });
        }
        net.rebuild();
        net
    }

    pub fn main(&self) -> &TrackSpline {
        &self.main
    }
    pub fn siding_count(&self) -> usize {
        self.sidings.len()
    }
    pub fn siding(&self, i: usize) -> &SidingSpec {
        &self.sidings[i].spec
    }
    pub fn siding_track(&self, i: usize) -> &TrackSpline {
        &self.sidings[i].track
    }
    pub fn lined(&self, i: usize) -> bool {
        self.sidings[i].lined
    }
    pub fn loop_start(&self) -> f64 {
        self.loop_start
    }
    /// Whether the route as lined now is a loop.
    pub fn route_closed(&self) -> bool {
        self.route_closed
    }
    pub fn spur_count(&self) -> usize {
        self.spurs.len()
    }
    pub fn spur(&self, i: usize) -> &SpurSpec {
        &self.spurs[i].spec
    }
    pub fn spur_track(&self, i: usize) -> &TrackSpline {
        &self.spurs[i].track
    }
    pub fn spur_lined(&self, i: usize) -> bool {
        self.spurs[i].lined
    }
    pub fn spur_lap(&self, i: usize) -> bool {
        self.spurs[i].lap
    }

    fn track_of(&self, on: On) -> &TrackSpline {
        match on {
            On::Main => &self.main,
            On::Siding(i) => &self.sidings[i].track,
            On::Spur(i) => &self.spurs[i].track,
        }
    }

    fn append_main(&mut self, route: &mut f64, a: f64, b: f64) {
        // the main from a to b, through each lined siding wholly between them
        let mut on_main = a;
        let mut order: Vec<usize> = (0..self.sidings.len()).collect();
        order.sort_by(|&x, &y| self.sidings[x].spec.from.partial_cmp(&self.sidings[y].spec.from).unwrap());
        for i in order {
            let (lined, from, to, len) = {
                let t = &self.sidings[i];
                (t.lined, t.spec.from, t.spec.to, t.track.length())
            };
            if !lined || from < a || to > b {
                continue;
            }
            self.pieces.push(Piece { on: On::Main, route_start: *route, from: on_main, to: from });
            *route += from - on_main;
            self.pieces.push(Piece { on: On::Siding(i), route_start: *route, from: 0.0, to: len });
            *route += len;
            on_main = to;
        }
        self.pieces.push(Piece { on: On::Main, route_start: *route, from: on_main, to: b });
        *route += b - on_main;
    }

    fn rebuild(&mut self) {
        self.pieces.clear();
        self.loop_start = 0.0;
        let mut route = 0.0;
        // the deepest lined spur; line_spur keeps its whole chain lined and every other spur not
        let mut leaf: i32 = -1;
        for k in 0..self.spurs.len() {
            if !self.spurs[k].lined {
                continue;
            }
            let child = self.spurs.iter().any(|j| j.lined && j.spec.parent == k as i32);
            if !child {
                leaf = k as i32;
                break;
            }
        }
        if leaf < 0 {
            let len = self.main.length();
            self.append_main(&mut route, 0.0, len);
        } else {
            let mut chain: Vec<usize> = Vec::new();
            let mut k = leaf;
            while k >= 0 {
                chain.insert(0, k as usize);
                k = self.spurs[k as usize].spec.parent;
            }
            let root = chain[0];
            if self.spurs[root].lap && self.main.closed() {
                let len = self.main.length();
                self.append_main(&mut route, 0.0, len);
            }
            let root_from = self.spurs[root].spec.from;
            self.append_main(&mut route, 0.0, root_from);
            for n in 0..chain.len() {
                let s = &self.spurs[chain[n]];
                let to = if n + 1 < chain.len() {
                    clamp(self.spurs[chain[n + 1]].spec.from, 0.0, s.track.length())
                } else {
                    s.track.length()
                };
                if n + 1 == chain.len() && s.spec.loop_at >= 0.0 && s.spec.loop_at < to - 50.0 {
                    self.loop_start = route + s.spec.loop_at; // its end loop: round again from here
                }
                self.pieces.push(Piece { on: On::Spur(chain[n]), route_start: route, from: 0.0, to });
                route += to;
            }
        }
        self.length = route;
        self.route_closed = (self.main.closed() && leaf < 0) || self.loop_start > 0.0;
    }

    fn piece_at(&self, d: f64) -> &Piece {
        let mut piece = &self.pieces[0];
        for p in &self.pieces {
            if d >= p.route_start {
                piece = p;
            }
        }
        piece
    }

    /// A turntable on a spur: everything on spur `spur` from `from` on turned `angle` radians about (cx, cy).
    pub fn set_table(&mut self, spur: i32, cx: f64, cy: f64, from: f64, angle: f64) {
        for t in &mut self.tables {
            if t.spur == spur {
                t.cx = cx;
                t.cy = cy;
                t.from = from;
                t.angle = angle;
                return;
            }
        }
        self.tables.push(Table { spur, cx, cy, from, angle });
    }

    /// On a loop: a distance along the route brought into [0, length()). A route ending in a spur's end loop wraps
    /// from its end back to where the loop starts.
    pub fn wrap_route(&self, distance: f64) -> f64 {
        if !self.route_closed || self.length <= 0.0 {
            return distance;
        }
        if self.loop_start > 0.0 {
            if distance < self.loop_start {
                return distance.max(0.0);
            }
            let lap = self.length - self.loop_start;
            return self.loop_start + (distance - self.loop_start) % lap;
        }
        let mut d = distance % self.length;
        if d < 0.0 {
            d += self.length;
        }
        d
    }

    pub fn locate(&self, distance: f64) -> Place {
        let d = if self.route_closed { self.wrap_route(distance) } else { clamp(distance, 0.0, self.length) };
        let piece = self.piece_at(d);
        let mut place = Place::default();
        let along = piece.from + (d - piece.route_start);
        match piece.on {
            On::Spur(k) => {
                place.spur = k as i32;
                place.main = self.spurs[self.spur_root(k as i32) as usize].spec.from;
                place.along = along;
            }
            On::Main => place.main = along,
            On::Siding(i) => {
                let spec = &self.sidings[i].spec;
                place.siding = i as i32;
                place.main = spec.from + (spec.to - spec.from) * (along / piece.to.max(1e-9));
            }
        }
        place
    }

    /// Line a siding (true) or the main (false). Distances along the route past the siding change by the returned
    /// amount; move anything already past it by that much.
    pub fn line(&mut self, i: i32, siding: bool) -> f64 {
        if i < 0 || i as usize >= self.sidings.len() || self.sidings[i as usize].lined == siding {
            return 0.0;
        }
        let before = self.length;
        self.sidings[i as usize].lined = siding;
        self.rebuild();
        self.length - before
    }

    /// Where siding i starts along the route as it is now.
    pub fn route_from(&self, i: usize) -> f64 {
        let mut shift = 0.0;
        for t in &self.sidings {
            if t.lined && t.spec.to <= self.sidings[i].spec.from {
                shift += t.track.length() - (t.spec.to - t.spec.from);
            }
        }
        self.sidings[i].spec.from + shift
    }

    pub fn route_to(&self, i: usize) -> f64 {
        let t = &self.sidings[i];
        self.route_from(i) + if t.lined { t.track.length() } else { t.spec.to - t.spec.from }
    }

    /// Lining a spur makes the route the main line up to its switch and then the spur. `lap` (on a loop, for a train
    /// coming round to the switch from beyond it): one whole lap of the main first. Nothing on the route moves.
    pub fn line_spur(&mut self, i: i32, spur: bool, lap: bool) {
        if i < 0 || i as usize >= self.spurs.len() {
            return;
        }
        let iu = i as usize;
        if spur {
            let mut keep = vec![false; self.spurs.len()];
            let mut k = i;
            while k >= 0 {
                keep[k as usize] = true;
                k = self.spurs[k as usize].spec.parent;
            }
            for (k, s) in self.spurs.iter_mut().enumerate() {
                s.lined = keep[k];
            }
            let root = self.spur_root(i) as usize;
            if root == iu || !self.spurs[root].lap {
                self.spurs[root].lap = lap;
            }
        } else {
            for k in 0..self.spurs.len() {
                let mut a = k as i32;
                while a >= 0 {
                    if a == i {
                        self.spurs[k].lined = false;
                        break;
                    }
                    a = self.spurs[a as usize].spec.parent;
                }
            }
            if self.spurs[iu].spec.parent < 0 {
                self.spurs[iu].lap = false;
            }
        }
        self.rebuild();
    }

    /// The spur at the root of spur i's chain (the one off the main line).
    pub fn spur_root(&self, mut i: i32) -> i32 {
        while i >= 0 && self.spurs[i as usize].spec.parent >= 0 {
            i = self.spurs[i as usize].spec.parent;
        }
        i
    }

    /// Whether a train on the route can reach spur i's switch now.
    pub fn spur_reachable(&self, i: usize) -> bool {
        let p = self.spurs[i].spec.parent;
        if p < 0 {
            return true;
        }
        for piece in &self.pieces {
            if piece.on == On::Spur(p as usize) {
                return piece.to >= self.spurs[i].spec.from - 1e-6;
            }
        }
        false
    }

    /// Where spur i's switch is along the route as it is now.
    pub fn spur_route_from(&self, i: usize) -> f64 {
        for p in &self.pieces {
            if p.on == On::Spur(i) {
                return p.route_start;
            }
        }
        let parent = self.spurs[i].spec.parent;
        if parent >= 0 {
            for p in &self.pieces {
                if p.on == On::Spur(parent as usize) {
                    return p.route_start + self.spurs[i].spec.from;
                }
            }
            return -1e12; // not on the route now
        }
        let mut shift = 0.0;
        for t in &self.sidings {
            if t.lined && t.spec.to <= self.spurs[i].spec.from {
                shift += t.track.length() - (t.spec.to - t.spec.from);
            }
        }
        self.spurs[i].spec.from + shift
    }

    /// Where the spur ends along the route (its switch, if not lined).
    pub fn spur_route_to(&self, i: usize) -> f64 {
        for p in &self.pieces {
            if p.on == On::Spur(i) {
                return p.route_start + (p.to - p.from);
            }
        }
        self.spur_route_from(i)
    }
}

impl Track for TrackNetwork {
    fn length(&self) -> f64 {
        self.length
    }

    fn at(&self, distance: f64) -> TrackPoint {
        let d = if self.route_closed { self.wrap_route(distance) } else { clamp(distance, 0.0, self.length) };
        let piece = *self.piece_at(d);
        let along = piece.from + (d - piece.route_start);
        let mut p = self.track_of(piece.on).at(along);
        if let On::Spur(k) = piece.on {
            for t in &self.tables {
                if t.spur != k as i32 || along < t.from || t.angle == 0.0 {
                    continue;
                }
                let (s, c) = t.angle.sin_cos();
                let x = p.position.x - t.cx;
                let y = p.position.y - t.cy;
                p.position.x = t.cx + c * x - s * y;
                p.position.y = t.cy + s * x + c * y;
                let (fx, fy) = (p.forward.x, p.forward.y);
                p.forward.x = c * fx - s * fy;
                p.forward.y = s * fx + c * fy;
            }
        }
        p
    }
}

/// A track run the other way: distance 0 is the far end. Grades, curves and banking turn round with it.
pub struct ReversedTrack<'a> {
    pub base: &'a dyn Track,
}

impl Track for ReversedTrack<'_> {
    fn length(&self) -> f64 {
        self.base.length()
    }
    fn at(&self, distance: f64) -> TrackPoint {
        let mut p = self.base.at(self.base.length() - distance);
        p.forward = p.forward * -1.0;
        p.grade = -p.grade;
        p.bank = -p.bank;
        p
    }
}
