// Iron Horizon: the towns in the game. See Towns.h, Sim/Economy.h and
// hearth-workspace iron-horizon/notes/cities-industry/README.md.
#include "Towns.h"
#include "TownBuildingData.h"

#include <Atom/Feature/Mesh/MeshFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Material/Material.h>
#include <Atom/RPI.Reflect/Material/MaterialAsset.h>
#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <AzCore/Asset/AssetManager.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Math/Matrix3x3.h>
#include <AzCore/Math/Quaternion.h>
#include <AzCore/Math/MathUtils.h>
#include <AzCore/Debug/Trace.h>
#include <AzCore/std/string/conversions.h>
#include <AzCore/std/containers/unordered_map.h>

#include <cmath>
#include <cstring>

namespace IronHorizon
{
    namespace
    {
        constexpr float Pi = 3.14159265f;
        constexpr float NearReach = 550.0f;     // every part of a building drawn
        constexpr float FarReach = 1700.0f;     // walls and roof only
        constexpr float StreetReach = 1300.0f;
        constexpr float Cell = 300.0f;

        AZ::Data::AssetId FindTownAsset(const AZStd::string& path)
        {
            AZ::Data::AssetId id;
            AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath, path.c_str(),
                AZ::Data::s_invalidAssetType, false);
            return id;
        }

        AZStd::string Lower(const char* s)
        {
            AZStd::string l(s);
            AZStd::to_lower(l.begin(), l.end());
            return l;
        }
        AZStd::string ModelPath(const char* name)
        {
            const AZStd::string l = Lower(name);
            return AZStd::string::format("assets/models/town/%s/%s.fbx.azmodel", l.c_str(), l.c_str());
        }
        AZStd::string MaterialPath(const char* name) { return AZStd::string::format("assets/materials/%s.azmaterial", Lower(name).c_str()); }

        AZ::Quaternion Facing(AZ::Vector3 forward, AZ::Vector3 up)
        {
            forward.Normalize();
            AZ::Vector3 left = up.Cross(forward).GetNormalized();
            up = forward.Cross(left).GetNormalized();
            return AZ::Quaternion::CreateFromMatrix3x3(AZ::Matrix3x3::CreateFromColumns(forward, left, up)).GetNormalized();
        }

        int64_t CellOf(float x, float y)
        {
            const int32_t cx = int32_t(std::floor(x / Cell)), cy = int32_t(std::floor(y / Cell));
            return (int64_t(cy) << 32) | int64_t(uint32_t(cx));
        }

        // the parts drawn far off: the walls and the roof (and the glass, so windows don't go blank)
        bool FarPart(const char* model)
        {
            const size_t n = strlen(model);
            auto ends = [&](const char* t) { const size_t k = strlen(t); return n >= k && strcmp(model + n - k, t) == 0; };
            return ends("Walls") || ends("Roof") || ends("Glass");
        }
    }

    using MeshHandle = AZ::Render::MeshFeatureProcessorInterface::MeshHandle;

    struct Towns::Render
    {
        AZ::Render::MeshFeatureProcessorInterface* fp = nullptr;
        AZStd::unordered_map<AZStd::string, AZ::Data::Asset<AZ::RPI::ModelAsset>> models;
        AZStd::unordered_map<AZStd::string, AZ::Data::Asset<AZ::RPI::MaterialAsset>> materials;

        struct LotView
        {
            int building = -1, wall = -1, lod = 0;
            AZStd::vector<MeshHandle> handles;
        };
        AZStd::vector<LotView> lots;
        AZStd::vector<char> yard;   // 1: a lawn here (built on or not; steep lots too), 0: track, water or no ground
        size_t checked = 0;

        struct Piece { AZStd::string model, material; AZ::Transform tm; AZ::Vector3 scale; };
        AZStd::vector<Piece> street;
        AZStd::vector<MeshHandle> streetHandles;
        AZStd::vector<char> streetOn;
        AZStd::unordered_map<int64_t, AZStd::vector<int>> streetCells;
        AZStd::unordered_map<int64_t, bool> streetCellOn;

        // 1: drawn; 0: not ready yet (try later); -1: never (not built)
        int Acquire(const AZStd::string& model, const AZStd::string& material, const AZ::Transform& tm, const AZ::Vector3& scale, MeshHandle& out)
        {
            auto mit = models.find(model);
            if (mit == models.end())
            {
                const AZ::Data::AssetId id = FindTownAsset(model);
                mit = models.emplace(model, id.IsValid()
                    ? AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad)
                    : AZ::Data::Asset<AZ::RPI::ModelAsset>()).first;
            }
            auto ait = materials.find(material);
            if (ait == materials.end())
            {
                const AZ::Data::AssetId id = FindTownAsset(material);
                ait = materials.emplace(material, id.IsValid()
                    ? AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::MaterialAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad)
                    : AZ::Data::Asset<AZ::RPI::MaterialAsset>()).first;
            }
            if (!mit->second.GetId().IsValid() || !ait->second.GetId().IsValid()) return -1;
            if (!mit->second.IsReady() || !ait->second.IsReady()) return 0;
            const auto mat = AZ::RPI::Material::FindOrCreate(ait->second);
            if (!mat) return -1;
            AZ::Render::MeshHandleDescriptor desc(mit->second, mat);
            desc.m_isRayTracingEnabled = false;
            out = fp->AcquireMesh(desc);
            fp->SetTransform(out, tm, scale);
            return 1;
        }

        void Release(LotView& v)
        {
            for (auto& h : v.handles) fp->ReleaseMesh(h);
            v.handles.clear();
            v.building = -1; v.wall = -1; v.lod = 0;
        }
    };

    // ---------------------------------------------------------------------------------------------------------- build
    void Towns::Build(AZ::Render::MeshFeatureProcessorInterface* fp, const AZStd::vector<StationPlace>& stations)
    {
        Clear();
        if (!m_render) m_render = AZStd::make_shared<Render>();
        m_render->fp = fp;
        m_world = Sim::World();
        m_world.seed = 1867;   // the same towns every time
        m_stationOf.assign(stations.size(), -1);
        for (size_t i = 0; i < stations.size(); ++i)
        {
            const StationPlace& s = stations[i];
            m_stationOf[i] = Sim::AddStation(m_world, s.name.c_str(), s.at.GetX(), s.at.GetY());
        }
        // trains link every station on the network (the riders' gravity model weighs the distance)
        for (size_t a = 0; a < m_world.stations.size(); ++a)
            for (size_t b = 0; b < m_world.stations.size(); ++b)
                m_world.linked[a][b] = a != b ? 1 : 0;
        // towns: one at each depot on the main (a town of a few hundred), the city round Union Station, and a
        // neighbourhood at a commuter or metro stop with no town near it
        auto seed = [&](size_t i, int size)
        {
            const StationPlace& s = stations[i];
            Sim::SeedTown(m_world, s.name.c_str(), m_stationOf[i], s.angle, size);
        };
        for (size_t i = 0; i < stations.size(); ++i)
            if (stations[i].union_) seed(i, 4);
        for (size_t i = 0; i < stations.size(); ++i)
            if (stations[i].kind == 0 && !stations[i].union_) seed(i, 2);
        for (size_t i = 0; i < stations.size(); ++i)
        {
            if (stations[i].kind != 1 || stations[i].union_) continue;
            bool near = false;
            for (const Sim::Town& t : m_world.towns)
                if (std::hypot(t.x - stations[i].at.GetX(), t.y - stations[i].at.GetY()) < 1400.0) near = true;
            if (!near) seed(i, 1);
        }
        ClearTownTrees();
        AZ_Printf("IronHorizon", "Towns: %zu towns, %zu lots, %zu streets", m_world.towns.size(), m_world.lots.size(), m_world.roads.size());
    }

    void Towns::Clear()
    {
        if (m_render && m_render->fp)
        {
            for (auto& v : m_render->lots) m_render->Release(v);
            for (size_t i = 0; i < m_render->streetHandles.size(); ++i)
                if (m_render->streetOn[i] == 1) m_render->fp->ReleaseMesh(m_render->streetHandles[i]);
        }
        if (m_render)
        {
            m_render->lots.clear(); m_render->checked = 0;
            m_render->street.clear(); m_render->streetHandles.clear(); m_render->streetOn.clear();
            m_render->streetCells.clear(); m_render->streetCellOn.clear();
        }
        m_roadsLaid = 0;
        m_ringsCleared = 0;
        m_cleared.clear();
        m_drawn = 0;
    }

    void Towns::ClearTownTrees()
    {
        // the woods cleared round each town out to its streets (again only when a town lays a new ring)
        m_cleared.resize(m_world.towns.size(), 0);
        int rings = 0;
        for (size_t i = 0; i < m_world.towns.size(); ++i)
        {
            const Sim::Town& t = m_world.towns[i];
            rings += t.ring;
            if (m_cleared[i] == t.ring) continue;
            m_cleared[i] = t.ring;
            if (clearTrees) clearTrees(float(t.x), float(t.y), float((t.ring + 0.5) * 120.0 + 70.0));
        }
        m_ringsCleared = rings;
    }

    void Towns::Check(Sim::Lot& lot)
    {
        // no building where the ground's too steep or missing, or where the railway (or water) already is
        if (lot.blocked) return;
        const float c = std::cos(float(lot.angle)), s = std::sin(float(lot.angle));
        float lo = 1e9f, hi = -1e9f;
        for (const float u : {-0.45f, 0.45f})
            for (const float v : {-0.45f, 0.45f})
            {
                // u across the front, v back from it (the lot's front looks along `angle`)
                const float x = float(lot.x) + c * v * float(lot.depth) - s * u * float(lot.width);
                const float y = float(lot.y) + s * v * float(lot.depth) + c * u * float(lot.width);
                float z = 0;
                if (ground && !ground(x, y, z)) { lot.blocked = true; return; }
                lo = AZ::GetMin(lo, z);
                hi = AZ::GetMax(hi, z);
            }
        if (hi - lo > 6.0f) { lot.blocked = true; return; }   // up to 20 ft across a lot: a plinth takes it up
        if (taken && taken(float(lot.x), float(lot.y), 16.0f)) lot.blocked = true;
    }

    void Towns::LayStreets()
    {
        Render& r = *m_render;
        for (; m_roadsLaid < int(m_world.roads.size()); ++m_roadsLaid)
        {
            const Sim::Road& road = m_world.roads[size_t(m_roadsLaid)];
            const bool avenue = road.width > 12.0;
            const char* base = avenue ? "Street15" : "Street9";
            for (size_t k = 0; k + 1 < road.points.size(); ++k)
            {
                const AZ::Vector3 a(float(road.points[k][0]), float(road.points[k][1]), 0.0f);
                const AZ::Vector3 b(float(road.points[k + 1][0]), float(road.points[k + 1][1]), 0.0f);
                const float L = (b - a).GetLength();
                if (L < 1.0f) continue;
                const int n = AZStd::max(1, int(std::ceil(L / 10.0f)));
                const AZ::Vector3 dir = (b - a) / L;
                for (int i = 0; i < n; ++i)
                {
                    AZ::Vector3 p0 = a + dir * (L * i / n), p1 = a + dir * (L * (i + 1) / n);
                    const AZ::Vector3 mid = (p0 + p1) * 0.5f;
                    if (taken && taken(mid.GetX(), mid.GetY(), 6.0f)) continue;   // not across the tracks or platforms
                    float z0 = 0, z1 = 0;
                    if (ground && (!ground(p0.GetX(), p0.GetY(), z0) || !ground(p1.GetX(), p1.GetY(), z1))) continue;
                    p0.SetZ(z0 + 0.12f);
                    p1.SetZ(z1 + 0.12f);
                    const AZ::Vector3 along = (p1 - p0).GetNormalized();
                    const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(Facing(along, AZ::Vector3::CreateAxisZ()), p0 - along * 0.05f);
                    const AZ::Vector3 scale(((p1 - p0).GetLength() + 0.1f) / 10.0f, 1.0f, 1.0f);
                    const auto add = [&](const char* part, const char* mat)
                    {
                        const AZStd::string name = AZStd::string::format("%s%s", base, part);
                        r.streetCells[CellOf(mid.GetX(), mid.GetY())].push_back(int(r.street.size()));
                        r.street.push_back({ModelPath(name.c_str()), MaterialPath(mat), tm, scale});
                        r.streetHandles.emplace_back();
                        r.streetOn.push_back(0);
                    };
                    add("Asphalt", "TownStreet");
                    add("Curb", "StationStoneTrim");
                    add("Walk", "TownSidewalk");
                    if (avenue) add("Paint", "RoadPaintYellow");
                }
            }
        }
    }

    // ----------------------------------------------------------------------------------------------------------- tick
    void Towns::Update(float dt, const AZ::Vector3& camera, double time)
    {
        if (!m_render || !m_render->fp) return;
        Render& r = *m_render;
        Sim::Advance(m_world, dt);
        if (time < m_next) return;
        m_next = time + 0.4;
        // new lots (a town's new ring, a player's road): checked once; new streets laid
        if (r.lots.size() < m_world.lots.size()) { r.lots.resize(m_world.lots.size()); r.yard.resize(m_world.lots.size(), 1); }
        for (; r.checked < m_world.lots.size(); ++r.checked)
        {
            Sim::Lot& lot = m_world.lots[r.checked];
            Check(lot);
            // a lot too steep to build on still gets its grass; one on the tracks or off the map doesn't
            if (lot.blocked && (!ground || (taken && taken(float(lot.x), float(lot.y), 16.0f)))) r.yard[r.checked] = 0;
            float z = 0;
            if (ground && !ground(float(lot.x), float(lot.y), z)) r.yard[r.checked] = 0;
        }
        LayStreets();
        int rings = 0;
        for (const Sim::Town& t : m_world.towns) rings += t.ring;
        if (rings != m_ringsCleared) ClearTownTrees();

        // the buildings: what each lot should show (its building, wall colour, how much of it) against what it shows
        int budget = 700;
        int drawn = 0;
        for (size_t li = 0; li < m_world.lots.size(); ++li)
        {
            const Sim::Lot& lot = m_world.lots[li];
            Render::LotView& v = r.lots[li];
            const float d = std::hypot(float(lot.x) - camera.GetX(), float(lot.y) - camera.GetY());
            int want = -1, wall = -1, lod = 0;
            if (r.yard[li] && d < FarReach)
            {
                want = -2;            // a lawn (an empty lot's, or the yard round its building)
                lod = d < NearReach ? 2 : 1;
            }
            if (!lot.blocked && lot.level > 0 && d < FarReach)
            {
                int count = 0;
                for (const TownBuilding& b : TownBuildings)
                    if (b.zone == lot.zone && b.level == lot.level) ++count;
                if (count > 0)
                {
                    int pick = lot.style % count;
                    for (int bi = 0; bi < int(sizeof(TownBuildings) / sizeof(TownBuildings[0])); ++bi)
                        if (TownBuildings[bi].zone == lot.zone && TownBuildings[bi].level == lot.level && pick-- == 0) { want = bi; break; }
                    wall = (lot.style / 7) % 8;
                    lod = d < NearReach ? 2 : 1;
                }
            }
            if (want == v.building && wall == v.wall && lod == v.lod)
            {
                drawn += int(v.handles.size());
                continue;
            }
            if (budget <= 0) { drawn += int(v.handles.size()); continue; }
            r.Release(v);
            if (want == -1) continue;
            const float theta = float(lot.angle) + Pi / 2;   // the model's front (-y) turned to face the street
            const float c = std::cos(theta), s = std::sin(theta);
            auto world = [&](float lx, float ly) { return AZ::Vector3(float(lot.x) + c * lx - s * ly, float(lot.y) + s * lx + c * ly, 0.0f); };
            // the lawn: the lot's square tilted to the ground under its corners
            {
                // a town grid's lot takes its back yard too, to the middle of the block (no bare strip between rows)
                const float back = lot.road < 0 ? 25.0f : 0.0f;
                const float hw = float(lot.width) * 0.5f, hd = (float(lot.depth) + back) * 0.5f;
                const float shift = back * 0.5f;   // towards the back (+y in the lot frame)
                float z[4] = {0, 0, 0, 0};
                const float cx[4] = {-hw, hw, hw, -hw}, cy[4] = {-hd, -hd, hd, hd};
                for (int k = 0; k < 4; ++k)
                {
                    const AZ::Vector3 p = world(cx[k], cy[k] + shift);
                    if (ground) ground(p.GetX(), p.GetY(), z[k]);
                }
                const float zm = (z[0] + z[1] + z[2] + z[3]) * 0.25f;
                const float sx = ((z[1] + z[2]) - (z[0] + z[3])) * 0.5f / (2 * hw), sy = ((z[2] + z[3]) - (z[0] + z[1])) * 0.5f / (2 * hd);
                const AZ::Vector3 ax(c, s, sx), ay(-s, c, sy);
                const AZ::Vector3 up = ax.Cross(ay).GetNormalized();
                const AZ::Vector3 mid = world(0.0f, shift);
                const AZ::Transform ytm = AZ::Transform::CreateFromQuaternionAndTranslation(Facing(ax, up),
                    AZ::Vector3(mid.GetX(), mid.GetY(), zm + 0.06f));
                MeshHandle h;
                if (r.Acquire(ModelPath("Yard"), MaterialPath("TownLawn"), ytm, AZ::Vector3(2 * hw + 0.3f, 2 * hd + 0.3f, 1.0f), h) == 1)
                    v.handles.push_back(AZStd::move(h));
                --budget;
            }
            if (want < 0)
            {
                v.building = want; v.wall = wall; v.lod = lod;
                drawn += int(v.handles.size());
                continue;
            }
            // stand it on the ground: the footprint's corners, a plinth under the low side
            const TownBuilding& b = TownBuildings[want];
            float lo = 1e9f, hi = -1e9f;
            for (const float lx : {b.box[0], b.box[1]})
                for (const float ly : {b.box[2], b.box[3]})
                {
                    const AZ::Vector3 p = world(lx, ly);
                    float z = 0;
                    if (ground) ground(p.GetX(), p.GetY(), z);
                    lo = AZ::GetMin(lo, z);
                    hi = AZ::GetMax(hi, z);
                }
            const float z = (lo + hi) * 0.5f;
            const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(AZ::Quaternion::CreateRotationZ(theta),
                AZ::Vector3(float(lot.x), float(lot.y), z));
            bool all = true;
            for (int p = 0; p < b.parts; ++p)
            {
                const TownPart& part = b.part[p];
                if (lod < 2 && !FarPart(part.model)) continue;
                AZStd::string mat;
                if (part.material[0] == '@')
                {
                    for (const WallKind& k : WallKinds)
                        if (AZStd::string(k.kind) == part.material + 1) { mat = k.material[wall % k.count]; break; }
                }
                else
                    mat = part.material;
                MeshHandle h;
                const int got = r.Acquire(ModelPath(part.model), MaterialPath(mat.c_str()), tm, AZ::Vector3::CreateOne(), h);
                if (got == 1) { v.handles.push_back(AZStd::move(h)); --budget; }
                else if (got == 0) all = false;
            }
            const float drop = z - lo + 0.4f;
            if (drop > 0.5f)
            {
                const AZ::Vector3 mid = world((b.box[0] + b.box[1]) * 0.5f, (b.box[2] + b.box[3]) * 0.5f);
                const AZ::Transform ptm = AZ::Transform::CreateFromQuaternionAndTranslation(AZ::Quaternion::CreateRotationZ(theta),
                    AZ::Vector3(mid.GetX(), mid.GetY(), z));
                MeshHandle h;
                if (r.Acquire(ModelPath("Plinth"), MaterialPath("StationStoneTrim"), ptm,
                        AZ::Vector3(b.box[1] - b.box[0] + 0.1f, b.box[3] - b.box[2] + 0.1f, drop), h) == 1)
                    v.handles.push_back(AZStd::move(h));
            }
            if (!all) { r.Release(v); continue; }   // try again once its models have loaded
            v.building = want; v.wall = wall; v.lod = lod;
            drawn += int(v.handles.size());
        }

        // the streets: drawn by cells near the camera, given back far off
        for (auto& [key, idx] : r.streetCells)
        {
            const int32_t cx = int32_t(uint32_t(key & 0xffffffffu)), cy = int32_t(key >> 32);
            const float d = std::hypot((cx + 0.5f) * Cell - camera.GetX(), (cy + 0.5f) * Cell - camera.GetY());
            bool& shown = r.streetCellOn[key];
            if (d > StreetReach + 300.0f && shown)
            {
                for (int i : idx)
                    if (r.streetOn[size_t(i)] == 1) { r.fp->ReleaseMesh(r.streetHandles[size_t(i)]); r.streetOn[size_t(i)] = 0; }
                shown = false;
            }
            else if (d < StreetReach && !shown && budget > 0)
            {
                bool all = true;
                for (int i : idx)
                {
                    if (r.streetOn[size_t(i)]) continue;
                    if (budget <= 0) { all = false; break; }
                    const Render::Piece& piece = r.street[size_t(i)];
                    const int got = r.Acquire(piece.model, piece.material, piece.tm, piece.scale, r.streetHandles[size_t(i)]);
                    if (got == 1) { r.streetOn[size_t(i)] = 1; --budget; }
                    else if (got < 0) r.streetOn[size_t(i)] = 2;
                    else all = false;
                }
                if (all) shown = true;
            }
            if (shown)
                for (int i : idx) drawn += r.streetOn[size_t(i)] == 1;
        }
        m_drawn = drawn;
    }

    int Towns::NearestTown(const AZ::Vector3& at, float reach) const
    {
        int best = -1;
        float bd = reach;
        for (size_t i = 0; i < m_world.towns.size(); ++i)
        {
            const float d = std::hypot(float(m_world.towns[i].x) - at.GetX(), float(m_world.towns[i].y) - at.GetY());
            if (d < bd) { bd = d; best = int(i); }
        }
        return best;
    }

    int Towns::Road(float x0, float y0, float x1, float y1, float width)
    {
        return Sim::AddRoad(m_world, {{{double(x0), double(y0)}}, {{double(x1), double(y1)}}}, width);
    }
    int Towns::Zone(float x, float y, float r, Sim::Zone zone) { return Sim::ZoneArea(m_world, x, y, r, zone); }

    int Towns::Bulldoze(float x, float y, float r, bool roads)
    {
        const int n = Sim::Bulldoze(m_world, x, y, r, roads);
        if (roads && m_render)
        {
            // take up the street pieces in the circle (the road's gone from the rules too)
            Render& rr = *m_render;
            for (size_t i = 0; i < rr.street.size(); ++i)
            {
                const AZ::Vector3 p = rr.street[i].tm.GetTranslation();
                if (std::hypot(p.GetX() - x, p.GetY() - y) > r + 10.0f) continue;
                if (rr.streetOn[i] == 1) rr.fp->ReleaseMesh(rr.streetHandles[i]);
                rr.streetOn[i] = 2;
            }
        }
        return n;
    }

    void Towns::FastForward(int days)
    {
        for (int i = 0; i < days; ++i) Sim::Tick(m_world);
    }
}
