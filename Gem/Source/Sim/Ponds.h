#pragma once
// Iron Horizon: the water caught in the land's closed hollows (Dec 4, the owner: "water that gets trapped in areas
// makes new ponds, possibly eventually a lake if it lasts long enough"; "everything has to be based off of realism").
//
// Each hollow (Tools/make_flood_map.py) keeps its own water, by volume:
//   in:   rain falling on its water, and the run-off from the ground that drains into it
//   out:  evaporation and soaking into the ground from its water's surface; and once it's full to the brim, the rest
//         spills over and runs on downstream (Spilled)
// Its level follows from the shape of the hollow (water area and volume at 17 levels, bottom to brim). So a small
// hollow under a big slope fills in one storm and dries in a few days; a wide basin with little ground round it
// takes many storms to fill and then holds its water as a lake through dry spells.
// Plain C++ (no engine headers): Gem/Tests/SimTests.cpp checks it.
#include <cstdint>
#include <vector>

namespace IronHorizon::Sim
{
    class Ponds
    {
    public:
        static constexpr int Levels = 17;
        struct Basin
        {
            float brim = 0, bottom = 0;   // m: where it spills over, and its lowest point
            float catchment = 0;          // m^2 of ground draining into it (itself included)
            float area[Levels] = {};      // m^2 of water surface at each level, bottom to brim
            float volume[Levels] = {};    // m^3 held at each level
        };

        //! reads Assets/World/ponds.bin ("IHPD", version 1); false if it isn't one
        bool Load(const std::vector<char>& data);
        void Add(const Basin& basin) { m_basins.push_back(basin); m_water.push_back(0.0); }

        //! runoff: m/s of water running off the ground (Weather); rain: m/s falling; loss: m/s taken from water
        //! surfaces by the sun and the soil
        void Step(double dt, double runoff, double rain, double loss);

        int Count() const { return int(m_basins.size()); }
        const Basin& At(int i) const { return m_basins[size_t(i)]; }
        double Water(int i) const { return m_water[size_t(i)]; }
        void SetWater(int i, double m3);
        //! fill every hollow to this share of its brim-full volume (0 dry, 1 full)
        void FillAll(double share);
        double Capacity(int i) const { return m_basins[size_t(i)].volume[Levels - 1]; }
        //! the water's surface, m (below the bottom when it's dry)
        float Level(int i) const;
        double Area(int i) const;
        //! m^3 spilled over brims since the last call (it runs on downstream)
        double TakeSpilled() { const double s = m_spilled; m_spilled = 0; return s; }
        //! hollows holding water, and those brim-full
        int Wet() const;
        int Full() const;
        //! bumps each time the levels change enough to draw again (by a quarter inch somewhere)
        std::uint32_t Version() const { return m_version; }

    private:
        std::vector<Basin> m_basins;
        std::vector<double> m_water;
        std::vector<float> m_drawn;
        double m_spilled = 0;
        std::uint32_t m_version = 0;
    };
}
