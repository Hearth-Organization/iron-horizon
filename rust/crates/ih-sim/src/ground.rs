//! Iron Horizon's real ground (Ground.h/.cpp, plan item 10): the ground as a 3D volume of real materials, not a height
//! map. Each cell holds one material, how full it is, how wet and how packed. Material can be poured and dug; it falls
//! when nothing holds it up, slides until its slopes are no steeper than it can stand, cohesive soil and snow hold a
//! vertical cut up to their own critical height, snow packs down under load, water turns soil to mud.
//!
//! The cells keep `f32` like the C++ (the GPU side will too), and every sum mixes `f32` and `f64` exactly as the C++
//! promotes them, so the two agree to the last bit.

use crate::math::clamp;

const G: f64 = 9.81;
const PI: f64 = 3.14159265358979323846;
/// dumped or fallen material keeps almost none of its cohesion
const LOOSE_BOND: f32 = 0.03;

#[repr(u8)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash)]
pub enum Material {
    #[default]
    Air,
    Bedrock,
    Rock,
    Gravel,
    Dirt,
    Sand,
    Mud,
    Snow,
    /// the yards' piles (Dec 7)
    Coal,
    Ore,
}

impl Material {
    pub const COUNT: usize = 10;
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct MaterialInfo {
    pub name: &'static str,
    /// kg/m^3 as laid (bulk); snow's is fresh snow
    pub density: f64,
    /// angle of repose dry, degrees: the steepest slope loose material stands at
    pub repose: f64,
    /// the same when damp (capillary cohesion holds sand steeper)
    pub repose_wet: f64,
    /// and soaked through (it flows)
    pub repose_soaked: f64,
    /// Pa, dry: lets a cut stand vertical up to 4c/(rho g) (Rankine's critical height)
    pub cohesion: f64,
    /// never falls or slides (bedrock, rock)
    pub solid: bool,
    /// packed as far as it goes (snow to firn and ice; soil compacts a little)
    pub max_density: f64,
}

const fn mi(
    name: &'static str,
    density: f64,
    repose: f64,
    repose_wet: f64,
    repose_soaked: f64,
    cohesion: f64,
    solid: bool,
    max_density: f64,
) -> MaterialInfo {
    MaterialInfo { name, density, repose, repose_wet, repose_soaked, cohesion, solid, max_density }
}

// Real figures (bulk, as laid): angles of repose and cohesion from soil mechanics and snow science tables.
const TABLE: [MaterialInfo; Material::COUNT] = [
    //  name       density repose wet  soaked cohesion solid  maxDensity
    mi("air", 0.0, 0.0, 0.0, 0.0, 0.0, false, 0.0),
    mi("bedrock", 2700.0, 90.0, 90.0, 90.0, 1.0e7, true, 2700.0),
    mi("rock", 2650.0, 90.0, 90.0, 90.0, 5.0e6, true, 2650.0),
    mi("gravel", 1700.0, 40.0, 40.0, 33.0, 0.0, false, 1900.0),
    mi("dirt", 1400.0, 35.0, 40.0, 15.0, 1.0e4, false, 1650.0),
    mi("sand", 1600.0, 34.0, 40.0, 15.0, 0.0, false, 1750.0),
    mi("mud", 1800.0, 12.0, 12.0, 6.0, 800.0, false, 1900.0),
    mi("snow", 100.0, 38.0, 30.0, 10.0, 300.0, false, 600.0),
    mi("coal", 850.0, 38.0, 40.0, 30.0, 0.0, false, 1000.0), // run-of-mine bituminous, as piled
    mi("ore", 2300.0, 36.0, 38.0, 30.0, 0.0, false, 2500.0), // crushed iron ore
];

pub fn info(m: Material) -> &'static MaterialInfo {
    &TABLE[m as usize]
}

fn lerp(a: f64, b: f64, t: f64) -> f64 {
    a + (b - a) * t
}

/// libstdc++'s three-argument std::hypot (scaled by the largest, so the C++'s digs cut the same cells).
fn hypot3(x: f64, y: f64, z: f64) -> f64 {
    let (x, y, z) = (x.abs(), y.abs(), z.abs());
    let a = if x < y {
        if y < z {
            z
        } else {
            y
        }
    } else if x < z {
        z
    } else {
        x
    };
    if a != 0.0 {
        a * ((x / a) * (x / a) + (y / a) * (y / a) + (z / a) * (z / a)).sqrt()
    } else {
        0.0
    }
}

/// One cell of the volume.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Cell {
    pub material: Material,
    /// 0..1 of the cell's volume, as laid
    pub fill: f32,
    /// 0 dry .. 1 soaked
    pub water: f32,
    /// kg/m^3 now (packing raises it and the fill drops to keep the mass)
    pub density: f32,
    /// 0 loose (just dumped or fallen) .. 1 in place: how much of its cohesion it has
    pub bond: f32,
}

impl Default for Cell {
    fn default() -> Self {
        Self { material: Material::Air, fill: 0.0, water: 0.0, density: 0.0, bond: 1.0 }
    }
}

// the grains running water carries, and what each needs (the Hjulström curve, and fall speeds in still water)
struct Grain {
    material: Material,
    erode: f64,
    settle: f64,
    fall: f64,
    soak: f64,
}
//                                                erodes above  settles below  falls (m/s)  soaks in (m/s)
const GRAINS_TABLE: [Grain; 4] = [
    Grain { material: Material::Gravel, erode: 0.90, settle: 0.60, fall: 0.30, soak: 1.0e-4 }, // coarse: hard to move, drops first
    Grain { material: Material::Sand, erode: 0.25, settle: 0.12, fall: 0.05, soak: 2.0e-5 }, // the easiest to pick up
    Grain { material: Material::Dirt, erode: 0.45, settle: 0.02, fall: 0.002, soak: 3.0e-6 }, // cohesive: needs more, then stays up
    Grain { material: Material::Mud, erode: 0.30, settle: 0.01, fall: 0.0005, soak: 1.0e-7 }, // clay: sealed, settles only in still water
];
const GRAINS: usize = 4;
fn grain_of(m: Material) -> Option<usize> {
    GRAINS_TABLE.iter().position(|g| g.material == m)
}
fn soak_rate(m: Material) -> f64 {
    match grain_of(m) {
        Some(g) => GRAINS_TABLE[g].soak,
        None => {
            if m == Material::Snow {
                1.0e-5
            } else {
                0.0 // rock and bedrock shed it all
            }
        }
    }
}
/// a natural channel with stones and weeds
const MANNING: f64 = 0.035;
/// m/s of bed taken per m/s the flow runs above what the grain holds against
const PICK_UP: f64 = 1.0e-4;

fn empty(c: &Cell) -> bool {
    c.material == Material::Air || c.fill <= 1e-6
}

/// Moves up to `amount` of a cell's fill to another cell of the same material (or an empty one); returns moved.
/// loosen: it fell or slid (and lost its bond); settling down into its own column's room keeps it.
fn move_fill(from: &mut Cell, to: &mut Cell, amount: f32, loosen: bool) -> f32 {
    // amount is in fill of `from`. Into a partly full cell of another material it mixes in: the cell keeps the material
    // there's more of, at the density that keeps the mass of both (snow shoved into dirt is dirty dirt).
    if to.material != Material::Air && to.fill > 1e-6 && info(to.material).solid {
        return 0.0;
    }
    if to.material == Material::Air || to.fill <= 1e-6 {
        to.material = from.material;
        to.fill = 0.0;
        to.density = from.density;
        to.water = from.water;
        to.bond = if loosen { 0.0 } else { from.bond };
    }
    let room = 1.0f32 - to.fill;
    let m = amount.min(from.fill).min(room);
    if m <= 0.0 {
        return 0.0;
    }
    // mix the state by volume (and the material, if two meet)
    let total = to.fill + m;
    if to.material != from.material && m > to.fill {
        to.material = from.material;
    }
    to.density = (to.density * to.fill + from.density * m) / total;
    to.water = (to.water * to.fill + from.water * m) / total;
    to.bond = (to.bond * to.fill + (if loosen { LOOSE_BOND } else { from.bond }) * m) / total; // moving loosens it
    to.fill = total;
    from.fill -= m;
    if from.fill <= 1e-6 {
        *from = Cell::default();
    }
    m
}

#[derive(Clone, Debug)]
pub struct Ground {
    nx: i32,
    ny: i32,
    nz: i32,
    cell: f64,
    cells: Vec<Cell>,
    // the water on the surface (m per column), its speed (m/s), and what it carries (kg per column, by grain: gravel,
    // sand, dirt, mud)
    water: Vec<f64>,
    speed: Vec<f64>,
    sed: [Vec<f64>; GRAINS],
    soaked: f64,
    water_out: f64,
    sed_out: f64,
    open_edges: bool,
}

impl Ground {
    pub fn new(nx: i32, ny: i32, nz: i32, cell: f64) -> Self {
        Self {
            nx,
            ny,
            nz,
            cell,
            cells: vec![Cell::default(); (nx as usize) * (ny as usize) * (nz as usize)],
            water: vec![],
            speed: vec![],
            sed: Default::default(),
            soaked: 0.0,
            water_out: 0.0,
            sed_out: 0.0,
            open_edges: true,
        }
    }

    pub fn nx(&self) -> i32 {
        self.nx
    }
    pub fn ny(&self) -> i32 {
        self.ny
    }
    pub fn nz(&self) -> i32 {
        self.nz
    }
    pub fn cell_size(&self) -> f64 {
        self.cell
    }

    fn index(&self, i: i32, j: i32, k: i32) -> usize {
        ((k * self.ny + j) * self.nx + i) as usize
    }
    pub fn at(&self, i: i32, j: i32, k: i32) -> &Cell {
        &self.cells[self.index(i, j, k)]
    }
    pub fn at_mut(&mut self, i: i32, j: i32, k: i32) -> &mut Cell {
        let n = self.index(i, j, k);
        &mut self.cells[n]
    }
    /// Two different cells at once (for moving material between them).
    fn pair(&mut self, a: usize, b: usize) -> (&mut Cell, &mut Cell) {
        assert_ne!(a, b);
        if a < b {
            let (x, y) = self.cells.split_at_mut(b);
            (&mut x[a], &mut y[0])
        } else {
            let (x, y) = self.cells.split_at_mut(a);
            (&mut y[0], &mut x[b])
        }
    }

    /// The steepest slope a material stands at in its state, degrees.
    pub fn repose_angle(c: &Cell) -> f64 {
        let info = info(c.material);
        if c.water < 0.5 {
            return lerp(info.repose, info.repose_wet, c.water as f64 / 0.5);
        }
        lerp(info.repose_wet, info.repose_soaked, (c.water as f64 - 0.5) / 0.5)
    }

    /// The highest vertical cut a material holds, m (Rankine: 4c / (rho g), with damp sand's apparent cohesion).
    pub fn critical_height(c: &Cell) -> f64 {
        let info = info(c.material);
        if info.solid {
            return 1.0e9;
        }
        let mut cohesion = info.cohesion;
        let water = c.water as f64;
        match c.material {
            Material::Sand => {
                // dry sand has none; damp sand holds a little (a sandcastle), soaked none: water holds it, not bonding,
                // so even just-dumped damp sand has it
                let capillary =
                    1500.0 * (PI * 1.0f64.min(water / 0.6)).sin() * (if c.water < 0.6 { 1.0 } else { 0.0 });
                let rho = if c.density > 0.0 { c.density as f64 } else { info.density };
                return 4.0 * capillary / (rho * G);
            }
            Material::Dirt => {
                // softens as it wets
                cohesion *= (1.0 - water) * (1.0 - water);
            }
            Material::Snow => {
                // packed snow is far stronger than fresh: about as the square of its density
                cohesion *= (c.density.max(50.0) as f64 / info.density).powf(2.0) * (1.0 - water);
            }
            _ => {}
        }
        let rho = if c.density > 0.0 { c.density as f64 } else { info.density };
        4.0 * cohesion * c.bond as f64 / (rho * G)
    }

    /// Fills every column up to height z (m) with the material.
    pub fn fill_to(&mut self, z: f64, material: Material) {
        let density = info(material).density as f32;
        for j in 0..self.ny {
            for i in 0..self.nx {
                for k in 0..self.nz {
                    let f = clamp(z / self.cell - k as f64, 0.0, 1.0);
                    if f <= 0.0 {
                        break;
                    }
                    let c = self.at_mut(i, j, k);
                    c.material = material;
                    c.fill = f as f32;
                    c.density = density;
                    c.water = 0.0;
                }
            }
        }
    }

    pub fn fill_box(&mut self, i0: i32, i1: i32, j0: i32, j1: i32, k0: i32, k1: i32, material: Material) {
        let density = info(material).density as f32;
        for k in k0.max(0)..=k1.min(self.nz - 1) {
            for j in j0.max(0)..=j1.min(self.ny - 1) {
                for i in i0.max(0)..=i1.min(self.nx - 1) {
                    let c = self.at_mut(i, j, k);
                    c.material = material;
                    c.fill = if material == Material::Air { 0.0 } else { 1.0 };
                    c.density = density;
                    c.water = 0.0;
                }
            }
        }
    }

    /// the highest non-empty cell in a column, -1 if none
    fn top_cell(&self, i: i32, j: i32) -> i32 {
        for k in (0..self.nz).rev() {
            let c = self.at(i, j, k);
            if c.material != Material::Air && c.fill > 1e-6 {
                return k;
            }
        }
        -1
    }

    /// The top of the ground in a column (m), counting partly filled cells.
    pub fn surface(&self, i: i32, j: i32) -> f64 {
        let k = self.top_cell(i, j);
        if k < 0 {
            0.0
        } else {
            // (int + float is float in the C++)
            (k as f32 + self.at(i, j, k).fill) as f64 * self.cell
        }
    }

    /// The material at the top of a column.
    pub fn top_material(&self, i: i32, j: i32) -> Material {
        let k = self.top_cell(i, j);
        if k < 0 {
            Material::Air
        } else {
            self.at(i, j, k).material
        }
    }

    /// The total mass of loose and solid material (kg), to check nothing is made or lost.
    pub fn mass(&self) -> f64 {
        let v = self.cell * self.cell * self.cell;
        let mut kg = 0.0;
        for c in &self.cells {
            if c.material != Material::Air {
                kg += c.fill as f64 * v * c.density as f64;
            }
        }
        kg
    }

    /// Pours this many cubic metres of material onto column (i, j) from above, a cell's worth at a time, letting it
    /// settle as it goes (as a dump truck or a hopper would).
    pub fn pour(&mut self, i: i32, j: i32, material: Material, volume: f64, settle: bool) {
        let mut left = volume / (self.cell * self.cell * self.cell); // in cells' worth
        let mut k = self.top_cell(i, j).max(0);
        while left > 1e-9 {
            if k >= self.nz {
                // the column is full to the top: let it spread, then go on pouring
                self.settle(4000);
                k = self.top_cell(i, j).max(0);
                if k >= self.nz - 1 && self.at(i, j, k).fill >= 1.0 - 1e-6 {
                    break; // nowhere left to go
                }
                continue;
            }
            let c = *self.at(i, j, k);
            if c.material != Material::Air && c.fill > 1e-6 && (info(c.material).solid || c.fill >= 1.0 - 1e-6) {
                k += 1; // full, or rock: it lands on top of it
                continue;
            }
            let add = left.min(1.0 - c.fill as f64);
            let mut load = Cell {
                material,
                fill: add as f32,
                water: 0.0,
                density: info(material).density as f32,
                bond: LOOSE_BOND,
            };
            let c = self.at_mut(i, j, k);
            let moved = move_fill(&mut load, c, add as f32, true);
            if moved <= 0.0 {
                k += 1;
                continue;
            }
            left -= moved as f64;
            if c.fill >= 1.0 - 1e-6 {
                k += 1;
            }
        }
        if settle {
            self.settle(4000);
        }
    }

    /// Digs out everything within the radius (m) of the point (cell units, any height), as a bucket would; returns the
    /// mass taken (kg). The ground then falls and slides where it's no longer held.
    pub fn dig(&mut self, ci: f64, cj: f64, ck: f64, radius: f64, settle: bool) -> f64 {
        let r = radius / self.cell;
        let mut kg = 0.0;
        let v = self.cell * self.cell * self.cell;
        for k in 0.max((ck - r) as i32 - 1)..=(self.nz - 1).min((ck + r) as i32 + 1) {
            for j in 0.max((cj - r) as i32 - 1)..=(self.ny - 1).min((cj + r) as i32 + 1) {
                for i in 0.max((ci - r) as i32 - 1)..=(self.nx - 1).min((ci + r) as i32 + 1) {
                    let d = hypot3(i as f64 + 0.5 - ci, j as f64 + 0.5 - cj, k as f64 + 0.5 - ck);
                    let c = self.at_mut(i, j, k);
                    if d > r || c.material == Material::Air || c.material == Material::Bedrock {
                        continue;
                    }
                    kg += c.fill as f64 * v * c.density as f64;
                    *c = Cell::default();
                }
            }
        }
        if settle {
            self.settle(4000);
        }
        kg
    }

    /// Presses a footprint (cells i0..i1, j0..j1) with this pressure (Pa) from above: snow and soil pack down.
    pub fn press(&mut self, i0: i32, i1: i32, j0: i32, j1: i32, pressure: f64, settle: bool) {
        let cell = self.cell;
        for j in j0.max(0)..=j1.min(self.ny - 1) {
            for i in i0.max(0)..=i1.min(self.nx - 1) {
                // the load spreads little through snow and soil this close: each cell under it feels the pressure plus
                // the weight of what's above it
                let mut above = 0.0;
                for k in (0..self.nz).rev() {
                    let c = self.at_mut(i, j, k);
                    if c.material == Material::Air || c.fill <= 1e-6 {
                        continue;
                    }
                    let info = info(c.material);
                    if info.solid {
                        break;
                    }
                    let p = pressure + above;
                    // packing law: approaches the most it packs to, exponentially with the load
                    let p0 = if c.material == Material::Snow { 3.0e4 } else { 2.0e5 };
                    let target = info.max_density - (info.max_density - info.density) * (-p / p0).exp();
                    if target > c.density as f64 {
                        c.fill = ((c.fill * c.density) as f64 / target) as f32; // same mass, less room
                        c.density = target as f32;
                    }
                    // packing it binds it again: as far as the load is to the packing pressure
                    c.bond = (c.bond as f64).max(1.0 - (-p / p0).exp()) as f32;
                    above += c.fill as f64 * cell * c.density as f64 * G;
                }
                self.repack_column(i, j);
            }
        }
        if settle {
            self.settle(4000);
        }
    }

    fn repack_column(&mut self, i: i32, j: i32) {
        // Closes the room packing made in a column: everything loose slides down onto what's under it, in order,
        // keeping its state (it was pressed down, not dropped).
        let mut w = 0;
        for k in 0..self.nz {
            let mut c = *self.at(i, j, k);
            if c.material == Material::Air || c.fill <= 1e-6 {
                continue;
            }
            if info(c.material).solid {
                w = k + 1;
                continue;
            }
            *self.at_mut(i, j, k) = Cell::default();
            while c.fill > 1e-6 && w < self.nz {
                let to = self.at_mut(i, j, w);
                if to.material != Material::Air && to.fill > 1e-6 && (to.material != c.material || to.fill >= 1.0 - 1e-6)
                {
                    w += 1;
                    continue;
                }
                let amount = c.fill;
                move_fill(&mut c, to, amount, false);
                if to.fill >= 1.0 - 1e-6 {
                    w += 1;
                }
            }
        }
    }

    /// Wets the ground in a footprint, 0 dry .. 1 soaked (rain, a flood); soaked dirt turns to mud.
    pub fn wet(&mut self, i0: i32, i1: i32, j0: i32, j1: i32, water: f64, settle: bool) {
        for j in j0.max(0)..=j1.min(self.ny - 1) {
            for i in i0.max(0)..=i1.min(self.nx - 1) {
                for k in 0..self.nz {
                    let c = self.at_mut(i, j, k);
                    if c.material == Material::Air || info(c.material).solid {
                        continue;
                    }
                    c.water = clamp(water, 0.0, 1.0) as f32;
                    if c.material == Material::Dirt && c.water > 0.85 {
                        c.material = Material::Mud;
                        c.density = info(Material::Mud).density as f32;
                    }
                }
            }
        }
        if settle {
            self.settle(4000);
        }
    }

    fn fall_pass(&mut self) -> bool {
        // Anything loose with room under it falls into it: a cell at a time, bottom up.
        let mut moved = false;
        for j in 0..self.ny {
            for i in 0..self.nx {
                for k in 1..self.nz {
                    let a = self.index(i, j, k);
                    let b = self.index(i, j, k - 1);
                    let (c, below) = self.pair(a, b);
                    if c.material == Material::Air || c.fill <= 1e-6 || info(c.material).solid {
                        continue;
                    }
                    let is_empty = empty(below);
                    // a layer settles onto another without mixing into it (sliding material mixes; see slide_pass)
                    let room = is_empty || (below.material == c.material && below.fill < 1.0f32 - 1e-4f32);
                    if !room {
                        continue;
                    }
                    // into its own column's room (packing down, a partly full cell) it settles; into a gap it falls
                    let amount = c.fill;
                    if move_fill(c, below, amount, is_empty) > 0.0 {
                        moved = true;
                    }
                }
            }
        }
        moved
    }

    fn slide_pass(&mut self) -> bool {
        // Each column's loose top slides to lower neighbours where the drop is steeper than the material stands: its
        // angle of repose, or straight down as far as its critical height lets a cut stand.
        let mut moved = false;
        const D: [[i32; 2]; 8] = [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [1, -1], [-1, 1], [-1, -1]];
        let cell = self.cell;
        for j in 0..self.ny {
            for i in 0..self.nx {
                for d in &D {
                    let k = self.top_cell(i, j);
                    if k < 0 {
                        break;
                    }
                    let top = *self.at(i, j, k);
                    if info(top.material).solid {
                        break;
                    }
                    let h = (k as f32 + top.fill) as f64 * cell;
                    let tan_repose = (Self::repose_angle(&top) * PI / 180.0).tan();
                    let hc = Self::critical_height(&top);
                    let (ni, nj) = (i + d[0], j + d[1]);
                    if ni < 0 || nj < 0 || ni >= self.nx || nj >= self.ny {
                        continue;
                    }
                    let dist = cell * if d[0] != 0 && d[1] != 0 { 1.41421356 } else { 1.0 };
                    let drop = h - self.surface(ni, nj);
                    if drop <= hc {
                        continue; // a cut this high stands
                    }
                    let allowed = tan_repose * dist;
                    if drop <= allowed + 1e-9 {
                        continue;
                    }
                    // move a share of the excess (an eighth: there are eight neighbours), as fill of the top cell
                    let mut excess = (drop - allowed) / 2.0 / 8.0;
                    let mut nk = self.top_cell(ni, nj);
                    let mut kk = k;
                    while excess > 1e-7 && kk >= 0 {
                        let fi = self.index(i, j, kk);
                        {
                            let from = &self.cells[fi];
                            if from.material == Material::Air || from.fill <= 1e-6 || info(from.material).solid {
                                break;
                            }
                        }
                        // land on the neighbour's top cell if it has room and is the same material, else the next up
                        if nk < 0 {
                            nk = 0;
                        }
                        let mut ti = self.index(ni, nj, nk);
                        {
                            let to = &self.cells[ti];
                            if to.material != Material::Air
                                && to.fill > 1e-6
                                && (info(to.material).solid || to.fill >= 1.0f32 - 1e-4f32)
                            {
                                if nk + 1 >= self.nz {
                                    break;
                                }
                                nk += 1;
                                ti = self.index(ni, nj, nk);
                            }
                        }
                        let (from, to) = self.pair(fi, ti);
                        let m = move_fill(from, to, (excess / cell) as f32, true);
                        if m <= 0.0 {
                            break;
                        }
                        moved = true;
                        excess -= m as f64 * cell;
                        if from.fill <= 1e-6 {
                            kk -= 1;
                        }
                    }
                }
            }
        }
        moved
    }

    /// Lets everything fall and slide until it's at rest (or the passes run out). Returns the passes taken (fewer than
    /// max_passes means it's at rest). (Pour, dig, press and wet with settle false leave it to this, a few passes at a
    /// time, so the game can show it moving.)
    pub fn settle(&mut self, max_passes: i32) -> i32 {
        let mut pass = 0;
        while pass < max_passes {
            let mut moved = false;
            while self.fall_pass() {
                moved = true;
            }
            if self.slide_pass() {
                moved = true;
            }
            if !moved {
                break;
            }
            pass += 1;
        }
        pass
    }

    // ---- Water over the ground: rain, run-off, soaking in and erosion (Dec 4, the owner: "when it's flooding and
    // water is rushing down hill or slowly building up and going down hill the water erodes the ground away; when snow
    // melts the water runs down hill from the mountains and erodes the land little by little") ----
    // Water stands on each column and runs to lower neighbours at the speed open-channel flow has (Manning's formula:
    // deeper and steeper is faster). It soaks into the top material at its own rate (gravel and sand fast, dirt slowly,
    // mud and rock hardly) and wets it (soaked dirt turns to mud). Running water picks up the top material once it
    // flows faster than that material holds against (the Hjulström curve: sand goes first, cohesive dirt and mud need
    // more, gravel much more, rock never), carries it with the water, and drops it where the water slows, the coarsest
    // first (gravel bars, then sand, the fine silt last, in still water). Mass is kept: what the water carries off the
    // edge of the block is counted (sediment_exported).

    fn ensure_water(&mut self) {
        let n = (self.nx * self.ny) as usize;
        if self.water.len() == n {
            return;
        }
        self.water = vec![0.0; n];
        self.speed = vec![0.0; n];
        for s in &mut self.sed {
            *s = vec![0.0; n];
        }
    }

    /// that much water falls on every column
    pub fn rain(&mut self, metres: f64) {
        self.ensure_water();
        for w in &mut self.water {
            *w += metres;
        }
    }

    /// water poured onto one column (a melt, a spring, a burst)
    pub fn add_water(&mut self, i: i32, j: i32, metres: f64) {
        self.ensure_water();
        if i >= 0 && j >= 0 && i < self.nx && j < self.ny {
            self.water[(j * self.nx + i) as usize] += metres;
        }
    }

    /// water (and its load) runs off the block's edges
    pub fn set_open_edges(&mut self, open: bool) {
        self.open_edges = open;
    }
    pub fn surface_water(&self, i: i32, j: i32) -> f64 {
        if self.water.is_empty() {
            0.0
        } else {
            self.water[(j * self.nx + i) as usize]
        }
    }
    pub fn water_speed(&self, i: i32, j: i32) -> f64 {
        if self.speed.is_empty() {
            0.0
        } else {
            self.speed[(j * self.nx + i) as usize]
        }
    }
    /// m^3 standing or running on the surface
    pub fn water_volume(&self) -> f64 {
        self.water.iter().sum::<f64>() * self.cell * self.cell
    }
    /// m^3 soaked into the ground
    pub fn water_soaked(&self) -> f64 {
        self.soaked
    }
    /// m^3 run off the edges
    pub fn water_exported(&self) -> f64 {
        self.water_out
    }
    /// kg being carried
    pub fn sediment(&self) -> f64 {
        let mut kg = 0.0;
        for s in &self.sed {
            for x in s {
                kg += x;
            }
        }
        kg
    }
    /// kg carried off the edges
    pub fn sediment_exported(&self) -> f64 {
        self.sed_out
    }

    fn column_mass(&self, i: i32, j: i32) -> f64 {
        let v = self.cell * self.cell * self.cell;
        let mut kg = 0.0;
        for k in 0..self.nz {
            let c = self.at(i, j, k);
            if c.material != Material::Air {
                kg += c.fill as f64 * v * c.density as f64;
            }
        }
        kg
    }

    /// removes up to that volume (m^3) of the top material; returns kg
    fn take_top(&mut self, i: i32, j: i32, m: Material, mut volume: f64) -> f64 {
        let v = self.cell * self.cell * self.cell;
        let mut kg = 0.0;
        let mut k = self.top_cell(i, j);
        while volume > 1e-12 && k >= 0 {
            let c = self.at_mut(i, j, k);
            if c.material != m {
                break;
            }
            let take = (volume / v).min(c.fill as f64);
            kg += take * v * c.density as f64;
            c.fill -= take as f32;
            volume -= take * v;
            if c.fill <= 1e-6 {
                kg += c.fill as f64 * v * c.density as f64; // the crumb left over goes too (mass stays exact)
                *c = Cell::default();
                k -= 1;
            }
        }
        kg
    }

    /// moves the water and what it carries on by dt seconds
    pub fn flow_step(&mut self, dt: f64) {
        self.ensure_water();
        // as many small steps as the fastest water needs (it mustn't run past a whole cell in one)
        let mut left = dt;
        while left > 1e-9 {
            let mut fastest: f64 = 0.0;
            for c in 0..self.water.len() {
                fastest = fastest.max(self.speed[c] + (G * self.water[c].max(0.0)).sqrt());
            }
            let step = left.min(0.4 * self.cell / fastest.max(0.05));
            self.flow_substep(step);
            left -= step;
        }
    }

    fn flow_substep(&mut self, dt: f64) {
        let (nx, ny) = (self.nx, self.ny);
        let n = (nx * ny) as usize;
        let cell = self.cell;
        let area = cell * cell;
        const D: [[i32; 2]; 4] = [[1, 0], [-1, 0], [0, 1], [0, -1]];
        let mut ground = vec![0.0; n];
        for j in 0..ny {
            for i in 0..nx {
                ground[(j * nx + i) as usize] = self.surface(i, j);
            }
        }
        // 1. how much runs from each column to each lower neighbour (water level, not ground, decides "lower")
        let mut out = vec![0.0; n * 4];
        for j in 0..ny {
            for i in 0..nx {
                let c = (j * nx + i) as usize;
                let w = self.water[c];
                self.speed[c] = 0.0;
                if w <= 1e-7 {
                    continue;
                }
                let head = ground[c] + w;
                let mut drops = [0.0f64; 4];
                let mut steepest: f64 = 0.0;
                for d in 0..4 {
                    let (ni, nj) = (i + D[d][0], j + D[d][1]);
                    let other;
                    if ni < 0 || nj < 0 || ni >= nx || nj >= ny {
                        if !self.open_edges {
                            continue;
                        }
                        // off the edge the land carries on the way it goes here (the slope from the cell opposite):
                        // water leaves only where the ground falls away outward; elsewhere the edge holds it
                        let (oi, oj) = (i - D[d][0], j - D[d][1]);
                        let inside = oi >= 0 && oj >= 0 && oi < nx && oj < ny;
                        let rise = if inside { ground[c] - ground[(oj * nx + oi) as usize] } else { 0.0 };
                        if rise >= -1e-9 {
                            continue;
                        }
                        other = ground[c] + rise;
                    } else {
                        let o = (nj * nx + ni) as usize;
                        other = ground[o] + self.water[o];
                    }
                    drops[d] = (head - other).max(0.0);
                    steepest = steepest.max(drops[d]);
                }
                if steepest <= 0.0 {
                    continue;
                }
                // open-channel speed down the steepest way (Manning): v = h^(2/3) S^(1/2) / n
                let slope = steepest / cell;
                let v = w.powf(2.0 / 3.0) * slope.sqrt() / MANNING;
                // it can't run out more than it has, nor more than levels it with the lowest neighbour
                let mut total = 0.0;
                for dd in drops {
                    total += dd;
                }
                let want = w.min(v * dt * w / cell); // depth leaving this step
                let cap = want.min(steepest * 0.5);
                for d in 0..4 {
                    out[c * 4 + d] = cap * drops[d] / total;
                }
                // the speed the water really moves at: what leaves, over the depth it leaves through (a deep pond with
                // a ripple on it is nearly still, whatever Manning would say of the ripple's slope)
                self.speed[c] = v.min(cap * cell / (dt * w));
            }
        }
        // 2. move the water and, with it, the same share of what it carries
        let mut water = self.water.clone();
        let mut sed = self.sed.clone();
        for j in 0..ny {
            for i in 0..nx {
                let c = (j * nx + i) as usize;
                let w = self.water[c];
                if w <= 1e-9 {
                    continue;
                }
                for d in 0..4 {
                    let o = out[c * 4 + d];
                    if o <= 0.0 {
                        continue;
                    }
                    let share = o / w;
                    water[c] -= o;
                    let (ni, nj) = (i + D[d][0], j + D[d][1]);
                    let off = ni < 0 || nj < 0 || ni >= nx || nj >= ny;
                    if off {
                        self.water_out += o * area;
                    } else {
                        water[(nj * nx + ni) as usize] += o;
                    }
                    for g in 0..GRAINS {
                        let kg = self.sed[g][c] * share;
                        sed[g][c] -= kg;
                        if off {
                            self.sed_out += kg;
                        } else {
                            sed[g][(nj * nx + ni) as usize] += kg;
                        }
                    }
                }
            }
        }
        self.water = water;
        self.sed = sed;
        // 3. at each column: soak in, pick up, drop
        for j in 0..ny {
            for i in 0..nx {
                let c = (j * nx + i) as usize;
                let k = self.top_cell(i, j);
                let top = if k < 0 { Material::Air } else { self.at(i, j, k).material };
                // soaking in: the water goes into the top material and wets it (soaked dirt turns to mud)
                if self.water[c] > 0.0 && k >= 0 {
                    let soak = self.water[c].min(soak_rate(top) * dt);
                    if soak > 0.0 {
                        self.water[c] -= soak;
                        self.soaked += soak * area;
                        let t = self.at_mut(i, j, k);
                        t.water = 1.0f64.min(t.water as f64 + soak / (cell * 0.35)) as f32; // ~35% pore space
                        if t.material == Material::Dirt && t.water > 0.85 {
                            // same mass: mud is denser, so it takes less room
                            let kg = t.fill as f64 * t.density as f64;
                            t.material = Material::Mud;
                            t.density = info(Material::Mud).density as f32;
                            t.fill = (kg / t.density as f64) as f32;
                        }
                    }
                }
                let w = self.water[c];
                let v = self.speed[c];
                // picking up: only the top material, only once the water runs faster than it holds against
                if let Some(g) = grain_of(top) {
                    if w > 1e-3 && v > GRAINS_TABLE[g].erode {
                        let mut carried = 0.0;
                        for x in 0..GRAINS {
                            carried += self.sed[x][c] / info(GRAINS_TABLE[x].material).density;
                        }
                        let room = (0.3 * w * area - carried).max(0.0); // muddy water carries at most ~30% by volume
                        // a bed that's bonded in place (roots, packing) holds a good deal better than one just laid
                        let hold = 1.0 - 0.6 * self.at(i, j, k).bond as f64;
                        let vol = room.min(PICK_UP * (v - GRAINS_TABLE[g].erode) * hold * area * dt);
                        if vol > 0.0 {
                            let taken = self.take_top(i, j, top, vol);
                            self.sed[g][c] += taken;
                        }
                    }
                }
                // dropping: each grain settles out as the water slows below what keeps it up, coarsest first (it falls
                // fastest); a share falls each step, as far as it sinks through the water's depth
                for x in 0..GRAINS {
                    let kg = self.sed[x][c];
                    if kg <= 0.0 {
                        continue;
                    }
                    let gr = &GRAINS_TABLE[x];
                    if v >= gr.settle {
                        continue;
                    }
                    let share = (gr.fall * dt / w.max(1e-3)).min(1.0) * (1.0 - v / gr.settle);
                    let drop = if w <= 1e-6 { kg } else { kg * share }; // where the water's gone, it all lies
                    if drop <= 0.0 {
                        continue;
                    }
                    let m = gr.material;
                    let before = self.column_mass(i, j);
                    self.pour(i, j, m, drop / info(m).density, false);
                    let laid = self.column_mass(i, j) - before;
                    self.sed[x][c] -= laid;
                }
            }
        }
    }
}
