//! Industries along the line (Industry.h/.cpp; Dec 4: the first chain, so "Load" has somewhere to go).
//!
//! A quarry crushes stone into a stockpile and loads it into hoppers through a chute over its siding; a concrete plant
//! up the line takes it in, emptying hoppers through their bottom gates into a pit under the track, and uses it up.
//! Real rates: a quarry's loadout chute fills a 110-ton hopper in about 4 minutes (~1,650 tons an hour); a pit conveyor
//! takes ~6 minutes a car; the quarry crushes ~300 tons an hour; a ready-mix plant uses ~40 tons an hour. A car fills
//! (or empties) only while it stands still with its middle under the chute or over the pit, so the train is moved a
//! car length at a time (spotting), as at a real loadout.

use crate::economy::{carries, Cargo};
use crate::train::{Car, Train};

#[derive(Clone, Debug, PartialEq)]
pub struct Industry {
    pub name: String,
    pub product: String,
    /// true: loads cars (a quarry); false: empties them (a plant)
    pub ships: bool,
    /// m along the track where the chute or pit is (on the same track the train's on)
    pub spot: f64,
    /// kg/s through the chute or into the pit
    pub rate: f64,
    /// kg on hand (in the pile, or in the plant's bins)
    pub stock: f64,
    /// kg the pile or bins hold
    pub capacity: f64,
    /// kg/s the quarry crushes (shipping) or the plant uses (receiving)
    pub make: f64,
    /// the economy's side (Dec 6): the cargo it ships or takes (Cargo's number; -1: any bulk load, the first chain),
    /// only into or out of cars that carry it (economy::carries); where it is (map m) and the game's clock (s), so a
    /// car loaded here remembers where and when
    pub cargo: i32,
    pub x: f64,
    pub y: f64,
    pub clock: f64,
    /// a flood loadout (Dec 7; research: hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-dust): the
    /// train keeps moving under the chute (0.1-0.7 mph) and each car fills while its inside passes under it, the
    /// delivery matched to the train's speed so it's full as it leaves (a car standing still fills at `rate`)
    pub flood: bool,
}

impl Default for Industry {
    fn default() -> Self {
        Self {
            name: String::new(),
            product: String::new(),
            ships: true,
            spot: 0.0,
            rate: 450.0,
            stock: 0.0,
            capacity: 0.0,
            make: 0.0,
            cargo: -1,
            x: 0.0,
            y: 0.0,
            clock: 0.0,
            flood: false,
        }
    }
}

impl Industry {
    /// The C++'s aggregate start: name, product, ships, spot, rate, stock, capacity, make.
    #[allow(clippy::too_many_arguments)]
    pub fn new(name: &str, product: &str, ships: bool, spot: f64, rate: f64, stock: f64, capacity: f64, make: f64) -> Self {
        Self {
            name: name.into(),
            product: product.into(),
            ships,
            spot,
            rate,
            stock,
            capacity,
            make,
            ..Self::default()
        }
    }
}

/// What an industry did this step to the car under it: car -1 none; otherwise the car, and whether it's now full
/// (shipping) or empty (receiving)
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Spotting {
    pub car: i32,
    pub done: bool,
    pub moved: f64,
    /// what was moved, and (unloading) where and when it was loaded
    pub cargo: i32,
    pub from_x: f64,
    pub from_y: f64,
    pub loaded_at: f64,
}

impl Default for Spotting {
    fn default() -> Self {
        Self { car: -1, done: false, moved: 0.0, cargo: -1, from_x: 0.0, from_y: 0.0, loaded_at: 0.0 }
    }
}

fn wants(industry: &Industry, car: &Car) -> bool {
    let s = &car.spec;
    if s.capacity <= 0.0 {
        return false;
    }
    if industry.cargo < 0 {
        if !s.bulk {
            return false;
        }
        return if industry.ships { s.load_mass < s.capacity - 1.0 } else { s.load_mass > 1.0 };
    }
    let c = Cargo::from_i32(industry.cargo);
    if industry.ships {
        return carries(&s.kind, c)
            && s.load_mass < s.capacity - 1.0
            && (s.load_mass <= 1.0 || s.cargo == industry.cargo);
    }
    s.cargo == industry.cargo && s.load_mass > 1.0
}

/// Works one industry for dt seconds: makes or uses its product, and loads or empties the bulk car standing still with
/// its middle within 1.5 m of the spot (the cars' positions are on the industry's track).
pub fn work(industry: &mut Industry, train: &mut Train, dt: f64) -> Spotting {
    // the quarry crushes into its pile (till it's full); the plant uses from its bins (while it has some)
    if industry.ships {
        industry.stock = industry.capacity.min(industry.stock + industry.make * dt);
    } else {
        industry.stock = (industry.stock - industry.make * dt).max(0.0);
    }
    let mut out = Spotting::default();
    for (i, car) in train.cars_mut().iter_mut().enumerate() {
        let flood = industry.flood && industry.ships;
        // a flood loadout fills the car while any of its inside is under the chute (its ends' 1 m walls aside), the
        // train creeping (up to about 1.3 mph); otherwise the car stands with its middle within 1.5 m of the spot
        let inside = 1.0f64.max(car.spec.length * 0.5 - 1.0);
        if (car.position - industry.spot).abs() > (if flood { inside } else { 1.5 })
            || car.speed.abs() > (if flood { 0.6 } else { 0.05 })
            || !wants(industry, car)
        {
            continue;
        }
        let mut amount = industry.rate * dt;
        if flood {
            amount = amount.max(car.spec.capacity * car.speed.abs() * dt / (2.0 * inside) * 1.08);
        }
        let s = &mut car.spec;
        if industry.ships {
            amount = amount.min(industry.stock).min(s.capacity - s.load_mass);
            if s.load_mass <= 1.0 && amount > 0.0 && industry.cargo >= 0 {
                s.cargo = industry.cargo;
                s.loaded_x = industry.x;
                s.loaded_y = industry.y;
                s.loaded_at = industry.clock;
            }
            s.load_mass += amount;
            industry.stock -= amount;
            out.done = s.load_mass >= s.capacity - 1.0;
        } else {
            amount = amount.min(s.load_mass).min(industry.capacity - industry.stock);
            out.from_x = s.loaded_x;
            out.from_y = s.loaded_y;
            out.loaded_at = s.loaded_at;
            s.load_mass -= amount;
            industry.stock += amount;
            out.done = s.load_mass <= 1.0;
            if out.done && industry.cargo >= 0 {
                s.load_mass = 0.0;
                s.cargo = -1;
            }
        }
        out.car = i as i32;
        out.moved = amount;
        out.cargo = industry.cargo;
        break;
    }
    out
}

/// Where to stand the train so the next car needing work is under the spot (its head's position then), or a large
/// negative if every car is done. Cars are worked from the head end back.
pub fn next_spot(industry: &Industry, train: &Train) -> f64 {
    train
        .cars()
        .iter()
        .find(|car| wants(industry, car))
        // stand the train so this car's middle is at the spot
        .map_or(-1.0e9, |car| train.head_position() + (industry.spot - car.position))
}
