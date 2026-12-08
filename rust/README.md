# Iron Horizon on the Rust Hearth Engine

The port (Dec 7, 2026, the owner: "when its out we will port it over"). The C++ game in `../Gem` stays the one you
play until this one matches it.

- `crates/ih-sim`: the simulation, one for one with `Gem/Source/Sim` (no engine code). Its tests are
  `Gem/Tests/SimTests.cpp`'s checks with the same names and limits, and print the same values:
  `cargo test -p ih-sim --release -- --nocapture`.
- `crates/ih-sim/data/*.json`: the line, its stations, bridges, crossings and town sites, made from
  `Gem/Source/Sim/*Data.h`, `BridgeStyles.h` and `TownSites.h` by `Tools/sim_data_to_json.py`, so both games run on
  the same 32-mile line. Remake them whenever those headers are remade.

The whole sim is ported (Dec 7): track, turnouts, track kinds and speed limits; trains, air brakes, the easy driver
and the 4-8-8-4's boiler; signals, the single-track railway and switching jobs; real ground, ground cover, ponds,
floods and snow; industries and the economy; defect detectors. Every SimTests check passes with the same values.

Two shapes differ from the C++: a `Train` doesn't hold its track (`step` is handed it), and the `Railway` doesn't hold
the trains (each call is handed the movements, in the same order every time).

`game/`: the game program, `ironhorizon` (its own workspace: it needs the hearth-engine repo checked out beside this
one, `../hearth-engine/hearth-rust`). The first scene (Dec 7): the mountain line's heightmap and ground colour, the
track bent along the sim's own spline, every tree in forest.bin as copies on the graphics card, our 4-8-8-4, its
tender and covered hoppers driven by ih-sim at 40 mph, a steam plume and a chase camera; the C++ game's FBX models and
O3DE material files read as they are (`game/src/o3de.rs`).

    CARGO_TARGET_DIR=<engine>/target cargo build --release --manifest-path rust/game/Cargo.toml

`--bench NAME --frames N` measures and saves a screenshot to rust/shots, then quits. NAME is `chase` (everything) or
parts joined with dashes: `notrees`, `neartrees`, `noshadows`, `noground`, `notrack`, `rt` (the engine's ray-traced shadows: grainy for now, off unless asked), `s67`
(draw at 67% of the window and stretch it). On the owner's PC (RTX 5070, a 2880 by 1620 scaled window) on Dec 7:
chase-s67 23.5 fps (from 2.7 at first), notrees-s67 39 fps; with the far stand-ins (far_forest.bin, crossed pictures from far_winter.png past a mile) chase-s67 30.9 fps with ray tracing, 33.4 without.

On the PC the game runs from `<project>/rust/bin/ironhorizon`, started by the Hearth agent (`rust_game_start`,
`rust_game_stop`, `rust_game_status`; its log is `logs` `rust_game`).
