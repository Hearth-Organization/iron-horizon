//! Iron Horizon's simulation, ported one for one from the C++ in `Gem/Source/Sim` (plain C++ with no engine headers,
//! kept that way so the checks run anywhere; the same here: no engine crates). Units are metres and seconds, z up,
//! unless a name says otherwise (the track rules are in US units, as US railroads write them).
//!
//! Each module names the C++ file it comes from. The tests in `tests/` are `Gem/Tests/SimTests.cpp`'s checks with the
//! same names and limits, so the port is right when they all pass.

pub mod math;
pub mod track_kind;
pub mod turnout;
pub mod line_plan;
pub mod track;
pub mod line_data;
pub mod steam;
pub mod train;
pub mod signals;
pub mod railway;
pub mod session;
pub mod ground;
pub mod cover;
pub mod ponds;
pub mod economy;
pub mod industry;
pub mod detector;
pub mod world_data;

pub use math::Vec3;
