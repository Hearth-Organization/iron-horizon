//! Towns and industry (Economy.h/.cpp; Dec 6, the owner: "that system needs to be like city skylines and transport
//! freedom"; both: towns grow by themselves around good rail service and freight, like Transport Fever, and the player
//! lays roads and zones land, like Cities: Skylines; industry chains come in with the towns).
//!
//! Units are American: short tons, miles, dollars. Distances inside the world are metres (the map's), turned into miles
//! for fares. Economy time runs in days, faster than the trains' clock (World::seconds_per_day, Transport Fever-like: a
//! year in about 15 minutes by default) so towns visibly grow while you drive.
//!
//! Design note: hearth-workspace iron-horizon/notes/cities-industry/README.md

use crate::math::{clamp, clampi};

const PI: f64 = 3.14159265358979323846;
/// 400 ft between streets
const BLOCK: f64 = 120.0;
/// the railroad's land each side of the station track to Front Street
const CORRIDOR: f64 = 40.0;
const LOT_W: f64 = 15.0;
const LOT_D: f64 = 30.0;

/// how an hour's flow shows in the rolling shares
fn blend(hours: f64, window: f64) -> f64 {
    1.0f64.min(hours / window)
}

fn hash(a: u32, b: u32) -> u32 {
    let mut h = a.wrapping_mul(0x9E3779B1) ^ (b.wrapping_add(0x7F4A7C15).wrapping_add(a << 6).wrapping_add(a >> 2));
    h ^= h >> 16;
    h = h.wrapping_mul(0x85EBCA6B);
    h ^= h >> 13;
    h = h.wrapping_mul(0xC2B2AE35);
    h ^= h >> 16;
    h
}
fn unit(h: u32) -> f64 {
    (h & 0xFFFFFF) as f64 / 0x1000000 as f64
}
fn dist(ax: f64, ay: f64, bx: f64, by: f64) -> f64 {
    (ax - bx).hypot(ay - by)
}

// ------------------------------------------------------------------------------------------------------------- cargo
#[repr(u8)]
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Cargo {
    Passengers,
    Mail,
    Grain,
    Livestock,
    Food,
    Logs,
    Lumber,
    Coal,
    IronOre,
    Steel,
    Oil,
    Fuel,
    Stone,
    Concrete,
    Goods,
    Machinery,
    /// none
    Count,
}
pub const CARGO_COUNT: usize = Cargo::Count as usize;

impl Cargo {
    pub const ALL: [Cargo; CARGO_COUNT] = [
        Cargo::Passengers,
        Cargo::Mail,
        Cargo::Grain,
        Cargo::Livestock,
        Cargo::Food,
        Cargo::Logs,
        Cargo::Lumber,
        Cargo::Coal,
        Cargo::IronOre,
        Cargo::Steel,
        Cargo::Oil,
        Cargo::Fuel,
        Cargo::Stone,
        Cargo::Concrete,
        Cargo::Goods,
        Cargo::Machinery,
    ];
    /// The cargo with this number (Sim::Cargo's int), Count if none.
    pub fn from_i32(i: i32) -> Cargo {
        if i >= 0 && (i as usize) < CARGO_COUNT {
            Self::ALL[i as usize]
        } else {
            Cargo::Count
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct CargoInfo {
    pub name: &'static str,
    /// $ a ton (a rider, for passengers; a sack-ton, for mail) carried a mile, when on time
    pub per_ton_mile: f64,
    /// real hours on the way before a load starts paying less
    pub fresh_hours: f64,
    /// the kind of car that carries it: "hopper", "boxcar", "flatcar", "tank", "stock", ...
    pub car: &'static str,
}

const fn ci(name: &'static str, per_ton_mile: f64, fresh_hours: f64, car: &'static str) -> CargoInfo {
    CargoInfo { name, per_ton_mile, fresh_hours, car }
}

// pay a ton-mile (a rider-mile) on time; real hours before it pays less; the car it rides in
const CARGO_TABLE: [CargoInfo; CARGO_COUNT] = [
    ci("Passengers", 0.25, 1.5, "coach"),
    ci("Mail", 0.90, 2.0, "baggage"),
    ci("Grain", 0.06, 24.0, "covered hopper"),
    ci("Livestock", 0.14, 4.0, "stock car"),
    ci("Food", 0.16, 6.0, "reefer"),
    ci("Logs", 0.05, 24.0, "log car"),
    ci("Lumber", 0.08, 24.0, "flatcar"),
    ci("Coal", 0.04, 48.0, "hopper"),
    ci("Iron ore", 0.045, 48.0, "ore car"),
    ci("Steel", 0.10, 24.0, "gondola"),
    ci("Crude oil", 0.07, 24.0, "tank car"),
    ci("Fuel", 0.11, 12.0, "tank car"),
    ci("Stone", 0.04, 48.0, "hopper"),
    ci("Concrete", 0.09, 8.0, "flatcar"),
    ci("Goods", 0.20, 8.0, "boxcar"),
    ci("Machinery", 0.25, 12.0, "flatcar"),
];

pub fn cargo_info(c: Cargo) -> &'static CargoInfo {
    &CARGO_TABLE[c as usize]
}

/// The kind of car a roster id is ("ih_chop54_2" a covered hopper, "ih_cbeam_gps" a centerbeam, ...; "" unknown).
pub fn car_kind_of_id(id: &str) -> &'static str {
    const TABLE: [(&str, &str); 16] = [
        ("ih_chop", "covered hopper"),
        ("ih_ohop", "hopper"),
        ("ih_hop", "covered hopper"), // ih_hop3 is a covered grain hopper
        ("ih_box", "boxcar"),
        ("ih_cbeam", "centerbeam"),
        ("ih_flat", "flatcar"),
        ("ih_gon", "gondola"),
        ("ih_tank", "tank car"),
        ("ih_reefer", "reefer"),
        ("ih_pas", "coach"),
        ("ih_coach", "coach"),
        ("ih_bilevel", "coach"),
        ("ih_emu", "coach"),
        ("ih_well", "well car"),
        ("ih_rack", "autorack"),
        ("ih_stock", "stock car"),
    ];
    TABLE.iter().find(|(prefix, _)| id.starts_with(prefix)).map_or("", |(_, kind)| kind)
}

/// Whether a kind of car can carry a cargo (logs ride flatcars and gondolas, there being no log cars yet, ...).
pub fn carries(kind: &str, c: Cargo) -> bool {
    if kind.is_empty() || c == Cargo::Count {
        return false;
    }
    if kind == cargo_info(c).car {
        return true;
    }
    match c {
        Cargo::Livestock => kind == "boxcar",
        Cargo::Food => kind == "boxcar",
        Cargo::Logs => kind == "flatcar" || kind == "gondola",
        Cargo::Lumber => kind == "centerbeam" || kind == "boxcar",
        Cargo::Coal | Cargo::IronOre | Cargo::Stone => kind == "hopper" || kind == "gondola",
        Cargo::Steel => kind == "flatcar",
        Cargo::Concrete => kind == "covered hopper",
        Cargo::Goods => kind == "well car" || kind == "autorack",
        Cargo::Machinery => kind == "well car",
        _ => false,
    }
}

/// What a car of this kind starting out loaded carries (Cargo::Count: nothing).
pub fn default_cargo(kind: &str) -> Cargo {
    match kind {
        "hopper" => Cargo::Stone,
        "covered hopper" => Cargo::Grain,
        "boxcar" | "well car" | "autorack" => Cargo::Goods,
        "tank car" => Cargo::Fuel,
        "gondola" => Cargo::Steel,
        "flatcar" | "centerbeam" => Cargo::Lumber,
        "reefer" => Cargo::Food,
        _ => Cargo::Count,
    }
}

// ---------------------------------------------------------------------------------------------------------- industry
#[repr(u8)]
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum IndustryKind {
    Farm,
    FoodPlant,
    LoggingCamp,
    Sawmill,
    CoalMine,
    IronMine,
    SteelMill,
    OilField,
    Refinery,
    Quarry,
    ConcretePlant,
    Factory,
    PowerPlant,
}
pub const INDUSTRY_KIND_COUNT: usize = 13;

/// Cargo::Count: none
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Flow {
    pub cargo: Cargo,
    pub share: f64,
}
const NONE: Flow = Flow { cargo: Cargo::Count, share: 0.0 };
const fn fl(cargo: Cargo, share: f64) -> Flow {
    Flow { cargo, share }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct IndustryInfo {
    pub name: &'static str,
    /// tons of each input used per ton of work
    pub inputs: [Flow; 2],
    /// tons of each output made per ton of work
    pub outputs: [Flow; 2],
    /// work a level-1 plant does in a real hour with everything it needs
    pub tons_per_hour: f64,
    /// workers a level-1 plant employs
    pub jobs: i32,
    /// how much it lowers land value around it (0..1)
    pub smoke: f64,
}

const fn ii(name: &'static str, inputs: [Flow; 2], outputs: [Flow; 2], tons_per_hour: f64, jobs: i32, smoke: f64) -> IndustryInfo {
    IndustryInfo { name, inputs, outputs, tons_per_hour, jobs, smoke }
}

const INDUSTRY_TABLE: [IndustryInfo; INDUSTRY_KIND_COUNT] = {
    use Cargo as C;
    [
        ii("Farm", [NONE, NONE], [fl(C::Grain, 0.7), fl(C::Livestock, 0.3)], 300.0, 12, 0.05),
        ii("Food plant", [fl(C::Grain, 0.7), fl(C::Livestock, 0.3)], [fl(C::Food, 0.8), NONE], 300.0, 60, 0.2),
        ii("Logging camp", [NONE, NONE], [fl(C::Logs, 1.0), NONE], 400.0, 20, 0.1),
        ii("Sawmill", [fl(C::Logs, 1.0), NONE], [fl(C::Lumber, 0.6), NONE], 400.0, 40, 0.25),
        ii("Coal mine", [NONE, NONE], [fl(C::Coal, 1.0), NONE], 1200.0, 80, 0.35),
        ii("Iron mine", [NONE, NONE], [fl(C::IronOre, 1.0), NONE], 1000.0, 60, 0.35),
        ii("Steel mill", [fl(C::Coal, 0.5), fl(C::IronOre, 0.5)], [fl(C::Steel, 0.6), NONE], 1000.0, 300, 0.8),
        ii("Oil field", [NONE, NONE], [fl(C::Oil, 1.0), NONE], 800.0, 15, 0.2),
        ii("Refinery", [fl(C::Oil, 1.0), NONE], [fl(C::Fuel, 0.85), NONE], 800.0, 120, 0.7),
        ii("Quarry", [NONE, NONE], [fl(C::Stone, 1.0), NONE], 1000.0, 25, 0.35),
        ii("Concrete plant", [fl(C::Stone, 1.0), NONE], [fl(C::Concrete, 1.2), NONE], 300.0, 20, 0.25),
        ii("Factory", [fl(C::Steel, 0.5), fl(C::Lumber, 0.5)], [fl(C::Goods, 0.8), fl(C::Machinery, 0.2)], 300.0, 200, 0.4),
        ii("Power plant", [fl(C::Coal, 1.0), NONE], [NONE, NONE], 1000.0, 60, 0.7),
    ]
};

pub fn industry_info(k: IndustryKind) -> &'static IndustryInfo {
    &INDUSTRY_TABLE[k as usize]
}

#[derive(Clone, Debug, PartialEq)]
pub struct Plant {
    pub kind: IndustryKind,
    pub name: String,
    /// map metres
    pub x: f64,
    pub y: f64,
    /// its siding's station (World::stations)
    pub station: i32,
    /// 1..5: more work, more jobs
    pub level: i32,
    /// tons on hand (inputs waiting, outputs to ship)
    pub stock: [f64; CARGO_COUNT],
    /// rolling share of what it makes that gets carried away (0..1)
    pub shipped: f64,
    /// tons collected since the last tick
    pub taken: f64,
    /// rolling share of the inputs it needed that it had (0..1)
    pub supplied: f64,
    /// rolling machinery delivered an hour (farms, mines and camps grow with it)
    pub machinery: f64,
    /// -1..1 builds up; at 1 it levels up, at -1 down
    pub growth: f64,
}

impl Plant {
    /// tons each pile holds (six hours' work)
    pub fn capacity(&self) -> f64 {
        industry_info(self.kind).tons_per_hour * self.level as f64 * 6.0
    }
}

// ------------------------------------------------------------------------------------------------------------- towns
#[repr(u8)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash)]
pub enum Zone {
    #[default]
    None,
    Residential,
    Commercial,
    Industrial,
    Office,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Road {
    /// map metres
    pub points: Vec<[f64; 2]>,
    /// 30 ft street; 15 m avenue
    pub width: f64,
    /// laid by the player (false: the town laid it)
    pub built: bool,
    pub town: i32,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Lot {
    pub town: i32,
    pub road: i32,
    pub zone: Zone,
    /// the lot's middle and the way its front faces (radians, to the road)
    pub x: f64,
    pub y: f64,
    pub angle: f64,
    /// 50 ft by 100 ft
    pub width: f64,
    pub depth: f64,
    /// 0 empty; 1..5 the building's size
    pub level: i32,
    /// which design of building (stable per lot)
    pub style: i32,
    /// 0..1
    pub land_value: f64,
    /// builds towards the next level (0..1); negative: decline
    pub grow: f64,
    pub player_zoned: bool,
    /// the game found track, water or a cliff there: never built on
    pub blocked: bool,
    /// the town grid's block it belongs to (player lots: 0, 0)
    pub bi: i32,
    pub bj: i32,
}

impl Default for Lot {
    fn default() -> Self {
        Self {
            town: -1,
            road: -1,
            zone: Zone::None,
            x: 0.0,
            y: 0.0,
            angle: 0.0,
            width: 15.0,
            depth: 30.0,
            level: 0,
            style: 0,
            land_value: 0.0,
            grow: 0.0,
            player_zoned: false,
            blocked: false,
            bi: 0,
            bj: 0,
        }
    }
}

impl Lot {
    pub fn residents(&self) -> i32 {
        const R: [i32; 6] = [0, 4, 9, 22, 60, 160]; // cottage .. apartments
        const C: [i32; 6] = [0, 0, 0, 6, 14, 30]; // flats over the bigger stores
        match self.zone {
            Zone::Residential => R[self.level as usize],
            Zone::Commercial => C[self.level as usize],
            _ => 0,
        }
    }
    pub fn jobs(&self) -> i32 {
        const C: [i32; 6] = [0, 4, 10, 25, 60, 120];
        const I: [i32; 6] = [0, 10, 25, 50, 90, 150];
        const O: [i32; 6] = [0, 10, 30, 80, 200, 500];
        match self.zone {
            Zone::Commercial => C[self.level as usize],
            Zone::Industrial => I[self.level as usize],
            Zone::Office => O[self.level as usize],
            _ => 0,
        }
    }
}

/// what a town's people use (tons a real hour per 1000 residents; builders: tons a level built)
#[repr(u8)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Need {
    Food,
    Goods,
    Fuel,
    Lumber,
    Concrete,
}
pub const NEED_COUNT: usize = 5;

pub fn need_cargo(n: usize) -> Cargo {
    const TABLE: [Cargo; NEED_COUNT] = [Cargo::Food, Cargo::Goods, Cargo::Fuel, Cargo::Lumber, Cargo::Concrete];
    TABLE[n]
}

/// tons a real hour per 1000 residents (food, goods, fuel); builders' lumber and concrete are used per level built
const NEED_PER_HOUR: [f64; NEED_COUNT] = [10.0, 6.0, 8.0, 0.0, 0.0];
const LUMBER_PER_LEVEL: f64 = 25.0;
const CONCRETE_PER_LEVEL: f64 = 40.0;
/// what towns get by road without a train (trucks): a share of each need met anyway
const BY_ROAD: f64 = 0.3;

#[derive(Clone, Debug, PartialEq)]
pub struct Town {
    pub name: String,
    /// the station's place, the middle of town
    pub x: f64,
    pub y: f64,
    pub station: i32,
    /// the way main street runs
    pub angle: f64,
    /// tons in the shops' and builders' yards
    pub stock: [f64; NEED_COUNT],
    /// rolling share of each need met (0..1)
    pub satisfied: [f64; NEED_COUNT],
    /// by Zone (None unused): -1..1, the Cities: Skylines bars
    pub demand: [f64; 5],
    /// rolling trains stopping an hour (real time) at its station
    pub service: f64,
    pub population: i32,
    pub jobs: i32,
    pub workers: i32,
    /// how far its grid reaches (blocks)
    pub ring: i32,
    /// when it last laid a ring of streets (economy days)
    pub ring_day: f64,
    /// how many blocks it may reach back from the track on its left (+v) and right
    pub left: i32,
    pub right: i32,
    /// and how many each way along it (a mountainside town is a shelf along the line)
    pub along: i32,
}

impl Default for Town {
    fn default() -> Self {
        Self {
            name: String::new(),
            x: 0.0,
            y: 0.0,
            station: -1,
            angle: 0.0,
            stock: [0.0; NEED_COUNT],
            satisfied: [0.0; NEED_COUNT],
            demand: [0.0; 5],
            service: 0.0,
            population: 0,
            jobs: 0,
            workers: 0,
            ring: 1,
            ring_day: -1e9,
            left: 9,
            right: 9,
            along: 9,
        }
    }
}

impl Town {
    /// 0..1: how good its train service is (a train every 20 minutes is full)
    pub fn served(&self) -> f64 {
        1.0f64.min(self.service / 3.0)
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct Station {
    pub name: String,
    pub x: f64,
    pub y: f64,
    pub town: i32,
    /// trains that stopped since the last day ticked (the game counts them)
    pub stops_today: f64,
    /// cargo (riders) ready to go, all destinations
    pub waiting: [f64; CARGO_COUNT],
    /// riders waiting for each other station
    pub riders_to: Vec<f64>,
}

// ------------------------------------------------------------------------------------------------------------- world
#[derive(Clone, Debug, PartialEq)]
pub struct World {
    pub stations: Vec<Station>,
    pub towns: Vec<Town>,
    pub plants: Vec<Plant>,
    pub roads: Vec<Road>,
    pub lots: Vec<Lot>,
    /// [a][b]: a train runs between stations a and b (the game fills it)
    pub linked: Vec<Vec<u8>>,
    /// economy days since the start
    pub day: f64,
    /// the company's earnings ($)
    pub money: f64,
    /// real seconds an economy day takes (2.5: a year in about 15 minutes)
    pub seconds_per_day: f64,
    pub seed: u32,
    /// counts lot changes (the game redraws buildings when it moves)
    pub changed: i32,
    /// part of a day not ticked yet
    pub carry: f64,
}

impl Default for World {
    fn default() -> Self {
        Self {
            stations: vec![],
            towns: vec![],
            plants: vec![],
            roads: vec![],
            lots: vec![],
            linked: vec![],
            day: 0.0,
            money: 0.0,
            seconds_per_day: 2.5,
            seed: 1,
            changed: 0,
            carry: 0.0,
        }
    }
}

pub fn miles(metres: f64) -> f64 {
    metres / 1609.344
}

// ------------------------------------------------------------------------------------------------------------- build
pub fn add_station(w: &mut World, name: &str, x: f64, y: f64) -> i32 {
    w.stations.push(Station {
        name: name.to_string(),
        x,
        y,
        town: -1,
        stops_today: 0.0,
        waiting: [0.0; CARGO_COUNT],
        riders_to: vec![],
    });
    let n = w.stations.len();
    for t in &mut w.stations {
        t.riders_to.resize(n, 0.0);
    }
    w.linked.resize(n, vec![]);
    for row in &mut w.linked {
        row.resize(n, 0);
    }
    n as i32 - 1
}

/// a town's grid frame: u along the track (Town::angle), v across it
fn to_map(tx: f64, ty: f64, angle: f64, u: f64, v: f64) -> (f64, f64) {
    let c = angle.cos();
    let s = angle.sin();
    (tx + u * c - v * s, ty + u * s + v * c)
}

/// the v of the street line j (0: Front Street) on a side (+1 / -1)
fn street_v(j: i32, side: i32) -> f64 {
    side as f64 * (CORRIDOR + j as f64 * BLOCK)
}

fn has_block(w: &World, town: i32, bi: i32, bj: i32) -> bool {
    w.lots.iter().any(|l| l.town == town && l.road < 0 && l.bi == bi && l.bj == bj)
}

fn start_zone(bi: i32, bj: i32, ring: i32, h: f64) -> Zone {
    let aj = bj.abs();
    if aj == 1 && (bi == 0 || (bi.abs() == 1 && ring >= 2)) {
        return Zone::Commercial; // main street, by the depot
    }
    if aj == 1 && bi.abs() >= ring && ring >= 2 && h < 0.5 {
        return Zone::Industrial; // a works by the track
    }
    if aj == 2 && bi.abs() == 0 && ring >= 3 {
        return Zone::Commercial;
    }
    if h < 0.06 && aj >= 2 {
        return Zone::Commercial; // a corner store here and there
    }
    Zone::Residential
}

/// the block (bi, bj): bi along the track (its u from bi*BLOCK to (bi+1)*BLOCK, centred), bj = +-1, +-2 ... across.
/// Lots face the streets on its two long sides; the streets around it are added once.
fn lay_block(w: &mut World, ti: i32, bi: i32, bj: i32, zone: bool) {
    let t = &w.towns[ti as usize];
    let (tx, ty, tangle, tring) = (t.x, t.y, t.angle, t.ring);
    let side = if bj > 0 { 1 } else { -1 };
    let aj = bj.abs();
    let u0 = (bi as f64 - 0.5) * BLOCK;
    let u1 = (bi as f64 + 0.5) * BLOCK;
    let vin = street_v(aj - 1, side);
    let vout = street_v(aj, side);
    // its streets: the two along the track (inner, outer) and the two across (left, right); dedupe by their ends
    let street = |w: &mut World, ua: f64, va: f64, ub: f64, vb: f64, width: f64| {
        let (ax, ay) = to_map(tx, ty, tangle, ua, va);
        let (bx, by) = to_map(tx, ty, tangle, ub, vb);
        for r in &w.roads {
            if r.town == ti
                && r.points.len() == 2
                && ((dist(r.points[0][0], r.points[0][1], ax, ay) < 1.0 && dist(r.points[1][0], r.points[1][1], bx, by) < 1.0)
                    || (dist(r.points[0][0], r.points[0][1], bx, by) < 1.0
                        && dist(r.points[1][0], r.points[1][1], ax, ay) < 1.0))
            {
                return;
            }
        }
        w.roads.push(Road { points: vec![[ax, ay], [bx, by]], width, built: false, town: ti });
    };
    street(w, u0, vin, u1, vin, if aj == 1 { 15.0 } else { 9.0 }); // Front Street is an avenue
    street(w, u0, vout, u1, vout, 9.0);
    street(w, u0, vin, u0, vout, if bi == 0 || bi == 1 { 15.0 } else { 9.0 }); // Main Street crosses at the depot
    street(w, u1, vin, u1, vout, if bi == 0 || bi == -1 { 15.0 } else { 9.0 });
    if !zone {
        return;
    }
    // lots: a row facing the inner street and a row facing the outer, 7 a side, 100 ft deep
    // set back from each street by half its width (Front Street and Main Street are avenues: 50 ft, not 30)
    let half_of = |avenue: bool| if avenue { 7.5 } else { 4.5 };
    let (left_half, right_half) = (half_of(bi == 0 || bi == 1), half_of(bi == 0 || bi == -1));
    let n = 7;
    let span = BLOCK - left_half - right_half;
    let sidef = side as f64;
    for row in 0..2 {
        let half = if row == 0 { half_of(aj == 1) } else { half_of(false) };
        let v = if row == 0 { vin + sidef * (half + LOT_D / 2.0) } else { vout - sidef * (half + LOT_D / 2.0) };
        let face = if row == 0 { -sidef } else { sidef }; // which way across the front looks (to its street)
        for k in 0..n {
            let u = u0 + left_half + span * (k as f64 + 0.5) / n as f64;
            let (x, y) = to_map(tx, ty, tangle, u, v);
            // where another town's lots already stand (towns grown into each other), none here
            if w.lots.iter().any(|o| o.town != ti && (o.x - x).abs() < 14.0 && (o.y - y).abs() < 14.0) {
                continue;
            }
            let h = hash(w.seed, (w.lots.len() as u32).wrapping_mul(2654435761).wrapping_add(ti as u32));
            w.lots.push(Lot {
                town: ti,
                bi,
                bj,
                x,
                y,
                angle: tangle + if face > 0.0 { PI / 2.0 } else { -PI / 2.0 },
                width: span / n as f64,
                depth: LOT_D,
                style: (h % 997) as i32,
                zone: start_zone(bi, bj, tring, unit(hash(h, 7))),
                ..Lot::default()
            });
        }
    }
}

fn lay_ring(w: &mut World, ti: i32) {
    let t = &w.towns[ti as usize];
    let (ring, left, right, along) = (t.ring, t.left, t.right, t.along);
    for bj in 1..=ring {
        for side in [1, -1] {
            if bj > (if side > 0 { left } else { right }) {
                continue; // no further back than its site allows
            }
            for bi in -ring..=ring {
                if bi.abs() <= along && bi.abs().max(bj) <= ring && !has_block(w, ti, bi, side * bj) {
                    lay_block(w, ti, bi, side * bj, true);
                }
            }
        }
    }
}

/// Lays a town's starting grid around its station: main street along `angle` through the station, cross streets a
/// block (400 ft) apart, lots both sides, zoned (shops along main street near the station, homes beyond, works by the
/// track at the ends), built up to a size from 1 (hamlet) to 5 (city). (The C++'s defaults for left, right, along: 9.)
#[allow(clippy::too_many_arguments)]
pub fn seed_town(w: &mut World, name: &str, station: i32, angle: f64, size: i32, left: i32, right: i32, along: i32) -> i32 {
    let size = clampi(size, 1, 5);
    let mut t = Town { name: name.to_string(), station, ..Town::default() };
    if station >= 0 && (station as usize) < w.stations.len() {
        t.x = w.stations[station as usize].x;
        t.y = w.stations[station as usize].y;
        w.stations[station as usize].town = w.towns.len() as i32;
    }
    t.angle = angle;
    t.ring = size;
    t.left = left;
    t.right = right;
    t.along = along;
    t.satisfied = [BY_ROAD; NEED_COUNT];
    w.towns.push(t);
    let ti = w.towns.len() as i32 - 1;
    lay_ring(w, ti);
    // built up: the nearer the depot, the bigger and the fuller
    let seed = w.seed;
    for l in &mut w.lots {
        if l.town != ti {
            continue;
        }
        let far = l.bi.abs().max(l.bj.abs() - 1);
        let h = unit(hash(seed ^ 0xA5A5, (l.style as u32).wrapping_mul(31).wrapping_add(far as u32)));
        if h < 0.92 - 0.1 * far as f64 {
            l.level = clampi(size - far - if h > 0.5 { 1 } else { 0 }, 1, 3);
        }
    }
    w.changed += 1;
    ti
}

pub fn add_plant(w: &mut World, kind: IndustryKind, name: &str, x: f64, y: f64, station: i32, level: i32) -> i32 {
    w.plants.push(Plant {
        kind,
        name: name.to_string(),
        x,
        y,
        station,
        level: clampi(level, 1, 5),
        stock: [0.0; CARGO_COUNT],
        shipped: 0.5,
        taken: 0.0,
        supplied: 0.0,
        machinery: 0.0,
        growth: 0.0,
    });
    w.plants.len() as i32 - 1
}

/// The player's road: lots are laid along both sides, unzoned (paint them with zone_area). The town it joins is the
/// nearest within a mile. Returns the road's index. (The C++'s default width: 9 m.)
pub fn add_road(w: &mut World, points: &[[f64; 2]], width: f64) -> i32 {
    if points.len() < 2 {
        return -1;
    }
    let mut r = Road { points: points.to_vec(), width, built: true, town: -1 };
    // the town it joins: the nearest within a mile of its middle
    let mid = points[points.len() / 2];
    let mut best = 1609.0;
    for (i, t) in w.towns.iter().enumerate() {
        let d = dist(t.x, t.y, mid[0], mid[1]);
        if d < best {
            best = d;
            r.town = i as i32;
        }
    }
    let town = r.town;
    w.roads.push(r);
    let ri = w.roads.len() as i32 - 1;
    // lots along both sides, every 50 ft, where they don't overlap a lot already there
    for k in 0..points.len() - 1 {
        let (ax, ay, bx, by) = (points[k][0], points[k][1], points[k + 1][0], points[k + 1][1]);
        let len = dist(ax, ay, bx, by);
        if len < 1.0 {
            continue;
        }
        let dx = (bx - ax) / len;
        let dy = (by - ay) / len;
        let n = (len / LOT_W) as i32;
        for i in 0..n {
            let s = (i as f64 + 0.5) * len / n as f64;
            for side in [1.0, -1.0] {
                let off = width / 2.0 + LOT_D / 2.0;
                let x = ax + dx * s - dy * off * side;
                let y = ay + dy * s + dx * off * side;
                if w.lots.iter().any(|o| dist(o.x, o.y, x, y) < 13.0) {
                    continue;
                }
                let style = (hash(w.seed, (w.lots.len() as u32).wrapping_mul(977)) % 997) as i32;
                w.lots.push(Lot {
                    town,
                    road: ri,
                    x,
                    y,
                    angle: (-dx * side).atan2(dy * side), // its front looks back across to the road
                    width: len / n as f64,
                    depth: LOT_D,
                    style,
                    ..Lot::default()
                });
            }
        }
    }
    w.changed += 1;
    ri
}

/// Paints a zone over the lots whose middles fall in a circle (Zone::None unzones; built lots of another zone are
/// cleared). Returns how many lots changed.
pub fn zone_area(w: &mut World, x: f64, y: f64, radius: f64, zone: Zone) -> i32 {
    let mut n = 0;
    for l in &mut w.lots {
        if l.blocked || dist(l.x, l.y, x, y) > radius || l.zone == zone {
            continue;
        }
        if l.level > 0 && l.zone != zone {
            l.level = 0; // a different zone clears what stood there
        }
        l.zone = zone;
        l.player_zoned = true;
        l.grow = 0.0;
        n += 1;
    }
    if n > 0 {
        w.changed += 1;
    }
    n
}

/// Clears the buildings (and with roads, the road and its lots) in a circle.
pub fn bulldoze(w: &mut World, x: f64, y: f64, radius: f64, roads: bool) -> i32 {
    let mut n = 0;
    for l in &mut w.lots {
        if l.level > 0 && dist(l.x, l.y, x, y) <= radius {
            l.level = 0;
            l.grow = 0.0;
            n += 1;
        }
    }
    if roads {
        for ri in 0..w.roads.len() {
            let r = &mut w.roads[ri];
            let hit = r.points.iter().any(|p| dist(p[0], p[1], x, y) <= radius);
            if !hit || r.points.is_empty() {
                continue;
            }
            r.points.clear(); // kept as an empty slot so road indexes stay put
            for l in &mut w.lots {
                if l.road == ri as i32 {
                    l.zone = Zone::None;
                    l.level = 0;
                    l.blocked = true;
                }
            }
            n += 1;
        }
    }
    if n > 0 {
        w.changed += 1;
    }
    n
}

pub fn land_value_at(w: &World, x: f64, y: f64, town: i32) -> f64 {
    let mut v = 0.12;
    if town >= 0 && (town as usize) < w.towns.len() {
        let t = &w.towns[town as usize];
        let d = dist(t.x, t.y, x, y);
        let walk = clamp(1.0 - (d - 400.0) / 1200.0, 0.0, 1.0); // a quarter mile: all; a mile: none
        let served = t.served();
        let mut goods = 0.0;
        for n in 0..3 {
            goods += t.satisfied[n];
        }
        goods /= 3.0;
        let reach = BLOCK.max((t.ring as f64 + 0.5) * BLOCK);
        let centre = clamp(1.0 - d / reach, 0.0, 1.0);
        v += 0.30 * walk * (0.25 + 0.75 * served) + 0.28 * goods + 0.18 * centre;
        // riders can get to jobs in the towns its trains link it to
        if t.station >= 0 {
            let mut linked = 0;
            for s in 0..w.stations.len() {
                if w.linked[t.station as usize][s] != 0 && w.stations[s].town >= 0 {
                    linked += 1;
                }
            }
            v += 0.12 * 1.0f64.min(linked as f64 / 3.0) * served;
        }
    }
    let mut smoke = 0.0;
    for p in &w.plants {
        let d = dist(p.x, p.y, x, y);
        if d < 1000.0 {
            smoke += industry_info(p.kind).smoke * (1.0 - d / 1000.0) * (0.6 + 0.1 * p.level as f64);
        }
    }
    clamp(v - 0.45 * smoke, 0.0, 1.0)
}

// -------------------------------------------------------------------------------------------------------------- time
/// Advances the world by real seconds (ticks whole economy days).
pub fn advance(w: &mut World, seconds: f64) {
    w.carry += seconds;
    let mut guard = 0;
    while w.carry >= w.seconds_per_day && guard < 1000 {
        guard += 1;
        w.carry -= w.seconds_per_day;
        tick(w);
    }
}

fn work_plants(w: &mut World, hours: f64) {
    let mut changed = 0;
    for p in &mut w.plants {
        let info = industry_info(p.kind);
        let cap = p.capacity();
        let level = p.level as f64;
        let mut work = info.tons_per_hour * level * hours;
        // inputs: work no more than the scarcest input allows
        let mut needs = false;
        for f in &info.inputs {
            if f.cargo != Cargo::Count {
                needs = true;
                work = work.min(p.stock[f.cargo as usize] / f.share);
            }
        }
        // outputs: stop when the piles are full
        for f in &info.outputs {
            if f.cargo != Cargo::Count {
                work = work.min((cap - p.stock[f.cargo as usize]).max(0.0) / f.share);
            }
        }
        work = work.max(0.0);
        for f in &info.inputs {
            if f.cargo != Cargo::Count {
                p.stock[f.cargo as usize] -= work * f.share;
            }
        }
        for f in &info.outputs {
            if f.cargo != Cargo::Count {
                p.stock[f.cargo as usize] += work * f.share;
            }
        }
        let full = info.tons_per_hour * level * hours;
        let a = blend(hours, 0.5);
        if needs {
            p.supplied += a * (work / full - p.supplied);
        } else {
            p.supplied = 1.0;
        }
        let (mut fill, mut made, mut outs) = (0.0, 0.0, 0);
        for f in &info.outputs {
            if f.cargo != Cargo::Count {
                fill += p.stock[f.cargo as usize] / cap;
                made += work * f.share;
                outs += 1;
            }
        }
        fill = if outs > 0 { fill / outs as f64 } else { 0.0 };
        // carried away: what was collected against what was made; piles full and nothing taken is none
        let mut kept = if made > 1e-9 {
            1.0f64.min(p.taken / made)
        } else if fill > 0.95 {
            if p.taken > 0.0 {
                1.0
            } else {
                0.0
            }
        } else {
            p.shipped
        };
        if outs == 0 {
            kept = 1.0; // a power plant has no piles
        }
        p.shipped += a * (kept - p.shipped);
        p.taken = 0.0;
        p.machinery *= 1.0 - blend(hours, 6.0);
        // growth (Transport Fever): kept busy and carried away grows it; idle or piled up shrinks it
        let primary = !needs;
        // (per real hour: kept fully busy, about a level every half hour)
        let mut g = if primary {
            (p.shipped - 0.45) * 3.6 + 1.0f64.min(p.machinery / 20.0) * 2.0
        } else {
            (p.supplied.min(p.shipped) - 0.45) * 3.6
        };
        if outs == 0 {
            g = (p.supplied - 0.45) * 3.6;
        }
        g *= hours;
        p.growth = clamp(p.growth + g, -1.0, 1.0);
        if p.growth >= 1.0 && p.level < 5 {
            p.level += 1;
            p.growth = 0.0;
            changed += 1;
        }
        if p.growth <= -1.0 && p.level > 1 {
            p.level -= 1;
            p.growth = 0.0;
            changed += 1;
        }
        if p.level == 5 {
            p.growth = p.growth.min(0.99);
        }
        if p.level == 1 {
            p.growth = p.growth.max(-0.99);
        }
    }
    w.changed += changed;
}

fn townsfolk(w: &mut World, hours: f64) {
    for t in &mut w.towns {
        t.population = 0;
        t.jobs = 0;
    }
    let mut zone_jobs = vec![[0i32; 5]; w.towns.len()];
    for l in &w.lots {
        if l.town >= 0 && l.level > 0 {
            let t = &mut w.towns[l.town as usize];
            t.population += l.residents();
            t.jobs += l.jobs();
            zone_jobs[l.town as usize][l.zone as usize] += l.jobs();
        }
    }
    for p in &w.plants {
        // a plant's workers live in the nearest town within 2 miles
        let mut best = -1i32;
        let mut bd = 3200.0;
        for (i, t) in w.towns.iter().enumerate() {
            let d = dist(t.x, t.y, p.x, p.y);
            if d < bd {
                bd = d;
                best = i as i32;
            }
        }
        if best >= 0 {
            w.towns[best as usize].jobs += industry_info(p.kind).jobs * p.level;
        }
    }
    for ti in 0..w.towns.len() {
        {
            let t = &mut w.towns[ti];
            t.workers = (t.population as f64 * 0.55) as i32;
            // the shops use what they have; whatever trucks bring by road covers a share (a 20-minute memory)
            let a = blend(hours, 0.33);
            for n in 0..3 {
                let need = NEED_PER_HOUR[n] * t.population as f64 / 1000.0 * hours;
                let used = t.stock[n].min(need);
                t.stock[n] -= used;
                let met = if need > 0.0 { BY_ROAD + (1.0 - BY_ROAD) * used / need } else { t.satisfied[n] };
                t.satisfied[n] += a * (met - t.satisfied[n]);
            }
            // trucks bring the builders a trickle by road: a load of lumber an hour, concrete every two
            t.stock[Need::Lumber as usize] += 12.0 * hours;
            t.stock[Need::Concrete as usize] += 10.0 * hours;
            for n in 3..5 {
                // builders: met while their yard has some on hand
                let per = if n == 3 { LUMBER_PER_LEVEL } else { CONCRETE_PER_LEVEL };
                let met = BY_ROAD + (1.0 - BY_ROAD) * 1.0f64.min(t.stock[n] / per);
                t.satisfied[n] += blend(hours, 0.5) * (met - t.satisfied[n]);
            }
        }
        // commuters: spare jobs in the towns the trains link it to count towards its own
        let mut away = 0.0;
        let station = w.towns[ti].station;
        let served_here = w.towns[ti].served();
        if station >= 0 {
            for s in 0..w.stations.len() {
                let st = w.stations[s].town;
                if w.linked[station as usize][s] != 0 && st >= 0 && st != ti as i32 {
                    let o = &w.towns[st as usize];
                    away += 0.max(o.jobs - o.workers) as f64 * 0.3 * served_here;
                }
            }
        }
        let t = &mut w.towns[ti];
        let served = t.served();
        let goods = (t.satisfied[0] + t.satisfied[1] + t.satisfied[2]) / 3.0;
        let jobs_all = t.jobs as f64 + away;
        let clampd = |v: f64| clamp(v, -1.0, 1.0);
        // the Cities: Skylines bars. Without trains a town holds its own (Transport Fever): service and supplies are
        // what make it want more
        let gap = (jobs_all - t.workers as f64) / 150.0f64.max(t.workers as f64);
        t.demand[Zone::Residential as usize] = clampd(gap + 0.6 * served + 0.4 * (goods - 0.5) - 0.25);
        let shops = t.population as f64 * 0.12;
        t.demand[Zone::Commercial as usize] = clampd(
            (shops - zone_jobs[ti][Zone::Commercial as usize] as f64) / 40.0f64.max(shops)
                + 0.8 * (goods - 0.5)
                + 0.3 * served
                - 0.15,
        );
        t.demand[Zone::Industrial as usize] = clampd(-gap + 0.5 * served - 0.25);
        // growth goes at the pace the trains and supplies allow: a town with none barely moves
        for z in 1..4 {
            if t.demand[z] > 0.0 {
                t.demand[z] *= 0.2 + 0.5 * served + 0.3 * goods;
            }
        }
        let offices = (t.population as f64 - 1200.0).max(0.0) * 0.15 * (0.3 + 0.7 * served);
        t.demand[Zone::Office as usize] = clampd(
            (offices - zone_jobs[ti][Zone::Office as usize] as f64) / 50.0f64.max(offices)
                * (if offices > 0.0 { 1.0 } else { 0.0 })
                - (if offices > 0.0 { 0.0 } else { 0.3 }),
        );
    }
}

fn grow(w: &mut World) {
    let day = w.day as u32;
    let mut empty = vec![0i32; w.towns.len()];
    for li in 0..w.lots.len() {
        let (blocked, zone, town, lx, ly) = {
            let l = &w.lots[li];
            (l.blocked, l.zone, l.town, l.x, l.y)
        };
        if blocked || zone == Zone::None || town < 0 {
            continue;
        }
        let ti = town as usize;
        let dem = w.towns[ti].demand[zone as usize];
        // industry wants freight service and doesn't mind smoke; the rest want what land_value_at measures
        let land_value = if zone == Zone::Industrial {
            let t = &w.towns[ti];
            clamp(0.2 + 0.5 * t.served() + 0.3 * t.satisfied[2], 0.0, 1.0)
        } else {
            land_value_at(w, lx, ly, town)
        };
        let roll = unit(hash((li as u32).wrapping_mul(7919).wrapping_add(w.seed), day));
        let (lots, towns) = (&mut w.lots, &mut w.towns);
        let l = &mut lots[li];
        let t = &mut towns[ti];
        l.land_value = land_value;
        let target = clampi((l.land_value * 5.0).round() as i32, 1, 5);
        if l.level == 0 {
            if dem > 0.05 {
                empty[ti] += 1; // room left for what the town wants
            }
            if dem > 0.05 && roll < 0.002 + 0.01 * dem {
                l.level = 1;
                l.grow = 0.0;
                w.changed += 1; // 4 to 20 minutes
            }
            continue;
        }
        if l.level < target && dem > -0.6 {
            // from level 3 up the builders need lumber in the town's yard (and concrete from level 4), brought by train
            // (trucks bring a trickle: townsfolk)
            let lumber = l.level + 1 < 3 || t.stock[Need::Lumber as usize] >= LUMBER_PER_LEVEL;
            let concrete = l.level + 1 < 4 || t.stock[Need::Concrete as usize] >= CONCRETE_PER_LEVEL;
            // about 12 to 45 minutes of real time a level
            l.grow = 1.0f64.min(l.grow + 0.0015 + 0.005 * dem.max(0.0));
            if l.grow >= 1.0 && lumber && concrete {
                if l.level + 1 >= 3 {
                    t.stock[Need::Lumber as usize] = (t.stock[Need::Lumber as usize] - LUMBER_PER_LEVEL).max(0.0);
                }
                if l.level + 1 >= 4 {
                    t.stock[Need::Concrete as usize] = (t.stock[Need::Concrete as usize] - CONCRETE_PER_LEVEL).max(0.0);
                }
                l.level += 1;
                l.grow = 0.0;
                l.style = (hash(l.style as u32, l.level as u32) % 997) as i32; // a new building
                w.changed += 1;
            }
        } else if l.level > target + 1 || (dem < -0.6 && l.level >= target) {
            l.grow -= 0.004;
            if l.grow <= -1.0 {
                l.level -= 1;
                l.grow = 0.0;
                w.changed += 1;
            }
        } else {
            l.grow *= 0.98;
        }
    }
    // Transport Fever: a town that's filling up lays its next ring of streets by itself
    for ti in 0..w.towns.len() {
        let t = &w.towns[ti];
        let want = t.demand[Zone::Residential as usize].max(t.demand[Zone::Commercial as usize]);
        if empty[ti] < 4
            && want > 0.3
            && t.served() > 0.3
            && t.ring < t.along.max(t.left).max(t.right)
            && w.day - t.ring_day > 480.0
        {
            let day = w.day;
            let t = &mut w.towns[ti];
            t.ring += 1;
            t.ring_day = day;
            lay_ring(w, ti as i32);
            // offices zone themselves near the depot once a town is big enough to want them
            if w.towns[ti].demand[Zone::Office as usize] > 0.2 {
                for l in &mut w.lots {
                    if l.town == ti as i32 && !l.player_zoned && l.level == 0 && l.bj.abs() == 2 && l.bi.abs() <= 1 {
                        l.zone = Zone::Office;
                    }
                }
            }
            w.changed += 1;
        }
    }
}

fn riders(w: &mut World, hours: f64) {
    let n = w.stations.len();
    for a in 0..n {
        let town_a = w.stations[a].town;
        if town_a < 0 {
            continue;
        }
        let (pop_a, served_a) = {
            let ta = &w.towns[town_a as usize];
            (ta.population as f64, ta.served())
        };
        for b in 0..n {
            let town_b = w.stations[b].town;
            if a == b || w.linked[a][b] == 0 || town_b < 0 {
                continue;
            }
            let pop_b = w.towns[town_b as usize].population as f64;
            let (sa, sb) = (&w.stations[a], &w.stations[b]);
            let miles = 0.5f64.max(miles(dist(sa.x, sa.y, sb.x, sb.y)));
            // more people, closer, better service: more riders (a gravity model), an hour of real time
            let per_hour = 0.0004 * pop_a * pop_b / (1.0 + miles.powf(1.2)) * (0.3 + 0.7 * served_a);
            let q = &mut w.stations[a].riders_to[b];
            *q = (*q + per_hour * hours).min(per_hour * 3.0 + 5.0); // they give up after about 3 hours
        }
        let sa = &mut w.stations[a];
        let mut all = 0.0;
        for q in &sa.riders_to {
            all += q;
        }
        sa.waiting[Cargo::Passengers as usize] = all;
        sa.waiting[Cargo::Mail as usize] = (sa.waiting[Cargo::Mail as usize] + all * 0.0005 * hours).min(40.0);
    }
}

/// One economy day: industries work, towns use what they have, demand, land value, growth, riders.
pub fn tick(w: &mut World) {
    let hours = w.seconds_per_day / 3600.0;
    // service: trains stopping an hour, remembered over about half an hour of real time
    for si in 0..w.stations.len() {
        let town = w.stations[si].town;
        if town >= 0 {
            let rate = w.stations[si].stops_today / hours;
            let t = &mut w.towns[town as usize];
            t.service += blend(hours, 0.5) * (rate - t.service);
        }
        w.stations[si].stops_today = 0.0;
    }
    work_plants(w, hours);
    townsfolk(w, hours);
    grow(w);
    riders(w, hours);
    w.day += 1.0;
}

// ------------------------------------------------------------------------------------------- the trains' side of it
/// A train stopped at a station (towns grow with service).
pub fn stopped(w: &mut World, station: i32) {
    if station >= 0 && (station as usize) < w.stations.len() {
        w.stations[station as usize].stops_today += 1.0;
    }
}

/// Cargo loaded at a station for its industries' (and town's) outputs: takes up to `tons` from the plants there.
pub fn collect(w: &mut World, station: i32, cargo: Cargo, tons: f64) -> f64 {
    let mut got = 0.0;
    for p in &mut w.plants {
        if p.station != station || got >= tons {
            continue;
        }
        for f in &industry_info(p.kind).outputs {
            if f.cargo == cargo {
                let take = (tons - got).min(p.stock[cargo as usize]);
                p.stock[cargo as usize] -= take;
                p.taken += take;
                got += take;
            }
        }
    }
    if cargo == Cargo::Mail && station >= 0 && (station as usize) < w.stations.len() {
        let m = &mut w.stations[station as usize].waiting[Cargo::Mail as usize];
        let take = (tons - got).min(*m);
        *m -= take;
        got += take;
    }
    got
}

/// Who takes a cargo at a station: true if a plant there uses it, or the town needs it.
pub fn accepts(w: &World, station: i32, cargo: Cargo) -> bool {
    for p in &w.plants {
        if p.station != station {
            continue;
        }
        let info = industry_info(p.kind);
        if info.inputs.iter().any(|f| f.cargo == cargo) {
            return true;
        }
        if cargo == Cargo::Machinery && info.inputs[0].cargo == Cargo::Count && info.outputs[0].cargo != Cargo::Count {
            return true;
        }
    }
    if station >= 0 && (station as usize) < w.stations.len() && w.stations[station as usize].town >= 0 {
        if (0..NEED_COUNT).any(|n| need_cargo(n) == cargo) {
            return true;
        }
        if cargo == Cargo::Mail {
            return true;
        }
    }
    false
}

fn fresh(c: Cargo, hours: f64) -> f64 {
    let f = cargo_info(c).fresh_hours;
    if hours <= f {
        1.0
    } else {
        0.25f64.max(1.0 - (hours - f) / (f * 3.0))
    }
}

/// Cargo delivered at a station, `from_x/y` where it was loaded and `hours` (real) on the way: plants (or the town)
/// take it in, and it pays (the company's money goes up). Returns the pay ($); 0 if nobody there takes it.
pub fn deliver(w: &mut World, station: i32, cargo: Cargo, tons: f64, from_x: f64, from_y: f64, hours: f64) -> f64 {
    if station < 0 || station as usize >= w.stations.len() || tons <= 0.0 {
        return 0.0;
    }
    let mut taken = 0.0;
    for p in &mut w.plants {
        if p.station != station || taken >= tons {
            continue;
        }
        let info = industry_info(p.kind);
        for f in &info.inputs {
            if f.cargo == cargo {
                let room = (p.capacity() - p.stock[cargo as usize]).max(0.0);
                let take = (tons - taken).min(room);
                p.stock[cargo as usize] += take;
                taken += take;
            }
        }
        if cargo == Cargo::Machinery && info.inputs[0].cargo == Cargo::Count && info.outputs[0].cargo != Cargo::Count {
            let take = tons - taken;
            p.machinery += take;
            taken += take;
        }
    }
    let (sx, sy, stown) = {
        let s = &w.stations[station as usize];
        (s.x, s.y, s.town)
    };
    if taken < tons && stown >= 0 {
        let t = &mut w.towns[stown as usize];
        for n in 0..NEED_COUNT {
            if need_cargo(n) == cargo {
                let room = (60.0f64.max(NEED_PER_HOUR[n] * t.population as f64 / 1000.0 * 12.0)
                    + (if n >= 3 { 200.0 } else { 0.0 })
                    - t.stock[n])
                    .max(0.0);
                let take = (tons - taken).min(room);
                t.stock[n] += take;
                taken += take;
            }
        }
        if cargo == Cargo::Mail {
            taken = tons;
        }
    }
    let miles = miles(dist(from_x, from_y, sx, sy));
    let pay = cargo_info(cargo).per_ton_mile * taken * miles * fresh(cargo, hours);
    w.money += pay;
    pay
}

/// Riders boarding at `station` for any of the stations the train will stop at (`to`), up to `seats`. Fills `aboard[k]`
/// with how many are going to to[k]. Returns the total boarded.
pub fn board(w: &mut World, station: i32, to: &[i32], seats: i32, aboard: &mut Vec<i32>) -> i32 {
    aboard.clear();
    aboard.resize(to.len(), 0);
    if station < 0 || station as usize >= w.stations.len() || seats <= 0 {
        return 0;
    }
    let s = &mut w.stations[station as usize];
    let mut total = 0;
    // fill the seats in proportion to who's waiting for each stop
    let ok = |b: i32, s: &Station| b >= 0 && (b as usize) < s.riders_to.len() && b != station;
    let mut want = 0.0;
    for &b in to {
        if ok(b, s) {
            want += s.riders_to[b as usize];
        }
    }
    if want <= 0.0 {
        return 0;
    }
    let share = 1.0f64.min(seats as f64 / want);
    for (k, &b) in to.iter().enumerate() {
        if !ok(b, s) {
            continue;
        }
        let go = (s.riders_to[b as usize] * share).floor() as i32;
        aboard[k] = go;
        s.riders_to[b as usize] -= go as f64;
        total += go;
    }
    s.waiting[Cargo::Passengers as usize] = (s.waiting[Cargo::Passengers as usize] - total as f64).max(0.0);
    total
}

/// Pays for riders carried from one station to another (`hours` real on the way); the company's money goes up.
pub fn fare(w: &mut World, from: i32, to: i32, riders: i32, hours: f64) -> f64 {
    if from < 0 || to < 0 || from as usize >= w.stations.len() || to as usize >= w.stations.len() {
        return 0.0;
    }
    let (a, b) = (&w.stations[from as usize], &w.stations[to as usize]);
    let pay = cargo_info(Cargo::Passengers).per_ton_mile
        * riders as f64
        * miles(dist(a.x, a.y, b.x, b.y))
        * fresh(Cargo::Passengers, hours);
    w.money += pay;
    pay
}
