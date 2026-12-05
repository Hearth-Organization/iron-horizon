#pragma once
// Water thrown by trains running through floods (Dec 5, the owner: "when a train plows thru water there needs to be water
// shooting off in all directions same for things like cars"; research: hearth-workspace
// iron-horizon/research/2026-12-05-water-and-trains). What it does follows the depth Froude number Fr = U / sqrt(g h):
//   slow (Fr < ~0.6): a smooth bow wave ahead of the pilot and a Kelvin V behind (arms ~19.5 deg), hardly any spray;
//   near the waves' own speed (Fr ~ 1): the bow wave stands up to twice the water's depth and breaks white, the V widens;
//   fast (Fr > 1): the water can't get out of the way and is sheared off in sheets thrown up and out that tear into
//   droplets (finer the faster), the V narrowing to asin(1/Fr), and above ~35 mph a mist hangs behind the train.
// No particle system in the engine without an add-on: a pool of drops of our own, drawn as streaks like the rain.
#include <AzCore/Math/Vector3.h>
#include <AzCore/std/containers/vector.h>

namespace AZ::RPI { class Scene; }

namespace IronHorizon
{
    class Spray
    {
    public:
        // One wheelset (or the pilot) standing in water. at: the water's surface under it; forward: the way it moves;
        // speed m/s; depth: how deep the water it ploughs (m, from the ballast's top); bow: the leading end (makes the
        // bow wave and the wake); muddy: flood water (brown) rather than the lake (clear).
        void Emit(const AZ::Vector3& at, const AZ::Vector3& forward, float speed, float depth, bool bow, bool muddy, float dt);
        void Step(float dt, const AZ::Vector3& wind);
        void Draw(AZ::RPI::Scene* scene, const AZ::Vector3& camera, double time);
        size_t Count() const { return m_drops.size(); }

    private:
        struct Drop
        {
            AZ::Vector3 p, v;
            float age = 0, life = 1, floor = 0;   // floor: the water's level it falls back into
            unsigned char kind = 0;               // 0 droplet, 1 sheet, 2 mist
            bool muddy = false;
        };
        struct Wake
        {
            AZ::Vector3 at, forward;
            float speed = 0, depth = 0, age = 0;
            bool muddy = false;
        };
        float Rand();
        AZStd::vector<Drop> m_drops;
        AZStd::vector<Wake> m_wakes;            // this frame's bow emitters (bow wave and V drawn from them)
        unsigned m_seed = 12345u;
        float m_carry = 0;                      // fractional drops left over between frames
        static constexpr size_t MaxDrops = 20000;
    };
}
