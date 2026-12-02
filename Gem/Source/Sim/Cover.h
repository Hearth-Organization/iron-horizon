#pragma once
// Iron Horizon's living ground cover (the "living ground" plan, Dec 2 2026): how much grass stands at every spot, and
// how it comes back. The baked grass map (Tools/make_grass.py) says how much grass each spot holds when left alone;
// where something happens (a bucket digs, gravel is poured, wheels and feet trample) fine patches of 0.5 m cells
// remember what's left, and the grass grows back toward what the spot holds: quickly in the growing season, not at
// all in winter. Growth is worked out from the time that has passed, not stepped each frame, so the whole map costs
// nothing until something happens. Plain C++ (no engine headers): Gem/Tests/SimTests.cpp checks it.
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace IronHorizon::Sim
{
    class Cover
    {
    public:
        static constexpr int ChunkCells = 32;            // a patch: 32 x 32 fine cells
        static constexpr double FineCell = 0.5;          // m
        static constexpr double ChunkSize = ChunkCells * FineCell;
        // How fast bare ground greens over, per day at the height of the growing season: the share of what's missing
        // that comes back each day (about half in two weeks, most in six; real meadow grass from roots and seed).
        static constexpr double PeakGrowth = 0.05;

        // The baked map: n x n cells of `cell` m from (ox, oy), 0..255 how much grass each holds.
        void SetBase(const std::vector<std::uint8_t>& map, int n, double ox, double oy, double cell);
        bool HasBase() const { return m_n > 0; }

        // Game time, in days since 1 January of year 0 (day 172 is midsummer).
        void SetDay(double day) { m_day = day; }
        double Day() const { return m_day; }

        // How much of the spot's grass stands now, 0..1 of a full meadow.
        double Grass(double x, double y) const;
        // How much the spot holds when left alone, 0..1 (the baked map).
        double Potential(double x, double y) const;

        // Bare soil within the radius (dug, or buried by poured material).
        void Clear(double x, double y, double radius);
        // Trampled or driven over: this share of what stands is flattened and dies back (0..1).
        void Trample(double x, double y, double radius, double amount);

        // The areas changed since the last call (centre x, y and radius), for redrawing.
        struct Change { double x, y, radius; };
        std::vector<Change> TakeChanges();
        // Whether any patch lies within this box (its grass can still be growing back).
        bool AnyPatchIn(double x0, double y0, double x1, double y1) const;
        std::size_t Patches() const { return m_chunks.size(); }

        // Growing-season days between two times: the integral of the day's growth (1 at the height of summer, 0 in
        // winter) from a to b.
        static double GrowingDays(double a, double b);

    private:
        struct Chunk
        {
            double day = 0;                        // when `left` was last brought up to date
            float left[ChunkCells * ChunkCells];   // 0..1 of the potential standing then
        };
        static std::int64_t Key(int cx, int cy) { return (std::int64_t(cy) << 32) | std::uint32_t(cx); }
        Chunk& Touch(int cx, int cy);              // the patch, brought up to now (made if new)
        static double Regrown(double left, double growingDays);
        template<class F> void ForCells(double x, double y, double radius, F&& f);

        std::vector<std::uint8_t> m_base;
        int m_n = 0;
        double m_ox = 0, m_oy = 0, m_cell = 1;
        double m_day = 172;
        std::unordered_map<std::int64_t, Chunk> m_chunks;
        std::vector<Change> m_changes;
    };
}
