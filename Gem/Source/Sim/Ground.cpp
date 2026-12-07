#include "Ground.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    namespace
    {
        constexpr double kGroundG = 9.81;
        constexpr double kGroundPi = 3.14159265358979323846;

        // Real figures (bulk, as laid): angles of repose and cohesion from soil mechanics and snow science tables.
        const MaterialInfo kGroundTable[] = {
            //  name       density repose wet  soaked cohesion solid  maxDensity
            {"air",          0.0,    0.0,  0.0,  0.0,     0.0, false,    0.0},
            {"bedrock",   2700.0,   90.0, 90.0, 90.0,   1.0e7, true,  2700.0},
            {"rock",      2650.0,   90.0, 90.0, 90.0,   5.0e6, true,  2650.0},
            {"gravel",    1700.0,   40.0, 40.0, 33.0,     0.0, false, 1900.0},
            {"dirt",      1400.0,   35.0, 40.0, 15.0,  1.0e4, false, 1650.0},
            {"sand",      1600.0,   34.0, 40.0, 15.0,     0.0, false, 1750.0},
            {"mud",       1800.0,   12.0, 12.0,  6.0,   800.0, false, 1900.0},
            {"snow",       100.0,   38.0, 30.0, 10.0,   300.0, false,  600.0},
            {"coal",       850.0,   38.0, 40.0, 30.0,     0.0, false, 1000.0},   // run-of-mine bituminous, as piled
            {"ore",       2300.0,   36.0, 38.0, 30.0,     0.0, false, 2500.0},   // crushed iron ore
        };

        double GroundLerp(double a, double b, double t) { return a + (b - a) * t; }
        constexpr float kLooseBond = 0.03f;   // dumped or fallen material keeps almost none of its cohesion
    }

    const MaterialInfo& Info(Material m) { return kGroundTable[static_cast<int>(m)]; }

    Ground::Ground(int nx, int ny, int nz, double cell)
        : m_nx(nx), m_ny(ny), m_nz(nz), m_cell(cell), m_cells(static_cast<size_t>(nx) * ny * nz)
    {
    }

    double Ground::ReposeAngle(const Cell& c)
    {
        const MaterialInfo& info = Info(c.material);
        if (c.water < 0.5f) return GroundLerp(info.repose, info.reposeWet, c.water / 0.5);
        return GroundLerp(info.reposeWet, info.reposeSoaked, (c.water - 0.5) / 0.5);
    }

    double Ground::CriticalHeight(const Cell& c)
    {
        const MaterialInfo& info = Info(c.material);
        if (info.solid) return 1.0e9;
        double cohesion = info.cohesion;
        switch (c.material)
        {
        case Material::Sand:   // dry sand has none; damp sand holds a little (a sandcastle), soaked none: water
        {                      // holds it, not bonding, so even just-dumped damp sand has it
            const double capillary = 1500.0 * std::sin(kGroundPi * std::min(1.0, c.water / 0.6)) * (c.water < 0.6f ? 1.0 : 0.0);
            const double rho = c.density > 0 ? c.density : info.density;
            return 4.0 * capillary / (rho * kGroundG);
        }
        case Material::Dirt:   // softens as it wets
            cohesion *= (1.0 - c.water) * (1.0 - c.water);
            break;
        case Material::Snow:   // packed snow is far stronger than fresh: about as the square of its density
            cohesion *= std::pow(std::max(c.density, 50.0f) / info.density, 2.0) * (1.0 - c.water);
            break;
        default:
            break;
        }
        const double rho = c.density > 0 ? c.density : info.density;
        return 4.0 * cohesion * c.bond / (rho * kGroundG);
    }

    void Ground::FillTo(double z, Material material)
    {
        for (int j = 0; j < m_ny; ++j)
            for (int i = 0; i < m_nx; ++i)
                for (int k = 0; k < m_nz; ++k)
                {
                    const double f = std::clamp(z / m_cell - k, 0.0, 1.0);
                    if (f <= 0) break;
                    Cell& c = At(i, j, k);
                    c.material = material;
                    c.fill = static_cast<float>(f);
                    c.density = static_cast<float>(Info(material).density);
                    c.water = 0;
                }
    }

    void Ground::FillBox(int i0, int i1, int j0, int j1, int k0, int k1, Material material)
    {
        for (int k = std::max(k0, 0); k <= std::min(k1, m_nz - 1); ++k)
            for (int j = std::max(j0, 0); j <= std::min(j1, m_ny - 1); ++j)
                for (int i = std::max(i0, 0); i <= std::min(i1, m_nx - 1); ++i)
                {
                    Cell& c = At(i, j, k);
                    c.material = material;
                    c.fill = material == Material::Air ? 0.0f : 1.0f;
                    c.density = static_cast<float>(Info(material).density);
                    c.water = 0;
                }
    }

    int Ground::TopCell(int i, int j) const
    {
        for (int k = m_nz - 1; k >= 0; --k)
            if (At(i, j, k).material != Material::Air && At(i, j, k).fill > 1e-6f) return k;
        return -1;
    }

    double Ground::Surface(int i, int j) const
    {
        const int k = TopCell(i, j);
        return k < 0 ? 0.0 : (k + At(i, j, k).fill) * m_cell;
    }

    Material Ground::TopMaterial(int i, int j) const
    {
        const int k = TopCell(i, j);
        return k < 0 ? Material::Air : At(i, j, k).material;
    }

    double Ground::Mass() const
    {
        double kg = 0;
        const double v = m_cell * m_cell * m_cell;
        for (const Cell& c : m_cells)
            if (c.material != Material::Air) kg += c.fill * v * c.density;
        return kg;
    }

    float Ground::Move(Cell& from, Cell& to, float amount, bool loosen)
    {
        // amount is in fill of `from`. Into a partly full cell of another material it mixes in: the cell keeps the
        // material there's more of, at the density that keeps the mass of both (snow shoved into dirt is dirty dirt).
        if (to.material != Material::Air && to.fill > 1e-6f && Info(to.material).solid) return 0.0f;
        if (to.material == Material::Air || to.fill <= 1e-6f)
        {
            to.material = from.material;
            to.fill = 0.0f;
            to.density = from.density;
            to.water = from.water;
            to.bond = loosen ? 0.0f : from.bond;
        }
        const float room = 1.0f - to.fill;
        const float m = std::min({amount, from.fill, room});
        if (m <= 0) return 0.0f;
        // mix the state by volume (and the material, if two meet)
        const float total = to.fill + m;
        if (to.material != from.material && m > to.fill) to.material = from.material;
        to.density = (to.density * to.fill + from.density * m) / total;
        to.water = (to.water * to.fill + from.water * m) / total;
        to.bond = (to.bond * to.fill + (loosen ? kLooseBond : from.bond) * m) / total;   // moving loosens it
        to.fill = total;
        from.fill -= m;
        if (from.fill <= 1e-6f)
        {
            from = Cell{};
        }
        return m;
    }

    void Ground::Pour(int i, int j, Material material, double volume, bool settle)
    {
        double left = volume / (m_cell * m_cell * m_cell);   // in cells' worth
        int k = std::max(TopCell(i, j), 0);
        while (left > 1e-9)
        {
            if (k >= m_nz)
            {
                // the column is full to the top: let it spread, then go on pouring
                Settle();
                k = std::max(TopCell(i, j), 0);
                if (k >= m_nz - 1 && At(i, j, k).fill >= 1.0f - 1e-6f) break;   // nowhere left to go
                continue;
            }
            Cell& c = At(i, j, k);
            if (c.material != Material::Air && c.fill > 1e-6f && (Info(c.material).solid || c.fill >= 1.0f - 1e-6f))
            {
                ++k;   // full, or rock: it lands on top of it
                continue;
            }
            const double add = std::min(left, 1.0 - c.fill);
            Cell load{material, static_cast<float>(add), 0.0f, static_cast<float>(Info(material).density), kLooseBond};
            const float moved = Move(load, c, static_cast<float>(add));
            if (moved <= 0) { ++k; continue; }
            left -= moved;
            if (c.fill >= 1.0f - 1e-6f) ++k;
        }
        if (settle) Settle();
    }

    double Ground::Dig(double ci, double cj, double ck, double radius, bool settle)
    {
        const double r = radius / m_cell;
        double kg = 0;
        const double v = m_cell * m_cell * m_cell;
        for (int k = std::max(0, int(ck - r) - 1); k <= std::min(m_nz - 1, int(ck + r) + 1); ++k)
            for (int j = std::max(0, int(cj - r) - 1); j <= std::min(m_ny - 1, int(cj + r) + 1); ++j)
                for (int i = std::max(0, int(ci - r) - 1); i <= std::min(m_nx - 1, int(ci + r) + 1); ++i)
                {
                    const double d = std::hypot(i + 0.5 - ci, j + 0.5 - cj, k + 0.5 - ck);
                    Cell& c = At(i, j, k);
                    if (d > r || c.material == Material::Air || c.material == Material::Bedrock) continue;
                    kg += c.fill * v * c.density;
                    c = Cell{};
                }
        if (settle) Settle();
        return kg;
    }

    void Ground::Press(int i0, int i1, int j0, int j1, double pressure, bool settle)
    {
        for (int j = std::max(j0, 0); j <= std::min(j1, m_ny - 1); ++j)
            for (int i = std::max(i0, 0); i <= std::min(i1, m_nx - 1); ++i)
            {
                // the load spreads little through snow and soil this close: each cell under it feels the pressure
                // plus the weight of what's above it
                double above = 0;
                for (int k = m_nz - 1; k >= 0; --k)
                {
                    Cell& c = At(i, j, k);
                    if (c.material == Material::Air || c.fill <= 1e-6f) continue;
                    const MaterialInfo& info = Info(c.material);
                    if (info.solid) break;
                    const double p = pressure + above;
                    // packing law: approaches the most it packs to, exponentially with the load
                    const double p0 = c.material == Material::Snow ? 3.0e4 : 2.0e5;
                    const double target = info.maxDensity - (info.maxDensity - info.density) * std::exp(-p / p0);
                    if (target > c.density)
                    {
                        c.fill = static_cast<float>(c.fill * c.density / target);   // same mass, less room
                        c.density = static_cast<float>(target);
                    }
                    // packing it binds it again: as far as the load is to the packing pressure
                    c.bond = static_cast<float>(std::max<double>(c.bond, 1.0 - std::exp(-p / p0)));
                    above += c.fill * m_cell * c.density * kGroundG;
                }
                RepackColumn(i, j);
            }
        if (settle) Settle();
    }

    void Ground::RepackColumn(int i, int j)
    {
        // Closes the room packing made in a column: everything loose slides down onto what's under it, in order,
        // keeping its state (it was pressed down, not dropped).
        int w = 0;
        for (int k = 0; k < m_nz; ++k)
        {
            Cell c = At(i, j, k);
            if (c.material == Material::Air || c.fill <= 1e-6f) continue;
            if (Info(c.material).solid)
            {
                w = k + 1;
                continue;
            }
            At(i, j, k) = Cell{};
            while (c.fill > 1e-6f && w < m_nz)
            {
                Cell& to = At(i, j, w);
                if (to.material != Material::Air && to.fill > 1e-6f && (to.material != c.material || to.fill >= 1.0f - 1e-6f))
                {
                    ++w;
                    continue;
                }
                Move(c, to, c.fill, false);
                if (to.fill >= 1.0f - 1e-6f) ++w;
            }
        }
    }

    void Ground::Wet(int i0, int i1, int j0, int j1, double water, bool settle)
    {
        for (int j = std::max(j0, 0); j <= std::min(j1, m_ny - 1); ++j)
            for (int i = std::max(i0, 0); i <= std::min(i1, m_nx - 1); ++i)
                for (int k = 0; k < m_nz; ++k)
                {
                    Cell& c = At(i, j, k);
                    if (c.material == Material::Air || Info(c.material).solid) continue;
                    c.water = static_cast<float>(std::clamp(water, 0.0, 1.0));
                    if (c.material == Material::Dirt && c.water > 0.85f)
                    {
                        c.material = Material::Mud;
                        c.density = static_cast<float>(Info(Material::Mud).density);
                    }
                }
        if (settle) Settle();
    }

    bool Ground::FallPass()
    {
        // Anything loose with room under it falls into it: a cell at a time, bottom up.
        bool moved = false;
        for (int j = 0; j < m_ny; ++j)
            for (int i = 0; i < m_nx; ++i)
                for (int k = 1; k < m_nz; ++k)
                {
                    Cell& c = At(i, j, k);
                    if (c.material == Material::Air || c.fill <= 1e-6f || Info(c.material).solid) continue;
                    Cell& below = At(i, j, k - 1);
                    const bool empty = below.material == Material::Air || below.fill <= 1e-6f;
                    // a layer settles onto another without mixing into it (sliding material mixes; see SlidePass)
                    const bool room = empty || (below.material == c.material && below.fill < 1.0f - 1e-4f);
                    if (!room) continue;
                    // into its own column's room (packing down, a partly full cell) it settles; into a gap it falls
                    if (Move(c, below, c.fill, empty) > 0) moved = true;
                }
        return moved;
    }

    bool Ground::SlidePass()
    {
        // Each column's loose top slides to lower neighbours where the drop is steeper than the material stands:
        // its angle of repose, or straight down as far as its critical height lets a cut stand.
        bool moved = false;
        static const int D[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
        for (int j = 0; j < m_ny; ++j)
            for (int i = 0; i < m_nx; ++i)
            {
                for (const auto& d : D)
                {
                    const int k = TopCell(i, j);
                    if (k < 0) break;
                    const Cell& top = At(i, j, k);
                    if (Info(top.material).solid) break;
                    const double h = (k + top.fill) * m_cell;
                    const double tanRepose = std::tan(ReposeAngle(top) * kGroundPi / 180.0);
                    const double hc = CriticalHeight(top);
                    const int ni = i + d[0], nj = j + d[1];
                    if (ni < 0 || nj < 0 || ni >= m_nx || nj >= m_ny) continue;
                    const double dist = m_cell * ((d[0] && d[1]) ? 1.41421356 : 1.0);
                    const double drop = h - Surface(ni, nj);
                    if (drop <= hc) continue;                       // a cut this high stands
                    const double allowed = tanRepose * dist;
                    if (drop <= allowed + 1e-9) continue;
                    // move a share of the excess (an eighth: there are eight neighbours), as fill of the top cell
                    double excess = (drop - allowed) / 2.0 / 8.0;
                    int nk = TopCell(ni, nj);
                    int kk = k;
                    while (excess > 1e-7 && kk >= 0)
                    {
                        Cell& from = At(i, j, kk);
                        if (from.material == Material::Air || from.fill <= 1e-6f || Info(from.material).solid) break;
                        // land on the neighbour's top cell if it has room and is the same material, else the next up
                        if (nk < 0) nk = 0;
                        Cell* to = &At(ni, nj, nk);
                        if (to->material != Material::Air && to->fill > 1e-6f &&
                            (Info(to->material).solid || to->fill >= 1.0f - 1e-4f))
                        {
                            if (nk + 1 >= m_nz) break;
                            ++nk;
                            to = &At(ni, nj, nk);
                        }
                        const float m = Move(from, *to, static_cast<float>(excess / m_cell));
                        if (m <= 0) break;
                        moved = true;
                        excess -= m * m_cell;
                        if (from.fill <= 1e-6f) --kk;
                    }
                }
            }
        return moved;
    }

    int Ground::Settle(int maxPasses)
    {
        int pass = 0;
        for (; pass < maxPasses; ++pass)
        {
            bool moved = false;
            while (FallPass()) moved = true;
            if (SlidePass()) moved = true;
            if (!moved) break;
        }
        return pass;
    }

    // ---- water and erosion ----
    namespace
    {
        // the grains running water carries, and what each needs (the Hjulström curve, and fall speeds in still water)
        struct Grain { Material material; double erode; double settle; double fall; double soak; };
        //                           erodes above  settles below  falls (m/s)  soaks in (m/s)
        const Grain kGrains[4] = {
            {Material::Gravel,       0.90,         0.60,          0.30,        1.0e-4},   // coarse: hard to move, drops first
            {Material::Sand,         0.25,         0.12,          0.05,        2.0e-5},   // the easiest to pick up
            {Material::Dirt,         0.45,         0.02,          0.002,       3.0e-6},   // cohesive: needs more, then stays up
            {Material::Mud,          0.30,         0.01,          0.0005,      1.0e-7},   // clay: sealed, settles only in still water
        };
        int GrainOf(Material m)
        {
            for (int g = 0; g < 4; ++g) if (kGrains[g].material == m) return g;
            return -1;
        }
        double SoakRate(Material m)
        {
            const int g = GrainOf(m);
            if (g >= 0) return kGrains[g].soak;
            return m == Material::Snow ? 1.0e-5 : 0.0;   // rock and bedrock shed it all
        }
        constexpr double kManning = 0.035;   // a natural channel with stones and weeds
        constexpr double kPickUp = 1.0e-4;   // m/s of bed taken per m/s the flow runs above what the grain holds against
    }

    void Ground::EnsureWater()
    {
        const size_t n = size_t(m_nx) * m_ny;
        if (m_water.size() == n) return;
        m_water.assign(n, 0.0);
        m_speed.assign(n, 0.0);
        for (auto& s : m_sed) s.assign(n, 0.0);
    }

    void Ground::Rain(double metres)
    {
        EnsureWater();
        for (double& w : m_water) w += metres;
    }

    void Ground::AddWater(int i, int j, double metres)
    {
        EnsureWater();
        if (i >= 0 && j >= 0 && i < m_nx && j < m_ny) m_water[size_t(j * m_nx + i)] += metres;
    }

    double Ground::WaterVolume() const
    {
        double v = 0;
        for (double w : m_water) v += w;
        return v * m_cell * m_cell;
    }

    double Ground::ColumnMass(int i, int j) const
    {
        double kg = 0;
        const double v = m_cell * m_cell * m_cell;
        for (int k = 0; k < m_nz; ++k)
        {
            const Cell& c = At(i, j, k);
            if (c.material != Material::Air) kg += c.fill * v * c.density;
        }
        return kg;
    }

    double Ground::Sediment() const
    {
        double kg = 0;
        for (const auto& s : m_sed) for (double x : s) kg += x;
        return kg;
    }

    double Ground::TakeTop(int i, int j, Material m, double volume)
    {
        const double v = m_cell * m_cell * m_cell;
        double kg = 0;
        int k = TopCell(i, j);
        while (volume > 1e-12 && k >= 0)
        {
            Cell& c = At(i, j, k);
            if (c.material != m) break;
            const double take = std::min(volume / v, double(c.fill));
            kg += take * v * c.density;
            c.fill -= static_cast<float>(take);
            volume -= take * v;
            if (c.fill <= 1e-6f)
            {
                kg += c.fill * v * c.density;   // the crumb left over goes too (mass stays exact)
                c = Cell{};
                --k;
            }
        }
        return kg;
    }

    void Ground::FlowStep(double dt)
    {
        EnsureWater();
        // as many small steps as the fastest water needs (it mustn't run past a whole cell in one)
        double left = dt;
        while (left > 1e-9)
        {
            double fastest = 0.0;
            for (size_t c = 0; c < m_water.size(); ++c)
                fastest = std::max(fastest, m_speed[c] + std::sqrt(kGroundG * std::max(m_water[c], 0.0)));
            const double step = std::min(left, 0.4 * m_cell / std::max(fastest, 0.05));
            FlowSubstep(step);
            left -= step;
        }
    }

    void Ground::FlowSubstep(double dt)
    {
        const int n = m_nx * m_ny;
        const double area = m_cell * m_cell;
        static const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        std::vector<double> ground(size_t(n), 0.0);
        for (int j = 0; j < m_ny; ++j)
            for (int i = 0; i < m_nx; ++i) ground[size_t(j * m_nx + i)] = Surface(i, j);
        // 1. how much runs from each column to each lower neighbour (water level, not ground, decides "lower")
        std::vector<double> out(size_t(n) * 4, 0.0);
        for (int j = 0; j < m_ny; ++j)
            for (int i = 0; i < m_nx; ++i)
            {
                const int c = j * m_nx + i;
                const double w = m_water[size_t(c)];
                m_speed[size_t(c)] = 0.0;
                if (w <= 1e-7) continue;
                const double head = ground[size_t(c)] + w;
                double drops[4] = {0, 0, 0, 0}, steepest = 0;
                for (int d = 0; d < 4; ++d)
                {
                    const int ni = i + D[d][0], nj = j + D[d][1];
                    double other;
                    if (ni < 0 || nj < 0 || ni >= m_nx || nj >= m_ny)
                    {
                        if (!m_openEdges) continue;
                        // off the edge the land carries on the way it goes here (the slope from the cell opposite):
                        // water leaves only where the ground falls away outward; elsewhere the edge holds it
                        const int oi = i - D[d][0], oj = j - D[d][1];
                        const bool inside = oi >= 0 && oj >= 0 && oi < m_nx && oj < m_ny;
                        const double rise = inside ? ground[size_t(c)] - ground[size_t(oj * m_nx + oi)] : 0.0;
                        if (rise >= -1e-9) continue;
                        other = ground[size_t(c)] + rise;
                    }
                    else
                    {
                        other = ground[size_t(nj * m_nx + ni)] + m_water[size_t(nj * m_nx + ni)];
                    }
                    drops[d] = std::max(0.0, head - other);
                    steepest = std::max(steepest, drops[d]);
                }
                if (steepest <= 0) continue;
                // open-channel speed down the steepest way (Manning): v = h^(2/3) S^(1/2) / n
                const double slope = steepest / m_cell;
                const double v = std::pow(w, 2.0 / 3.0) * std::sqrt(slope) / kManning;
                // it can't run out more than it has, nor more than levels it with the lowest neighbour
                double total = 0;
                for (double dd : drops) total += dd;
                const double want = std::min(w, v * dt * w / m_cell);          // depth leaving this step
                const double cap = std::min(want, steepest * 0.5);
                for (int d = 0; d < 4; ++d) out[size_t(c) * 4 + d] = cap * drops[d] / total;
                // the speed the water really moves at: what leaves, over the depth it leaves through (a deep pond with
                // a ripple on it is nearly still, whatever Manning would say of the ripple's slope)
                m_speed[size_t(c)] = std::min(v, cap * m_cell / (dt * w));
            }
        // 2. move the water and, with it, the same share of what it carries
        std::vector<double> water = m_water;
        std::vector<double> sed[Grains];
        for (int g = 0; g < Grains; ++g) sed[g] = m_sed[g];
        for (int j = 0; j < m_ny; ++j)
            for (int i = 0; i < m_nx; ++i)
            {
                const int c = j * m_nx + i;
                const double w = m_water[size_t(c)];
                if (w <= 1e-9) continue;
                for (int d = 0; d < 4; ++d)
                {
                    const double o = out[size_t(c) * 4 + d];
                    if (o <= 0) continue;
                    const double share = o / w;
                    water[size_t(c)] -= o;
                    const int ni = i + D[d][0], nj = j + D[d][1];
                    const bool off = ni < 0 || nj < 0 || ni >= m_nx || nj >= m_ny;
                    if (off) m_waterOut += o * area;
                    else water[size_t(nj * m_nx + ni)] += o;
                    for (int g = 0; g < Grains; ++g)
                    {
                        const double kg = m_sed[g][size_t(c)] * share;
                        sed[g][size_t(c)] -= kg;
                        if (off) m_sedOut += kg;
                        else sed[g][size_t(nj * m_nx + ni)] += kg;
                    }
                }
            }
        m_water.swap(water);
        for (int g = 0; g < Grains; ++g) m_sed[g].swap(sed[g]);
        // 3. at each column: soak in, pick up, drop
        for (int j = 0; j < m_ny; ++j)
            for (int i = 0; i < m_nx; ++i)
            {
                const int c = j * m_nx + i;
                double& w = m_water[size_t(c)];
                const int k = TopCell(i, j);
                const Material top = k < 0 ? Material::Air : At(i, j, k).material;
                // soaking in: the water goes into the top material and wets it (soaked dirt turns to mud)
                if (w > 0 && k >= 0)
                {
                    const double soak = std::min(w, SoakRate(top) * dt);
                    if (soak > 0)
                    {
                        w -= soak;
                        m_soaked += soak * area;
                        Cell& t = At(i, j, k);
                        t.water = static_cast<float>(std::min(1.0, t.water + soak / (m_cell * 0.35)));   // ~35% pore space
                        if (t.material == Material::Dirt && t.water > 0.85f)
                        {
                            // same mass: mud is denser, so it takes less room
                            const double kg = double(t.fill) * t.density;
                            t.material = Material::Mud;
                            t.density = static_cast<float>(Info(Material::Mud).density);
                            t.fill = static_cast<float>(kg / t.density);
                        }
                    }
                }
                const double v = m_speed[size_t(c)];
                // picking up: only the top material, only once the water runs faster than it holds against
                const int g = GrainOf(top);
                if (g >= 0 && w > 1e-3 && v > kGrains[g].erode)
                {
                    double carried = 0;
                    for (int x = 0; x < Grains; ++x) carried += m_sed[x][size_t(c)] / Info(kGrains[x].material).density;
                    const double room = std::max(0.0, 0.3 * w * area - carried);   // muddy water carries at most ~30% by volume
                    // a bed that's bonded in place (roots, packing) holds a good deal better than one just laid
                    const double hold = 1.0 - 0.6 * At(i, j, k).bond;
                    const double vol = std::min(room, kPickUp * (v - kGrains[g].erode) * hold * area * dt);
                    if (vol > 0) m_sed[g][size_t(c)] += TakeTop(i, j, top, vol);
                }
                // dropping: each grain settles out as the water slows below what keeps it up, coarsest first (it
                // falls fastest); a share falls each step, as far as it sinks through the water's depth
                for (int x = 0; x < Grains; ++x)
                {
                    double& kg = m_sed[x][size_t(c)];
                    if (kg <= 0) continue;
                    if (v >= kGrains[x].settle) continue;
                    const double share = std::min(1.0, kGrains[x].fall * dt / std::max(w, 1e-3)) * (1.0 - v / kGrains[x].settle);
                    const double drop = w <= 1e-6 ? kg : kg * share;   // where the water's gone, it all lies
                    if (drop <= 0) continue;
                    const Material m = kGrains[x].material;
                    const double before = ColumnMass(i, j);
                    Pour(i, j, m, drop / Info(m).density, false);
                    const double laid = ColumnMass(i, j) - before;
                    kg -= laid;
                }
            }
    }
}
