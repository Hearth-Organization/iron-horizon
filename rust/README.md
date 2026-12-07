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

Next: the game itself on the engine (the world, the trains drawn, the camera), starting with a test scene to measure
against the C++ game.

On the PC the game runs from `<project>/rust/bin/ironhorizon`, started by the Hearth agent (`rust_game_start`,
`rust_game_stop`, `rust_game_status`; its log is `logs` `rust_game`).
