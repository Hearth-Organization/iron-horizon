#include "Forest.h"

#include <Atom/RPI.Reflect/Material/MaterialAsset.h>
#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <AzCore/Asset/AssetManager.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/IO/FileIO.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/Math/Quaternion.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/std/sort.h>

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace IronHorizon
{
    namespace
    {
        const char* const ForestKinds[Forest::Kinds] = {"lodgepole", "ponderosa", "spruce", "douglasfir", "aspen", "birch",
                                                        "redoak", "whiteoak", "sugarmaple", "redmaple", "cottonwood"};
        const char* const ForestSeasons[Forest::Seasons] = {"spring", "summer", "autumn", "winter"};
        constexpr int ForestCellsPerFrame = 6;   // cells shown or hidden a frame, so streaming never hitches

        AZ::Data::AssetId ForestFind(const AZStd::string& path)
        {
            AZ::Data::AssetId id;
            AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath, path.c_str(),
                AZ::Data::s_invalidAssetType, false);
            AZ_Warning("IronHorizon", id.IsValid(), "Forest: not found: %s", path.c_str());
            return id;
        }
    }

    Forest::Forest(AZ::Render::MeshFeatureProcessorInterface* meshes)
        : m_meshes(meshes)
    {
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

    Forest::~Forest()
    {
        for (auto& [id, cell] : m_cells)
        {
            for (Handle& h : cell.handles)
            {
                m_meshes->ReleaseMesh(h.mesh);
            }
        }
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
        m_ready = true;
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
        return count > 0 && m_offsets.back() == count;
    }

    void Forest::Show(int cell, int ring)
    {
        Hide(cell);
        Cell& c = m_cells[cell];
        c.ring = ring;
        const int cx = cell % m_cellsX, cy = cell / m_cellsX;
        const float x0 = m_originX + cx * m_cellSize, y0 = m_originY + cy * m_cellSize;
        for (uint32_t i = m_offsets[cell]; i < m_offsets[cell + 1]; ++i)
        {
            if (ring == 1 && i % m_thin != 0)
            {
                continue;
            }
            const Tree& t = m_trees[i];
            const int kind = AZStd::min(t.kindVariant / 4, Kinds - 1), variant = AZStd::min(t.kindVariant % 4, Variants - 1);
            const AZ::Vector3 at(x0 + t.x / 65535.0f * m_cellSize, y0 + t.y / 65535.0f * m_cellSize, t.z / 50.0f - 100.0f);
            const float yaw = (t.yawSize >> 4) / 16.0f * 6.2831853f + (i % 7) * 0.05f;
            const float size = 0.55f + 0.04f * (t.yawSize & 15);
            const AZ::Transform tm(at, AZ::Quaternion::CreateRotationZ(yaw), size);
            for (const bool foliage : {true, false})
            {
                if (!foliage && ring == 1)
                {
                    continue;   // far away, the crowns are all you see
                }
                const auto& model = foliage ? m_foliage[kind][variant] : m_wood[kind][variant];
                const auto& material = foliage ? m_leaves[kind][m_season] : m_bark[kind];
                if (!model.GetId().IsValid() || !material)
                {
                    continue;
                }
                AZ::Render::MeshHandleDescriptor desc(model, material);
                desc.m_isRayTracingEnabled = false;
                Handle h{m_meshes->AcquireMesh(desc), uint8_t(kind), foliage};
                m_meshes->SetTransform(h.mesh, tm);
                c.handles.push_back(AZStd::move(h));
                ++m_drawn;
            }
        }
    }

    void Forest::Hide(int cell)
    {
        auto it = m_cells.find(cell);
        if (it == m_cells.end())
        {
            return;
        }
        for (Handle& h : it->second.handles)
        {
            m_meshes->ReleaseMesh(h.mesh);
            --m_drawn;
        }
        m_cells.erase(it);
    }

    void Forest::Update(const AZ::Vector3& camera)
    {
        if (m_trees.empty() || !m_meshes || !MaterialsReady())
        {
            return;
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
                const int ring = ringAt(cx, cy, d);
                auto it = m_cells.find(cell);
                const int now = it == m_cells.end() ? 0 : it->second.ring;
                if (ring != now)
                {
                    changes.push_back({d, cell, ring});
                }
            }
        }
        // cells that have gone out of reach altogether
        for (auto& [cell, c] : m_cells)
        {
            float d = 0;
            if (ringAt(cell % m_cellsX, cell / m_cellsX, d) == 0)
            {
                changes.push_back({-1.0f, cell, 0});   // drop these first: frees the most
            }
        }
        AZStd::sort(changes.begin(), changes.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
        int done = 0;
        for (const Want& w : changes)
        {
            if (done++ >= ForestCellsPerFrame && w.d >= 0)
            {
                break;
            }
            if (w.ring == 0)
            {
                Hide(w.cell);
            }
            else
            {
                Show(w.cell, w.ring);
            }
        }
    }

    void Forest::SetSeason(int season)
    {
        m_season = AZStd::clamp(season, 0, Seasons - 1);
        for (auto& [id, cell] : m_cells)
        {
            for (Handle& h : cell.handles)
            {
                if (h.foliage && m_leaves[h.kind][m_season])
                {
                    m_meshes->SetCustomMaterials(h.mesh, m_leaves[h.kind][m_season]);
                }
            }
        }
    }

    AZStd::string Forest::Command(const AZStd::vector<AZStd::string>& args)
    {
        if (args.size() > 0) m_near = AZStd::clamp(float(atof(args[0].c_str())), 0.0f, 5000.0f);
        if (args.size() > 1) m_far = AZStd::clamp(float(atof(args[1].c_str())), m_near, 8000.0f);
        if (args.size() > 2) m_thin = AZStd::clamp(atoi(args[2].c_str()), 1, 50);
        return AZStd::string::format("every tree to %.0f m, one in %d to %.0f m; %d meshes drawn of %zu trees",
            m_near, m_thin, m_far, m_drawn, m_trees.size());
    }
}
