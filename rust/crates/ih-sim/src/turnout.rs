//! Turnouts by number, the way US railroads specify them (Turnout.h/.cpp; Dec 4). A No. N turnout's frog spreads 1
//! unit for every N along it (frog angle 2 atan(1 / 2N)). The simple circular-lead turnout; feet unless named.

use crate::line_plan::turnout_mph;
use crate::math::PI;
use crate::track_kind::degree_of_curve;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct TurnoutGeometry {
    pub number: i32,
    /// the angle the two routes cross at in the frog
    pub frog_angle_deg: f64,
    /// the diverging route's curve
    pub lead_radius_ft: f64,
    /// from the switch points to the frog's point, along the straight route
    pub lead_ft: f64,
    /// the lead curve, chord definition
    pub degree_of_curve: f64,
    /// the speed the timetable allows through it
    pub diverging_mph: f64,
}

/// 6, 8, 10, 12, 15, 20, 24
pub const TURNOUT_NUMBERS: [i32; 7] = [6, 8, 10, 12, 15, 20, 24];

pub fn turnout_for(number: i32, gauge_in: f64) -> TurnoutGeometry {
    let frog = 2.0 * (1.0 / (2.0 * number as f64)).atan();
    let gauge = gauge_in / 12.0;
    let lead_radius_ft = gauge / (1.0 - frog.cos()) + gauge / 2.0; // measured on the track's centre
    let lead_ft = (lead_radius_ft - gauge / 2.0) * frog.sin();
    TurnoutGeometry {
        number,
        frog_angle_deg: frog * 180.0 / PI,
        lead_radius_ft,
        lead_ft,
        degree_of_curve: degree_of_curve(lead_radius_ft),
        diverging_mph: turnout_mph(number),
    }
}

/// How far out the diverging route is from the straight one, `along` ft past the points.
pub fn turnout_offset_ft(t: &TurnoutGeometry, along: f64, gauge_in: f64) -> f64 {
    if along <= 0.0 {
        return 0.0;
    }
    let r = t.lead_radius_ft - gauge_in / 24.0; // the rail's own curve
    let frog = t.frog_angle_deg * PI / 180.0;
    if along <= t.lead_ft {
        return r - (r * r - along * along).max(0.0).sqrt();
    }
    r * (1.0 - frog.cos()) + (along - t.lead_ft) * frog.tan()
}

/// A crossover between two parallel tracks `centres_ft` apart: its length along the tracks.
pub fn crossover_length_ft(number: i32, centres_ft: f64, gauge_in: f64) -> f64 {
    let t = turnout_for(number, gauge_in);
    let frog = t.frog_angle_deg * PI / 180.0;
    let gauge = gauge_in / 12.0;
    let between = (centres_ft - 2.0 * gauge).max(0.0) / frog.tan();
    2.0 * t.lead_ft + between
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DiamondKind {
    Rigid,
    MovablePoint,
    TooFlat,
}

pub fn diamond_for(angle: f64) -> DiamondKind {
    if angle >= 14.0 {
        DiamondKind::Rigid
    } else if angle >= 5.5 {
        DiamondKind::MovablePoint
    } else {
        DiamondKind::TooFlat
    }
}

/// Derails sit at least this far back from the main's fouling point along the spur.
pub const DERAIL_CLEARANCE_FT: f64 = 50.0;

/// Where the two routes are 13 ft apart centre to centre, ft past the points.
pub fn fouling_point_ft(t: &TurnoutGeometry, clearance_ft: f64, gauge_in: f64) -> f64 {
    let (mut lo, mut hi) = (0.0, 2000.0);
    for _ in 0..60 {
        let mid = 0.5 * (lo + hi);
        if turnout_offset_ft(t, mid, gauge_in) < clearance_ft {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    hi
}

struct Diverge {
    r: f64,
    theta: f64,
    straight: f64,
}

fn diverge_for(number: i32, offset_m: f64) -> Diverge {
    let t = turnout_for(number, 56.5);
    let r = t.lead_radius_ft * 0.3048;
    let mut theta = t.frog_angle_deg * PI / 180.0;
    let bends = 2.0 * r * (1.0 - theta.cos());
    let straight;
    if offset_m < bends {
        // too close for the full frog angle: the two curves meet at a smaller angle
        theta = (1.0 - offset_m / (2.0 * r)).acos();
        straight = 0.0;
    } else {
        straight = (offset_m - bends) / theta.sin();
    }
    Diverge { r, theta, straight }
}

/// How far along the straight track a siding's diverging run takes (m).
pub fn diverge_length_m(number: i32, offset_m: f64) -> f64 {
    let d = diverge_for(number, offset_m);
    2.0 * d.r * d.theta.sin() + d.straight * d.theta.cos()
}

/// A siding leaving a straight track through a No. N turnout and running parallel `offset_m` away: its centre's
/// offset `x` m past the points.
pub fn diverge_offset_m(number: i32, offset_m: f64, x: f64) -> f64 {
    let d = diverge_for(number, offset_m);
    let x1 = d.r * d.theta.sin();
    let y1 = d.r * (1.0 - d.theta.cos());
    let x2 = x1 + d.straight * d.theta.cos();
    let x3 = x2 + x1;
    if x <= 0.0 {
        return 0.0;
    }
    if x <= x1 {
        return d.r - (d.r * d.r - x * x).max(0.0).sqrt();
    }
    if x <= x2 {
        return y1 + (x - x1) * d.theta.tan();
    }
    if x <= x3 {
        let u = x3 - x; // from the far end, where it's parallel again
        return offset_m - (d.r - (d.r * d.r - u * u).max(0.0).sqrt());
    }
    offset_m
}

/// Where the frog's point is, m past the points.
pub fn frog_along_m(number: i32) -> f64 {
    let gauge = 1.435 + 0.074; // rail centres
    let (mut lo, mut hi) = (0.0, 200.0);
    for _ in 0..60 {
        let mid = 0.5 * (lo + hi);
        if diverge_offset_m(number, 100.0, mid) < gauge {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    hi
}
