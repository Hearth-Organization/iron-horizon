#pragma once

#include <algorithm>

// Small helpers shared by the sim files. Kept in one place because the engine builds several .cpp files as one
// (unity build), so a helper defined in two files clashes.
namespace IronHorizon::Sim
{
    inline double Sign(double v) { return v > 0 ? 1.0 : (v < 0 ? -1.0 : 0.0); }

    // Moves value toward target by at most rate * dt.
    inline double Approach(double value, double target, double rate, double dt)
    {
        const double step = rate * dt;
        return value < target ? std::min(target, value + step) : std::max(target, value - step);
    }
}
