# The engine's terrain material type, copied into the project

A copy of the Terrain gem's `Materials/Terrain/PbrTerrain.materialtype` (with its `DefaultPbrTerrain.material` and
`TerrainOverrideParallax.lua`), at the same asset path so the project's copy is the one built, against the project's
own terrain shaders (`Shaders/Terrain/`). One change: two settings, `ihSnow` and `ihAutumn` (0-1), feed the
shaders' `m_ihSnow` and `m_ihAutumn`; the game's calendar sets them on the terrain's shared material so the ground
follows the seasons (Dec 3, 2026: global shader options were tried first, but the material ignored them).

To take an engine update: copy the three files again and re-add the two settings.
