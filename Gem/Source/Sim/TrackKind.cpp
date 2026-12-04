#include "TrackKind.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace IronHorizon::Sim
{
    namespace
    {
        // height, base, head width, web (in); AREMA RE sections, ARA-A and ASCE for the light old ones
        const RailSection Sections[] = {
            {60, 4.25, 4.25, 2.375, 0.5},           {70, 4.625, 4.625, 2.4375, 0.515625},
            {85, 5.1875, 5.1875, 2.5625, 0.5625},  {90, 5.625, 5.125, 2.5625, 0.5625},   {100, 6.0, 5.5, 2.6875, 0.5625},
            {112, 6.625, 5.5, 2.71875, 0.59375},   {115, 6.625, 5.5, 2.71875, 0.625},    {132, 7.125, 6.0, 3.0, 0.65625},
            {136, 7.3125, 6.0, 2.9375, 0.6875},    {141, 7.4375, 6.0, 3.0, 0.6875},
        };

        double TrackHash(unsigned n)
        {
            n = (n << 13U) ^ n;
            return 1.0 - double((n * (n * n * 15731U + 789221U) + 1376312589U) & 0x7fffffffU) / 1073741824.0;
        }

        // smooth noise along the track: random heights at every `wave` ft, eased between
        double TrackWave(double x, double wave, unsigned seed)
        {
            const double f = x / wave;
            const double i = std::floor(f);
            const double t = f - i;
            const double s = t * t * (3.0 - 2.0 * t);
            const unsigned k = static_cast<unsigned>(static_cast<long long>(i)) * 7919U + seed * 104729U;
            return TrackHash(k) * (1.0 - s) + TrackHash(k + 7919U) * s;
        }
    }

    const std::vector<int>& RailWeights()
    {
        static const std::vector<int> weights = [] {
            std::vector<int> w;
            for (const RailSection& s : Sections) w.push_back(s.lb);
            return w;
        }();
        return weights;
    }

    RailSection RailFor(int railLb)
    {
        const RailSection* best = &Sections[0];
        for (const RailSection& s : Sections)
            if (std::abs(s.lb - railLb) < std::abs(best->lb - railLb)) best = &s;
        return *best;
    }

    double GaugeInches(GaugeKind gauge)
    {
        return gauge == GaugeKind::Narrow3ft ? 36.0 : 56.5;
    }

    double TieSpacingInches(TieKind ties)
    {
        return ties == TieKind::Wood ? 19.5 : 24.0;
    }

    double ClassMaxMph(int fraClass, bool passenger)
    {
        switch (std::clamp(fraClass, 0, 9))
        {
        case 0: return passenger ? 0.0 : 10.0;
        case 1: return passenger ? 15.0 : 10.0;
        case 2: return passenger ? 30.0 : 25.0;
        case 3: return passenger ? 60.0 : 40.0;
        case 4: return passenger ? 80.0 : 60.0;
        case 5: return passenger ? 90.0 : 80.0;
        case 6: return 110.0;
        case 7: return 125.0;
        case 8: return 160.0;
        default: return 220.0;
        }
    }

    double SurfaceLimitInches(int fraClass)
    {
        static const double limits[] = {3.5, 3.0, 2.75, 2.25, 2.0, 1.25, 1.0, 1.0, 0.75, 0.5};
        return limits[std::clamp(fraClass, 0, 9)];
    }

    double UseMaxMph(TrackUse use)
    {
        switch (use)
        {
        case TrackUse::Yard:
        case TrackUse::Industry: return 10.0;
        case TrackUse::Street: return 20.0;
        default: return 1000.0;
        }
    }

    double DegreeOfCurve(double radiusFt)
    {
        if (radiusFt <= 50.0) return 180.0;
        return 2.0 * std::asin(50.0 / radiusFt) * 180.0 / M_PI;
    }

    double RadiusForDegree(double degree)
    {
        if (degree <= 0.0) return 0.0;
        return 50.0 / std::sin(degree * 0.5 * M_PI / 180.0);
    }

    double CurveMaxMph(double degree, double elevationIn, double unbalanceIn)
    {
        if (degree <= 0.0) return 1000.0;
        return std::sqrt((elevationIn + unbalanceIn) / (0.0007 * degree));
    }

    double DesignElevationInches(double degree, double designMph)
    {
        const double balanced = 0.0007 * degree * designMph * designMph;
        const double e = std::clamp(balanced - 1.5, 0.0, 6.0);
        return std::round(e * 4.0) / 4.0;
    }

    double SpiralLengthFt(double elevationIn, double unbalanceIn, double mph)
    {
        return std::max({62.0 * elevationIn, 1.22 * elevationIn * mph, 1.63 * unbalanceIn * mph});
    }

    double TrackMaxMph(const TrackSpec& spec, bool passenger)
    {
        const double v = std::min(ClassMaxMph(spec.fraClass, passenger), UseMaxMph(spec.use));
        return std::floor(v / 5.0) * 5.0;
    }

    TrackLie LieAt(const TrackSpec& spec, double distanceFt, unsigned seed)
    {
        TrackLie lie;
        // a chord deviation of L means dips about L/2 deep; good track is a small part of what's allowed
        const double worn = std::clamp(1.0 - spec.condition, 0.0, 1.0);
        const double amplitudeIn = SurfaceLimitInches(spec.fraClass) * 0.5 * (0.12 + 0.88 * worn);
        const double x = distanceFt;
        const double vertical = 0.65 * TrackWave(x, 62.0, seed) + 0.35 * TrackWave(x, 19.0, seed + 11U);
        const double lateral = 0.7 * TrackWave(x, 78.0, seed + 23U) + 0.3 * TrackWave(x, 26.0, seed + 37U);
        const double cross = TrackWave(x, 55.0, seed + 51U);
        lie.verticalFt = amplitudeIn * vertical / 12.0;
        lie.lateralFt = 0.6 * amplitudeIn * lateral / 12.0;
        lie.crossLevelIn = 0.8 * amplitudeIn * cross;
        if (spec.joints == RailJoints::Jointed)
        {
            // US jointed rail is laid with the joints staggered: each rail's joint is opposite the middle of the other's
            const double half = JointSpacingFt * 0.5;
            const double m = std::fmod(std::fabs(x), half);
            const double d = std::min(m, half - m);   // ft to the nearest joint on either rail
            lie.atJoint = d < 0.5;
            if (d < 3.0)
            {
                // the joint sits low: a short dip, deeper as the track wears
                const double dip = (0.04 + 0.25 * worn) * 0.5 * (1.0 + std::cos(M_PI * d / 3.0));
                lie.verticalFt -= dip / 12.0;
                const bool leftRail = std::fmod(std::fabs(x) + 1.0, JointSpacingFt) < half + 1.0;
                lie.crossLevelIn += (leftRail ? dip : -dip) * 0.7;
            }
        }
        return lie;
    }

    double Wear(const TrackSpec& spec, double grossTons)
    {
        double rate = 0.010;  // condition lost per million gross tons on heavy welded track on concrete and granite
        const double rail = 136.0 / std::max(60, spec.railLb);
        rate *= rail * rail;
        if (spec.joints == RailJoints::Jointed) rate *= 1.5;
        if (spec.ties == TieKind::Wood) rate *= spec.weatheredTies ? 1.8 : 1.3;
        switch (spec.ballast)
        {
        case BallastKind::Slag: rate *= 1.1; break;
        case BallastKind::Cinders: rate *= 1.6; break;
        case BallastKind::Dirt: rate *= 2.2; break;
        default: break;
        }
        return std::clamp(spec.condition - rate * grossTons / 1.0e6, 0.0, 1.0);
    }

    const std::vector<TrackPreset>& TrackPresets()
    {
        auto make = [](int lb, RailJoints j, TieKind t, bool old, BallastKind b, GaugeKind g, int cls, TrackUse u, double cond,
                       Power p = Power::None)
        {
            TrackSpec s;
            s.railLb = lb; s.joints = j; s.ties = t; s.weatheredTies = old; s.ballast = b; s.gauge = g;
            s.fraClass = cls; s.use = u; s.condition = cond; s.power = p;
            return s;
        };
        using J = RailJoints; using T = TieKind; using B = BallastKind; using G = GaugeKind; using U = TrackUse;
        static const std::vector<TrackPreset> presets = {
            {"modern-main", "Modern main line", make(136, J::Welded, T::Concrete, false, B::Granite, G::Standard, 4, U::Main, 0.85)},
            {"heavy-main", "Heavy-haul main", make(141, J::Welded, T::Concrete, false, B::TrapRock, G::Standard, 4, U::Main, 0.9)},
            {"fast-passenger", "Fast passenger main", make(136, J::Welded, T::Concrete, false, B::Granite, G::Standard, 6, U::Main, 0.95)},
            {"wood-main", "Main on wood ties", make(136, J::Welded, T::Wood, false, B::Granite, G::Standard, 4, U::Main, 0.8)},
            {"1950s-main", "1950s main line", make(132, J::Jointed, T::Wood, false, B::Slag, G::Standard, 4, U::Main, 0.75)},
            {"1900s-main", "1900s main line", make(90, J::Jointed, T::Wood, false, B::Cinders, G::Standard, 3, U::Main, 0.7)},
            {"siding", "Passing siding", make(115, J::Welded, T::Wood, false, B::Granite, G::Standard, 2, U::Siding, 0.7)},
            {"branch", "Branch line", make(115, J::Jointed, T::Wood, true, B::Slag, G::Standard, 2, U::Branch, 0.55)},
            {"weedy-branch", "Weedy branch", make(90, J::Jointed, T::Wood, true, B::Dirt, G::Standard, 1, U::Branch, 0.35)},
            {"yard", "Yard track", make(112, J::Jointed, T::Wood, true, B::Cinders, G::Standard, 1, U::Yard, 0.5)},
            {"industry", "Industry spur", make(100, J::Jointed, T::Wood, true, B::Dirt, G::Standard, 1, U::Industry, 0.45)},
            {"street", "Street running", make(115, J::Welded, T::Concrete, false, B::Paved, G::Standard, 2, U::Street, 0.8)},
            {"narrow-gauge", "3 ft narrow gauge", make(70, J::Jointed, T::Wood, true, B::Cinders, G::Narrow3ft, 2, U::Main, 0.55)},
            {"dual-gauge", "Dual gauge", make(90, J::Jointed, T::Wood, false, B::Cinders, G::Dual, 2, U::Main, 0.6)},
            {"electric-main", "Electrified main", make(136, J::Welded, T::Concrete, false, B::Granite, G::Standard, 6, U::Main, 0.95, Power::Catenary)},
            {"third-rail", "Third-rail commuter", make(115, J::Welded, T::Wood, false, B::Granite, G::Standard, 4, U::Main, 0.8, Power::ThirdRail)},
        };
        return presets;
    }

    const TrackPreset* FindPreset(const std::string& id)
    {
        for (const TrackPreset& p : TrackPresets())
            if (id == p.id) return &p;
        return nullptr;
    }

    std::string Describe(const TrackSpec& s)
    {
        static const char* ties[] = {"wood", "concrete", "steel"};
        static const char* ballast[] = {"granite", "trap rock", "slag", "cinders", "dirt", "paved"};
        static const char* uses[] = {"main", "siding", "yard", "industry", "branch", "street"};
        static const char* power[] = {"", ", overhead wire", ", third rail"};
        const char* gauge = s.gauge == GaugeKind::Narrow3ft ? ", 3 ft gauge" : s.gauge == GaugeKind::Dual ? ", dual gauge" : "";
        char cls[24];
        if (s.fraClass == 0) std::snprintf(cls, sizeof cls, "excepted");
        else std::snprintf(cls, sizeof cls, "Class %d", s.fraClass);
        char buf[240];
        std::snprintf(buf, sizeof buf, "%d lb %s, %s%s ties, %s, %s %s%s%s, %.0f%% condition", RailFor(s.railLb).lb,
                      s.joints == RailJoints::Welded ? "welded" : "jointed", s.weatheredTies ? "old " : "", ties[int(s.ties)],
                      ballast[int(s.ballast)], cls, uses[int(s.use)], gauge, power[int(s.power)], s.condition * 100.0);
        return buf;
    }
}
