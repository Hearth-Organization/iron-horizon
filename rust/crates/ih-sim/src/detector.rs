//! Wayside defect detectors (Detector.h/.cpp; Dec 4, track plan step 3). A US main line has one every 15 to 30 miles:
//! scanners on the ties read each passing axle's bearings and wheels for heat, paddles between the rails catch anything
//! dragging, and when the train's last axle has passed, the detector reads its findings to the crew over the radio:
//! "Iron Horizon detector, milepost 8.2. No defects. Total axles 312. Train speed 48." A wheel whose car has its
//! handbrake on (a car left braked and hauled) runs hot and is called out by its axle number, counted from the head end.

use crate::train::Train;

#[derive(Clone, Debug, Default, PartialEq)]
pub struct DetectorReport {
    pub axles: i32,
    pub mph: i32,
    /// axle numbers from the head end
    pub hot_wheels: Vec<i32>,
    /// what the detector says on the radio
    pub text: String,
}

/// C's "%.1f": rounds the exact binary value half to even, as Rust's formatting does.
fn one_place(v: f64) -> String {
    format!("{v:.1}")
}

/// What a detector at milepost `milepost` reports for this train passing it at `mph`.
pub fn scan_train(train: &Train, milepost: f64, mph: f64) -> DetectorReport {
    let mut r = DetectorReport { mph: mph.abs().round() as i32, ..DetectorReport::default() };
    let mut axle = 0;
    // the cars as the detector meets them: from the head end if the train is moving forward, else from the rear
    let cars = train.cars();
    let forward = train.speed() >= 0.0;
    for k in 0..cars.len() {
        let car = &cars[if forward { k } else { cars.len() - 1 - k }];
        for _ in 0..car.spec.axles {
            axle += 1;
            // a hauled car with its handbrake set slides or drags its wheels: they heat up within a few miles
            if car.handbrake && r.mph >= 5 {
                r.hot_wheels.push(axle);
            }
        }
    }
    r.axles = axle;
    r.text = format!("Iron Horizon detector, milepost {}. ", one_place(milepost));
    if r.hot_wheels.is_empty() {
        r.text += "No defects. ";
    } else {
        let shown = r.hot_wheels.len().min(3);
        for &a in &r.hot_wheels[..shown] {
            r.text += &format!("Hot wheel, axle {a}. ");
        }
        if r.hot_wheels.len() > shown {
            r.text += &format!("{} more. ", r.hot_wheels.len() - shown);
        }
    }
    r.text += &format!("Total axles {}. Train speed {}.", r.axles, r.mph);
    r
}

/// Where the test line's detectors stand (metres along the main): clear of sidings, turnouts and crossings.
pub fn test_line_detectors() -> Vec<f64> {
    // miles 6.6 and 16.0 on the climb and descent, 26.4 on the way home: clear of the sidings, crossings and bridges
    vec![6.6 * 1609.344, 16.0 * 1609.344, 26.4 * 1609.344]
}
