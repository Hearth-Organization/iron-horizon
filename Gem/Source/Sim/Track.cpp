#include "Track.h"
#include "TrackKind.h"
#include "Turnout.h"
#include "TestLineData.h"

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
        if (m_points.size() > 3 && (m_points.back() - m_points.front()).Length() < 1.0)
        {
            m_closed = true;
            m_points.back() = m_points.front();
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
        // (on a loop the ends' neighbours are the points either side of the join)
        const Vec3 p0 = piece > 0 ? m_points[piece - 1] : (m_closed ? m_points[n - 2] : p1 * 2.0 - p2);
        const Vec3 p3 = piece + 2 < n ? m_points[piece + 2] : (m_closed ? m_points[1] : p2 * 2.0 - p1);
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
        // The superelevation a US railroad gives the curve for its design speed (TrackKind: balanced less 1.5 in, at
        // most 6 in), over the rails' centres (59.4 in apart).
        const double degree = DegreeOfCurve(radius / 0.3048);
        const double inches = DesignElevationInches(degree, designSpeed * 2.23694);
        return std::asin(inches * 0.0254 / 1.509);
    }

    double TrackSpline::Wrap(double distance) const
    {
        if (!m_closed || m_length <= 0) return distance;
        double s = std::fmod(distance, m_length);
        if (s < 0) s += m_length;
        return s;
    }

    TrackPoint TrackSpline::At(double distance) const
    {
        auto positionAt = [this](double s)
        {
            s = m_closed ? Wrap(s) : std::clamp(s, 0.0, m_length);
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
        const double s = m_closed ? Wrap(distance) : std::clamp(distance, 0.0, m_length);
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

    TrackNetwork::TrackNetwork(std::vector<Vec3> main, const std::vector<SidingSpec>& sidings, const std::vector<SpurSpec>& spurs)
        : m_main(std::move(main))
    {
        for (const SpurSpec& spec : spurs)
        {
            if (spec.points.size() < 2) continue;
            SpurState t;
            t.spec = spec;
            t.track = std::make_unique<TrackSpline>(spec.points, 0.25);
            // where the switch is along the parent as this spline measures it (the tools measure along the points,
            // a few metres different over a long line): the nearest point to the spur's first point near `from`
            const TrackSpline* parent = spec.parent < 0 ? &m_main
                                      : spec.parent < int(m_spurs.size()) ? m_spurs[spec.parent].track.get() : nullptr;
            if (parent)
            {
                const Vec3 start = spec.points.front();
                double best = spec.from, bestD = 1e18;
                for (double d = spec.from - 80.0; d <= spec.from + 80.0; d += 0.5)
                {
                    const double q = parent->Closed() ? d : std::clamp(d, 0.0, parent->Length());
                    const Vec3 p = parent->At(q).position;
                    const double dd = (p.x - start.x) * (p.x - start.x) + (p.y - start.y) * (p.y - start.y);
                    if (dd < bestD) { bestD = dd; best = q; }
                }
                for (double step = 0.25; step > 0.001; step *= 0.5)
                {
                    for (const double q : {best - step, best + step})
                    {
                        const double qq = parent->Closed() ? q : std::clamp(q, 0.0, parent->Length());
                        const Vec3 p = parent->At(qq).position;
                        const double dd = (p.x - start.x) * (p.x - start.x) + (p.y - start.y) * (p.y - start.y);
                        if (dd < bestD) { bestD = dd; best = qq; }
                    }
                }
                t.spec.from = best;
            }
            m_spurs.push_back(std::move(t));
        }
        for (const SidingSpec& spec : sidings)
        {
            // The siding's own curve: the main line's centre moved sideways, out through the turnout and back in.
            std::vector<Vec3> points;
            const double step = 2.0;
            for (double s = spec.from; s <= spec.to + 1e-6; s += step)
            {
                const TrackPoint p = m_main.At(s);
                const Vec3 left = Vec3{0, 0, 1}.Cross(p.forward).Normalized();
                // through a real No. N turnout at each end: the lead curve, the frog angle, a reverse curve to parallel
                const double out = std::min(DivergeOffsetM(spec.number, std::fabs(spec.offset), s - spec.from),
                                            DivergeOffsetM(spec.number, std::fabs(spec.offset), spec.to - s));
                points.push_back(p.position + left * (spec.offset < 0 ? -out : out));
            }
            SidingState t;
            t.spec = spec;
            t.track = std::make_unique<TrackSpline>(points, 0.25);
            m_sidings.push_back(std::move(t));
        }
        Rebuild();
    }

    void TrackNetwork::AppendMain(double& route, double a, double b)
    {
        // the main from a to b, through each lined siding wholly between them
        double onMain = a;
        std::vector<int> order;
        for (int i = 0; i < int(m_sidings.size()); ++i) order.push_back(i);
        std::sort(order.begin(), order.end(), [this](int x, int y) { return m_sidings[x].spec.from < m_sidings[y].spec.from; });
        for (int i : order)
        {
            const SidingState& t = m_sidings[i];
            if (!t.lined || t.spec.from < a || t.spec.to > b) continue;
            m_pieces.push_back({&m_main, route, onMain, t.spec.from, -1});
            route += t.spec.from - onMain;
            m_pieces.push_back({t.track.get(), route, 0.0, t.track->Length(), i});
            route += t.track->Length();
            onMain = t.spec.to;
        }
        m_pieces.push_back({&m_main, route, onMain, b, -1});
        route += b - onMain;
    }

    void TrackNetwork::Rebuild()
    {
        m_pieces.clear();
        m_loopStart = 0;
        double route = 0;
        // the deepest lined spur; LineSpur keeps its whole chain lined and every other spur not
        int leaf = -1;
        for (int k = 0; k < int(m_spurs.size()); ++k)
        {
            if (!m_spurs[k].lined) continue;
            bool child = false;
            for (int j = 0; j < int(m_spurs.size()); ++j) child = child || (m_spurs[j].lined && m_spurs[j].spec.parent == k);
            if (!child) { leaf = k; break; }
        }
        if (leaf < 0)
        {
            AppendMain(route, 0.0, m_main.Length());
        }
        else
        {
            std::vector<int> chain;
            for (int k = leaf; k >= 0; k = m_spurs[k].spec.parent) chain.insert(chain.begin(), k);
            const SpurState& root = m_spurs[chain.front()];
            if (root.lap && m_main.Closed()) AppendMain(route, 0.0, m_main.Length());
            AppendMain(route, 0.0, root.spec.from);
            for (size_t n = 0; n < chain.size(); ++n)
            {
                const SpurState& s = m_spurs[chain[n]];
                const double to = n + 1 < chain.size() ? std::clamp(m_spurs[chain[n + 1]].spec.from, 0.0, s.track->Length()) : s.track->Length();
                if (n + 1 == chain.size() && s.spec.loopAt >= 0.0 && s.spec.loopAt < to - 50.0)
                    m_loopStart = route + s.spec.loopAt;          // its end loop: round again from here
                m_pieces.push_back({s.track.get(), route, 0.0, to, -2 - chain[n]});
                route += to;
            }
        }
        m_length = route;
        m_routeClosed = (m_main.Closed() && leaf < 0) || m_loopStart > 0.0;
    }

    TrackPoint TrackNetwork::At(double distance) const
    {
        const double d = m_routeClosed ? WrapRoute(distance) : std::clamp(distance, 0.0, m_length);
        const Piece* piece = &m_pieces.front();
        for (const Piece& p : m_pieces)
        {
            if (d >= p.routeStart) piece = &p;
        }
        const double along = piece->from + (d - piece->routeStart);
        TrackPoint p = piece->track->At(along);
        if (piece->siding <= -2)
        {
            for (const Table& t : m_tables)
            {
                if (t.spur != -2 - piece->siding || along < t.from || t.angle == 0.0) continue;
                const double c = std::cos(t.angle), s = std::sin(t.angle);
                const double x = p.position.x - t.cx, y = p.position.y - t.cy;
                p.position.x = t.cx + c * x - s * y;
                p.position.y = t.cy + s * x + c * y;
                const double fx = p.forward.x, fy = p.forward.y;
                p.forward.x = c * fx - s * fy;
                p.forward.y = s * fx + c * fy;
            }
        }
        return p;
    }

    void TrackNetwork::SetTable(int spur, double cx, double cy, double from, double angle)
    {
        for (Table& t : m_tables)
            if (t.spur == spur) { t.cx = cx; t.cy = cy; t.from = from; t.angle = angle; return; }
        m_tables.push_back({spur, cx, cy, from, angle});
    }

    double TrackNetwork::WrapRoute(double distance) const
    {
        if (!m_routeClosed || m_length <= 0) return distance;
        if (m_loopStart > 0.0)
        {
            // the spur's end loop: before it the route has an end (back toward the main), past its end it comes round
            // to the loop's start again
            if (distance < m_loopStart) return std::max(distance, 0.0);
            const double lap = m_length - m_loopStart;
            return m_loopStart + std::fmod(distance - m_loopStart, lap);
        }
        double d = std::fmod(distance, m_length);
        if (d < 0) d += m_length;
        return d;
    }

    TrackNetwork::Place TrackNetwork::Locate(double distance) const
    {
        const double d = m_routeClosed ? WrapRoute(distance) : std::clamp(distance, 0.0, m_length);
        const Piece* piece = &m_pieces.front();
        for (const Piece& p : m_pieces)
        {
            if (d >= p.routeStart) piece = &p;
        }
        Place place;
        const double along = piece->from + (d - piece->routeStart);
        if (piece->siding <= -2)
        {
            place.spur = -2 - piece->siding;
            place.main = m_spurs[SpurRoot(place.spur)].spec.from;
            place.along = along;
        }
        else if (piece->siding < 0)
        {
            place.main = along;
        }
        else
        {
            const SidingSpec& spec = m_sidings[piece->siding].spec;
            place.siding = piece->siding;
            place.main = spec.from + (spec.to - spec.from) * (along / std::max(1e-9, piece->to));
        }
        return place;
    }

    double TrackNetwork::Line(int i, bool siding)
    {
        if (i < 0 || i >= int(m_sidings.size()) || m_sidings[i].lined == siding) return 0;
        const double before = m_length;
        m_sidings[i].lined = siding;
        Rebuild();
        return m_length - before;
    }

    double TrackNetwork::RouteFrom(int i) const
    {
        // the main line's distance, moved by any lined sidings before it
        double shift = 0;
        for (const SidingState& t : m_sidings)
        {
            if (t.lined && t.spec.to <= m_sidings[i].spec.from) shift += t.track->Length() - (t.spec.to - t.spec.from);
        }
        return m_sidings[i].spec.from + shift;
    }

    double TrackNetwork::RouteTo(int i) const
    {
        const SidingState& t = m_sidings[i];
        return RouteFrom(i) + (t.lined ? t.track->Length() : t.spec.to - t.spec.from);
    }

    void TrackNetwork::LineSpur(int i, bool spur, bool lap)
    {
        if (i < 0 || i >= int(m_spurs.size())) return;
        if (spur)
        {
            // line it and its whole chain back to the main; every other spur goes back to normal
            std::vector<bool> keep(m_spurs.size(), false);
            for (int k = i; k >= 0; k = m_spurs[k].spec.parent) keep[k] = true;
            for (int k = 0; k < int(m_spurs.size()); ++k) m_spurs[k].lined = keep[k];
            const int root = SpurRoot(i);
            if (root == i || !m_spurs[root].lap) m_spurs[root].lap = lap;
        }
        else
        {
            // it and everything beyond it go back to normal
            for (int k = 0; k < int(m_spurs.size()); ++k)
            {
                for (int a = k; a >= 0; a = m_spurs[a].spec.parent)
                {
                    if (a == i) { m_spurs[k].lined = false; break; }
                }
            }
            if (m_spurs[i].spec.parent < 0) m_spurs[i].lap = false;
        }
        Rebuild();
    }

    int TrackNetwork::SpurRoot(int i) const
    {
        while (i >= 0 && m_spurs[i].spec.parent >= 0) i = m_spurs[i].spec.parent;
        return i;
    }

    bool TrackNetwork::SpurReachable(int i) const
    {
        const int p = m_spurs[i].spec.parent;
        if (p < 0) return true;
        for (const Piece& piece : m_pieces)
        {
            if (piece.siding == -2 - p) return piece.to >= m_spurs[i].spec.from - 1e-6;
        }
        return false;
    }

    double TrackNetwork::SpurRouteFrom(int i) const
    {
        for (const Piece& p : m_pieces)
        {
            if (p.siding == -2 - i) return p.routeStart;
        }
        const int parent = m_spurs[i].spec.parent;
        if (parent >= 0)
        {
            for (const Piece& p : m_pieces)
            {
                if (p.siding == -2 - parent) return p.routeStart + m_spurs[i].spec.from;
            }
            return -1e12;   // not on the route now
        }
        double shift = 0;
        for (const SidingState& t : m_sidings)
        {
            if (t.lined && t.spec.to <= m_spurs[i].spec.from) shift += t.track->Length() - (t.spec.to - t.spec.from);
        }
        return m_spurs[i].spec.from + shift;
    }

    double TrackNetwork::SpurRouteTo(int i) const
    {
        for (const Piece& p : m_pieces)
        {
            if (p.siding == -2 - i) return p.routeStart + (p.to - p.from);
        }
        return SpurRouteFrom(i);
    }

    std::vector<SpurSpec> TestLineSpurs()
    {
        std::vector<SpurSpec> out;
        for (const auto& s : TestLineData::Spurs)
        {
            SpurSpec spec;
            spec.name = s.name;
            spec.from = s.from;
            spec.number = s.number;
            spec.side = s.side;
            spec.parent = s.parent;
            spec.kind = s.kind;
            spec.loopAt = s.loopAt;
            spec.railsTo = s.railsTo;
            for (int k = 0; k < s.count; ++k)
            {
                const auto& p = TestLineData::SpurPoints[s.first + k];
                spec.points.push_back({p[0], p[1], p[2]});
            }
            for (const auto& b : TestLineData::SpurBridges)
                if (b.line == int(out.size())) spec.bridges.push_back({b.from, b.to});
            out.push_back(spec);
        }
        return out;
    }

    std::vector<TransitSpec> TestLineTransit()
    {
        std::vector<TransitSpec> out;
        for (const auto& t : TestLineData::Transits)
        {
            TransitSpec spec;
            spec.name = t.name;
            spec.kind = t.kind;
            spec.closed = t.closed;
            for (int k = 0; k < t.count; ++k)
            {
                const auto& p = TestLineData::TransitPoints[t.first + k];
                spec.points.push_back({p[0], p[1], p[2]});
            }
            for (const auto& b : TestLineData::TransitBridges)
                if (b.line == int(out.size())) spec.bridges.push_back({b.from, b.to});
            out.push_back(spec);
        }
        return out;
    }

    std::vector<SidingSpec> TestLineSidings()
    {
        std::vector<SidingSpec> out;
        for (const auto& s : TestLineData::Sidings)
        {
            SidingSpec spec;
            spec.name = s.name;
            spec.from = s.from;
            spec.to = s.to;
            spec.offset = s.offset;
            out.push_back(spec);
        }
        return out;
    }

    std::vector<Vec3> TestLinePoints()
    {
        // Tools/make_line.py: up the side of a snowy mountain through tunnels, over the top and back down.
        std::vector<Vec3> points;
        points.reserve(TestLineData::Count);
        for (const auto& p : TestLineData::Points)
        {
            points.push_back({p[0], p[1], p[2]});
        }
        return points;
    }
}
