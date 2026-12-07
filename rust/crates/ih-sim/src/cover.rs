//! Iron Horizon's living ground cover (Cover.h/.cpp; the "living ground" plan, Dec 2 2026): how much grass stands at
//! every spot, and how it comes back. The baked grass map (Tools/make_grass.py) says how much grass each spot holds
//! when left alone; where something happens (a bucket digs, gravel is poured, wheels and feet trample) fine patches of
//! 0.5 m cells remember what's left, and the grass grows back toward what the spot holds: quickly in the growing
//! season, not at all in winter. Growth is worked out from the time that has passed, not stepped each frame, so the
//! whole map costs nothing until something happens.

use std::collections::HashMap;
use std::sync::OnceLock;

use crate::math::{clamp, clampi};

/// The day's growth, 0..1: nothing from mid-November to late March, rising through April and May, full from June to
/// August, slowing through September and October (a mid-latitude mountain meadow).
fn growth_on_day(day_of_year: f64) -> f64 {
    let d = day_of_year % 365.0; // fmod
    let ramp = |t: f64| {
        let t = clamp(t, 0.0, 1.0);
        t * t * (3.0 - 2.0 * t)
    };
    ramp((d - 85.0) / 60.0) * (1.0 - ramp((d - 245.0) / 75.0))
}

/// growing_days from day 0 to each day of the year, so any span is a lookup.
struct GrowthTable {
    cumulative: [f64; 366],
    year: f64,
}

impl GrowthTable {
    fn new() -> Self {
        let mut cumulative = [0.0; 366];
        for d in 0..365 {
            let df = d as f64;
            // the day's growth, by Simpson's rule
            cumulative[d + 1] = cumulative[d]
                + (growth_on_day(df) + 4.0 * growth_on_day(df + 0.5) + growth_on_day(df + 1.0)) / 6.0;
        }
        Self { year: cumulative[365], cumulative }
    }
    fn upto(&self, day: f64) -> f64 {
        let years = (day / 365.0).floor();
        let d = day - years * 365.0;
        let i = (d as i32).min(364) as usize;
        years * self.year + self.cumulative[i] + (self.cumulative[i + 1] - self.cumulative[i]) * (d - i as f64)
    }
}

fn table() -> &'static GrowthTable {
    static T: OnceLock<GrowthTable> = OnceLock::new();
    T.get_or_init(GrowthTable::new)
}

const CELLS: usize = (Cover::CHUNK_CELLS * Cover::CHUNK_CELLS) as usize;

#[derive(Clone, Debug)]
struct Chunk {
    /// when `left` was last brought up to date
    day: f64,
    /// 0..1 of the potential standing then
    left: Box<[f32; CELLS]>,
}

/// An area changed (for redrawing).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Change {
    pub x: f64,
    pub y: f64,
    pub radius: f64,
}

#[derive(Clone, Debug)]
pub struct Cover {
    base: Vec<u8>,
    n: i32,
    ox: f64,
    oy: f64,
    cell: f64,
    day: f64,
    chunks: HashMap<(i32, i32), Chunk>,
    changes: Vec<Change>,
}

impl Default for Cover {
    fn default() -> Self {
        Self { base: vec![], n: 0, ox: 0.0, oy: 0.0, cell: 1.0, day: 172.0, chunks: HashMap::new(), changes: vec![] }
    }
}

impl Cover {
    /// a patch: 32 x 32 fine cells
    pub const CHUNK_CELLS: i32 = 32;
    /// m
    pub const FINE_CELL: f64 = 0.5;
    pub const CHUNK_SIZE: f64 = Self::CHUNK_CELLS as f64 * Self::FINE_CELL;
    /// How fast bare ground greens over, per day at the height of the growing season: the share of what's missing that
    /// comes back each day (about half in two weeks, most in six; real meadow grass from roots and seed).
    pub const PEAK_GROWTH: f64 = 0.05;

    pub fn new() -> Self {
        Self::default()
    }

    /// The baked map: n x n cells of `cell` m from (ox, oy), 0..255 how much grass each holds.
    pub fn set_base(&mut self, map: &[u8], n: i32, ox: f64, oy: f64, cell: f64) {
        self.base = map.to_vec();
        self.n = if n > 0 && map.len() >= (n as usize) * (n as usize) { n } else { 0 };
        self.ox = ox;
        self.oy = oy;
        self.cell = if cell > 0.0 { cell } else { 1.0 };
    }
    pub fn has_base(&self) -> bool {
        self.n > 0
    }

    /// Game time, in days since 1 January of year 0 (day 172 is midsummer).
    pub fn set_day(&mut self, day: f64) {
        self.day = day;
    }
    pub fn day(&self) -> f64 {
        self.day
    }

    /// Growing-season days between two times: the integral of the day's growth (1 at the height of summer, 0 in
    /// winter) from a to b.
    pub fn growing_days(a: f64, b: f64) -> f64 {
        if b > a {
            table().upto(b) - table().upto(a)
        } else {
            0.0
        }
    }

    fn regrown(left: f64, growing_days: f64) -> f64 {
        1.0 - (1.0 - left) * (-Self::PEAK_GROWTH * growing_days).exp()
    }

    /// How much the spot holds when left alone, 0..1 (the baked map).
    pub fn potential(&self, x: f64, y: f64) -> f64 {
        if self.n == 0 {
            return 1.0;
        }
        let i = ((x - self.ox) / self.cell).floor() as i32;
        let j = ((y - self.oy) / self.cell).floor() as i32;
        if i < 0 || j < 0 || i >= self.n || j >= self.n {
            return 0.0;
        }
        self.base[j as usize * self.n as usize + i as usize] as f64 / 255.0
    }

    /// How much of the spot's grass stands now, 0..1 of a full meadow.
    pub fn grass(&self, x: f64, y: f64) -> f64 {
        let potential = self.potential(x, y);
        let cx = (x / Self::CHUNK_SIZE).floor() as i32;
        let cy = (y / Self::CHUNK_SIZE).floor() as i32;
        let Some(chunk) = self.chunks.get(&(cx, cy)) else { return potential };
        let i = clampi(((x - cx as f64 * Self::CHUNK_SIZE) / Self::FINE_CELL) as i32, 0, Self::CHUNK_CELLS - 1);
        let j = clampi(((y - cy as f64 * Self::CHUNK_SIZE) / Self::FINE_CELL) as i32, 0, Self::CHUNK_CELLS - 1);
        potential
            * Self::regrown(
                chunk.left[(j * Self::CHUNK_CELLS + i) as usize] as f64,
                Self::growing_days(chunk.day, self.day),
            )
    }

    /// the patch, brought up to now (made if new)
    fn touch(&mut self, cx: i32, cy: i32) -> &mut Chunk {
        let day = self.day;
        let c = self.chunks.entry((cx, cy)).or_insert_with(|| Chunk { day: f64::NAN, left: Box::new([1.0; CELLS]) });
        if !c.day.is_nan() {
            let g = Self::growing_days(c.day, day);
            for v in c.left.iter_mut() {
                *v = Self::regrown(*v as f64, g) as f32;
            }
        }
        c.day = day;
        c
    }

    fn for_cells(&mut self, x: f64, y: f64, radius: f64, mut f: impl FnMut(&mut f32, f64)) {
        let fc = Self::FINE_CELL;
        let i0 = ((x - radius) / fc).floor() as i32;
        let i1 = ((x + radius) / fc).floor() as i32;
        let j0 = ((y - radius) / fc).floor() as i32;
        let j1 = ((y + radius) / fc).floor() as i32;
        let cc = Self::CHUNK_CELLS;
        for j in j0..=j1 {
            for i in i0..=i1 {
                let px = (i as f64 + 0.5) * fc - x;
                let py = (j as f64 + 0.5) * fc - y;
                let d = (px * px + py * py).sqrt();
                if d > radius {
                    continue;
                }
                let cx = (i as f64 / cc as f64).floor() as i32;
                let cy = (j as f64 / cc as f64).floor() as i32;
                let c = self.touch(cx, cy);
                f(&mut c.left[((j - cy * cc) * cc + (i - cx * cc)) as usize], d / radius.max(1e-6));
            }
        }
        self.changes.push(Change { x, y, radius });
    }

    /// Bare soil within the radius (dug, or buried by poured material).
    pub fn clear(&mut self, x: f64, y: f64, radius: f64) {
        self.for_cells(x, y, radius, |left, _| *left = 0.0);
    }

    /// Trampled or driven over: this share of what stands is flattened and dies back (0..1).
    pub fn trample(&mut self, x: f64, y: f64, radius: f64, amount: f64) {
        // hardest in the middle of the track or footprint, less at its edges
        self.for_cells(x, y, radius, |left, r| *left *= (1.0 - clamp(amount, 0.0, 1.0) * (1.0 - 0.5 * r)) as f32);
    }

    /// The areas changed since the last call (centre x, y and radius), for redrawing.
    pub fn take_changes(&mut self) -> Vec<Change> {
        std::mem::take(&mut self.changes)
    }

    /// Whether any patch lies within this box (its grass can still be growing back).
    pub fn any_patch_in(&self, x0: f64, y0: f64, x1: f64, y1: f64) -> bool {
        let cx0 = (x0 / Self::CHUNK_SIZE).floor() as i32;
        let cx1 = (x1 / Self::CHUNK_SIZE).floor() as i32;
        let cy0 = (y0 / Self::CHUNK_SIZE).floor() as i32;
        let cy1 = (y1 / Self::CHUNK_SIZE).floor() as i32;
        self.chunks.keys().any(|&(cx, cy)| cx >= cx0 && cx <= cx1 && cy >= cy0 && cy <= cy1)
    }

    pub fn patches(&self) -> usize {
        self.chunks.len()
    }
}
