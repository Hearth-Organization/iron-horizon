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
// (Dec 7 later: the puffs are baked from 3D billows with normal maps and lit by the sun: Tools/make_exhaust.py.)
// Drawn as soft lit puffs (camera-facing, a 4 x 4 set of puff pictures by how much light they stop on average:
// Tools/make_dust.py, so what's drawn blocks the light the dust really would), one
// mesh for each kind, rebuilt a dozen times a second. Built inside GroundPatch.cpp (its mesh helpers) till a reconfigure.
#include <AzCore/std/smart_ptr/shared_ptr.h>
#include <AzCore/Asset/AssetCommon.h>
#include <AzCore/Component/EntityId.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/std/containers/vector.h>

namespace IronHorizon
{
    class Dust
    {
    public:
        // (Steam and Smoke: a steam engine's exhaust, drawn from the same puffs: the water condensed in it, white, and the
        // soot in it, black)
        enum Kind : unsigned char { Coal, Stone, Ore, Steam, Smoke, Kinds };
        ~Dust();
        // `tonnes` of material landing at `at` this step, falling `drop` m first; `spread` m across where it lands;
        // wind m/s; moisture %.
        void Drop(Kind kind, const AZ::Vector3& at, double tonnes, float drop, float spread, float wind, float moisture);
        // A steam engine's exhaust (Dec 7, the owner: "Steam engines need plumes of smoke coming from them as well"):
        // `steam` kg of exhaust steam and `gas` kg of fire gas carrying `soot` kg of soot leaving the stack at `at`, the
        // engine moving at `vel`, the blast throwing it up at `jet` m/s; the air at `airC` deg C and `rh` humidity (0-1).
        // What's seen follows the physics: the white is the water condensed as the steam mixes with the air (none at
        // the stack's mouth where it's still hot, a big lingering cloud on a cold damp day, a short one on a hot dry
        // one: the water the mixture can hold, Magnus' formula, against what's in it), the black is the soot.
        void Exhaust(const AZ::Vector3& at, const AZ::Vector3& vel, float jet, double steam, double gas, double soot,
                     float airC, float rh);
        void Step(float dt, const AZ::Vector3& wind, float ground);   // ground: the height coarse dust settles out on
        void Draw(const AZ::Vector3& camera, float dt);
        size_t Count() const { return m_puffs.size(); }
        void ClearExhaust();   // every steam and smoke puff gone at once (testing)
        double Airborne() const;   // kg in the air

    private:
        struct Puff
        {
            AZ::Vector3 p, v;
            float r = 0.4f, age = 0, life = 60, mass = 0, sigma = 30, settle = 0.2f, rot = 0, floor = -1e9f;
            Kind kind = Coal;
            // an exhaust puff: its water (kg, as vapour or condensed), the dry air mixed into it (kg), its soot (kg),
            // its heat (sum of mass x heat capacity x temperature, J), how far it's gone through the air (m), the air's
            // temperature and humidity where it was made
            bool exhaust = false;
            float water = 0, air = 0, soot = 0, heat = 0, capacity = 0, through = 0, r0 = 0.3f, airC = 15.0f, rh = 0.6f, own = 0, reach = 8.0f;
            float liquid = 0;
            AZ::Vector3 jet0 = AZ::Vector3::CreateZero();   // its velocity leaving the stack (the jet law slows it from this)
            float rise = 0, spin = 0;
        };
        float Rand();
        AZStd::vector<Puff> m_puffs;
        AZ::EntityId m_entities[Kinds];
        AZ::EntityId m_back[Kinds];             // the next mesh, shown once loaded
        AZ::Data::AssetId m_pending[Kinds];
        // each kind's one model, made once, its buffers refilled each redraw (GroundPatch.cpp)
        struct Live;
        AZStd::shared_ptr<Live> m_live;
        float m_sinceDraw = 1.0f;
        float m_carry[Kinds] = {};
        unsigned m_seed = 0x9e3779b9u;
        unsigned m_steps = 0;
        int m_builds = 0;
        static constexpr size_t MaxPuffs = 3000;
    };
}
