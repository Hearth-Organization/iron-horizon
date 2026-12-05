#include "Railway.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    Railway::Railway(const TrackNetwork& line, double spacing)
        : m_line(line)
    {
        const double length = line.Main().Length();
        // Each siding's zone: from just before its west points to just past its east points.
        for (int i = 0; i < line.SidingCount(); ++i)
        {
            const SidingSpec& s = line.Siding(i);
            // signals just inside the points on both tracks, so a train waiting at them is clear of the other track
            m_zones.push_back({std::max(1.0, s.from + 60.0), std::min(length - 1.0, s.to - 60.0), i});
        }
        std::sort(m_zones.begin(), m_zones.end(), [](const Zone& a, const Zone& b) { return a.start < b.start; });
        // Block boundaries: one about every `spacing`, never inside a zone or too close to one, and both ends of each zone.
        for (double x = spacing; x < length - 200.0; x += spacing)
        {
            bool ok = true;
            for (const Zone& z : m_zones)
            {
                if (x > z.start - spacing * 0.4 && x < z.end + spacing * 0.4) ok = false;
            }
            if (ok) m_bounds.push_back(x);
        }
        for (const Zone& z : m_zones)
        {
            m_bounds.push_back(z.start);
            m_bounds.push_back(z.end);
        }
        std::sort(m_bounds.begin(), m_bounds.end());
        // The single-track stretches between the zones.
        double from = 0;
        for (const Zone& z : m_zones)
        {
            if (z.start > from + 1.0) m_stretches.push_back({from, z.start});
            from = z.end;
        }
        if (length > from + 1.0) m_stretches.push_back({from, length});
        m_blockUsers.assign(m_bounds.size() + 1, {});
        m_sidingUsers.assign(line.SidingCount(), {});
        m_stretchHolder.assign(m_stretches.size(), 0);
    }

    int Railway::Add(const Train* train, const TrackNetwork* route, bool westbound)
    {
        m_moves.push_back({train, route, westbound});
        return int(m_moves.size()) - 1;
    }

    TrackNetwork::Place Railway::PlaceOf(const Movement& m, double routeDistance) const
    {
        return m.route->Locate(m.westbound ? m.route->Length() - routeDistance : routeDistance);
    }

    TrackNetwork::Place Railway::HeadPlace(int movement) const
    {
        const Movement& m = m_moves[movement];
        return PlaceOf(m, m.train->HeadPosition() + m.train->Cars().front().spec.length * 0.5);
    }

    int Railway::BlockAt(double main) const
    {
        return int(std::upper_bound(m_bounds.begin(), m_bounds.end(), main) - m_bounds.begin());
    }

    int Railway::ZoneOfBlock(int block) const
    {
        if (block <= 0 || block >= int(m_bounds.size())) return -1;
        for (int i = 0; i < int(m_zones.size()); ++i)
        {
            if (std::fabs(m_zones[i].start - m_bounds[block - 1]) < 0.01 && std::fabs(m_zones[i].end - m_bounds[block]) < 0.01) return i;
        }
        return -1;
    }

    int Railway::StretchOfBlock(int block) const
    {
        const double lo = block > 0 ? m_bounds[block - 1] : 0.0;
        const double hi = block < int(m_bounds.size()) ? m_bounds[block] : m_line.Main().Length();
        const double mid = (lo + hi) * 0.5;
        for (int i = 0; i < int(m_stretches.size()); ++i)
        {
            if (mid > m_stretches[i].first && mid < m_stretches[i].second) return i;
        }
        return -1;
    }

    void Railway::Update()
    {
        for (auto& users : m_blockUsers) users.clear();
        for (auto& users : m_sidingUsers) users.clear();
        auto addUser = [](std::vector<int>& users, int m)
        {
            if (std::find(users.begin(), users.end(), m) == users.end()) users.push_back(m);
        };
        struct Span { int siding; double a, b; };
        std::vector<std::vector<Span>> spans(m_moves.size());
        for (int mi = 0; mi < int(m_moves.size()); ++mi)
        {
            const Movement& m = m_moves[mi];
            if (!m.train || m.train->Cars().empty()) continue;
            for (const Train::Car& car : m.train->Cars())
            {
                const double half = car.spec.length * 0.5;
                const TrackNetwork::Place p0 = PlaceOf(m, car.position - half);
                const TrackNetwork::Place p1 = PlaceOf(m, car.position + half);
                for (const TrackNetwork::Place& p : {p0, p1})
                {
                    if (p.siding >= 0) addUser(m_sidingUsers[p.siding], mi);
                }
                if (p0.spur >= 0 && p0.spur == p1.spur)
                {
                    // wholly on a spur: that track of its own (Dec 5: cars stored on a yard track aren't on the main at
                    // the spur's switch, where every passing train would run into them)
                    spans[mi].push_back({-1000 - p0.spur, std::min(p0.along, p1.along), std::max(p0.along, p1.along)});
                    continue;
                }
                if (p0.siding < 0 || p1.siding < 0)
                {
                    // on the main (or across the points): every block it covers
                    const double a = std::min(p0.main, p1.main), b = std::max(p0.main, p1.main);
                    const double lap = m_line.Main().Length();
                    if (m_line.Main().Closed() && b - a > 0.5 * lap)
                    {
                        // a car across the loop's seam (MP 32.3 = MP 0): two short pieces, not the whole line between
                        // (Dec 5: every train "collided" with the train standing across the seam)
                        for (int k = BlockAt(b); k < int(m_blockUsers.size()); ++k) addUser(m_blockUsers[k], mi);
                        for (int k = 0; k <= BlockAt(a) && k < int(m_blockUsers.size()); ++k) addUser(m_blockUsers[k], mi);
                        spans[mi].push_back({-1, b, lap});
                        spans[mi].push_back({-1, 0.0, a});
                    }
                    else
                    {
                        for (int k = BlockAt(a); k <= BlockAt(b) && k < int(m_blockUsers.size()); ++k) addUser(m_blockUsers[k], mi);
                        spans[mi].push_back({-1, a, b});
                    }
                }
                if (p0.siding >= 0 || p1.siding >= 0)
                {
                    spans[mi].push_back({p0.siding >= 0 ? p0.siding : p1.siding, std::min(p0.main, p1.main), std::max(p0.main, p1.main)});
                }
            }
        }
        // a collision: two trains' cars on the same track at the same place
        m_clash = false;
        for (size_t a = 0; a < spans.size() && !m_clash; ++a)
            for (size_t b = a + 1; b < spans.size() && !m_clash; ++b)
                for (const Span& x : spans[a])
                    for (const Span& y : spans[b])
                        if (x.siding == y.siding && x.a < y.b && y.a < x.b) m_clash = true;

        // The stretches: held one way at a time. A train asks for the stretch it is in or about to enter (its next
        // signal leads into it); it gets it if nobody going the other way holds it or is in it. Released when no train
        // going the holder's way is in it or asking for it.
        std::vector<int> want(m_stretches.size(), 0);   // +1 east, -1 west, 2 both
        std::vector<int> inside(m_stretches.size(), 0);
        for (int mi = 0; mi < int(m_moves.size()); ++mi)
        {
            if (!m_moves[mi].train || m_moves[mi].train->Cars().empty()) continue;
            const int dir = m_moves[mi].westbound ? -1 : 1;
            for (int k = 0; k < int(m_blockUsers.size()); ++k)
            {
                if (std::find(m_blockUsers[k].begin(), m_blockUsers[k].end(), mi) == m_blockUsers[k].end()) continue;
                const int s = StretchOfBlock(k);
                if (s >= 0) inside[s] = inside[s] == 0 || inside[s] == dir ? dir : 2;
            }
            const double x = HeadPlace(mi).main;
            const int block = BlockAt(x) + (dir > 0 ? 1 : -1);  // the block beyond the next signal
            if (block >= 0 && block < int(m_blockUsers.size()))
            {
                const int s = StretchOfBlock(block);
                const double edge = dir > 0 ? (block > 0 ? m_bounds[block - 1] : 0.0) : (block < int(m_bounds.size()) ? m_bounds[block] : 0.0);
                if (s >= 0 && std::fabs(edge - x) < 3000.0) want[s] = want[s] == 0 || want[s] == dir ? dir : 2;
            }
        }
        for (size_t s = 0; s < m_stretches.size(); ++s)
        {
            int& holder = m_stretchHolder[s];
            if (holder != 0 && inside[s] != holder && inside[s] != 2 && !(want[s] == holder || want[s] == 2))
            {
                holder = 0;  // the holder's trains are through
            }
            if (holder == 0)
            {
                if (inside[s] == 1 || inside[s] == -1) holder = inside[s];
                else if (want[s] == 1 || want[s] == -1) holder = want[s];
                else if (want[s] == 2) holder = 1;  // both asked at once: eastbound first
            }
        }
    }

    std::pair<double, double> Railway::BlockRange(int block) const
    {
        const double from = block <= 0 ? 0.0 : m_bounds[size_t(block - 1)];
        const double to = block >= int(m_bounds.size()) ? m_line.Main().Length() : m_bounds[size_t(block)];
        return {from, to};
    }

    void Railway::SetFouled(int block, bool fouled)
    {
        if (block < 0) return;
        if (int(m_fouled.size()) < BlockCount()) m_fouled.resize(size_t(BlockCount()), false);
        if (block < int(m_fouled.size())) m_fouled[size_t(block)] = fouled;
    }

    Aspect Railway::AspectFor(int movement, int boundary, bool westbound, int depth) const
    {
        const int block = westbound ? boundary : boundary + 1;
        if (block < 0 || block >= int(m_blockUsers.size())) return Aspect::Clear;
        const int dir = westbound ? -1 : 1;
        const int zone = ZoneOfBlock(block);
        bool lined = false;
        if (zone >= 0 && movement >= 0)
        {
            lined = m_moves[movement].route->Lined(m_zones[zone].siding);
        }
        if (!lined && Fouled(block)) return Aspect::Stop;   // water over the rails shorts the track circuit
        const std::vector<int>& users = lined ? m_sidingUsers[m_zones[zone].siding] : m_blockUsers[block];
        for (int u : users)
        {
            if (u != movement) return Aspect::Stop;
        }
        const int s = StretchOfBlock(block);
        if (s >= 0)
        {
            if (m_stretchHolder[s] == -dir) return Aspect::Stop;
            // anyone going the other way in it
            for (int k = 0; k < int(m_blockUsers.size()); ++k)
            {
                if (StretchOfBlock(k) != s) continue;
                for (int u : m_blockUsers[k])
                {
                    if (u != movement && u >= 0 && (m_moves[u].westbound ? -1 : 1) == -dir) return Aspect::Stop;
                }
            }
        }
        if (depth == 0)
        {
            const int beyond = westbound ? boundary - 1 : boundary + 1;
            if (beyond >= 0 && beyond < int(m_bounds.size()) && AspectFor(movement, beyond, westbound, 1) == Aspect::Stop)
            {
                return Aspect::Approach;
            }
        }
        return Aspect::Clear;
    }

    Railway::Ahead Railway::SignalsAhead(int movement) const
    {
        Ahead out;
        const Movement& m = m_moves[movement];
        const double x = HeadPlace(movement).main;
        int b = -1;
        if (!m.westbound)
        {
            const auto it = std::upper_bound(m_bounds.begin(), m_bounds.end(), x + 1.0);
            if (it != m_bounds.end()) b = int(it - m_bounds.begin());
        }
        else
        {
            const auto it = std::lower_bound(m_bounds.begin(), m_bounds.end(), x - 1.0);
            b = int(it - m_bounds.begin()) - 1;
        }
        if (b < 0 || b >= int(m_bounds.size())) return out;
        out.valid = true;
        out.id = m_bounds[b];
        out.distance = std::fabs(m_bounds[b] - x);
        out.aspect = AspectFor(movement, b, m.westbound, 0);
        const int b2 = m.westbound ? b - 1 : b + 1;
        if (b2 >= 0 && b2 < int(m_bounds.size()))
        {
            out.afterDistance = std::fabs(m_bounds[b2] - x);
            out.after = AspectFor(movement, b2, m.westbound, 0);
        }
        else
        {
            out.afterDistance = -1;
        }
        return out;
    }

    std::vector<Railway::SignalInfo> Railway::Signals() const
    {
        std::vector<SignalInfo> out;
        for (int b = 0; b < int(m_bounds.size()); ++b)
        {
            int siding = -1;
            for (const Zone& z : m_zones)
            {
                if (std::fabs(z.start - m_bounds[b]) < 0.01 || std::fabs(z.end - m_bounds[b]) < 0.01) siding = z.siding;
            }
            out.push_back({m_bounds[b], false, AspectFor(-1, b, false, 0), siding});
            out.push_back({m_bounds[b], true, AspectFor(-1, b, true, 0), siding});
        }
        return out;
    }

    Controls DriveOnRailway(AutoDriver& driver, const Train& train, const Railway& railway, int movement, double speedLimit, double dt)
    {
        const Railway::Ahead a = railway.SignalsAhead(movement);
        if (!a.valid)
        {
            return driver.DriveTo(train, -1, Aspect::Clear, -1, Aspect::Clear, -1, speedLimit, dt);
        }
        return driver.DriveTo(train, a.distance, a.aspect, a.afterDistance, a.after, a.id, speedLimit, dt);
    }
}
