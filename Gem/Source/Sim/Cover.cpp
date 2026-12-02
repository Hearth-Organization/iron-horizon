// Iron Horizon's living ground cover: see Cover.h. (The game #includes this from Game/Forest.cpp, so its build list stays
// as it is; the checks build it with the other Sim files.)
#include "Cover.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    namespace
    {
        // The day's growth, 0..1: nothing from mid-November to late March, rising through April and May, full from
        // June to August, slowing through September and October (a mid-latitude mountain meadow).
        double GrowthOnDay(double dayOfYear)
        {
            const double d = std::fmod(dayOfYear, 365.0);
            const auto ramp = [](double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); };
            return ramp((d - 85.0) / 60.0) * (1.0 - ramp((d - 245.0) / 75.0));
        }

        // GrowingDays from day 0 to each day of the year, so any span is a lookup.
        struct GrowthTable
        {
            double cumulative[366];
            double year;
            GrowthTable()
            {
                cumulative[0] = 0;
                for (int d = 0; d < 365; ++d)
                {
                    // the day's growth, by Simpson's rule
                    cumulative[d + 1] = cumulative[d] + (GrowthOnDay(d) + 4 * GrowthOnDay(d + 0.5) + GrowthOnDay(d + 1)) / 6.0;
                }
                year = cumulative[365];
            }
            double Upto(double day) const
            {
                const double years = std::floor(day / 365.0);
                const double d = day - years * 365.0;
                const int i = std::min(int(d), 364);
                return years * year + cumulative[i] + (cumulative[i + 1] - cumulative[i]) * (d - i);
            }
        };
        const GrowthTable& Table()
        {
            static const GrowthTable table;
            return table;
        }
    }

    double Cover::GrowingDays(double a, double b)
    {
        return b > a ? Table().Upto(b) - Table().Upto(a) : 0.0;
    }

    double Cover::Regrown(double left, double growingDays)
    {
        return 1.0 - (1.0 - left) * std::exp(-PeakGrowth * growingDays);
    }

    void Cover::SetBase(const std::vector<std::uint8_t>& map, int n, double ox, double oy, double cell)
    {
        m_base = map;
        m_n = (n > 0 && map.size() >= std::size_t(n) * n) ? n : 0;
        m_ox = ox;
        m_oy = oy;
        m_cell = cell > 0 ? cell : 1;
    }

    double Cover::Potential(double x, double y) const
    {
        if (m_n == 0)
        {
            return 1.0;
        }
        const int i = int(std::floor((x - m_ox) / m_cell)), j = int(std::floor((y - m_oy) / m_cell));
        if (i < 0 || j < 0 || i >= m_n || j >= m_n)
        {
            return 0.0;
        }
        return m_base[std::size_t(j) * m_n + i] / 255.0;
    }

    double Cover::Grass(double x, double y) const
    {
        const double potential = Potential(x, y);
        const int cx = int(std::floor(x / ChunkSize)), cy = int(std::floor(y / ChunkSize));
        const auto it = m_chunks.find(Key(cx, cy));
        if (it == m_chunks.end())
        {
            return potential;
        }
        const int i = std::clamp(int((x - cx * ChunkSize) / FineCell), 0, ChunkCells - 1);
        const int j = std::clamp(int((y - cy * ChunkSize) / FineCell), 0, ChunkCells - 1);
        return potential * Regrown(it->second.left[j * ChunkCells + i], GrowingDays(it->second.day, m_day));
    }

    Cover::Chunk& Cover::Touch(int cx, int cy)
    {
        auto [it, made] = m_chunks.try_emplace(Key(cx, cy));
        Chunk& c = it->second;
        if (made)
        {
            std::fill(std::begin(c.left), std::end(c.left), 1.0f);
        }
        else
        {
            const double g = GrowingDays(c.day, m_day);
            for (float& v : c.left)
            {
                v = float(Regrown(v, g));
            }
        }
        c.day = m_day;
        return c;
    }

    template<class F> void Cover::ForCells(double x, double y, double radius, F&& f)
    {
        const int i0 = int(std::floor((x - radius) / FineCell)), i1 = int(std::floor((x + radius) / FineCell));
        const int j0 = int(std::floor((y - radius) / FineCell)), j1 = int(std::floor((y + radius) / FineCell));
        for (int j = j0; j <= j1; ++j)
        {
            for (int i = i0; i <= i1; ++i)
            {
                const double px = (i + 0.5) * FineCell - x, py = (j + 0.5) * FineCell - y;
                const double d = std::sqrt(px * px + py * py);
                if (d > radius)
                {
                    continue;
                }
                const int cx = int(std::floor(double(i) / ChunkCells)), cy = int(std::floor(double(j) / ChunkCells));
                Chunk& c = Touch(cx, cy);
                f(c.left[(j - cy * ChunkCells) * ChunkCells + (i - cx * ChunkCells)], d / std::max(radius, 1e-6));
            }
        }
        m_changes.push_back({x, y, radius});
    }

    void Cover::Clear(double x, double y, double radius)
    {
        ForCells(x, y, radius, [](float& left, double) { left = 0.0f; });
    }

    void Cover::Trample(double x, double y, double radius, double amount)
    {
        // hardest in the middle of the track or footprint, less at its edges
        ForCells(x, y, radius, [amount](float& left, double r) { left *= float(1.0 - std::clamp(amount, 0.0, 1.0) * (1.0 - 0.5 * r)); });
    }

    std::vector<Cover::Change> Cover::TakeChanges()
    {
        std::vector<Change> out;
        out.swap(m_changes);
        return out;
    }

    bool Cover::AnyPatchIn(double x0, double y0, double x1, double y1) const
    {
        const int cx0 = int(std::floor(x0 / ChunkSize)), cx1 = int(std::floor(x1 / ChunkSize));
        const int cy0 = int(std::floor(y0 / ChunkSize)), cy1 = int(std::floor(y1 / ChunkSize));
        if (m_chunks.size() < std::size_t((cx1 - cx0 + 1) * (cy1 - cy0 + 1)))
        {
            for (const auto& [key, chunk] : m_chunks)
            {
                const int cx = int(std::int32_t(std::uint32_t(key))), cy = int(std::int32_t(key >> 32));
                if (cx >= cx0 && cx <= cx1 && cy >= cy0 && cy <= cy1) return true;
            }
            return false;
        }
        for (int cy = cy0; cy <= cy1; ++cy)
            for (int cx = cx0; cx <= cx1; ++cx)
                if (m_chunks.count(Key(cx, cy))) return true;
        return false;
    }
}
