#include "GroundPatch.h"

#include <Atom/RPI.Public/Buffer/Buffer.h>
#include <Atom/RPI.Public/Model/Model.h>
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
#include <AzCore/std/algorithm.h>
#include <AzCore/std/sort.h>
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

    namespace
    {
        // A mesh rebuilt while it's on screen goes to a second, hidden entity first and is shown only once its model
        // is loaded, in the same frame as the old one is hidden: setting a new model on the shown entity left a frame
        // or more with nothing drawn (the piles, loads, dust and steam flickered as they changed).
        AZ::EntityId MakeMeshEntity(const char* name, const AZ::Transform& tm, const AZ::Data::AssetId& material)
        {
            AZ::Entity* e = nullptr;
            AzFramework::GameEntityContextRequestBus::BroadcastResult(e, &AzFramework::GameEntityContextRequests::CreateGameEntity, name);
            if (!e) return AZ::EntityId();
            if (e->GetState() == AZ::Entity::State::Constructed) e->Init();
            if (e->GetState() == AZ::Entity::State::Active) e->Deactivate();
            e->CreateComponent<AzFramework::TransformComponent>();
            e->CreateComponent(AZ::Render::MeshComponentTypeId);
            e->CreateComponent(AZ::Render::MaterialComponentTypeId);
            e->Activate();
            const AZ::EntityId id = e->GetId();
            AZ::TransformBus::Event(id, &AZ::TransformBus::Events::SetWorldTM, tm);
            AZ::Render::MaterialComponentRequestBus::Event(id, &AZ::Render::MaterialComponentRequests::SetMaterialAssetIdOnDefaultSlot, material);
            return id;
        }

        void Show(const AZ::EntityId& id, bool on)
        {
            if (id.IsValid()) AZ::Render::MeshComponentRequestBus::Event(id, &AZ::Render::MeshComponentRequests::SetVisibility, on);
        }

        // the new model onto the back entity, hidden until it's ready
        void SwapIn(AZ::EntityId& back, AZ::Data::AssetId& pending, const AZ::Data::Asset<AZ::RPI::ModelAsset>& model)
        {
            AZ::Render::MeshComponentRequestBus::Event(back, &AZ::Render::MeshComponentRequests::SetModelAsset, model);
            Show(back, false);
            pending = model.GetId();
        }

        // once the back entity's model is loaded: show it, hide the old, and they change places
        void Settle(AZ::EntityId& front, AZ::EntityId& back, AZ::Data::AssetId& pending)
        {
            if (!pending.IsValid() || !back.IsValid()) return;
            AZ::Data::Instance<AZ::RPI::Model> model;
            AZ::Render::MeshComponentRequestBus::EventResult(model, back, &AZ::Render::MeshComponentRequests::GetModel);
            if (!model || model->GetModelAsset().GetId() != pending) return;
            Show(back, true);
            Show(front, false);
            AZStd::swap(front, back);
            pending = AZ::Data::AssetId();
        }
    }

    GroundPatch::~GroundPatch()
    {
        for (AZ::EntityId& id : m_back)
            if (id.IsValid())
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequests::DestroyGameEntity, id);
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

    namespace { int s_uploads = 0; AZ::Vector3 s_camera = AZ::Vector3::CreateZero(); }
    int GroundPatch::Uploads() { return s_uploads; }
    void GroundPatch::SetCamera(const AZ::Vector3& camera) { s_camera = camera; }

    void GroundPatch::Upload(int kind, const MeshData& mesh)
    {
        // the same mesh as last time (most of a patch's kinds don't change when one does, and a few wet or snowed-on
        // cells set the whole patch to be redrawn): nothing to send. A new model costs the renderer far more than
        // the hash does
        uint64_t hash = 1469598103934665603ull ^ mesh.indices.size();
        auto mix = [&](const void* data, size_t bytes)
        {
            const uint8_t* p = static_cast<const uint8_t*>(data);
            for (size_t b = 0; b < bytes; ++b) hash = (hash ^ p[b]) * 1099511628211ull;
        };
        mix(mesh.positions.data(), mesh.positions.size() * sizeof(float));
        mix(mesh.uvs.data(), mesh.uvs.size() * sizeof(float));
        if (hash == m_sentHash[kind] && (mesh.indices.empty() || m_entities[kind].IsValid())) return;
        m_sentHash[kind] = hash;
        ++s_uploads;
        AZ::EntityId& id = m_entities[kind];
        if (mesh.indices.empty())
        {
            Show(id, false);
            Show(m_back[kind], false);
            m_pending[kind] = AZ::Data::AssetId();
            return;
        }
        const AZ::Transform tm = m_placed ? m_place : AZ::Transform::CreateTranslation(m_corner);
        if (!id.IsValid()) id = MakeMeshEntity("Real ground", tm, FindAsset(KindMaterial[kind]));
        if (!m_back[kind].IsValid()) m_back[kind] = MakeMeshEntity("Real ground", tm, FindAsset(KindMaterial[kind]));
        if (!id.IsValid() || !m_back[kind].IsValid()) return;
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
        SwapIn(m_back[kind], m_pending[kind], model);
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

    void GroundPatch::Place(const AZ::Transform& tm)
    {
        m_placed = true;
        m_place = tm;
        for (AZ::EntityId& id : m_entities)
            if (id.IsValid()) AZ::TransformBus::Event(id, &AZ::TransformBus::Events::SetWorldTM, tm);
        for (AZ::EntityId& id : m_back)
            if (id.IsValid()) AZ::TransformBus::Event(id, &AZ::TransformBus::Events::SetWorldTM, tm);
    }

    void GroundPatch::Update(float dt)
    {
        for (int kind = 0; kind < Kinds; ++kind) Settle(m_entities[kind], m_back[kind], m_pending[kind]);
        m_sinceBuild += dt;
        // while it's sliding, a new mesh a few times a second is plenty to watch it move; far from the eye (over half a
        // mile), once every 10 s is plenty
        const AZ::Vector3 at = m_placed ? m_place.GetTranslation() : m_corner;
        const bool far = s_camera.GetDistanceSq(at) > 800.0f * 800.0f;
        if (m_dirty && m_sinceBuild >= (far ? AZ::GetMax(m_rebuildEvery, 10.0f) : m_rebuildEvery))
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

// The dust (Dust.h), here for this file's mesh helpers until a reconfigure.
#include "Dust.h"
namespace IronHorizon
{
    namespace
    {
        // (puffs baked from 3D billows, lit by the sun through their normal maps: Tools/make_exhaust.py)
        const char* const DustMaterial[Dust::Kinds] = {"assets/materials/puffcoal.azmaterial", "assets/materials/puffstone.azmaterial",
                                                      "assets/materials/puffore.azmaterial", "assets/materials/puffsteam.azmaterial",
                                                      "assets/materials/puffsmoke.azmaterial"};
        // particle density (g/cm^3) of each kind's dust: bituminous coal, granite, iron ore (hematite) (and the exhaust's)
        constexpr float DustRho[Dust::Kinds] = {1.4f, 2.65f, 5.0f, 1.0f, 1.8f};
        // the water air can hold, kg per kg of dry air, at temperature c (Magnus over water, sea-level pressure)
        float SaturationRatio(float c)
        {
            const float e = 610.94f * std::exp(17.625f * c / (c + 243.04f));   // Pa
            return 0.622f * e / AZ::GetMax(101325.0f - e, 1000.0f);
        }
        // light stopped per kg: the droplets a steam plume condenses into as it mixes fast are fine, about 2 microns
        // (3Q / 2 rho d, Q about 2): ~1,500 m^2 a kg (a cloud's 10 micron drops would be 300); coal-fire soot,
        // mostly fine carbon with some char, ~2,500 (pure soot is ~8,000)
        constexpr float WaterSigma = 1500.0f, SootSigma = 2500.0f;
    }

    Dust::~Dust()
    {
        for (AZ::EntityId& id : m_back)
            if (id.IsValid())
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequests::DestroyGameEntity, id);
        for (AZ::EntityId& id : m_entities)
            if (id.IsValid())
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequests::DestroyGameEntity, id);
    }

    float Dust::Rand()
    {
        m_seed = m_seed * 1664525u + 1013904223u;
        return float(m_seed >> 8) / float(1u << 24);
    }

    double Dust::Airborne() const
    {
        double kg = 0;
        for (const Puff& p : m_puffs) kg += p.mass;
        return kg;
    }

    void Dust::Drop(Kind kind, const AZ::Vector3& at, double tonnes, float drop, float spread, float wind, float moisture)
    {
        if (tonnes <= 0) return;
        // AP-42 13.2.4 batch drop (kg a tonne; U m/s, M %), and more the farther it falls (an estimate: the factor
        // goes with the square root of the fall, a half for a plugged chute to about three for a 10 m stacker drop)
        const double U = AZ::GetMax(0.5, double(wind)), M = AZ::GetClamp(double(moisture), 0.25, 30.0);
        const double base = 0.0016 * std::pow(U / 2.2, 1.3) / std::pow(M / 2.0, 1.4);
        const double fall = AZ::GetClamp(std::sqrt(AZ::GetMax(0.1, double(drop))), 0.5, 3.5);
        // three sizes: the coarse that's most of what's seen (75 microns), the middle (20), the fine haze (5)
        const double kg[3] = {1.5 * 0.74 * base * tonnes * fall, (0.74 - 0.35) * base * tonnes * fall, 0.35 * base * tonnes * fall};
        const float D[3] = {75.0f, 20.0f, 5.0f};
        // a puff for every so much dust, a few a second from a steady pour at most
        m_carry[kind] += float((kg[0] + kg[1] + kg[2]) / 0.004);
        int puffs = int(m_carry[kind]);
        m_carry[kind] -= float(puffs);
        puffs = AZ::GetMin(puffs, 6);
        for (int n = 0; n < puffs && m_puffs.size() < MaxPuffs; ++n)
        {
            const int size = Rand() < 0.55f ? 0 : (Rand() < 0.6f ? 1 : 2);
            Puff p;
            p.kind = kind;
            const float a = Rand() * 6.2832f, rr = spread * 0.5f * std::sqrt(Rand());
            p.p = at + AZ::Vector3(std::cos(a) * rr, std::sin(a) * rr, 0.1f + Rand() * 0.3f);
            // the air the load drives out where it lands throws the dust up and out (faster the farther it fell)
            const float puff = 0.6f + 0.5f * float(fall);
            p.v = AZ::Vector3(std::cos(a) * puff * (0.4f + Rand()), std::sin(a) * puff * (0.4f + Rand()), puff * (0.5f + Rand()));
            p.r = 0.35f + 0.3f * Rand();
            p.mass = float(kg[size] / AZ::GetMax(1.0, double(puffs)) * (puffs > 0 ? 1.0 : 0.0));
            if (p.mass <= 0) continue;
            const float rho = DustRho[kind];
            p.settle = 0.003f * rho * D[size] * D[size] / 100.0f;            // Stokes, m/s
            p.sigma = 3.0f * 2.0f / (2.0f * rho * 1000.0f * D[size] * 1.0e-6f);   // m^2 a kg
            p.life = size == 0 ? 25.0f : (size == 1 ? 90.0f : 240.0f);
            p.rot = Rand() * 6.2832f;
            p.floor = at.GetZ() - 4.0f;   // about the ground under a car's rim (coarse dust that gets there has settled out)
            m_puffs.push_back(p);
        }
    }

    void Dust::Exhaust(const AZ::Vector3& at, const AZ::Vector3& vel, float jet, double steam, double gas, double soot,
                       float airC, float rh)
    {
        if (m_puffs.size() >= MaxPuffs || !(steam + gas > 0) || !std::isfinite(steam + gas + soot) || !std::isfinite(jet) ||
            !std::isfinite(at.GetX() + at.GetY() + at.GetZ()) || !std::isfinite(vel.GetX() + vel.GetY() + vel.GetZ()))
            return;
        // a beat leaves as a cluster of billows (a starting jet rolls up into a puff with lumps on it): a few puffs,
        // each with a share of the beat and a little of its own way, so the column is lumpy and never two alike
        // (fewer when the air is already full of them: a hard-working engine on a cold day leaves minutes of trail)
        int billows = jet > 30.0f ? 7 : (jet > 8.0f ? 5 : 3);
        if (m_puffs.size() > MaxPuffs / 2) billows = AZ::GetMin(billows, 3);
        if (m_puffs.size() > MaxPuffs * 3 / 4) billows = 1;
        for (int b = 0; b < billows && m_puffs.size() < MaxPuffs; ++b)
        {
            const float share = 1.0f / float(billows);
            Puff p;
            p.exhaust = true;
            p.kind = Steam;
            p.p = at + AZ::Vector3((Rand() - 0.5f) * 0.3f, (Rand() - 0.5f) * 0.3f, Rand() * 0.4f);
            // it leaves with the engine's speed and the blast's; the jet law below slows it (Step)
            p.v = vel + AZ::Vector3((Rand() - 0.5f) * 0.12f * jet, (Rand() - 0.5f) * 0.12f * jet, jet * (0.75f + 0.5f * Rand()));
            p.jet0 = p.v;
            // as big as the gas it is: exhaust steam at about 105 C is 0.58 kg a cubic metre, the fire's gas at 300 C
            // about 0.6; a hard-worked engine's beat is a big lump of steam, a light one a wisp
            const float own = (float(steam) / 0.58f + float(gas) / 0.6f) * share;
            p.r = p.r0 = AZ::GetMax(0.28f, std::cbrt(own * 0.2387f)) * (0.85f + 0.3f * Rand());
            p.own = float(steam + gas) * share;   // its own mass, kg (the jet entrains air in proportion to it)
            // how far the jet's own widening goes: the blast shoots higher and spreads further working hard
            p.reach = 8.0f + 14.0f * AZ::GetClamp((jet - 10.0f) / 28.0f, 0.0f, 1.0f);
            p.water = (float(steam) + float(gas) * 0.05f) * share;   // the fire's gas carries a little water too (the coal's hydrogen)
            p.soot = float(soot) * share;
            // exhaust steam at about 105 C (heat capacity ~2,000 J/kg/K), fire gas at about 300 C (~1,100)
            p.capacity = (float(steam) * 2000.0f + float(gas) * 1100.0f) * share;
            // the exhaust steam is wet when it leaves the cylinders (about 12% water): that water's heat is already given up
            p.heat = (float(steam) * 2000.0f * 105.0f + float(gas) * 1100.0f * 300.0f - 2.26e6f * 0.12f * float(steam)) * share;
            p.airC = airC;
            p.rh = rh;
            p.life = 300.0f;
            p.rot = Rand() * 6.2832f;
            p.spin = (Rand() - 0.5f) * 0.6f;
            m_puffs.push_back(p);
        }
    }

    void Dust::ClearExhaust()
    {
        m_puffs.erase(AZStd::remove_if(m_puffs.begin(), m_puffs.end(), [](const Puff& p) { return p.exhaust; }), m_puffs.end());
    }

    void Dust::Step(float dt, const AZ::Vector3& wind, float ground)
    {
        ++m_steps;
        for (size_t k = 0; k < m_puffs.size();)
        {
            Puff& p = m_puffs[k];
            p.age += dt;
            if (p.exhaust)
            {
                // the jet law (a turbulent round jet: research iron-horizon/research/2026-12-07-steam-exhaust): its speed
                // through the air holds for about 6 stack diameters, then falls as 6 diameters over the way it's gone;
                // it widens by a fifth of that way (11.8 degrees, whatever the jet). Then the air's eddies mix it slower
                const float D = 0.55f;   // a stack about 22 in across
                const AZ::Vector3 rel = p.v - wind;
                p.through += rel.GetLength() * dt;
                // the jet's own widening stops once it has slowed to the air's (about 8 m out, 15 diameters); after
                // that only the air's small eddies mix it, slowly, so the cloud hangs as a trail behind the train (a
                // puff's core stays near saturated: tens of seconds in mild air, minutes in the cold)
                const float K = 0.3f + 0.1f * wind.GetLength();
                const float xj = AZ::GetMin(p.through, p.reach);
                const float rj = p.r0 + 0.2f * xj, r = rj + std::sqrt(2.0f * K * p.age);
                // the air mixed in: in the jet, by the round jet's entrainment (Ricou & Spalding, 0.32 x/d, about 0.22
                // for a hot jet into cold air), counted on the puff's own mass, not on the sphere drawn: the puffs of
                // one exhaust overlap along the column and share its air. After the jet, eddies grow it as a ball.
                // Its water comes at the day's humidity, its heat at the day's temperature
                const float aj = p.own * AZ::GetMax(0.2f, 0.22f * xj / D - 1.0f);
                const float grow = r / AZ::GetMax(rj, 0.01f);
                const float airNow = aj * grow * grow * grow;
                if (airNow > p.air)
                {
                    const float more = airNow - p.air;
                    p.air = airNow;
                    p.water += more * p.rh * SaturationRatio(p.airC);
                    p.capacity += more * 1005.0f;
                    p.heat += more * 1005.0f * p.airC;
                }
                p.r = r;
                // the water that's condensed: what's in it beyond what its air can hold at its temperature, that
                // temperature raised by the heat the condensing water gives up (2.26 MJ a kg): solved by halving (more
                // condensed, warmer, can hold more); above 100 C nothing condenses. Young puffs every step; older ones
                // (changing slowly) every 4th, in turn
                if (p.age < 3.0f || ((m_steps + k) & 3) == 0)
                {
                    const float cap = AZ::GetMax(p.capacity, 1e-3f);
                    auto excess = [&](float l)
                    {
                        const float t = (p.heat + 2.26e6f * l) / cap;
                        return t >= 99.5f ? 0.0f : AZ::GetMax(0.0f, p.water - p.air * SaturationRatio(t));
                    };
                    float lo = 0.0f, hi = AZ::GetMax(0.0f, excess(0.0f));
                    for (int it = 0; it < 14 && hi > 1e-6f; ++it)
                    {
                        const float mid = 0.5f * (lo + hi);
                        if (excess(mid) > mid) lo = mid; else hi = mid;
                    }
                    p.liquid = 0.5f * (lo + hi);
                }
                const float c = (p.heat + 2.26e6f * p.liquid) / AZ::GetMax(p.capacity, 1e-3f);
                // still warm: it rises a little (buoyancy, (T - T_air) / T g)
                const float lift = 9.81f * (c - p.airC) / (c + 273.15f);
                const AZ::Vector3 rel0 = p.jet0 - wind;
                p.rise += lift * dt * 0.5f;   // what buoyancy has added, on top of the jet
                p.v = wind + rel0 * AZ::GetMin(1.0f, 6.0f * D / AZ::GetMax(p.through, 0.01f)) + AZ::Vector3(0, 0, p.rise);
                p.rise *= AZ::GetMax(0.0f, 1.0f - dt * 0.08f);   // mixed away slowly
                p.rot += p.spin * dt;   // the billows roll
                p.p += p.v * dt;
                const float area = 3.14159f * p.r * p.r;
                const float thick = (WaterSigma * p.liquid + SootSigma * p.soot) / area;
                const bool bad = !std::isfinite(p.p.GetX()) || !std::isfinite(p.p.GetY()) || !std::isfinite(p.p.GetZ()) ||
                                 !std::isfinite(p.r) || !std::isfinite(thick);
                if (bad || p.age > p.life || (p.age > 1.5f && thick < 0.003f))
                {
                    p = m_puffs.back();
                    m_puffs.pop_back();
                    continue;
                }
                ++k;
                continue;
            }
            // the thrown-up air slows to the wind's in about a second; the dust in it falls at its own speed through it
            const AZ::Vector3 air = wind + AZ::Vector3(0, 0, -p.settle);
            p.v += (air - p.v) * AZ::GetMin(1.0f, dt * 1.2f);
            p.p += p.v * dt;
            // mixed into the air: wider with the square root of its age (eddy diffusion, about 0.4 m^2/s near a loadout,
            // more in a wind)
            const float K = 0.25f + 0.08f * wind.GetLength();
            p.r = AZ::GetMax(p.r, std::sqrt(0.12f + 2.0f * K * p.age));
            const bool landed = (p.p.GetZ() < AZ::GetMax(ground, p.floor) && p.settle > 0.05f) || !std::isfinite(p.p.GetZ()) ||
                                !std::isfinite(p.p.GetX()) || !std::isfinite(p.r);
            const float thick = p.sigma * p.mass / (3.14159f * p.r * p.r);
            if (p.age > p.life || landed || (p.age > 2.0f && thick < 0.004f))
            {
                p = m_puffs.back();
                m_puffs.pop_back();
                continue;
            }
            ++k;
        }
    }

    struct Dust::Live
    {
        bool made = false;
        AZ::Data::Asset<AZ::RPI::BufferAsset> assets[5];
        AZ::Data::Instance<AZ::RPI::Buffer> buffers[5];
        uint32_t lastVerts = 0;
    };

    void Dust::Draw(const AZ::Vector3& camera, float dt)
    {
        if (!m_live) m_live = AZStd::shared_ptr<Live>(new Live[Kinds], [](Live* p) { delete[] p; });
        for (int kind = 0; kind < Kinds; ++kind) Settle(m_entities[kind], m_back[kind], m_pending[kind]);
        m_sinceDraw += dt;
        if (m_sinceDraw < 1.0f / 12.0f) return;
        m_sinceDraw = 0;
        ++m_builds;
        // far to near, so the blended puffs lie over each other as they should
        AZStd::vector<uint32_t> order;
        order.reserve(m_puffs.size());
        AZStd::vector<float> away(m_puffs.size(), 0.0f);
        for (uint32_t k = 0; k < m_puffs.size(); ++k)
        {
            away[k] = (m_puffs[k].p - camera).GetLengthSq();
            if (std::isfinite(away[k]) && away[k] < 1500.0f * 1500.0f) order.push_back(k);   // (never a NaN into the sort)
        }
        AZStd::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return away[a] > away[b]; });
        for (int kind = 0; kind < Kinds; ++kind)
        {
            GroundPatch::MeshData mesh;
            AZ::Aabb box = AZ::Aabb::CreateNull();
            for (uint32_t k : order)
            {
                const Puff& p = m_puffs[k];
                if (p.exhaust ? (kind != Steam && kind != Smoke) : p.kind != kind) continue;
                // the light its dust stops (Beer-Lambert over the disc it's spread on), fading in as it's thrown up and
                // out; drawn on a square 1.6 times its radius each way, so the frame is the one whose average over its
                // square blocks that much (Tools/make_dust.py: 0.4% to 36%, evenly on a log scale). An exhaust puff is
                // drawn twice: its condensed water (white) and its soot (black)
                const float thick = p.exhaust ? (kind == Steam ? WaterSigma * p.liquid : SootSigma * p.soot) / (3.14159f * p.r * p.r)
                                              : p.sigma * p.mass / (3.14159f * p.r * p.r);
                float alpha = 1.0f - std::exp(-thick);
                if (!p.exhaust) alpha *= AZ::GetMin(1.0f, p.age / 0.4f);
                alpha *= AZ::GetMin(1.0f, (p.life - p.age) / 4.0f);
                // the eye inside or right by a puff sees through its thin edge, not a wall pressed to the lens
                const float eyeGap = (p.p - camera).GetLength();
                alpha *= AZ::GetClamp((eyeGap - 0.3f * p.r) / (1.5f * p.r + 1.0f), 0.0f, 1.0f);
                const float mean = alpha * 3.14159f / (4.0f * 1.6f * 1.6f);
                if (mean < 0.006f) continue;   // too faint to see (and each one costs the transparent pass)
                const int frame = AZ::GetClamp(int(std::lround(15.0f * std::log(mean / 0.004f) / std::log(90.0f))), 0, 15);
                const float u0 = float(frame % 4) * 0.25f, v0 = float(frame / 4) * 0.25f;
                AZ::Vector3 look = (p.p - camera);
                const float dist = look.GetLength();
                if (dist < 0.5f) continue;
                look /= dist;
                AZ::Vector3 right = look.Cross(AZ::Vector3::CreateAxisZ());
                if (right.GetLengthSq() < 1e-4f) right = AZ::Vector3::CreateAxisX();
                right.Normalize();
                const AZ::Vector3 up = right.Cross(look);
                const float c = std::cos(p.rot) * p.r * 1.6f, s = std::sin(p.rot) * p.r * 1.6f;
                const AZ::Vector3 ax = right * c + up * s, ay = up * c - right * s;
                // facing the eye; its normal map (the baked billows) does the rest of the shading, its frame turned with it
                const AZ::Vector3 n = -look;
                const AZ::Vector3 tu = ax.GetNormalizedSafe(), tv = -ay.GetNormalizedSafe();
                const uint32_t base = uint32_t(mesh.positions.size() / 3);
                const AZ::Vector3 corners[4] = {p.p - ax - ay, p.p + ax - ay, p.p + ax + ay, p.p - ax + ay};
                const float uv[8] = {u0, v0 + 0.25f, u0 + 0.25f, v0 + 0.25f, u0 + 0.25f, v0, u0, v0};
                for (int q = 0; q < 4; ++q)
                {
                    box.AddPoint(corners[q]);
                    mesh.positions.insert(mesh.positions.end(), {corners[q].GetX(), corners[q].GetY(), corners[q].GetZ()});
                    mesh.normals.insert(mesh.normals.end(), {n.GetX(), n.GetY(), n.GetZ()});
                    mesh.tangents.insert(mesh.tangents.end(), {tu.GetX(), tu.GetY(), tu.GetZ(), 1.0f});
                    mesh.bitangents.insert(mesh.bitangents.end(), {tv.GetX(), tv.GetY(), tv.GetZ()});
                    mesh.uvs.insert(mesh.uvs.end(), {uv[q * 2], uv[q * 2 + 1]});
                }
                mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            }
            // One model per kind, made once with room for every puff, its buffers filled again each time (a new model
            // every redraw cost the renderer a material, a draw item and a buffer upload each, about 13 ms a frame with
            // the steam going, and a frame of nothing while it loaded). The puffs not in use this time are folded to a
            // point (they draw nothing). Its bounds are the whole world, so it's never culled away.
            AZ::EntityId& id = m_entities[kind];
            Live& live = m_live.get()[kind];
            const uint32_t quads = AZ::GetMin(uint32_t(mesh.indices.size() / 6), uint32_t(MaxPuffs));
            if (quads == 0)
            {
                Show(id, false);
                continue;
            }
            if (!id.IsValid())
            {
                id = MakeMeshEntity("Dust", AZ::Transform::CreateIdentity(), FindAsset(DustMaterial[kind]));
                // see-through billboards: kept out of the ray-traced scene (its acceleration structure was rebuilt for
                // them every redraw) and the reflection probes
                AZ::Render::MeshComponentRequestBus::Event(id, &AZ::Render::MeshComponentRequests::SetRayTracingEnabled, false);
                AZ::Render::MeshComponentRequestBus::Event(id, &AZ::Render::MeshComponentRequests::SetExcludeFromReflectionCubeMaps, true);
            }
            if (!id.IsValid()) continue;
            const uint32_t cap = uint32_t(MaxPuffs), capVerts = cap * 4;
            if (!live.made)
            {
                AZStd::vector<uint32_t> indices(cap * 6);
                for (uint32_t q = 0; q < cap; ++q)
                {
                    const uint32_t b = q * 4;
                    const uint32_t six[6] = {b, b + 1, b + 2, b, b + 2, b + 3};
                    for (int k = 0; k < 6; ++k) indices[q * 6 + k] = six[k];
                }
                AZStd::vector<float> zeros(capVerts * 4, 0.0f);
                const AZ::Data::AssetId lodId = AZ::Uuid::CreateRandom();
                AZ::Data::Asset<AZ::RPI::ModelLodAsset> lod = AZ::Data::AssetManager::Instance().CreateAsset(lodId,
                    azrtti_typeid<AZ::RPI::ModelLodAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
                AZ::RPI::ModelLodAssetCreator lodCreator;
                lodCreator.Begin(lodId);
                lodCreator.BeginMesh();
                const AZ::Aabb world = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-40000.0f, -40000.0f, -2000.0f), AZ::Vector3(40000.0f, 40000.0f, 6000.0f));
                lodCreator.SetMeshAabb(world);
                lodCreator.SetMeshMaterialSlot(0);
                lodCreator.SetMeshIndexBuffer({MakeBuffer(indices.data(), cap * 6, sizeof(uint32_t)),
                                               AZ::RHI::BufferViewDescriptor::CreateTyped(0, cap * 6, AZ::RHI::Format::R32_UINT)});
                auto stream = [&](const char* semantic, uint32_t floats, AZ::RHI::Format format, AZ::Data::Asset<AZ::RPI::BufferAsset>& keep)
                {
                    keep = MakeBuffer(zeros.data(), capVerts, floats * sizeof(float));
                    lodCreator.AddMeshStreamBuffer(AZ::RHI::ShaderSemantic(AZ::Name(semantic)), AZ::Name(),
                        {keep, AZ::RHI::BufferViewDescriptor::CreateTyped(0, capVerts, format)});
                };
                stream("POSITION", 3, AZ::RHI::Format::R32G32B32_FLOAT, live.assets[0]);
                stream("NORMAL", 3, AZ::RHI::Format::R32G32B32_FLOAT, live.assets[1]);
                stream("TANGENT", 4, AZ::RHI::Format::R32G32B32A32_FLOAT, live.assets[2]);
                stream("BITANGENT", 3, AZ::RHI::Format::R32G32B32_FLOAT, live.assets[3]);
                stream("UV", 2, AZ::RHI::Format::R32G32_FLOAT, live.assets[4]);
                lodCreator.EndMesh();
                lodCreator.End(lod);
                const AZ::Data::AssetId modelId = AZ::Uuid::CreateRandom();
                AZ::Data::Asset<AZ::RPI::ModelAsset> model = AZ::Data::AssetManager::Instance().CreateAsset(modelId,
                    azrtti_typeid<AZ::RPI::ModelAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
                AZ::RPI::ModelAssetCreator modelCreator;
                modelCreator.Begin(modelId);
                modelCreator.SetName(AZStd::string::format("Dust%d", kind));
                AZ::RPI::ModelMaterialSlot slot;
                slot.m_stableId = 0;
                slot.m_displayName = AZ::Name("dust");
                slot.m_defaultMaterialAsset = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::MaterialAsset>(
                    FindAsset(DustMaterial[kind]), AZ::Data::AssetLoadBehavior::PreLoad);
                modelCreator.AddMaterialSlot(slot);
                modelCreator.AddLodAsset(AZStd::move(lod));
                modelCreator.End(model);
                AZ::Render::MeshComponentRequestBus::Event(id, &AZ::Render::MeshComponentRequests::SetModelAsset, model);
                live.made = true;
            }
            // the buffers the model draws from (the same ones: found by their asset)
            bool ready = true;
            for (int b = 0; b < 5; ++b)
            {
                if (!live.buffers[b]) live.buffers[b] = AZ::RPI::Buffer::FindOrCreate(live.assets[b]);
                ready = ready && live.buffers[b] != nullptr;
            }
            if (!ready) continue;
            const uint32_t verts = quads * 4;
            auto fill = [&](int b, AZStd::vector<float>& data, uint32_t floats)
            {
                // this time's puffs, then the ones that were drawn last time and aren't now folded away
                const uint32_t used = AZ::GetMax(verts, live.lastVerts);
                data.resize(size_t(used) * floats, 0.0f);
                live.buffers[b]->UpdateData(data.data(), uint64_t(used) * floats * sizeof(float), 0);
            };
            fill(0, mesh.positions, 3);
            fill(1, mesh.normals, 3);
            fill(2, mesh.tangents, 4);
            fill(3, mesh.bitangents, 3);
            fill(4, mesh.uvs, 2);
            live.lastVerts = verts;
            Show(id, true);
        }
    }
}

// The forest streamer is built with this file until a reconfigure adds Forest.cpp to ironhorizon_files.cmake.
#include "Forest.cpp"
