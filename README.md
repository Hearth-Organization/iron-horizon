# Iron Horizon

American railroading from 1860s steam to modern diesel: drive trains, build your own routes, run a railway, and do
it all together in multiplayer. Full sim or easy controls, the same physics underneath. Built in Hearth Engine.

## Where things are

- `Gem/Source/Sim/`: the train physics and track, plain C++ with no engine headers (tested on its own).
  - `Track.*`: track as smooth curves measured by distance along the rails (grade, curve radius, banking), and the
    first test line (about 4 miles: a 1.8% climb, two curves, level ends).
  - `Train.*`: cars on the track with slack in the couplers; gravity, rolling, air and curve resistance; an
    8-notch diesel with load-up, wheel slip, sand and dynamic brake; US freight air brakes (the reduction travels
    down the train, reservoirs recharge slowly); the easy-controls driver.
- `Gem/Tests/SimTests.cpp`: the physics checks (`.github/workflows/sim-tests.yml` runs them on every push).
- Design notes and the plan: the owner's hearth-workspace repo, `iron-horizon/notes/design`.

Run the checks: `g++ -std=c++17 -O2 -I Gem/Source Gem/Source/Sim/*.cpp Gem/Tests/SimTests.cpp -o sim-tests && ./sim-tests`
