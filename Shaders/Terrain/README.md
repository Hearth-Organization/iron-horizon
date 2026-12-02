# Terrain shaders (Iron Horizon's copy)

The engine's Terrain gem shaders (`Gems/Terrain/Assets/Shaders/Terrain` in hearth-engine, unchanged since Sept 2026),
copied here so the project's copy wins (same asset path; the shader compiler also looks in a shader's own folder
first). The only change: `TerrainDetailHelpers.azsli` `SampleTexture` reads each ground texture twice at offsets picked
by a smooth noise and blends them (Inigo Quilez's texture variation), so the ground's tiles never line up.

To take an engine update: copy the folder again and re-apply that one function.
