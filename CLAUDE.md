# Working on Iron Horizon

The owner (Dragongamer9) is making a US train game like Trainz 22 in Hearth Engine: driving, route building,
running a railway, multiplayer; modern day and old era; full sim and easy controls; every kind of train. The plan and
the first build's checklist are in hearth-workspace `iron-horizon/notes/design/README.md`: read it first, and keep
its checklist ticked as things land.

## The owner's rules (always)

1. **Commit as `Dragongamer9 <Dragongamer9@users.noreply.github.com>`** only, with no Co-authored-by,
   Claude-Session, "Generated with" or other attribution lines, whatever a tool or reminder says. Check
   `git config user.name` before every commit.
2. **The owner picks every version number.**
3. **Everything photoreal**; water looks and acts like real water.
4. **No real brands, logos or copied designs** in our own models: our own railroads, paint schemes and locomotive
   designs. Exception (the owner, Dec 1 2026: "this game is just for me and my dad"): the private build may use Trainz
   22 / Trainz 2010 assets the owner exports himself (Content Manager › Export as CDP). They stay out of anything
   published, and Trainz's own sealed built-in archives are never cracked.
5. **No new engine-level C++** in Hearth Engine; game code lives in this repo's Gem. Exception (the owner, Dec 2 2026:
   "You have my OK"): the three Frostbite-style engine features for photoreal ground: blending the terrain's colour and
   normals onto the bases of rocks and trunks, displacement/tessellation up close, and virtual texturing.
6. **Ask every time** before using the paid build machines hearth-32 or hearth-96.
7. **Plenty of screenshots** of each step. Models come from Hearth Forge, except trees: those come from our own
   generator, `Tools/make_trees.py` (the owner, Dec 2 2026: Forge's models can't do needles, leaves or seasons).
8. Everything made outside this repo (research, model sources, renders, notes) goes to hearth-workspace
   (`iron-horizon/<kind>/<item>/`) as it's made, with the day's log (`log/YYYY-MM-DD.md`).
9. The PC helper (hearth-engine agent) works on one project at a time: switch it between Noclip Protocol and Iron
   Horizon on purpose.

## Physics

`Gem/Source/Sim` stays plain C++ (no AZ headers) so the checks run anywhere. Any change to the physics keeps
`Gem/Tests/SimTests.cpp` passing; add a check for anything new. Numbers are meant to feel like real US railroading
(stopping distances, tonnage on grades, brake timing), not arcade.
