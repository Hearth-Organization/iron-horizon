# Terrain shaders (Iron Horizon's copy)

The engine's Terrain gem shaders (`Gems/Terrain/Assets/Shaders/Terrain` in hearth-engine, unchanged since Sept 2026),
copied here so the project's copy wins (same asset path; the shader compiler also looks in a shader's own folder
first). Changes (each marked "Iron Horizon"):

- `TerrainDetailHelpers.azsli` `SampleTexture` reads each ground texture at offsets picked by a smooth noise and
  blends them at the seams (Inigo Quilez's texture variation), so the ground's tiles never line up.
- `TerrainPBR_ForwardPass.azsl`: the ground shines less (specular F0 about 2%) and its sky reflection is occluded by
  its own ambient occlusion, so shaded ground isn't tinted navy by the sky.

To take an engine update: copy the folder again and re-apply those changes.
