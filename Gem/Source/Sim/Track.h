#pragma once
// Iron Horizon: track geometry, plain C++ (no engine headers) so it can be tested on its own.
//
// A track is a smooth curve through control points (Catmull-Rom, turned into cubic pieces), sampled into an
// arc-length table so anything on it is placed by distance along the rails: a car's centre at s metres, its
// heading, the grade under it and how tight the curve is. Units are metres; z is up.

#include <vector>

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

    class TrackSpline
    {
    public:
        // Control points the curve passes through, in order. At least two.
        explicit TrackSpline(std::vector<Vec3> points, double sampleStep = 0.5);

        double Length() const { return m_length; }
        // Clamped to [0, Length()].
        TrackPoint At(double distance) const;

        // US standard gauge, 4 ft 8.5 in.
        static constexpr double Gauge = 1.435;
        // Bank for a curve: enough for this speed (m/s), at most 6 inches of superelevation.
        static double BankFor(double radius, double designSpeed);

    private:
        Vec3 Evaluate(int piece, double t) const;
        std::vector<Vec3> m_points;
        std::vector<double> m_sampleDistance;  // arc length at each sample
        std::vector<int> m_samplePiece;
        std::vector<double> m_sampleT;
        double m_length = 0;
        double m_designSpeed = 22.0;  // about 50 mph
    };

    // The first test line (Tools/make_line.py): about 24.5 miles up the side of a snowy mountain, through tunnels,
    // over the top and back down, at real scale; level yards at both ends, a 2% ruling grade, 300 m horseshoes.
    std::vector<Vec3> TestLinePoints();
}
