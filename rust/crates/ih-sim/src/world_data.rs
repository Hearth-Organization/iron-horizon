//! The line's other generated data (StationData.h, BridgeData.h, BridgeStyles.h, CrossingData.h, TownSites.h), read
//! from `data/*.json` (made from those headers by Tools/sim_data_to_json.py, so both games read the same world). Each
//! row is the C++ struct's fields in order.

use std::sync::OnceLock;

use serde::de::DeserializeOwned;
use serde::Deserialize;
use serde_json::Value;

fn table<T: DeserializeOwned>(json: &str, file: &str, name: &str) -> Vec<T> {
    let v: Value = serde_json::from_str(json).unwrap_or_else(|e| panic!("{file}: {e}"));
    serde_json::from_value(v[name].clone()).unwrap_or_else(|e| panic!("{file} {name}: {e}"))
}

/// Every station (Tools/make_stations.py). line: -1 the main, else a city transit line (line_data::test_line_transit);
/// along: m along it, the platform's middle; side: 1 on the left going along, -1 the right; kind: 0 town depot, 1 high
/// platform, 2 streetcar stop, 3 union station; length: the platform's (m); building: 1 with its station building, 2 a
/// union station with only room for the smaller house; board: its name board's material (StationName_<board>).
#[derive(Clone, Debug, Deserialize, PartialEq)]
pub struct Station {
    pub name: String,
    pub line: i32,
    pub along: f64,
    pub side: i32,
    pub kind: i32,
    pub length: f64,
    pub building: i32,
    pub board: String,
}

pub fn stations() -> &'static [Station] {
    static T: OnceLock<Vec<Station>> = OnceLock::new();
    T.get_or_init(|| table(include_str!("../data/stations.json"), "stations.json", "Stations"))
}

/// A main-line bridge's span. kind: 0 80 ft deck girder, 1 160 ft through truss.
#[derive(Clone, Copy, Debug, Deserialize, PartialEq)]
pub struct Span {
    pub from: f64,
    pub kind: i32,
    pub length: f64,
}
/// rail top and ground heights, m
#[derive(Clone, Copy, Debug, Deserialize, PartialEq)]
pub struct Pier {
    pub at: f64,
    pub rail: f64,
    pub ground: f64,
}
#[derive(Clone, Copy, Debug, Deserialize, PartialEq)]
pub struct Bridge {
    pub from: f64,
    pub to: f64,
    pub first_span: i32,
    pub spans: i32,
    pub first_pier: i32,
    pub piers: i32,
}

pub struct Bridges {
    pub bridges: Vec<Bridge>,
    pub spans: Vec<Span>,
    pub piers: Vec<Pier>,
}

/// The main line's bridges (Tools/make_bridges.py).
pub fn bridges() -> &'static Bridges {
    static T: OnceLock<Bridges> = OnceLock::new();
    T.get_or_init(|| {
        let j = include_str!("../data/bridges.json");
        Bridges {
            bridges: table(j, "bridges.json", "Bridges"),
            spans: table(j, "bridges.json", "Spans"),
            piers: table(j, "bridges.json", "Piers"),
        }
    })
}

/// Bridge styles (BridgeStyles::Style).
pub mod style {
    pub const GIRDER: i32 = 0;
    pub const TRUSS: i32 = 1;
    pub const STEEL: i32 = 2;
    pub const TIMBER: i32 = 3;
    pub const ARCH: i32 = 4;
    pub const BOX: i32 = 5;
    pub const THROUGH: i32 = 6;
    pub const DECK_TRUSS: i32 = 7;
}

/// line: -1 the main (index: its bridge in bridges()), 0.. a spur, 1000 + n a transit line (index: that line's nth
/// bridge); the ground under it is styles().ground[first..first + count], every STYLE_STEP m from `from`
#[derive(Clone, Copy, Debug, Deserialize, PartialEq)]
pub struct StyledBridge {
    pub line: i32,
    pub index: i32,
    pub style: i32,
    pub from: f64,
    pub to: f64,
    pub first: i32,
    pub count: i32,
}

pub struct BridgeStyles {
    pub bridges: Vec<StyledBridge>,
    /// the lowest ground under a support's footprint
    pub ground: Vec<f32>,
}
pub const STYLE_STEP: f64 = 4.0;

/// Each bridge's style and the ground under it (Tools/make_bridge_styles.py).
pub fn bridge_styles() -> &'static BridgeStyles {
    static T: OnceLock<BridgeStyles> = OnceLock::new();
    T.get_or_init(|| {
        let j = include_str!("../data/bridge_styles.json");
        let ground: Vec<f64> = table(j, "bridge_styles.json", "Ground");
        BridgeStyles {
            bridges: table(j, "bridge_styles.json", "Bridges"),
            ground: ground.into_iter().map(|g| g as f32).collect(),
        }
    })
}

/// A county road crossing the line at grade. kind: 0 crossbucks, 1 flashers, 2 gates, 3 cantilever. The road runs
/// square to the track, its centre line's height every CROSSING_STEP m from -length to +length (left of the line's
/// direction is +).
#[derive(Clone, Debug, Deserialize, PartialEq)]
pub struct Crossing {
    pub station: f64,
    pub kind: i32,
    pub width: f64,
    pub length: f64,
    pub profile: Vec<f64>,
}
pub const CROSSING_STEP: f64 = 8.0;
pub const CROSSING_HEIGHTS: usize = 41;

/// Where county roads cross the line at grade (Tools/make_crossings.py).
pub fn crossings() -> &'static [Crossing] {
    static T: OnceLock<Vec<Crossing>> = OnceLock::new();
    T.get_or_init(|| table(include_str!("../data/crossings.json"), "crossings.json", "Crossings"))
}

/// A town at its station (stations() index): its grid's heading (radians, along the track) and starting size; left,
/// right: how many blocks it reaches back from the track on its left (+v) and right (-v) (0: none that side); along:
/// how many blocks each way along it.
#[derive(Clone, Debug, Deserialize, PartialEq)]
pub struct Site {
    pub name: String,
    pub station: i32,
    pub x: f64,
    pub y: f64,
    pub angle: f64,
    pub size: i32,
    pub left: i32,
    pub right: i32,
    pub along: i32,
}

/// The towns (Tools/make_town_sites.py).
pub fn town_sites() -> &'static [Site] {
    static T: OnceLock<Vec<Site>> = OnceLock::new();
    T.get_or_init(|| table(include_str!("../data/town_sites.json"), "town_sites.json", "Sites"))
}
