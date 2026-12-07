//! The mountain test line (Tools/make_line.py), read from `data/test_line.json` (made from TestLineData.h by
//! Tools/sim_data_to_json.py, so both games run on the same line): the main line's points every 20 m, its sidings,
//! spurs, city transit lines and bridges. Track.cpp's TestLinePoints, TestLineSidings, TestLineSpurs, TestLineTransit.

use std::sync::OnceLock;

use serde_json::Value;

use crate::math::Vec3;
use crate::track::{SidingSpec, SpurSpec, TransitSpec};

fn data() -> &'static Value {
    static DATA: OnceLock<Value> = OnceLock::new();
    DATA.get_or_init(|| serde_json::from_str(include_str!("../data/test_line.json")).expect("test_line.json"))
}

fn num(v: &Value) -> f64 {
    v.as_f64().unwrap_or(0.0)
}

fn point(v: &Value) -> Vec3 {
    Vec3::new(num(&v[0]), num(&v[1]), num(&v[2]))
}

fn spans(name: &str, line: usize) -> Vec<(f64, f64)> {
    data()[name]
        .as_array()
        .into_iter()
        .flatten()
        .filter(|b| b[0].as_i64() == Some(line as i64))
        .map(|b| (num(&b[1]), num(&b[2])))
        .collect()
}

/// Up the side of a snowy mountain through tunnels, over the top and back down (32.3 miles).
pub fn test_line_points() -> Vec<Vec3> {
    data()["Points"].as_array().unwrap().iter().map(point).collect()
}

pub fn test_line_sidings() -> Vec<SidingSpec> {
    data()["Sidings"]
        .as_array()
        .unwrap()
        .iter()
        .map(|s| SidingSpec { name: s[0].as_str().unwrap_or("").to_string(), from: num(&s[1]), to: num(&s[2]), offset: num(&s[3]), ..Default::default() })
        .collect()
}

/// {name, from, number, side, parent, kind, first, count, loopAt, railsTo}
pub fn test_line_spurs() -> Vec<SpurSpec> {
    let pts = data()["SpurPoints"].as_array().unwrap();
    data()["Spurs"]
        .as_array()
        .unwrap()
        .iter()
        .enumerate()
        .map(|(i, s)| {
            let first = s[6].as_u64().unwrap() as usize;
            let count = s[7].as_u64().unwrap() as usize;
            SpurSpec {
                name: s[0].as_str().unwrap_or("").to_string(),
                from: num(&s[1]),
                number: s[2].as_i64().unwrap_or(10) as i32,
                side: num(&s[3]),
                parent: s[4].as_i64().unwrap_or(-1) as i32,
                kind: s[5].as_i64().unwrap_or(0) as i32,
                points: pts[first..first + count].iter().map(point).collect(),
                bridges: spans("SpurBridges", i),
                loop_at: num(&s[8]),
                rails_to: num(&s[9]),
            }
        })
        .collect()
}

/// {name, kind, closed, first, count}
pub fn test_line_transit() -> Vec<TransitSpec> {
    let pts = data()["TransitPoints"].as_array().unwrap();
    data()["Transits"]
        .as_array()
        .unwrap()
        .iter()
        .enumerate()
        .map(|(i, t)| {
            let first = t[3].as_u64().unwrap() as usize;
            let count = t[4].as_u64().unwrap() as usize;
            TransitSpec {
                name: t[0].as_str().unwrap_or("").to_string(),
                kind: t[1].as_i64().unwrap_or(0) as i32,
                closed: t[2].as_bool().unwrap_or(false),
                points: pts[first..first + count].iter().map(point).collect(),
                bridges: spans("TransitBridges", i),
            }
        })
        .collect()
}
