//! Train physics (Train.h/.cpp).
//!
//! A train is a string of cars along one track, each with its own position and speed, joined by couplers that have
//! slack (they stretch and bunch). Every car feels gravity on the grade under it, rolling and air resistance, curve
//! resistance and its own brakes. The locomotive adds tractive effort from its throttle, limited by adhesion (wheel
//! slip), and a dynamic brake. The air brake is modelled the way it works: the brake pipe runs the length of the train,
//! a reduction travels down it car by car, each car's valve sets its brake cylinder from its own reservoir, and a
//! release recharges the reservoirs slowly, so braking again too soon has less air.
//!
//! SI units inside (metres, kilograms, newtons, seconds); pressures in psi because that's what the gauges show.
//!
//! One change from the C++: a train doesn't keep a reference to its track (Rust would tie every train's lifetime to
//! it). `step` is handed the track the train is on, which is what the game does anyway when switches are thrown.

use std::sync::atomic::{AtomicI32, Ordering};

use crate::math::{approach, clamp, clampi, sign, Vec3};
use crate::steam::{SteamControls, SteamEngine, SteamSpec};
use crate::track::Track;

const G: f64 = 9.81;
/// psi
const FULL_SERVICE_REDUCTION: f64 = 26.0;
/// psi, the smallest application the valve makes
const MINIMUM_REDUCTION: f64 = 6.0;
/// psi, freight brake pipe
const CHARGED_PIPE: f64 = 90.0;
/// psi at full service (90 psi charge, 2.5:1 reservoir)
const CYLINDER_FULL: f64 = 64.0;
/// psi, emergency adds the emergency reservoir
const CYLINDER_EMERGENCY: f64 = 77.0;
/// psi
const INDEPENDENT_FULL: f64 = 72.0;
/// m free play each way per coupler
const COUPLER_SLACK: f64 = 0.05;
/// N/m once the slack is taken up (draft gear)
const COUPLER_STIFFNESS: f64 = 4.0e6;
/// N·s/m
const COUPLER_DAMPING: f64 = 2.0e5;
/// s
const STEP_SIZE: f64 = 1.0 / 400.0;

/// water over the rail head that stops a diesel's traction motors (about 3 in)
pub const DIESEL_WATER_LIMIT: f64 = 0.076;
/// ... and a steam engine's fire (about 8 in)
pub const STEAM_WATER_LIMIT: f64 = 0.20;

static NEXT_ID: AtomicI32 = AtomicI32::new(1);
fn next_id() -> i32 {
    NEXT_ID.fetch_add(1, Ordering::Relaxed)
}

#[derive(Clone, Debug, PartialEq)]
pub struct CarSpec {
    pub name: String,
    /// over the couplers, m
    pub length: f64,
    /// kg
    pub empty_mass: f64,
    /// kg of cargo
    pub load_mass: f64,
    /// kg it can carry (0: it carries nothing loose)
    pub capacity: f64,
    /// a hopper: loaded from a chute, emptied through its gates
    pub bulk: bool,
    pub axles: i32,
    /// Cd x area, m² (the lead unit gets more)
    pub frontal_drag: f64,
    /// brake shoe force at full service, as a share of gross rail load (US NBR)
    pub brake_ratio: f64,
    /// what it is and what's aboard (Dec 6, industries): the kind of car ("hopper", "boxcar", "tank car", ...; empty:
    /// any bulk car), the cargo in it (Sim::Cargo, -1 none), where it was loaded (map m) and when (game seconds)
    pub kind: String,
    pub cargo: i32,
    pub loaded_x: f64,
    pub loaded_y: f64,
    pub loaded_at: f64,
}

impl Default for CarSpec {
    fn default() -> Self {
        Self {
            name: String::new(),
            length: 15.5,
            empty_mass: 30000.0,
            load_mass: 0.0,
            capacity: 0.0,
            bulk: false,
            axles: 4,
            frontal_drag: 1.0,
            brake_ratio: 0.09,
            kind: String::new(),
            cargo: -1,
            loaded_x: 0.0,
            loaded_y: 0.0,
            loaded_at: 0.0,
        }
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct LocomotiveSpec {
    /// W at the rail in notch 8 (a 4,400 hp engine, after the generator and motors)
    pub power: f64,
    /// N starting (about 191,000 lbf, AC traction)
    pub max_tractive_effort: f64,
    /// AC traction's creep control holds the rail better than DC (about 0.9)
    pub adhesion_factor: f64,
    /// how much of the grip the slip control keeps once the wheels let go
    pub slip_cut: f64,
    /// the sander (Dec 4, realism): a modern diesel's wheel slip control drops sand under the leading wheels by itself
    /// the moment they slip (and the engineer can sand by hand); its boxes hold ~3 tons, and run dry
    pub auto_sand: bool,
    /// kg
    pub sand_capacity: f64,
    /// kg/s while sanding (all the sanders together)
    pub sand_rate: f64,
    /// N at its best speed
    pub dynamic_brake_force: f64,
    /// W it can turn into heat
    pub dynamic_brake_power: f64,
    /// what the load meter reads at full tractive effort
    pub max_amps: f64,
    /// share of full power the engine can add each second (it revs and loads up)
    pub load_up_rate: f64,
}

impl Default for LocomotiveSpec {
    fn default() -> Self {
        Self {
            power: 3.20e6,
            max_tractive_effort: 850e3,
            adhesion_factor: 1.0,
            slip_cut: 0.92,
            auto_sand: true,
            sand_capacity: 2700.0,
            sand_rate: 0.4,
            dynamic_brake_force: 400e3,
            dynamic_brake_power: 3.0e6,
            max_amps: 1300.0,
            load_up_rate: 0.08,
        }
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Reverser {
    Reverse = -1,
    #[default]
    Neutral = 0,
    Forward = 1,
}

/// Everything the driver works in the cab.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Controls {
    /// 0 (idle) to 8
    pub throttle: i32,
    pub reverser: Reverser,
    /// 0 release, 1 full service (a 26 psi reduction)
    pub train_brake: f64,
    /// vents the brake pipe
    pub emergency: bool,
    /// 0..1, the locomotive's own brakes
    pub independent_brake: f64,
    /// 0..1
    pub dynamic_brake: f64,
    pub sand: bool,
    pub horn: bool,
    pub bell: bool,
    pub headlight: bool,
    /// on a steam engine: regulator, reverser cut-off, fire, injector
    pub steam: SteamControls,
}

impl Default for Controls {
    fn default() -> Self {
        Self {
            throttle: 0,
            reverser: Reverser::Neutral,
            train_brake: 0.0,
            emergency: false,
            independent_brake: 0.0,
            dynamic_brake: 0.0,
            sand: false,
            horn: false,
            bell: false,
            headlight: true,
            steam: SteamControls::default(),
        }
    }
}

/// The weather and the line's state where the train runs. Each `Option` left `None` means none anywhere.
#[derive(Default)]
pub struct Weather<'a> {
    pub wet_rail: bool,
    /// m/s, head wind positive
    pub wind_along: f64,
    /// Water standing over the top of the rail at a spot on the line, given the rail head's position there (m;
    /// negative: the rail head's that far clear), from the floods and ponds (Dec 4). Water pushes back on every car
    /// standing in it, and a diesel's traction motors sit low: railroads stop trains once water's over ~3 in above the
    /// rail head (the motors flash over); a steam engine's ash pan and fire go out somewhat deeper.
    pub water_over_rail: Option<Box<dyn Fn(&Vec3) -> f64 + 'a>>,
    /// Snow lying on the track bed at a distance along the train's track (m; Dec 4: snow builds up with no limit while
    /// it snows). The lead unit has to shove it aside: it packs ahead of the pilot and pushes back harder the deeper it
    /// is (a few inches is nothing, 3 ft slows a freight, a 10 ft drift stops it); snow on the rail head is crushed to
    /// ice under the wheels and halves the grip. Cars behind run in the cut the lead made.
    pub snow_on_track: Option<Box<dyn Fn(f64) -> f64 + 'a>>,
    /// The leaf film on the rail heads at a distance along the train's track, 0 (clean) .. 1 (Dec 4, realism: in
    /// autumn, leaves that fall on the line are crushed by the wheels into a hard, slick film; grip drops from ~0.3 to
    /// as little as ~0.05-0.1, so trains slip starting and slide stopping until the rail's sanded or scrubbed).
    pub rail_film: Option<Box<dyn Fn(f64) -> f64 + 'a>>,
}

#[derive(Clone, Debug)]
pub struct Car {
    pub spec: CarSpec,
    pub is_locomotive: bool,
    /// m of water over the rail head where it stands (negative: clear)
    pub water: f64,
    /// a locomotive in too deep: its motors (or fire) are out
    pub drowned: bool,
    /// m of snow on the track bed where it stands
    pub snow: f64,
    /// the leaf film on the rail heads where it stands, 0..1
    pub film: f64,
    pub loco: LocomotiveSpec,
    /// a steam locomotive's boiler and cylinders (None on a diesel)
    pub steam: Option<Box<SteamEngine>>,
    pub is_tender: bool,
    /// every car has its own number, kept through coupling and uncoupling
    pub id: i32,
    /// set by hand on cars left standing
    pub handbrake: bool,
    /// distance along the track of the car's centre, m
    pub position: f64,
    /// m/s along the track
    pub speed: f64,
    // Air brake
    /// psi
    pub brake_pipe: f64,
    /// auxiliary reservoir, psi
    pub reservoir: f64,
    /// brake cylinder, psi
    pub cylinder: f64,
    pub applied: bool,
    // Read-outs
    pub tractive_effort: f64,
    pub brake_force: f64,
    pub coupler_force: f64,
    /// how far the engine has loaded up, 0..1
    pub power_share: f64,
    pub slipping: bool,
    /// kg in the sand boxes (a locomotive; -1 until first used: full)
    pub sand_left: f64,
    /// s the slip control keeps sanding for after a slip
    pub sanding_for: f64,
    /// sand going down under it now
    pub sanding: bool,
}

impl Default for Car {
    fn default() -> Self {
        Self {
            spec: CarSpec::default(),
            is_locomotive: false,
            water: -1.0,
            drowned: false,
            snow: 0.0,
            film: 0.0,
            loco: LocomotiveSpec::default(),
            steam: None,
            is_tender: false,
            id: 0,
            handbrake: false,
            position: 0.0,
            speed: 0.0,
            brake_pipe: 90.0,
            reservoir: 90.0,
            cylinder: 0.0,
            applied: false,
            tractive_effort: 0.0,
            brake_force: 0.0,
            coupler_force: 0.0,
            power_share: 0.0,
            slipping: false,
            sand_left: -1.0,
            sanding_for: 0.0,
            sanding: false,
        }
    }
}

impl Car {
    pub fn mass(&self) -> f64 {
        self.spec.empty_mass + self.spec.load_mass
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Coupling {
    TooFar,
    Coupled,
    Hard,
}

#[derive(Clone, Debug)]
pub struct Train {
    cars: Vec<Car>,
    /// the driver's brake valve sets this; the pipe follows it
    equalizing: f64,
    main_reservoir: f64,
}

impl Default for Train {
    fn default() -> Self {
        Self::new()
    }
}

impl Train {
    pub fn new() -> Self {
        Self { cars: vec![], equalizing: 90.0, main_reservoir: 140.0 }
    }

    /// Builds the train front to back (then `place_at`).
    pub fn add_locomotive(&mut self, body: CarSpec, loco: LocomotiveSpec) {
        self.cars.push(Car { spec: body, is_locomotive: true, loco, id: next_id(), ..Car::default() });
    }

    pub fn add_steam_locomotive(&mut self, engine: CarSpec, steam: SteamSpec, tender: CarSpec) {
        let mut loco = LocomotiveSpec::default();
        loco.max_amps = 0.0;
        let water_and_coal = steam.tender_water + steam.tender_coal;
        self.cars.push(Car {
            spec: engine,
            is_locomotive: true,
            steam: Some(Box::new(SteamEngine::new(steam))),
            loco,
            id: next_id(),
            ..Car::default()
        });
        let mut spec = tender;
        spec.load_mass = water_and_coal;
        self.cars.push(Car { spec, id: next_id(), is_tender: true, ..Car::default() });
    }

    pub fn add_car(&mut self, spec: CarSpec) {
        self.cars.push(Car { spec, id: next_id(), ..Car::default() });
    }

    /// Puts the lead car's centre at `head_position`, the rest behind it, all standing.
    pub fn place_at(&mut self, head_position: f64) {
        let mut position = head_position;
        for i in 0..self.cars.len() {
            if i > 0 {
                position -= (self.cars[i - 1].spec.length + self.cars[i].spec.length) * 0.5;
            }
            self.cars[i].position = position;
            self.cars[i].speed = 0.0;
        }
    }

    /// Every car rolling at this speed (m/s), for starting a scene already on the move.
    pub fn set_speed(&mut self, speed: f64) {
        for car in &mut self.cars {
            car.speed = speed;
        }
    }

    /// Uncouples behind car `index` (0 is the front): the cars behind become a train of their own, which it returns.
    /// The angle cocks are closed on the train's end; the cut's brake pipe vents, so its brakes go on in emergency and
    /// it stays put. (The cut runs on whatever track its caller steps it on.)
    pub fn uncouple(&mut self, index: i32) -> Train {
        let mut cut = Train::new();
        if index < 0 || index as usize + 1 >= self.cars.len() {
            return cut;
        }
        cut.cars = self.cars.split_off(index as usize + 1);
        for car in &mut cut.cars {
            car.brake_pipe = 0.0; // the hose parts: the pipe vents and the brakes go on in emergency
        }
        cut.equalizing = 0.0;
        cut.main_reservoir = 0.0;
        cut
    }

    /// Backs onto a cut standing behind: couples if the knuckles meet (within half a metre), at walking speed it's a
    /// normal coupling; over 4 mph a hard one (still coupled, but it's a hard hit). The cut's cars join this train
    /// (their brakes then charge from the locomotive); `other` is left empty.
    pub fn couple_behind(&mut self, other: &mut Train, knuckles_met: bool) -> Coupling {
        let (Some(tail), Some(head)) = (self.cars.last(), other.cars.first()) else {
            return Coupling::TooFar;
        };
        let gap = (tail.position - tail.spec.length * 0.5) - (head.position + head.spec.length * 0.5);
        if !knuckles_met && (gap > 0.5 || gap < -2.0) {
            return Coupling::TooFar;
        }
        let closing = head.speed - tail.speed; // + when they come together
        // momentum shared out across the joined train
        let mut momentum = 0.0;
        let mut mass = 0.0;
        for c in self.cars.iter().chain(other.cars.iter()) {
            momentum += c.mass() * c.speed;
            mass += c.mass();
        }
        let v = if mass > 0.0 { momentum / mass } else { 0.0 };
        let mut at = tail.position - tail.spec.length * 0.5;
        for mut c in other.cars.drain(..) {
            at -= c.spec.length * 0.5;
            c.position = at;
            at -= c.spec.length * 0.5;
            self.cars.push(c);
        }
        for c in &mut self.cars {
            c.speed = v;
        }
        if closing.abs() > 1.79 {
            Coupling::Hard
        } else {
            Coupling::Coupled
        }
    }

    /// Hand brakes on every car (for a cut left standing), or off.
    pub fn set_handbrakes(&mut self, on: bool) {
        for car in &mut self.cars {
            car.handbrake = on;
        }
    }

    pub fn find_car(&self, id: i32) -> Option<&Car> {
        self.cars.iter().find(|c| c.id == id)
    }

    /// Moves every car by ds along the track (after a switch is thrown behind them and distances change).
    pub fn shift(&mut self, ds: f64) {
        for car in &mut self.cars {
            car.position += ds;
        }
    }

    pub fn tail_position(&self) -> f64 {
        self.cars.last().map_or(0.0, |c| c.position)
    }

    pub fn cars(&self) -> &[Car] {
        &self.cars
    }
    /// (industries load and unload cars in place)
    pub fn cars_mut(&mut self) -> &mut Vec<Car> {
        &mut self.cars
    }
    /// the lead unit's
    pub fn speed(&self) -> f64 {
        self.cars.first().map_or(0.0, |c| c.speed)
    }
    pub fn head_position(&self) -> f64 {
        self.cars.first().map_or(0.0, |c| c.position)
    }
    pub fn total_mass(&self) -> f64 {
        self.cars.iter().map(Car::mass).sum()
    }
    /// the lead locomotive's load meter
    pub fn amps(&self) -> f64 {
        self.cars
            .iter()
            .find(|c| c.is_locomotive && c.steam.is_none())
            .map_or(0.0, |c| c.tractive_effort / c.loco.max_tractive_effort * c.loco.max_amps)
    }
    pub fn equalizing_reservoir(&self) -> f64 {
        self.equalizing
    }
    pub fn main_reservoir(&self) -> f64 {
        self.main_reservoir
    }
    pub fn slipping(&self) -> bool {
        self.cars.iter().any(|c| c.is_locomotive && c.slipping)
    }
    /// sand going down under any locomotive (by hand or by the slip control)
    pub fn sanding(&self) -> bool {
        self.cars.iter().any(|c| c.is_locomotive && c.sanding)
    }
    /// the lead steam engine, if there is one
    pub fn steam(&self) -> Option<&SteamEngine> {
        self.cars.iter().find_map(|c| c.steam.as_deref())
    }

    fn adhesion(car: &Car, controls: &Controls, weather: &Weather) -> f64 {
        // Curtius-Kniffler: grip falls off with speed. Wet rail loses about a third; sand gives most of it back.
        let kmh = car.speed.abs() * 3.6;
        let mut mu = (if car.is_locomotive { car.loco.adhesion_factor } else { 0.9 }) * (0.161 + 7.5 / (kmh + 44.0));
        if weather.wet_rail {
            mu *= 0.65;
        }
        if car.snow > 0.15 {
            mu *= 0.55; // snow over the rail head, crushed to ice under the wheels
        }
        // leaf film: grip down to about a third of clean rail, a fifth when damp (drizzle, dew: the slickest of all).
        // Sand under a locomotive's wheels cuts through most of it (the cars behind roll on what the engines left).
        let mut film = car.film;
        let sand = if car.is_locomotive { car.sanding } else { controls.sand };
        if sand && car.is_locomotive {
            film *= 0.35;
        }
        mu *= 1.0 - film * if weather.wet_rail { 0.8 } else { 0.68 }; // measured: ~0.05-0.1 dry, ~0.02-0.05 damp
        if sand {
            mu = (mu * 1.15 + 0.01).min(0.36);
        }
        mu
    }

    /// Moves time on by dt seconds (sub-stepped inside for stable couplers), on `track`.
    pub fn step(&mut self, track: &dyn Track, dt: f64, controls: &Controls, weather: &Weather) {
        let mut left = dt;
        while left > 1e-9 {
            let h = STEP_SIZE.min(left);
            self.sub_step(track, h, controls, weather);
            left -= h;
        }
    }

    fn air_brakes(&mut self, dt: f64, controls: &Controls) {
        if self.cars.is_empty() {
            return;
        }

        // The compressor keeps the main reservoir up.
        self.main_reservoir = approach(self.main_reservoir, 140.0, 2.0, dt);

        // The driver's brake valve sets the equalizing reservoir; the pipe at the head follows it.
        let mut target = CHARGED_PIPE;
        if controls.train_brake > 0.001 {
            target = CHARGED_PIPE - MINIMUM_REDUCTION.max(controls.train_brake * FULL_SERVICE_REDUCTION);
        }
        self.equalizing =
            approach(self.equalizing, target, if self.equalizing > target { 4.0 } else { 3.0 }, dt);

        let powered = self.cars.iter().any(|c| c.is_locomotive);
        let n = self.cars.len() as f64;
        let equalizing = self.equalizing;
        let head = &mut self.cars[0];
        if !powered {
            // a cut of cars on its own: nothing feeds the pipe; it stays vented
            head.brake_pipe = (head.brake_pipe - 60.0 * dt).max(0.0);
            self.main_reservoir = 0.0;
        } else if controls.emergency {
            head.brake_pipe = approach(head.brake_pipe, 0.0, 60.0, dt);
        } else if head.brake_pipe > equalizing {
            head.brake_pipe = approach(head.brake_pipe, equalizing, 6.0, dt);
        } else if self.main_reservoir > head.brake_pipe {
            // Charging comes out of the main reservoir, so it can't go faster than the compressor keeps up.
            let before = head.brake_pipe;
            head.brake_pipe = approach(head.brake_pipe, equalizing.min(self.main_reservoir), 2.5, dt);
            self.main_reservoir -= (head.brake_pipe - before) * 0.15 * n / 10.0;
        }

        // Down the train: a reduction travels fast, a recharge slower; an emergency fastest of all.
        for i in 1..self.cars.len() {
            let ahead = self.cars[i - 1].brake_pipe;
            let pipe = &mut self.cars[i].brake_pipe;
            let rate = if ahead < *pipe {
                if controls.emergency || ahead < 30.0 {
                    30.0
                } else {
                    9.0
                }
            } else {
                2.0
            };
            *pipe += (ahead - *pipe) * (rate * dt).min(1.0);
        }

        // Each car's valve.
        for car in &mut self.cars {
            let emergency = car.brake_pipe < 30.0 && car.reservoir > 40.0;
            if emergency {
                car.applied = true;
                car.cylinder = approach(car.cylinder, CYLINDER_EMERGENCY, 40.0, dt);
                car.reservoir = (car.reservoir - 10.0 * dt).max(car.cylinder);
            } else if car.brake_pipe < car.reservoir - 1.0 && car.cylinder < car.reservoir {
                // Apply: air flows from the reservoir into the cylinder until the reservoir falls to the pipe (2.5 psi
                // in the cylinder for each psi out of the reservoir), or the two equalize.
                car.applied = true;
                let out = (car.reservoir - car.brake_pipe).min(8.0 * dt);
                car.reservoir -= out;
                car.cylinder = (car.cylinder + out * 2.5).min(car.reservoir);
            } else if car.brake_pipe > car.reservoir + 1.5 {
                // Release (direct release, like US freight: it all comes off), and the reservoir recharges slowly
                // from the pipe.
                car.applied = false;
                car.cylinder = approach(car.cylinder, 0.0, 6.0, dt);
                car.reservoir += (car.brake_pipe - car.reservoir) * (0.04 * dt).min(1.0);
            } else if !car.applied {
                car.cylinder = approach(car.cylinder, 0.0, 6.0, dt);
                car.reservoir += (car.brake_pipe - car.reservoir) * (0.04 * dt).min(1.0);
            }
        }
    }

    fn sub_step(&mut self, track: &dyn Track, dt: f64, controls: &Controls, weather: &Weather) {
        self.air_brakes(dt, controls);
        let n = self.cars.len();
        if n == 0 {
            return;
        }

        let mut drive = vec![0.0; n];
        let mut friction = vec![0.0; n];
        for i in 0..n {
            let (before, rest) = self.cars.split_at_mut(i);
            let _ = before;
            let (car, after) = rest.split_first_mut().unwrap();
            let at = track.at(car.position);
            let mass = car.mass();
            let weight = mass * G;
            let cosine = 1.0 / (1.0 + at.grade * at.grade).sqrt();
            let normal = weight * cosine;

            // Gravity along the grade.
            drive[i] -= weight * at.grade * cosine;

            // Resistance (Davis-style): bearings and rolling, flanges, air (more on the lead unit), curves.
            let v = car.speed;
            let relative_air = v + weather.wind_along * sign(if v == 0.0 { 1.0 } else { v });
            let mut resist = 0.0012 * normal
                + 130.0 * car.spec.axles as f64
                + 0.00009 * weight * v.abs()
                + 0.6 * car.spec.frontal_drag * (if i == 0 { 6.0 } else { 1.0 }) * relative_air * relative_air;
            if at.radius > 0.0 {
                let degree_of_curve = 1746.4 / at.radius; // degrees per 100 ft chord
                resist += 0.0004 * weight * degree_of_curve;
            }
            // Snow on the track: the lead unit packs it ahead and shoves it aside. The pressure it takes to pack snow
            // (~25 kPa fresh) grows as it piles deeper ahead of the pilot, over the ~10 ft the pilot and trucks meet,
            // plus the snow's own momentum flung aside; the cars behind run in the cut the lead made
            car.snow = weather.snow_on_track.as_ref().map_or(0.0, |f| f(car.position).max(0.0));
            car.film = weather.rail_film.as_ref().map_or(0.0, |f| clamp(f(car.position), 0.0, 1.0));
            if i == 0 && car.snow > 0.18 {
                let h = car.snow - 0.18; // above the rail heads (the flanges cut what's below)
                resist += 25.0e3 * (1.0 + h) * 3.0 * h + 0.5 * 150.0 * 3.0 * h * v * v;
            } else if car.snow > 0.02 {
                resist += 600.0 * car.snow.min(0.3) * car.spec.axles as f64; // the flanges ploughing the packed cut
            }
            // Water over the line: it pushes on the wheels, trucks and underframe standing in it (drag, 1/2 rho Cd A
            // v^2, A = about 10 ft wide by the depth from the ballast's top, the rail standing ~7 in above it); the
            // car ahead breaks it for the ones behind
            car.water = weather.water_over_rail.as_ref().map_or(-1.0, |f| f(&at.position));
            if car.water > -0.18 {
                let wetted = car.water + 0.18;
                resist += 0.5 * 1000.0 * 1.2 * 3.0 * wetted * v * v * (if i == 0 { 1.0 } else { 0.25 })
                    + 400.0 * wetted * car.spec.axles as f64;
            }

            // Brakes: the train brake, and on locomotives the independent too.
            let mut cylinder = car.cylinder;
            if car.handbrake {
                // a hand brake wound on holds about like a service application
                cylinder = cylinder.max(CYLINDER_FULL * 0.6);
            }
            if car.is_locomotive {
                cylinder = cylinder.max(controls.independent_brake * INDEPENDENT_FULL);
            }
            let gross_rail = if car.is_locomotive { mass } else { mass.max(129700.0) };
            // Shoe force times the shoe's friction (composition shoes, about 0.35).
            let mut brake =
                car.spec.brake_ratio * 0.35 * gross_rail * G * clamp(cylinder / CYLINDER_FULL, 0.0, 1.25);
            // the sander: by hand, or (a diesel) by the slip control for a while after a slip, while there's sand left
            if car.is_locomotive {
                if car.sand_left < 0.0 {
                    car.sand_left = car.loco.sand_capacity;
                }
                car.sanding_for = (car.sanding_for - dt).max(0.0);
                car.sanding = (controls.sand || car.sanding_for > 0.0) && car.sand_left > 0.0;
                if car.sanding {
                    car.sand_left = (car.sand_left - car.loco.sand_rate * dt).max(0.0);
                }
            }
            let grip = Self::adhesion(car, controls, weather) * normal;
            if brake > grip {
                brake = grip * 0.7; // the wheels slide: sliding friction is less than grip
            }
            car.brake_force = brake;

            // The locomotive: tractive effort or dynamic brake.
            car.tractive_effort = 0.0;
            car.slipping = false;
            car.drowned = car.is_locomotive
                && car.water > if car.steam.is_some() { STEAM_WATER_LIMIT } else { DIESEL_WATER_LIMIT };
            if car.drowned {
                // in too deep: no power (the motors are cut out, or the fire's drowned), only the brakes
            } else if car.is_locomotive && car.steam.is_some() {
                // Steam: the boiler and cylinders give the effort; only the drivers grip, and a steam engine's pulses
                // (two pushes a stroke on each side) make it slip sooner than a diesel.
                let steam = car.steam.as_mut().unwrap();
                let mut effort = steam.step(dt, &controls.steam, v);
                let driver_grip = grip * steam.spec().driver_weight_share * 0.95;
                if effort.abs() > driver_grip {
                    car.slipping = true;
                    effort = sign(effort) * driver_grip * 0.7;
                }
                car.tractive_effort = effort.abs();
                drive[i] += effort;
                // the tender behind gets lighter as coal and water are used
                if let Some(tender) = after.first_mut() {
                    if tender.is_tender {
                        tender.spec.load_mass = steam.tender_water() + steam.tender_coal();
                    }
                }
            } else if car.is_locomotive {
                let direction = controls.reverser as i32 as f64;
                let speed = v.abs();
                let throttle = clampi(controls.throttle, 0, 8) as f64;
                let wanted = if direction != 0.0 { throttle / 8.0 } else { 0.0 };
                car.power_share = approach(
                    car.power_share,
                    wanted,
                    if wanted > car.power_share { car.loco.load_up_rate } else { 0.5 },
                    dt,
                );
                if controls.throttle > 0 && direction != 0.0 {
                    let share = car.power_share;
                    let mut effort = (car.loco.max_tractive_effort * throttle / 8.0)
                        .min(car.loco.power * share / speed.max(0.5));
                    if effort > grip {
                        car.slipping = true;
                        effort = grip * car.loco.slip_cut; // the wheel slip control cuts power back
                        if car.loco.auto_sand {
                            car.sanding_for = 6.0; // and drops sand for a few seconds
                        }
                    }
                    car.tractive_effort = effort;
                    drive[i] += effort * direction;
                } else if controls.dynamic_brake > 0.0 && speed > 0.1 {
                    let peak = car.loco.dynamic_brake_force * (speed / 6.0).min(1.0);
                    let dynamic = controls.dynamic_brake * peak.min(car.loco.dynamic_brake_power / speed);
                    car.tractive_effort = -dynamic;
                    friction[i] += dynamic;
                }
            }
            friction[i] += resist + brake;
        }

        // Couplers: free inside their slack, then a stiff spring with damping.
        for i in 0..n.saturating_sub(1) {
            let (a, b) = {
                let (x, y) = self.cars.split_at_mut(i + 1);
                (&mut x[i], &y[0])
            };
            let gap = (a.position - b.position) - (a.spec.length + b.spec.length) * 0.5;
            let mut force = 0.0;
            if gap > COUPLER_SLACK {
                force = COUPLER_STIFFNESS * (gap - COUPLER_SLACK) + COUPLER_DAMPING * (a.speed - b.speed);
                force = force.max(0.0); // stretched: pulls a back and b on
            } else if gap < -COUPLER_SLACK {
                force = COUPLER_STIFFNESS * (gap + COUPLER_SLACK) + COUPLER_DAMPING * (a.speed - b.speed);
                force = force.min(0.0); // bunched: pushes a on and b back
            }
            a.coupler_force = force; // + is draft (pulling), - is buff (pushing)
            drive[i] -= force;
            drive[i + 1] += force;
        }

        // Move. Friction (brakes, resistance) can stop a car but never push it backwards.
        for (i, car) in self.cars.iter_mut().enumerate() {
            let mass = car.mass();
            let mut v = car.speed + drive[i] / mass * dt;
            let slow = friction[i] / mass * dt;
            if v.abs() <= slow {
                v = 0.0;
            } else {
                v -= sign(v) * slow;
            }
            car.speed = v;
            car.position += v * dt;
        }
    }
}

/// The easy controls: one speed lever and one brake, the same physics underneath. The lever asks for a speed; this
/// picks the throttle notch and dynamic brake to get there and hold it, like a careful driver would.
#[derive(Clone, Debug)]
pub struct EasyDriver {
    integral: f64,
    notch_hold: f64,
    notch: i32,
    /// holding her back on the train brake down a grade
    holding: bool,
    hold_brake: f64,
    last_speed: f64,
    /// the application when told to stop
    stop_brake: f64,
    /// seconds since the train brake was let off
    released: f64,
}

impl Default for EasyDriver {
    fn default() -> Self {
        Self {
            integral: 0.0,
            notch_hold: 0.0,
            notch: 0,
            holding: false,
            hold_brake: 0.0,
            last_speed: 0.0,
            stop_brake: 0.0,
            released: 100.0,
        }
    }
}

impl EasyDriver {
    pub fn new() -> Self {
        Self::default()
    }

    /// `target_speed` m/s (negative = backwards), `brake` 0..1 maps straight to the train brake.
    pub fn drive(&mut self, train: &Train, target_speed: f64, brake: f64, dt: f64) -> Controls {
        let mut c = Controls { train_brake: clamp(brake, 0.0, 1.0), ..Controls::default() };
        let v = train.speed();
        let direction = if target_speed > 0.05 {
            1.0
        } else if target_speed < -0.05 {
            -1.0
        } else {
            sign(v)
        };
        c.reverser = if direction > 0.0 {
            Reverser::Forward
        } else if direction < 0.0 {
            Reverser::Reverse
        } else {
            Reverser::Neutral
        };
        let steam = train.steam().is_some();
        let error = target_speed.abs() - v.abs();
        if target_speed.abs() < 0.05 || brake > 0.05 {
            self.integral = 0.0;
            self.notch = 0;
            c.dynamic_brake = if v.abs() > 1.0 && target_speed.abs() < 0.05 { 1.0 } else { 0.0 };
            // asked to stop while running: a service application as well (a steam engine has no dynamic brake at all)
            if target_speed.abs() < 0.05 && (v.abs() > 1.0 || self.stop_brake > 0.0) {
                // ... and more if she isn't slowing (a heavy train down a grade), up to a full service application
                let gaining = (v.abs() - self.last_speed) / dt.max(1e-3);
                self.stop_brake = self.stop_brake.max(if steam { 0.6 } else { 0.3 });
                if gaining > -0.15 {
                    self.stop_brake = (self.stop_brake + 0.05 * dt).min(1.0);
                }
                c.train_brake = c.train_brake.max(self.stop_brake);
            } else {
                self.stop_brake = 0.0;
            }
            self.last_speed = v.abs();
            return c;
        }
        self.integral = clamp(self.integral + error * dt * 0.08, -3.0, 6.0);
        let want = 1.2 * error + self.integral;
        // A careful driver moves the throttle one notch at a time and lets each one settle.
        self.notch_hold -= dt;
        let wanted = clampi(want.round() as i32, 0, 8);
        if self.notch_hold <= 0.0 && wanted != self.notch {
            self.notch += if wanted > self.notch { 1 } else { -1 };
            self.notch_hold = 1.5;
        }
        c.throttle = self.notch;
        if want < -1.0 && self.notch == 0 {
            c.dynamic_brake = clamp((-want - 1.0) / 4.0, 0.0, 1.0);
        }
        if steam {
            // Steam, the way a good engineer runs it: full gear to start, the cut-off notched up as she gathers speed,
            // the regulator doing the rest; the fireman keeps the boiler.
            c.throttle = 0;
            c.dynamic_brake = 0.0;
            let cut = clamp(0.75 - v.abs() / 26.0 * 0.5, 0.25, 0.75);
            c.steam.cutoff = if direction >= 0.0 { cut } else { -cut };
            c.steam.regulator = clamp(want / 6.0, 0.0, 1.0);
            c.steam.auto_fireman = true;
        }
        // Running away down a grade (a steam engine has no dynamic brake, and a diesel's can be too little for a heavy
        // train): the engineer sets the train brake and holds it, adding a little more if she still gains, and lets
        // it off once she's well under the speed asked for. Never let off and straight on again: the brake releases
        // all at once and the cars' reservoirs need time to recharge, so fanning it would run them out of air.
        let over = v.abs() - target_speed.abs();
        self.released += dt;
        if !self.holding && (over > 1.0 && (self.released > 40.0 || over > 2.0)) {
            self.holding = true;
            self.hold_brake = 0.12; // a light set first (the minimum reduction)
        }
        let gaining = (v.abs() - self.last_speed) / dt.max(1e-3);
        self.last_speed = v.abs();
        if self.holding {
            // more only while she's over and still gaining: it settles on just enough to hold her
            if over > 0.0 && gaining > 0.01 {
                self.hold_brake = (self.hold_brake + 0.008 * dt * (1.0 + 2.0 * over)).min(0.9);
            }
            if over < -2.2 {
                self.holding = false;
                self.hold_brake = 0.0;
                self.released = 0.0;
            }
        }
        if self.holding {
            c.train_brake = c.train_brake.max(self.hold_brake);
            c.throttle = 0;
            c.steam.regulator = 0.0;
        } else if self.released < 30.0 && over > -2.0 {
            // just let off: drift while the air recharges rather than open up again down the hill
            c.throttle = 0;
            c.steam.regulator = 0.0;
            self.integral = self.integral.min(0.0);
        }
        c
    }
}

// Ready-made rolling stock for the first build (our own designs, no real railroad's).

pub fn six_axle_diesel() -> CarSpec {
    CarSpec {
        name: "Six-axle AC road diesel".into(),
        length: 22.6,        // 74 ft
        empty_mass: 188000.0, // 415,000 lb
        axles: 6,
        frontal_drag: 8.0,
        brake_ratio: 0.10,
        ..CarSpec::default()
    }
}

pub fn six_axle_diesel_power() -> LocomotiveSpec {
    LocomotiveSpec::default()
}

pub fn boxcar(loaded: bool) -> CarSpec {
    CarSpec {
        name: "50 ft boxcar".into(),
        kind: "boxcar".into(),
        length: 17.4,
        empty_mass: 31000.0,
        load_mass: if loaded { 85000.0 } else { 0.0 },
        capacity: 85000.0,
        brake_ratio: 0.085,
        ..CarSpec::default()
    }
}

/// Our own 4-8-8-4 articulated freight steam engine (old era).
pub fn articulated_steam() -> CarSpec {
    CarSpec {
        name: "4-8-8-4 articulated steam".into(),
        length: 26.0,         // engine alone, 85 ft
        empty_mass: 350000.0, // 772,000 lb
        axles: 12,            // 2 leading, 8 driving, 2 trailing
        frontal_drag: 9.0,
        brake_ratio: 0.06, // steam engines brake lightly; the train does the work
        ..CarSpec::default()
    }
}

pub fn articulated_steam_spec() -> SteamSpec {
    SteamSpec::default()
}

/// Its twelve-wheel tender.
pub fn steam_tender() -> CarSpec {
    CarSpec {
        name: "Twelve-wheel tender".into(),
        length: 21.5,
        empty_mass: 75000.0,
        axles: 6,
        brake_ratio: 0.08,
        ..CarSpec::default()
    }
}

pub fn covered_hopper(loaded: bool) -> CarSpec {
    CarSpec {
        name: "Covered hopper".into(),
        kind: "covered hopper".into(),
        length: 18.0,
        empty_mass: 29000.0,
        load_mass: if loaded { 100000.0 } else { 0.0 },
        capacity: 100000.0, // 110 short tons (a 286,000 lb car)
        bulk: true,
        brake_ratio: 0.085,
        ..CarSpec::default()
    }
}
