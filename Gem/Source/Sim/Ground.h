#pragma once
// Iron Horizon's real ground (plan item 10): the ground as a 3D volume of real materials, not a height map.
// Each cell holds one material, how full it is, how wet and how packed. Material can be poured and dug; it falls
// when nothing holds it up, slides until its slopes are no steeper than it can stand, cohesive soil and snow hold a
// vertical cut up to their own critical height, snow packs down under load, water turns soil to mud.
// This is the rules layer the game's material simulation (the GPU part, later) must agree with. Plain C++: no
// engine headers, so Gem/Tests/SimTests.cpp checks it anywhere.
#include <cstdint>
#include <vector>

namespace IronHorizon::Sim
{
    enum class Material : std::uint8_t { Air, Bedrock, Rock, Gravel, Dirt, Sand, Mud, Snow, Coal, Ore, Count };   // coal and ore: the yards' piles (Dec 7)

    struct MaterialInfo
    {
        const char* name;
        double density;        // kg/m^3 as laid (bulk); snow's is fresh snow
        double repose;         // angle of repose dry, degrees: the steepest slope loose material stands at
        double reposeWet;      // the same when damp (capillary cohesion holds sand steeper)
        double reposeSoaked;   // and soaked through (it flows)
        double cohesion;       // Pa, dry: lets a cut stand vertical up to 4c/(rho g) (Rankine's critical height)
        bool solid;            // never falls or slides (bedrock, rock)
        double maxDensity;     // packed as far as it goes (snow to firn and ice; soil compacts a little)
    };

    const MaterialInfo& Info(Material m);

    // One cell of the volume.
    struct Cell
    {
        Material material = Material::Air;
        float fill = 0.0f;     // 0..1 of the cell's volume, as laid
        float water = 0.0f;    // 0 dry .. 1 soaked
        float density = 0.0f;  // kg/m^3 now (packing raises it and the fill drops to keep the mass)
        float bond = 1.0f;     // 0 loose (just dumped or fallen) .. 1 in place: how much of its cohesion it has
    };

    class Ground
    {
    public:
        Ground(int nx, int ny, int nz, double cell);

        int NX() const { return m_nx; }
        int NY() const { return m_ny; }
        int NZ() const { return m_nz; }
        double CellSize() const { return m_cell; }

        Cell& At(int i, int j, int k) { return m_cells[Index(i, j, k)]; }
        const Cell& At(int i, int j, int k) const { return m_cells[Index(i, j, k)]; }

        // Fills every column up to height z (m) with the material.
        void FillTo(double z, Material material);
        void FillBox(int i0, int i1, int j0, int j1, int k0, int k1, Material material);

        // Pours this many cubic metres of material onto column (i, j) from above, a cell's worth at a time,
        // letting it settle as it goes (as a dump truck or a hopper would).
        void Pour(int i, int j, Material material, double volume, bool settle = true);
        // Digs out everything within the radius (m) of the point (cell units, any height), as a bucket would;
        // returns the mass taken (kg). The ground then falls and slides where it's no longer held.
        double Dig(double ci, double cj, double ck, double radius, bool settle = true);
        // Presses a footprint (cells i0..i1, j0..j1) with this pressure (Pa) from above: snow and soil pack down.
        void Press(int i0, int i1, int j0, int j1, double pressure, bool settle = true);
        // Wets the ground in a footprint, 0 dry .. 1 soaked (rain, a flood); soaked dirt turns to mud.
        void Wet(int i0, int i1, int j0, int j1, double water, bool settle = true);

        // (settle false: leave it to Settle a few passes at a time, so the game can show it moving.)
        // Lets everything fall and slide until it's at rest (or the passes run out). Returns the passes taken (fewer
        // than maxPasses means it's at rest).
        int Settle(int maxPasses = 4000);

        // The top of the ground in a column (m), counting partly filled cells.
        double Surface(int i, int j) const;
        // The total mass of loose and solid material (kg), to check nothing is made or lost.
        double Mass() const;
        // The material at the top of a column.
        Material TopMaterial(int i, int j) const;

        // ---- Water over the ground: rain, run-off, soaking in and erosion (Dec 4, the owner: "when it's flooding and
        // water is rushing down hill or slowly building up and going down hill the water erodes the ground away; when
        // snow melts the water runs down hill from the mountains and erodes the land little by little") ----
        // Water stands on each column and runs to lower neighbours at the speed open-channel flow has (Manning's
        // formula: deeper and steeper is faster). It soaks into the top material at its own rate (gravel and sand
        // fast, dirt slowly, mud and rock hardly) and wets it (soaked dirt turns to mud). Running water picks up the
        // top material once it flows faster than that material holds against (the Hjulström curve: sand goes first,
        // cohesive dirt and mud need more, gravel much more, rock never), carries it with the water, and drops it
        // where the water slows, the coarsest first (gravel bars, then sand, the fine silt last, in still water). Mass
        // is kept: what the water carries off the edge of the block is counted (SedimentExported).
        void Rain(double metres);                       // that much water falls on every column
        void AddWater(int i, int j, double metres);     // water poured onto one column (a melt, a spring, a burst)
        void FlowStep(double dt);                       // moves the water and what it carries on by dt seconds
        void SetOpenEdges(bool open) { m_openEdges = open; }   // water (and its load) runs off the block's edges
        double SurfaceWater(int i, int j) const { return m_water.empty() ? 0.0 : m_water[size_t(j * m_nx + i)]; }
        double WaterSpeed(int i, int j) const { return m_speed.empty() ? 0.0 : m_speed[size_t(j * m_nx + i)]; }
        double WaterVolume() const;                     // m^3 standing or running on the surface
        double WaterSoaked() const { return m_soaked; } // m^3 soaked into the ground
        double WaterExported() const { return m_waterOut; }   // m^3 run off the edges
        double Sediment() const;                        // kg being carried
        double SedimentExported() const { return m_sedOut; }  // kg carried off the edges

        // The steepest slope a material stands at in its state, degrees.
        static double ReposeAngle(const Cell& c);
        // The highest vertical cut a material holds, m (Rankine: 4c / (rho g), with damp sand's apparent cohesion).
        static double CriticalHeight(const Cell& c);

    private:
        int Index(int i, int j, int k) const { return (k * m_ny + j) * m_nx + i; }
        bool In(int i, int j, int k) const { return i >= 0 && j >= 0 && k >= 0 && i < m_nx && j < m_ny && k < m_nz; }
        int TopCell(int i, int j) const;   // the highest non-empty cell in a column, -1 if none
        bool FallPass();
        void RepackColumn(int i, int j);
        bool SlidePass();
        // Moves up to `amount` of a cell's fill to another cell of the same material (or an empty one); returns moved.
        // loosen: it fell or slid (and lost its bond); settling down into its own column's room keeps it
        float Move(Cell& from, Cell& to, float amount, bool loosen = true);

        int m_nx, m_ny, m_nz;
        double m_cell;
        std::vector<Cell> m_cells;

        // the water on the surface (m per column), its speed (m/s), and what it carries (kg per column, by grain:
        // gravel, sand, dirt, mud)
        static constexpr int Grains = 4;
        std::vector<double> m_water, m_speed, m_sed[Grains];
        double m_soaked = 0, m_waterOut = 0, m_sedOut = 0;
        bool m_openEdges = true;
        void EnsureWater();
        double TakeTop(int i, int j, Material m, double volume);   // removes up to that volume (m^3) of the top material; returns kg
        void FlowSubstep(double dt);
        double ColumnMass(int i, int j) const;
    };
}
