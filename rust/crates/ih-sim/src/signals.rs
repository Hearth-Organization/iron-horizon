//! Automatic block signals and an AI driver that obeys them (Signals.h/.cpp).
//!
//! The main line is split into blocks, a signal at the start of each. Like US automatic block signaling (ABS), three
//! aspects: Clear (green, the next two blocks are empty), Approach (yellow, the next block is empty but the one after
//! isn't: be ready to stop at the next signal) and Stop (red, a train is in the block ahead). Trains run one way here
//! (increasing distance); signals for both directions, with meets on the sidings, are the Railway's.

use crate::math::clamp;
use crate::train::{Controls, EasyDriver, Train};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Aspect {
    Stop,
    Approach,
    Clear,
}

/// The index of the first value greater than `x` in sorted `v` (std::upper_bound).
pub(crate) fn upper_bound(v: &[f64], x: f64) -> usize {
    v.partition_point(|&s| s <= x)
}

/// The index of the first value not less than `x` in sorted `v` (std::lower_bound).
pub(crate) fn lower_bound(v: &[f64], x: f64) -> usize {
    v.partition_point(|&s| s < x)
}

fn sort(v: &mut [f64]) {
    v.sort_by(|a, b| a.partial_cmp(b).unwrap_or(std::cmp::Ordering::Equal));
}

#[derive(Clone, Debug)]
pub struct SignalSystem {
    at: Vec<f64>,
    aspect: Vec<Aspect>,
    occupied: Vec<bool>,
}

impl SignalSystem {
    /// Signals at these distances along the route (sorted here), the last block running to the end of the line.
    pub fn new(mut positions: Vec<f64>) -> Self {
        sort(&mut positions);
        let n = positions.len();
        Self { at: positions, aspect: vec![Aspect::Clear; n], occupied: vec![false; n] }
    }

    /// Signals every `spacing` metres, and one just before each siding's points (the home signal).
    pub fn layout(length: f64, spacing: f64, homes: &[f64]) -> Vec<f64> {
        let mut at = vec![];
        let mut s = spacing;
        while s < length - 200.0 {
            at.push(s);
            s += spacing;
        }
        for &home in homes {
            let h = home - 60.0; // the home signal stands a little before the points
            // an automatic signal too close to the home signal makes a uselessly short block: drop it
            at.retain(|&s| (s - h).abs() >= spacing * 0.4);
            at.push(h);
        }
        sort(&mut at);
        at
    }

    pub fn update(&mut self, trains: &[&Train]) {
        let n = self.at.len();
        self.occupied.iter_mut().for_each(|o| *o = false);
        let block_of = |s: f64| upper_bound(&self.at, s) as i32 - 1; // -1: before the first signal
        let mut occupied = vec![false; n];
        for train in trains {
            for car in train.cars() {
                let a = block_of(car.position - car.spec.length * 0.5);
                let b = block_of(car.position + car.spec.length * 0.5);
                let mut k = a.max(0);
                while k <= b && k < n as i32 {
                    occupied[k as usize] = true;
                    k += 1;
                }
            }
        }
        self.occupied = occupied;
        for i in 0..n {
            self.aspect[i] = if self.occupied[i] {
                Aspect::Stop
            } else if i + 1 < n && self.occupied[i + 1] {
                Aspect::Approach
            } else {
                Aspect::Clear
            };
        }
    }

    pub fn count(&self) -> i32 {
        self.at.len() as i32
    }
    pub fn at(&self, i: i32) -> f64 {
        self.at[i as usize]
    }
    pub fn aspect_of(&self, i: i32) -> Aspect {
        self.aspect[i as usize]
    }
    pub fn occupied(&self, block: i32) -> bool {
        self.occupied[block as usize]
    }
    /// The first signal ahead of this distance, or -1.
    pub fn next(&self, position: f64) -> i32 {
        let i = upper_bound(&self.at, position);
        if i == self.at.len() {
            -1
        } else {
            i as i32
        }
    }
}

/// A careful engineer who runs to the speed limit and obeys the signals: slows to 30 mph on an Approach, so it can stop
/// at the next signal, and brakes to a stop short of a Stop signal, never passing it.
#[derive(Clone, Debug)]
pub struct AutoDriver {
    easy: EasyDriver,
    target: f64,
    brake: f64,
    last_next: f64,
    /// what the signal ahead showed as the train came up to it
    last_seen: Aspect,
    /// passed a yellow: 30 mph until the next signal
    restricted: bool,
}

impl Default for AutoDriver {
    fn default() -> Self {
        Self {
            easy: EasyDriver::default(),
            target: 0.0,
            brake: 0.0,
            last_next: -1e9,
            last_seen: Aspect::Clear,
            restricted: false,
        }
    }
}

impl AutoDriver {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn target_speed(&self) -> f64 {
        self.target
    }

    pub fn drive(&mut self, train: &Train, signals: &SignalSystem, speed_limit: f64, dt: f64) -> Controls {
        let head = train.head_position();
        let next = signals.next(head + 1.0);
        if next < 0 {
            return self.drive_to(train, -1.0, Aspect::Clear, -1.0, Aspect::Clear, -1.0, speed_limit, dt);
        }
        let more = next + 1 < signals.count();
        self.drive_to(
            train,
            signals.at(next) - head,
            signals.aspect_of(next),
            if more { signals.at(next + 1) - head } else { -1.0 },
            if more { signals.aspect_of(next + 1) } else { Aspect::Clear },
            signals.at(next),
            speed_limit,
            dt,
        )
    }

    /// The same, from what the engineer can see: the next signal (how far, what it shows, which one) and the one after
    /// it. `next_distance` < 0: no signal ahead.
    #[allow(clippy::too_many_arguments)]
    pub fn drive_to(
        &mut self,
        train: &Train,
        next_distance: f64,
        next: Aspect,
        after_distance: f64,
        _after: Aspect,
        next_id: f64,
        speed_limit: f64,
        dt: f64,
    ) -> Controls {
        const DECEL: f64 = 0.12; // m/s² it plans to stop with: gentle, for a heavy freight train
        const REACTION: f64 = 8.0; // s for the brakes to set down the train
        const STOP_SHORT: f64 = 45.0; // m short of a red signal
        const RESTRICTED: f64 = 13.4; // 30 mph after a yellow
        let v = train.speed().abs();
        let stop_in = |distance: f64| {
            let room = distance - STOP_SHORT - v * REACTION;
            if room <= 0.0 {
                0.0
            } else {
                (2.0 * DECEL * room).sqrt()
            }
        };
        if next_id != self.last_next {
            // just passed a signal (or the first one came into view): remember whether the last one was yellow
            self.restricted = self.last_next > -1e8 && self.last_seen != Aspect::Clear && next_distance >= 0.0;
            self.last_next = next_id;
        }
        if next_distance >= 0.0 {
            self.last_seen = next;
        }
        let mut target = speed_limit;
        if self.restricted {
            target = target.min(RESTRICTED);
        }
        if next_distance >= 0.0 {
            if next == Aspect::Stop {
                target = target.min(stop_in(next_distance));
            } else if next == Aspect::Approach {
                target = target.min(RESTRICTED.max(stop_in(next_distance)));
                if after_distance >= 0.0 {
                    target = target.min(stop_in(after_distance));
                }
            }
        }
        self.target = target;
        // Freight air brakes can't be eased off a little: set enough to get down to the target, then release all of
        // it once comfortably under. Hold the train once stopped.
        let over = v - target;
        if target < 0.3 && v < 0.5 {
            self.brake = self.brake.max(0.5);
        } else if over > 0.4 {
            self.brake = self.brake.max(clamp(0.3 + over * 0.15, 0.3, 1.0));
        } else if v < target - 1.5 {
            self.brake = 0.0;
        }
        self.easy.drive(train, target, self.brake, dt)
    }
}
