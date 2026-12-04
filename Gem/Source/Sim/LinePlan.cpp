#include "LinePlan.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace IronHorizon::Sim
{
    const TrackSpec& LinePlan::MainAt(double m) const
    {
        for (auto it = stretches.rbegin(); it != stretches.rend(); ++it)
            if (m >= it->from && m < it->to) return it->spec;
        return main;
    }

    const TrackSpec& LinePlan::SidingSpec(int siding) const
    {
        return siding >= 0 && siding < int(sidings.size()) ? sidings[siding] : main;
    }

    double TurnoutMph(int number)
    {
        if (number <= 6) return 10.0;
        if (number <= 8) return 15.0;
        if (number <= 10) return 20.0;
        if (number <= 12) return 25.0;
        if (number <= 15) return 30.0;
        if (number <= 20) return 40.0;
        return 50.0;
    }

    std::vector<SpeedZone> PostedSpeeds(const TrackSpline& main, const LinePlan& plan, bool passenger)
    {
        const double step = 20.0, reach = 150.0;   // a curve's limit starts a little before it and ends a little past
        const double length = main.Length();
        const int n = int(length / step) + 1;
        std::vector<double> raw(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i)
        {
            const double s = std::min(length, i * step);
            double v = TrackMaxMph(plan.MainAt(s), passenger);
            const TrackPoint p = main.At(s);
            if (p.radius > 0)
            {
                const double degree = DegreeOfCurve(p.radius / 0.3048);
                const double elevation = DesignElevationInches(degree, plan.curveDesignMph);
                v = std::min(v, std::floor(CurveMaxMph(degree, elevation) / 5.0) * 5.0);
            }
            raw[size_t(i)] = v;
        }
        const int w = int(reach / step);
        std::vector<SpeedZone> zones;
        for (int i = 0; i < n; ++i)
        {
            double v = 1e9;
            for (int k = std::max(0, i - w); k <= std::min(n - 1, i + w); ++k) v = std::min(v, raw[size_t(k)]);
            const double s = i * step;
            if (!zones.empty() && zones.back().mph == v) zones.back().to = std::min(length, s + step);
            else zones.push_back({s, std::min(length, s + step), v});
        }
        // no zone shorter than 0.4 mi faster than both its neighbours: run it at the lower of them (a timetable doesn't
        // post a 300 yd stretch at 60 between two 40s)
        const double shortest = 0.4 * 1609.344;
        for (bool changed = true; changed;)
        {
            changed = false;
            for (size_t i = 0; i < zones.size(); ++i)
            {
                SpeedZone& z = zones[i];
                if (z.to - z.from >= shortest) continue;
                const double before = i > 0 ? zones[i - 1].mph : -1.0, after = i + 1 < zones.size() ? zones[i + 1].mph : -1.0;
                const double lower = before < 0 ? after : after < 0 ? before : std::min(before, after);
                if (lower >= 0 && z.mph > lower)
                {
                    z.mph = lower;
                    changed = true;
                }
            }
            std::vector<SpeedZone> merged;
            for (const SpeedZone& z : zones)
            {
                if (!merged.empty() && merged.back().mph == z.mph) merged.back().to = z.to;
                else merged.push_back(z);
            }
            if (merged.size() != zones.size()) changed = true;
            zones.swap(merged);
        }
        return zones;
    }

    double ZoneMph(const std::vector<SpeedZone>& zones, double m)
    {
        for (const SpeedZone& z : zones)
            if (m >= z.from && m < z.to) return z.mph;
        return zones.empty() ? 0.0 : zones.back().mph;
    }

    double AllowedMph(const std::vector<SpeedZone>& zones, double head, double rear, int dir, double decel)
    {
        const double lo = std::min(head, rear), hi = std::max(head, rear);
        double limit = 1e9;
        for (const SpeedZone& z : zones)
        {
            if (z.to > lo && z.from <= hi) limit = std::min(limit, z.mph);
            const double start = dir > 0 ? z.from : z.to;
            const double d = (start - head) * dir;   // how far ahead its near end is
            if (d > 0 && d < 8000.0)
            {
                const double v = z.mph / 2.23694;
                const double can = std::sqrt(v * v + 2.0 * decel * std::max(0.0, d - 100.0)) * 2.23694;
                limit = std::min(limit, can);
            }
        }
        return limit;
    }

    LinePlan TestLinePlan(double mainLength, const std::vector<Sim::SidingSpec>& sidings)
    {
        LinePlan plan;
        plan.main = FindPreset("modern-main")->spec;
        const double yard = 0.6 * 1609.344;
        plan.stretches.push_back({0.0, yard, FindPreset("yard")->spec});
        plan.stretches.push_back({mainLength - yard, mainLength + 1.0, FindPreset("yard")->spec});
        for (const Sim::SidingSpec& s : sidings)
        {
            const bool yardTrack = std::strstr(s.name, "yard") || std::strstr(s.name, "Yard");
            const bool spur = std::strstr(s.name, "spur") || std::strstr(s.name, "Spur");
            plan.sidings.push_back(FindPreset(yardTrack ? "yard" : spur ? "industry" : "siding")->spec);
        }
        return plan;
    }
}
