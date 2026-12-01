#include "Track.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    double Vec3::Length() const { return std::sqrt(x * x + y * y + z * z); }
    Vec3 Vec3::Normalized() const
    {
        const double l = Length();
        return l > 1e-12 ? Vec3{x / l, y / l, z / l} : Vec3{1, 0, 0};
    }

    TrackSpline::TrackSpline(std::vector<Vec3> points, double sampleStep)
        : m_points(std::move(points))
    {
        if (m_points.size() < 2)
        {
            m_points = {{0, 0, 0}, {1, 0, 0}};
        }
        const int pieces = int(m_points.size()) - 1;
        Vec3 last = Evaluate(0, 0.0);
        m_sampleDistance.push_back(0);
        m_samplePiece.push_back(0);
        m_sampleT.push_back(0);
        for (int piece = 0; piece < pieces; ++piece)
        {
            const double chord = (m_points[piece + 1] - m_points[piece]).Length();
            const int steps = std::max(4, int(std::ceil(chord / std::max(0.05, sampleStep))) * 2);
            for (int i = 1; i <= steps; ++i)
            {
                const double t = double(i) / steps;
                const Vec3 p = Evaluate(piece, t);
                m_length += (p - last).Length();
                last = p;
                m_sampleDistance.push_back(m_length);
                m_samplePiece.push_back(piece);
                m_sampleT.push_back(t);
            }
        }
    }

    Vec3 TrackSpline::Evaluate(int piece, double t) const
    {
        // Catmull-Rom through points piece and piece+1, with the ends mirrored.
        const int n = int(m_points.size());
        const Vec3& p1 = m_points[piece];
        const Vec3& p2 = m_points[piece + 1];
        const Vec3 p0 = piece > 0 ? m_points[piece - 1] : p1 * 2.0 - p2;
        const Vec3 p3 = piece + 2 < n ? m_points[piece + 2] : p2 * 2.0 - p1;
        const double t2 = t * t, t3 = t2 * t;
        return (p1 * 2.0 + (p2 - p0) * t + (p0 * 2.0 - p1 * 5.0 + p2 * 4.0 - p3) * t2 +
                (p1 * 3.0 - p0 - p2 * 3.0 + p3) * t3) * 0.5;
    }

    double TrackSpline::BankFor(double radius, double designSpeed)
    {
        if (radius <= 0)
        {
            return 0;
        }
        // Balanced cant for the design speed, capped at 6 in (0.1524 m) over the gauge, like US main lines.
        const double balanced = std::atan(designSpeed * designSpeed / (9.81 * radius));
        const double cap = std::asin(0.1524 / Gauge);
        return std::min(balanced, cap);
    }

    TrackPoint TrackSpline::At(double distance) const
    {
        auto positionAt = [this](double s)
        {
            s = std::clamp(s, 0.0, m_length);
            const auto it = std::lower_bound(m_sampleDistance.begin(), m_sampleDistance.end(), s);
            size_t i = size_t(std::max<ptrdiff_t>(1, it - m_sampleDistance.begin()));
            i = std::min(i, m_sampleDistance.size() - 1);
            const double d0 = m_sampleDistance[i - 1], d1 = m_sampleDistance[i];
            const double f = d1 > d0 ? (s - d0) / (d1 - d0) : 0;
            const int piece = m_samplePiece[i];
            double t0 = m_samplePiece[i - 1] == piece ? m_sampleT[i - 1] : 0.0;
            const double t = t0 + (m_sampleT[i] - t0) * f;
            return Evaluate(piece, t);
        };
        TrackPoint out;
        const double s = std::clamp(distance, 0.0, m_length);
        out.position = positionAt(s);
        const double h = 1.0;
        const Vec3 a = positionAt(s - h), b = positionAt(s + h);
        const Vec3 along = b - a;
        out.forward = along.Normalized();
        const double run = std::sqrt(along.x * along.x + along.y * along.y);
        out.grade = run > 1e-9 ? along.z / run : 0;

        // How tight the curve is: the turn of the level heading over 20 m.
        const double w = 10.0;
        const Vec3 f0 = (positionAt(s) - positionAt(s - w)), f1 = (positionAt(s + w) - positionAt(s));
        const double h0 = std::atan2(f0.y, f0.x), h1 = std::atan2(f1.y, f1.x);
        double turn = h1 - h0;
        while (turn > M_PI) turn -= 2 * M_PI;
        while (turn < -M_PI) turn += 2 * M_PI;
        const double span = std::min(s, w) + std::min(m_length - s, w);
        const double curvature = span > 1 ? std::fabs(turn) / (span * 0.5 + 1e-9) : 0;
        out.radius = curvature > 1.0 / 20000.0 ? 1.0 / curvature : 0;
        out.bank = BankFor(out.radius, m_designSpeed) * (turn >= 0 ? 1 : -1);
        return out;
    }

    std::vector<Vec3> TestLinePoints()
    {
        // Positive curvature turns left. Laid out like a surveyor would: stretches of a set length, curve and grade, joined by easements
        // (spirals for curves, vertical curves for grades) so nothing changes all at once.
        struct Stretch { double length, curvature, grade; };
        const std::vector<Stretch> line = {
            {800, 0, 0},              // the yard end, level, for starting
            {700, -1.0 / 900.0, 0},   // a right-hand curve, 900 m radius
            {400, 0, 0.004},          // easing into the hill
            {1600, 0, 0.018},         // the climb: 1.8%, enough to feel the weight of the train
            {600, 1.0 / 700.0, 0.010},  // a left-hand curve near the top, 700 m radius
            {500, 0, 0},              // the summit
            {900, 0, -0.012},         // down the other side
            {900, 0, 0},              // level at the far end, for stopping (the siding goes here)
        };
        std::vector<Vec3> points;
        const double step = 20.0;
        double x = 0, y = 0, z = 0, heading = 0;
        double curvature = 0, grade = 0;
        points.push_back({x, y, z});
        for (const Stretch& stretch : line)
        {
            const double easement = 120.0;
            const double startCurvature = curvature, startGrade = grade;
            for (double d = step; d <= stretch.length + 1e-6; d += step)
            {
                const double e = std::min(1.0, d / easement);
                const double smooth = e * e * (3 - 2 * e);
                curvature = startCurvature + (stretch.curvature - startCurvature) * smooth;
                grade = startGrade + (stretch.grade - startGrade) * smooth;
                heading += curvature * step;
                x += std::cos(heading) * step;
                y += std::sin(heading) * step;
                z += grade * step;
                points.push_back({x, y, z});
            }
        }
        return points;
    }
}
