#pragma once
// Dust from bulk handling (Dec 7, the owner: "Needs to be real as in if it was happening in real life, also needs to be
// dust etc", "remember how we fixed the water because it didnt look real, same thing needs to happen here"). Research:
// hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-dust. What it does follows the numbers:
//   how much: US EPA AP-42 13.2.4 batch drop, E = k 0.0016 (U/2.2)^1.3 / (M/2)^1.4 kg per tonne (U wind m/s, M moisture
//     %), k 0.74 for 30 microns and under, 0.35 for 10; the coarse 30-100 micron part (most of what's seen at a loadout,
//     50-200 microns) taken as half as much again (an estimate: AP-42 stops at 30); more the farther it falls;
//   how it moves: thrown up and out by the air the load drives out where it lands, then carried by the wind, spreading
//     as the air mixes it (radius growing with the square root of its age), each size settling at its Stokes speed
//     (V = 0.003 rho D^2 cm/s: 75 microns of coal about 0.24 m/s, 20 about 0.017, 5 about 0.001);
//   how thick it looks: light blocked by the dust in the puff, 1 - exp(-sigma m / (pi r^2)), sigma = 3 Q / (2 rho D)
//     (Q about 2): coarse coal dust about 29 m^2 a kg, the fine haze about 430, so a little fine dust shows as much as
//     a lot of coarse.
// Drawn as soft lit puffs (camera-facing, a 4 x 4 set of puff pictures by how much light they stop on average:
// Tools/make_dust.py, so what's drawn blocks the light the dust really would), one
// mesh for each kind, rebuilt a dozen times a second. Built inside GroundPatch.cpp (its mesh helpers) till a reconfigure.
#include <AzCore/Component/EntityId.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/std/containers/vector.h>

namespace IronHorizon
{
    class Dust
    {
    public:
        enum Kind : unsigned char { Coal, Stone, Ore, Kinds };
        ~Dust();
        // `tonnes` of material landing at `at` this step, falling `drop` m first; `spread` m across where it lands;
        // wind m/s; moisture %.
        void Drop(Kind kind, const AZ::Vector3& at, double tonnes, float drop, float spread, float wind, float moisture);
        void Step(float dt, const AZ::Vector3& wind, float ground);   // ground: the height coarse dust settles out on
        void Draw(const AZ::Vector3& camera, float dt);
        size_t Count() const { return m_puffs.size(); }
        double Airborne() const;   // kg in the air

    private:
        struct Puff
        {
            AZ::Vector3 p, v;
            float r = 0.4f, age = 0, life = 60, mass = 0, sigma = 30, settle = 0.2f, rot = 0, floor = -1e9f;
            Kind kind = Coal;
        };
        float Rand();
        AZStd::vector<Puff> m_puffs;
        AZ::EntityId m_entities[Kinds];
        float m_sinceDraw = 1.0f;
        float m_carry[Kinds] = {};
        unsigned m_seed = 0x9e3779b9u;
        int m_builds = 0;
        static constexpr size_t MaxPuffs = 2500;
    };
}
