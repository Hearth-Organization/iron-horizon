#include "Ponds.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace IronHorizon::Sim
{
    bool Ponds::Load(const std::vector<char>& data)
    {
        if (data.size() < 12 || std::memcmp(data.data(), "IHPD", 4) != 0) return false;
        std::int32_t version = 0, count = 0;
        std::memcpy(&version, &data[4], 4);
        std::memcpy(&count, &data[8], 4);
        const size_t each = sizeof(float) * (3 + 2 * Levels);
        if (version != 1 || count < 0 || data.size() < 12 + each * size_t(count)) return false;
        m_basins.assign(size_t(count), Basin{});
        m_water.assign(size_t(count), 0.0);
        m_drawn.clear();
        const char* p = data.data() + 12;
        for (Basin& b : m_basins)
        {
            std::memcpy(&b.brim, p, 4);
            std::memcpy(&b.bottom, p + 4, 4);
            std::memcpy(&b.catchment, p + 8, 4);
            std::memcpy(b.area, p + 12, sizeof(b.area));
            std::memcpy(b.volume, p + 12 + sizeof(b.area), sizeof(b.volume));
            p += each;
        }
        ++m_version;
        return true;
    }

    // where the water stands as a fraction 0..Levels-1 of the table
    static double Index(const Ponds::Basin& b, double water)
    {
        if (water <= 0) return 0;
        for (int k = 1; k < Ponds::Levels; ++k)
        {
            if (water <= b.volume[k])
            {
                const double span = std::max(1e-9, double(b.volume[k] - b.volume[k - 1]));
                return k - 1 + (water - b.volume[k - 1]) / span;
            }
        }
        return Ponds::Levels - 1;
    }

    float Ponds::Level(int i) const
    {
        const Basin& b = m_basins[size_t(i)];
        if (m_water[size_t(i)] <= 0) return b.bottom - 1.0f;
        const double t = Index(b, m_water[size_t(i)]) / (Levels - 1);
        return float(b.bottom + (b.brim - b.bottom) * t);
    }

    double Ponds::Area(int i) const
    {
        const Basin& b = m_basins[size_t(i)];
        const double x = Index(b, m_water[size_t(i)]);
        const int k = std::min(int(x), Levels - 2);
        // a hollow's water is never less than a puddle's worth of area while there's any
        const double a = b.area[k] + (b.area[k + 1] - b.area[k]) * (x - k);
        return m_water[size_t(i)] > 0 ? std::max(a, 1.0) : 0.0;
    }

    void Ponds::SetWater(int i, double m3)
    {
        m_water[size_t(i)] = std::clamp(m3, 0.0, Capacity(i));
        ++m_version;
    }

    void Ponds::FillAll(double share)
    {
        for (int i = 0; i < Count(); ++i) m_water[size_t(i)] = Capacity(i) * std::clamp(share, 0.0, 1.0);
        ++m_version;
    }

    void Ponds::Step(double dt, double runoff, double rain, double loss)
    {
        if (m_drawn.size() != m_basins.size()) m_drawn.assign(m_basins.size(), -1e9f);
        bool moved = false;
        for (size_t i = 0; i < m_basins.size(); ++i)
        {
            const Basin& b = m_basins[i];
            const double wet = Area(int(i));
            // the run-off from the ground round it, the rain on its own water, less what the sun and soil take back
            double w = m_water[i] + (runoff * std::max(0.0, double(b.catchment) - wet) + (rain - loss) * wet) * dt;
            // a dry hollow loses what falls into it the same way, while it's still just damp ground
            w = std::max(0.0, w);
            const double cap = b.volume[Levels - 1];
            if (w > cap)
            {
                m_spilled += w - cap;
                w = cap;
            }
            m_water[i] = w;
            const float level = Level(int(i));
            if (std::fabs(level - m_drawn[i]) > 0.006f)
            {
                m_drawn[i] = level;
                moved = true;
            }
        }
        if (moved) ++m_version;
    }

    int Ponds::Wet() const
    {
        int n = 0;
        for (double w : m_water) n += w > 0 ? 1 : 0;
        return n;
    }

    int Ponds::Full() const
    {
        int n = 0;
        for (size_t i = 0; i < m_water.size(); ++i) n += m_water[i] >= m_basins[i].volume[Levels - 1] - 1e-6 ? 1 : 0;
        return n;
    }
}
