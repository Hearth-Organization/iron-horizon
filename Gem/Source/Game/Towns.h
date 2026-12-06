#pragma once
// Iron Horizon: the towns in the game (Dec 6, the owner: towns "like city skylines and transport freedom"; both:
// towns grow by themselves around the trains' service and deliveries, and you lay roads and zone). The rules are
// Sim/Economy; this draws them: the streets, each lot's building (Tools/make_town_buildings.py, TownBuildingData.h)
// as it grows, near the camera, and keeps the towns' stations in step with the trains.
#include "../Sim/Economy.h"

#include <AzCore/Math/Transform.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/functional.h>
#include <AzCore/std/smart_ptr/shared_ptr.h>
#include <AzCore/std/string/string.h>

namespace AZ::Render { class MeshFeatureProcessorInterface; }

namespace IronHorizon
{
    class Towns
    {
    public:
        struct StationPlace
        {
            AZStd::string name;
            AZ::Vector3 at;         // the platform's middle
            float angle = 0;        // the track's heading there (radians)
            int kind = 0;           // StationData kind: 0 town depot, 1 high platform, 2 streetcar stop, 3 terminal
            int line = -1;          // -1 the main, else the city line
            bool union_ = false;
        };
        // the game's side: ground height (false where there's no terrain), and whether a circle is taken by track,
        // platforms, water or other works (no lot or street there)
        AZStd::function<bool(float x, float y, float& z)> ground;
        AZStd::function<bool(float x, float y, float r)> taken;
        AZStd::function<void(float x, float y, float r)> clearTrees;

        //! Seeds the towns at their stations and lays their lots; `fp` draws them.
        void Build(AZ::Render::MeshFeatureProcessorInterface* fp, const AZStd::vector<StationPlace>& stations);
        void Clear();
        //! Runs the economy and keeps the drawn buildings and streets near the camera in step with it.
        void Update(float dt, const AZ::Vector3& camera, double time);

        Sim::World& World() { return m_world; }
        const Sim::World& World() const { return m_world; }
        //! The economy station of a StationData station (-1 if none).
        int StationOf(int stationData) const { return stationData >= 0 && stationData < int(m_stationOf.size()) ? m_stationOf[size_t(stationData)] : -1; }
        //! The town nearest a point (within `reach` m), or -1.
        int NearestTown(const AZ::Vector3& at, float reach) const;
        int Drawn() const { return m_drawn; }

        // the player's tools (console for now; the route builder later)
        int Road(float x0, float y0, float x1, float y1, float width);
        int Zone(float x, float y, float r, Sim::Zone zone);
        int Bulldoze(float x, float y, float r, bool roads);
        void FastForward(int days);

    private:
        struct Render;
        AZStd::shared_ptr<Render> m_render;
        Sim::World m_world;
        AZStd::vector<int> m_stationOf, m_cleared;
        int m_drawn = 0, m_roadsLaid = 0, m_ringsCleared = 0;
        double m_next = 0;
        void Check(Sim::Lot& lot);
        void LayStreets();
        void ClearTownTrees();
    };
}
