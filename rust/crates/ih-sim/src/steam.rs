//! A steam locomotive's boiler, fire, cylinders and tender (Steam.h/.cpp).
//!
//! Our own giant 4-8-8-4 articulated freight engine (in the class of the biggest American steam): two engines (four
//! cylinders) under one huge boiler, a twelve-wheel tender. What makes steam steam:
//!   - the fire makes steam; the boiler holds it as pressure; working hard uses it faster than the fire can make it,
//!     so pressure falls; standing with a hot fire it rises until the safety valves lift
//!   - the regulator lets steam to the cylinders; the reverser's cut-off sets how much of each stroke takes steam:
//!     long cut-off pulls hard but drinks steam, short cut-off is how you run at speed
//!   - the boiler's water boils away; the injector puts water back (and cools the boiler a little); too low and the
//!     crown sheet is uncovered, the fusible plug melts, and the engine is dead
//!   - coal and water come from the tender and run out
//! The fireman (on by default) keeps the fire and the water for you; turn him off to do it yourself.
//!
//! SI units inside; pressures in psi, the water glass in percent, because that's what the gauges show.

use crate::math::{approach, clamp, PI};

const PSI_TO_PA: f64 = 6894.76;
/// how far boiler pressure moves for each kg of steam made or used
const PSI_PER_KG: f64 = 0.045;
/// steam lost to the cylinder clearance each stroke
const CLEARANCE_SHARE: f64 = 0.08;

/// Steam density, saturated, against gauge pressure (kg/m³): about 10.5 at 290 psi.
fn steam_density(psi: f64) -> f64 {
    0.034 * (psi.max(0.0) + 14.7)
}

/// Mean effective pressure as a share of steam chest pressure for a cut-off: steam for that part of the stroke,
/// expanding for the rest, never more than the 85% of the rated-tractive-effort rule.
fn mep_share(cutoff: f64) -> f64 {
    let c = clamp(cutoff.abs(), 0.10, 0.75);
    0.85f64.min(c * (1.0 + (1.0 / c).ln()) * 0.88)
}

#[derive(Clone, Debug, PartialEq)]
pub struct SteamSpec {
    /// articulated: two sets of cylinders and drivers
    pub engines: i32,
    /// m (24 in)
    pub cylinder_bore: f64,
    /// m (32 in)
    pub stroke: f64,
    /// m (70 in)
    pub driver_diameter: f64,
    /// psi, where the safety valves lift
    pub max_pressure: f64,
    /// kg of steam a second the boiler can make, flat out
    pub evaporation: f64,
    /// kg of water in the boiler at a full glass
    pub boiler_water: f64,
    /// kg (25,000 US gallons)
    pub tender_water: f64,
    /// kg
    pub tender_coal: f64,
    /// kg of coal for each kg of steam
    pub coal_per_steam: f64,
    /// kg of water a second
    pub injector_rate: f64,
    /// of the engine's weight, on the driving wheels
    pub driver_weight_share: f64,
}

impl Default for SteamSpec {
    fn default() -> Self {
        Self {
            engines: 2,
            cylinder_bore: 0.610,
            stroke: 0.813,
            driver_diameter: 1.778,
            max_pressure: 290.0,
            evaporation: 13.0,
            boiler_water: 21000.0,
            tender_water: 94600.0,
            tender_coal: 28000.0,
            coal_per_steam: 0.14,
            injector_rate: 16.0,
            driver_weight_share: 0.70,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SteamControls {
    /// 0..1, the throttle
    pub regulator: f64,
    /// -0.75 .. +0.75: reverser, forward or back, and how much of the stroke
    pub cutoff: f64,
    /// 0..1, how hard the fire is worked (stoker and blower)
    pub firing: f64,
    pub injector: bool,
    /// the fireman keeps the fire and the water
    pub auto_fireman: bool,
    pub whistle: bool,
    /// open to clear water when starting (loses steam)
    pub cylinder_cocks: bool,
}

impl Default for SteamControls {
    fn default() -> Self {
        Self {
            regulator: 0.0,
            cutoff: 0.0,
            firing: 0.5,
            injector: false,
            auto_fireman: true,
            whistle: false,
            cylinder_cocks: false,
        }
    }
}

#[derive(Clone, Debug)]
pub struct SteamEngine {
    spec: SteamSpec,
    pressure: f64,
    chest: f64,
    glass: f64,
    fire: f64,
    tender_water: f64,
    tender_coal: f64,
    use_: f64,
    safety: bool,
    dead: bool,
    fire_injector: bool,
}

impl Default for SteamEngine {
    fn default() -> Self {
        Self::new(SteamSpec::default())
    }
}

impl SteamEngine {
    pub fn new(spec: SteamSpec) -> Self {
        Self {
            tender_water: spec.tender_water,
            tender_coal: spec.tender_coal,
            spec,
            pressure: 270.0,
            chest: 0.0,
            glass: 75.0,
            fire: 0.55,
            use_: 0.0,
            safety: false,
            dead: false,
            fire_injector: false,
        }
    }

    // the gauges
    /// psi
    pub fn boiler_pressure(&self) -> f64 {
        self.pressure
    }
    /// psi
    pub fn steam_chest(&self) -> f64 {
        self.chest
    }
    /// percent
    pub fn water_glass(&self) -> f64 {
        self.glass
    }
    /// 0..1
    pub fn fire_heat(&self) -> f64 {
        self.fire
    }
    /// kg
    pub fn tender_water(&self) -> f64 {
        self.tender_water
    }
    /// kg
    pub fn tender_coal(&self) -> f64 {
        self.tender_coal
    }
    pub fn safety_valves(&self) -> bool {
        self.safety
    }
    pub fn low_water(&self) -> bool {
        self.glass < 20.0
    }
    /// the fusible plug went
    pub fn dead(&self) -> bool {
        self.dead
    }
    /// kg/s to the cylinders
    pub fn steam_use(&self) -> f64 {
        self.use_
    }
    pub fn spec(&self) -> &SteamSpec {
        &self.spec
    }

    /// N, rated at 85% of boiler pressure
    pub fn starting_effort(&self) -> f64 {
        let s = &self.spec;
        let d = s.cylinder_bore;
        s.engines as f64 * 0.85 * s.max_pressure * PSI_TO_PA * d * d * s.stroke / s.driver_diameter
    }

    /// Moves the boiler on by dt at this speed (m/s along the track); returns the tractive effort in newtons (signed
    /// with the reverser).
    pub fn step(&mut self, dt: f64, c: &SteamControls, speed: f64) -> f64 {
        if self.dead {
            // The fusible plug has gone: the fire is out, the boiler loses its steam.
            self.fire = approach(self.fire, 0.0, 0.05, dt);
            self.pressure = approach(self.pressure, 0.0, 4.0, dt);
            self.chest = self.chest.min(self.pressure);
            self.safety = false;
            self.use_ = 0.0;
            return 0.0;
        }
        let s = self.spec.clone();

        // The fireman: works the fire to hold the pressure just under the safety valves, and keeps the glass up.
        let mut firing = c.firing;
        let mut injector = c.injector;
        if c.auto_fireman {
            let demand = self.use_ / s.evaporation;
            firing = clamp(0.30 + (s.max_pressure - 12.0 - self.pressure) / 50.0 + demand * 0.7, 0.12, 1.0);
            if self.glass < 68.0 {
                self.fire_injector = true;
            }
            if self.glass > 80.0 {
                self.fire_injector = false;
            }
            injector = self.fire_injector;
        }

        // The fire comes up slowly and dies down slower; no coal, no fire.
        if self.tender_coal <= 0.0 {
            firing = 0.0;
        }
        self.fire = approach(self.fire, firing, if firing > self.fire { 1.0 / 45.0 } else { 1.0 / 90.0 }, dt);
        let made = s.evaporation * self.fire; // kg/s of steam
        self.tender_coal = (self.tender_coal - made * s.coal_per_steam * dt).max(0.0);

        // Steam to the cylinders: the chest follows the regulator; each turn of the drivers fills each cylinder twice
        // (double acting) for the cut-off share of the stroke.
        let chest_wanted = self.pressure * clamp(c.regulator, 0.0, 1.0).powf(0.6);
        self.chest = approach(self.chest, chest_wanted, 120.0, dt);
        let revs = speed.abs() / (PI * s.driver_diameter);
        let fill = PI / 4.0 * s.cylinder_bore * s.cylinder_bore * s.stroke * (c.cutoff.abs() + CLEARANCE_SHARE);
        self.use_ = revs * 4.0 * s.engines as f64 * fill * steam_density(self.chest)
            * if c.cylinder_cocks { 1.15 } else { 1.0 };
        if c.regulator <= 0.001 {
            self.use_ = 0.0;
        }

        // The injector: water from the tender into the boiler, cooling it a little.
        let mut injected = 0.0;
        if injector && self.tender_water > 0.0 {
            injected = s.injector_rate.min(self.tender_water / dt.max(1e-6));
            self.tender_water = (self.tender_water - injected * dt).max(0.0);
        }

        // The boiler: pressure from what's made against what's used; the safety valves hold the top.
        self.pressure += (made - self.use_ - injected * 0.12) * PSI_PER_KG * dt;
        self.safety = self.pressure >= s.max_pressure - 0.5 && made > self.use_;
        self.pressure = clamp(self.pressure, 0.0, s.max_pressure);
        self.chest = self.chest.min(self.pressure);

        // The water glass: down as it boils, up with the injector. Too low and the crown sheet is bare.
        self.glass = clamp(self.glass + (injected - made) / s.boiler_water * 100.0 * dt, 0.0, 100.0);
        if self.glass < 5.0 {
            self.dead = true;
            return 0.0;
        }

        // Tractive effort: chest pressure through the cylinders, falling off with speed as the steam can't get in and
        // out fast enough.
        if c.regulator <= 0.001 || c.cutoff.abs() < 0.05 {
            return 0.0;
        }
        let d = s.cylinder_bore;
        let slowing = 1.0 / (1.0 + (speed.abs() / 24.0).powf(1.7));
        let mut effort = s.engines as f64 * self.chest * PSI_TO_PA * mep_share(c.cutoff) * slowing * d * d * s.stroke
            / s.driver_diameter;
        if c.cylinder_cocks {
            effort *= 0.9;
        }
        if c.cutoff > 0.0 {
            effort
        } else {
            -effort
        }
    }
}
