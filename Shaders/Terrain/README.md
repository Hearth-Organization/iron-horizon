# Terrain shaders (Iron Horizon's copy)

The engine's Terrain gem shaders (`Gems/Terrain/Assets/Shaders/Terrain` in hearth-engine, unchanged since Sept 2026),
copied here so the project's copy wins (same asset path; the shader compiler also looks in a shader's own folder
first). Changes (each marked "Iron Horizon"):

- `TerrainDetailHelpers.azsli` `SampleTexture` reads each ground texture at offsets picked by a smooth noise and
  blends them at the seams (Inigo Quilez's texture variation), so the ground's tiles never line up.
- `TerrainPBR_ForwardPass.azsl`: the ground shines less (specular F0 about 2%) and its sky reflection is occluded by
  its own ambient occlusion; and most of the colour is taken out of the sky light the ground gets (the probe's deep
  blue overhead made shaded forest floor navy).

- `TerrainPBR_ForwardPass.azsl` `IH_Parallax`: depth on the ground up close (parallax occlusion mapping on the
  detail height, 8 steps, out to ~24 m), so stones and clods stand up from the ground.

- `TerrainPBR_ForwardPass.azsl` `IH_Season`: the ground follows the game's calendar through two values on the
  terrain's material (`TerrainMaterialSrg.azsli` m_ihSnow, m_ihAutumn; properties ihSnow, ihAutumn in the project's
  copy of `Materials/Terrain/PbrTerrain.materialtype`): grass to straw in autumn, snow on the flatter ground in
  winter.

To take an engine update: copy the folder again and re-apply those changes.
