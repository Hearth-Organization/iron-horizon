#include "Turnout.h"
#include "LinePlan.h"
#include "TrackKind.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    const std::vector<int>& TurnoutNumbers()
    {
        static const std::vector<int> numbers = {6, 8, 10, 12, 15, 20, 24};
        return numbers;
    }

    TurnoutGeometry TurnoutFor(int number, double gaugeIn)
    {
        TurnoutGeometry t;
        t.number = number;
        const double frog = 2.0 * std::atan(1.0 / (2.0 * number));
        t.frogAngleDeg = frog * 180.0 / M_PI;
        const double gauge = gaugeIn / 12.0;
        // a curve leaving the straight rail and reaching the frog `gauge` out, at the frog angle
        t.leadRadiusFt = gauge / (1.0 - std::cos(frog)) + gauge / 2.0;   // measured on the track's centre
        t.leadFt = (t.leadRadiusFt - gauge / 2.0) * std::sin(frog);
        t.degreeOfCurve = DegreeOfCurve(t.leadRadiusFt);
        t.divergingMph = TurnoutMph(number);
        return t;
    }

    double TurnoutOffsetFt(const TurnoutGeometry& t, double along, double gaugeIn)
    {
        if (along <= 0.0) return 0.0;
        const double r = t.leadRadiusFt - gaugeIn / 24.0;   // the rail's own curve
        const double frog = t.frogAngleDeg * M_PI / 180.0;
        if (along <= t.leadFt) return r - std::sqrt(std::max(0.0, r * r - along * along));
        return r * (1.0 - std::cos(frog)) + (along - t.leadFt) * std::tan(frog);
    }

    double CrossoverLengthFt(int number, double centresFt, double gaugeIn)
    {
        const TurnoutGeometry t = TurnoutFor(number, gaugeIn);
        const double frog = t.frogAngleDeg * M_PI / 180.0;
        const double gauge = gaugeIn / 12.0;
        // each turnout takes the track `gauge` over by its frog; the straight between the frogs makes up the rest
        const double between = std::max(0.0, centresFt - 2.0 * gauge) / std::tan(frog);
        return 2.0 * t.leadFt + between;
    }

    DiamondKind DiamondFor(double angle)
    {
        if (angle >= 14.0) return DiamondKind::Rigid;
        if (angle >= 5.5) return DiamondKind::MovablePoint;
        return DiamondKind::TooFlat;
    }

    double FoulingPointFt(const TurnoutGeometry& t, double clearanceFt, double gaugeIn)
    {
        double lo = 0.0, hi = 2000.0;
        for (int i = 0; i < 60; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            (TurnoutOffsetFt(t, mid, gaugeIn) < clearanceFt ? lo : hi) = mid;
        }
        return hi;
    }

    namespace
    {
        struct Diverge { double r, theta, straight; };
        Diverge DivergeFor(int number, double offsetM)
        {
            const TurnoutGeometry t = TurnoutFor(number);
            Diverge d;
            d.r = t.leadRadiusFt * 0.3048;
            d.theta = t.frogAngleDeg * M_PI / 180.0;
            const double bends = 2.0 * d.r * (1.0 - std::cos(d.theta));
            if (offsetM < bends)
            {
                // too close for the full frog angle: the two curves meet at a smaller angle
                d.theta = std::acos(1.0 - offsetM / (2.0 * d.r));
                d.straight = 0.0;
            }
            else
            {
                d.straight = (offsetM - bends) / std::sin(d.theta);
            }
            return d;
        }
    }

    double DivergeLengthM(int number, double offsetM)
    {
        const Diverge d = DivergeFor(number, offsetM);
        return 2.0 * d.r * std::sin(d.theta) + d.straight * std::cos(d.theta);
    }

    double DivergeOffsetM(int number, double offsetM, double x)
    {
        const Diverge d = DivergeFor(number, offsetM);
        const double x1 = d.r * std::sin(d.theta), y1 = d.r * (1.0 - std::cos(d.theta));
        const double x2 = x1 + d.straight * std::cos(d.theta);
        const double x3 = x2 + x1;
        if (x <= 0.0) return 0.0;
        if (x <= x1) return d.r - std::sqrt(std::max(0.0, d.r * d.r - x * x));
        if (x <= x2) return y1 + (x - x1) * std::tan(d.theta);
        if (x <= x3)
        {
            const double u = x3 - x;   // from the far end, where it's parallel again
            return offsetM - (d.r - std::sqrt(std::max(0.0, d.r * d.r - u * u)));
        }
        return offsetM;
    }

    double FrogAlongM(int number)
    {
        const double gauge = 1.435 + 0.074;   // rail centres
        // the diverging centre is a rail-centre spacing out where its near rail meets the straight track's far rail
        double lo = 0.0, hi = 200.0;
        for (int i = 0; i < 60; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            (DivergeOffsetM(number, 100.0, mid) < gauge ? lo : hi) = mid;
        }
        return hi;
    }
}
