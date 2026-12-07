//! Work to do on the railway (Session.h/.cpp).
//!
//! A job names cars by their numbers and where they have to go: done when every one of them is standing (stopped) in
//! the place, set out (not coupled to a locomotive). Picking cars up is the same job seen from the other end: they
//! start somewhere else and have to end up here.

use crate::train::Train;

#[derive(Clone, Debug, PartialEq)]
pub struct Job {
    /// "Set out 4 loaded hoppers at the summit siding"
    pub text: String,
    /// car numbers
    pub cars: Vec<i32>,
    /// the place, by distance along the line
    pub from: f64,
    pub to: f64,
    pub done: bool,
    /// when (s)
    pub done_at: f64,
}

impl Default for Job {
    fn default() -> Self {
        Self { text: String::new(), cars: vec![], from: 0.0, to: 0.0, done: false, done_at: -1.0 }
    }
}

#[derive(Clone, Debug, Default)]
pub struct Session {
    jobs: Vec<Job>,
}

impl Session {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn add(&mut self, job: Job) -> usize {
        self.jobs.push(job);
        self.jobs.len() - 1
    }

    pub fn jobs(&self) -> &[Job] {
        &self.jobs
    }

    pub fn done(&self) -> usize {
        self.jobs.iter().filter(|j| j.done).count()
    }

    /// Looks at every train and cut on the line; marks jobs done.
    pub fn update(&mut self, trains: &[&Train], time: f64) {
        for job in &mut self.jobs {
            if job.done {
                continue;
            }
            let mut all = !job.cars.is_empty();
            for &id in &job.cars {
                let mut placed = false;
                for train in trains {
                    let Some(car) = train.find_car(id) else { continue };
                    let powered = train.cars().iter().any(|c| c.is_locomotive);
                    let half = car.spec.length * 0.5;
                    placed = !powered
                        && car.speed.abs() < 0.05
                        && car.position - half >= job.from
                        && car.position + half <= job.to;
                }
                all = all && placed;
            }
            if all {
                job.done = true;
                job.done_at = time;
            }
        }
    }
}
