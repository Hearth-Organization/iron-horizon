# Iron Horizon on the Rust Hearth Engine

The port (Dec 7, 2026, the owner: "when its out we will port it over"). The C++ game in `../Gem` stays the one you
play until this one matches it.

- `crates/ih-sim`: the simulation, one for one with `Gem/Source/Sim` (no engine code). Its tests are
  `Gem/Tests/SimTests.cpp`'s checks with the same names and limits, and print the same values:
  `cargo test -p ih-sim --release -- --nocapture`.
- `crates/ih-sim/data/test_line.json`: the line, made from `Gem/Source/Sim/TestLineData.h` by
  `Tools/sim_data_to_json.py`, so both games run on the same 32-mile line.

Done so far: track (splines, sidings, spurs, turntables), turnouts, track kinds and speed limits.
Next: trains and steam, signals and the railway, real ground and industry, the economy; then the game itself on the
engine (the world, the trains drawn, the camera), starting with a test scene to measure against the C++ game.

On the PC the game runs from `<project>/rust/bin/ironhorizon`, started by the Hearth agent (`rust_game_start`,
`rust_game_stop`, `rust_game_status`; its log is `logs` `rust_game`).
