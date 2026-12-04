#pragma once
// Iron Horizon: the graphics settings (Dec 4): presets and each setting, kept in a file as they change. The settings
// page (mockups G1/G2, waiting for the owner's pick) and the ih_graphics console command both work through this.
// Saved safely: written to a new file and swapped in, the last good copy kept as .bak, never written over by
// defaults when the file couldn't be read.
#include <AzCore/std/string/string.h>

namespace IronHorizon
{
    struct GraphicsSettings
    {
        enum Preset { Low, Medium, High, Ultra, Custom };
        int preset = High;
        float grass = 1.0f;        // GPU grass reach, x the usual (160 m oval at High)
        float trees = 120.0f;      // m: trees in full detail
        float forest = 3000.0f;    // m: the impostor forest on the hills
        float water = 350.0f;      // m: flood water drawn out to (snow layer 0.4 of it)
        float weather = 1.0f;      // share of the falling rain and snow drawn
        bool lens = true;          // drops and frost on the lens
        int shadows = 2;           // 0 low .. 2 high
        int reflections = 1;       // 0 off, 1 screen space, 2 ray traced
        bool occlusion = true, eye = true, taa = true, motionBlur = false;
        int fpsLimit = 0;          // 0 none, else 30 or 60
        bool fitRoute = true;      // distances fitted to the route's size

        //! the preset's values, fitted to a route this many miles long when asked (a small route can see farther)
        static GraphicsSettings Make(int preset, double routeMiles, bool fitRoute = true);
        bool Load(const char* path, bool& existed);
        bool Save(const char* path) const;
        bool Set(const AZStd::string& name, const AZStd::string& value);   // one setting by name; makes it Custom
        AZStd::string Describe() const;
    };
}
