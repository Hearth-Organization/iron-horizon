#include "Forest.h"
#include "../Sim/Cover.cpp"   // (in the game build here, so its build list stays as it is)

#include <Atom/RPI.Reflect/Material/MaterialAsset.h>
#include <Atom/RPI.Public/Image/StreamingImagePool.h>
#include <Atom/RPI.Public/Image/ImageSystemInterface.h>
#include <Atom/RPI.Public/Image/StreamingImage.h>
#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <Atom/RPI.Reflect/Model/ModelLodAsset.h>
#include <Atom/RPI.Reflect/Buffer/BufferAsset.h>
#include <AzCore/JSON/document.h>
#include <AzCore/Asset/AssetManager.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/IO/FileIO.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/Math/Quaternion.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/std/sort.h>
#include <AzFramework/Terrain/TerrainDataRequestBus.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#if defined(__linux__)
#include <unistd.h>
#endif

namespace IronHorizon
{
    namespace
    {
        const char* const ForestKinds[Forest::Kinds] = {"lodgepole", "ponderosa", "spruce", "douglasfir", "aspen", "birch",
                                                        "redoak", "whiteoak", "sugarmaple", "redmaple", "cottonwood",
                                                        "juniper", "serviceberry", "boulder", "log", "stump", "fern"};
        const char* const ForestSeasons[Forest::Seasons] = {"spring", "summer", "autumn", "winter"};
        constexpr int ForestCellsPerFrame = 6;   // cells shown or hidden a frame, so streaming never hitches

        // The material for every slot on every level of detail of a model. The engine's "default" custom material
        // only reached the top level: the lower levels (the trees from a few tens of metres) drew with the model's
        // own grey import material as solid cards, which the sun turned rust-brown.
        AZ::Render::CustomMaterialMap AllLevels(const AZ::Data::Asset<AZ::RPI::ModelAsset>& model,
            const AZ::Data::Instance<AZ::RPI::Material>& material)
        {
            AZ::Render::CustomMaterialMap map{{AZ::Render::DefaultCustomMaterialId, {material, {}}}};
            if (model.IsReady())
            {
                for (size_t lod = 0; lod < model->GetLodCount(); ++lod)
                {
                    for (const auto& [stableId, slot] : model->GetMaterialSlots())
                    {
                        map[AZ::Render::CustomMaterialId(lod, stableId)] = {material, {}};
                    }
                }
            }
            return map;
        }

        // no wind: the merged cells' vertices are in world space, and the wind bends by height above the object's origin
        void StillMaterial(const AZ::Data::Instance<AZ::RPI::Material>& material)
        {
            for (const char* name : {"wind.bend", "wind.flutter"})
            {
                const auto index = material->FindPropertyIndex(AZ::Name(name));
                if (index.IsValid()) material->SetPropertyValue(index, 0.0f);
            }
            material->Compile();
        }

        // one stream of a model's mesh as floats (nullptr: not there, or not plain 32-bit floats)
        bool ReadFloats(const AZ::RPI::ModelLodAsset::Mesh& mesh, const char* semantic, uint32_t floats, AZStd::vector<float>& out)
        {
            for (const auto& info : mesh.GetStreamBufferInfoList())
            {
                if (info.m_semantic.m_name != AZ::Name(semantic) || info.m_semantic.m_index != 0) continue;
                const auto* buffer = info.m_bufferAssetView.GetBufferAsset().Get();
                const auto& view = info.m_bufferAssetView.GetBufferViewDescriptor();
                if (!buffer || view.m_elementSize != floats * sizeof(float)) return false;
                const auto bytes = buffer->GetBuffer();
                const size_t start = size_t(view.m_elementOffset) * view.m_elementSize, size = size_t(view.m_elementCount) * view.m_elementSize;
                if (bytes.size() < start + size) return false;
                out.resize(size / sizeof(float));
                memcpy(out.data(), bytes.data() + start, size);
                return true;
            }
            return false;
        }

        AZ::Data::AssetId ForestFind(const AZStd::string& path)
        {
            AZ::Data::AssetId id;
            AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath, path.c_str(),
                AZ::Data::s_invalidAssetType, false);
            AZ_Warning("IronHorizon", id.IsValid(), "Forest: not found: %s", path.c_str());
            return id;
        }
    }

    namespace
    {
        // smooth value noise 0..1 (for where flowers grow in patches)
        float LitterHash(int x, int y)
        {
            uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return float(h & 0xffffff) / float(0xffffff);
        }
        float LitterNoise(float x, float y)
        {
            const int ix = int(std::floor(x)), iy = int(std::floor(y));
            float fx = x - ix, fy = y - iy;
            fx = fx * fx * (3 - 2 * fx);
            fy = fy * fy * (3 - 2 * fy);
            const float a = LitterHash(ix, iy), b = LitterHash(ix + 1, iy), c = LitterHash(ix, iy + 1), d = LitterHash(ix + 1, iy + 1);
            return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
        }
    }

    Forest::Forest(AZ::Render::MeshFeatureProcessorInterface* meshes)
        : m_meshes(meshes)
    {
        for (int s = 0; s < Seasons; ++s)
        {
            m_grassAsset[s] = QueueMaterial(AZStd::string::format("assets/materials/grass%s.azmaterial", ForestSeasons[s]));
        }
        {
            static const char* lods[GpuLods] = {"near", "mid", "far", "flowers"};
            for (int l = 0; l < GpuLods; ++l)
            {
                const AZ::Data::AssetId id = ForestFind(AZStd::string::format("assets/models/grass/grasstile%s/grasstile%s.fbx.azmodel", lods[l], lods[l]));
                if (id.IsValid()) m_tileModel[l] = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
                for (int s = 0; s < Seasons; ++s)
                    m_tileAsset[s][l] = QueueMaterial(AZStd::string::format("assets/materials/grassgpu%s%s.azmaterial", ForestSeasons[s], lods[l]));
            }
        }
        {
            const AZ::Data::AssetId id = ForestFind("assets/models/grass/snowtile/snowtile.fbx.azmodel");
            if (id.IsValid()) m_snowModel = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
            m_snowAsset = QueueMaterial("assets/materials/snowshell.azmaterial");
        }
        {
            const AZ::Data::AssetId id = ForestFind("assets/models/grass/floodtile/floodtile.fbx.azmodel");
            if (id.IsValid()) m_floodModel = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
            m_floodAsset = QueueMaterial("assets/materials/floodwater.azmaterial");
        }
        for (int c = 0; c < GrassClumps; ++c)
        {
            const AZ::Data::AssetId id = ForestFind(AZStd::string::format("assets/models/grass/grassclump%d/grassclump%d.fbx.azmodel", c, c));
            if (id.IsValid())
            {
                m_grassModels[c] = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
            }
        }
        for (int s = 0; s < Seasons; ++s)
        {
            m_farAsset[s] = QueueMaterial(AZStd::string::format("assets/materials/trees/fartrees%s.azmaterial", ForestSeasons[s]));
            m_impAsset[s] = QueueMaterial(AZStd::string::format("assets/materials/trees/impostor%s.azmaterial", ForestSeasons[s]));
        }
        {
            static const char* const litter[LitterModels] = {"flower0", "flower1", "flower2", "pebbles0", "pebbles1", "pebbles2", "debris0", "debris1"};
            for (int n = 0; n < LitterModels; ++n)
            {
                const AZ::Data::AssetId id = ForestFind(AZStd::string::format("assets/models/litter/%s/%s.fbx.azmodel", litter[n], litter[n]));
                if (id.IsValid())
                {
                    m_litterModels[n] = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
                }
            }
            m_litterAsset[0] = QueueMaterial("assets/materials/litterflowers.azmaterial");
            m_litterAsset[1] = QueueMaterial("assets/materials/litterrock.azmaterial");
            m_litterAsset[2] = QueueMaterial("assets/materials/litterwood.azmaterial");
        }
        for (int k = 0; k < Kinds; ++k)
        {
            for (int v = 0; v < Variants; ++v)
            {
                for (const bool foliage : {false, true})
                {
                    const AZStd::string name = AZStd::string::format("%s%d_%s", ForestKinds[k], v, foliage ? "foliage" : "wood");
                    const AZ::Data::AssetId id = ForestFind(AZStd::string::format("assets/models/trees/%s/%s.fbx.azmodel", name.c_str(), name.c_str()));
                    auto& slot = foliage ? m_foliage[k][v] : m_wood[k][v];
                    if (id.IsValid())
                    {
                        slot = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
                    }
                }
            }
            m_barkAsset[k] = QueueMaterial(AZStd::string::format("assets/materials/trees/bark%s.azmaterial", ForestKinds[k]));
            for (int s = 0; s < Seasons; ++s)
            {
                m_leavesAsset[k][s] = QueueMaterial(AZStd::string::format("assets/materials/trees/foliage%s%s.azmaterial", ForestKinds[k], ForestSeasons[s]));
            }
        }
    }

    namespace
    {
        bool ReadForestFile(const char* path, const char* magic, AZStd::vector<char>& data)
        {
            char resolved[1024] = {};
            if (auto* io = AZ::IO::FileIOBase::GetInstance())
            {
                io->ResolvePath(path, resolved, sizeof(resolved));
            }
            AZ::IO::SystemFile file;
            if (!file.Open(resolved, AZ::IO::SystemFile::SF_OPEN_READ_ONLY))
            {
                AZ_Warning("IronHorizon", false, "Forest: can't open %s", resolved);
                return false;
            }
            data.resize(file.Length());
            file.Read(data.size(), data.data());
            return data.size() >= 28 && memcmp(data.data(), magic, 4) == 0;
        }
    }

    Forest::~Forest()
    {
        if (m_decals)
        {
            for (BareSpot& b : m_bare) m_decals->ReleaseDecal(b.handle);
        }
        for (auto& [id, far] : m_farCells)
        {
            if (far.built) m_meshes->ReleaseMesh(far.mesh);
        }
        for (auto& [key, t] : m_tiles) m_meshes->ReleaseMesh(t.mesh);
        for (auto& pool : m_tilePool) for (auto& t : pool) m_meshes->ReleaseMesh(t.mesh);
        for (auto& [key, mesh] : m_snowTiles) m_meshes->ReleaseMesh(mesh);
        for (auto& mesh : m_snowPool) m_meshes->ReleaseMesh(mesh);
        for (auto& [key, mesh] : m_floodTiles) m_meshes->ReleaseMesh(mesh);
        for (auto& mesh : m_floodPool) m_meshes->ReleaseMesh(mesh);
        for (auto& [id, patch] : m_grassCells)
        {
            for (auto& h : patch.handles) m_meshes->ReleaseMesh(h);
        }
        for (auto& [id, cell] : m_cells)
        {
            for (Handle& h : cell.handles)
            {
                m_meshes->ReleaseMesh(h.mesh);
            }
        }
        for (auto& [key, list] : m_pool)
        {
            for (Pooled& p : list) m_meshes->ReleaseMesh(p.mesh);
        }
        for (Queued& q : m_putQueue) m_meshes->ReleaseMesh(q.mesh);
        for (auto& [cell, mid] : m_mid)
        {
            if (mid.built) m_meshes->ReleaseMesh(mid.mesh);
        }
        for (auto& [block, imp] : m_imp)
        {
            if (imp.built) m_meshes->ReleaseMesh(imp.mesh);
        }
    }

    bool Forest::LoadImpostors(const char* path)
    {
        char resolved[1024] = {};
        if (auto* io = AZ::IO::FileIOBase::GetInstance()) io->ResolvePath(path, resolved, sizeof(resolved));
        AZ::IO::SystemFile file;
        if (!file.Open(resolved, AZ::IO::SystemFile::SF_OPEN_READ_ONLY))
        {
            AZ_Warning("IronHorizon", false, "Forest: no impostors (%s)", resolved);
            return false;
        }
        AZStd::string text(file.Length(), '\0');
        file.Read(text.size(), text.data());
        rapidjson::Document doc;
        doc.Parse(text.c_str());
        if (doc.HasParseError() || !doc.IsObject() || !doc.HasMember("sizes") || !doc.HasMember("kinds"))
        {
            return false;
        }
        if (doc.HasMember("cols")) m_impCols = doc["cols"].GetInt();
        if (doc.HasMember("views")) m_impViews = doc["views"].GetInt();
        if (doc.HasMember("atlas") && doc.HasMember("cell"))
        {
            m_impRows = doc["atlas"][1].GetInt() / doc["cell"][1].GetInt();
        }
        const auto& kinds = doc["kinds"];
        for (rapidjson::SizeType k = 0; k < kinds.Size() && int(k) < ImpKinds; ++k)
        {
            const auto& size = doc["sizes"][kinds[k].GetString()];
            m_impSize[k][0] = float(size["height"].GetDouble());
            m_impSize[k][1] = float(size["width"].GetDouble());
        }
        m_impLoaded = true;
        AZ_Printf("IronHorizon", "Forest: impostors for %u kinds, %d views", kinds.Size(), m_impViews);
        return true;
    }

    uint32_t Forest::NearMask(int block) const
    {
        const int blocksX = (m_cellsX + ImpBlock - 1) / ImpBlock;
        const int bx = block % blocksX, by = block / blocksX;
        uint32_t mask = 0;
        for (int j = 0; j < ImpBlock; ++j)
        {
            for (int i = 0; i < ImpBlock; ++i)
            {
                const int cx = bx * ImpBlock + i, cy = by * ImpBlock + j;
                if (cx >= m_cellsX || cy >= m_cellsY) continue;
                auto it = m_cells.find(cy * m_cellsX + cx);
                if (it != m_cells.end() && !it->second.busy && it->second.ring == 2) mask |= 1u << (j * ImpBlock + i);
            }
        }
        return mask;
    }

    void Forest::BuildImpostors(int block, uint32_t skip)
    {
        ImpBlock_& imp = m_imp[block];
        if (imp.built)
        {
            m_meshes->ReleaseMesh(imp.mesh);
            imp.built = false;
        }
        imp.skip = skip;
        const int blocksX = (m_cellsX + ImpBlock - 1) / ImpBlock;
        const int bx = block % blocksX, by = block / blocksX;
        AZStd::vector<float> positions, normals, tangents, bitangents, uvs;
        AZStd::vector<uint32_t> indices;
        AZ::Aabb box = AZ::Aabb::CreateNull();
        const float cellU = 1.0f / m_impCols, cellV = 1.0f / m_impRows;
        for (int j = 0; j < ImpBlock; ++j)
        {
            for (int i = 0; i < ImpBlock; ++i)
            {
                if (skip & (1u << (j * ImpBlock + i))) continue;
                const int cx = bx * ImpBlock + i, cy = by * ImpBlock + j;
                if (cx >= m_cellsX || cy >= m_cellsY) continue;
                const int cell = cy * m_cellsX + cx;
                const float x0 = m_originX + cx * m_cellSize, y0 = m_originY + cy * m_cellSize;
                for (uint32_t t = m_offsets[cell]; t < m_offsets[cell + 1]; ++t)
                {
                    if (t < m_felled.size() && m_felled[t]) continue;   // in a clearing
                    const Tree& tree = m_trees[t];
                    const int kind = tree.kindVariant / 4;
                    if (kind >= ImpKinds || m_impSize[kind][0] <= 0) continue;   // shrubs, rocks, logs, ferns: too small to see out here
                    const float size = 0.55f + 0.04f * (tree.yawSize & 15);
                    const float h = m_impSize[kind][0] * size, w = m_impSize[kind][1] * size;
                    const AZ::Vector3 foot(x0 + tree.x / 65535.0f * m_cellSize, y0 + tree.y / 65535.0f * m_cellSize, tree.z / 50.0f - 100.0f);
                    // the same turn the real tree has (Step), so a tree coming close doesn't spin round
                    const float yaw = (tree.yawSize >> 4) / 16.0f * 6.2831853f + (t % 7) * 0.05f;
                    for (int view = 0; view < m_impViews; ++view)
                    {
                        // as Tools/make_tree_impostors.py photographed it: looking along d, the picture's x along right
                        const float a = yaw + float(view) * 3.14159265f / m_impViews;
                        const AZ::Vector3 right(std::sin(a), -std::cos(a), 0.0f), toward(-std::cos(a), -std::sin(a), 0.0f);
                        const int c = kind * m_impViews + view;
                        const float u0 = (c % m_impCols) * cellU, u1 = u0 + cellU;
                        const float v0 = (c / m_impCols) * cellV, v1 = v0 + cellV;
                        const AZ::Vector3 corners[4] = {foot - right * (w * 0.5f), foot + right * (w * 0.5f),
                                                        foot + right * (w * 0.5f) + AZ::Vector3(0, 0, h), foot - right * (w * 0.5f) + AZ::Vector3(0, 0, h)};
                        const float cu[4] = {u0, u1, u1, u0}, cv[4] = {v1, v1, v0, v0};
                        const uint32_t base = uint32_t(positions.size() / 3);
                        for (int k = 0; k < 4; ++k)
                        {
                            positions.insert(positions.end(), {corners[k].GetX(), corners[k].GetY(), corners[k].GetZ()});
                            normals.insert(normals.end(), {toward.GetX(), toward.GetY(), toward.GetZ()});
                            tangents.insert(tangents.end(), {right.GetX(), right.GetY(), right.GetZ(), 1.0f});
                            bitangents.insert(bitangents.end(), {0.0f, 0.0f, 1.0f});
                            uvs.insert(uvs.end(), {cu[k], cv[k]});
                            box.AddPoint(corners[k]);
                        }
                        indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
                    }
                }
            }
        }
        if (indices.empty() || !m_impLive)
        {
            return;
        }
        const uint32_t verts = uint32_t(positions.size() / 3), icount = uint32_t(indices.size());
        const AZ::Data::AssetId lodId = AZ::Uuid::CreateRandom();
        AZ::Data::Asset<AZ::RPI::ModelLodAsset> lod = AZ::Data::AssetManager::Instance().CreateAsset(lodId,
            azrtti_typeid<AZ::RPI::ModelLodAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelLodAssetCreator lodCreator;
        lodCreator.Begin(lodId);
        lodCreator.BeginMesh();
        lodCreator.SetMeshAabb(box);
        lodCreator.SetMeshMaterialSlot(0);
        lodCreator.SetMeshIndexBuffer({MakeBuffer(indices.data(), icount, sizeof(uint32_t)),
                                       AZ::RHI::BufferViewDescriptor::CreateTyped(0, icount, AZ::RHI::Format::R32_UINT)});
        auto stream = [&](const char* semantic, const AZStd::vector<float>& data, uint32_t floats, AZ::RHI::Format format)
        {
            lodCreator.AddMeshStreamBuffer(AZ::RHI::ShaderSemantic(AZ::Name(semantic)), AZ::Name(),
                {MakeBuffer(data.data(), verts, floats * sizeof(float)), AZ::RHI::BufferViewDescriptor::CreateTyped(0, verts, format)});
        };
        stream("POSITION", positions, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("NORMAL", normals, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("TANGENT", tangents, 4, AZ::RHI::Format::R32G32B32A32_FLOAT);
        stream("BITANGENT", bitangents, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("UV", uvs, 2, AZ::RHI::Format::R32G32_FLOAT);
        lodCreator.EndMesh();
        lodCreator.End(lod);
        const AZ::Data::AssetId modelId = AZ::Uuid::CreateRandom();
        AZ::Data::Asset<AZ::RPI::ModelAsset> model = AZ::Data::AssetManager::Instance().CreateAsset(modelId,
            azrtti_typeid<AZ::RPI::ModelAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelAssetCreator modelCreator;
        modelCreator.Begin(modelId);
        modelCreator.SetName(AZStd::string::format("Impostors%d", block));
        AZ::RPI::ModelMaterialSlot slot;
        slot.m_stableId = 0;
        slot.m_displayName = AZ::Name("impostors");
        slot.m_defaultMaterialAsset = m_impAsset[1];
        modelCreator.AddMaterialSlot(slot);
        modelCreator.AddLodAsset(AZStd::move(lod));
        modelCreator.End(model);
        AZ::Render::MeshHandleDescriptor desc(model, m_impLive);
        desc.m_isRayTracingEnabled = false;
        imp.mesh = m_meshes->AcquireMesh(desc);
        m_meshes->SetTransform(imp.mesh, AZ::Transform::CreateIdentity());
        imp.built = true;
        ++m_impMade;
    }

    void Forest::UpdateImpostors(const AZ::Vector3& camera)
    {
        if (!m_impLoaded || !m_impLive || m_trees.empty())
        {
            return;
        }
        const float blockSize = m_cellSize * ImpBlock;
        const int blocksX = (m_cellsX + ImpBlock - 1) / ImpBlock, blocksY = (m_cellsY + ImpBlock - 1) / ImpBlock;
        const float fx = (camera.GetX() - m_originX) / blockSize, fy = (camera.GetY() - m_originY) / blockSize;
        const int reach = int(std::ceil(m_impFar / blockSize)) + 1;
        struct Want { float d; int block; bool keep; uint32_t skip; };
        AZStd::vector<Want> changes;
        for (int by = int(fy) - reach; by <= int(fy) + reach; ++by)
        {
            for (int bx = int(fx) - reach; bx <= int(fx) + reach; ++bx)
            {
                if (bx < 0 || by < 0 || bx >= blocksX || by >= blocksY) continue;
                const float dx = AZStd::max(0.0f, std::fabs(bx + 0.5f - fx) - 0.5f) * blockSize;
                const float dy = AZStd::max(0.0f, std::fabs(by + 0.5f - fy) - 0.5f) * blockSize;
                const float d = std::sqrt(dx * dx + dy * dy);
                const int block = by * blocksX + bx;
                const bool want = d < m_impFar;
                auto it = m_imp.find(block);
                if (!want)
                {
                    if (it != m_imp.end()) changes.push_back({-1.0f, block, false, 0});
                    continue;
                }
                const uint32_t skip = d < m_near + blockSize ? NearMask(block) : 0;
                if (it == m_imp.end() || it->second.skip != skip)
                {
                    // the blocks round the camera first (their near cells change as it moves)
                    changes.push_back({d, block, true, skip});
                }
            }
        }
        for (auto& [block, imp] : m_imp)
        {
            const int bx = block % blocksX, by = block / blocksX;
            if (std::abs(bx - int(fx)) > reach || std::abs(by - int(fy)) > reach) changes.push_back({-1.0f, block, false, 0});
        }
        AZStd::sort(changes.begin(), changes.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        const int most = m_updates < 600 ? 30 : m_impPerFrame * 2;   // (every few frames, a couple more at a time)
        int done = 0;
        for (const Want& w : changes)
        {
            if (done++ >= most) break;
            if (w.keep)
            {
                BuildImpostors(w.block, w.skip);
            }
            else
            {
                auto it = m_imp.find(w.block);
                if (it != m_imp.end())
                {
                    if (it->second.built) m_meshes->ReleaseMesh(it->second.mesh);
                    m_imp.erase(it);
                }
            }
        }
    }

    void Forest::ApplySeason()
    {
        if (m_impLive && m_impSeason[m_season])
        {
            const auto& values = m_impSeason[m_season]->GetPropertyValues();
            for (size_t i = 0; i < values.size(); ++i) m_impLive->SetPropertyValue(AZ::RPI::MaterialPropertyIndex(uint32_t(i)), values[i]);
            m_impLive->Compile();
        }
        for (int k = 0; k < Kinds; ++k)
        {
            const auto& source = m_leaves[k][m_season];
            if (!source) continue;
            const auto& values = source->GetPropertyValues();
            for (const auto* live : {&m_liveLeaves[k], &m_midLeaves[k]})
            {
                if (!*live) continue;
                for (size_t i = 0; i < values.size(); ++i)
                {
                    (*live)->SetPropertyValue(AZ::RPI::MaterialPropertyIndex(uint32_t(i)), values[i]);
                }
                if (live == &m_midLeaves[k]) StillMaterial(*live); else (*live)->Compile();
            }
        }
    }

    const Forest::LowMesh& Forest::Low(int kind, int variant, bool foliage)
    {
        LowMesh& low = m_low[kind][variant][foliage ? 1 : 0];
        if (low.tried)
        {
            return low;
        }
        const auto& model = foliage ? m_foliage[kind][variant] : m_wood[kind][variant];
        if (!model.IsReady())
        {
            return low;   // not yet: asked again next time
        }
        low.tried = true;
        const auto lods = model->GetLodAssets();
        if (lods.empty() || !lods.back().IsReady())
        {
            return low;
        }
        for (const auto& mesh : lods.back()->GetMeshes())
        {
            AZStd::vector<float> pos, nrm, tan, bit, uv;
            if (!ReadFloats(mesh, "POSITION", 3, pos) || !ReadFloats(mesh, "NORMAL", 3, nrm) || !ReadFloats(mesh, "UV", 2, uv))
            {
                continue;
            }
            const uint32_t verts = uint32_t(pos.size() / 3);
            if (!ReadFloats(mesh, "TANGENT", 4, tan)) tan.assign(verts * 4, 0.0f);
            if (!ReadFloats(mesh, "BITANGENT", 3, bit)) bit.assign(verts * 3, 0.0f);
            if (nrm.size() != verts * 3 || uv.size() != verts * 2 || tan.size() != verts * 4 || bit.size() != verts * 3) continue;
            const auto& iview = mesh.GetIndexBufferAssetView();
            const auto* ibuffer = iview.GetBufferAsset().Get();
            if (!ibuffer) continue;
            const auto& idesc = iview.GetBufferViewDescriptor();
            const auto bytes = ibuffer->GetBuffer();
            const size_t start = size_t(idesc.m_elementOffset) * idesc.m_elementSize;
            const uint32_t base = uint32_t(low.pos.size() / 3);
            for (uint32_t n = 0; n < idesc.m_elementCount; ++n)
            {
                uint32_t i = 0;
                if (idesc.m_elementSize == 4) memcpy(&i, bytes.data() + start + n * 4, 4);
                else { uint16_t s16 = 0; memcpy(&s16, bytes.data() + start + n * 2, 2); i = s16; }
                low.idx.push_back(base + i);
            }
            low.pos.insert(low.pos.end(), pos.begin(), pos.end());
            low.nrm.insert(low.nrm.end(), nrm.begin(), nrm.end());
            low.tan.insert(low.tan.end(), tan.begin(), tan.end());
            low.bit.insert(low.bit.end(), bit.begin(), bit.end());
            low.uv.insert(low.uv.end(), uv.begin(), uv.end());
        }
        low.ok = !low.idx.empty();
        AZ_Warning("IronHorizon", low.ok, "Forest: no low-detail geometry for %s%d %s", ForestKinds[kind], variant, foliage ? "foliage" : "wood");
        return low;
    }

    void Forest::BuildMid(int cell, int level)
    {
        MidCell& mid = m_mid[cell];
        if (mid.built)
        {
            m_meshes->ReleaseMesh(mid.mesh);
            mid.built = false;
        }
        mid.level = level;
        if (level == 0)
        {
            return;
        }
        // the cell's trees, by kind and part (each a mesh of the model with its own material slot)
        struct Part { AZStd::vector<float> pos, nrm, tan, bit, uv; AZStd::vector<uint32_t> idx; AZ::Aabb box = AZ::Aabb::CreateNull(); };
        AZStd::unordered_map<int, Part> parts;   // kind * 2 + (foliage ? 1 : 0)
        const int cx = cell % m_cellsX, cy = cell / m_cellsX;
        const float x0 = m_originX + cx * m_cellSize, y0 = m_originY + cy * m_cellSize;
        for (uint32_t i = m_offsets[cell]; i < m_offsets[cell + 1]; ++i)
        {
            if (level == 2 && i % m_midThin != 0) continue;
            if (i < m_felled.size() && m_felled[i]) continue;   // in a clearing
            const Tree& t = m_trees[i];
            const int kind = AZStd::min(t.kindVariant / 4, Kinds - 1), variant = AZStd::min(t.kindVariant % 4, Variants - 1);
            const bool hasCrown = m_foliage[kind][variant].GetId().IsValid();
            const AZ::Vector3 at(x0 + t.x / 65535.0f * m_cellSize, y0 + t.y / 65535.0f * m_cellSize, t.z / 50.0f - 100.0f);
            const float yaw = (t.yawSize >> 4) / 16.0f * 6.2831853f + (i % 7) * 0.05f;
            const float size = 0.55f + 0.04f * (t.yawSize & 15);
            const AZ::Transform tm(at, AZ::Quaternion::CreateRotationZ(yaw), size);
            for (const bool foliage : {true, false})
            {
                if (foliage && !hasCrown) continue;
                if (!foliage && level == 2 && hasCrown) continue;   // far off, the crowns are all you see
                const LowMesh& low = Low(kind, variant, foliage);
                if (!low.ok) continue;
                Part& part = parts[kind * 2 + (foliage ? 1 : 0)];
                const uint32_t base = uint32_t(part.pos.size() / 3);
                const size_t verts = low.pos.size() / 3;
                for (size_t v = 0; v < verts; ++v)
                {
                    const AZ::Vector3 p = tm.TransformPoint(AZ::Vector3(low.pos[v * 3], low.pos[v * 3 + 1], low.pos[v * 3 + 2]));
                    const AZ::Vector3 n = tm.TransformVector(AZ::Vector3(low.nrm[v * 3], low.nrm[v * 3 + 1], low.nrm[v * 3 + 2])).GetNormalizedSafe();
                    const AZ::Vector3 ta = tm.TransformVector(AZ::Vector3(low.tan[v * 4], low.tan[v * 4 + 1], low.tan[v * 4 + 2])).GetNormalizedSafe();
                    const AZ::Vector3 bi = tm.TransformVector(AZ::Vector3(low.bit[v * 3], low.bit[v * 3 + 1], low.bit[v * 3 + 2])).GetNormalizedSafe();
                    part.pos.insert(part.pos.end(), {p.GetX(), p.GetY(), p.GetZ()});
                    part.nrm.insert(part.nrm.end(), {n.GetX(), n.GetY(), n.GetZ()});
                    part.tan.insert(part.tan.end(), {ta.GetX(), ta.GetY(), ta.GetZ(), low.tan[v * 4 + 3]});
                    part.bit.insert(part.bit.end(), {bi.GetX(), bi.GetY(), bi.GetZ()});
                    part.uv.insert(part.uv.end(), {low.uv[v * 2], low.uv[v * 2 + 1]});
                    part.box.AddPoint(p);
                }
                for (uint32_t index : low.idx) part.idx.push_back(base + index);
            }
        }
        if (parts.empty())
        {
            return;
        }
        const AZ::Data::AssetId lodId = AZ::Uuid::CreateRandom();
        AZ::Data::Asset<AZ::RPI::ModelLodAsset> lod = AZ::Data::AssetManager::Instance().CreateAsset(lodId,
            azrtti_typeid<AZ::RPI::ModelLodAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelLodAssetCreator lodCreator;
        lodCreator.Begin(lodId);
        AZ::Render::CustomMaterialMap materials;
        AZ::Data::Asset<AZ::RPI::ModelAsset> model;
        AZStd::vector<AZ::RPI::ModelMaterialSlot> slots;
        for (auto& [slotId, part] : parts)
        {
            const int kind = slotId / 2;
            const bool foliage = (slotId % 2) == 1;
            const auto& material = foliage ? m_midLeaves[kind] : m_midBark[kind];
            if (!material) continue;
            const uint32_t verts = uint32_t(part.pos.size() / 3), icount = uint32_t(part.idx.size());
            lodCreator.BeginMesh();
            lodCreator.SetMeshAabb(part.box);
            lodCreator.SetMeshMaterialSlot(AZ::RPI::ModelMaterialSlot::StableId(slotId));
            lodCreator.SetMeshIndexBuffer({MakeBuffer(part.idx.data(), icount, sizeof(uint32_t)),
                                           AZ::RHI::BufferViewDescriptor::CreateTyped(0, icount, AZ::RHI::Format::R32_UINT)});
            auto stream = [&](const char* semantic, const AZStd::vector<float>& data, uint32_t floats, AZ::RHI::Format format)
            {
                lodCreator.AddMeshStreamBuffer(AZ::RHI::ShaderSemantic(AZ::Name(semantic)), AZ::Name(),
                    {MakeBuffer(data.data(), verts, floats * sizeof(float)), AZ::RHI::BufferViewDescriptor::CreateTyped(0, verts, format)});
            };
            stream("POSITION", part.pos, 3, AZ::RHI::Format::R32G32B32_FLOAT);
            stream("NORMAL", part.nrm, 3, AZ::RHI::Format::R32G32B32_FLOAT);
            stream("TANGENT", part.tan, 4, AZ::RHI::Format::R32G32B32A32_FLOAT);
            stream("BITANGENT", part.bit, 3, AZ::RHI::Format::R32G32B32_FLOAT);
            stream("UV", part.uv, 2, AZ::RHI::Format::R32G32_FLOAT);
            lodCreator.EndMesh();
            AZ::RPI::ModelMaterialSlot slot;
            slot.m_stableId = AZ::RPI::ModelMaterialSlot::StableId(slotId);
            slot.m_displayName = AZ::Name(AZStd::string::format("%s %s", ForestKinds[kind], foliage ? "leaves" : "wood"));
            slot.m_defaultMaterialAsset = foliage ? m_leavesAsset[kind][1] : m_barkAsset[kind];
            slots.push_back(slot);
            materials[AZ::Render::CustomMaterialId(0, slot.m_stableId)] = {material, {}};
        }
        if (slots.empty())
        {
            return;
        }
        lodCreator.End(lod);
        const AZ::Data::AssetId modelId = AZ::Uuid::CreateRandom();
        model = AZ::Data::AssetManager::Instance().CreateAsset(modelId, azrtti_typeid<AZ::RPI::ModelAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelAssetCreator modelCreator;
        modelCreator.Begin(modelId);
        modelCreator.SetName(AZStd::string::format("MidForest%d", cell));
        for (const auto& slot : slots) modelCreator.AddMaterialSlot(slot);
        modelCreator.AddLodAsset(AZStd::move(lod));
        modelCreator.End(model);
        AZ::Render::MeshHandleDescriptor desc(model, materials);
        desc.m_isRayTracingEnabled = false;
        mid.mesh = m_meshes->AcquireMesh(desc);
        m_meshes->SetTransform(mid.mesh, AZ::Transform::CreateIdentity());
        mid.built = true;
        ++m_midMade;
    }

    void Forest::UpdateMid(const AZ::Vector3& camera)
    {
        if (m_trees.empty())
        {
            return;
        }
        const float fx = (camera.GetX() - m_originX) / m_cellSize, fy = (camera.GetY() - m_originY) / m_cellSize;
        const int reach = int(std::ceil(m_midFar / m_cellSize)) + 1;
        struct Want { float d; int cell; int level; };
        AZStd::vector<Want> changes;
        const auto levelAt = [&](int cell, int cx, int cy, float& d)
        {
            const float dx = AZStd::max(0.0f, std::fabs(cx + 0.5f - fx) - 0.5f) * m_cellSize;
            const float dy = AZStd::max(0.0f, std::fabs(cy + 0.5f - fy) - 0.5f) * m_cellSize;
            d = std::sqrt(dx * dx + dy * dy);
            if (d < m_near)
            {
                // the real trees take over: the merged one stays till they've all come in
                auto it = m_cells.find(cell);
                const bool ready = it != m_cells.end() && !it->second.busy && it->second.ring == 2;
                auto mine = m_mid.find(cell);
                return ready || mine == m_mid.end() ? 0 : mine->second.level;
            }
            return d < m_midAll ? 1 : (d < m_midFar ? 2 : 0);
        };
        for (int cy = int(fy) - reach; cy <= int(fy) + reach; ++cy)
        {
            for (int cx = int(fx) - reach; cx <= int(fx) + reach; ++cx)
            {
                if (cx < 0 || cy < 0 || cx >= m_cellsX || cy >= m_cellsY) continue;
                const int cell = cy * m_cellsX + cx;
                if (m_offsets[cell] == m_offsets[cell + 1]) continue;
                float d = 0;
                const int level = levelAt(cell, cx, cy, d);
                auto it = m_mid.find(cell);
                const int now = it == m_mid.end() ? 0 : it->second.level;
                if (level != now) changes.push_back({level == 0 ? -1.0f : d, cell, level});
            }
        }
        for (auto& [cell, mid] : m_mid)   // gone out of reach altogether
        {
            const int cx = cell % m_cellsX, cy = cell / m_cellsX;
            if (std::abs(cx - int(fx)) > reach || std::abs(cy - int(fy)) > reach)
            {
                if (mid.level != 0) changes.push_back({-1.0f, cell, 0});
            }
        }
        AZStd::sort(changes.begin(), changes.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        // a couple a frame (each is one mesh to the renderer, ~1 ms); more while the game is loading
        const int most = m_updates < 600 ? 40 : m_midPerFrame * 2;   // (on batch frames: a couple more at a time)
        int done = 0;
        for (const Want& w : changes)
        {
            if (done++ >= most) break;
            BuildMid(w.cell, w.level);
            if (w.level == 0) m_mid.erase(w.cell);
        }
    }

    Forest::MeshHandle Forest::Take(uint32_t key, const AZ::Render::MeshHandleDescriptor& desc, int& season)
    {
        auto it = m_pool.find(key);
        if (it != m_pool.end() && !it->second.empty())
        {
            Pooled p = AZStd::move(it->second.back());
            it->second.pop_back();
            season = p.season;
            ++m_reused;
            --m_budget;
            return AZStd::move(p.mesh);
        }
        season = -1;   // made with the materials in desc
        ++m_made;
        m_budget -= 10;
        return m_meshes->AcquireMesh(desc);
    }

    void Forest::PutBy(uint32_t key, MeshHandle&& mesh, int season)
    {
        // out of sight: far below the ground (hiding an instanced mesh doesn't take; see UpdateFar)
        m_meshes->SetTransform(mesh, AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, -60000.0f)));
        m_pool[key].push_back({AZStd::move(mesh), season});
    }

    AZ::Data::Asset<AZ::RPI::MaterialAsset> Forest::QueueMaterial(const AZStd::string& path)
    {
        const AZ::Data::AssetId id = ForestFind(path);
        if (!id.IsValid())
        {
            return {};
        }
        return AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::MaterialAsset>(id, AZ::Data::AssetLoadBehavior::QueueLoad);
    }

    bool Forest::MaterialsReady()
    {
        if (m_ready)
        {
            return true;
        }
        const auto settled = [](const AZ::Data::Asset<AZ::RPI::MaterialAsset>& a)
        {
            return !a.GetId().IsValid() || a.IsReady() || a.IsError();
        };
        for (int s = 0; s < Seasons; ++s)
        {
            if (!settled(m_farAsset[s]) || !settled(m_grassAsset[s]) || !settled(m_impAsset[s])) return false;
        }
        for (int k = 0; k < Kinds; ++k)   // the models too: their levels of detail are needed for AllLevels
        {
            for (int v = 0; v < Variants; ++v)
            {
                for (const auto* m : {&m_wood[k][v], &m_foliage[k][v]})
                {
                    if (m->GetId().IsValid() && !m->IsReady() && !m->IsError()) return false;
                }
            }
        }
        for (const auto& a : m_litterAsset)
        {
            if (!settled(a)) return false;
        }
        for (int n = 0; n < 3; ++n)
        {
            if (m_litterAsset[n].IsReady()) m_litterMaterial[n] = AZ::RPI::Material::FindOrCreate(m_litterAsset[n]);
        }
        for (int s = 0; s < Seasons; ++s)
        {
            if (m_grassAsset[s].IsReady()) m_grassMaterial[s] = AZ::RPI::Material::FindOrCreate(m_grassAsset[s]);
            if (s == 0)
            {
                if (!settled(m_snowAsset)) return false;
                if (m_snowAsset.IsReady()) m_snowMaterial = AZ::RPI::Material::FindOrCreate(m_snowAsset);
                if (!settled(m_floodAsset)) return false;
                if (m_floodAsset.IsReady()) m_floodMaterial = AZ::RPI::Material::FindOrCreate(m_floodAsset);
            }
            for (int l = 0; l < GpuLods; ++l)
            {
                if (!settled(m_tileAsset[s][l])) return false;
                if (m_tileAsset[s][l].IsReady()) m_tileMaterial[s][l] = AZ::RPI::Material::FindOrCreate(m_tileAsset[s][l]);
            }
        }
        for (int s = 0; s < Seasons; ++s)
        {
            if (m_farAsset[s].IsReady()) m_farMaterial[s] = AZ::RPI::Material::FindOrCreate(m_farAsset[s]);
        }
        for (int k = 0; k < Kinds; ++k)
        {
            if (!settled(m_barkAsset[k])) return false;
            for (int s = 0; s < Seasons; ++s)
            {
                if (!settled(m_leavesAsset[k][s])) return false;
            }
        }
        for (int k = 0; k < Kinds; ++k)
        {
            if (m_barkAsset[k].IsReady()) m_bark[k] = AZ::RPI::Material::FindOrCreate(m_barkAsset[k]);
            for (int s = 0; s < Seasons; ++s)
            {
                if (m_leavesAsset[k][s].IsReady()) m_leaves[k][s] = AZ::RPI::Material::FindOrCreate(m_leavesAsset[k][s]);
            }
        }
        for (int k = 0; k < Kinds; ++k)
        {
            if (m_leavesAsset[k][1].IsReady())
            {
                m_liveLeaves[k] = AZ::RPI::Material::Create(m_leavesAsset[k][1]);
                m_midLeaves[k] = AZ::RPI::Material::Create(m_leavesAsset[k][1]);
            }
            if (m_barkAsset[k].IsReady())
            {
                m_midBark[k] = AZ::RPI::Material::Create(m_barkAsset[k]);
                StillMaterial(m_midBark[k]);
            }
        }
        for (int s = 0; s < Seasons; ++s)
        {
            if (m_impAsset[s].IsReady()) m_impSeason[s] = AZ::RPI::Material::FindOrCreate(m_impAsset[s]);
        }
        if (m_impAsset[1].IsReady()) m_impLive = AZ::RPI::Material::Create(m_impAsset[1]);
        m_ready = true;
        ApplySeason();
        AZ_Printf("IronHorizon", "Forest: materials loaded");
        return true;
    }

    bool Forest::Load(const char* path)
    {
        char resolved[1024] = {};
        if (auto* io = AZ::IO::FileIOBase::GetInstance())
        {
            io->ResolvePath(path, resolved, sizeof(resolved));
        }
        AZ::IO::SystemFile file;
        if (!file.Open(resolved, AZ::IO::SystemFile::SF_OPEN_READ_ONLY))
        {
            AZ_Warning("IronHorizon", false, "Forest: can't open %s", resolved);
            return false;
        }
        AZStd::vector<char> data(file.Length());
        file.Read(data.size(), data.data());
        if (data.size() < 28 || memcmp(data.data(), "IHFR", 4) != 0)
        {
            AZ_Warning("IronHorizon", false, "Forest: %s isn't a forest file", resolved);
            return false;
        }
        int version = 0;
        memcpy(&version, &data[4], 4);
        memcpy(&m_cellSize, &data[8], 4);
        memcpy(&m_originX, &data[12], 4);
        memcpy(&m_originY, &data[16], 4);
        memcpy(&m_cellsX, &data[20], 4);
        memcpy(&m_cellsY, &data[24], 4);
        const size_t cells = size_t(m_cellsX) * m_cellsY;
        const size_t offsetsAt = 28, treesAt = offsetsAt + (cells + 1) * 4;
        if (version != 1 || data.size() < treesAt)
        {
            return false;
        }
        m_offsets.resize(cells + 1);
        memcpy(m_offsets.data(), &data[offsetsAt], (cells + 1) * 4);
        const size_t count = (data.size() - treesAt) / sizeof(Tree);
        static_assert(sizeof(Tree) == 8, "8 bytes a tree, as make_forest.py writes them");
        m_trees.resize(count);
        memcpy(m_trees.data(), &data[treesAt], count * sizeof(Tree));
        AZ_Printf("IronHorizon", "Forest: %zu trees in %d x %d cells of %.0f m", count, m_cellsX, m_cellsY, m_cellSize);
        ApplyClearings();
        return count > 0 && m_offsets.back() == count;
    }

    void Forest::ApplyClearings()
    {
        if (m_trees.empty() || m_offsets.empty()) return;
        m_felled.assign(m_trees.size(), false);
        for (const LowClearing& c : m_lowClearings)
        {
            const int cx0 = AZStd::max(0, int(std::floor((c.x0 - m_originX) / m_cellSize))), cx1 = AZStd::min(m_cellsX - 1, int(std::floor((c.x1 - m_originX) / m_cellSize)));
            const int cy0 = AZStd::max(0, int(std::floor((c.y0 - m_originY) / m_cellSize))), cy1 = AZStd::min(m_cellsY - 1, int(std::floor((c.y1 - m_originY) / m_cellSize)));
            for (int cy = cy0; cy <= cy1; ++cy)
                for (int cx = cx0; cx <= cx1; ++cx)
                {
                    const int cell = cy * m_cellsX + cx;
                    for (uint32_t i = m_offsets[cell]; i < m_offsets[cell + 1]; ++i)
                        if (m_trees[i].z / 50.0f - 100.0f < c.z) m_felled[i] = true;
                }
        }
        for (const AZ::Vector3& c : m_clearings)
        {
            const float r = c.GetZ();
            const int cx0 = int(std::floor((c.GetX() - r - m_originX) / m_cellSize)), cx1 = int(std::floor((c.GetX() + r - m_originX) / m_cellSize));
            const int cy0 = int(std::floor((c.GetY() - r - m_originY) / m_cellSize)), cy1 = int(std::floor((c.GetY() + r - m_originY) / m_cellSize));
            for (int cy = AZStd::max(cy0, 0); cy <= AZStd::min(cy1, m_cellsY - 1); ++cy)
                for (int cx = AZStd::max(cx0, 0); cx <= AZStd::min(cx1, m_cellsX - 1); ++cx)
                {
                    const int cell = cy * m_cellsX + cx;
                    const float x0 = m_originX + cx * m_cellSize, y0 = m_originY + cy * m_cellSize;
                    for (uint32_t i = m_offsets[cell]; i < m_offsets[cell + 1]; ++i)
                    {
                        const Tree& t = m_trees[i];
                        const float dx = x0 + t.x / 65535.0f * m_cellSize - c.GetX(), dy = y0 + t.y / 65535.0f * m_cellSize - c.GetY();
                        if (dx * dx + dy * dy < r * r) m_felled[i] = true;
                    }
                    // a cell already drawn is drawn again without them
                    auto it = m_cells.find(cell);
                    // the merged middle-distance trees and the far pictures are made again without them too
                    auto mid = m_mid.find(cell);
                    if (mid != m_mid.end() && mid->second.level > 0) mid->second.level = -1;
                    const int blocksX = (m_cellsX + ImpBlock - 1) / ImpBlock;
                    auto imp = m_imp.find((cy / ImpBlock) * blocksX + cx / ImpBlock);
                    if (imp != m_imp.end()) imp->second.skip = 0xFFFFFFFFu;
                    if (it != m_cells.end() && it->second.ring > 0)
                    {
                        m_catchUp = AZStd::max(m_catchUp, 1);
                        bool listed = false;
                        for (int d : m_dirty) listed = listed || d == cell;
                        if (!listed) m_dirty.push_back(cell);
                    }
                }
        }
    }

    bool Forest::Wanted(uint32_t i, bool foliage, int ring) const
    {
        if (ring == 0 || (ring == 1 && i % m_thin != 0))
        {
            return false;
        }
        if (i < m_felled.size() && m_felled[i]) return false;
        const Tree& t = m_trees[i];
        const int kind = AZStd::min(t.kindVariant / 4, Kinds - 1), variant = AZStd::min(t.kindVariant % 4, Variants - 1);
        if (!foliage && ring == 1 && m_foliage[kind][variant].GetId().IsValid())
        {
            return false;   // far away, the crowns are all you see (boulders, all wood, still show)
        }
        const auto& model = foliage ? m_foliage[kind][variant] : m_wood[kind][variant];
        const bool material = foliage ? bool(m_leaves[kind][m_season]) : bool(m_bark[kind]);
        return model.GetId().IsValid() && material;
    }

    bool Forest::Step(int cellIndex)
    {
        auto it = m_cells.find(cellIndex);
        if (it == m_cells.end())
        {
            return true;
        }
        Cell& c = it->second;
        // what the new ring doesn't want goes first
        while (c.removeAt < c.handles.size())
        {
            if (m_budget <= 0) return false;
            Handle& h = c.handles[c.removeAt];
            if (Wanted(h.tree, h.foliage, c.ring))
            {
                ++c.removeAt;
                continue;
            }
            PutBy(TreeKey(h.kind, h.variant, h.foliage), AZStd::move(h.mesh), h.season < 0 ? c.season : h.season);
            --m_drawn;
            --m_budget;
            if (c.removeAt + 1 < c.handles.size()) c.handles[c.removeAt] = AZStd::move(c.handles.back());
            c.handles.pop_back();
        }
        if (c.ring == 0)
        {
            m_cells.erase(it);
            return true;
        }
        // then what it wants and the old ring didn't have
        const int cx = cellIndex % m_cellsX, cy = cellIndex / m_cellsX;
        const float x0 = m_originX + cx * m_cellSize, y0 = m_originY + cy * m_cellSize;
        const uint32_t first = m_offsets[cellIndex], count = m_offsets[cellIndex + 1] - first;
        while (c.cursor < count * 2)
        {
            const uint32_t i = first + c.cursor / 2;
            const bool foliage = (c.cursor % 2) == 0;
            if (!Wanted(i, foliage, c.ring) || Wanted(i, foliage, c.from))
            {
                ++c.cursor;
                continue;
            }
            if (m_budget <= 0) return false;
            ++c.cursor;
            const Tree& t = m_trees[i];
            const int kind = AZStd::min(t.kindVariant / 4, Kinds - 1), variant = AZStd::min(t.kindVariant % 4, Variants - 1);
            const AZ::Vector3 at(x0 + t.x / 65535.0f * m_cellSize, y0 + t.y / 65535.0f * m_cellSize, t.z / 50.0f - 100.0f);
            const float yaw = (t.yawSize >> 4) / 16.0f * 6.2831853f + (i % 7) * 0.05f;
            const float size = 0.55f + 0.04f * (t.yawSize & 15);
            const AZ::Transform tm(at, AZ::Quaternion::CreateRotationZ(yaw), size);
            const auto& model = foliage ? m_foliage[kind][variant] : m_wood[kind][variant];
            const auto& material = foliage ? (m_liveLeaves[kind] ? m_liveLeaves[kind] : m_leaves[kind][m_season]) : m_bark[kind];
            AZ::Render::MeshHandleDescriptor desc(model, AllLevels(model, material));
            desc.m_isRayTracingEnabled = false;
            int had = -1;
            Handle h{Take(TreeKey(kind, variant, foliage), desc, had), uint8_t(kind), foliage, uint8_t(variant)};
            if (had < 0)
            {
                m_meshes->SetMeshLodConfiguration(h.mesh, TreeLod());
            }
            h.season = int8_t(m_season);
            h.tree = i;
            m_meshes->SetTransform(h.mesh, tm);
            c.handles.push_back(AZStd::move(h));
            ++m_drawn;
        }
        c.busy = false;
        c.from = c.ring;
        c.season = m_season;
        return true;
    }

    void Forest::Update(const AZ::Vector3& camera)
    {
        if (!m_meshes || !MaterialsReady())
        {
            return;
        }
        if (m_hold == 7)
        {
            return;
        }
        // the first few seconds are the load: fill round the camera at once; after that, a budget a frame
        // a jump (a teleport, the camera cut to another shot): fill round the new spot fast for a couple of
        // seconds (the frames are slower, but the real trees are back at once; the impostors cover till then)
        if (m_updates > 0 && camera.GetDistance(m_lastCamera) > 40.0f) m_catchUp = 120;
        // where the camera is heading: the grass is built ahead of it (the owner, Dec 3: the grass didn't come in fast
        // enough in front of the train). The camera's step a frame, smoothed, projected ~90 frames on (at most 160 m).
        if (m_updates > 0 && camera.GetDistance(m_lastCamera) < 40.0f)
        {
            m_camStep = m_camStep * 0.9f + (camera - m_lastCamera) * 0.1f;
            AZ::Vector3 step = m_camStep;
            step.SetZ(0.0f);
            const float len = step.GetLength();
            // the grass reaches up to 4 times farther ahead once the camera is moving a good pace (~1 m a frame)
            const float want = 1.0f + 3.0f * AZStd::clamp((len - 0.05f) / 0.6f, 0.0f, 1.0f);
            // the reach eases toward what the speed asks (a few seconds), so tiles don't pop in and out with it
            const float stretch = m_grassAhead.GetZ() + (want - m_grassAhead.GetZ()) * 0.01f;
            const AZ::Vector3 dir = len > 0.05f ? step / len : AZ::Vector3(m_grassAhead.GetX(), m_grassAhead.GetY(), 0.0f);
            m_grassAhead = AZ::Vector3(dir.GetX(), dir.GetY(), stretch);
            m_grassLead = camera + dir * (GrassReach * (stretch - 1.0f));
        }
        else
        {
            // a jump (the camera cut to another shot): keep the reach as it was, so the far grass doesn't vanish and
            // come back (the owner, Dec 4: flashing in the distance)
            m_grassLead = camera;
        }
        if (m_updates % 60 == 0) Memory();
        m_lastCamera = camera;
        // the grass shrinks into the ground by its distance from the camera (our wind material type's fade)
        if (const auto& grass = m_grassMaterial[m_season])
        {
            if (!m_grassCameraIndex.IsValid()) m_grassCameraIndex = grass->FindPropertyIndex(AZ::Name("wind.camera"));
            if (!m_grassAheadIndex.IsValid()) m_grassAheadIndex = grass->FindPropertyIndex(AZ::Name("wind.ahead"));
            // (the shaders read the camera from the view now; this copy is only for the shadow views, and the heading changes
            // rarely: sending it seldom keeps the renderer from rebuilding every grass mesh, Dec 4)
            const float turned = AZ::Vector2(m_grassAhead.GetX() - m_grassAheadDirSent.GetX(), m_grassAhead.GetY() - m_grassAheadDirSent.GetY()).GetLength();
            if (m_grassCameraIndex.IsValid() && (camera.GetDistance(m_grassCameraAt) > m_feedCamera || std::fabs(m_grassAhead.GetZ() - m_grassAheadSent) > 0.25f ||
                turned > 0.2f))
            {
                auto feed = [&](const AZ::Data::Instance<AZ::RPI::Material>& g)
                {
                    if (!g) return;
                    g->SetPropertyValue(m_grassCameraIndex, camera);
                    if (m_grassAheadIndex.IsValid()) g->SetPropertyValue(m_grassAheadIndex, m_grassAhead);
                    g->Compile();
                };
                for (const auto& g : m_grassMaterial) feed(g);
                // the GPU grass: only this season's (the others are fed when the season changes to them)
                for (int l = 0; l < GpuLods; ++l) feed(m_tileMaterial[m_season][l]);
                m_frameFlags |= 1;   // (ih_spikes) the grass told of the camera
                feed(m_snowMaterial);
                feed(m_floodMaterial);
                m_grassCameraAt = camera;
                m_grassAheadSent = m_grassAhead.GetZ();
                m_grassAheadDirSent = m_grassAhead;
            }
        }
        // the passing train for the GPU grass to blow aside
        // (only while the train is near enough for its blast on the grass to be seen, and every few metres)
        const AZ::Vector2 trainMid(0.5f * (m_trainLine.GetX() + m_trainLine.GetZ()), 0.5f * (m_trainLine.GetY() + m_trainLine.GetW()));
        const bool trainNear = trainMid.GetDistance(AZ::Vector2(camera.GetX(), camera.GetY())) < 500.0f;
        if (trainNear && ((m_trainLine - m_trainLineSent).GetLength() > m_feedTrain || std::fabs(m_trainSpeed - m_trainSpeedSent) > 2.0f))
        {
            for (int l = 0; l < GpuLods; ++l)
            {
                const auto& g = m_tileMaterial[m_season][l];
                if (!g) continue;
                const auto line = g->FindPropertyIndex(AZ::Name("wind.trainLine"));
                const auto speed = g->FindPropertyIndex(AZ::Name("wind.trainSpeed"));
                if (!line.IsValid() || !speed.IsValid()) continue;
                g->SetPropertyValue(line, m_trainLine);
                g->SetPropertyValue(speed, m_trainSpeed);
                g->Compile();
            }
            m_trainLineSent = m_trainLine;
            m_frameFlags |= 2;
            m_trainSpeedSent = m_trainSpeed;
        }
        const bool hurry = m_updates++ < 240 || m_catchUp > 0;
        if (m_catchUp > 0) --m_catchUp;
        m_budget = hurry ? 3000 : m_meshesPerFrame;
        if (m_restyle)
        {
            Restyle();
        }
        if (!(m_hold & 4)) UpdateFar(camera);
        // the middle-distance cells and the impostor blocks change with the near trees (whose ring they fill in round):
        // on the same batch frames, so the renderer's price for new meshes is paid once there, not every frame
        const bool batchFrame = m_updates < 600 || m_catchUp > 0 || m_updates % AZStd::max(1, m_treeEvery) == 0;
        if (!(m_hold & 4) && batchFrame) UpdateMid(camera);
        if (!(m_hold & 4) && batchFrame) UpdateImpostors(camera);
        if (!(m_hold & 2))
        {
            // moving along: the grass gets a bigger share (a clump costs the renderer ~0.05 ms; a tree ~1 ms)
            const int was = m_budget;
            const int start = camera.GetDistance(m_grassLead) > 20.0f ? AZStd::max(m_budget, m_grassPerFrame) : m_budget;
            m_budget = start;
            if (m_gpuGrass && GpuGrassReady())
            {
                if (!m_gpuOn) { ClearCpuGrass(); m_gpuOn = true; }
                UpdateGpuGrass(camera);
                UpdateLive(camera);
                UpdateSnow(camera);
                UpdateFlood(camera);
            }
            else
            {
                if (m_gpuOn)
                {
                    // back to the clumps: the tiles are put by
                    for (auto& [key, t] : m_tiles) { m_meshes->SetTransform(t.mesh, AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, -60000.0f))); m_tilePool[t.lod].push_back(AZStd::move(t)); }
                    m_tiles.clear();
                    m_gpuOn = false;
                }
                UpdateGrass(camera);
            }
            const int used = start - m_budget;
            m_budget = start > was ? AZStd::max(0, was - used) : m_budget;   // the extra share doesn't carry on to the trees
        }
        // the trees have their own, smaller budget: a tree moved into place costs the renderer ~1 ms, a grass
        // clump ~0.05 (Dec 3, measured)
        if (!hurry) m_budget = AZStd::min(m_budget, m_treesPerFrame);
        if (m_trees.empty() || (m_hold & 1))
        {
            return;
        }
        // (Dec 7, FPS) the trees change in batches, every few frames: the renderer pays for any change to a tree model's
        // instances once a frame, whether one tree moved or a dozen (measured: 8 a frame ~30 fps, 2 a frame ~42, none 46)
        if (!hurry)
        {
            if (m_updates % AZStd::max(1, m_treeEvery) != 0) return;
            m_budget = m_treesPerFrame * AZStd::max(1, m_treeEvery);
        }
        const float fx = (camera.GetX() - m_originX) / m_cellSize, fy = (camera.GetY() - m_originY) / m_cellSize;
        const int reach = int(std::ceil(m_far / m_cellSize)) + 1;
        struct Want { float d; int cell; int ring; };
        AZStd::vector<Want> changes;
        const auto ringAt = [&](int cx, int cy, float& d)
        {
            const float dx = AZStd::max(0.0f, std::fabs(cx + 0.5f - fx) - 0.5f) * m_cellSize;
            const float dy = AZStd::max(0.0f, std::fabs(cy + 0.5f - fy) - 0.5f) * m_cellSize;
            d = std::sqrt(dx * dx + dy * dy);
            return d < m_near ? 2 : (d < m_far ? 1 : 0);
        };
        for (int cy = int(fy) - reach; cy <= int(fy) + reach; ++cy)
        {
            for (int cx = int(fx) - reach; cx <= int(fx) + reach; ++cx)
            {
                if (cx < 0 || cy < 0 || cx >= m_cellsX || cy >= m_cellsY)
                {
                    continue;
                }
                const int cell = cy * m_cellsX + cx;
                if (m_offsets[cell] == m_offsets[cell + 1])
                {
                    continue;
                }
                float d = 0;
                int ring = ringAt(cx, cy, d);
                auto it = m_cells.find(cell);
                const int now = it == m_cells.end() ? 0 : it->second.ring;
                // trees already drawn stay a while past the edge (memory for speed: going back, or the camera
                // cutting about, doesn't bring them in again)
                if (ring < now && d < m_near + m_keep) ring = now;
                if (ring != now)
                {
                    changes.push_back({d, cell, ring});
                }
            }
        }
        // cells a clearing has changed since they were drawn: dropped now, drawn again next time round without the trees
        for (size_t k = 0; k < m_dirty.size();)
        {
            auto it = m_cells.find(m_dirty[k]);
            if (it == m_cells.end() || it->second.ring == 0) { m_dirty[k] = m_dirty.back(); m_dirty.pop_back(); continue; }
            if (!it->second.busy)
            {
                changes.push_back({-1.0f, m_dirty[k], 0});
                m_dirty[k] = m_dirty.back();
                m_dirty.pop_back();
                continue;
            }
            ++k;
        }
        // cells that have gone out of reach altogether
        for (auto& [cell, c] : m_cells)
        {
            float d = 0;
            if (ringAt(cell % m_cellsX, cell / m_cellsX, d) == 0 && !(c.ring > 0 && d < m_near + m_keep))
            {
                changes.push_back({-1.0f, cell, 0});   // drop these first: frees the most
            }
        }
        AZStd::sort(changes.begin(), changes.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        // cells part-way through a change carry on first, a few meshes a frame (so nothing builds all at once)
        for (size_t k = 0; k < m_busy.size() && m_budget > 0;)
        {
            if (Step(m_busy[k]))
            {
                m_busy[k] = m_busy.back();
                m_busy.pop_back();
            }
            else
            {
                ++k;
            }
        }
        int started = 0;
        for (const Want& w : changes)
        {
            if (started >= ForestCellsPerFrame * (hurry ? 1 : AZStd::max(1, m_treeEvery)) || m_budget <= 0)
            {
                break;
            }
            auto it = m_cells.find(w.cell);
            if (it != m_cells.end() && (it->second.busy || it->second.ring == w.ring))
            {
                continue;   // still changing (or already listed): picked up again when it's done
            }
            if (it == m_cells.end())
            {
                if (w.ring == 0) continue;
                it = m_cells.emplace(w.cell, Cell{}).first;
            }
            Cell& c = it->second;
            c.from = c.ring;
            c.ring = w.ring;
            c.busy = true;
            c.removeAt = 0;
            c.cursor = 0;
            ++started;
            if (!Step(w.cell))
            {
                m_busy.push_back(w.cell);
            }
        }
        // a spare frame (nothing streaming in): make a tree mesh ahead of time
        if (!hurry && m_busy.empty() && changes.empty() && m_budget > 0) Prewarm();
    }

    AZStd::string Forest::FrameEvents()
    {
        // what the forest did since last asked, for ih_spikes: the parts that change materials or upload pictures, and
        // how many meshes it made or moved (each costs the renderer)
        static const char* names[] = {"grass camera", "grass train", "live grass map", "wind/snow", "flood", "pond map", "far stand-ins"};
        AZStd::string out;
        for (int b = 0; b < 7; ++b)
            if (m_frameFlags & (1 << b)) out += AZStd::string(out.empty() ? "" : ", ") + names[b];
        const int made = m_made - m_madeSeen, moved = m_reused - m_reusedSeen, imp = m_impMade - m_impSeen, mid = m_midMade - m_midSeen;
        if (made > 0) out += AZStd::string::format("%s%d trees made", out.empty() ? "" : ", ", made);
        if (moved > 0) out += AZStd::string::format("%s%d moved", out.empty() ? "" : ", ", moved);
        if (imp > 0) out += AZStd::string::format("%s%d impostor blocks", out.empty() ? "" : ", ", imp);
        if (mid > 0) out += AZStd::string::format("%s%d merged cells", out.empty() ? "" : ", ", mid);
        m_madeSeen = m_made; m_reusedSeen = m_reused; m_impSeen = m_impMade; m_midSeen = m_midMade;
        m_frameFlags = 0;
        return out.empty() ? AZStd::string("nothing") : out;
    }

    void Forest::Memory()
    {
#if defined(__linux__)
        if (FILE* f = fopen("/proc/self/statm", "r"))
        {
            unsigned long size = 0, resident = 0;
            if (fscanf(f, "%lu %lu", &size, &resident) == 2)
            {
                m_rssGB = float(double(resident) * double(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0 * 1024.0));
            }
            fclose(f);
        }
#endif
        if (!m_overCap && m_rssGB > m_memCapGB - 0.5f)
        {
            m_overCap = true;
            m_keepWas = m_keep;
            m_keep = 0.0f;   // drawn trees go as soon as they're past the edge
            AZ_TracePrintf("Forest", "memory %.1f GB, near the %.0f GB cap: freeing put-by meshes, not keeping trees past the edge\n", m_rssGB, m_memCapGB);
        }
        else if (m_overCap && m_rssGB < m_memCapGB - 2.0f)
        {
            m_overCap = false;
            m_keep = m_keepWas;
        }
        if (m_overCap)
        {
            // free the biggest stacks of put-by meshes first, a few each second (freeing costs the renderer too)
            for (int n = 0; n < 40; ++n)
            {
                auto biggest = m_pool.end();
                for (auto it = m_pool.begin(); it != m_pool.end(); ++it)
                {
                    if (!it->second.empty() && (biggest == m_pool.end() || it->second.size() > biggest->second.size())) biggest = it;
                }
                if (biggest == m_pool.end()) break;
                m_meshes->ReleaseMesh(biggest->second.back().mesh);
                biggest->second.pop_back();
            }
        }
    }

    void Forest::Prewarm()
    {
        if (m_overCap || m_rssGB > m_memCapGB - 2.0f || m_prewarmPerKey <= 0) return;
        // round the tree kinds: the first one short of its stock gets one more
        const int keys = Kinds * Variants * 2;
        for (int n = 0; n < keys; ++n)
        {
            const int k = (m_prewarmNext + n) % keys;
            const int kind = k / (Variants * 2), variant = (k / 2) % Variants;
            const bool foliage = (k % 2) == 0;
            const uint32_t key = TreeKey(kind, variant, foliage);
            auto it = m_pool.find(key);
            if (it != m_pool.end() && int(it->second.size()) >= m_prewarmPerKey) continue;
            const auto& model = foliage ? m_foliage[kind][variant] : m_wood[kind][variant];
            if (!model.IsReady()) continue;
            const auto& material = foliage ? (m_liveLeaves[kind] ? m_liveLeaves[kind] : m_leaves[kind][m_season]) : m_bark[kind];
            AZ::Render::MeshHandleDescriptor desc(model, AllLevels(model, material));
            desc.m_isRayTracingEnabled = false;
            MeshHandle mesh = m_meshes->AcquireMesh(desc);
            m_meshes->SetMeshLodConfiguration(mesh, TreeLod());
            PutBy(key, AZStd::move(mesh), m_season);
            ++m_prewarmMade;
            m_prewarmNext = k + 1;
            return;   // one a frame
        }
    }

    void Forest::SetSeason(int season)
    {
        // the new season's materials go on a little at a time (Restyle, each frame): all at once stalled for seconds
        const int was = m_season;
        m_season = AZStd::clamp(season, 0, Seasons - 1);
        m_restyle = true;   // the grass and the far stand-ins, a few a frame
        if (m_ready) ApplySeason();   // the trees: their shared leaves, at once
        if ((was == 3) != (m_season == 3))
        {
            // into or out of winter: the grass goes, or comes back. Every patch is built again (a few clumps a frame;
            // the old clumps are put by a few a frame too)
            for (auto& [key, patch] : m_grassCells)
            {
                for (size_t i = 0; i < patch.handles.size(); ++i)
                {
                    m_putQueue.push_back({i < patch.keys.size() ? patch.keys[i] : GrassKey(0), AZStd::move(patch.handles[i]), patch.season});
                }
                patch.handles.clear();
                patch.keys.clear();
                patch.cursor = 0;
                patch.season = m_season;
                if (!patch.busy)
                {
                    patch.busy = true;
                    m_grassBusy.push_back(key);
                }
            }
        }
    }

    void Forest::Restyle()
    {
        int left = m_restylePerFrame;
        // nearest things first would be nicer; grass first (it's all near), then trees, then the far stand-ins
        for (auto& [id, patch] : m_grassCells)
        {
            if (patch.season == m_season) continue;
            if (left <= 0) return;
            for (size_t i = 0; i < patch.handles.size(); ++i)
            {
                // the grass clumps take the season's grass; flowers, pebbles and twigs keep their own
                const bool grass = i >= patch.keys.size() || (patch.keys[i] >> 24) == 2u;
                if (grass && m_grassMaterial[m_season]) m_meshes->SetCustomMaterials(patch.handles[i], m_grassMaterial[m_season]);
            }
            left -= int(patch.handles.size());
            patch.season = m_season;
        }
        // (the trees wear their kind's live leaves, changed in ApplySeason: nothing to do per tree)
        for (auto& [id, far] : m_farCells)
        {
            if (far.season == m_season) continue;
            if (left <= 0) return;
            if (far.built && m_farMaterial[m_season])
            {
                m_meshes->SetCustomMaterials(far.mesh, m_farMaterial[m_season]);
            }
            left -= 50;
            far.season = m_season;
        }
        m_restyle = false;
    }

    AZ::RPI::Cullable::LodConfiguration Forest::TreeLod() const
    {
        AZ::RPI::Cullable::LodConfiguration config;
        config.m_qualityDecayRate = m_lodDecay;
        config.m_minimumScreenCoverage = m_minCoverPx / 1080.0f;
        return config;
    }

    void Forest::SetDistances(float grassScale, float treesNear, float forestFar, float waterReach)
    {
        const float scale = AZStd::clamp(grassScale, 0.3f, 3.0f);
        if (std::fabs(scale - m_grassScale) > 0.01f)
        {
            m_grassScale = scale;
            m_gpuNear = 45.0f * scale;
            m_gpuMid = 95.0f * scale;
            m_gpuFar = 130.0f * scale;
            ScaleGrassMaterials();
        }
        m_near = AZStd::clamp(treesNear, 40.0f, 600.0f);
        m_far = AZStd::max(m_far, m_near);
        m_impFar = AZStd::clamp(forestFar, m_near, 9000.0f);
        m_farStart = AZStd::max(m_near, m_impFar - 100.0f);
        m_snowReach = AZStd::clamp(waterReach * 0.4f, 60.0f, 600.0f);
        m_floodReach = AZStd::clamp(waterReach, 120.0f, 1500.0f);
        const float waterFade = m_floodReach;
        if (m_floodMaterial)
        {
            const auto end = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.fadeEnd"));
            if (end.IsValid()) { m_floodMaterial->SetPropertyValue(end, waterFade); m_floodMaterial->Compile(); }
        }
        if (m_snowMaterial)
        {
            const auto end = m_snowMaterial->FindPropertyIndex(AZ::Name("wind.fadeEnd"));
            if (end.IsValid()) { m_snowMaterial->SetPropertyValue(end, m_snowReach); m_snowMaterial->Compile(); }
        }
    }

    void Forest::ScaleGrassMaterials()
    {
        // the near, middle and far tiles' handover bands (Tools/make_grass.py: near 0-60, mid 45-110, far 95-160 m)
        static const float ends[GpuLods] = {60.0f, 110.0f, 160.0f, 60.0f}, lengths[GpuLods] = {15.0f, 15.0f, 30.0f, 15.0f};
        static const float ins[GpuLods] = {0.0f, 45.0f, 95.0f, 0.0f}, inLengths[GpuLods] = {15.0f, 15.0f, 15.0f, 15.0f};
        for (int s = 0; s < Seasons; ++s)
            for (int l = 0; l < GpuLods; ++l)
            {
                const auto& mat = m_tileMaterial[s][l];
                if (!mat) continue;
                auto set = [&](const char* name, float v) { const auto i = mat->FindPropertyIndex(AZ::Name(name)); if (i.IsValid()) mat->SetPropertyValue(i, v); };
                set("wind.fadeEnd", ends[l] * m_grassScale);
                set("wind.fadeLength", lengths[l] * m_grassScale);
                set("wind.grassFadeIn", ins[l] * m_grassScale);
                set("wind.grassFadeInLength", inLengths[l] * m_grassScale);
                mat->Compile();
            }
    }

    AZStd::string Forest::Command(const AZStd::vector<AZStd::string>& args)
    {
        if (args.size() > 1 && args[0] == "budget")
        {
            m_meshesPerFrame = AZStd::clamp(atoi(args[1].c_str()), 1, 5000);
            if (args.size() > 2) m_restylePerFrame = AZStd::clamp(atoi(args[2].c_str()), 1, 100000);
            if (args.size() > 3) m_treesPerFrame = AZStd::clamp(atoi(args[3].c_str()), 1, 5000);
            if (args.size() > 4) m_treeEvery = AZStd::clamp(atoi(args[4].c_str()), 1, 120);
            return AZStd::string::format("up to %d meshes a frame (%d trees a frame, changed every %d frames) and %d season changes",
                m_meshesPerFrame, m_treesPerFrame, m_treeEvery, m_restylePerFrame);
        }
        if (args.size() > 1 && args[0] == "imp")
        {
            // ih_forest imp <to m>: how far the impostors reach (the flat stand-ins start just inside it)
            m_impFar = AZStd::clamp(float(atof(args[1].c_str())), 0.0f, 9000.0f);
            m_farStart = AZStd::max(m_near, m_impFar - 100.0f);
            return AZStd::string::format("impostors to %.0f m, stand-ins from %.0f m", m_impFar, m_farStart);
        }
        if (args.size() > 1 && args[0] == "mid")
        {
            // ih_forest mid <every tree to m> [one in thin crowns to m] [thin]: the merged middle distance
            m_midAll = AZStd::clamp(float(atof(args[1].c_str())), 0.0f, 5000.0f);
            if (args.size() > 2) m_midFar = AZStd::clamp(float(atof(args[2].c_str())), m_midAll, 8000.0f);
            if (args.size() > 3) m_midThin = AZStd::clamp(atoi(args[3].c_str()), 1, 50);
            for (auto& [cell, mid] : m_mid) mid.level = -1;   // rebuilt by the new distances, a couple a frame
            return AZStd::string::format("merged trees: all to %.0f m, one in %d crowns to %.0f m", m_midAll, m_midThin, m_midFar);
        }
        if (args.size() > 1 && args[0] == "gpu")
        {
            m_gpuGrass = atoi(args[1].c_str()) != 0;
            if (args.size() > 4) { m_gpuNear = float(atof(args[2].c_str())); m_gpuMid = float(atof(args[3].c_str())); m_gpuFar = float(atof(args[4].c_str())); }
            size_t pooled = 0;
            for (const auto& p : m_tilePool) pooled += p.size();
            size_t flowerTiles = 0;
            for (const auto& [key, t] : m_tiles) if (t.lod == FlowerLod) ++flowerTiles;
            return AZStd::string::format("GPU grass %s (%s): %zu tiles, %zu put by, %d made; near %.0f mid %.0f far %.0f m; "
                "flowers: %zu tiles (model %s, material %s)",
                m_gpuGrass ? "on" : "off", GpuGrassReady() ? "ready" : "not loaded", m_tiles.size(), pooled, m_tilesMade, m_gpuNear, m_gpuMid, m_gpuFar,
                flowerTiles, m_tileModel[FlowerLod].IsReady() ? "ready" : (m_tileModel[FlowerLod].GetId().IsValid() ? "loading" : "not found"),
                m_tileMaterial[m_season][FlowerLod] ? "ready" : "missing");
        }
        if (args.size() > 3 && args[0] == "clear")
        {
            AddClearing(float(atof(args[1].c_str())), float(atof(args[2].c_str())), float(atof(args[3].c_str())));
            return AZStd::string::format("cleared; %zu cells to draw again", m_dirty.size());
        }
        if (!args.empty() && args[0] == "clearings")
        {
            // ih_forest clearings [x y r]: how many clearings and felled trees, and the trees standing within r of a point
            size_t felled = 0;
            for (bool f : m_felled) felled += f ? 1 : 0;
            AZStd::string out = AZStd::string::format("%zu clearings, %zu of %zu trees felled", m_clearings.size(), felled, m_trees.size());
            if (args.size() > 3 && !m_trees.empty())
            {
                const float x = float(atof(args[1].c_str())), y = float(atof(args[2].c_str())), r = float(atof(args[3].c_str()));
                int standing = 0, gone = 0;
                for (int cy = AZStd::max(0, int((y - r - m_originY) / m_cellSize)); cy <= AZStd::min(m_cellsY - 1, int((y + r - m_originY) / m_cellSize)); ++cy)
                    for (int cx = AZStd::max(0, int((x - r - m_originX) / m_cellSize)); cx <= AZStd::min(m_cellsX - 1, int((x + r - m_originX) / m_cellSize)); ++cx)
                    {
                        const int cell = cy * m_cellsX + cx;
                        const float x0 = m_originX + cx * m_cellSize, y0 = m_originY + cy * m_cellSize;
                        for (uint32_t i = m_offsets[cell]; i < m_offsets[cell + 1]; ++i)
                        {
                            const float dx = x0 + m_trees[i].x / 65535.0f * m_cellSize - x, dy = y0 + m_trees[i].y / 65535.0f * m_cellSize - y;
                            if (dx * dx + dy * dy < r * r) ++((i < m_felled.size() && m_felled[i]) ? gone : standing);
                        }
                    }
                out += AZStd::string::format("; within %.0f m of (%.0f, %.0f): %d standing, %d felled", r, x, y, standing, gone);
            }
            for (size_t k = m_clearings.size() > 6 ? m_clearings.size() - 6 : 0; k < m_clearings.size(); ++k)
                out += AZStd::string::format("; (%.0f, %.0f) r %.0f", m_clearings[k].GetX(), m_clearings[k].GetY(), m_clearings[k].GetZ());
            return out;
        }
        if (!args.empty() && args[0] == "mem")
        {
            if (args.size() > 1) m_memCapGB = AZStd::clamp(float(atof(args[1].c_str())), 4.0f, 28.0f);
            if (args.size() > 2) m_prewarmPerKey = AZStd::clamp(atoi(args[2].c_str()), 0, 2000);
            Memory();
            size_t pooled = 0;
            for (auto& [key, list] : m_pool) pooled += list.size();
            return AZStd::string::format("memory %.1f GB of a %.0f GB cap%s; %zu meshes put by (%d made ahead), stock %d per tree kind",
                m_rssGB, m_memCapGB, m_overCap ? " (OVER: freeing)" : "", pooled, m_prewarmMade, m_prewarmPerKey);
        }
        if (!args.empty() && args[0] == "stats")
        {
            size_t pooled = 0;
            for (auto& [key, list] : m_pool) pooled += list.size();
            size_t midCells = 0;
            for (auto& [cell, mid] : m_mid) midCells += mid.built ? 1 : 0;
            const AZStd::string out = AZStd::string::format("%d trees drawn, %zu merged cells, %zu impostor blocks, %zu grass patches; since last asked %d meshes made, %d taken over, %d merged cells, %d impostor blocks built; %zu put by",
                m_drawn, midCells, m_imp.size(), m_grassCells.size(), m_made, m_reused, m_midMade, m_impMade, pooled);
            m_made = m_reused = m_midMade = m_impMade = 0;
            m_madeSeen = m_reusedSeen = m_impSeen = m_midSeen = 0;
            return out;
        }
        if (!args.empty() && args[0] == "feed")
        {
            // how far the camera (and the train) move before the grass materials hear of it: each time they do, every
            // mesh drawn with them is rebuilt by the renderer (Dec 4: the FPS drop while moving)
            if (args.size() > 1) m_feedCamera = float(atof(args[1].c_str()));
            if (args.size() > 2) m_feedTrain = float(atof(args[2].c_str()));
            return AZStd::string::format("grass materials told of the camera every %.1f m, the train every %.1f m", m_feedCamera, m_feedTrain);
        }
        if (args.size() > 1 && args[0] == "hold")
        {
            // 1 holds everything; or add up 1 trees, 2 grass, 4 far stand-ins (8: just the trees, 9 none... see below)
            const int v = atoi(args[1].c_str());
            m_hold = v == 1 ? 7 : (v & 7);
            if (v == 8) m_hold = 1;
            return AZStd::string::format("held:%s%s%s", (m_hold & 1) ? " trees" : "", (m_hold & 2) ? " grass" : "", (m_hold & 4) ? " far" : "");
        }
        if (args.size() > 1 && args[0] == "lod" && atof(args[1].c_str()) > 0.0)
        {
            // ih_forest lod <decay 0-1> [cover px]: how soon trees step down to simpler models, and how small they
            // may get before they aren't drawn
            m_lodDecay = AZStd::clamp(float(atof(args[1].c_str())), 0.05f, 0.99f);
            if (args.size() > 2) m_minCoverPx = AZStd::clamp(float(atof(args[2].c_str())), 0.1f, 40.0f);
            for (auto& [id, cell] : m_cells)
            {
                for (Handle& h : cell.handles) m_meshes->SetMeshLodConfiguration(h.mesh, TreeLod());
            }
            return AZStd::string::format("trees step down at decay %.2f, drawn down to %.1f px", m_lodDecay, m_minCoverPx);
        }
        if (!args.empty() && args[0] == "lod")
        {
            // a test: every tree at one level of detail (-1 back to by distance), and what each model holds
            const int lod = args.size() > 1 ? atoi(args[1].c_str()) : -1;
            AZ::RPI::Cullable::LodConfiguration config = TreeLod();
            config.m_lodType = lod < 0 ? AZ::RPI::Cullable::LodType::Default : AZ::RPI::Cullable::LodType::SpecificLod;
            config.m_lodOverride = AZ::RPI::Cullable::LodOverride(AZStd::max(lod, 0));
            for (auto& [id, cell] : m_cells)
            {
                for (Handle& h : cell.handles) m_meshes->SetMeshLodConfiguration(h.mesh, config);
            }
            AZStd::string out = AZStd::string::format("trees at level %d;", lod);
            const auto& model = m_foliage[0][0];
            if (model.IsReady())
            {
                out += AZStd::string::format(" %s foliage: %zu levels, slots", ForestKinds[0], size_t(model->GetLodCount()));
                for (const auto& [stableId, slot] : model->GetMaterialSlots())
                    out += AZStd::string::format(" %u", unsigned(stableId));
                out += AZStd::string::format("; map %zu entries", AllLevels(model, m_leaves[0][m_season]).size());
            }
            else
            {
                out += " first foliage model not ready";
            }
            return out;
        }
        if (args.size() > 0) m_near = AZStd::clamp(float(atof(args[0].c_str())), 0.0f, 5000.0f);
        if (args.size() > 1) m_far = AZStd::clamp(float(atof(args[1].c_str())), m_near, 8000.0f);
        if (args.size() > 2) m_thin = AZStd::clamp(atoi(args[2].c_str()), 1, 50);
        if (args.size() > 3) m_farStart = AZStd::clamp(float(atof(args[3].c_str())), 100.0f, m_farEnd);
        return AZStd::string::format("every tree to %.0f m, one in %d to %.0f m, stand-ins from %.0f m; %d meshes drawn of %zu trees",
            m_near, m_thin, m_far, m_farStart, m_drawn, m_trees.size());
    }
}

namespace IronHorizon
{
    bool Forest::LoadFar(const char* path)
    {
        AZStd::vector<char> data;
        if (!ReadForestFile(path, "IHFF", data))
        {
            return false;
        }
        int version = 0;
        memcpy(&version, &data[4], 4);
        memcpy(&m_farCellSize, &data[8], 4);
        memcpy(&m_farOriginX, &data[12], 4);
        memcpy(&m_farOriginY, &data[16], 4);
        memcpy(&m_farCellsX, &data[20], 4);
        memcpy(&m_farCellsY, &data[24], 4);
        const size_t sizesAt = 28, offsetsAt = sizesAt + Kinds * 8;
        const size_t cells = size_t(m_farCellsX) * m_farCellsY;
        const size_t treesAt = offsetsAt + (cells + 1) * 4;
        if (version != 1 || data.size() < treesAt)
        {
            return false;
        }
        memcpy(m_farSize, &data[sizesAt], Kinds * 8);
        m_farOffsets.resize(cells + 1);
        memcpy(m_farOffsets.data(), &data[offsetsAt], (cells + 1) * 4);
        m_farTrees.resize((data.size() - treesAt) / sizeof(Tree));
        memcpy(m_farTrees.data(), &data[treesAt], m_farTrees.size() * sizeof(Tree));
        AZ_Printf("IronHorizon", "Forest: %zu far stand-ins in %d x %d cells", m_farTrees.size(), m_farCellsX, m_farCellsY);
        return true;
    }

    void Forest::BuildFar(int cell)
    {
        m_frameFlags |= 64;
        FarCell& far = m_farCells[cell];
        far.built = true;
        const uint32_t first = m_farOffsets[cell], last = m_farOffsets[cell + 1];
        const AZ::Data::Instance<AZ::RPI::Material>& material = m_farMaterial[m_season];
        if (first == last || !material)
        {
            far.built = false;
            far.shown = false;
            return;
        }
        // Each stand-in: two pictures crossed at right angles, turned its own way, standing on its foot.
        const int cx = cell % m_farCellsX, cy = cell / m_farCellsX;
        const float x0 = m_farOriginX + cx * m_farCellSize, y0 = m_farOriginY + cy * m_farCellSize;
        const uint32_t count = last - first;
        AZStd::vector<float> positions, normals, tangents, bitangents, uvs;
        AZStd::vector<uint32_t> indices;
        positions.reserve(count * 24);
        AZ::Aabb box = AZ::Aabb::CreateNull();
        for (uint32_t i = first; i < last; ++i)
        {
            const Tree& t = m_farTrees[i];
            const int kind = AZStd::min(t.kindVariant / 4, Kinds - 1);
            const float size = 0.55f + 0.04f * (t.yawSize & 15);
            const float w = m_farSize[kind][0] * size, h = m_farSize[kind][1] * size;
            const AZ::Vector3 foot(x0 + t.x / 65535.0f * m_farCellSize, y0 + t.y / 65535.0f * m_farCellSize, t.z / 50.0f - 100.0f);
            const float yaw = (t.yawSize >> 4) / 16.0f * 3.14159265f;
            const float u0 = float(kind % 4) / 4.0f, u1 = u0 + 0.25f;
            const float v0 = float(kind / 4) * 0.25f, v1 = v0 + 0.25f;
            for (int q = 0; q < 2; ++q)
            {
                const float a = yaw + q * 1.5707963f;
                const AZ::Vector3 side(std::cos(a) * w * 0.5f, std::sin(a) * w * 0.5f, 0.0f);
                const AZ::Vector3 up(0.0f, 0.0f, h);
                const AZ::Vector3 corners[4] = {foot - side, foot + side, foot + side + up, foot - side + up};
                const float cu[4] = {u0, u1, u1, u0}, cv[4] = {v1, v1, v0, v0};
                // lit as a crown, mostly from above (not as a flat board)
                AZ::Vector3 n = AZ::Vector3(-std::sin(a), std::cos(a), 0.0f) * 0.35f + AZ::Vector3(0, 0, 1);
                n.Normalize();
                const AZ::Vector3 tan = side.GetNormalized();
                const AZ::Vector3 bit = n.Cross(tan);
                const uint32_t base = uint32_t(positions.size() / 3);
                for (int c = 0; c < 4; ++c)
                {
                    positions.insert(positions.end(), {corners[c].GetX(), corners[c].GetY(), corners[c].GetZ()});
                    normals.insert(normals.end(), {n.GetX(), n.GetY(), n.GetZ()});
                    tangents.insert(tangents.end(), {tan.GetX(), tan.GetY(), tan.GetZ(), 1.0f});
                    bitangents.insert(bitangents.end(), {bit.GetX(), bit.GetY(), bit.GetZ()});
                    uvs.insert(uvs.end(), {cu[c], cv[c]});
                    box.AddPoint(corners[c]);
                }
                indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            }
        }
        const uint32_t verts = uint32_t(positions.size() / 3), icount = uint32_t(indices.size());
        const AZ::Data::AssetId lodId = AZ::Uuid::CreateRandom();
        AZ::Data::Asset<AZ::RPI::ModelLodAsset> lod = AZ::Data::AssetManager::Instance().CreateAsset(lodId,
            azrtti_typeid<AZ::RPI::ModelLodAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelLodAssetCreator lodCreator;
        lodCreator.Begin(lodId);
        lodCreator.BeginMesh();
        lodCreator.SetMeshAabb(box);
        lodCreator.SetMeshMaterialSlot(0);
        lodCreator.SetMeshIndexBuffer({MakeBuffer(indices.data(), icount, sizeof(uint32_t)),
                                       AZ::RHI::BufferViewDescriptor::CreateTyped(0, icount, AZ::RHI::Format::R32_UINT)});
        auto stream = [&](const char* semantic, const AZStd::vector<float>& data, uint32_t floats, AZ::RHI::Format format)
        {
            lodCreator.AddMeshStreamBuffer(AZ::RHI::ShaderSemantic(AZ::Name(semantic)), AZ::Name(),
                {MakeBuffer(data.data(), verts, floats * sizeof(float)), AZ::RHI::BufferViewDescriptor::CreateTyped(0, verts, format)});
        };
        stream("POSITION", positions, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("NORMAL", normals, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("TANGENT", tangents, 4, AZ::RHI::Format::R32G32B32A32_FLOAT);
        stream("BITANGENT", bitangents, 3, AZ::RHI::Format::R32G32B32_FLOAT);
        stream("UV", uvs, 2, AZ::RHI::Format::R32G32_FLOAT);
        lodCreator.EndMesh();
        lodCreator.End(lod);
        const AZ::Data::AssetId modelId = AZ::Uuid::CreateRandom();
        AZ::Data::Asset<AZ::RPI::ModelAsset> model = AZ::Data::AssetManager::Instance().CreateAsset(modelId,
            azrtti_typeid<AZ::RPI::ModelAsset>(), AZ::Data::AssetLoadBehavior::PreLoad);
        AZ::RPI::ModelAssetCreator modelCreator;
        modelCreator.Begin(modelId);
        modelCreator.SetName(AZStd::string::format("FarForest%d", cell));
        AZ::RPI::ModelMaterialSlot slot;
        slot.m_stableId = 0;
        slot.m_displayName = AZ::Name("far trees");
        slot.m_defaultMaterialAsset = m_farAsset[m_season];
        modelCreator.AddMaterialSlot(slot);
        modelCreator.AddLodAsset(AZStd::move(lod));
        modelCreator.End(model);
        AZ::Render::MeshHandleDescriptor desc(model, material);
        desc.m_isRayTracingEnabled = false;
        far.mesh = m_meshes->AcquireMesh(desc);
        m_meshes->SetTransform(far.mesh, AZ::Transform::CreateIdentity());
        far.shown = true;
        far.season = m_season;
    }

    void Forest::UpdateFar(const AZ::Vector3& camera)
    {
        if (m_farTrees.empty())
        {
            return;
        }
        const float fx = (camera.GetX() - m_farOriginX) / m_farCellSize, fy = (camera.GetY() - m_farOriginY) / m_farCellSize;
        int builds = 0;
        struct Want { float d; int cell; };
        AZStd::vector<Want> toBuild;
        for (int cy = 0; cy < m_farCellsY; ++cy)
        {
            for (int cx = 0; cx < m_farCellsX; ++cx)
            {
                const int cell = cy * m_farCellsX + cx;
                if (m_farOffsets[cell] == m_farOffsets[cell + 1])
                {
                    continue;
                }
                const float dx = AZStd::max(0.0f, std::fabs(cx + 0.5f - fx) - 0.5f) * m_farCellSize;
                const float dy = AZStd::max(0.0f, std::fabs(cy + 0.5f - fy) - 0.5f) * m_farCellSize;
                const float d = std::sqrt(dx * dx + dy * dy);
                const bool want = d >= m_farStart && d < m_farEnd;
                auto it = m_farCells.find(cell);
                const bool built = it != m_farCells.end() && it->second.built;
                if (want && !built)
                {
                    toBuild.push_back({d, cell});
                }
                else if (want && built && !it->second.shown)
                {
                    // back in the band: put back where it was made (it's kept, not made again: making a mesh costs the
                    // renderer far more than moving one, and while the train ran it was a cell or two every frame)
                    m_meshes->SetTransform(it->second.mesh, AZ::Transform::CreateIdentity());
                    it->second.shown = true;
                }
                else if (built && !want && (d < m_farStart || d > m_farEnd + 3000.0f))
                {
                    if (d > m_farEnd + 3000.0f)
                    {
                        // well out of reach: let it go
                        m_meshes->ReleaseMesh(it->second.mesh);
                        it->second.built = false;
                        it->second.shown = false;
                    }
                    else if (it->second.shown)
                    {
                        // inside the real trees' ring: out of sight far below the ground (hiding an instanced mesh
                        // didn't take, and the flat pictures stood among the real trees round the camera)
                        m_meshes->SetTransform(it->second.mesh, AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, -60000.0f)));
                        it->second.shown = false;
                    }
                }
                else if (built && !want && it->second.shown)
                {
                    m_meshes->SetTransform(it->second.mesh, AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, -60000.0f)));
                    it->second.shown = false;
                }
            }
        }
        AZStd::sort(toBuild.begin(), toBuild.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        for (const Want& w : toBuild)
        {
            if (builds++ >= 2)   // two cells a frame: no hitch
            {
                break;
            }
            BuildFar(w.cell);
        }
    }
}

namespace IronHorizon
{
    bool Forest::LoadGrass(const char* path)
    {
        AZStd::vector<char> data;
        if (!ReadForestFile(path, "IHGR", data))
        {
            return false;
        }
        int version = 0;
        memcpy(&version, &data[4], 4);
        memcpy(&m_grassN, &data[8], 4);
        memcpy(&m_grassOriginX, &data[12], 4);
        memcpy(&m_grassOriginY, &data[16], 4);
        memcpy(&m_grassMapCell, &data[20], 4);
        const size_t at = 24, cells = size_t(m_grassN) * m_grassN;
        if ((version != 1 && version != 2) || data.size() < at + cells)
        {
            m_grassN = 0;
            return false;
        }
        m_grassMap.assign(reinterpret_cast<const uint8_t*>(&data[at]), reinterpret_cast<const uint8_t*>(&data[at]) + cells);
        m_soilMap.clear();
        if (version >= 2 && data.size() >= at + cells * 2)
        {
            m_soilMap.assign(reinterpret_cast<const uint8_t*>(&data[at + cells]), reinterpret_cast<const uint8_t*>(&data[at + cells]) + cells);
        }
        m_cover.SetBase(std::vector<std::uint8_t>(m_grassMap.begin(), m_grassMap.end()), m_grassN, m_grassOriginX, m_grassOriginY, m_grassMapCell);
        return true;
    }

    int Forest::SoilAt(float x, float y) const
    {
        if (m_soilMap.empty() || m_grassN <= 0) return 0;
        const int i = int(std::floor((x - m_grassOriginX) / m_grassMapCell)), j = int(std::floor((y - m_grassOriginY) / m_grassMapCell));
        if (i < 0 || j < 0 || i >= m_grassN || j >= m_grassN) return 0;
        return AZStd::min(int(m_soilMap[size_t(j) * m_grassN + i]), 2);
    }

    int Forest::GrassBand(int gx, int gy, const AZ::Vector3& camera) const
    {
        // how thin a patch is, by how far its middle is from the camera: band 0 full, then thinner every 10 m
        // measured in an oval reaching m_grassAhead.z times farther the way the camera is heading (as the grass
        // material's fade does), so the grass stands far out in front of a moving train
        const float dx = (gx + 0.5f) * GrassCell - camera.GetX(), dy = (gy + 0.5f) * GrassCell - camera.GetY();
        float along = dx * m_grassAhead.GetX() + dy * m_grassAhead.GetY();
        const float sx = dx - along * m_grassAhead.GetX(), sy = dy - along * m_grassAhead.GetY();
        if (along > 0.0f) along /= AZStd::max(m_grassAhead.GetZ(), 1.0f);
        const float d = std::sqrt(along * along + sx * sx + sy * sy);
        return d < GrassFull ? 0 : 1 + int((d - GrassFull) / 10.0f);
    }

    void Forest::ShowGrass(int gx, int gy, int band)
    {
        const int64_t key = (int64_t(gy) << 32) | uint32_t(gx);
        GrassPatch& patch = m_grassCells[key];
        patch.band = band;
        patch.day = m_cover.Day();
        patch.season = m_season;
        patch.cursor = 0;
        if (!BuildGrass(key) && !patch.busy)
        {
            patch.busy = true;
            m_grassBusy.push_back(key);
        }
    }

    bool Forest::BuildGrass(int64_t key)
    {
        auto found = m_grassCells.find(key);
        if (found == m_grassCells.end())
        {
            return true;
        }
        GrassPatch& patch = found->second;
        const int gx = int(int32_t(uint32_t(key))), gy = int(int32_t(key >> 32));
        const int band = patch.band;
        // full near the camera, then fewer clumps, each wider so the meadow stays as thick, fading out by GrassReach so
        // there's no edge to see (the ground's own grass picture carries on past it)
        const float thin = AZStd::clamp(1.0f - band * 10.0f / (GrassReach - GrassFull), 0.0f, 1.0f);
        const float keepFar = thin * thin;
        const float widen = AZStd::min(1.0f / AZStd::max(thin, 0.01f), 3.0f) * GrassWiden;
        const auto& material = m_grassMaterial[m_season];
        if (!material || thin <= 0.0f)
        {
            return true;
        }
        const int steps = int(GrassCell / GrassSpacing);
        for (; patch.cursor < steps * steps; ++patch.cursor)
        {
            if (m_budget <= 0)
            {
                return false;
            }
            const int i = patch.cursor % steps, j = patch.cursor / steps;
            // the same clumps in the same places every time this patch comes into view (a hash of where it is and
            // which little square, so a patch built over several frames comes out the same)
            uint32_t seed = (uint32_t(gx) * 73856093u ^ uint32_t(gy) * 19349663u) + uint32_t(patch.cursor) * 2654435761u;
            const auto random = [&seed]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / float(1 << 24); };
            {
                // anywhere in its little square (a fixed grid with a small wobble showed as planted rows where the
                // grass is thin, under the trees)
                const float x = (gx + (i + random()) / steps) * GrassCell;
                const float y = (gy + (j + random()) / steps) * GrassCell;
                // how much grass stands here now (the living cover: bare where dug, coming back as it regrows)
                float grass = float(m_cover.Grass(x, y));
                // the right-of-way: mown short out to ~15 m each side, thin and worn on the walked shoulder (3-5 m)
                const float line = LineDistance(x, y);
                const float mow = line >= 18.0f ? 1.0f : (line <= 14.0f ? 0.4f : 0.4f + 0.6f * (line - 14.0f) / 4.0f);
                if (line < 5.0f) grass *= AZStd::clamp((line - 3.0f) / 2.0f, 0.0f, 1.0f) * 0.6f + 0.15f;
                // thin grass grows in clumps and patches (where light gets through, on a root mound), not evenly
                if (grass < 0.6f)
                {
                    const float patchiness = (0.6f - grass) / 0.6f;
                    const float n = LitterNoise(x / 2.5f + 31.0f, y / 2.5f) * 0.6f + LitterNoise(x / 9.0f, y / 9.0f + 7.0f) * 0.4f;
                    grass *= 1.0f + patchiness * (AZStd::clamp((n - 0.45f) / 0.2f, 0.0f, 1.0f) * 2.0f - 1.0f);
                }
                const int clump = int(random() * GrassClumps) % GrassClumps;
                const float yaw = random() * 6.2831853f, size = (0.7f + random() * 0.6f) * (0.45f + 0.55f * grass);
                // now and then something else stands here instead, out to about 50 m: wildflowers in patches in the
                // meadows (spring and summer), pebbles, pine cones and twigs where the grass is thin
                const float pick = random();
                if (band <= 1)
                {
                    int litter = -1;
                    const double potential = m_cover.Potential(x, y);
                    if (m_season <= 1 && grass > 0.5f && mow > 0.9f && LitterNoise(x / 22.0f, y / 22.0f) > 0.6f && pick < 0.1f)
                    {
                        litter = int(LitterNoise(x / 60.0f + 17.0f, y / 60.0f) * 3.0f) % 3;
                    }
                    else if (line > 3.2f && line < 6.0f && pick < 0.12f * (6.0f - line) / 2.8f)
                    {
                        litter = 3 + int(random() * 3.0f) % 3;   // ballast spilled off the shoulder into the grass
                    }
                    else if (potential < 0.4 && pick < 0.03f * (1.0f - float(potential)))
                    {
                        litter = 3 + int(random() * 5.0f) % 5;
                    }
                    const int which = litter < 0 ? 0 : (litter < 3 ? 0 : (litter < 6 ? 1 : 2));
                    if (litter >= 0 && m_litterModels[litter].GetId().IsValid() && m_litterMaterial[which])
                    {
                        float lz = 0.0f;
                        bool there = false;
                        AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(lz, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                            x, y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &there);
                        if (there)
                        {
                            AZ::Render::MeshHandleDescriptor ldesc(m_litterModels[litter], m_litterMaterial[which]);
                            ldesc.m_isRayTracingEnabled = false;
                            int had = 0;
                            auto lh = Take(LitterKey(litter), ldesc, had);
                            patch.keys.push_back(LitterKey(litter));
                            m_meshes->SetTransform(lh, AZ::Transform(AZ::Vector3(x, y, lz), AZ::Quaternion::CreateRotationZ(yaw), 0.8f + random() * 0.5f));
                            patch.handles.push_back(AZStd::move(lh));
                        }
                        continue;
                    }
                }
                // under snow there's no grass standing at all (the owner, Dec 3: "When it snows the Grass needs to be
                // completly gone"); pebbles and twigs still lie about
                if (m_season == 3 || pick >= AZStd::min(grass * 1.15f, 1.0f) * keepFar || !m_grassModels[clump].GetId().IsValid())
                {
                    continue;
                }
                float z = 0.0f;
                bool exists = false;
                AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(z, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                    x, y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                if (!exists)
                {
                    continue;
                }
                AZ::Render::MeshHandleDescriptor desc(m_grassModels[clump], material);
                desc.m_isRayTracingEnabled = false;
                int had = -1;
                auto h = Take(GrassKey(clump), desc, had);
                if (had >= 0 && had != m_season)
                {
                    m_meshes->SetCustomMaterials(h, material);
                }
                patch.keys.push_back(GrassKey(clump));
                m_meshes->SetTransform(h, AZ::Transform(AZ::Vector3(x, y, z), AZ::Quaternion::CreateRotationZ(yaw), size),
                    AZ::Vector3(widen, widen, mow));
                patch.handles.push_back(AZStd::move(h));
            }
        }
        patch.busy = false;
        return true;
    }

    void Forest::AddLine(const AZStd::vector<AZ::Vector3>& points)
    {
        constexpr float Cell = 2.0f;
        const int reach = int(std::ceil(MownReach / Cell));
        for (const AZ::Vector3& p : points)
        {
            const int cx = int(std::floor(p.GetX() / Cell)), cy = int(std::floor(p.GetY() / Cell));
            for (int j = -reach; j <= reach; ++j)
            {
                for (int i = -reach; i <= reach; ++i)
                {
                    const float d = std::hypot((cx + i + 0.5f) * Cell - p.GetX(), (cy + j + 0.5f) * Cell - p.GetY());
                    if (d >= MownReach) continue;
                    const int64_t key = (int64_t(cy + j) << 32) | uint32_t(cx + i);
                    auto it = m_lineDistance.find(key);
                    if (it == m_lineDistance.end()) m_lineDistance.emplace(key, d);
                    else it->second = AZStd::min(it->second, d);
                }
            }
        }
        // called at load, before any grass is out, so nothing already showing needs mowing
    }

    bool Forest::GpuGrassReady() const
    {
        for (int l = 0; l < GpuLods; ++l)
        {
            if (l == FlowerLod) continue;   // the grass doesn't wait on the flowers
            if (!m_tileModel[l].IsReady()) return false;
            for (int s = 0; s < Seasons; ++s) if (!m_tileMaterial[s][l]) return false;
        }
        return true;
    }

    float Forest::Oval(float x, float y, const AZ::Vector3& camera) const
    {
        // as GrassBand and the grass shader measure: farther the way the camera is heading
        const float dx = x - camera.GetX(), dy = y - camera.GetY();
        float along = dx * m_grassAhead.GetX() + dy * m_grassAhead.GetY();
        const float sx = dx - along * m_grassAhead.GetX(), sy = dy - along * m_grassAhead.GetY();
        if (along > 0.0f) along /= AZStd::max(m_grassAhead.GetZ(), 1.0f);
        return std::sqrt(along * along + sx * sx + sy * sy);
    }

    void Forest::ClearCpuGrass()
    {
        for (auto& [key, patch] : m_grassCells)
        {
            for (size_t i = 0; i < patch.handles.size(); ++i)
                m_putQueue.push_back({i < patch.keys.size() ? patch.keys[i] : GrassKey(0), AZStd::move(patch.handles[i]), patch.season});
        }
        m_grassCells.clear();
        m_grassBusy.clear();
    }

    void Forest::UpdateLive(const AZ::Vector3& camera)
    {
        if (!m_cover.HasBase()) return;
        if (!m_cover.TakeChanges().empty()) m_liveDirty = true;
        if (std::fabs(m_cover.Day() - m_liveDay) > 0.25) m_liveDirty = true;   // grass growing back
        const float moved = AZ::Vector2(camera.GetX() - m_liveCentre.GetX(), camera.GetY() - m_liveCentre.GetY()).GetLength();
        if (!m_liveDirty && moved < LiveSize * 0.25f) return;
        // centred on the camera, on a whole texel so the picture doesn't swim
        const float texel = LiveSize / LiveTexels;
        const float x0 = std::floor((camera.GetX() - LiveSize * 0.5f) / texel) * texel;
        const float y0 = std::floor((camera.GetY() - LiveSize * 0.5f) / texel) * texel;
        AZStd::vector<uint8_t> data(size_t(LiveTexels) * LiveTexels, 255);
        // only where the ground has been changed (most of it hasn't): in blocks of 16 texels
        constexpr int Block = 16;
        for (int bj = 0; bj < LiveTexels; bj += Block)
        {
            for (int bi = 0; bi < LiveTexels; bi += Block)
            {
                const double bx0 = x0 + bi * texel, by0 = y0 + bj * texel;
                if (!m_cover.AnyPatchIn(bx0, by0, bx0 + Block * texel, by0 + Block * texel)) continue;
                for (int j = bj; j < bj + Block; ++j)
                {
                    for (int i = bi; i < bi + Block; ++i)
                    {
                        const double x = x0 + (i + 0.5) * texel, y = y0 + (j + 0.5) * texel;
                        const double base = m_cover.Potential(x, y);
                        const double now = m_cover.Grass(x, y);
                        const double left = base > 0.01 ? AZ::GetClamp(now / base, 0.0, 1.0) : 1.0;
                        data[size_t(j) * LiveTexels + i] = uint8_t(std::lround(left * 255.0));
                    }
                }
            }
        }
        auto* images = AZ::RPI::ImageSystemInterface::Get();
        if (!images) return;
        const auto& pool = images->GetSystemStreamingPool();
        if (!pool) return;
        m_liveImage = AZ::RPI::StreamingImage::CreateFromCpuData(*pool, AZ::RHI::ImageDimension::Image2D,
            AZ::RHI::Size(LiveTexels, LiveTexels, 1), AZ::RHI::Format::R8_UNORM, data.data(), data.size());
        if (!m_liveImage) return;
        m_liveCentre = camera;
        m_liveDirty = false;
        m_frameFlags |= 4;
        m_liveDay = m_cover.Day();
        for (int s = 0; s < Seasons; ++s)
        {
            for (int l = 0; l < GpuLods; ++l)
            {
                const auto& mat = m_tileMaterial[s][l];
                if (!mat) continue;
                const auto map = mat->FindPropertyIndex(AZ::Name("wind.grassLive"));
                const auto lo = mat->FindPropertyIndex(AZ::Name("wind.grassLiveMin"));
                const auto size = mat->FindPropertyIndex(AZ::Name("wind.grassLiveSize"));
                const auto on = mat->FindPropertyIndex(AZ::Name("wind.grassLiveOn"));
                if (!map.IsValid() || !lo.IsValid() || !size.IsValid() || !on.IsValid()) continue;
                mat->SetPropertyValue(map, AZ::Data::Instance<AZ::RPI::Image>(m_liveImage));
                mat->SetPropertyValue(lo, AZ::Vector2(x0, y0));
                mat->SetPropertyValue(size, LiveSize);
                mat->SetPropertyValue(on, 1.0f);
                mat->Compile();
            }
        }
    }

    void Forest::UpdateSnow(const AZ::Vector3& camera)
    {
        if (!m_snowMaterial || !m_snowModel.IsReady()) return;
        // the depth to the snow and the grass (deep snow buries the grass), when it's changed by more than a quarter inch
        if (std::fabs(m_snowDepth - m_snowSent) > 0.006f || std::fabs(m_snowTrack - m_snowTrackSent) > 0.02f)
        {
            auto send = [&](const AZ::Data::Instance<AZ::RPI::Material>& mat)
            {
                if (!mat) return;
                const auto depth = mat->FindPropertyIndex(AZ::Name("wind.snowDepth"));
                const auto track = mat->FindPropertyIndex(AZ::Name("wind.snowTrack"));
                if (depth.IsValid()) mat->SetPropertyValue(depth, m_snowDepth);
                if (track.IsValid()) mat->SetPropertyValue(track, m_snowTrack);
                mat->Compile();
            };
            send(m_snowMaterial);
            for (int s = 0; s < Seasons; ++s) for (int l = 0; l < GpuLods; ++l) send(m_tileMaterial[s][l]);
            m_snowSent = m_snowDepth;
            m_snowTrackSent = m_snowTrack;
        }
        // snow settled on the trees and rocks: a couple of inches covers what faces the sky
        const float cover = AZStd::min(1.0f, m_snowDepth * 20.0f);
        if (std::fabs(cover - m_coverSent) > 0.04f || (cover == 0.0f && m_coverSent > 0.0f) ||
            std::fabs(m_wet - m_wetSent) > 0.05f || (m_wet == 0.0f && m_wetSent > 0.0f) || std::fabs(m_windStrength - m_windStrengthSent) > 0.08f ||
            std::fabs(m_snowLine - m_snowLineSent) > 25.0f)
        {
            // the wind first: everything that sways (trees, grass, plants)
            auto wind = [&](const AZ::Data::Instance<AZ::RPI::Material>& mat)
            {
                if (!mat) return;
                const auto strength = mat->FindPropertyIndex(AZ::Name("wind.strength"));
                const auto direction = mat->FindPropertyIndex(AZ::Name("wind.direction"));
                if (!strength.IsValid()) return;
                mat->SetPropertyValue(strength, m_windStrength);
                if (direction.IsValid()) mat->SetPropertyValue(direction, m_windDirection);
            };
            for (const auto& g : m_grassMaterial) { wind(g); if (g) g->Compile(); }
            m_frameFlags |= 8;
            for (int ss = 0; ss < Seasons; ++ss) for (int l = 0; l < GpuLods; ++l) { wind(m_tileMaterial[ss][l]); if (m_tileMaterial[ss][l]) m_tileMaterial[ss][l]->Compile(); }
            m_windStrengthSent = m_windStrength;
            auto send = [&](const AZ::Data::Instance<AZ::RPI::Material>& mat)
            {
                if (!mat) return;
                const auto index = mat->FindPropertyIndex(AZ::Name("wind.snowCover"));
                const auto wet = mat->FindPropertyIndex(AZ::Name("wind.wetness"));
                if (!index.IsValid()) return;
                mat->SetPropertyValue(index, cover);
                if (wet.IsValid()) mat->SetPropertyValue(wet, m_wet);
                const auto line = mat->FindPropertyIndex(AZ::Name("wind.snowLine"));
                if (line.IsValid()) mat->SetPropertyValue(line, m_snowLine);
                wind(mat);
                mat->Compile();
            };
            for (int k = 0; k < Kinds; ++k)
            {
                send(m_bark[k]);
                for (int s = 0; s < Seasons; ++s) send(m_leaves[k][s]);
                send(m_liveLeaves[k]);
                send(m_midLeaves[k]);
                send(m_midBark[k]);
            }
            for (const auto& m : m_litterMaterial) send(m);
            for (const auto& m : m_farMaterial) send(m);
            for (const auto& m : m_impSeason) send(m);
            send(m_impLive);
            m_coverSent = cover;
            m_wetSent = m_wet;
            m_snowLineSent = m_snowLine;
        }
        const bool lying = m_snowDepth > 0.004f;
        const float stretch = AZStd::max(m_grassAhead.GetZ(), 1.0f);
        const int cx = int(std::floor(camera.GetX() / GpuTileSize)), cy = int(std::floor(camera.GetY() / GpuTileSize));
        const int r = int(std::ceil(m_snowReach * stretch / GpuTileSize)) + 1;
        const float halfDiagonal = GpuTileSize * 0.7072f;
        int budget = (m_updates < 240 || m_catchUp > 0) ? 400 : 8;
        // gone out of reach, or no snow: put by
        for (auto it = m_snowTiles.begin(); it != m_snowTiles.end() && budget > 0;)
        {
            const int tx = int(int32_t(uint32_t(it->first))), ty = int(int32_t(it->first >> 32));
            const float d = Oval((tx + 0.5f) * GpuTileSize, (ty + 0.5f) * GpuTileSize, camera) - halfDiagonal;
            if (!lying || d > m_snowReach + 10.0f)
            {
                m_meshes->SetTransform(it->second, AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, -60000.0f)));
                m_snowPool.push_back(AZStd::move(it->second));
                it = m_snowTiles.erase(it);
                --budget;
            }
            else
            {
                ++it;
            }
        }
        if (!lying) return;
        // new ones, nearest first
        struct Want { float d; int tx, ty; };
        AZStd::vector<Want> wants;
        for (int ty = cy - r; ty <= cy + r; ++ty)
        {
            for (int tx = cx - r; tx <= cx + r; ++tx)
            {
                const float d = AZStd::max(0.0f, Oval((tx + 0.5f) * GpuTileSize, (ty + 0.5f) * GpuTileSize, camera) - halfDiagonal);
                if (d > m_snowReach) continue;
                if (m_snowTiles.find((int64_t(ty) << 32) | uint32_t(tx)) != m_snowTiles.end()) continue;
                wants.push_back({d, tx, ty});
            }
        }
        AZStd::sort(wants.begin(), wants.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        for (const Want& w : wants)
        {
            if (budget-- <= 0) break;
            MeshHandle mesh;
            if (!m_snowPool.empty())
            {
                mesh = AZStd::move(m_snowPool.back());
                m_snowPool.pop_back();
            }
            else
            {
                AZ::Render::MeshHandleDescriptor desc(m_snowModel, m_snowMaterial);
                desc.m_isRayTracingEnabled = false;
                mesh = m_meshes->AcquireMesh(desc);
            }
            const float x = w.tx * GpuTileSize, y = w.ty * GpuTileSize;
            float z = 0.0f;
            bool exists = false;
            AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(z, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                x + GpuTileSize * 0.5f, y + GpuTileSize * 0.5f, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
            m_meshes->SetTransform(mesh, AZ::Transform::CreateTranslation(AZ::Vector3(x, y, z)));
            m_snowTiles[(int64_t(w.ty) << 32) | uint32_t(w.tx)] = AZStd::move(mesh);
        }
    }

    bool Forest::LoadPonds(const char* path)
    {
        AZStd::vector<char> data;
        if (!ReadForestFile(path, "IHPD", data)) return false;
        const bool ok = m_ponds.Load(std::vector<char>(data.begin(), data.end()));
        AZ_Printf("IronHorizon", "ponds: %s, %d hollows", ok ? "loaded" : "not loaded", m_ponds.Count());
        return ok;
    }

    bool Forest::LoadTrackWater(const char* path)
    {
        AZStd::vector<char> data;
        if (!ReadForestFile(path, "IHTW", data)) return false;
        int32_t version = 0, count = 0;
        memcpy(&version, &data[4], 4);
        memcpy(&count, &data[8], 4);
        const size_t each = 6 * 4;
        if (version != 1 || count <= 0 || data.size() < 12 + each * size_t(count)) return false;
        m_lineWater.resize(size_t(count));
        m_lineWaterCells.clear();
        for (int k = 0; k < count; ++k)
        {
            const char* p = &data[12 + each * size_t(k)];
            LineWater& w = m_lineWater[size_t(k)];
            memcpy(&w.x, p, 4); memcpy(&w.y, p + 4, 4); memcpy(&w.drainZ, p + 8, 4);
            memcpy(&w.gain, p + 12, 4); memcpy(&w.lakeSide, p + 16, 4); memcpy(&w.basin, p + 20, 4);
            const int64_t key = (int64_t(std::floor(w.y / 16.0f)) << 32) | uint32_t(int32_t(std::floor(w.x / 16.0f)));
            m_lineWaterCells[key].push_back(k);
        }
        AZ_Printf("IronHorizon", "track water: %d spots along the line", count);
        return true;
    }

    float Forest::WaterLevelOnLine(float x, float y) const
    {
        constexpr float LakeLevel = -2.5f;   // Tools/make_world.py LAKE_LEVEL
        const int cx = int(std::floor(x / 16.0f)), cy = int(std::floor(y / 16.0f));
        const LineWater* best = nullptr;
        float bestD = 1e9f;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                auto it = m_lineWaterCells.find((int64_t(cy + dy) << 32) | uint32_t(int32_t(cx + dx)));
                if (it == m_lineWaterCells.end()) continue;
                for (int k : it->second)
                {
                    const LineWater& w = m_lineWater[size_t(k)];
                    const float d = (w.x - x) * (w.x - x) + (w.y - y) * (w.y - y);
                    if (d < bestD) { bestD = d; best = &w; }
                }
            }
        if (!best) return -1.0e6f;
        float level = best->lakeSide > 0.5f ? LakeLevel + m_lakeRise
                                            : best->drainZ + AZStd::max((m_flood + (m_floodRiver - m_flood) * best->gain) * (1.0f + 35.0f * best->gain * std::sqrt(best->gain)),
                                                                   m_baseflow * 0.5f * std::pow(AZ::GetClamp((best->gain - 0.5f) / 0.5f, 0.0f, 1.0f), 3.0f));
        if (best->basin > 0 && best->basin <= m_ponds.Count()) level = AZStd::max(level, m_ponds.Level(best->basin - 1));
        return level;
    }

    void Forest::UpdatePondImage()
    {
        // at most twice a second, and only when a level has moved a quarter inch
        if (!m_floodMaterial || m_ponds.Count() == 0 || m_ponds.Version() == m_pondVersionSent) return;
        if (m_pondClock - m_pondSentAt < 0.5) return;
        constexpr int Width = 256;
        const int rows = (m_ponds.Count() + 1 + Width - 1) / Width;
        // each level stored 10,000 m up, so a texel that reads 0 (not filled in, or not read) is never taken for water at 0 m
        AZStd::vector<float> levels(size_t(Width) * rows, 0.0f);
        for (int i = 0; i < m_ponds.Count(); ++i) levels[size_t(i) + 1] = m_ponds.Level(i) + 10000.0f;   // hollow numbers start at 1
        auto* images = AZ::RPI::ImageSystemInterface::Get();
        if (!images) return;
        m_frameFlags |= 32;
        m_pondImage = AZ::RPI::StreamingImage::CreateFromCpuData(*images->GetSystemStreamingPool(), AZ::RHI::ImageDimension::Image2D,
            AZ::RHI::Size(Width, rows, 1), AZ::RHI::Format::R32_FLOAT, levels.data(), levels.size() * sizeof(float));
        if (!m_pondImage) return;
        const auto map = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.pondLevels"));
        const auto on = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.pondsOn"));
        if (map.IsValid()) m_floodMaterial->SetPropertyValue(map, AZ::Data::Instance<AZ::RPI::Image>(m_pondImage));
        if (on.IsValid()) m_floodMaterial->SetPropertyValue(on, 1.0f);
        m_floodMaterial->Compile();
        m_pondVersionSent = m_ponds.Version();
        m_pondSentAt = m_pondClock;
    }

    void Forest::UpdateFlood(const AZ::Vector3& camera)
    {
        if (!m_floodMaterial || !m_floodModel.IsReady()) return;
        // the water's level, when it's changed by more than a quarter inch
        UpdatePondImage();
        if (std::fabs(m_flood - m_floodSent) > 0.003f || std::fabs(m_floodRiver - m_riverSent) > 0.0005f || std::fabs(m_lakeRise - m_lakeSent) > 0.006f ||
            std::fabs(m_baseflow - m_baseflowSent) > 0.01f || std::fabs(m_waterIce - m_iceSent) > 0.01f)
        {
            const auto ice = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.waterIce"));
            if (ice.IsValid()) m_floodMaterial->SetPropertyValue(ice, m_waterIce);
            m_iceSent = m_waterIce;
            const auto base = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.baseflow"));
            if (base.IsValid()) m_floodMaterial->SetPropertyValue(base, m_baseflow);
            m_baseflowSent = m_baseflow;
            const auto river = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.floodRiver"));
            if (river.IsValid()) m_floodMaterial->SetPropertyValue(river, m_floodRiver);
            m_riverSent = m_floodRiver;
            const auto flood = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.floodLevel"));
            const auto lake = m_floodMaterial->FindPropertyIndex(AZ::Name("wind.lakeRise"));
            if (flood.IsValid()) m_floodMaterial->SetPropertyValue(flood, m_flood);
            if (lake.IsValid()) m_floodMaterial->SetPropertyValue(lake, m_lakeRise);
            m_floodMaterial->Compile();
            m_floodSent = m_flood;
            m_frameFlags |= 16;
            m_lakeSent = m_lakeRise;
        }
        // any water out of its usual bounds: run-off standing in the gullies, ponds in the hollows, or the lake over its shore (when it's
        // down, its own mesh shows that)
        const bool water = m_flood > 0.005f || m_floodRiver > 0.001f || m_baseflow > 0.03f || m_lakeRise > 0.05f || m_ponds.Wet() > 0;
        const float stretch = AZStd::min(AZStd::max(m_grassAhead.GetZ(), 1.0f), 2.0f);
        const int cx = int(std::floor(camera.GetX() / FloodTile)), cy = int(std::floor(camera.GetY() / FloodTile));
        const int r = int(std::ceil(m_floodReach * stretch / FloodTile)) + 1;
        const float halfDiagonal = FloodTile * 0.7072f;
        int budget = (m_updates < 240 || m_catchUp > 0) ? 200 : 4;
        for (auto it = m_floodTiles.begin(); it != m_floodTiles.end() && budget > 0;)
        {
            const int tx = int(int32_t(uint32_t(it->first))), ty = int(int32_t(it->first >> 32));
            const float d = Oval((tx + 0.5f) * FloodTile, (ty + 0.5f) * FloodTile, camera) - halfDiagonal;
            if (!water || d > m_floodReach + 20.0f)
            {
                m_meshes->SetTransform(it->second, AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, -60000.0f)));
                m_floodPool.push_back(AZStd::move(it->second));
                it = m_floodTiles.erase(it);
                --budget;
            }
            else
            {
                ++it;
            }
        }
        if (!water) return;
        struct Want { float d; int tx, ty; };
        AZStd::vector<Want> wants;
        for (int ty = cy - r; ty <= cy + r; ++ty)
        {
            for (int tx = cx - r; tx <= cx + r; ++tx)
            {
                const float d = AZStd::max(0.0f, Oval((tx + 0.5f) * FloodTile, (ty + 0.5f) * FloodTile, camera) - halfDiagonal);
                if (d > m_floodReach) continue;
                if (m_floodTiles.find((int64_t(ty) << 32) | uint32_t(tx)) != m_floodTiles.end()) continue;
                wants.push_back({d, tx, ty});
            }
        }
        AZStd::sort(wants.begin(), wants.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        for (const Want& w : wants)
        {
            if (budget-- <= 0) break;
            MeshHandle mesh;
            if (!m_floodPool.empty())
            {
                mesh = AZStd::move(m_floodPool.back());
                m_floodPool.pop_back();
            }
            else
            {
                AZ::Render::MeshHandleDescriptor desc(m_floodModel, m_floodMaterial);
                desc.m_isRayTracingEnabled = false;
                mesh = m_meshes->AcquireMesh(desc);
            }
            const float x = w.tx * FloodTile, y = w.ty * FloodTile;
            float z = 0.0f;
            bool exists = false;
            AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(z, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                x + FloodTile * 0.5f, y + FloodTile * 0.5f, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
            m_meshes->SetTransform(mesh, AZ::Transform::CreateTranslation(AZ::Vector3(x, y, z)));
            m_floodTiles[(int64_t(w.ty) << 32) | uint32_t(w.tx)] = AZStd::move(mesh);
        }
    }

    void Forest::UpdateGpuGrass(const AZ::Vector3& camera)
    {
        // the old clumps still standing go a few hundred a frame (out of sight)
        for (int n = 0; n < 300 && !m_putQueue.empty(); ++n)
        {
            Queued& q = m_putQueue.back();
            PutBy(q.key, AZStd::move(q.mesh), q.season);
            m_putQueue.pop_back();
        }
        const float stretch = AZStd::max(m_grassAhead.GetZ(), 1.0f);
        const int cx = int(std::floor(camera.GetX() / GpuTileSize)), cy = int(std::floor(camera.GetY() / GpuTileSize));
        // each detail level covers its own band of the oval, overlapping the next by the handover band (the grass
        // materials hand over a tuft at a time across it, Tools/make_grass.py): near to m_gpuNear + 15, middle from
        // m_gpuNear to m_gpuMid + 15, far from m_gpuMid to m_gpuFar + 30. A tile is laid for every level whose band it
        // touches, so through the handover both stand (a key per level and place)
        const float band = 15.0f;
        const float from[GpuLods] = {-1.0f, m_gpuNear, m_gpuMid, -1.0f};
        const float to[GpuLods] = {m_gpuNear + band, m_gpuMid + band, m_gpuFar + 2.0f * band, m_gpuNear + band};
        const int r = int(std::ceil(to[2] * stretch / GpuTileSize)) + 1;   // the far grass reaches farthest
        // the flowers only once their tile and this season's material are in (the grass never waits on them)
        const bool flowers = m_tileModel[FlowerLod].IsReady() && m_tileMaterial[m_season][FlowerLod];
        const float halfDiagonal = GpuTileSize * 0.7072f;
        struct Want { float d; int64_t key; int tx, ty, lod; bool add; };
        AZStd::vector<Want> changes;
        const auto keyOf = [](int lod, int tx, int ty) { return (int64_t(lod) << 40) | (int64_t((ty + 0x80000) & 0xFFFFF) << 20) | int64_t((tx + 0x80000) & 0xFFFFF); };
        for (int ty = cy - r; ty <= cy + r; ++ty)
        {
            for (int tx = cx - r; tx <= cx + r; ++tx)
            {
                const float centre = Oval((tx + 0.5f) * GpuTileSize, (ty + 0.5f) * GpuTileSize, camera);
                const float dmin = AZStd::max(0.0f, centre - halfDiagonal), dmax = centre + halfDiagonal;
                for (int lod = 0; lod < GpuLods; ++lod)
                {
                    // a little slack before a tile goes (no flicker as the camera bobs about the edge)
                    const int64_t key = keyOf(lod, tx, ty);
                    auto it = m_tiles.find(key);
                    const bool have = it != m_tiles.end();
                    const float slack = have ? 6.0f : 0.0f;
                    const bool want = m_season != 3 && (lod != FlowerLod || flowers) && dmin < to[lod] + slack && dmax > from[lod] - slack;
                    if (want != have) changes.push_back({want ? dmin : -1.0f, key, tx, ty, lod, want});
                    else if (have && it->second.season != m_season) changes.push_back({dmin, key, tx, ty, lod, true});
                }
            }
        }
        for (auto& [key, t] : m_tiles)   // out of reach altogether
        {
            const int tx = int(key & 0xFFFFF) - 0x80000, ty = int((key >> 20) & 0xFFFFF) - 0x80000;
            if (std::abs(tx - cx) > r || std::abs(ty - cy) > r) changes.push_back({-1.0f, key, tx, ty, t.lod, false});
        }
        AZStd::sort(changes.begin(), changes.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        const int most = (m_updates < 240 || m_catchUp > 0) ? 400 : m_tilesPerFrame;
        int done = 0;
        for (const Want& w : changes)
        {
            if (done >= most) break;
            auto it = m_tiles.find(w.key);
            if (it != m_tiles.end())
            {
                if (w.add)
                {
                    // the season changed: this season's grass
                    m_meshes->SetCustomMaterials(it->second.mesh, m_tileMaterial[m_season][w.lod]);
                    it->second.season = m_season;
                    ++done;
                    continue;
                }
                GpuTile old = AZStd::move(it->second);
                m_tiles.erase(it);
                m_meshes->SetTransform(old.mesh, AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, -60000.0f)));
                m_tilePool[old.lod].push_back(AZStd::move(old));
            }
            if (!w.add) { ++done; continue; }
            GpuTile t;
            if (!m_tilePool[w.lod].empty())
            {
                t = AZStd::move(m_tilePool[w.lod].back());
                m_tilePool[w.lod].pop_back();
                if (t.season != m_season) m_meshes->SetCustomMaterials(t.mesh, m_tileMaterial[m_season][w.lod]);
            }
            else
            {
                AZ::Render::MeshHandleDescriptor desc(m_tileModel[w.lod], m_tileMaterial[m_season][w.lod]);
                desc.m_isRayTracingEnabled = false;
                t.mesh = m_meshes->AcquireMesh(desc);
                ++m_tilesMade;
            }
            t.lod = w.lod;
            t.season = m_season;
            // the tile's corner, at about the ground's height there (for the renderer's culling; the shader stands
            // every tuft on the ground itself from the grass map)
            const float x = w.tx * GpuTileSize, y = w.ty * GpuTileSize;
            float z = 0.0f;
            bool exists = false;
            AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(z, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                x + GpuTileSize * 0.5f, y + GpuTileSize * 0.5f, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
            m_meshes->SetTransform(t.mesh, AZ::Transform::CreateTranslation(AZ::Vector3(x, y, z)));
            m_tiles[w.key] = AZStd::move(t);
            ++done;
        }
    }

    int Forest::BroadleavesNear(float x, float y, float r) const
    {
        if (m_trees.empty() || m_offsets.empty()) return 0;
        static const bool broadleaf[Kinds] = {false, false, false, false, true, true, true, true, true, true, true, false, true,
                                              false, false, false, false};
        int count = 0;
        const int cx0 = AZStd::max(0, int(std::floor((x - r - m_originX) / m_cellSize))), cx1 = AZStd::min(m_cellsX - 1, int(std::floor((x + r - m_originX) / m_cellSize)));
        const int cy0 = AZStd::max(0, int(std::floor((y - r - m_originY) / m_cellSize))), cy1 = AZStd::min(m_cellsY - 1, int(std::floor((y + r - m_originY) / m_cellSize)));
        for (int cy = cy0; cy <= cy1; ++cy)
            for (int cx = cx0; cx <= cx1; ++cx)
            {
                const int cell = cy * m_cellsX + cx;
                const float x0 = m_originX + cx * m_cellSize, y0 = m_originY + cy * m_cellSize;
                for (uint32_t i = m_offsets[cell]; i < m_offsets[cell + 1]; ++i)
                {
                    const Tree& t = m_trees[i];
                    if ((!m_felled.empty() && m_felled[i]) || !broadleaf[AZStd::min(t.kindVariant / 4, Kinds - 1)]) continue;
                    const float dx = x0 + t.x / 65535.0f * m_cellSize - x, dy = y0 + t.y / 65535.0f * m_cellSize - y;
                    if (dx * dx + dy * dy < r * r) ++count;
                }
            }
        return count;
    }

    float Forest::LineDistance(float x, float y) const
    {
        constexpr float Cell = 2.0f;
        const int cx = int(std::floor(x / Cell)), cy = int(std::floor(y / Cell));
        auto it = m_lineDistance.find((int64_t(cy) << 32) | uint32_t(cx));
        return it == m_lineDistance.end() ? MownReach : it->second;
    }

    void Forest::AddBare(float x, float y, float radius)
    {
        if (!m_decals)
        {
            return;
        }
        // what the bare ground is depends on the soil there: topsoil, leaf litter under the trees, gravel
        const int soil = SoilAt(x, y);
        static const char* const BareMaterials[3] = {"assets/materials/baresoildecal.azmaterial",
            "assets/materials/barehumusdecal.azmaterial", "assets/materials/baregraveldecal.azmaterial"};
        if (!m_bareMaterial[soil].IsValid())
        {
            m_bareMaterial[soil] = ForestFind(BareMaterials[soil]);
            if (!m_bareMaterial[soil].IsValid()) return;
        }
        // one decal for a small spot; a grid of overlapping ones for a big one, so the soil keeps its real size
        constexpr float DecalHalf = 3.15f;   // the picture is 6.3 m of soil
        const float step = DecalHalf * 1.2f;
        const int n = radius <= DecalHalf ? 0 : int(std::ceil(radius / step));
        for (int j = -n; j <= n; ++j)
        {
            for (int i = -n; i <= n; ++i)
            {
                const float px = x + i * step, py = y + j * step;
                if (n > 0 && std::hypot(px - x, py - y) > radius + step * 0.3f)
                {
                    continue;
                }
                bool near = false;   // a spot already bare there (dug again): no second decal on top
                for (const BareSpot& b : m_bare) near = near || std::hypot(b.x - px, b.y - py) < step * 0.5f;
                if (near || m_bare.size() >= 400)
                {
                    continue;
                }
                float z = 0.0f;
                bool exists = false;
                AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(z, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                    px, py, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                const float half = n == 0 ? AZStd::max(radius * 1.25f, 0.6f) : DecalHalf;
                BareSpot spot{m_decals->AcquireDecal(), px, py};
                m_decals->SetDecalMaterial(spot.handle, m_bareMaterial[soil]);
                m_decals->SetDecalPosition(spot.handle, AZ::Vector3(px, py, z));
                m_decals->SetDecalOrientation(spot.handle, AZ::Quaternion::CreateRotationZ(float(m_bare.size()) * 2.399f));
                m_decals->SetDecalHalfSize(spot.handle, AZ::Vector3(half, half, 3.0f));
                m_decals->SetDecalAttenuationAngle(spot.handle, 1.0f);
                m_decals->SetDecalMaxDrawDistance(spot.handle, 600.0f);
                m_decals->SetDecalOpacity(spot.handle, 1.0f);
                // the soil's colour only: its normal map isn't cut by the round edge and left a square of odd shading
                m_decals->SetDecalNormalMapOpacity(spot.handle, 0.0f);
                m_bare.push_back(spot);
            }
        }
    }

    void Forest::UpdateBare()
    {
        // each spot shows as much soil as grass is missing there, and goes once the grass is back
        for (size_t i = 0; i < m_bare.size();)
        {
            const BareSpot& b = m_bare[i];
            const double potential = m_cover.Potential(b.x, b.y);
            const float missing = potential > 0.02 ? float(1.0 - m_cover.Grass(b.x, b.y) / potential) : 1.0f;
            if (missing < 0.07f && potential > 0.02)
            {
                m_decals->ReleaseDecal(b.handle);
                m_bare[i] = m_bare.back();
                m_bare.pop_back();
                continue;
            }
            m_decals->SetDecalOpacity(b.handle, AZStd::clamp(missing * 1.1f, 0.0f, 1.0f));
            ++i;
        }
    }

    void Forest::UpdateGrass(const AZ::Vector3& camera)
    {
        if (m_grassMap.empty())
        {
            return;
        }
        const int cx = int(std::floor(camera.GetX() / GrassCell)), cy = int(std::floor(camera.GetY() / GrassCell));
        const int reach = int(GrassReach * AZStd::max(m_grassAhead.GetZ(), 1.0f) / GrassCell) + 1;   // the oval's far end
        // patches part-way built carry on (first: they're what's coming into view); grass gone out of reach is put
        // by with what's left (it stands where it is till then, out behind)
        for (size_t k = 0; k < m_grassBusy.size() && m_budget > 0;)
        {
            if (BuildGrass(m_grassBusy[k]))
            {
                m_grassBusy[k] = m_grassBusy.back();
                m_grassBusy.pop_back();
            }
            else
            {
                ++k;
            }
        }
        const auto release = [this](GrassPatch& patch)
        {
            for (size_t i = 0; i < patch.handles.size(); ++i)
            {
                m_putQueue.push_back({i < patch.keys.size() ? patch.keys[i] : GrassKey(0), AZStd::move(patch.handles[i]), patch.season});
            }
            patch.handles.clear();
            patch.keys.clear();
            patch.cursor = 0;
        };
        // where the cover changed (dug, poured, trampled) the grass is drawn again at once
        for (const Sim::Cover::Change& c : m_cover.TakeChanges())
        {
            AddBare(float(c.x), float(c.y), float(c.radius));
            const int gx0 = int(std::floor((c.x - c.radius) / GrassCell)), gx1 = int(std::floor((c.x + c.radius) / GrassCell));
            const int gy0 = int(std::floor((c.y - c.radius) / GrassCell)), gy1 = int(std::floor((c.y + c.radius) / GrassCell));
            for (int gy = gy0; gy <= gy1; ++gy)
            {
                for (int gx = gx0; gx <= gx1; ++gx)
                {
                    auto it = m_grassCells.find((int64_t(gy) << 32) | uint32_t(gx));
                    if (it != m_grassCells.end())
                    {
                        release(it->second);
                        ShowGrass(gx, gy, it->second.band);
                    }
                }
            }
        }
        if (m_decals && !m_bare.empty())
        {
            UpdateBare();
        }
        for (auto it = m_grassCells.begin(); it != m_grassCells.end();)
        {
            const int gx = int(int32_t(uint32_t(it->first))), gy = int(int32_t(it->first >> 32));
            const int band = GrassBand(gx, gy, camera);
            // grass coming back where it was dug or trampled: drawn again each game day or so as it grows
            if (m_budget > 0 && std::fabs(m_cover.Day() - it->second.day) > 0.5 &&
                m_cover.AnyPatchIn(gx * GrassCell, gy * GrassCell, (gx + 1) * GrassCell, (gy + 1) * GrassCell))
            {
                release(it->second);
                ShowGrass(gx, gy, band);
            }
            if (band * 10.0f >= GrassReach - GrassFull)
            {
                release(it->second);
                it = m_grassCells.erase(it);
                continue;
            }
            // the camera moved: only rebuild a patch that should be thicker now (one left thicker than it needs as
            // the camera moves away costs little; rebuilding every patch each 10 m was most of the frame)
            if ((band == 0 ? it->second.band > 0 : it->second.band - band >= 3) && m_budget > 0)
            {
                release(it->second);
                ShowGrass(gx, gy, band);
            }
            ++it;
        }
        // new patches, nearest first, a few a frame: round where the camera is heading first, then round the camera
        const int lcx = int(std::floor(m_grassLead.GetX() / GrassCell)), lcy = int(std::floor(m_grassLead.GetY() / GrassCell));
        if (lcx != cx || lcy != cy)
        {
            for (int r = 0; r <= reach && m_budget > 0; ++r)
            {
                for (int gy = lcy - r; gy <= lcy + r && m_budget > 0; ++gy)
                {
                    for (int gx = lcx - r; gx <= lcx + r && m_budget > 0; ++gx)
                    {
                        if (AZStd::max(std::abs(gx - lcx), std::abs(gy - lcy)) != r) continue;
                        const int band = GrassBand(gx, gy, camera);
                        if (band * 10.0f >= GrassReach - GrassFull) continue;
                        if (m_grassCells.find((int64_t(gy) << 32) | uint32_t(gx)) == m_grassCells.end()) ShowGrass(gx, gy, band);
                    }
                }
            }
        }
        for (int r = 0; r <= reach && m_budget > 0; ++r)
        {
            for (int gy = cy - r; gy <= cy + r && m_budget > 0; ++gy)
            {
                for (int gx = cx - r; gx <= cx + r && m_budget > 0; ++gx)
                {
                    if (AZStd::max(std::abs(gx - cx), std::abs(gy - cy)) != r)
                    {
                        continue;
                    }
                    const int band = GrassBand(gx, gy, camera);
                    if (band * 10.0f >= GrassReach - GrassFull)
                    {
                        continue;
                    }
                    if (m_grassCells.find((int64_t(gy) << 32) | uint32_t(gx)) == m_grassCells.end())
                    {
                        ShowGrass(gx, gy, band);
                    }
                }
            }
        }
        while (!m_putQueue.empty() && (m_budget > 0 || m_putQueue.size() > 4000))
        {
            Queued& q = m_putQueue.back();
            PutBy(q.key, AZStd::move(q.mesh), q.season);
            m_putQueue.pop_back();
            --m_budget;
        }
    }
}
