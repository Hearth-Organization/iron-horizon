#include "GroundPatch.h"

#include <Atom/RPI.Reflect/Buffer/BufferAssetCreator.h>
#include <Atom/RPI.Reflect/Material/MaterialAsset.h>
#include <Atom/RPI.Reflect/Model/ModelAssetCreator.h>
#include <Atom/RPI.Reflect/Model/ModelLodAssetCreator.h>
#include <Atom/RPI.Reflect/ResourcePoolAssetCreator.h>
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentConstants.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentConstants.h>
#include <AzCore/Asset/AssetManager.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/Math/MathUtils.h>
#include <AzFramework/Components/TransformComponent.h>
#include <AzFramework/Entity/GameEntityContextBus.h>

#include <cmath>
#include <cstdlib>

namespace IronHorizon
{
    namespace
    {
        // which mesh a material is drawn in, and with what surface
        int KindOf(const Sim::Cell& c)
        {
            switch (c.material)
            {
            case Sim::Material::Bedrock:
            case Sim::Material::Rock: return 0;
            case Sim::Material::Gravel: return 1;
            case Sim::Material::Dirt: return c.water > 0.35f ? 8 : 2;
            case Sim::Material::Sand: return c.water > 0.2f ? 9 : 3;
            case Sim::Material::Mud: return 4;
            case Sim::Material::Coal: return 11;
            case Sim::Material::Ore: return 12;
            default:   // snow: slush when wet, icy grey when packed hard
                return c.water > 0.4f ? 7 : (c.density > 330.0f ? 6 : 5);
            }
        }
        const char* const KindMaterial[GroundPatch::Kinds] = {
            "assets/materials/terrainrock.azmaterial", "assets/materials/groundgravel.azmaterial",
            "assets/materials/grounddirt.azmaterial", "assets/materials/groundsand.azmaterial",
            "assets/materials/groundmud.azmaterial", "assets/materials/terrainsnow.azmaterial",
            "assets/materials/terrainsnowpacked.azmaterial", "assets/materials/terrainslush.azmaterial",
            "assets/materials/grounddirtwet.azmaterial", "assets/materials/groundsandwet.azmaterial",
            "assets/materials/lakewater.azmaterial", "assets/materials/coalpile.azmaterial", "assets/materials/orepile.azmaterial"};
        constexpr int WaterKind = 10;

        AZ::Data::AssetId FindAsset(const char* path)
        {
            AZ::Data::AssetId id;
            AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath, path,
                AZ::Data::s_invalidAssetType, false);
            AZ_Warning("IronHorizon", id.IsValid(), "Not found: %s", path);
            return id;
        }

        // One pool for all the patch's vertex and index buffers.
        const AZ::Data::Asset<AZ::RPI::ResourcePoolAsset>& BufferPool()
        {
            static AZ::Data::Asset<AZ::RPI::ResourcePoolAsset> pool;
            if (!pool.GetId().IsValid())
            {
                const AZ::Data::AssetId id = AZ::Uuid::CreateRandom();
                pool = AZ::Data::AssetManager::Instance().CreateAsset(id, azrtti_typeid<AZ::RPI::ResourcePoolAsset>(),
                    AZ::Data::AssetLoadBehavior::PreLoad);
                auto desc = AZStd::make_unique<AZ::RHI::BufferPoolDescriptor>();
                desc->m_bindFlags = AZ::RHI::BufferBindFlags::InputAssembly;
                desc->m_heapMemoryLevel = AZ::RHI::HeapMemoryLevel::Host;
                AZ::RPI::ResourcePoolAssetCreator creator;
                creator.Begin(id);
                creator.SetPoolDescriptor(AZStd::move(desc));
                creator.SetPoolName("IronHorizonGroundPatch");
                creator.End(pool);
            }
            return pool;
        }

        AZ::Data::Asset<AZ::RPI::BufferAsset> MakeBuffer(const void* data, uint32_t count, uint32_t elementSize)
        {
            const AZ::Data::AssetId id = AZ::Uuid::CreateRandom();
            AZ::Data::Asset<AZ::RPI::BufferAsset> asset = AZ::Data::AssetManager::Instance().CreateAsset(id,
                azrtti_typeid<AZ::RPI::BufferAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
            AZ::RHI::BufferDescriptor desc;
            desc.m_bindFlags = AZ::RHI::BufferBindFlags::InputAssembly;
            desc.m_byteCount = uint64_t(count) * elementSize;
            AZ::RPI::BufferAssetCreator creator;
            creator.Begin(id);
            creator.SetPoolAsset(BufferPool());
            creator.SetBuffer(data, desc.m_byteCount, desc);
            creator.SetBufferViewDescriptor(AZ::RHI::BufferViewDescriptor::CreateStructured(0, count, elementSize));
            creator.End(asset);
            return asset;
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

    GroundPatch::GroundPatch(const AZ::Vector3& corner, int nx, int ny, int nz, double cell, bool mountain)
        : m_corner(corner)
        , m_ground(nx, ny, nz, cell)
    {
        if (!mountain) return;   // a yard's: empty till its pile is poured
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

    GroundPatch::~GroundPatch()
    {
        for (AZ::EntityId& id : m_entities)
        {
            if (id.IsValid())
            {
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequests::DestroyGameEntity, id);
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
        // so its sides show the layers, as a cutaway would). Each quad goes in the mesh of the ground it's the face of.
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

        // the quads first, then smooth normals shared at each vertex, then the meshes
        struct Quad { int v[4]; int kind; };
        AZStd::vector<Quad> quads;
        AZStd::vector<AZ::Vector3> vnormal(pos.size(), AZ::Vector3::CreateZero());
        const float cell = float(m_ground.CellSize());
        auto local = [&](const AZ::Vector3& p) { return (p + AZ::Vector3(0.5f)) * cell; };
        auto quad = [&](int v0, int v1, int v2, int v3, const AZ::Vector3& outward, const Sim::Cell& solid)
        {
            if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) return;
            Quad q{{v0, v1, v2, v3}, KindOf(solid)};
            AZ::Vector3 n = (pos[v1] - pos[v0]).Cross(pos[v2] - pos[v0]) + (pos[v2] - pos[v0]).Cross(pos[v3] - pos[v0]);
            if (n.Dot(outward) < 0)
            {
                AZStd::swap(q.v[1], q.v[3]);
                n = -n;
            }
            for (int v : q.v) vnormal[v] += n;
            quads.push_back(q);
        };
        auto solidAt = [&](int i, int j, int k) { return fill(i, j, k) >= 0.5f; };
        for (int k = -1; k < nz; ++k)
            for (int j = -1; j < ny; ++j)
                for (int i = -1; i < nx; ++i)
                {
                    const bool s = solidAt(i, j, k);
                    if (j >= 0 && k >= 0 && s != solidAt(i + 1, j, k))
                    {
                        quad(cube(i, j - 1, k - 1), cube(i, j, k - 1), cube(i, j, k), cube(i, j - 1, k),
                             AZ::Vector3(s ? 1.0f : -1.0f, 0, 0), s ? m_ground.At(i, j, k) : m_ground.At(i + 1, j, k));
                    }
                    if (i >= 0 && k >= 0 && s != solidAt(i, j + 1, k))
                    {
                        quad(cube(i - 1, j, k - 1), cube(i, j, k - 1), cube(i, j, k), cube(i - 1, j, k),
                             AZ::Vector3(0, s ? 1.0f : -1.0f, 0), s ? m_ground.At(i, j, k) : m_ground.At(i, j + 1, k));
                    }
                    if (i >= 0 && j >= 0 && s != solidAt(i, j, k + 1))
                    {
                        // a thin layer lying on top (snow pressed thin, a dusting) is what you see there
                        const Sim::Cell* face = s ? &m_ground.At(i, j, k) : &m_ground.At(i, j, k + 1);
                        // (looking up through thin partial layers to the topmost: snow on a part-full dirt cell)
                        for (int up = k + 1; s && up < nz && up <= k + 3; ++up)
                        {
                            const Sim::Cell& above = m_ground.At(i, j, up);
                            if (above.material == Sim::Material::Air || above.fill <= 0.02f) break;
                            face = &above;
                        }
                        quad(cube(i - 1, j - 1, k), cube(i, j - 1, k), cube(i, j, k), cube(i - 1, j, k),
                             AZ::Vector3(0, 0, s ? 1.0f : -1.0f), *face);
                    }
                }
        for (AZ::Vector3& n : vnormal) n.NormalizeSafe();

        MeshData meshes[Kinds];
        // the water: a flat top over each column it stands more than ~1/8 in deep on, at its level
        {
            MeshData& m = meshes[WaterKind];
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i)
                {
                    const double w = m_ground.SurfaceWater(i, j);
                    if (w < 0.003) continue;
                    const float z = float(m_ground.Surface(i, j) + w);
                    const uint32_t base = uint32_t(m.positions.size() / 3);
                    for (const auto& c : {AZStd::pair<int, int>{0, 0}, {1, 0}, {1, 1}, {0, 1}})
                    {
                        const float x = (i + c.first) * cell, y = (j + c.second) * cell;
                        m.positions.insert(m.positions.end(), {x, y, z});
                        m.normals.insert(m.normals.end(), {0.0f, 0.0f, 1.0f});
                        m.tangents.insert(m.tangents.end(), {1.0f, 0.0f, 0.0f, 1.0f});
                        m.bitangents.insert(m.bitangents.end(), {0.0f, 1.0f, 0.0f});
                        m.uvs.insert(m.uvs.end(), {x / 8.0f, y / 8.0f});
                    }
                    m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
                }
        }
        for (const Quad& q : quads)
        {
            MeshData& m = meshes[q.kind];
            // project the texture from the side the face looks most toward (2 m a repeat, set in the material)
            AZ::Vector3 fn = vnormal[q.v[0]] + vnormal[q.v[1]] + vnormal[q.v[2]] + vnormal[q.v[3]];
            const float ax = std::fabs(fn.GetX()), ay = std::fabs(fn.GetY()), az = std::fabs(fn.GetZ());
            const AZ::Vector3 uAxis = az >= ax && az >= ay ? AZ::Vector3(1, 0, 0) : (ax >= ay ? AZ::Vector3(0, 1, 0) : AZ::Vector3(1, 0, 0));
            const AZ::Vector3 vAxis = az >= ax && az >= ay ? AZ::Vector3(0, 1, 0) : AZ::Vector3(0, 0, 1);
            const uint32_t base = uint32_t(m.positions.size() / 3);
            for (int v : q.v)
            {
                const AZ::Vector3 p = local(pos[v]);
                const AZ::Vector3& n = vnormal[v];
                AZ::Vector3 t = (uAxis - n * n.Dot(uAxis)).GetNormalizedSafe();
                AZ::Vector3 b = n.Cross(t);
                if (b.Dot(vAxis) < 0) b = -b;
                m.positions.insert(m.positions.end(), {p.GetX(), p.GetY(), p.GetZ()});
                m.normals.insert(m.normals.end(), {n.GetX(), n.GetY(), n.GetZ()});
                m.tangents.insert(m.tangents.end(), {t.GetX(), t.GetY(), t.GetZ(), 1.0f});
                m.bitangents.insert(m.bitangents.end(), {b.GetX(), b.GetY(), b.GetZ()});
                m.uvs.insert(m.uvs.end(), {p.Dot(uAxis), p.Dot(vAxis)});
            }
            m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        for (int kind = 0; kind < Kinds; ++kind)
        {
            Upload(kind, meshes[kind]);
        }
        ++m_builds;
        m_dirty = false;
    }

    void GroundPatch::Upload(int kind, const MeshData& mesh)
    {
        AZ::EntityId& id = m_entities[kind];
        if (mesh.indices.empty())
        {
            if (id.IsValid())
            {
                AZ::Render::MeshComponentRequestBus::Event(id, &AZ::Render::MeshComponentRequests::SetVisibility, false);
            }
            return;
        }
        if (!id.IsValid())
        {
            AZ::Entity* e = nullptr;
            AzFramework::GameEntityContextRequestBus::BroadcastResult(e, &AzFramework::GameEntityContextRequests::CreateGameEntity,
                "Real ground");
            if (!e)
            {
                return;
            }
            if (e->GetState() == AZ::Entity::State::Constructed) e->Init();
            if (e->GetState() == AZ::Entity::State::Active) e->Deactivate();
            e->CreateComponent<AzFramework::TransformComponent>();
            e->CreateComponent(AZ::Render::MeshComponentTypeId);
            e->CreateComponent(AZ::Render::MaterialComponentTypeId);
            e->Activate();
            id = e->GetId();
            AZ::TransformBus::Event(id, &AZ::TransformBus::Events::SetWorldTM, AZ::Transform::CreateTranslation(m_corner));
            AZ::Render::MaterialComponentRequestBus::Event(id, &AZ::Render::MaterialComponentRequests::SetMaterialAssetIdOnDefaultSlot,
                FindAsset(KindMaterial[kind]));
        }
        const uint32_t verts = uint32_t(mesh.positions.size() / 3), count = uint32_t(mesh.indices.size());
        AZ::Aabb box = AZ::Aabb::CreateNull();
        for (uint32_t v = 0; v < verts; ++v)
        {
            box.AddPoint(AZ::Vector3(mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2]));
        }
        const AZ::Data::AssetId lodId = AZ::Uuid::CreateRandom();
        AZ::Data::Asset<AZ::RPI::ModelLodAsset> lod = AZ::Data::AssetManager::Instance().CreateAsset(lodId,
            azrtti_typeid<AZ::RPI::ModelLodAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelLodAssetCreator lodCreator;
        lodCreator.Begin(lodId);
        lodCreator.BeginMesh();
        lodCreator.SetMeshAabb(box);
        lodCreator.SetMeshMaterialSlot(0);
        lodCreator.SetMeshIndexBuffer({MakeBuffer(mesh.indices.data(), count, sizeof(uint32_t)),
                                       AZ::RHI::BufferViewDescriptor::CreateTyped(0, count, AZ::RHI::Format::R32_UINT)});
        auto stream = [&](const char* semantic, const AZStd::vector<float>& data, uint32_t floats, AZ::RHI::Format format)
        {
            lodCreator.AddMeshStreamBuffer(AZ::RHI::ShaderSemantic(AZ::Name(semantic)), AZ::Name(),
                {MakeBuffer(data.data(), verts, floats * sizeof(float)), AZ::RHI::BufferViewDescriptor::CreateTyped(0, verts, format)});
        };
        stream("POSITION", mesh.positions, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("NORMAL", mesh.normals, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("TANGENT", mesh.tangents, 4, AZ::RHI::Format::R32G32B32A32_FLOAT);
        stream("BITANGENT", mesh.bitangents, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("UV", mesh.uvs, 2, AZ::RHI::Format::R32G32_FLOAT);
        lodCreator.EndMesh();
        lodCreator.End(lod);

        const AZ::Data::AssetId modelId = AZ::Uuid::CreateRandom();
        AZ::Data::Asset<AZ::RPI::ModelAsset> model = AZ::Data::AssetManager::Instance().CreateAsset(modelId,
            azrtti_typeid<AZ::RPI::ModelAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelAssetCreator modelCreator;
        modelCreator.Begin(modelId);
        modelCreator.SetName(AZStd::string::format("RealGround%d_%d", kind, m_builds));
        AZ::RPI::ModelMaterialSlot slot;
        slot.m_stableId = 0;
        slot.m_displayName = AZ::Name("ground");
        slot.m_defaultMaterialAsset = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::MaterialAsset>(
            FindAsset(KindMaterial[kind]), AZ::Data::AssetLoadBehavior::PreLoad);
        modelCreator.AddMaterialSlot(slot);
        modelCreator.AddLodAsset(AZStd::move(lod));
        modelCreator.End(model);
        AZ::Render::MeshComponentRequestBus::Event(id, &AZ::Render::MeshComponentRequests::SetModelAsset, model);
        AZ::Render::MeshComponentRequestBus::Event(id, &AZ::Render::MeshComponentRequests::SetVisibility, true);
    }

    void GroundPatch::Weather(float rain, float dt)
    {
        if (rain > 0.0f) m_ground.Rain(double(rain) * dt);
        if (m_spring > 0.0)
        {
            const double cell = m_ground.CellSize();
            m_ground.AddWater(m_springI, m_springJ, m_spring * dt / (cell * cell));
        }
        m_flowDue += dt;
        if (m_flowDue < 0.25f) return;
        const double mass = m_ground.Mass();
        m_ground.FlowStep(m_flowDue);
        m_flowDue = 0.0f;
        // redraw when the ground moved, or a couple of times a second while there's water on it
        if (std::fabs(m_ground.Mass() - mass) > 0.5) { m_dirty = true; m_resting = false; }
        m_sinceWaterBuild += 0.25f;
        if (m_ground.WaterVolume() > 0.01 && m_sinceWaterBuild >= 0.5f) { m_dirty = true; m_sinceWaterBuild = 0.0f; }
    }

    void GroundPatch::Update(float dt)
    {
        m_sinceBuild += dt;
        // while it's sliding, a new mesh a few times a second is plenty to watch it move
        if (m_dirty && m_sinceBuild >= 0.25f)
        {
            m_sinceBuild = 0;
            Rebuild();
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
            // the whole patch, or [x y half-size] of it
            int i0 = 0, i1 = nx - 1, j0 = 0, j1 = ny - 1;
            if (args.size() >= 3)
            {
                const int i = ix(arg(1, mid)), j = jy(arg(2, mid)), half = int(arg(3, 2.0) / cell);
                i0 = i - half; i1 = i + half; j0 = j - half; j1 = j + half;
            }
            m_ground.Wet(i0, i1, j0, j1, arg(0, 1.0), false);
            said = AZStd::string::format("wetted to %.0f%%", arg(0, 1.0) * 100);
        }
        else if (name == "ih_stream")
        {
            // ih_stream <gallons a second> [x y]: a stream running onto the patch there (0 stops it), to watch it cut
            m_spring = arg(0, 2.5) * 0.003785;   // US gallons to m^3
            m_springI = ix(arg(1, nx * cell - cell)); m_springJ = jy(arg(2, mid));
            said = AZStd::string::format("a stream of %.1f gallons a second runs in", arg(0, 2.5));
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

// The forest streamer is built with this file until a reconfigure adds Forest.cpp to ironhorizon_files.cmake.
#include "Forest.cpp"
