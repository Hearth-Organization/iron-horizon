#pragma once
// Iron Horizon: turnouts by number (Dec 4, track plan step 2), the way US railroads specify them. A No. N turnout's
// frog spreads 1 unit for every N along it (frog angle 2 atan(1 / 2N)); the bigger the number the gentler the curve
// through it and the faster a train may take the diverging route. Plain C++; feet unless named.
//
// The geometry here is the simple circular-lead turnout (one curve from the points to the frog, tangent at both
// ends), which is how a turnout's lead radius is first worked out; AREMA's tables differ a little because real
// switch points start at an angle and frogs are straight. Checked against the AREMA plans as each part is drawn.

#include <vector>

namespace IronHorizon::Sim
{
    struct TurnoutGeometry
    {
        int number = 10;
        double frogAngleDeg = 0;    // the angle the two routes cross at in the frog
        double leadRadiusFt = 0;    // the diverging route's curve
        double leadFt = 0;          // from the switch points to the frog's point, along the straight route
        double degreeOfCurve = 0;   // the lead curve, chord definition
        double divergingMph = 0;    // the speed the timetable allows through it (TurnoutMph)
    };
    TurnoutGeometry TurnoutFor(int number, double gaugeIn = 56.5);
    const std::vector<int>& TurnoutNumbers();   // 6, 8, 10, 12, 15, 20, 24

    // A crossover between two parallel tracks `centresFt` apart (two turnouts back to back, frog to frog straight
    // between them): its length along the tracks.
    double CrossoverLengthFt(int number, double centresFt = 14.0, double gaugeIn = 56.5);

    // How far out the diverging route is from the straight one, a distance `alongFt` past the points (0 at the
    // points; it grows along the lead curve, then straight on at the frog angle).
    double TurnoutOffsetFt(const TurnoutGeometry& t, double alongFt, double gaugeIn = 56.5);

    // Where two tracks crossing at this angle need a diamond rather than a turnout, and which kind: a rigid diamond
    // (cast frogs) is fine from 90 down to about 14 degrees... lower than that the frogs get too long and a movable-
    // point diamond is used (main lines down to ~6 degrees).
    enum class DiamondKind { Rigid, MovablePoint, TooFlat };
    DiamondKind DiamondFor(double crossingAngleDeg);

    // A siding leaving a straight track through a No. N turnout and running parallel `offsetM` away (metres): the
    // turnout's lead curve, straight on at the frog angle, then a reverse curve of the same radius back to parallel.
    // The diverging track's centre is this far out `alongM` past the points.
    double DivergeOffsetM(int number, double offsetM, double alongM);
    // how far along the straight track that takes (m)
    double DivergeLengthM(int number, double offsetM);
    // where the frog's point is, m past the points (the diverging route's near rail crosses the straight route's)
    double FrogAlongM(int number);

    // Derails (stop runaway cars before they foul the main): a derail sits clear of the main's fouling point, at least
    // this far back from it along the spur.
    constexpr double DerailClearanceFt = 50.0;
    // The fouling point: where the two routes are 13 ft apart centre to centre (a car on one clears a car on the other),
    // ft past the points.
    double FoulingPointFt(const TurnoutGeometry& t, double clearanceFt = 13.0, double gaugeIn = 56.5);
}
