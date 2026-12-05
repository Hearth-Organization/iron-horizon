#pragma once
// Iron Horizon: track geometry, plain C++ (no engine headers) so it can be tested on its own.
//
// A track is a smooth curve through control points (Catmull-Rom, turned into cubic pieces), sampled into an
// arc-length table so anything on it is placed by distance along the rails: a car's centre at s metres, its
// heading, the grade under it and how tight the curve is. Units are metres; z is up.

#include <memory>
#include <vector>
#include <utility>

namespace IronHorizon::Sim
{
    struct Vec3
    {
        double x = 0, y = 0, z = 0;
        Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
        Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
        Vec3 operator*(double k) const { return {x * k, y * k, z * k}; }
        double Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
        Vec3 Cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
        double Length() const;
        Vec3 Normalized() const;
    };

    // What the rails are like at one point.
    struct TrackPoint
    {
        Vec3 position;      // centre of the track, top of rail
        Vec3 forward;       // unit, along increasing distance
        double grade = 0;   // rise over run (0.015 = 1.5%)
        double radius = 0;  // curve radius in metres; 0 = straight
        double bank = 0;    // superelevation, radians (outer rail higher)
    };

    // Anything a train can run along, measured by distance.
    class Track
    {
    public:
        virtual ~Track() = default;
        virtual double Length() const = 0;
        // Clamped to [0, Length()].
        virtual TrackPoint At(double distance) const = 0;
    };

    class TrackSpline : public Track
    {
    public:
        // Control points the curve passes through, in order. At least two. A line whose last point is its first (within
        // a metre) is a loop: distances wrap round it, and it runs on through the join with no kink.
        explicit TrackSpline(std::vector<Vec3> points, double sampleStep = 0.5);
        bool Closed() const { return m_closed; }
        // A distance on a loop brought into [0, Length()) (unchanged on a line with ends).
        double Wrap(double distance) const;

        double Length() const override { return m_length; }
        TrackPoint At(double distance) const override;

        // US standard gauge, 4 ft 8.5 in.
        static constexpr double Gauge = 1.435;
        // Bank for a curve designed for this speed (m/s): US practice, at most 6 inches of superelevation (TrackKind).
        static double BankFor(double radius, double designSpeed);

    private:
        Vec3 Evaluate(int piece, double t) const;
        std::vector<Vec3> m_points;
        std::vector<double> m_sampleDistance;  // arc length at each sample
        std::vector<int> m_samplePiece;
        std::vector<double> m_sampleT;
        double m_length = 0;
        bool m_closed = false;
        double m_designSpeed = 17.88;  // 40 mph: the mountain line's curves are elevated for its freight (LinePlan)
    };

    // A siding beside the main line: it leaves the main through a switch at `from`, runs alongside at `offset` metres
    // (+ to the left of the direction of travel), and comes back through a second switch at `to`.
    struct SidingSpec
    {
        const char* name = "";
        double from = 0, to = 0;     // on the main line, m
        double offset = 4.27;        // 14 ft track centres
        int number = 10;             // its turnouts' number (Turnout.h): the siding leaves and rejoins through them
    };

    // A spur: a dead-end track off the main line (Dec 5: the engine terminal's lead). It leaves through one switch at
    // `from` on the left (side 1) or right (-1) of the way the main runs, along its own centre line `points` (the
    // first point on the main at `from`), and ends where they end.
    struct SpurSpec
    {
        const char* name = "";
        double from = 0;             // the switch's points, m along its parent (the main line, or another spur)
        int number = 10;             // its turnout's number
        double side = -1;            // 1: leaves to the left; -1: to the right
        std::vector<Vec3> points;
        int parent = -1;             // -1: off the main line; else the spur it leaves (yard ladders, branches off branches)
        int kind = 0;                // 0 freight, 1 yard, 2 industry, 3 town (what track it's laid as)
        std::vector<std::pair<double, double>> bridges;   // spans carried on bridges (m along the spur)
        // an end loop (Dec 5, the owner: "make sure it dosnt end"): the spur's end runs back into the spur itself at
        // this far along it, the same way, so a train lined onto it goes round and round instead of reaching an end
        // (negative: a plain dead end)
        double loopAt = -1;
        // a connection to a city transit line (Dec 5): its own rails this far, then on along the transit line's track
        // (laid with that line; -1: all its own)
        double railsTo = -1;
    };

    // A city transit line (Dec 5: metro, commuter, streetcar): laid and graded now, not yet part of the network the
    // trains run on (electric trains later).
    struct TransitSpec
    {
        const char* name = "";
        int kind = 0;                // 0 metro, 1 commuter, 2 streetcar
        bool closed = false;         // a loop (the Lakeport Circle Line)
        std::vector<Vec3> points;
        std::vector<std::pair<double, double>> bridges;
    };

    // The line as a train sees it: the main line, and through each siding whose switches are lined for it. A
    // passing siding's two switches are worked together (one lever lines the siding at both ends).
    class TrackNetwork : public Track
    {
    public:
        TrackNetwork(std::vector<Vec3> main, const std::vector<SidingSpec>& sidings, const std::vector<SpurSpec>& spurs = {});

        double Length() const override { return m_length; }
        TrackPoint At(double distance) const override;

        const TrackSpline& Main() const { return m_main; }
        int SidingCount() const { return int(m_sidings.size()); }
        const SidingSpec& Siding(int i) const { return m_sidings[i].spec; }
        const TrackSpline& SidingTrack(int i) const { return *m_sidings[i].track; }
        bool Lined(int i) const { return m_sidings[i].lined; }
        // Line a siding (true) or the main (false). Distances along the route past the siding change by the
        // returned amount; move anything already past it by that much.
        double Line(int i, bool siding);
        // Where siding i starts and ends along the route as it is now.
        double RouteFrom(int i) const;
        double RouteTo(int i) const;
        // Where a point along the route is on the railway: which siding (-1: the main line) and how far along the
        // main line it is level with.
        struct Place { int siding = -1; double main = 0; int spur = -1; double along = 0; };   // along: m along the spur, on one
        Place Locate(double distance) const;
        // On a loop: a distance along the route brought into [0, Length()) (unchanged on a line with ends). A route
        // ending in a spur's end loop wraps from its end back to where the loop starts (LoopStart), not to 0.
        double WrapRoute(double distance) const;
        double LoopStart() const { return m_loopStart; }
        // A turntable on a spur (Dec 5: engine terminals): everything on spur `spur` from `from` on (the table's
        // bridge and the stall beyond it) turned `angle` radians about (cx, cy), so a train standing on the table turns
        // with it and drives off into whichever stall it now faces.
        void SetTable(int spur, double cx, double cy, double from, double angle);
        // Whether the route as lined now is a loop (the main is one and no spur is lined).
        bool RouteClosed() const { return m_routeClosed; }

        // The spurs. Lining one makes the route the main line up to its switch and then the spur, ending at the spur's
        // end. `lap` (on a loop, for a train coming round to the switch from beyond it): one whole lap of the main
        // first, so a train already past the switch keeps its place. Either way nothing on the route moves.
        int SpurCount() const { return int(m_spurs.size()); }
        const SpurSpec& Spur(int i) const { return m_spurs[i].spec; }
        const TrackSpline& SpurTrack(int i) const { return *m_spurs[i].track; }
        bool SpurLined(int i) const { return m_spurs[i].lined; }
        bool SpurLap(int i) const { return m_spurs[i].lap; }
        void LineSpur(int i, bool spur, bool lap = false);
        // where spur i's switch is along the route as it is now, and where the spur ends (its switch, if not lined)
        double SpurRouteFrom(int i) const;
        double SpurRouteTo(int i) const;
        // whether a train on the route can reach spur i's switch now (its parent spur is lined up to it)
        bool SpurReachable(int i) const;
        // the spur at the root of spur i's chain (the one off the main line)
        int SpurRoot(int i) const;

    private:
        struct SidingState
        {
            SidingSpec spec;
            std::unique_ptr<TrackSpline> track;
            bool lined = false;
        };
        struct SpurState
        {
            SpurSpec spec;
            std::unique_ptr<TrackSpline> track;
            bool lined = false, lap = false;
        };
        struct Piece
        {
            const TrackSpline* track;
            double routeStart, from, to;  // the piece runs over [from, to] on its own track
            int siding;                   // -1 for the main line; -2 - k for spur k
        };
        void AppendMain(double& route, double a, double b);
        void Rebuild();
        TrackSpline m_main;
        std::vector<SidingState> m_sidings;
        std::vector<SpurState> m_spurs;
        std::vector<Piece> m_pieces;
        double m_length = 0;
        bool m_routeClosed = false;
        double m_loopStart = 0;
        struct Table { int spur; double cx, cy, from, angle; };
        std::vector<Table> m_tables;
    };

    // A track run the other way: distance 0 is the far end. Grades, curves and banking turn round with it.
    class ReversedTrack : public Track
    {
    public:
        explicit ReversedTrack(const Track& base) : m_base(base) {}
        double Length() const override { return m_base.Length(); }
        TrackPoint At(double distance) const override
        {
            TrackPoint p = m_base.At(m_base.Length() - distance);
            p.forward = p.forward * -1.0;
            p.grade = -p.grade;
            p.bank = -p.bank;
            return p;
        }

    private:
        const Track& m_base;
    };

    // The sidings on the test line (Tools/make_line.py).
    std::vector<SidingSpec> TestLineSidings();
    // ... and its spurs: the engine terminal's lead.
    std::vector<SpurSpec> TestLineSpurs();
    // ... and its city transit lines.
    std::vector<TransitSpec> TestLineTransit();

    // The first test line (Tools/make_line.py): about 24.5 miles up the side of a snowy mountain, through tunnels,
    // over the top and back down, at real scale; level yards at both ends, a 2% ruling grade, 300 m horseshoes.
    std::vector<Vec3> TestLinePoints();
}
