#pragma once

namespace IronHorizon::RayTracing
{
    //! True when ray-traced bounce light runs: the graphics card can ray trace (the Nvidia PC, not the laptop)
    //! and it hasn't been turned off with the /IronHorizon/Graphics/RayTracing setting.
    //! With it on, light bounces off the floor and walls, so Level 0 has fewer working lights to stay dark.
    bool IsOn();
} // namespace IronHorizon::RayTracing
