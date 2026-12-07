//! What a piece of track is built from, and the rules it runs under (TrackKind.h/.cpp; Dec 4, the owner: "we need
//! just as many types of track like trainz 22 does"). One track with settings, each a real American choice. US units
//! here (inches, feet, mph, pounds), as US railroads build and rule it; the sim converts at the edges.
//!
//! Sources: FRA Track Safety Standards (49 CFR 213: 213.9 speeds by class, 213.57 curves, 213.63 surface), AREMA rail
//! sections and spiral lengths.

use crate::math::{clamp, clampi, PI};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RailJoints {
    /// 39 ft rails bolted together
    Jointed,
    /// continuous welded rail
    Welded,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TieKind {
    Wood,
    Concrete,
    Steel,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BallastKind {
    Granite,
    TrapRock,
    Slag,
    Cinders,
    Dirt,
    Paved,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum GaugeKind {
    Standard,
    Narrow3ft,
    Dual,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TrackUse {
    Main,
    Siding,
    Yard,
    Industry,
    Branch,
    Street,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Power {
    None,
    Catenary,
    ThirdRail,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct TrackSpec {
    /// rail weight, lb per yard (60 .. 141)
    pub rail_lb: i32,
    pub joints: RailJoints,
    pub ties: TieKind,
    /// old grey wood with checks and splits
    pub weathered_ties: bool,
    pub ballast: BallastKind,
    pub gauge: GaugeKind,
    /// 0: excepted track, 1 .. 9
    pub fra_class: i32,
    pub use_: TrackUse,
    /// 0 (falling apart) .. 1 (just surfaced); wears with traffic
    pub condition: f64,
    pub power: Power,
}

impl Default for TrackSpec {
    fn default() -> Self {
        Self {
            rail_lb: 136,
            joints: RailJoints::Welded,
            ties: TieKind::Concrete,
            weathered_ties: false,
            ballast: BallastKind::Granite,
            gauge: GaugeKind::Standard,
            fra_class: 4,
            use_: TrackUse::Main,
            condition: 0.85,
            power: Power::None,
        }
    }
}

/// A rail section (AREMA and older ASCE sections), inches.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct RailSection {
    pub lb: i32,
    pub height: f64,
    pub base_width: f64,
    pub head_width: f64,
    pub web: f64,
}

// height, base, head width, web (in); AREMA RE sections, ARA-A and ASCE for the light old ones
const SECTIONS: [RailSection; 10] = [
    RailSection { lb: 60, height: 4.25, base_width: 4.25, head_width: 2.375, web: 0.5 },
    RailSection { lb: 70, height: 4.625, base_width: 4.625, head_width: 2.4375, web: 0.515625 },
    RailSection { lb: 85, height: 5.1875, base_width: 5.1875, head_width: 2.5625, web: 0.5625 },
    RailSection { lb: 90, height: 5.625, base_width: 5.125, head_width: 2.5625, web: 0.5625 },
    RailSection { lb: 100, height: 6.0, base_width: 5.5, head_width: 2.6875, web: 0.5625 },
    RailSection { lb: 112, height: 6.625, base_width: 5.5, head_width: 2.71875, web: 0.59375 },
    RailSection { lb: 115, height: 6.625, base_width: 5.5, head_width: 2.71875, web: 0.625 },
    RailSection { lb: 132, height: 7.125, base_width: 6.0, head_width: 3.0, web: 0.65625 },
    RailSection { lb: 136, height: 7.3125, base_width: 6.0, head_width: 2.9375, web: 0.6875 },
    RailSection { lb: 141, height: 7.4375, base_width: 6.0, head_width: 3.0, web: 0.6875 },
];

/// The C++ hash, bit for bit (unsigned 32-bit wrapping arithmetic).
fn track_hash(n: u32) -> f64 {
    let n = (n << 13) ^ n;
    let v = n.wrapping_mul(n.wrapping_mul(n).wrapping_mul(15731).wrapping_add(789221)).wrapping_add(1376312589) & 0x7fff_ffff;
    1.0 - v as f64 / 1073741824.0
}

/// smooth noise along the track: random heights every `wave` ft, eased between
fn track_wave(x: f64, wave: f64, seed: u32) -> f64 {
    let f = x / wave;
    let i = f.floor();
    let t = f - i;
    let s = t * t * (3.0 - 2.0 * t);
    // static_cast<unsigned>(static_cast<long long>(i)): two's complement truncation
    let k = (i as i64 as u32).wrapping_mul(7919).wrapping_add(seed.wrapping_mul(104729));
    track_hash(k) * (1.0 - s) + track_hash(k.wrapping_add(7919)) * s
}

/// The weights we offer.
pub fn rail_weights() -> Vec<i32> {
    SECTIONS.iter().map(|s| s.lb).collect()
}

/// The nearest real section.
pub fn rail_for(rail_lb: i32) -> RailSection {
    let mut best = SECTIONS[0];
    for s in SECTIONS {
        if (s.lb - rail_lb).abs() < (best.lb - rail_lb).abs() {
            best = s;
        }
    }
    best
}

/// Track gauge, inches (4 ft 8.5 in standard; 3 ft narrow; dual: standard, with a third rail for narrow).
pub fn gauge_inches(gauge: GaugeKind) -> f64 {
    if gauge == GaugeKind::Narrow3ft {
        36.0
    } else {
        56.5
    }
}

/// Tie spacing, inches: wood 19.5, concrete 24, steel 24.
pub fn tie_spacing_inches(ties: TieKind) -> f64 {
    if ties == TieKind::Wood {
        19.5
    } else {
        24.0
    }
}

/// Jointed rail comes in 39 ft lengths.
pub const JOINT_SPACING_FT: f64 = 39.0;

/// FRA 213.9: the most a train may run on track of this class (mph); excepted track: 10 mph freight, no passenger.
pub fn class_max_mph(fra_class: i32, passenger: bool) -> f64 {
    match clampi(fra_class, 0, 9) {
        0 => if passenger { 0.0 } else { 10.0 },
        1 => if passenger { 15.0 } else { 10.0 },
        2 => if passenger { 30.0 } else { 25.0 },
        3 => if passenger { 60.0 } else { 40.0 },
        4 => if passenger { 80.0 } else { 60.0 },
        5 => if passenger { 90.0 } else { 80.0 },
        6 => 110.0,
        7 => 125.0,
        8 => 160.0,
        _ => 220.0,
    }
}

/// FRA 213.63: the most a rail's surface may dip or rise from a 62 ft chord on this class, inches.
pub fn surface_limit_inches(fra_class: i32) -> f64 {
    const LIMITS: [f64; 10] = [3.5, 3.0, 2.75, 2.25, 2.0, 1.25, 1.0, 1.0, 0.75, 0.5];
    LIMITS[clampi(fra_class, 0, 9) as usize]
}

/// Yards and industry tracks run at restricted speed (10 mph), street running slow (20 mph).
pub fn use_max_mph(use_: TrackUse) -> f64 {
    match use_ {
        TrackUse::Yard | TrackUse::Industry => 10.0,
        TrackUse::Street => 20.0,
        _ => 1000.0,
    }
}

/// Degree of curve, chord definition (the angle a 100 ft chord turns through).
pub fn degree_of_curve(radius_ft: f64) -> f64 {
    if radius_ft <= 50.0 {
        return 180.0;
    }
    2.0 * (50.0 / radius_ft).asin() * 180.0 / PI
}

pub fn radius_for_degree(degree: f64) -> f64 {
    if degree <= 0.0 {
        return 0.0;
    }
    50.0 / (degree * 0.5 * PI / 180.0).sin()
}

/// FRA 213.57: V = sqrt((Ea + Eu) / (0.0007 D)), unbalance 3 in for ordinary trains.
pub fn curve_max_mph(degree: f64, elevation_in: f64, unbalance_in: f64) -> f64 {
    if degree <= 0.0 {
        return 1000.0;
    }
    ((elevation_in + unbalance_in) / (0.0007 * degree)).sqrt()
}

/// Balanced elevation less 1.5 in of unbalance, at most 6 in, in quarter inches.
pub fn design_elevation_inches(degree: f64, design_mph: f64) -> f64 {
    let balanced = 0.0007 * degree * design_mph * design_mph;
    let e = clamp(balanced - 1.5, 0.0, 6.0);
    (e * 4.0).round() / 4.0
}

/// AREMA: the longest of 62 Ea, 1.22 Ea V and 1.63 Eu V (ft).
pub fn spiral_length_ft(elevation_in: f64, unbalance_in: f64, mph: f64) -> f64 {
    (62.0 * elevation_in).max(1.22 * elevation_in * mph).max(1.63 * unbalance_in * mph)
}

/// Its class and use, rounded down to 5 mph like a timetable's.
pub fn track_max_mph(spec: &TrackSpec, passenger: bool) -> f64 {
    let v = class_max_mph(spec.fra_class, passenger).min(use_max_mph(spec.use_));
    (v / 5.0).floor() * 5.0
}

/// How the track lies at a distance along it: feet of offset and the cross-level (inches). Deterministic.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct TrackLie {
    pub vertical_ft: f64,
    pub lateral_ft: f64,
    pub cross_level_in: f64,
    /// a wheel is over a rail joint here (the clickety-clack)
    pub at_joint: bool,
}

pub fn lie_at(spec: &TrackSpec, distance_ft: f64, seed: u32) -> TrackLie {
    let mut lie = TrackLie::default();
    let worn = clamp(1.0 - spec.condition, 0.0, 1.0);
    let amplitude_in = surface_limit_inches(spec.fra_class) * 0.5 * (0.12 + 0.88 * worn);
    let x = distance_ft;
    let vertical = 0.65 * track_wave(x, 62.0, seed) + 0.35 * track_wave(x, 19.0, seed.wrapping_add(11));
    let lateral = 0.7 * track_wave(x, 78.0, seed.wrapping_add(23)) + 0.3 * track_wave(x, 26.0, seed.wrapping_add(37));
    let cross = track_wave(x, 55.0, seed.wrapping_add(51));
    lie.vertical_ft = amplitude_in * vertical / 12.0;
    lie.lateral_ft = 0.6 * amplitude_in * lateral / 12.0;
    lie.cross_level_in = 0.8 * amplitude_in * cross;
    if spec.joints == RailJoints::Jointed {
        // US jointed rail is laid staggered: each rail's joint is opposite the middle of the other's
        let half = JOINT_SPACING_FT * 0.5;
        let m = x.abs() % half;
        let d = m.min(half - m);
        lie.at_joint = d < 0.5;
        if d < 3.0 {
            let dip = (0.04 + 0.25 * worn) * 0.5 * (1.0 + (PI * d / 3.0).cos());
            lie.vertical_ft -= dip / 12.0;
            let left_rail = (x.abs() + 1.0) % JOINT_SPACING_FT < half + 1.0;
            lie.cross_level_in += (if left_rail { dip } else { -dip }) * 0.7;
        }
    }
    lie
}

/// Track loses condition with the tonnage over it, faster on light rail, wood ties and poor ballast.
pub fn wear(spec: &TrackSpec, gross_tons: f64) -> f64 {
    let mut rate = 0.010;
    let rail = 136.0 / spec.rail_lb.max(60) as f64;
    rate *= rail * rail;
    if spec.joints == RailJoints::Jointed {
        rate *= 1.5;
    }
    if spec.ties == TieKind::Wood {
        rate *= if spec.weathered_ties { 1.8 } else { 1.3 };
    }
    match spec.ballast {
        BallastKind::Slag => rate *= 1.1,
        BallastKind::Cinders => rate *= 1.6,
        BallastKind::Dirt => rate *= 2.2,
        _ => {}
    }
    clamp(spec.condition - rate * gross_tons / 1.0e6, 0.0, 1.0)
}

#[derive(Clone, Debug)]
pub struct TrackPreset {
    /// console and save name
    pub id: &'static str,
    /// shown in the route editor
    pub name: &'static str,
    pub spec: TrackSpec,
}

#[allow(clippy::too_many_arguments)]
fn make(lb: i32, j: RailJoints, t: TieKind, old: bool, b: BallastKind, g: GaugeKind, cls: i32, u: TrackUse, cond: f64, p: Power) -> TrackSpec {
    TrackSpec { rail_lb: lb, joints: j, ties: t, weathered_ties: old, ballast: b, gauge: g, fra_class: cls, use_: u, condition: cond, power: p }
}

/// Ready-made kinds, like the Trainz track list but real American track.
pub fn track_presets() -> &'static [TrackPreset] {
    use BallastKind as B;
    use GaugeKind as G;
    use RailJoints as J;
    use TieKind as T;
    use TrackUse as U;
    static PRESETS: std::sync::OnceLock<Vec<TrackPreset>> = std::sync::OnceLock::new();
    PRESETS.get_or_init(|| {
        let n = Power::None;
        vec![
            TrackPreset { id: "modern-main", name: "Modern main line", spec: make(136, J::Welded, T::Concrete, false, B::Granite, G::Standard, 4, U::Main, 0.85, n) },
            TrackPreset { id: "heavy-main", name: "Heavy-haul main", spec: make(141, J::Welded, T::Concrete, false, B::TrapRock, G::Standard, 4, U::Main, 0.9, n) },
            TrackPreset { id: "fast-passenger", name: "Fast passenger main", spec: make(136, J::Welded, T::Concrete, false, B::Granite, G::Standard, 6, U::Main, 0.95, n) },
            TrackPreset { id: "wood-main", name: "Main on wood ties", spec: make(136, J::Welded, T::Wood, false, B::Granite, G::Standard, 4, U::Main, 0.8, n) },
            TrackPreset { id: "1950s-main", name: "1950s main line", spec: make(132, J::Jointed, T::Wood, false, B::Slag, G::Standard, 4, U::Main, 0.75, n) },
            TrackPreset { id: "1900s-main", name: "1900s main line", spec: make(90, J::Jointed, T::Wood, false, B::Cinders, G::Standard, 3, U::Main, 0.7, n) },
            TrackPreset { id: "siding", name: "Passing siding", spec: make(115, J::Welded, T::Wood, false, B::Granite, G::Standard, 2, U::Siding, 0.7, n) },
            TrackPreset { id: "branch", name: "Branch line", spec: make(115, J::Jointed, T::Wood, true, B::Slag, G::Standard, 2, U::Branch, 0.55, n) },
            TrackPreset { id: "weedy-branch", name: "Weedy branch", spec: make(90, J::Jointed, T::Wood, true, B::Dirt, G::Standard, 1, U::Branch, 0.35, n) },
            TrackPreset { id: "yard", name: "Yard track", spec: make(112, J::Jointed, T::Wood, true, B::Cinders, G::Standard, 1, U::Yard, 0.5, n) },
            TrackPreset { id: "industry", name: "Industry spur", spec: make(100, J::Jointed, T::Wood, true, B::Dirt, G::Standard, 1, U::Industry, 0.45, n) },
            TrackPreset { id: "street", name: "Street running", spec: make(115, J::Welded, T::Concrete, false, B::Paved, G::Standard, 2, U::Street, 0.8, n) },
            TrackPreset { id: "narrow-gauge", name: "3 ft narrow gauge", spec: make(70, J::Jointed, T::Wood, true, B::Cinders, G::Narrow3ft, 2, U::Main, 0.55, n) },
            TrackPreset { id: "dual-gauge", name: "Dual gauge", spec: make(90, J::Jointed, T::Wood, false, B::Cinders, G::Dual, 2, U::Main, 0.6, n) },
            TrackPreset { id: "electric-main", name: "Electrified main", spec: make(136, J::Welded, T::Concrete, false, B::Granite, G::Standard, 6, U::Main, 0.95, Power::Catenary) },
            TrackPreset { id: "third-rail", name: "Third-rail commuter", spec: make(115, J::Welded, T::Wood, false, B::Granite, G::Standard, 4, U::Main, 0.8, Power::ThirdRail) },
        ]
    })
}

pub fn find_preset(id: &str) -> Option<&'static TrackPreset> {
    track_presets().iter().find(|p| p.id == id)
}

/// A one-line description: "136 lb welded, concrete ties, granite, Class 4 main, 85% condition".
pub fn describe(s: &TrackSpec) -> String {
    const TIES: [&str; 3] = ["wood", "concrete", "steel"];
    const BALLAST: [&str; 6] = ["granite", "trap rock", "slag", "cinders", "dirt", "paved"];
    const USES: [&str; 6] = ["main", "siding", "yard", "industry", "branch", "street"];
    const POWER: [&str; 3] = ["", ", overhead wire", ", third rail"];
    let gauge = match s.gauge {
        GaugeKind::Narrow3ft => ", 3 ft gauge",
        GaugeKind::Dual => ", dual gauge",
        GaugeKind::Standard => "",
    };
    let cls = if s.fra_class == 0 { "excepted".to_string() } else { format!("Class {}", s.fra_class) };
    format!(
        "{} lb {}, {}{} ties, {}, {} {}{}{}, {:.0}% condition",
        rail_for(s.rail_lb).lb,
        if s.joints == RailJoints::Welded { "welded" } else { "jointed" },
        if s.weathered_ties { "old " } else { "" },
        TIES[s.ties as usize],
        BALLAST[s.ballast as usize],
        cls,
        USES[s.use_ as usize],
        gauge,
        POWER[s.power as usize],
        s.condition * 100.0
    )
}
