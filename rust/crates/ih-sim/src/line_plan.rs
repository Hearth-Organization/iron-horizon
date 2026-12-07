//! What track a line is built from, stretch by stretch, and the speed limits that follow from it (LinePlan.h/.cpp;
//! Dec 4): FRA class and use, each curve's degree and superelevation (213.57), the turnouts' numbers, rounded down to
//! 5 mph and posted in zones long enough to drive to.

use crate::track::{SidingSpec, Track, TrackSpline};
use crate::track_kind::{curve_max_mph, degree_of_curve, design_elevation_inches, find_preset, track_max_mph, TrackSpec};

#[derive(Clone, Debug, Default)]
pub struct TrackStretch {
    /// main-line metres
    pub from: f64,
    pub to: f64,
    pub spec: TrackSpec,
}

#[derive(Clone, Debug)]
pub struct LinePlan {
    /// the main line's own track
    pub main: TrackSpec,
    /// stretches of other track on the main (yards, an old section), later ones win
    pub stretches: Vec<TrackStretch>,
    /// one per siding, in the network's order
    pub sidings: Vec<TrackSpec>,
    /// the sidings' switches
    pub turnout_number: i32,
    /// the curves' superelevation is set for this speed
    pub curve_design_mph: f64,
}

impl Default for LinePlan {
    fn default() -> Self {
        Self { main: TrackSpec::default(), stretches: vec![], sidings: vec![], turnout_number: 10, curve_design_mph: 40.0 }
    }
}

impl LinePlan {
    pub fn main_at(&self, m: f64) -> &TrackSpec {
        for s in self.stretches.iter().rev() {
            if m >= s.from && m < s.to {
                return &s.spec;
            }
        }
        &self.main
    }
    pub fn siding_spec(&self, siding: i32) -> &TrackSpec {
        if siding >= 0 && (siding as usize) < self.sidings.len() {
            &self.sidings[siding as usize]
        } else {
            &self.main
        }
    }
}

/// The diverging speed through a turnout of this number (No. 6: 10 mph .. No. 24: 50 mph).
pub fn turnout_mph(number: i32) -> f64 {
    match number {
        n if n <= 6 => 10.0,
        n if n <= 8 => 15.0,
        n if n <= 10 => 20.0,
        n if n <= 12 => 25.0,
        n if n <= 15 => 30.0,
        n if n <= 20 => 40.0,
        _ => 50.0,
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct SpeedZone {
    /// main-line metres
    pub from: f64,
    pub to: f64,
    pub mph: f64,
}

/// The posted speed limits along the main line, for freight or passenger trains.
pub fn posted_speeds(main: &TrackSpline, plan: &LinePlan, passenger: bool) -> Vec<SpeedZone> {
    let step = 20.0;
    let reach = 150.0; // a curve's limit starts a little before it and ends a little past
    let length = main.length();
    let n = (length / step) as i32 + 1;
    let mut raw = vec![0.0; n as usize];
    for i in 0..n {
        let s = length.min(i as f64 * step);
        let mut v = track_max_mph(plan.main_at(s), passenger);
        let p = main.at(s);
        if p.radius > 0.0 {
            let degree = degree_of_curve(p.radius / 0.3048);
            let elevation = design_elevation_inches(degree, plan.curve_design_mph);
            v = v.min((curve_max_mph(degree, elevation, 3.0) / 5.0).floor() * 5.0);
        }
        raw[i as usize] = v;
    }
    let w = (reach / step) as i32;
    let mut zones: Vec<SpeedZone> = Vec::new();
    for i in 0..n {
        let mut v = 1e9_f64;
        for k in (i - w).max(0)..=(n - 1).min(i + w) {
            v = v.min(raw[k as usize]);
        }
        let s = i as f64 * step;
        match zones.last_mut() {
            Some(z) if z.mph == v => z.to = length.min(s + step),
            _ => zones.push(SpeedZone { from: s, to: length.min(s + step), mph: v }),
        }
    }
    // no zone shorter than 0.4 mi faster than both its neighbours: run it at the lower of them
    let shortest = 0.4 * 1609.344;
    let mut changed = true;
    while changed {
        changed = false;
        for i in 0..zones.len() {
            if zones[i].to - zones[i].from >= shortest {
                continue;
            }
            let before = if i > 0 { zones[i - 1].mph } else { -1.0 };
            let after = if i + 1 < zones.len() { zones[i + 1].mph } else { -1.0 };
            let lower = if before < 0.0 { after } else if after < 0.0 { before } else { before.min(after) };
            if lower >= 0.0 && zones[i].mph > lower {
                zones[i].mph = lower;
                changed = true;
            }
        }
        let mut merged: Vec<SpeedZone> = Vec::new();
        for z in &zones {
            match merged.last_mut() {
                Some(m) if m.mph == z.mph => m.to = z.to,
                _ => merged.push(*z),
            }
        }
        if merged.len() != zones.len() {
            changed = true;
        }
        zones = merged;
    }
    zones
}

pub fn zone_mph(zones: &[SpeedZone], m: f64) -> f64 {
    for z in zones {
        if m >= z.from && m < z.to {
            return z.mph;
        }
    }
    zones.last().map(|z| z.mph).unwrap_or(0.0)
}

/// The fastest a train may run now: no faster than any zone its train is in, and slow enough to brake (decel m/s^2)
/// down to any lower limit ahead by the time its head reaches it. dir +1: toward higher main-line distances.
pub fn allowed_mph(zones: &[SpeedZone], head: f64, rear: f64, dir: i32, decel: f64) -> f64 {
    let lo = head.min(rear);
    let hi = head.max(rear);
    let mut limit = 1e9_f64;
    for z in zones {
        if z.to > lo && z.from <= hi {
            limit = limit.min(z.mph);
        }
        let start = if dir > 0 { z.from } else { z.to };
        let d = (start - head) * dir as f64;
        if d > 0.0 && d < 8000.0 {
            let v = z.mph / 2.23694;
            let can = (v * v + 2.0 * decel * (d - 100.0).max(0.0)).sqrt() * 2.23694;
            limit = limit.min(can);
        }
    }
    limit
}

/// The test line: modern main line, yard track at both ends and on yard sidings, the others passing sidings.
pub fn test_line_plan(main_length: f64, sidings: &[SidingSpec]) -> LinePlan {
    let mut plan = LinePlan { main: find_preset("modern-main").unwrap().spec, ..Default::default() };
    let yard = 0.6 * 1609.344;
    let ys = find_preset("yard").unwrap().spec;
    plan.stretches.push(TrackStretch { from: 0.0, to: yard, spec: ys });
    plan.stretches.push(TrackStretch { from: main_length - yard, to: main_length + 1.0, spec: ys });
    for s in sidings {
        let yard_track = s.name.contains("yard") || s.name.contains("Yard");
        let spur = s.name.contains("spur") || s.name.contains("Spur");
        let id = if yard_track { "yard" } else if spur { "industry" } else { "siding" };
        plan.sidings.push(find_preset(id).unwrap().spec);
    }
    plan
}
