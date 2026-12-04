#pragma once
// Iron Horizon: what a piece of track is built from, and the rules it runs under (Dec 4, the owner: "we need just as
// many types of track like trainz 22 does"). Plain C++ (no engine headers).
//
// Trainz has thousands of separate track assets; we have one track with settings, each one a real American choice:
// rail weight and jointed or welded rail, wood, concrete or steel ties, the ballast, the gauge, the FRA track class
// (which sets the speed limit and how rough the track may be), what the track is for, its condition (it wears), and
// overhead wire or third rail. US units here (inches, feet, mph, pounds), because that's how US railroads build and
// rule it; the sim converts at the edges.
//
// Sources: FRA Track Safety Standards (49 CFR 213: 213.9 speeds by class, 213.57 curves, 213.63 surface), AREMA
// rail sections and spiral lengths. Checked against the documents as each part is built.

#include <string>
#include <vector>

namespace IronHorizon::Sim
{
    enum class RailJoints { Jointed, Welded };             // jointed: 39 ft rails bolted together; welded: CWR
    enum class TieKind { Wood, Concrete, Steel };
    enum class BallastKind { Granite, TrapRock, Slag, Cinders, Dirt, Paved };
    enum class GaugeKind { Standard, Narrow3ft, Dual };
    enum class TrackUse { Main, Siding, Yard, Industry, Branch, Street };
    enum class Power { None, Catenary, ThirdRail };

    struct TrackSpec
    {
        int railLb = 136;                     // rail weight, lb per yard (60 .. 141)
        RailJoints joints = RailJoints::Welded;
        TieKind ties = TieKind::Concrete;
        bool weatheredTies = false;           // old grey wood with checks and splits
        BallastKind ballast = BallastKind::Granite;
        GaugeKind gauge = GaugeKind::Standard;
        int fraClass = 4;                     // 0: excepted track, 1 .. 9
        TrackUse use = TrackUse::Main;
        double condition = 0.85;              // 0 (falling apart) .. 1 (just surfaced); wears with traffic
        Power power = Power::None;
    };

    // A rail section (AREMA and older ASCE sections), inches.
    struct RailSection
    {
        int lb;
        double height, baseWidth, headWidth, web;
    };
    RailSection RailFor(int railLb);          // the nearest real section
    const std::vector<int>& RailWeights();    // the weights we offer

    // Track gauge, inches (4 ft 8.5 in standard; 3 ft narrow; dual: standard, with a third rail for narrow).
    double GaugeInches(GaugeKind gauge);
    // Tie spacing, inches: wood 19.5, concrete 24, steel 24.
    double TieSpacingInches(TieKind ties);
    // Jointed rail comes in 39 ft lengths.
    constexpr double JointSpacingFt = 39.0;

    // FRA 213.9: the most a train may run on track of this class (mph); passenger trains may run faster than
    // freight on classes 1-5. Excepted track (class 0): 10 mph freight, no passenger trains (returns 0).
    double ClassMaxMph(int fraClass, bool passenger);
    // FRA 213.63: the most a rail's surface may dip or rise from a 62 ft chord on this class, inches. Track in
    // condition 0 is right at the limit; condition 1 is a small part of it.
    double SurfaceLimitInches(int fraClass);
    // What the track is for limits the speed too: yards and industry tracks are run at restricted speed (10 mph),
    // street running is slow (20 mph).
    double UseMaxMph(TrackUse use);

    // Curves the American way: degree of curve, chord definition (the angle a 100 ft chord turns through).
    double DegreeOfCurve(double radiusFt);
    double RadiusForDegree(double degree);
    // FRA 213.57: the fastest a train may take a curve with this much superelevation (inches) and unbalance
    // (3 in for ordinary trains, up to 4 in for trains approved for it): V = sqrt((Ea + Eu) / (0.0007 D)).
    double CurveMaxMph(double degree, double elevationIn, double unbalanceIn = 3.0);
    // The superelevation a curve gets for its design speed: balanced elevation less 1.5 in of unbalance (so slow
    // heavy freight doesn't grind the low rail), at most 6 in, in quarter inches.
    double DesignElevationInches(double degree, double designMph);
    // AREMA: a spiral long enough for the elevation to run in gently (ft): the longest of 62 Ea, 1.22 Ea V and
    // 1.63 Eu V.
    double SpiralLengthFt(double elevationIn, double unbalanceIn, double mph);

    // The speed limit on a piece of track: its class and use, rounded down to 5 mph like a timetable's.
    double TrackMaxMph(const TrackSpec& spec, bool passenger);

    // How the track lies at a distance along it, from its condition and class: dips and kinks that grow as it
    // wears, and the low joints every 39 ft on jointed rail. Feet of offset (vertical, lateral) and the cross-level
    // (one rail lower than the other, inches). Deterministic: the same track rides the same every time.
    struct TrackLie
    {
        double verticalFt = 0, lateralFt = 0, crossLevelIn = 0;
        bool atJoint = false;    // a wheel is over a rail joint here (the clickety-clack)
    };
    TrackLie LieAt(const TrackSpec& spec, double distanceFt, unsigned seed = 0);

    // Wear: track loses condition with the tonnage over it (million gross tons), faster on light rail, wood ties and
    // poor ballast; a surfacing gang brings it back. Returns the new condition.
    double Wear(const TrackSpec& spec, double grossTons);

    // Ready-made kinds, like the Trainz track list but real American track.
    struct TrackPreset
    {
        const char* id;      // console and save name
        const char* name;    // shown in the route editor
        TrackSpec spec;
    };
    const std::vector<TrackPreset>& TrackPresets();
    const TrackPreset* FindPreset(const std::string& id);
    // A one-line description: "136 lb welded, concrete ties, granite, Class 4 main".
    std::string Describe(const TrackSpec& spec);
}
