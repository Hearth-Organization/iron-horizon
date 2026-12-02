#include "GroundPatch.h"

#include <Atom/RPI.Public/AuxGeom/AuxGeomDraw.h>
#include <Atom/RPI.Public/AuxGeom/AuxGeomFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Scene.h>
#include <AzCore/Math/MathUtils.h>

#include <cmath>
#include <cstdlib>

namespace IronHorizon
{
    namespace
    {
        AZ::Color MaterialColour(const Sim::Cell& c)
        {
            AZ::Color base(0.5f, 0.5f, 0.5f, 1.0f);
            switch (c.material)
            {
            case Sim::Material::Bedrock: base = AZ::Color(0.30f, 0.29f, 0.28f, 1.0f); break;
            case Sim::Material::Rock: base = AZ::Color(0.42f, 0.40f, 0.38f, 1.0f); break;
            case Sim::Material::Gravel: base = AZ::Color(0.56f, 0.54f, 0.50f, 1.0f); break;
            case Sim::Material::Dirt: base = AZ::Color(0.36f, 0.26f, 0.17f, 1.0f); break;
            case Sim::Material::Sand: base = AZ::Color(0.80f, 0.70f, 0.50f, 1.0f); break;
            case Sim::Material::Mud: base = AZ::Color(0.24f, 0.18f, 0.12f, 1.0f); break;
            case Sim::Material::Snow:
            {
                // packed snow goes greyer and a little blue
                const float packed = AZ::GetClamp((c.density - 100.0f) / 500.0f, 0.0f, 1.0f);
                base = AZ::Color(0.93f - 0.15f * packed, 0.95f - 0.12f * packed, 0.99f - 0.06f * packed, 1.0f);
                break;
            }
            default: break;
            }
            const float wet = 1.0f - 0.35f * c.water;   // wet ground is darker
            return AZ::Color(base.GetR() * wet, base.GetG() * wet, base.GetB() * wet, 1.0f);
        }

        bool ParseMaterial(const AZStd::string& name, Sim::Material& out)
        {
            for (int m = 1; m < int(Sim::Material::Count); ++m)
            {
                if (name == Sim::Info(Sim::Material(m)).name)
                {
                    out = Sim::Material(m);
                    return true;
                }
            }
            return false;
        }
    }

    GroundPatch::GroundPatch(const AZ::Vector3& corner, int nx, int ny, int nz, double cell)
        : m_corner(corner)
        , m_ground(nx, ny, nz, cell)
    {
        // A slice of mountain ground: bedrock, then undisturbed dirt, a skin of snow on top.
        m_ground.FillTo(1.0, Sim::Material::Bedrock);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
                for (int k = 0; k < nz; ++k)
                {
                    const double z = (k + 0.5) * cell;
                    Sim::Cell& c = m_ground.At(i, j, k);
                    if (c.material != Sim::Material::Air) continue;
                    if (z < 2.5)
                    {
                        c = Sim::Cell{Sim::Material::Dirt, 1.0f, 0.1f, float(Sim::Info(Sim::Material::Dirt).density), 1.0f};
                    }
                    else if (z < 2.8)
                    {
                        c = Sim::Cell{Sim::Material::Snow, 1.0f, 0.0f, 250.0f, 0.6f};
                    }
                }
    }

    AZ::Vector3 GroundPatch::Centre() const
    {
        const float c = float(m_ground.CellSize());
        return m_corner + AZ::Vector3(m_ground.NX() * c * 0.5f, m_ground.NY() * c * 0.5f, 2.8f);
    }

    void GroundPatch::Step(int passes)
    {
        if (m_resting)
        {
            return;
        }
        const int used = m_ground.Settle(passes);
        if (used > 0)
        {
            m_dirty = true;
        }
        if (used < passes)
        {
            m_resting = true;   // at rest: nothing to do till the next pour or dig
        }
    }

    void GroundPatch::Rebuild()
    {
        // Surface nets over the cells' fill: a vertex in every cube of cell centres the surface passes through, a quad
        // across every pair of neighbouring cells where one is ground and the other air (outside the block is air,
        // so its sides show the layers, as a cutaway would).
        const int nx = m_ground.NX(), ny = m_ground.NY(), nz = m_ground.NZ();
        auto fill = [&](int i, int j, int k) -> float
        {
            if (i < 0 || j < 0 || k < 0 || i >= nx || j >= ny || k >= nz) return 0.0f;
            const Sim::Cell& c = m_ground.At(i, j, k);
            return c.material == Sim::Material::Air ? 0.0f : c.fill;
        };
        const int cx = nx + 1, cy = ny + 1, cz = nz + 1;
        AZStd::vector<int> vid(size_t(cx) * cy * cz, -1);
        AZStd::vector<AZ::Vector3> pos;
        static const int corner[8][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}};
        static const int edge[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (int c = -1; c < nz; ++c)
            for (int b = -1; b < ny; ++b)
                for (int a = -1; a < nx; ++a)
                {
                    float f[8];
                    int inside = 0;
                    for (int n = 0; n < 8; ++n)
                    {
                        f[n] = fill(a + corner[n][0], b + corner[n][1], c + corner[n][2]);
                        inside += f[n] >= 0.5f;
                    }
                    if (inside == 0 || inside == 8) continue;
                    AZ::Vector3 sum = AZ::Vector3::CreateZero();
                    int count = 0;
                    for (const auto& e : edge)
                    {
                        const float f0 = f[e[0]], f1 = f[e[1]];
                        if ((f0 >= 0.5f) == (f1 >= 0.5f)) continue;
                        const float t = (0.5f - f0) / (f1 - f0);
                        const AZ::Vector3 p0(float(a + corner[e[0]][0]), float(b + corner[e[0]][1]), float(c + corner[e[0]][2]));
                        const AZ::Vector3 p1(float(a + corner[e[1]][0]), float(b + corner[e[1]][1]), float(c + corner[e[1]][2]));
                        sum += p0 + (p1 - p0) * t;
                        ++count;
                    }
                    vid[size_t((c + 1) * cy + (b + 1)) * cx + (a + 1)] = int(pos.size());
                    pos.push_back(sum / float(count));
                }
        auto cube = [&](int a, int b, int c) { return vid[size_t((c + 1) * cy + (b + 1)) * cx + (a + 1)]; };

        const float cell = float(m_ground.CellSize());
        const AZ::Vector3 sun = m_litFrom.IsZero() ? AZ::Vector3(0.3f, -0.4f, 0.87f).GetNormalized() : m_litFrom;
        m_verts.clear();
        m_colours.clear();
        auto world = [&](const AZ::Vector3& p) { return m_corner + (p + AZ::Vector3(0.5f)) * cell; };
        auto quad = [&](int v0, int v1, int v2, int v3, const AZ::Vector3& outward, const Sim::Cell& solid)
        {
            if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) return;
            AZ::Vector3 q[4] = {world(pos[v0]), world(pos[v1]), world(pos[v2]), world(pos[v3])};
            AZ::Vector3 n = (q[1] - q[0]).Cross(q[2] - q[0]) + (q[2] - q[0]).Cross(q[3] - q[0]);
            if (n.Dot(outward) < 0)
            {
                AZStd::swap(q[1], q[3]);
                n = -n;
            }
            n.NormalizeSafe();
            const float light = 0.32f + 0.68f * AZ::GetMax(0.0f, n.Dot(sun)) + 0.08f * n.GetZ();
            AZ::Color col = MaterialColour(solid);
            col = AZ::Color(col.GetR() * light, col.GetG() * light, col.GetB() * light, 1.0f);
            const int order[6] = {0, 1, 2, 0, 2, 3};
            for (int o : order)
            {
                m_verts.push_back(q[o]);
                m_colours.push_back(col);
            }
        };
        auto solidAt = [&](int i, int j, int k) { return fill(i, j, k) >= 0.5f; };
        for (int k = -1; k < nz; ++k)
            for (int j = -1; j < ny; ++j)
                for (int i = -1; i < nx; ++i)
                {
                    const bool s = solidAt(i, j, k);
                    // x edge to (i+1, j, k): the four cubes round it
                    if (j >= 0 && k >= 0 && s != solidAt(i + 1, j, k))
                    {
                        const Sim::Cell& solid = s ? m_ground.At(i, j, k) : m_ground.At(i + 1, j, k);
                        quad(cube(i, j - 1, k - 1), cube(i, j, k - 1), cube(i, j, k), cube(i, j - 1, k),
                             AZ::Vector3(s ? 1.0f : -1.0f, 0, 0), solid);
                    }
                    if (i >= 0 && k >= 0 && s != solidAt(i, j + 1, k))
                    {
                        const Sim::Cell& solid = s ? m_ground.At(i, j, k) : m_ground.At(i, j + 1, k);
                        quad(cube(i - 1, j, k - 1), cube(i, j, k - 1), cube(i, j, k), cube(i - 1, j, k),
                             AZ::Vector3(0, s ? 1.0f : -1.0f, 0), solid);
                    }
                    if (i >= 0 && j >= 0 && s != solidAt(i, j, k + 1))
                    {
                        const Sim::Cell& solid = s ? m_ground.At(i, j, k) : m_ground.At(i, j, k + 1);
                        quad(cube(i - 1, j - 1, k), cube(i, j - 1, k), cube(i, j, k), cube(i - 1, j, k),
                             AZ::Vector3(0, 0, s ? 1.0f : -1.0f), solid);
                    }
                }
        m_dirty = false;
    }

    void GroundPatch::Draw(AZ::RPI::Scene* scene, const AZ::Vector3& sun)
    {
        if (!scene)
        {
            return;
        }
        if (sun.GetDistance(m_litFrom) > 0.02f)
        {
            m_litFrom = sun;
            m_dirty = true;
        }
        if (m_dirty)
        {
            Rebuild();
        }
        if (m_verts.empty())
        {
            return;
        }
        if (AZ::RPI::AuxGeomDrawPtr draw = AZ::RPI::AuxGeomFeatureProcessorInterface::GetDrawQueueForScene(scene))
        {
            AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
            args.m_verts = m_verts.data();
            args.m_vertCount = uint32_t(m_verts.size());
            args.m_colors = m_colours.data();
            args.m_colorCount = uint32_t(m_colours.size());
            args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Opaque;
            args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::On;
            args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::On;
            draw->DrawTriangles(args);
        }
    }

    AZStd::string GroundPatch::Command(const AZStd::string& name, const AZStd::vector<AZStd::string>& args)
    {
        const double cell = m_ground.CellSize();
        const int nx = m_ground.NX(), ny = m_ground.NY();
        auto arg = [&](size_t n, double fallback) { return args.size() > n ? std::atof(args[n].c_str()) : fallback; };
        auto ix = [&](double metres) { return AZ::GetClamp(int(metres / cell), 0, nx - 1); };
        auto jy = [&](double metres) { return AZ::GetClamp(int(metres / cell), 0, ny - 1); };
        const double mid = nx * cell * 0.5;
        AZStd::string said;
        if (name == "ih_pour")
        {
            Sim::Material m = Sim::Material::Dirt;
            if (!args.empty() && !ParseMaterial(args[0], m))
            {
                return "ih_pour: no such material (gravel, dirt, sand, mud, snow, rock)";
            }
            const double volume = arg(1, 2.0);
            const int i = ix(arg(2, mid)), j = jy(arg(3, mid));
            m_ground.Pour(i, j, m, volume, false);
            said = AZStd::string::format("poured %.1f m3 of %s", volume, Sim::Info(m).name);
        }
        else if (name == "ih_dig")
        {
            const int i = ix(arg(0, mid)), j = jy(arg(1, mid));
            const double radius = arg(2, 1.0);
            const double top = m_ground.Surface(i, j) / cell;
            const double kg = m_ground.Dig(i + 0.5, j + 0.5, top - radius / cell * 0.4, radius, false);
            said = AZStd::string::format("dug out %.0f kg", kg);
        }
        else if (name == "ih_wet")
        {
            m_ground.Wet(0, nx - 1, 0, ny - 1, arg(0, 1.0), false);
            said = AZStd::string::format("wetted to %.0f%%", arg(0, 1.0) * 100);
        }
        else if (name == "ih_press")
        {
            const double kpa = arg(0, 100.0);
            const int i = ix(arg(1, mid)), j = jy(arg(2, mid));
            const int half = int(arg(3, 1.0) / cell);
            m_ground.Press(i - half, i + half, j - half, j + half, kpa * 1000.0, false);
            said = AZStd::string::format("pressed with %.0f kPa", kpa);
        }
        Changed();
        return said;
    }
}
