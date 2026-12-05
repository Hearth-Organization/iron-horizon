#include "Spray.h"

#include <Atom/RPI.Public/AuxGeom/AuxGeomDraw.h>
#include <Atom/RPI.Public/AuxGeom/AuxGeomFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Scene.h>
#include <AzCore/Math/Color.h>

#include <algorithm>
#include <cmath>

namespace IronHorizon
{
    namespace
    {
        constexpr float G = 9.81f;
    }

    float Spray::Rand()
    {
        m_seed = m_seed * 1664525u + 1013904223u;
        return float((m_seed >> 8) & 0xffffffu) / float(0xffffff);
    }

    void Spray::Emit(const AZ::Vector3& at, const AZ::Vector3& forwardIn, float speed, float depth, bool bow, bool muddy, float dt)
    {
        speed = std::fabs(speed);
        if (speed < 0.2f || depth < 0.01f) return;
        AZ::Vector3 forward = forwardIn;
        forward.SetZ(0.0f);
        if (forward.GetLengthSq() < 1e-6f) return;
        forward.Normalize();
        const AZ::Vector3 side(-forward.GetY(), forward.GetX(), 0.0f);
        const float fr = speed / std::sqrt(G * std::max(depth, 0.02f));   // the depth Froude number
        if (bow) m_wakes.push_back({at, forward, speed, depth, 0.0f, muddy});
        // How much is thrown: with the water pushed aside (speed x depth x the ~10 ft the trucks and underframe sweep),
        // most of it as a swell at low Froude numbers and more and more of it flung once the water can't get away
        const float flung = std::clamp((fr - 0.35f) / 1.2f, 0.0f, 1.0f);
        float rate = speed * std::min(depth, 0.6f) * 3.0f * 55.0f * (0.15f + flung) * (bow ? 2.2f : 1.0f);   // drops a second
        rate = std::min(rate * 2.5f, bow ? 5000.0f : 2000.0f);
        float n = rate * dt + m_carry;
        int count = int(n);
        m_carry = n - float(count);
        if (m_drops.size() + count > MaxDrops) count = int(MaxDrops > m_drops.size() ? MaxDrops - m_drops.size() : 0);
        for (int k = 0; k < count; ++k)
        {
            Drop d;
            d.muddy = muddy;
            d.floor = at.GetZ();
            const float s = Rand() < 0.5f ? -1.0f : 1.0f;                       // left or right of the rail
            const float out = 0.25f + 0.95f * Rand();
            // the sheet comes off at 0.5-1.2x the train's speed; slow, just the swell's slop
            const float throwSpeed = speed * (0.12f + 0.9f * flung) * (0.5f + 0.7f * Rand()) + 0.4f + 0.8f * Rand();
            const float up = (0.2f + 0.65f * Rand()) * (0.35f + 0.65f * flung);
            AZ::Vector3 dir = side * (s * out) + forward * (bow ? 0.55f + 0.5f * Rand() : 0.1f + 0.35f * Rand()) + AZ::Vector3(0, 0, up);
            dir.Normalize();
            d.v = dir * throwSpeed + forward * (speed * (bow ? 0.35f : 0.15f) * flung);   // carried along by the moving steel
            d.p = at + side * (s * (0.8f + 0.6f * Rand())) + forward * (bow ? 1.0f + Rand() : (Rand() - 0.5f) * 2.0f)
                + AZ::Vector3(0, 0, 0.05f + 0.15f * Rand());
            d.kind = (fr > 1.0f && Rand() < 0.45f) ? 1 : 0;                     // sheets once it's past the waves' speed
            d.life = 1.2f + 1.4f * Rand();
            m_drops.push_back(d);
        }
        // the mist: fast trains (over ~35 mph) leave a fine spray hanging behind them, carried on their wake
        if (speed > 15.0f && depth > 0.03f)
        {
            const int mist = int(std::min(60.0f, (speed - 15.0f) * 4.0f) * dt * 10.0f);
            for (int k = 0; k < mist && m_drops.size() < MaxDrops; ++k)
            {
                Drop d;
                d.kind = 2;
                d.muddy = muddy;
                d.floor = at.GetZ() - 5.0f;
                d.p = at + side * ((Rand() - 0.5f) * 6.0f) + AZ::Vector3(0, 0, 0.5f + 2.5f * Rand());
                d.v = forward * (speed * (0.15f + 0.2f * Rand())) + side * ((Rand() - 0.5f) * 3.0f) + AZ::Vector3(0, 0, 0.3f + 0.6f * Rand());
                d.life = 2.5f + 2.5f * Rand();
                m_drops.push_back(d);
            }
        }
    }

    void Spray::Step(float dt, const AZ::Vector3& wind)
    {
        for (size_t i = 0; i < m_drops.size();)
        {
            Drop& d = m_drops[i];
            d.age += dt;
            if (d.kind == 2)
            {
                // mist: nearly weightless, slowing to the wind's pace and drifting with it
                d.v += (wind - d.v) * std::min(1.0f, dt * 1.6f) + AZ::Vector3(0, 0, -0.15f * dt);
            }
            else
            {
                // a drop: falling, the air slowing it (more for the fine ones a sheet tears into), the wind pushing it
                const float drag = d.kind == 1 ? 0.9f : 2.2f;   // fine drops lose their speed fast (Dec 5: they sailed out like hairs)
                d.v += AZ::Vector3(0, 0, -G * dt) + (wind - d.v) * std::min(1.0f, drag * dt);
            }
            d.p += d.v * dt;
            if (d.age > d.life || (d.kind != 2 && d.p.GetZ() < d.floor && d.v.GetZ() < 0))
            {
                d = m_drops.back();
                m_drops.pop_back();
                continue;
            }
            ++i;
        }
    }

    void Spray::Draw(AZ::RPI::Scene* scene, const AZ::Vector3& camera, double time)
    {
        AZ::RPI::AuxGeomDrawPtr draw = scene ? AZ::RPI::AuxGeomFeatureProcessorInterface::GetDrawQueueForScene(scene) : nullptr;
        if (!draw)
        {
            m_wakes.clear();
            return;
        }
        AZStd::vector<AZ::Vector3> lines, foam, mist, dots;
        AZStd::vector<AZ::Color> lineCol, foamCol, mistCol, dotCol;
        const auto colour = [](bool muddy, float a) { return muddy ? AZ::Color(0.80f, 0.76f, 0.68f, a) : AZ::Color(0.92f, 0.95f, 0.97f, a); };
        for (const Drop& d : m_drops)
        {
            if ((d.p - camera).GetLengthSq() > 400.0f * 400.0f) continue;
            const float fade = 1.0f - std::clamp((d.age - d.life * 0.6f) / (d.life * 0.4f), 0.0f, 1.0f);
            if (d.kind == 2)
            {
                mist.push_back(d.p);
                mistCol.push_back(colour(d.muddy, 0.10f * fade));
                continue;
            }
            // a slow drop is a bead of water; a fast one (and a sheet) a short streak, what the eye sees of it crossing
            // in a frame
            const float speed2 = d.v.GetLengthSq();
            if (d.kind == 0 && speed2 < 36.0f)
            {
                dots.push_back(d.p);
                dotCol.push_back(colour(d.muddy, 0.8f * fade));
                continue;
            }
            const float len = d.kind == 1 ? 0.05f : 0.025f;
            lines.push_back(d.p);
            lines.push_back(d.p - d.v * len);
            const AZ::Color c = colour(d.muddy, (d.kind == 1 ? 0.95f : 0.85f) * fade);
            lineCol.push_back(c);
            lineCol.push_back(c);
        }
        // the bow wave and the wake: foam on the water's surface. The wave curls up ahead of and round the pilot, highest
        // near Fr 1 (up to twice the depth); behind, the V at its arms' angle: Kelvin's 19.5 deg when slow, wider
        // towards the waves' speed in shallow water, asin(1/Fr) once past it
        for (const Wake& w : m_wakes)
        {
            const float fr = w.speed / std::sqrt(G * std::max(w.depth, 0.02f));
            float half = fr < 1.0f ? 0.34f + (1.25f - 0.34f) * std::pow(std::clamp((fr - 0.4f) / 0.6f, 0.0f, 1.0f), 2.0f)
                                   : std::asin(std::clamp(1.0f / fr, 0.05f, 1.0f));
            half = std::clamp(half, 0.12f, 1.35f);
            const AZ::Vector3 side(-w.forward.GetY(), w.forward.GetX(), 0.0f);
            const float height = std::min(2.0f * w.depth, w.depth * (0.4f + 1.6f * std::min(fr, 1.0f)));
            const float white = std::clamp((fr - 0.5f) / 0.6f, 0.15f, 1.0f);
            // the bow wave: an arc round the pilot, lifted by the wave's height
            const int seg = 16;
            for (int k = 0; k < seg; ++k)
            {
                for (int e = 0; e < 2; ++e)
                {
                    const float a = (float(k + e) / seg - 0.5f) * 2.6f;
                    const float r = 2.2f + 0.4f * std::sin(float(time) * 3.0f + a * 4.0f);
                    const AZ::Vector3 p = w.at + w.forward * (1.6f + r * std::cos(a)) + side * (r * std::sin(a) * 1.3f)
                                        + AZ::Vector3(0, 0, height * std::cos(a * 0.6f) + 0.03f);
                    foam.push_back(p);
                    foamCol.push_back(colour(w.muddy, 0.55f + 0.4f * white));
                }
            }
            // the two arms of the V, fading out behind (longer the faster), broken into the wavelets that make them
            const float length = std::clamp(8.0f + w.speed * 2.5f, 8.0f, 70.0f);
            for (const float s : {-1.0f, 1.0f})
            {
                const AZ::Vector3 arm = (-w.forward * std::cos(half) + side * (s * std::sin(half))).GetNormalized();
                const int n = 24;
                for (int k = 0; k < n; ++k)
                {
                    const float t0 = float(k) / n, t1 = float(k + 1) / n;
                    const float wob0 = 0.25f * std::sin(t0 * 23.0f - float(time) * 2.0f), wob1 = 0.25f * std::sin(t1 * 23.0f - float(time) * 2.0f);
                    const AZ::Vector3 a = w.at + side * (s * 1.6f) + arm * (t0 * length) + side * wob0 + AZ::Vector3(0, 0, 0.03f + height * 0.4f * (1.0f - t0));
                    const AZ::Vector3 b = w.at + side * (s * 1.6f) + arm * (t1 * length) + side * wob1 + AZ::Vector3(0, 0, 0.03f + height * 0.4f * (1.0f - t1));
                    foam.push_back(a);
                    foam.push_back(b);
                    const AZ::Color c = colour(w.muddy, (0.5f + 0.4f * white) * (1.0f - t0));
                    foamCol.push_back(c);
                    foamCol.push_back(colour(w.muddy, (0.5f + 0.4f * white) * (1.0f - t1)));
                }
            }
        }
        m_wakes.clear();
        const auto drawLines = [&draw](const AZStd::vector<AZ::Vector3>& v, const AZStd::vector<AZ::Color>& c, unsigned char size)
        {
            if (v.empty()) return;
            AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
            args.m_verts = v.data();
            args.m_vertCount = uint32_t(v.size());
            args.m_colors = c.data();
            args.m_colorCount = uint32_t(c.size());
            args.m_size = size;
            args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Translucent;
            args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::On;
            args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::Off;
            draw->DrawLines(args);
        };
        drawLines(lines, lineCol, 4);
        drawLines(foam, foamCol, 6);
        if (!dots.empty())
        {
            AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
            args.m_verts = dots.data();
            args.m_vertCount = uint32_t(dots.size());
            args.m_colors = dotCol.data();
            args.m_colorCount = uint32_t(dotCol.size());
            args.m_size = 5;
            args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Translucent;
            args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::On;
            args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::Off;
            draw->DrawPoints(args);
        }
        if (!mist.empty())
        {
            AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
            args.m_verts = mist.data();
            args.m_vertCount = uint32_t(mist.size());
            args.m_colors = mistCol.data();
            args.m_colorCount = uint32_t(mistCol.size());
            args.m_size = 24;
            args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Translucent;
            args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::On;
            args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::Off;
            draw->DrawPoints(args);
        }
    }
}
