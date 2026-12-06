# Look check: real reference photos

This folder holds the method from world-taste (github.com/StarKnightt/world-taste, MIT; see LICENSE-world-taste):
every fixed shot is compared with real photos of the same kind of place.

- `plan.json`: which photos to look for, per shot (Wikimedia Commons searches, free licences only).
- `refs.mjs`: world-taste's collector, unchanged. Run `node Tools/refs/refs.mjs --plan Tools/refs/plan.json --out <dir>`
  and it writes `<dir>/<shot>/` plus CREDITS.md. Photos are for comparison only and are never shipped. They're kept in
  hearth-workspace `iron-horizon/research/look-refs`.
- `shots.json`: the game commands that frame each shot (take them with `ih_hud 0`).
- To check, run `python3 Tools/look_check.py OUT.jpg shot.png=<refs dir>/<shot> ...`.
