//! The water caught in the land's closed hollows (Ponds.h/.cpp; Dec 4, the owner: "water that gets trapped in areas
//! makes new ponds, possibly eventually a lake if it lasts long enough"; "everything has to be based off of realism").
//!
//! Each hollow (Tools/make_flood_map.py) keeps its own water, by volume:
//!   in:   rain falling on its water, and the run-off from the ground that drains into it
//!   out:  evaporation and soaking into the ground from its water's surface; and once it's full to the brim, the rest
//!         spills over and runs on downstream (take_spilled)
//! Its level follows from the shape of the hollow (water area and volume at 17 levels, bottom to brim). So a small
//! hollow under a big slope fills in one storm and dries in a few days; a wide basin with little ground round it takes
//! many storms to fill and then holds its water as a lake through dry spells.

use crate::math::clamp;

pub const LEVELS: usize = 17;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Basin {
    /// m: where it spills over
    pub brim: f32,
    /// and its lowest point
    pub bottom: f32,
    /// m^2 of ground draining into it (itself included)
    pub catchment: f32,
    /// m^2 of water surface at each level, bottom to brim
    pub area: [f32; LEVELS],
    /// m^3 held at each level
    pub volume: [f32; LEVELS],
}

/// where the water stands as a fraction 0..LEVELS-1 of the table
fn index(b: &Basin, water: f64) -> f64 {
    if water <= 0.0 {
        return 0.0;
    }
    for k in 1..LEVELS {
        if water <= b.volume[k] as f64 {
            let span = 1e-9f64.max((b.volume[k] - b.volume[k - 1]) as f64);
            return (k - 1) as f64 + (water - b.volume[k - 1] as f64) / span;
        }
    }
    (LEVELS - 1) as f64
}

#[derive(Clone, Debug, Default)]
pub struct Ponds {
    basins: Vec<Basin>,
    water: Vec<f64>,
    drawn: Vec<f32>,
    spilled: f64,
    version: u32,
}

impl Ponds {
    pub fn new() -> Self {
        Self::default()
    }

    /// reads Assets/World/ponds.bin ("IHPD", version 1); false if it isn't one
    pub fn load(&mut self, data: &[u8]) -> bool {
        if data.len() < 12 || &data[0..4] != b"IHPD" {
            return false;
        }
        let i32_at = |p: usize| i32::from_le_bytes(data[p..p + 4].try_into().unwrap());
        let f32_at = |p: usize| f32::from_le_bytes(data[p..p + 4].try_into().unwrap());
        let version = i32_at(4);
        let count = i32_at(8);
        let each = 4 * (3 + 2 * LEVELS);
        if version != 1 || count < 0 || data.len() < 12 + each * count as usize {
            return false;
        }
        self.basins = vec![Basin::default(); count as usize];
        self.water = vec![0.0; count as usize];
        self.drawn.clear();
        let mut p = 12;
        for b in &mut self.basins {
            b.brim = f32_at(p);
            b.bottom = f32_at(p + 4);
            b.catchment = f32_at(p + 8);
            for k in 0..LEVELS {
                b.area[k] = f32_at(p + 12 + 4 * k);
                b.volume[k] = f32_at(p + 12 + 4 * LEVELS + 4 * k);
            }
            p += each;
        }
        self.version += 1;
        true
    }

    pub fn add(&mut self, basin: Basin) {
        self.basins.push(basin);
        self.water.push(0.0);
    }

    pub fn count(&self) -> i32 {
        self.basins.len() as i32
    }
    pub fn at(&self, i: i32) -> &Basin {
        &self.basins[i as usize]
    }
    pub fn water(&self, i: i32) -> f64 {
        self.water[i as usize]
    }
    pub fn capacity(&self, i: i32) -> f64 {
        self.basins[i as usize].volume[LEVELS - 1] as f64
    }

    pub fn set_water(&mut self, i: i32, m3: f64) {
        self.water[i as usize] = clamp(m3, 0.0, self.capacity(i));
        self.version += 1;
    }

    /// fill every hollow to this share of its brim-full volume (0 dry, 1 full)
    pub fn fill_all(&mut self, share: f64) {
        for i in 0..self.count() {
            self.water[i as usize] = self.capacity(i) * clamp(share, 0.0, 1.0);
        }
        self.version += 1;
    }

    /// the water's surface, m (below the bottom when it's dry)
    pub fn level(&self, i: i32) -> f32 {
        let b = &self.basins[i as usize];
        if self.water[i as usize] <= 0.0 {
            return b.bottom - 1.0;
        }
        let t = index(b, self.water[i as usize]) / (LEVELS - 1) as f64;
        (b.bottom as f64 + (b.brim - b.bottom) as f64 * t) as f32
    }

    pub fn area(&self, i: i32) -> f64 {
        let b = &self.basins[i as usize];
        let x = index(b, self.water[i as usize]);
        let k = (x as i32).min(LEVELS as i32 - 2) as usize;
        // a hollow's water is never less than a puddle's worth of area while there's any
        let a = b.area[k] as f64 + (b.area[k + 1] - b.area[k]) as f64 * (x - k as f64);
        if self.water[i as usize] > 0.0 {
            a.max(1.0)
        } else {
            0.0
        }
    }

    /// runoff: m/s of water running off the ground (Weather); rain: m/s falling; loss: m/s taken from water surfaces by
    /// the sun and the soil
    pub fn step(&mut self, dt: f64, runoff: f64, rain: f64, loss: f64) {
        if self.drawn.len() != self.basins.len() {
            self.drawn = vec![-1e9; self.basins.len()];
        }
        let mut moved = false;
        for i in 0..self.basins.len() {
            let b = self.basins[i];
            let wet = self.area(i as i32);
            // the run-off from the ground round it, the rain on its own water, less what the sun and soil take back
            let mut w = self.water[i] + (runoff * 0.0f64.max(b.catchment as f64 - wet) + (rain - loss) * wet) * dt;
            // a dry hollow loses what falls into it the same way, while it's still just damp ground
            w = w.max(0.0);
            let cap = b.volume[LEVELS - 1] as f64;
            if w > cap {
                self.spilled += w - cap;
                w = cap;
            }
            self.water[i] = w;
            let level = self.level(i as i32);
            if (level - self.drawn[i]).abs() > 0.006 {
                self.drawn[i] = level;
                moved = true;
            }
        }
        if moved {
            self.version += 1;
        }
    }

    /// m^3 spilled over brims since the last call (it runs on downstream)
    pub fn take_spilled(&mut self) -> f64 {
        std::mem::take(&mut self.spilled)
    }

    /// hollows holding water
    pub fn wet(&self) -> i32 {
        self.water.iter().filter(|&&w| w > 0.0).count() as i32
    }

    /// and those brim-full
    pub fn full(&self) -> i32 {
        self.water
            .iter()
            .zip(&self.basins)
            .filter(|(w, b)| **w >= b.volume[LEVELS - 1] as f64 - 1e-6)
            .count() as i32
    }

    /// bumps each time the levels change enough to draw again (by a quarter inch somewhere)
    pub fn version(&self) -> u32 {
        self.version
    }
}
