#include "TestLineComponent.h"
#include "Weather.h"
#include "Forest.h"
#include "WorldAssets.h"
#include "../Render/Photoreal.h"
#include "../Render/RayTracing.h"
#include "../Render/Sky.h"
#include "../Sim/Turnout.h"
#include "../Sim/CrossingData.h"
#include "../Sim/Detector.h"
#include "../Sim/BridgeData.h"
#include "../Sim/BridgeStyles.h"
#include "../Sim/StationData.h"
#include "Towns.h"

#include <AtomLyIntegration/CommonFeatures/CoreLights/AreaLightBus.h>

#include <Atom/RPI.Public/AuxGeom/AuxGeomDraw.h>
#include <Atom/RPI.Public/RPISystemInterface.h>
#include <Atom/RPI.Public/AuxGeom/AuxGeomFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RPI.Public/Pass/ParentPass.h>
#include <Atom/RPI.Public/GpuQuery/GpuQueryTypes.h>
#include <Atom/Feature/Mesh/MeshFeatureProcessorInterface.h>
#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <Atom/RPI.Reflect/Material/MaterialAsset.h>
#include <Atom/RPI.Public/Material/Material.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/std/sort.h>
#include <Atom/RPI.Public/ViewportContext.h>
#include <Atom/RPI.Public/ViewportContextBus.h>
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentConstants.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentConstants.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Console/IConsole.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/Math/MathUtils.h>
#include <AzCore/Math/Matrix3x3.h>
#include <AzCore/Math/Quaternion.h>
#include <AzCore/Serialization/EditContext.h>
#include <AzCore/Serialization/SerializeContext.h>
#include <AzCore/Settings/SettingsRegistry.h>
#include <AzCore/Module/ModuleManagerBus.h>
#include <AzCore/std/string/string.h>
#include <AzFramework/Components/CameraBus.h>
#include <AzFramework/Components/TransformComponent.h>
#include <AzFramework/Entity/GameEntityContextBus.h>
#include <AzFramework/Font/FontInterface.h>
#include <AzFramework/Terrain/TerrainDataRequestBus.h>
#include <AzFramework/Input/Devices/Gamepad/InputDeviceGamepad.h>
#include <AzFramework/Input/Devices/Keyboard/InputDeviceKeyboard.h>
#include <AzFramework/Input/Devices/Mouse/InputDeviceMouse.h>
#include <AzFramework/Input/Buses/Requests/InputSystemCursorRequestBus.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <algorithm>
#include <cctype>

// the terrain's shared material (its season settings, ihSnow and ihAutumn); kept here, not in the header, as the
// header is also built where Atom's RPI isn't linked
static AZ::Data::Instance<AZ::RPI::Material> s_terrainMaterial;

namespace IronHorizon
{
    struct TestLineComponent::TrackRender
    {
        AZ::Render::MeshFeatureProcessorInterface* fp = nullptr;
        AZStd::vector<AZ::Render::MeshFeatureProcessorInterface::MeshHandle> handles;
        AZStd::unordered_map<AZStd::string, AZ::Data::Asset<AZ::RPI::ModelAsset>> models;
        AZStd::unordered_map<AZStd::string, AZ::Data::Asset<AZ::RPI::MaterialAsset>> materials;
        AZStd::unordered_map<int, size_t> targets;   // switch target -> its handle's index
        AZStd::unordered_map<int, size_t> live;      // live piece -> its handle's index
        // Streaming (Dec 5: the whole network is ~66,000 track meshes over 12 miles of map, more than the GPU holds at
        // once): the plain pieces (rails, ties, ballast, bridge spans) are drawn only within StreamReach of the camera,
        // in cells, and given back once well out of it; the moving and lit ones (points, targets, lamps) stay
        static constexpr float StreamCell = 400.0f, StreamReach = 2600.0f, StreamKeep = 3200.0f;
        AZStd::vector<TrackPiece> stream;
        AZStd::vector<AZ::Render::MeshFeatureProcessorInterface::MeshHandle> streamHandles;
        AZStd::vector<char> streamOn;
        AZStd::unordered_map<int64_t, AZStd::vector<int>> cells;
        AZStd::unordered_map<int64_t, bool> cellOn;
        double nextCheck = 0.0;
        size_t on = 0;
        static int64_t Cell(float x, float y)
        {
            return (int64_t(int32_t(std::floor(y / StreamCell))) << 32) | uint32_t(int32_t(std::floor(x / StreamCell)));
        }
    };

    namespace LineCommands
    {
        TestLineComponent* s_running = nullptr;

        void Run(const char* name, const AZ::ConsoleCommandContainer& arguments)
        {
            if (!s_running)
            {
                AZ_Printf("IronHorizon", "%s: the test line isn't running", name);
                return;
            }
            AZStd::vector<AZStd::string> args;
            for (const auto& a : arguments) args.emplace_back(a);
            s_running->Command(name, args);
        }
        void View(const AZ::ConsoleCommandContainer& a) { Run("ih_view", a); }
        void SprayCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_spray", a); }
        void EnginesCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_engines", a); }
        void WeatherCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_weather", a); }
        void SnowDepthCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_snowdepth", a); }
        void FloodCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_flood", a); }
        void LakeCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_lake", a); }
        void LakeDrawCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_lakedraw", a); }
        void LakeIceCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_lakeice", a); }
        void PondsCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_ponds", a); }
        void Speed(const AZ::ConsoleCommandContainer& a) { Run("ih_speed", a); }
        void Brake(const AZ::ConsoleCommandContainer& a) { Run("ih_brake", a); }
        void Goto(const AZ::ConsoleCommandContainer& a) { Run("ih_goto", a); }
        void Lights(const AZ::ConsoleCommandContainer& a) { Run("ih_lights", a); }
        void Horn(const AZ::ConsoleCommandContainer& a) { Run("ih_horn", a); }
        void Hud(const AZ::ConsoleCommandContainer& a) { Run("ih_hud", a); }
        void Portrait(const AZ::ConsoleCommandContainer& a) { Run("ih_portrait", a); }
        void Time(const AZ::ConsoleCommandContainer& a) { Run("ih_time", a); }
        // ih_modules: every engine module the game loaded (to see which gems are really in)
        void Modules(const AZ::ConsoleCommandContainer&)
        {
            AZStd::string names;
            AZ::ModuleManagerRequestBus::Broadcast(&AZ::ModuleManagerRequests::EnumerateModules,
                [&names](const AZ::ModuleData& data)
                {
                    names += data.GetDebugName();
                    names += " ";
                    return true;
                });
            AZ_Printf("IronHorizon", "modules: %s", names.c_str());
        }
        void SkyTune(const AZ::ConsoleCommandContainer& a) { Run("ih_skytune", a); }
        void IblCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_ibl", a); }
        void LeavesCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_leaves", a); }
        void TrackCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_track", a); }
        void SpikesCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_spikes", a); }
        void GpuCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_gpu", a); }
        void Haze(const AZ::ConsoleCommandContainer& a) { Run("ih_haze", a); }
        void Engine(const AZ::ConsoleCommandContainer& a) { Run("ih_engine", a); }
        void ContentList(const AZ::ConsoleCommandContainer& a) { Run("ih_content", a); }
        void Where(const AZ::ConsoleCommandContainer& a) { Run("ih_where", a); }
        void Lineside(const AZ::ConsoleCommandContainer& a) { Run("ih_lineside", a); }
        void Cam(const AZ::ConsoleCommandContainer& a) { Run("ih_cam", a); }
        void Throw(const AZ::ConsoleCommandContainer& a) { Run("ih_throw", a); }
        void TableCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_table", a); }
        void WatchCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_watch", a); }
        void TownCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_town", a); }
        void IndustryCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_industry", a); }
        void OrderCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_order", a); }
        void SidingCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_siding", a); }
        void RoadCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_road", a); }
        void ZoneCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_zone", a); }
        void DozeCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_bulldoze", a); }
        void GrowCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_grow", a); }
        void DeliverCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_deliver", a); }
        void GroundCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_ground", a); }
        void Pour(const AZ::ConsoleCommandContainer& a) { Run("ih_pour", a); }
        void ForestCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_forest", a); }
        void SeasonCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_season", a); }
        void Dig(const AZ::ConsoleCommandContainer& a) { Run("ih_dig", a); }
        void Wet(const AZ::ConsoleCommandContainer& a) { Run("ih_wet", a); }
        void StreamCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_stream", a); }
        void GraphicsCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_graphics", a); }
        void Press(const AZ::ConsoleCommandContainer& a) { Run("ih_press", a); }
        void Grow(const AZ::ConsoleCommandContainer& a) { Run("ih_grow", a); }
        void SeasonsCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_seasons", a); }
        void FpsCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_fps", a); }
        void AaCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_aa", a); }
        void TourCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_tour", a); }
        void SoundCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_sound", a); }
        void RtCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_rt", a); }
        void FreezeCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_freeze", a); }
        void Clear(const AZ::ConsoleCommandContainer& a) { Run("ih_clear", a); }
        void Import(const AZ::ConsoleCommandContainer&) { Content::StartDropIn(); }
        AZ_CONSOLEFREEFUNC("ih_view", View, AZ::ConsoleFunctorFlags::Null, "ih_view <0 cab | 1 chase | 2 lineside>");
        AZ_CONSOLEFREEFUNC("ih_spray", SprayCmd, AZ::ConsoleFunctorFlags::Null, "ih_spray <seconds> <inches over the rail> [clear]: the train throws water as if wading that deep (to see the spray at any speed)");
        AZ_CONSOLEFREEFUNC("ih_engines", EnginesCmd, AZ::ConsoleFunctorFlags::Null, "ih_engines <1-4>: how many diesels head the train");
        AZ_CONSOLEFREEFUNC("ih_weather", WeatherCmd, AZ::ConsoleFunctorFlags::Null, "ih_weather <sunny|cloudy|fog|rain|storm|snow|blizzard|auto> [minutes]: the weather (rain and storm fall as snow and a blizzard below freezing)");
        AZ_CONSOLEFREEFUNC("ih_snowdepth", SnowDepthCmd, AZ::ConsoleFunctorFlags::Null, "ih_snowdepth <inches>: lay that much snow at once");
        AZ_CONSOLEFREEFUNC("ih_flood", FloodCmd, AZ::ConsoleFunctorFlags::Null, "ih_flood <feet>: the streams up at once, in feet a small gully stands (the big valleys rise up to ~36x that)");
        AZ_CONSOLEFREEFUNC("ih_lake", LakeCmd, AZ::ConsoleFunctorFlags::Null, "ih_lake <feet>: the lake's level against its usual shore at once (down to -79, empty)");
        AZ_CONSOLEFREEFUNC("ih_ponds", PondsCmd, AZ::ConsoleFunctorFlags::Null, "ih_ponds [0-1]: fill every hollow to that share of brim-full at once; no number: how many hold water");
        AZ_CONSOLEFREEFUNC("ih_lakeice", LakeIceCmd, AZ::ConsoleFunctorFlags::Null, "ih_lakeice <inches>: ice on the lake at once");
        AZ_CONSOLEFREEFUNC("ih_lakedraw", LakeDrawCmd, AZ::ConsoleFunctorFlags::Null, "ih_lakedraw <million gallons a day>: water taken from the lake (towns, industry)");
        AZ_CONSOLEFREEFUNC("ih_speed", Speed, AZ::ConsoleFunctorFlags::Null, "ih_speed <mph>: easy controls, ask for this speed");
        AZ_CONSOLEFREEFUNC("ih_brake", Brake, AZ::ConsoleFunctorFlags::Null, "ih_brake <0..1>: easy controls brake");
        AZ_CONSOLEFREEFUNC("ih_goto", Goto, AZ::ConsoleFunctorFlags::Null, "ih_goto <miles>: put the train, stopped, this far along the line");
        AZ_CONSOLEFREEFUNC("ih_lights", Lights, AZ::ConsoleFunctorFlags::Null, "ih_lights <0|1>: headlight and ditch lights");
        AZ_CONSOLEFREEFUNC("ih_horn", Horn, AZ::ConsoleFunctorFlags::Null, "ih_horn <0|1>");
        AZ_CONSOLEFREEFUNC("ih_haze", Haze, AZ::ConsoleFunctorFlags::Null,
            "ih_haze <density, -1 the level's> [top of the haze layer in m, 0 none]: the haze by eye");
        AZ_CONSOLEFREEFUNC("ih_modules", Modules, AZ::ConsoleFunctorFlags::Null, "ih_modules: list the engine modules the game loaded");
        AZ_CONSOLEFREEFUNC("ih_ground", GroundCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_ground [0|1]: put out the real-ground test patch beside the train (or take it away) and look at it");
        AZ_CONSOLEFREEFUNC("ih_forest", ForestCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_forest [near m] [far m] [thin] [stand-ins from m]: every tree out to near, one in thin out to far (crowns only), flat stand-ins beyond");
        AZ_CONSOLEFREEFUNC("ih_season", SeasonCmd, AZ::ConsoleFunctorFlags::Null, "ih_season <spring|summer|autumn|winter|0-3>: the trees' season");
        AZ_CONSOLEFREEFUNC("ih_freeze", FreezeCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_freeze <0|1> [degrees a second]: hold the camera where it is (and, with a speed, only turn it in place); for testing");
        AZ_CONSOLEFREEFUNC("ih_rt", RtCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_rt <trains|world> <0|1>: the trains' or the lineside's meshes in the ray-traced scene, or out of it");
        AZ_CONSOLEFREEFUNC("ih_sound", SoundCmd, AZ::ConsoleFunctorFlags::Null, "ih_sound <0..1>: how loud the game is (0 silent)");
        AZ_CONSOLEFREEFUNC("ih_tour", TourCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_tour <seconds per shot>: the camera moves on by itself (cab, chase, lineside low, chase, lineside high); 0 stops it");
        AZ_CONSOLEFREEFUNC("ih_aa", AaCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_aa <TAA|SMAA|MSAA>: how edges are smoothed (TAA, the default, also smooths leaves, grass and thin wires)");
        AZ_CONSOLEFREEFUNC("ih_fps", FpsCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_fps: frames a second over the last 10 s (average, the slowest 1% of frames, the slowest frame)");
        AZ_CONSOLEFREEFUNC("ih_seasons", SeasonsCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_seasons <seconds per season>: the year runs by in real time (60: a minute a season), the trees and grass "
            "turning with it; 0 stops it");
        AZ_CONSOLEFREEFUNC("ih_grow", Grow, AZ::ConsoleFunctorFlags::Null, "ih_grow <days>: move the calendar on (the grass grows back where it was dug)");
        AZ_CONSOLEFREEFUNC("ih_clear", Clear, AZ::ConsoleFunctorFlags::Null,
            "ih_clear <radius m> [m ahead of the train] [m to the side]: bare the ground there (as if dug), to watch it green over");
        AZ_CONSOLEFREEFUNC("ih_pour", Pour, AZ::ConsoleFunctorFlags::Null,
            "ih_pour <gravel|dirt|sand|mud|snow> <m3> [x y]: pour onto the test patch (m from its corner)");
        AZ_CONSOLEFREEFUNC("ih_dig", Dig, AZ::ConsoleFunctorFlags::Null, "ih_dig [x y] [radius m]: dig a bucketful out of the test patch");
        AZ_CONSOLEFREEFUNC("ih_graphics", GraphicsCmd, AZ::ConsoleFunctorFlags::Null, "ih_graphics [low|medium|high|ultra] | set <name> <value>: the graphics settings (saved as they change)");
        AZ_CONSOLEFREEFUNC("ih_stream", StreamCmd, AZ::ConsoleFunctorFlags::Null, "ih_stream <gallons a second> [x y m]: a stream running onto the test patch (0 stops it): watch it cut the ground and drop it where it slows");
        AZ_CONSOLEFREEFUNC("ih_wet", Wet, AZ::ConsoleFunctorFlags::Null, "ih_wet <0..1> [x y half-size m]: wet the test patch or part of it (1 soaks it; dirt turns to mud)");
        AZ_CONSOLEFREEFUNC("ih_press", Press, AZ::ConsoleFunctorFlags::Null, "ih_press <kPa> [x y half-size m]: press the test patch down");
        AZ_CONSOLEFREEFUNC("ih_gpu", GpuCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_gpu [frames]: time every render pass on the GPU over that many frames (60) and list where the frame goes");
        AZ_CONSOLEFREEFUNC("ih_spikes", SpikesCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_spikes <ms, 0 off>: log every frame slower than that, with what the game did just before it");
        AZ_CONSOLEFREEFUNC("ih_track", TrackCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_track [kind] [from mi] [to mi]: the track under the train and the kinds there are; with a kind, re-lay the main line (or those miles) with it");
        AZ_CONSOLEFREEFUNC("ih_leaves", LeavesCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_leaves [0-1]: crush that much leaf film onto the rails wherever broadleaf trees stand near the line (no number: how slick it is)");
        AZ_CONSOLEFREEFUNC("ih_ibl", IblCmd, AZ::ConsoleFunctorFlags::Null,
            "ih_ibl <1 our skies | 0 the level's photo> [clear stops] [overcast stops]: the light from all round and what reflections show of the sky");
        AZ_CONSOLEFREEFUNC("ih_skytune", SkyTune, AZ::ConsoleFunctorFlags::Null,
            "ih_skytune <sunlight stops> [sky stops] [ambient stops]: brighter or darker than the time of day gives, by eye");
        AZ_CONSOLEFREEFUNC("ih_time", Time, AZ::ConsoleFunctorFlags::Null,
            "ih_time <hour 0-24> [game hours per real second]: the time of day, and how fast it runs (0 stands still)");
        AZ_CONSOLEFREEFUNC("ih_portrait", Portrait, AZ::ConsoleFunctorFlags::Null,
            "ih_portrait <0|1> [vertical fov deg]: roll the camera a quarter turn so a landscape window films a 9:16 shot");
        AZ_CONSOLEFREEFUNC("ih_hud", Hud, AZ::ConsoleFunctorFlags::Null, "ih_hud <0|1>: show or hide the HUD");
        AZ_CONSOLEFREEFUNC("ih_engine", Engine, AZ::ConsoleFunctorFlags::Null, "ih_engine <diesel|steam|imported id>: change engines (the train stops first)");
        AZ_CONSOLEFREEFUNC("ih_content", ContentList, AZ::ConsoleFunctorFlags::Null, "ih_content: list the imported vehicles");
        AZ_CONSOLEFREEFUNC("ih_import", Import, AZ::ConsoleFunctorFlags::Null, "ih_import: import anything new in ~/Iron Horizon/Drop trains here");
        AZ_CONSOLEFREEFUNC("ih_lineside", Lineside, AZ::ConsoleFunctorFlags::Null,
            "ih_lineside <m ahead of the train> [m to the side] [m up]: stand the lineside camera there (for filming)");
        AZ_CONSOLEFREEFUNC("ih_throw", Throw, AZ::ConsoleFunctorFlags::Null, "ih_throw: throw the next switch ahead (the T key)");
        AZ_CONSOLEFREEFUNC("ih_town", TownCmd, AZ::ConsoleFunctorFlags::Null, "ih_town [n]: list the towns (people, jobs, demand), or one town's, and put the camera over it");
        AZ_CONSOLEFREEFUNC("ih_industry", IndustryCmd, AZ::ConsoleFunctorFlags::Null, "ih_industry [n [near|top|chute|stock <0..1>|dust <tons> [drop m]]]: list the industries, put the camera over site n, or (tests) set its pile or drop a load for its dust");
        AZ_CONSOLEFREEFUNC("ih_order", OrderCmd, AZ::ConsoleFunctorFlags::Null, "ih_order <n>: give the driver an order, as the buttons do (1 couple, 2 uncouple, 4 wait, 5 load/unload, 6 stop)");
        AZ_CONSOLEFREEFUNC("ih_siding", SidingCmd, AZ::ConsoleFunctorFlags::Null, "ih_siding <n> [empty]: put your train, stopped, on siding n (its switch lined), cars empty if asked");
        AZ_CONSOLEFREEFUNC("ih_road", RoadCmd, AZ::ConsoleFunctorFlags::Null, "ih_road <x0> <y0> <x1> <y1> [avenue]: lay a street (lots both sides, unzoned)");
        AZ_CONSOLEFREEFUNC("ih_zone", ZoneCmd, AZ::ConsoleFunctorFlags::Null, "ih_zone <x> <y> <radius m> <R|C|I|O|none>: zone the lots in a circle");
        AZ_CONSOLEFREEFUNC("ih_bulldoze", DozeCmd, AZ::ConsoleFunctorFlags::Null, "ih_bulldoze <x> <y> <radius m> [roads]: clear buildings (and streets)");
        AZ_CONSOLEFREEFUNC("ih_grow", GrowCmd, AZ::ConsoleFunctorFlags::Null, "ih_grow <economy days>: run the towns and industry ahead (2.5 s of play a day)");
        AZ_CONSOLEFREEFUNC("ih_deliver", DeliverCmd, AZ::ConsoleFunctorFlags::Null, "ih_deliver <town n> <tons>: a test delivery of food, goods, fuel, lumber and concrete to a town's station");
        AZ_CONSOLEFREEFUNC("ih_watch", WatchCmd, AZ::ConsoleFunctorFlags::Null, "ih_watch [n]: the camera follows the other train n (the V key), or your own (-1 / no number)");
        AZ_CONSOLEFREEFUNC("ih_table", TableCmd, AZ::ConsoleFunctorFlags::Null, "ih_table [stop]: turn the turntable you're on (the Y key): to the next empty stall, or stop n (0: the lead)");
        AZ_CONSOLEFREEFUNC("ih_cam", Cam, AZ::ConsoleFunctorFlags::Null,
            "ih_cam <x> <y> <z> <look x> <look y> <look z>: a camera fixed at a world point looking at another; ih_cam off");
        AZ_CONSOLEFREEFUNC("ih_where", Where, AZ::ConsoleFunctorFlags::Null, "ih_where: print where the train is and how fast");
    }

    namespace
    {
        constexpr double MetresPerMile = 1609.344;
        constexpr double Mph = 2.236936;  // m/s to mph

        AZ::Vector3 V(const Sim::Vec3& v) { return AZ::Vector3(float(v.x), float(v.y), float(v.z)); }

        // the engine terminals (Dec 5, the owner: "both needs a few round houses"): Lakeport's at the start of the line and
        // Redrock's outside the valley curve, each on its terrace (Tools/make_world.py PADS) at the end of its lead
        struct TerminalSite { const char* lead; float x, y; };
        const TerminalSite s_terminals[] = {
            {"Engine terminal lead", -7300.0f, 5420.0f}, {"Redrock engine terminal lead", -6200.0f, -3850.0f}};

        AZ::Data::AssetId Find(const char* path)
        {
            AZ::Data::AssetId id;
            AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath, path,
                AZ::Data::s_invalidAssetType, false);
            AZ_Warning("IronHorizon", id.IsValid(), "Not found: %s", path);
            return id;
        }

        // A frame from forward and up (both roughly unit), x forward, z up.
        AZ::Quaternion Frame(AZ::Vector3 forward, AZ::Vector3 up)
        {
            forward.Normalize();
            AZ::Vector3 left = up.Cross(forward).GetNormalized();
            up = forward.Cross(left).GetNormalized();
            return AZ::Quaternion::CreateFromMatrix3x3(AZ::Matrix3x3::CreateFromColumns(forward, left, up)).GetNormalized();
        }

        // The track panels (Tools/make_world.py): a 10 m piece for curves and a 30 m piece where it's nearly straight.
        struct PanelKind { double length; const char* rails; const char* ties; const char* ballast; };
        const PanelKind Panels[2] = {
            {10.0, "assets/models/track/trackrails/trackrails.fbx.azmodel", "assets/models/track/trackties/trackties.fbx.azmodel",
             "assets/models/track/trackballast/trackballast.fbx.azmodel"},
            {30.0, "assets/models/track/trackrails30/trackrails30.fbx.azmodel", "assets/models/track/trackties30/trackties30.fbx.azmodel",
             "assets/models/track/trackballast30/trackballast30.fbx.azmodel"},
        };
    }

    void TestLineComponent::Reflect(AZ::ReflectContext* context)
    {
        if (auto* serialize = azrtti_cast<AZ::SerializeContext*>(context))
        {
            serialize->Class<TestLineComponent, AZ::Component>()
                ->Version(1)
                ->Field("Camera", &TestLineComponent::m_camera)
                ->Field("StartAt", &TestLineComponent::m_startAt)
                ->Field("Environment", &TestLineComponent::m_environment)
                ->Field("Sun", &TestLineComponent::m_sun)
                ->Field("GlobalSky", &TestLineComponent::m_globalSky)
                ->Field("Hours", &TestLineComponent::m_hours)
                ->Field("Lights", &TestLineComponent::m_lights);
            if (auto* edit = serialize->GetEditContext())
            {
                edit->Class<TestLineComponent>("Test Line", "Iron Horizon's mountain test line: the world, the train and driving it.")
                    ->ClassElement(AZ::Edit::ClassElements::EditorData, "")
                    ->Attribute(AZ::Edit::Attributes::AppearsInAddComponentMenu, AZ_CRC_CE("Game"))
                    ->Attribute(AZ::Edit::Attributes::Category, "Iron Horizon")
                    ->DataElement(AZ::Edit::UIHandlers::Default, &TestLineComponent::m_camera, "Camera", "The level's camera")
                    ->DataElement(AZ::Edit::UIHandlers::Default, &TestLineComponent::m_startAt, "Start at (m)",
                                  "Where along the line the train starts")
                    ->DataElement(AZ::Edit::UIHandlers::Default, &TestLineComponent::m_environment, "Environment",
                                  "The level's Atom Default Environment (for the photoreal look)")
                    ->DataElement(AZ::Edit::UIHandlers::Default, &TestLineComponent::m_sun, "Sun",
                                  "The level's sun: directional light and physical sky (moved for the time of day)")
                    ->DataElement(AZ::Edit::UIHandlers::Default, &TestLineComponent::m_globalSky, "Global sky",
                                  "The level's image-based light (dimmed and brightened with the sky)")
                    ->DataElement(AZ::Edit::UIHandlers::Default, &TestLineComponent::m_hours, "Time of day (h)",
                                  "Solar hours the level starts at: 6.4 is dawn, 12 midday, 18 dusk")
                    ->DataElement(AZ::Edit::UIHandlers::Default, &TestLineComponent::m_lights, "Lights",
                                  "Headlight left, right, ditch light left, right: spot lights the locomotive carries");
            }
        }
    }

    AZ::Entity* TestLineComponent::Spawn(const char* name, const char* model, const char* material)
    {
        AZ::Entity* e = nullptr;
        AzFramework::GameEntityContextRequestBus::BroadcastResult(e, &AzFramework::GameEntityContextRequestBus::Events::CreateGameEntity, name);
        if (!e)
        {
            return nullptr;
        }
        if (e->GetState() == AZ::Entity::State::Constructed)
        {
            e->Init();
        }
        if (e->GetState() == AZ::Entity::State::Active)
        {
            e->Deactivate();
        }
        e->CreateComponent<AzFramework::TransformComponent>();
        e->CreateComponent(AZ::Render::MeshComponentTypeId);
        e->CreateComponent(AZ::Render::MaterialComponentTypeId);
        e->Activate();
        const AZ::Data::AssetId modelId = Find(model);
        if (!modelId.IsValid())
        {
            return e;   // not built yet (the Asset Processor still working through it): an empty entity, not a crash
        }
        AZ::Render::MeshComponentRequestBus::Event(e->GetId(), &AZ::Render::MeshComponentRequests::SetModelAssetId, modelId);
        AZ::Render::MaterialComponentRequestBus::Event(e->GetId(), &AZ::Render::MaterialComponentRequests::SetMaterialAssetIdOnDefaultSlot,
            Find(material));
        return e;
    }

    AZ::Transform TestLineComponent::OnTrack(double distance, double up) const
    {
        return OnTrackOf(*m_track, distance, up);
    }

    AZ::Transform TestLineComponent::OnTrackOf(const Sim::Track& track, double distance, double up)
    {
        const Sim::TrackPoint p = track.At(distance);
        const AZ::Vector3 forward = V(p.forward);
        AZ::Vector3 side = AZ::Vector3::CreateAxisZ().Cross(forward).GetNormalized();
        const AZ::Vector3 upright = AZ::Vector3::CreateAxisZ() * float(std::cos(p.bank)) + side * float(std::sin(p.bank));
        AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(Frame(forward, upright), V(p.position));
        tm.SetTranslation(tm.GetTranslation() + upright * float(up));
        return tm;
    }

    TestLineComponent* TestLineComponent::Running() { return LineCommands::s_running; }

    void TestLineComponent::Command(const AZStd::string& name, const AZStd::vector<AZStd::string>& args)
    {
        const double value = args.empty() ? 0.0 : std::atof(args[0].c_str());
        auto& c = m_controls;
        if (name == "ih_view")
        {
            m_view = View(AZ::GetClamp(int(value), 1, int(View::Count) - 1));   // no cab view (no inside model yet)
            m_linesideAt = -1;
            m_linesideSide = 11.0f;
            m_linesideHeight = 2.2f;
        }
        else if (name == "ih_ground")
        {
            if (!args.empty() && value == 0)
            {
                m_patch.reset();
                if (m_view == View::Ground) m_view = View::Chase;
            }
            else
            {
                // beside the line a little ahead of the train, its snow about level with the rails
                const AZ::Transform spot = OnTrack(AZ::GetMin(m_train->HeadPosition() + 40.0, m_track->Length() - 1.0), 0);
                const AZ::Vector3 at = spot.GetTranslation() + spot.GetBasisY() * 20.0f;
                // it stands on the ground there, so its sides show its layers like a cutaway
                float ground = at.GetZ() - 2.8f;
                for (const AZ::Vector3& d : {AZ::Vector3(0, 0, 0), AZ::Vector3(-6, -6, 0), AZ::Vector3(6, -6, 0), AZ::Vector3(-6, 6, 0), AZ::Vector3(6, 6, 0)})
                {
                    bool exists = false;
                    float h = 0.0f;
                    AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                        at.GetX() + d.GetX(), at.GetY() + d.GetY(), AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                    if (exists) ground = AZ::GetMax(ground, h);
                }
                m_patch = AZStd::make_unique<GroundPatch>(AZ::Vector3(at.GetX() - 6.0f, at.GetY() - 6.0f, ground), 48, 48, 40, 0.25);
                m_view = View::Ground;
                AZ_Printf("IronHorizon", "ih_ground: a 12 x 12 m patch of real ground at (%.0f, %.0f)", at.GetX(), at.GetY());
            }
        }
        else if (name == "ih_forest")
        {
            AZ_Printf("IronHorizon", "ih_forest: %s", m_forest ? m_forest->Command(args).c_str() : "no forest loaded");
        }
        else if (name == "ih_season")
        {
            static const char* const names[] = {"spring", "summer", "autumn", "winter"};
            int season = args.empty() ? 1 : std::atoi(args[0].c_str());
            for (int i = 0; i < 4 && !args.empty(); ++i)
            {
                if (args[0] == names[i]) season = i;
            }
            if (m_forest) m_forest->SetSeason(season);
            m_shownSeason = AZ::GetClamp(season, 0, 3);
            // the calendar goes to the middle of that season (the living ground grows by it)
            static const double middle[] = {120, 196, 288, 15};
            m_day = std::floor(m_day / 365.0) * 365.0 + middle[AZ::GetClamp(season, 0, 3)];
            AZ_Printf("IronHorizon", "ih_season: %s", names[AZ::GetClamp(season, 0, 3)]);
        }
        else if (name == "ih_aa")
        {
            const AZStd::string method = args.empty() ? "TAA" : args[0];
            bool done = false;
            if (AZ::RPI::Scene* scene = AZ::RPI::Scene::GetSceneForEntityId(GetEntityId()))
            {
                if (auto pipeline = scene->GetDefaultRenderPipeline())
                {
                    done = pipeline->SetActiveAAMethod(method);
                }
            }
            AZ_Printf("IronHorizon", "ih_aa: %s %s", method.c_str(), done ? "on" : "not available");
        }
        else if (name == "ih_fps")
        {
            // the last 10 s of frames, newest back (a slow spell long ago doesn't hide how it runs now)
            AZStd::vector<float> t;
            double span = 0;
            for (size_t k = 1; k <= m_frameTimes.size() && span < 10.0; ++k)
            {
                const float f = m_frameTimes[(m_frameAt + m_frameTimes.size() * 4 - k) % m_frameTimes.size()];
                if (f <= 0) break;
                t.push_back(f);
                span += f;
            }
            if (t.empty())
            {
                AZ_Printf("IronHorizon", "ih_fps: no frames yet");
            }
            else
            {
                double sum = 0;
                for (float f : t) sum += f;
                AZStd::sort(t.begin(), t.end());
                const float slow1 = t[size_t(t.size() * 0.99)], slowest = t.back();
                AZ_Printf("IronHorizon", "ih_fps: average %.1f fps, slowest 1%% %.1f fps, slowest frame %.1f ms (%zu frames)",
                    t.size() / sum, 1.0 / slow1, slowest * 1000.0, t.size());
                AZ_Printf("IronHorizon", "ih_fps: game ms a frame: setup %.2f, controls/sky %.2f, physics %.2f, place train %.2f, "
                    "signals/camera %.2f, sound %.2f, forest %.2f, ground/hud/bridge %.2f",
                    m_partMs[0], m_partMs[1], m_partMs[2], m_partMs[3], m_partMs[4], m_partMs[5], m_partMs[6], m_partMs[7]);
            }
        }
        else if (name == "ih_seasons")
        {
            m_seasonSeconds = args.empty() ? 60.0 : AZ::GetClamp(std::atof(args[0].c_str()), 0.0, 3600.0);
            AZ_Printf("IronHorizon", "ih_seasons: %s", m_seasonSeconds > 0
                ? AZStd::string::format("a season every %.0f s", m_seasonSeconds).c_str() : "off");
        }
        else if (name == "ih_grow")
        {
            m_day += AZ::GetClamp(value, 0.0, 3650.0);
            AZ_Printf("IronHorizon", "ih_grow: day %.1f of the year %d", std::fmod(m_day, 365.0), int(m_day / 365.0));
        }
        else if (name == "ih_clear")
        {
            const double ahead = args.size() > 1 ? std::atof(args[1].c_str()) : 0.0;
            const double side = args.size() > 2 ? std::atof(args[2].c_str()) : 0.0;
            const Sim::TrackPoint at = m_track->At(AZ::GetClamp(m_train->HeadPosition() + ahead, 0.0, m_track->Length()));
            const double rx = at.forward.y, ry = -at.forward.x;   // to the right of the line
            const double x = at.position.x + rx * side, y = at.position.y + ry * side;
            if (m_forest) m_forest->Cover().Clear(x, y, AZ::GetClamp(value, 0.5, 50.0));
            AZ_Printf("IronHorizon", "ih_clear: bare ground %.1f m across at %.0f, %.0f", value * 2, x, y);
        }
        else if (name == "ih_pour" || name == "ih_dig" || name == "ih_wet" || name == "ih_press" || name == "ih_stream")
        {
            // digging or pouring onto the test patch leaves bare ground there (the grass grows back over the days)
            if (m_patch && m_forest && (name == "ih_dig" || name == "ih_pour"))
            {
                const double mid = m_patch->Size() * 0.5;
                const size_t xi = name == "ih_dig" ? 0 : 2;
                const double px = args.size() > xi ? std::atof(args[xi].c_str()) : mid;
                const double py = args.size() > xi + 1 ? std::atof(args[xi + 1].c_str()) : mid;
                const double r = name == "ih_dig" ? (args.size() > 2 ? std::atof(args[2].c_str()) : 1.0) * 1.3
                                                  : std::sqrt(AZ::GetMax(args.size() > 1 ? std::atof(args[1].c_str()) : 2.0, 0.1)) * 1.2;
                m_forest->Cover().Clear(m_patch->Corner().GetX() + px, m_patch->Corner().GetY() + py, r);
            }
            if (!m_patch)
            {
                AZ_Printf("IronHorizon", "%s: put the test patch out first (ih_ground)", name.c_str());
                return;
            }
            AZ_Printf("IronHorizon", "%s: %s", name.c_str(), m_patch->Command(name, args).c_str());
        }
        else if (name == "ih_lineside")
        {
            // a filming spot: value metres ahead of the train's head (negative = behind it), then side and height
            m_view = View(2);
            m_linesideAt = AZ::GetClamp(m_train->HeadPosition() + value, 1.0, m_track->Length() - 1.0);
            m_linesideSide = args.size() > 1 ? float(std::atof(args[1].c_str())) : 11.0f;
            m_linesideHeight = args.size() > 2 ? float(std::atof(args[2].c_str())) : 2.2f;
        }
        else if (name == "ih_speed")
        {
            if (!m_easyMode) { m_easyMode = true; }
            ShowCursor(!m_looking);
            m_easySpeed = value / Mph;
            m_easyBrake = 0;
            // ih_speed <mph> now: already rolling at that speed (for filming; a heavy freight takes minutes to get there)
            if (args.size() >= 2 && args[1] == "now")
            {
                m_train->SetSpeed(m_easySpeed);
                m_easy = Sim::EasyDriver();
            }
        }
        else if (name == "ih_brake")
        {
            m_easyMode = true;
            m_easyBrake = AZ::GetClamp(value, 0.0, 1.0);
        }
        else if (name == "ih_goto")
        {
            if (m_track->SpurCount() > 0 && m_track->SpurLined(0)) m_track->LineSpur(0, false);   // off the roundhouse lead
            const double at = AZ::GetClamp(value * MetresPerMile, 400.0, m_track->Length() - 50.0);
            m_easySpeed = 0;
            BuildTrain(at);
            if (m_railway && m_playerMove >= 0) m_railway->SetTrain(m_playerMove, m_train.get());
            if (m_ai && m_railway && m_aiMove >= 0)
            {
                // the other train goes half the loop away, so a jump never lands you on top of it
                const double L = m_track->Length();
                BuildAiTrain(AZ::GetClamp(std::fmod(at + 0.5 * L, L), 600.0, L - 600.0));
                m_railway->SetTrain(m_aiMove, m_ai.get());
            }
            m_linesideAt = -1;
        }
        else if (name == "ih_lights") { c.headlight = value != 0; }
        else if (name == "ih_horn") { c.horn = value != 0; c.steam.whistle = value != 0; }
        else if (name == "ih_hud") { m_hud = value != 0; }
        else if (name == "ih_table")
        {
            TurnTable(args.empty() ? -1 : int(value));
            AZ_Printf("IronHorizon", "ih_table: %s", m_message.c_str());
        }
        else if (name == "ih_throw")
        {
            ThrowNextSwitch();
            AZ_Printf("IronHorizon", "ih_throw: %s", m_message.c_str());
        }
        else if (name == "ih_siding")
        {
            const int k = int(value);
            if (k < 0 || k >= m_track->SidingCount()) { AZ_Printf("IronHorizon", "ih_siding: no siding %d", k); return; }
            if (m_track->SpurCount() > 0 && m_track->SpurLined(0)) m_track->LineSpur(0, false);   // off the roundhouse lead
            m_track->Line(k, true);
            m_easySpeed = 0;
            BuildTrain(m_track->RouteTo(k) - 40.0);
            if (args.size() > 1)
            {
                // "empty", or a cargo's name ("coal", "logs", ...): the cars that carry it loaded with it, as if from
                // the far end of the line an hour ago, the rest empty
                int cargo = -1;
                for (int c = 0; c < Sim::CargoCount; ++c)
                {
                    AZStd::string n = Sim::Info(Sim::Cargo(c)).name;
                    AZStd::to_lower(n.begin(), n.end());
                    if (n == args[1]) cargo = c;
                }
                for (auto& car : m_train->Cars())
                {
                    if (car.isLocomotive || car.spec.capacity <= 0) continue;
                    const bool fill = cargo >= 0 && Sim::Carries(car.spec.kind, Sim::Cargo(cargo));
                    car.spec.loadMass = fill ? car.spec.capacity : 0.0;
                    car.spec.cargo = fill ? cargo : -1;
                    car.spec.loadedX = m_industries.empty() ? 0.0 : m_industries[0].yard.GetX();
                    car.spec.loadedY = m_industries.empty() ? 0.0 : m_industries[0].yard.GetY();
                    car.spec.loadedAt = m_time - 3600.0;
                }
            }
            if (m_railway && m_playerMove >= 0) m_railway->SetTrain(m_playerMove, m_train.get());
            m_linesideAt = -1;
            AZ_Printf("IronHorizon", "ih_siding %d %s: %zu cars", k, m_track->Siding(k).name, m_train->Cars().size());
        }
        else if (name == "ih_order")
        {
            StartDriverCommand(int(value));
            const Sim::TrackNetwork::Place at = m_railway->HeadPlace(m_playerMove);
            AZStd::string cars;
            for (const auto& car : m_train->Cars())
                if (!car.isLocomotive) cars += AZStd::string::format(" [%s/%s/%d/%.0ft]", car.spec.name.c_str(), car.spec.kind.c_str(), car.spec.cargo, car.spec.loadMass / 907.2);
            AZ_Printf("IronHorizon", "ih_order %d: site %d, head on siding %d, said: %s; cars:%s", int(value), m_commandSite, at.siding, m_message.c_str(), cars.c_str());
        }
        else if (name == "ih_industry")
        {
            if (!m_towns || m_industries.empty() || m_industries[0].plant < 0) { AZ_Printf("IronHorizon", "ih_industry: the industries aren't in the economy yet"); return; }
            const Sim::World& w = m_towns->World();
            if (args.empty())
            {
                for (size_t i = 0; i < m_industries.size(); ++i)
                {
                    const IndustrySite& site = m_industries[i];
                    const Sim::Plant& p = w.plants[size_t(site.plant)];
                    AZStd::string stock;
                    for (int c = 0; c < Sim::CargoCount; ++c)
                        if (p.stock[size_t(c)] > 0.5) stock += AZStd::string::format(" %s %.0f t", Sim::Info(Sim::Cargo(c)).name, p.stock[size_t(c)]);
                    AZ_Printf("IronHorizon", "site %zu %s, %s %s on %s: level %d, shipped %.2f, supplied %.2f, earned $%.0f, has%s",
                        i, site.plantName.c_str(), site.sim.ships ? "ships" : "takes", site.sim.product.c_str(), m_track->Siding(site.siding).name,
                        p.level, p.shipped, p.supplied, site.earned, stock.empty() ? " nothing" : stock.c_str());
                }
                AZ_Printf("IronHorizon", "ih_industry: %zu sites, %zu plants, $%.0f earned", m_industries.size(), w.plants.size(), w.money);
            }
            else if (args.size() >= 3 && args[1] == "exhaust")
            {
                m_exhaustOn = std::atoi(args[2].c_str()) != 0;   // a test: the steam engines' exhaust on or off
                if (!m_exhaustOn) m_dust.ClearExhaust();
                AZ_Printf("IronHorizon", "ih_industry: steam exhaust %s (%zu puffs in the air)", m_exhaustOn ? "on" : "off", m_dust.Count());
            }
            else if (args.size() >= 3 && args[1] == "dust")
            {
                // a test: as if this many tons were dropped this far at the site's chute or pit, a ton a frame
                IndustrySite& site = m_industries[size_t(AZ::GetClamp(int(value), 0, int(m_industries.size()) - 1))];
                m_dustTest = float(std::atof(args[2].c_str()));
                m_dustTestDrop = args.size() > 3 ? float(std::atof(args[3].c_str())) : 0.6f;
                m_dustTestMoisture = args.size() > 4 ? float(std::atof(args[4].c_str())) : -1.0f;
                m_dustTestSite = int(&site - m_industries.data());
                AZ_Printf("IronHorizon", "ih_industry: %.0f tons dropping %.1f m at %s (wind %.1f m/s, ground wetness %.2f, rain %.2f); %zu puffs, %.3f kg in the air",
                    m_dustTest, m_dustTestDrop, site.plantName.c_str(), m_sky.Wind(), m_sky.Wetness(), m_sky.Rain(), m_dust.Count(), m_dust.Airborne());
            }
            else if (args.size() >= 3 && args[1] == "stock" && m_industries[size_t(AZ::GetClamp(int(value), 0, int(m_industries.size()) - 1))].sim.cargo >= 0)
            {
                // a test: set the plant's pile of this site's cargo to a share of what it holds (the pile follows)
                const IndustrySite& site = m_industries[size_t(AZ::GetClamp(int(value), 0, int(m_industries.size()) - 1))];
                Sim::Plant& p = m_towns->World().plants[size_t(site.plant)];
                p.stock[size_t(site.sim.cargo)] = AZ::GetClamp(std::atof(args[2].c_str()), 0.0, 1.0) * p.Capacity();
                AZ_Printf("IronHorizon", "ih_industry: %s now has %.0f tons", site.plantName.c_str(), p.stock[size_t(site.sim.cargo)]);
            }
            else
            {
                // from the main line's far side, up high, looking over the site to its yard (or "near": down by the track)
                const IndustrySite& site = m_industries[size_t(AZ::GetClamp(int(value), 0, int(m_industries.size()) - 1))];
                const Sim::SidingSpec& spec = m_track->Siding(site.siding);
                const Sim::TrackPoint p = m_geometry->Main().At(spec.from + site.along * (spec.to - spec.from));
                const AZ::Vector3 rail = V(p.position);
                AZ::Vector3 out = site.yard - rail;
                out.SetZ(0);
                out.Normalize();
                const AZ::Vector3 along = out.Cross(AZ::Vector3::CreateAxisZ());
                const bool near_ = args.size() > 1 && args[1] != "top" && args[1] != "chute";
                if (args.size() > 1 && args[1] == "chute")
                {
                    // close by the chute or pit on its own track, looking at the car under it
                    const double spot = IndustrySpot(site);
                    const AZ::Vector3 at = OnTrack(spot, 0.0).GetTranslation();
                    AZ::Vector3 o = site.yard - at;
                    o.SetZ(0);
                    o.Normalize();
                    const AZ::Vector3 a = o.Cross(AZ::Vector3::CreateAxisZ());
                    m_camFixed = true;
                    m_camEye = at + o * 9.0f + a * 16.0f + AZ::Vector3(0, 0, 7.5f);
                    m_camAt = at + AZ::Vector3(0, 0, 3.0f);
                    return;
                }
                if (args.size() > 1 && args[1] == "top")
                {
                    // straight down over the site from 150 m, a little off to the main's side
                    m_camFixed = true;
                    const AZ::Vector3 mid = site.yard * 0.5f + rail * 0.5f;
                    m_camEye = mid - out * 30.0f + AZ::Vector3(0, 0, 150.0f);
                    m_camAt = mid;
                    AZ_Printf("IronHorizon", "ih_industry top: yard (%.0f, %.0f, %.0f), rail (%.0f, %.0f, %.0f)",
                        site.yard.GetX(), site.yard.GetY(), site.yard.GetZ(), rail.GetX(), rail.GetY(), rail.GetZ());
                    return;
                }
                m_camFixed = true;
                // near: on the industry's own side, by the track, looking along it past the loadout to the yard
                m_camEye = near_ ? rail + out * 14.0f + along * 60.0f + AZ::Vector3(0, 0, 10.0f)
                                 : rail - out * 120.0f + along * 70.0f + AZ::Vector3(0, 0, 70.0f);
                m_camAt = near_ ? rail + out * 30.0f - along * 10.0f : site.yard * 0.6f + rail * 0.4f;
                if (near_) m_camAt.SetZ(AZ::GetMax(rail.GetZ(), site.yard.GetZ()) + 6.0f);
                AZ_Printf("IronHorizon", "ih_industry %d %s (%s %s)", int(value), site.plantName.c_str(), site.sim.ships ? "ships" : "takes", site.sim.product.c_str());
            }
        }
        else if (name == "ih_town" || name == "ih_road" || name == "ih_zone" || name == "ih_bulldoze" || name == "ih_grow" || name == "ih_deliver")
        {
            if (!m_towns) { AZ_Printf("IronHorizon", "%s: the towns aren't built yet", name.c_str()); return; }
            Sim::World& w = m_towns->World();
            auto f = [&](size_t i) { return i < args.size() ? float(std::atof(args[i].c_str())) : 0.0f; };
            if (name == "ih_town")
            {
                if (args.empty())
                {
                    for (size_t i = 0; i < w.towns.size(); ++i)
                    {
                        const Sim::Town& t = w.towns[i];
                        int lots = 0, built = 0, blocked = 0;
                        for (const Sim::Lot& l : w.lots)
                            if (l.town == int(i)) { ++lots; built += l.level > 0 && !l.blocked; blocked += l.blocked; }
                        AZ_Printf("IronHorizon", "town %zu %s at (%.0f, %.0f): %d people, %d jobs, ring %d, service %.1f/h, demand R %.2f C %.2f I %.2f O %.2f, lots %d built %d blocked %d",
                            i, t.name.c_str(), t.x, t.y, t.population, t.jobs, t.ring, t.service, t.demand[1], t.demand[2], t.demand[3], t.demand[4], lots, built, blocked);
                    }
                    AZ_Printf("IronHorizon", "ih_town: %zu towns, %zu lots, day %.0f, $%.0f earned, %d meshes drawn", w.towns.size(), w.lots.size(), w.day, w.money, m_towns->Drawn());
                }
                else
                {
                    const size_t i = size_t(AZ::GetClamp(int(value), 0, int(w.towns.size()) - 1));
                    const Sim::Town& t = w.towns[i];
                    float z = 0;
                    bool exists = false;
                    AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(z, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                        float(t.x), float(t.y), AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                    // over the town, looking down at main street from the edge of town
                    const float c0 = std::cos(float(t.angle)), s0 = std::sin(float(t.angle));
                    // the town's own side of the track (a mountainside town may have only one), and its depth that way
                    const float side = t.left >= t.right ? 1.0f : -1.0f;
                    const float deep = 40.0f + float(AZStd::max(1, AZStd::min(t.ring, side > 0 ? t.left : t.right))) * 120.0f;
                    auto groundAt = [&](float x, float y, float fallback)
                    {
                        float h = fallback;
                        bool ok = false;
                        AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                            x, y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &ok);
                        return ok ? h : fallback;
                    };
                    // from across the track, up high, looking over the town to its far edge
                    const float ex = float(t.x) + s0 * side * 220.0f, ey = float(t.y) - c0 * side * 220.0f;
                    const float lx = float(t.x) - s0 * side * deep * 0.5f, ly = float(t.y) + c0 * side * deep * 0.5f;
                    m_camFixed = true;
                    m_camEye = AZ::Vector3(ex, ey, AZStd::max(groundAt(ex, ey, z), z) + 110.0f);
                    m_camAt = AZ::Vector3(lx, ly, groundAt(lx, ly, z));
                    if (args.size() > 1)
                    {
                        // down on a street: along Front Street (side 1 or -1), or up Main Street (2)
                        // 1: along Front Street on the town's side; -1: the other side's; 2: up the cross street by the depot
                        const int how = std::atoi(args[1].c_str());
                        const float sv = how == -1 ? -side : side;
                        auto at = [&](float u, float v) { return AZ::Vector3(float(t.x) + c0 * u - s0 * v, float(t.y) + s0 * u + c0 * v, 0.0f); };
                        AZ::Vector3 e = how == 2 ? at(60.0f, 45.0f * side) : at(-90.0f, 40.0f * sv);
                        AZ::Vector3 l = how == 2 ? at(60.0f, 300.0f * side) : at(90.0f, 60.0f * sv);
                        float ze = z, zl = z;
                        AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(ze, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                            e.GetX(), e.GetY(), AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                        AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(zl, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                            l.GetX(), l.GetY(), AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                        e.SetZ(ze + 6.0f);
                        l.SetZ(zl + 4.0f);
                        m_camEye = e;
                        m_camAt = l;
                    }
                    AZ_Printf("IronHorizon", "ih_town %zu %s: %d people, %d jobs", i, t.name.c_str(), t.population, t.jobs);
                }
            }
            else if (name == "ih_road" && args.size() >= 4)
            {
                AZ_Printf("IronHorizon", "ih_road: road %d", m_towns->Road(f(0), f(1), f(2), f(3), args.size() > 4 ? 15.0f : 9.0f));
            }
            else if (name == "ih_zone" && args.size() >= 4)
            {
                const char z = args[3].empty() ? 'n' : char(std::toupper(args[3][0]));
                const Sim::Zone zone = z == 'R' ? Sim::Zone::Residential : z == 'C' ? Sim::Zone::Commercial : z == 'I' ? Sim::Zone::Industrial
                                     : z == 'O' ? Sim::Zone::Office : Sim::Zone::None;
                AZ_Printf("IronHorizon", "ih_zone: %d lots", m_towns->Zone(f(0), f(1), f(2), zone));
            }
            else if (name == "ih_bulldoze" && args.size() >= 3)
            {
                AZ_Printf("IronHorizon", "ih_bulldoze: %d cleared", m_towns->Bulldoze(f(0), f(1), f(2), args.size() > 3));
            }
            else if (name == "ih_grow")
            {
                m_towns->FastForward(AZ::GetClamp(int(value), 0, 20000));
                AZ_Printf("IronHorizon", "ih_grow: day %.0f", w.day);
            }
            else if (name == "ih_deliver" && args.size() >= 2)
            {
                const size_t i = size_t(AZ::GetClamp(int(value), 0, int(w.towns.size()) - 1));
                const int st = w.towns[i].station;
                double pay = 0;
                for (Sim::Cargo cg : {Sim::Cargo::Food, Sim::Cargo::Goods, Sim::Cargo::Fuel, Sim::Cargo::Lumber, Sim::Cargo::Concrete})
                    pay += Sim::Deliver(w, st, cg, f(1), w.towns[i].x + 16000.0, w.towns[i].y, 1.0);
                Sim::Stopped(w, st);
                AZ_Printf("IronHorizon", "ih_deliver: %s, paid $%.0f", w.towns[i].name.c_str(), pay);
            }
        }
        else if (name == "ih_watch")
        {
            m_watch = args.empty() ? -1 : AZ::GetClamp(int(value), -1, int(m_shuttles.size()) - 1);
            AZ_Printf("IronHorizon", "ih_watch: %s", m_watch >= 0 ? m_shuttles[m_watch]->name.c_str() : "your train");
        }
        else if (name == "ih_cam")
        {
            if (args.size() >= 6)
            {
                m_camEye = AZ::Vector3(float(std::atof(args[0].c_str())), float(std::atof(args[1].c_str())), float(std::atof(args[2].c_str())));
                m_camAt = AZ::Vector3(float(std::atof(args[3].c_str())), float(std::atof(args[4].c_str())), float(std::atof(args[5].c_str())));
                m_camFixed = true;
            }
            else
            {
                m_camFixed = false;
            }
            AZ_Printf("IronHorizon", "ih_cam: %s", m_camFixed ? "fixed" : "off");
        }
        else if (name == "ih_freeze")
        {
            m_freeze = value != 0;
            m_freezeSpin = args.size() > 1 ? float(std::atof(args[1].c_str())) : 0.0f;
            AZ_Printf("IronHorizon", "ih_freeze: %s, turning %.1f degrees a second", m_freeze ? "on" : "off", m_freezeSpin);
        }
        else if (name == "ih_rt")
        {
            const bool on = args.size() > 1 && std::atoi(args[1].c_str()) != 0;
            int n = 0;
            const auto set = [on, &n](AZ::Entity* e)
            {
                if (!e) return;
                AZ::Render::MeshComponentRequestBus::Event(e->GetId(), &AZ::Render::MeshComponentRequests::SetRayTracingEnabled, on);
                ++n;
            };
            const auto consist = [&set](AZStd::vector<CarView>& cars)
            {
                for (CarView& v : cars)
                {
                    for (Piece& p : v.body) set(p.entity);
                    for (Piece& p : v.front) set(p.entity);
                    for (Piece& p : v.rear) set(p.entity);
                    set(v.frontTruck.entity);
                    set(v.rearTruck.entity);
                }
            };
            if (!args.empty() && args[0] == "world")
            {
                for (AZ::Entity* e : m_world) set(e);
            }
            else
            {
                consist(m_cars);
                consist(m_aiCars);
                for (auto& cut : m_cuts) consist(cut->views);
            }
            AZ_Printf("IronHorizon", "ih_rt: %d %s meshes %s the ray-traced scene", n, args.empty() ? "train" : args[0].c_str(), on ? "in" : "out of");
        }
        else if (name == "ih_sound")
        {
            m_sound.SetVolume(float(AZ::GetClamp(value, 0.0, 1.0)));
            AZ_Printf("IronHorizon", "ih_sound: %.2f", AZ::GetClamp(value, 0.0, 1.0));
        }
        else if (name == "ih_tour")
        {
            m_tourSeconds = float(AZ::GetMax(0.0, value));
            m_tourLeft = 0;
            m_tourStep = 0;
            AZ_Printf("IronHorizon", "ih_tour: %s", m_tourSeconds > 0 ? AZStd::string::format("a new shot every %.0f s", m_tourSeconds).c_str() : "off");
        }
        else if (name == "ih_time")
        {
            if (!args.empty()) m_hours = AZ::GetClamp(value, 0.0, 24.0);
            m_hourRate = args.size() > 1 ? std::atof(args[1].c_str()) : 0.0;
            m_skyDirty = true;
            m_skyWait = 0;
            AZ_Printf("IronHorizon", "ih_time: %.2f h, sun %.1f degrees up, clock x%.4f", m_hours, Sky::SunElevation(m_hours), m_hourRate);
        }
        else if (name == "ih_haze")
        {
            Sky::TuneHaze(float(value), args.size() > 1 ? float(std::atof(args[1].c_str())) : 0.0f);
            m_skyDirty = true;
            m_skyWait = 0;
        }
        else if (name == "ih_gpu")
        {
            // the GPU's time pass by pass (Dec 4, the FPS hunt): timestamps on every pass for a while, then the list
            if (auto* passes = AZ::RPI::PassSystemInterface::Get())
            {
                passes->GetRootPass()->SetTimestampQueryEnabled(true);
                m_gpuFrames = AZ::GetMax(10, int(value > 0 ? value : 60));
                m_gpuSeen = -8;   // a few frames for the queries to come back
                m_gpuTotals.clear();
                AZ_Printf("IronHorizon", "ih_gpu: timing every pass over %d frames", m_gpuFrames);
            }
        }
        else if (name == "ih_spikes")
        {
            m_spikeMs = float(value);
            AZ_Printf("IronHorizon", "ih_spikes: %s", m_spikeMs > 0 ? AZStd::string::format("frames over %.0f ms", m_spikeMs).c_str() : "off");
        }
        else if (name == "ih_track")
        {
            // the track's kinds (Dec 4: "just as many types of track like trainz 22")
            const Sim::TrackNetwork::Place at = m_railway->HeadPlace(m_playerMove);
            if (args.empty())
            {
                const Sim::TrackSpec& here = at.siding >= 0 ? m_plan.SidingSpec(at.siding) : m_plan.MainAt(at.main);
                AZ_Printf("IronHorizon", "ih_track: here (mile %.2f%s): %s; limit %.0f mph", at.main / MetresPerMile, at.siding >= 0 ? ", siding" : "",
                          Sim::Describe(here).c_str(), SpeedLimitMph());
                for (const Sim::TrackPreset& p : Sim::TrackPresets())
                    AZ_Printf("IronHorizon", "  %-15s %s: %s", p.id, p.name, Sim::Describe(p.spec).c_str());
                return;
            }
            if (args[0] == "off" || args[0] == "on")
            {
                // a test (the FPS hunt): take the whole track up, or lay it again
                if (args[0] == "off")
                {
                    AZ_Printf("IronHorizon", "ih_track: %zu track meshes taken up", (m_trackRender ? m_trackRender->handles.size() + m_trackRender->on : 0) + m_trackQueue.size());
                    ClearTrack();
                }
                else
                {
                    LayLine();
                    AZ_Printf("IronHorizon", "ih_track: %zu track meshes laid", m_trackQueue.size());
                }
                return;
            }
            const Sim::TrackPreset* kind = Sim::FindPreset(args[0].c_str());
            if (!kind)
            {
                AZ_Printf("IronHorizon", "ih_track: no kind %s (ih_track lists them)", args[0].c_str());
                return;
            }
            if (args.size() >= 3)
            {
                const double from = std::atof(args[1].c_str()) * MetresPerMile, to = std::atof(args[2].c_str()) * MetresPerMile;
                m_plan.stretches.push_back({AZ::GetMin(from, to), AZ::GetMax(from, to), kind->spec});
            }
            else
            {
                m_plan.main = kind->spec;   // the yards stay yard track
            }
            m_zones = Sim::PostedSpeeds(m_track->Main(), m_plan, false);
            LayLine();
            AZ_Printf("IronHorizon", "ih_track: laid %s; %zu speed zones", kind->name, m_zones.size());
        }
        else if (name == "ih_leaves")
        {
            UpdateLeaves();
            if (!args.empty())
                for (size_t k = 0; k < m_leafFilm.size(); ++k) m_leafFilm[k] = AZ::GetClamp(float(value), 0.0f, 1.0f) * m_leafSource[k];
            size_t slick = 0;
            float worst = 0.0f;
            for (float f : m_leafFilm) { slick += f > 0.35f ? 1 : 0; worst = AZStd::max(worst, f); }
            AZ_Printf("IronHorizon", "ih_leaves: %.1f mi of slippery rail (film over 0.35), worst %.2f; leaf fall %s", slick * 50.0 / 1609.3, worst,
                std::exp(-std::pow((std::fmod(m_day, 365.0) - 288.0) / 14.0, 2.0)) > 0.1 ? "on" : "not now");
        }
        else if (name == "ih_ibl")
        {
            const auto at = [&](size_t i, float d) { return args.size() > i ? float(std::atof(args[i].c_str())) : d; };
            m_iblClear = at(1, m_iblClear);
            m_iblOvercast = at(2, m_iblOvercast);
            Sky::SetSkyImages(value != 0, m_iblClear, m_iblOvercast);
            m_skyDirty = true;
            AZ_Printf("IronHorizon", "ih_ibl: %s skies, clear %+.2f stops, overcast %+.2f", value != 0 ? "our" : "the photo's", m_iblClear, m_iblOvercast);
        }
        else if (name == "ih_skytune")
        {
            auto at = [&args](size_t i) { return args.size() > i ? float(std::atof(args[i].c_str())) : 0.0f; };
            Sky::Tune(at(0), at(1), at(2));
            m_skyDirty = true;
            m_skyWait = 0;
        }
        else if (name == "ih_portrait")
        {
            // The window can't be taller than the screen, so a 9:16 shot is filmed in a 16:9 window with the camera
            // rolled a quarter turn; the frames are turned upright afterwards. The camera's own field of view is
            // vertical, which on the turned frame is the shot's width, so it's set from the wanted vertical view.
            static float normalFov = 0;
            if (normalFov <= 0)
            {
                Camera::CameraRequestBus::EventResult(normalFov, m_camera, &Camera::CameraComponentRequests::GetFovDegrees);
            }
            m_portrait = value != 0;
            const float tall = args.size() > 1 ? float(std::atof(args[1].c_str())) : 70.0f;
            const float across = m_portrait
                ? AZ::RadToDeg(2.0f * std::atan(std::tan(AZ::DegToRad(tall) * 0.5f) * (1080.0f / 1920.0f)))
                : normalFov;
            Camera::CameraRequestBus::Event(m_camera, &Camera::CameraComponentRequests::SetFovDegrees, across);
            m_hud = !m_portrait && m_hud;
        }
        else if (name == "ih_content")
        {
            AZStd::string list;
            for (const AZStd::string& id : Content::List()) list += id + " ";
            AZ_Printf("IronHorizon", "imported vehicles: %s", list.c_str());
        }
        else if (name == "ih_snowdepth")
        {
            // ih_snowdepth <inches>: lay that much snow at once (to look at it without waiting for it to fall)
            m_sky.SetSnowDepth(float(value) / 39.37f);
            AZ_Printf("IronHorizon", "ih_snowdepth: %.1f in", value);
        }
        else if (name == "ih_graphics")
        {
            const double miles = m_track ? m_track->Length() / MetresPerMile : 0.0;
            if (!args.empty() && args[0] != "set")
            {
                for (int p = 0; p < 4; ++p)
                {
                    static const char* names[] = {"low", "medium", "high", "ultra"};
                    if (args[0] == names[p]) m_graphics = GraphicsSettings::Make(p, miles, m_graphics.fitRoute);
                }
            }
            else if (args.size() > 2)
            {
                m_graphics.Set(args[1], args[2]);
            }
            if (!args.empty())
            {
                ApplyGraphics();
                m_graphics.Save("@user@/IronHorizon/graphics.cfg");
            }
            AZ_Printf("IronHorizon", "ih_graphics: %s", m_graphics.Describe().c_str());
        }
        else if (name == "ih_flood")
        {
            m_sky.SetFlood(float(value) / 3.281f);
            AZ_Printf("IronHorizon", "ih_flood: %s", m_sky.Describe().c_str());
        }
        else if (name == "ih_ponds")
        {
            // ih_ponds [share 0-1]: fill every hollow to that share of brim-full at once (to look without waiting)
            if (m_forest)
            {
                if (!args.empty()) m_forest->Ponds().FillAll(value);
                const Sim::Ponds& p = m_forest->Ponds();
                AZ_Printf("IronHorizon", "ih_ponds: %d hollows, %d holding water, %d brim-full", p.Count(), p.Wet(), p.Full());
            }
        }
        else if (name == "ih_lake")
        {
            m_sky.SetLake(float(value) / 3.281f);
            AZ_Printf("IronHorizon", "ih_lake: %s", m_sky.Describe().c_str());
        }
        else if (name == "ih_lakeice")
        {
            m_sky.SetLakeIce(float(value) / 39.37f);
            AZ_Printf("IronHorizon", "ih_lakeice: %s", m_sky.Describe().c_str());
        }
        else if (name == "ih_lakedraw")
        {
            m_sky.SetLakeDraw(float(value) * 0.04381f);   // million US gallons a day to m^3/s
            AZ_Printf("IronHorizon", "ih_lakedraw: %.1f million gallons a day; %s", value, m_sky.Describe().c_str());
        }
        else if (name == "ih_spray")
        {
            m_sprayTest = args.empty() ? 10.0f : float(std::atof(args[0].c_str()));
            m_sprayTestDepth = (args.size() > 1 ? float(std::atof(args[1].c_str())) : 2.0f) * 0.0254f;
            m_sprayTestClear = args.size() > 2 && args[2] == "clear";
            AZ_Printf("IronHorizon", "ih_spray: %.0f s as if wading %.1f in over the rail; %zu drops in the air", m_sprayTest, m_sprayTestDepth / 0.0254f, m_spray.Count());
        }
        else if (name == "ih_weather")
        {
            // ih_weather <sunny|cloudy|fog|rain|storm|snow|auto> [minutes between changes, for auto]
            Weather::Kind kind;
            if (!args.empty() && args[0] == "auto")
            {
                m_sky.SetAuto(args.size() > 1 ? float(std::atof(args[1].c_str())) : 6.0f);
            }
            else if (!args.empty() && Weather::Parse(args[0], kind))
            {
                m_sky.SetAuto(0.0f);
                m_sky.Set(kind);
            }
            AZ_Printf("IronHorizon", "ih_weather: %s", m_sky.Describe().c_str());
        }
        else if (name == "ih_engines")
        {
            // ih_engines <1-4>: how many diesels head the train (all on the one throttle); rebuilt standing where it is
            m_engines = AZ::GetClamp(int(value), 1, 4);
            m_easySpeed = 0;
            m_train->SetSpeed(0);
            m_easy = Sim::EasyDriver();
            BuildTrain(m_train->HeadPosition());
            if (m_railway && m_playerMove >= 0) m_railway->SetTrain(m_playerMove, m_train.get());
        }
        else if (name == "ih_engine")
        {
            // ih_engine diesel | steam | <imported vehicle id> (ih_content lists them)
            const AZStd::string what = args.empty() ? AZStd::string("diesel") : args[0];
            const Power want = what == "steam" ? Power::Steam : (what == "diesel" ? Power::Diesel : Power::Content);
            if (want != m_power || (want == Power::Content && what != m_contentId))
            {
                // engines change standing still: stop where it is (a heavy train on a grade never quite stands by itself)
                m_easySpeed = 0;
                m_train->SetSpeed(0);
                m_easy = Sim::EasyDriver();
                m_power = want;
                if (want == Power::Content) m_contentId = what;
                BuildTrain(m_train->HeadPosition());
                if (m_railway && m_playerMove >= 0) m_railway->SetTrain(m_playerMove, m_train.get());
            }
        }
        {
            const auto& cars = m_train->Cars();
            const auto& last = cars.back();
            AZ_Printf("IronHorizon", "%s: train at %.3f miles, %.1f mph, %s; brake %.2f, last car pipe %.0f psi, reservoir %.0f, cylinder %.0f",
                name.c_str(), m_train->HeadPosition() / MetresPerMile, std::fabs(m_train->Speed()) * Mph,
                m_easyMode ? "easy" : "full sim", m_drive.trainBrake, last.brakePipe, last.reservoir, last.cylinder);
        }
    }

    void TestLineComponent::Activate()
    {
        LineCommands::s_running = this;
        m_bridge.Start();
        Content::StartDropIn();
        m_track = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings(), Sim::TestLineSpurs());
        m_plan = Sim::TestLinePlan(m_track->Main().Length(), Sim::TestLineSidings());
        m_zones = Sim::PostedSpeeds(m_track->Main(), m_plan, false);
        BuildWorld();
        BuildSignals();
        BuildTrain(m_startAt);
        const bool fromRoundhouse = SetUpStart();
        BuildAiTrain(m_track->Siding(0).to + m_aiStartBelowTop);
        BuildShuttles();
        m_playerMove = m_railway->Add(m_train.get(), m_track.get(), false);
        for (auto& cut : m_cuts)
            if (cut->move < 0) cut->move = m_railway->Add(cut->train.get(), cut->route.get(), false);
        if (fromRoundhouse)
        {
            // Dec 5, the owner: "the engines pulling out of the round house and connecting then going to get the cars"
            Work out;
            out.kind = 1;
            out.text = "Back your engines out of the roundhouse onto the main (Reverse)";
            m_work.push_back(out);
            Work up;
            up.kind = 2;
            up.text = "Run east past Lakeport yard track 1, line it (T), back in and couple to your train";
            m_work.push_back(up);
        }
        {
            // then: leave the last four hoppers in the summit siding
            Work job;
            AZStd::vector<int> ids;
            for (const auto& car : m_train->Cars()) ids.push_back(car.id);
            if (fromRoundhouse && !m_cuts.empty())
            {
                ids.clear();
                for (const auto& car : m_cuts.front()->train->Cars()) ids.push_back(car.id);
            }
            for (size_t i = ids.size() >= 4 ? ids.size() - 4 : 0; i < ids.size(); ++i) job.cars.push_back(ids[i]);
            job.text = "Set out your last 4 cars in the summit siding";
            job.siding = 0;
            job.from = m_track->Siding(0).from;
            job.to = m_track->Siding(0).to;
            m_work.push_back(job);
        }
        m_aiMove = m_railway->Add(m_ai.get(), m_aiRoute.get(), true);
        m_controls.reverser = Sim::Reverser::Neutral;
        // Real distances: the mountains across the valley are miles away, so the camera sees that far.
        Camera::CameraRequestBus::Event(m_camera, &Camera::CameraComponentRequests::SetFarClipDistance, 30000.0f);
        Camera::CameraRequestBus::Event(m_camera, &Camera::CameraComponentRequests::SetNearClipDistance, 0.15f);
        AZ::TickBus::Handler::BusConnect();
        AzFramework::InputChannelEventListener::Connect();
        AZ_Printf("IronHorizon", "Test line: %.1f miles, %zu world pieces, %zu cars", m_track->Length() / MetresPerMile, m_world.size(),
            m_cars.size());
    }

    TestLineComponent::TestLineComponent() = default;
    TestLineComponent::~TestLineComponent() = default;

    void TestLineComponent::Deactivate()
    {
        if (LineCommands::s_running == this) LineCommands::s_running = nullptr;
        AzFramework::InputChannelEventListener::Disconnect();
        AZ::TickBus::Handler::BusDisconnect();
        m_sound.Stop();
        auto destroy = [](AZ::Entity* e)
        {
            if (e)
            {
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, e->GetId());
            }
        };
        for (AZ::Entity* e : m_world) destroy(e);
        m_world.clear();
        ClearTrack();
        for (AZ::Entity* e : m_speedBoards) destroy(e);
        m_speedBoards.clear();
        m_lake = nullptr;
        m_weather.waterOverRail = nullptr;   // it looks into the forest's water
        m_forest.reset();
        for (SignalView& view : m_signalViews)
            for (AZ::Entity* lamp : view.lamps) destroy(lamp);
        m_signalViews.clear();
        DestroyConsist(m_aiCars);
        for (auto& sh : m_shuttles) DestroyConsist(sh->views);
        m_shuttles.clear();
        for (auto& cut : m_cuts) DestroyConsist(cut->views);
        m_cuts.clear();
        m_railway.reset();
        m_ai.reset();
        m_aiTrack.reset();
        m_aiRoute.reset();
        m_geometry.reset();
        ClearTrain();
        m_track.reset();
    }

    void TestLineComponent::BuildWorld()
    {
        // The mountain. The level's terrain (the engine's Terrain gem, Tools/make_terrain_level.py) is the ground now;
        // the old ground meshes (tiles, snow where it's gentle, rock where it's steep) come back with
        // /IronHorizon/World/MeshGround true, to compare or if the terrain ever fails to show.
        bool meshGround = false;
        if (auto* registry = AZ::SettingsRegistry::Get())
        {
            registry->Get(meshGround, "/IronHorizon/World/MeshGround");
        }
        for (const World::Tile& tile : World::Tiles)
        {
            if (!meshGround) break;
            const AZStd::string base = AZStd::string::format("assets/models/terrain/%s", tile.name);
            if (tile.snow)
            {
                const AZStd::string lower = AZStd::string::format("%s_snow/%s_snow.fbx.azmodel", base.c_str(), tile.name);
                m_world.push_back(Spawn(tile.name, lower.c_str(), "assets/materials/terrainsnow.azmaterial"));
            }
            if (tile.rock)
            {
                const AZStd::string lower = AZStd::string::format("%s_rock/%s_rock.fbx.azmodel", base.c_str(), tile.name);
                m_world.push_back(Spawn(tile.name, lower.c_str(), "assets/materials/terrainrock.azmaterial"));
            }
        }
        // Tunnels: the lining and a headwall at each mouth.
        for (int n = 1; n <= World::TunnelCount; ++n)
        {
            m_world.push_back(Spawn("Tunnel", AZStd::string::format("assets/models/tunnels/tunnel%d_lining/tunnel%d_lining.fbx.azmodel", n, n).c_str(),
                "assets/materials/tunnellining.azmaterial"));
            for (const char end : {'a', 'b'})
            {
                m_world.push_back(Spawn("Portal",
                    AZStd::string::format("assets/models/tunnels/tunnel%d_portal%c/tunnel%d_portal%c.fbx.azmodel", n, end, n, end).c_str(),
                    "assets/materials/tunnelportal.azmaterial"));
            }
        }
        // The fine ground round each tunnel mouth: the rock cut ending in a sheer face over the headwall (the terrain
        // leaves a hole there for it).
        for (const World::Tile& mouth : World::Mouths)
        {
            const AZStd::string base = AZStd::string::format("assets/models/tunnels/%s", mouth.name);
            if (mouth.snow)
            {
                m_world.push_back(Spawn(mouth.name, AZStd::string::format("%s_snow/%s_snow.fbx.azmodel", base.c_str(), mouth.name).c_str(),
                    "assets/materials/terrainsnow.azmaterial"));
            }
            if (mouth.rock)
            {
                m_world.push_back(Spawn(mouth.name, AZStd::string::format("%s_rock/%s_rock.fbx.azmodel", base.c_str(), mouth.name).c_str(),
                    "assets/materials/terrainrock.azmaterial"));
            }
        }
        // The lake beside the line's first three kilometres (Tools/make_world.py lake).
        m_lake = Spawn("Lake", "assets/models/water/lake/lake.fbx.azmodel", "assets/materials/lakewater.azmaterial");
        m_world.push_back(m_lake);
        // The forests (Tools/make_forest.py), streamed round the camera.
        if (AZ::RPI::Scene* scene = AZ::RPI::Scene::GetSceneForEntityId(GetEntityId()))
        {
            // smooth edges with TAA: leaves, grass blades, rails and wires shimmer and stair-step without it
            // (the pipeline's default, MSAA, can't smooth the cut-out edges of leaves and grass)
            if (auto pipeline = scene->GetDefaultRenderPipeline())
            {
                pipeline->SetActiveAAMethod("TAA");
            }
            // and no MSAA under it (Dec 4: the pipeline asset's 2x MSAA stayed on beneath TAA, doubling the depth
            // and lighting work at 1440p for no gain)
            if (auto* rpi = AZ::RPI::RPISystemInterface::Get())
            {
                AZ::RHI::MultisampleState single;
                single.m_samples = 1;
                rpi->SetApplicationMultisampleState(single);
            }
            if (auto* meshes = scene->GetFeatureProcessor<AZ::Render::MeshFeatureProcessorInterface>())
            {
                // tens of thousands of the same few trees: drawn instanced, as many as share a model in one go
                if (auto* console = AZ::Interface<AZ::IConsole>::Get())
                {
                    console->PerformCommand("r_meshInstancingEnabled true");
                }
                m_weather.waterOverRail = nullptr;
                m_forest = AZStd::make_unique<Forest>(meshes);
                m_forest->SetDecals(scene->GetFeatureProcessor<AZ::Render::DecalFeatureProcessorInterface>());
                const bool near = m_forest->Load("@projectroot@/Assets/World/forest.bin");
                const bool far = m_forest->LoadFar("@projectroot@/Assets/World/far_forest.bin");
                m_forest->LoadGrass("@projectroot@/Assets/World/grass.bin");
                m_forest->LoadPonds("@projectroot@/Assets/World/ponds.bin");
                m_forest->LoadTrackWater("@projectroot@/Assets/World/track_water.bin");
                m_forest->LoadImpostors("@projectroot@/Assets/World/impostors.json");
                // no trees standing in the lake: its water covers the low ground a little past its shore (Tools/make_world.py:
                // LAKE_CENTRE, LAKE_AXES, LAKE_LEVEL), and trees grew there in the forest's making
                // the whole square the lake's mesh can cover (make_world.py lake_water: 1.35 x the long axis each way, plus a cell)
                m_forest->AddLowClearing(-6100.0f - 1920.0f, 6330.0f - 1920.0f, -6100.0f + 1920.0f, 6330.0f + 1920.0f, -2.5f + 0.8f);
                for (const IndustrySite& site : m_industries)   // the industries' sites, cleared of trees
                    for (const AZ::Vector3& c : site.clear) if (c.GetZ() > 0) m_forest->AddClearing(c.GetX(), c.GetY(), c.GetZ());
                {
                    // the right-of-way along every track: mown short, the shoulder worn
                    AZStd::vector<AZ::Vector3> line;
                    const auto add = [&line](const Sim::TrackSpline& t)
                    {
                        for (double d = 0; d <= t.Length(); d += 3.0) line.push_back(V(t.At(d).position));
                    };
                    add(m_track->Main());
                    for (int i = 0; i < m_track->SidingCount(); ++i) add(m_track->SidingTrack(i));
                    for (int i = 0; i < m_track->SpurCount(); ++i) add(m_track->SpurTrack(i));
                    for (const TransitLine& tr : m_transit) add(*tr.track);
                    m_forest->AddLine(line);
                }
                if (!near && !far)
                {
                    m_weather.waterOverRail = nullptr;   // it looks into the forest's water
                    m_forest.reset();
                }
            }
        }
        // The track: the main line stretch by stretch, then each siding beside it, each of its own kind (m_plan).
        LayLine();
    }

    void TestLineComponent::LayTrack(const Sim::TrackSpline& track, double from, double to, const Sim::TrackSpec& spec,
                                     [[maybe_unused]] AZStd::vector<AZ::Entity*>& out, int bed)
    {
        // Panels laid end to end, each following the curve and the banking at its start: long panels where the line is
        // nearly straight, short ones on the curves so the rails never stray from the curve. Each panel is its kind's
        // parts (Tools/make_track_kinds.py): the rails (weight, welded or jointed, gauge), the ties and what holds the
        // rails to them, and the ballast, lowered under the rail by its height so any rail sits on any ties. Jointed
        // track comes in 39 ft rails so its joint bars fall where real ones do.
        const bool jointed = spec.joints == Sim::RailJoints::Jointed;
        const double lengths[2] = {jointed ? 39.0 * 0.3048 : 10.0, jointed ? 3 * 39.0 * 0.3048 : 30.0};
        const char joints = jointed ? 'j' : 'w';
        int lb = Sim::RailFor(spec.railLb).lb;
        const char* gauge = "";
        if (spec.gauge == Sim::GaugeKind::Narrow3ft) { gauge = "n"; lb = lb <= 65 ? 60 : 70; }
        else if (spec.gauge == Sim::GaugeKind::Dual) { gauge = "d"; lb = 90; }
        const double railHeight = Sim::RailFor(lb).height * 0.0254;
        const char* tie = spec.gauge == Sim::GaugeKind::Narrow3ft ? "narrowwood"
                        : spec.ties == Sim::TieKind::Concrete ? "concrete" : spec.ties == Sim::TieKind::Steel ? "steel" : "wood";
        const char* tieMaterial = spec.ties == Sim::TieKind::Concrete ? "assets/materials/tieconcrete.azmaterial"
                                : spec.ties == Sim::TieKind::Steel ? "assets/materials/tiesteel.azmaterial"
                                : spec.weatheredTies ? "assets/materials/tiewoodold.azmaterial" : "assets/materials/tiewood.azmaterial";
        static const char* ballastNames[] = {"granite", "traprock", "slag", "cinders", "dirt", "paved"};
        const bool paved = spec.ballast == Sim::BallastKind::Paved;
        const AZStd::string ballastMaterial = AZStd::string::format("assets/materials/ballast%s.azmaterial", ballastNames[int(spec.ballast)]);
        // rail that sees few trains rusts on top: yards, spurs and branches in poor shape
        const bool quiet = (spec.use == Sim::TrackUse::Yard || spec.use == Sim::TrackUse::Industry || spec.use == Sim::TrackUse::Branch) &&
                           spec.condition < 0.6;
        const char* railMaterial = quiet ? "assets/materials/trackrailsrusty.azmaterial" : "assets/materials/trackrails.azmaterial";

        auto onTrack = [&track](double distance)
        {
            const Sim::TrackPoint p = track.At(distance);
            const AZ::Vector3 forward = V(p.forward);
            const AZ::Vector3 side = AZ::Vector3::CreateAxisZ().Cross(forward).GetNormalized();
            const AZ::Vector3 up = AZ::Vector3::CreateAxisZ() * float(std::cos(p.bank)) + side * float(std::sin(p.bank));
            return AZ::Transform::CreateFromQuaternionAndTranslation(Frame(forward, up), V(p.position));
        };
        double s = from;
        int count = 0;
        while (s < to - 1.0)
        {
            const Sim::TrackPoint here = track.At(s);
            const Sim::TrackPoint ahead = track.At(s + lengths[1]);
            const bool straight = (here.radius == 0 || here.radius > 2500) && (ahead.radius == 0 || ahead.radius > 2500) && s + lengths[1] <= to;
            // the last panel of a run is squeezed to end exactly where the run does (a turnout's switch ties take over)
            double length = lengths[straight ? 1 : 0];
            const float stretch = s + length > to ? float((to - s) / length) : 1.0f;
            if (stretch < 1.0f) length = to - s;
            const char size = straight ? 'l' : 's';
            const Sim::Vec3 a = here.position, b = track.At(s + length).position;
            AZ::Transform tm = onTrack(s);
            tm.SetRotation(Frame(V(b - a), tm.GetBasisZ()));
            AZ::Transform low = tm;
            low.SetTranslation(tm.GetTranslation() - tm.GetBasisZ() * float(railHeight));
            auto model = [](const AZStd::string& name) { return AZStd::string::format("assets/models/trackkinds/%s/%s.fbx.azmodel", name.c_str(), name.c_str()); };
            struct Part { AZStd::string model, material; bool lowered; };
            AZStd::vector<Part> parts;
            parts.push_back({model(AZStd::string::format("rails%s%d%c%c", gauge, lb, joints, size)), railMaterial, false});
            if (paved)
            {
                parts.push_back({model(AZStd::string::format("paved%c%c", joints, size)), ballastMaterial, false});
            }
            else
            {
                if (bed == 1)
                {
                    parts.push_back({model(AZStd::string::format("ties%s%c%c", tie, joints, size)), tieMaterial, true});
                    parts.push_back({model(AZStd::string::format("fast%s%c%c", tie, joints, size)), "assets/materials/trackfastenings.azmaterial", true});
                }
                if (bed != 2)
                    parts.push_back({model(AZStd::string::format("ballast%s%c%c", *gauge == 'n' ? "narrow" : "std", joints, size)), ballastMaterial, true});
            }
            for (const Part& part : parts)
            {
                m_trackQueue.push_back({part.model, part.material, part.lowered ? low : tm, AZ::Vector3(stretch, 1.0f, 1.0f)});
            }
            s += length;
            ++count;
        }
        AZ_Printf("IronHorizon", "Track: %d panels of %s", count, Sim::Describe(spec).c_str());
    }

    void TestLineComponent::LayLine()
    {
        ClearTrack();
        // the main line in runs of one kind (where the plan's stretches change), then the sidings; where a turnout's own
        // switch ties are (from the points to where the two tracks part) the runs have no ties of their own
        const Sim::TrackSpline& main = m_track->Main();
        AZStd::vector<double> cuts = {0.0, main.Length()};
        for (const Sim::TrackStretch& st : m_plan.stretches)
            for (double c : {st.from, st.to})
                if (c > 0.0 && c < main.Length()) cuts.push_back(c);
        AZStd::vector<AZStd::pair<double, double>> zones;
        auto tieEnd = [](int number)
        {
            // where the diverging track's centre is 2.7 m out (the two tracks' own ties stop overlapping), as make_turnouts.py
            double lo = 0.0, hi = 200.0;
            for (int k = 0; k < 50; ++k) { const double m = 0.5 * (lo + hi); (Sim::DivergeOffsetM(number, 4.27, m) < 2.7 ? lo : hi) = m; }
            return hi;
        };
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            const Sim::SidingSpec& sp = m_track->Siding(i);
            const double e = tieEnd(sp.number);
            zones.push_back({sp.from - 1.2, sp.from + e});
            zones.push_back({sp.to - e, sp.to + 1.2});
        }
        for (int i = 0; i < m_track->SpurCount(); ++i)
        {
            const Sim::SpurSpec& sp = m_track->Spur(i);
            if (sp.parent < 0) zones.push_back({sp.from - 1.2, sp.from + tieEnd(sp.number)});   // a branch's own turnouts are on the branch
        }
        AZStd::vector<AZStd::pair<double, double>> decks;   // bridges: the rails on the bridge's own deck
        for (int b = 0; b < Sim::BridgeData::BridgeCount; ++b)
            decks.push_back({Sim::BridgeData::Bridges[b].from, Sim::BridgeData::Bridges[b].to});
        for (const auto& [a, b] : zones)
            for (double c : {a, b})
                if (c > 0.0 && c < main.Length()) cuts.push_back(c);
        for (const auto& [a, b] : decks)
            for (double c : {a, b})
                if (c > 0.0 && c < main.Length()) cuts.push_back(c);
        AZStd::sort(cuts.begin(), cuts.end());
        for (size_t i = 0; i + 1 < cuts.size(); ++i)
        {
            if (cuts[i + 1] - cuts[i] < 0.5) continue;
            const double mid = 0.5 * (cuts[i] + cuts[i + 1]);
            bool inZone = false, onDeck = false;
            for (const auto& [a, b] : zones) inZone = inZone || (mid > a && mid < b);
            for (const auto& [a, b] : decks) onDeck = onDeck || (mid > a && mid < b);
            LayTrack(main, cuts[i], cuts[i + 1], m_plan.MainAt(mid), m_trackPieces, onDeck ? 2 : (inZone ? 0 : 1));
        }
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            const Sim::TrackSpline& t = m_track->SidingTrack(i);
            const double e = AZ::GetMin(tieEnd(m_track->Siding(i).number), t.Length() * 0.4);
            LayTrack(t, 0, e, m_plan.SidingSpec(i), m_trackPieces, false);
            LayTrack(t, e, t.Length() - e, m_plan.SidingSpec(i), m_trackPieces, true);
            LayTrack(t, t.Length() - e, t.Length(), m_plan.SidingSpec(i), m_trackPieces, false);
        }
        // Every spur (Dec 5, the whole network: Tools/make_network.py): no ties of its own over its turnout's long
        // switch ties, nor over the turnouts of the tracks that leave it (a yard's ladder, a branch's spurs), rails only
        // on its bridges' open decks, and laid as what it is (a branch line, yard, industry or team track)
        const auto lineOf = [&](const Sim::TrackSpline& t, double ownTies, const AZStd::vector<AZStd::pair<double, double>>& turnouts,
                                const std::vector<std::pair<double, double>>& bridges, const Sim::TrackSpec& spec, double end = -1.0)
        {
            const double len = end > 0.0 ? AZ::GetMin(end, t.Length()) : t.Length();   // a connection: its own rails only
            AZStd::vector<double> at = {0.0, len};
            AZStd::vector<AZStd::pair<double, double>> bare = turnouts;
            if (ownTies > 0) bare.push_back({0.0, ownTies});
            for (const auto& [a, b] : bare) { at.push_back(a); at.push_back(b); }
            for (const auto& [a, b] : bridges) { at.push_back(a); at.push_back(b); }
            AZStd::sort(at.begin(), at.end());
            for (size_t k = 0; k + 1 < at.size(); ++k)
            {
                const double a = AZ::GetClamp(at[k], 0.0, len), b = AZ::GetClamp(at[k + 1], 0.0, len);
                if (b - a < 0.5) continue;
                const double mid = 0.5 * (a + b);
                bool tieless = false, deck = false;
                for (const auto& [x, y] : bare) tieless = tieless || (mid > x && mid < y);
                for (const auto& [x, y] : bridges) deck = deck || (mid > x && mid < y);
                LayTrack(t, a, b, spec, m_trackPieces, deck ? 2 : (tieless ? 0 : 1));
            }
        };
        // the city transit lines' tracks first (the connections join them: ConnectionJoin)
        m_transit.clear();
        for (const Sim::TransitSpec& tr : Sim::TestLineTransit())
            m_transit.push_back({tr, AZStd::make_shared<Sim::TrackSpline>(tr.points, 1.0)});
        static const char* spurKinds[] = {"branch", "yard", "industry", "industry"};
        for (int i = 0; i < m_track->SpurCount(); ++i)
        {
            const TerminalSite* site = nullptr;
            for (const TerminalSite& ts : s_terminals)
                if (AZStd::string(m_track->Spur(i).name) == ts.lead) site = &ts;
            if (site)
            {
                // an engine terminal's lead (Dec 5): laid to the turntable pit's coping; across the table it's the
                // bridge's own rails and in the stall beyond the stall's paved track (LayTerminal)
                const Sim::TrackSpline& t = m_track->SpurTrack(i);
                const AZ::Vector3 table(site->x, site->y, 0.0f);
                double pit = t.Length();
                for (double d = 0.0; d < t.Length(); d += 0.5)
                {
                    AZ::Vector3 q = V(t.At(d).position) - table;
                    q.SetZ(0);
                    if (q.GetLength() < 18.29f + 0.1f) { pit = d; break; }
                }
                const Sim::TrackPreset* preset = Sim::FindPreset("yard");
                const double ties = AZ::GetMin(tieEnd(m_track->Spur(i).number), pit * 0.4);
                LayTrack(t, 0.0, ties, preset ? preset->spec : m_plan.main, m_trackPieces, 0);
                LayTrack(t, ties, pit, preset ? preset->spec : m_plan.main, m_trackPieces, 1);
                continue;
            }
            const Sim::TrackSpline& t = m_track->SpurTrack(i);
            const Sim::SpurSpec& sp = m_track->Spur(i);
            const Sim::TrackPreset* preset = Sim::FindPreset(spurKinds[AZ::GetClamp(sp.kind, 0, 3)]);
            const Sim::TrackSpec& spec = preset ? preset->spec : m_plan.main;
            AZStd::vector<AZStd::pair<double, double>> turnouts;
            for (int c = 0; c < m_track->SpurCount(); ++c)
                if (m_track->Spur(c).parent == i)
                    turnouts.push_back({m_track->Spur(c).from - 1.2, m_track->Spur(c).from + tieEnd(m_track->Spur(c).number)});
            // a connection to a city line: its own rails up to the turnout on the city line, where it joins that line's
            // own track (LayTurnouts), the tie-less span over that turnout's ties left out
            int joinLine = -1;
            double joinAt = 0.0;
            bool endOn = false;
            const bool joins = sp.railsTo > 0.0 && ConnectionJoin(i, joinLine, joinAt, endOn);
            const double own = joins ? (endOn ? sp.railsTo : sp.railsTo - 30.0) : -1.0;
            lineOf(t, AZ::GetMin(tieEnd(sp.number), t.Length() * 0.4), turnouts, sp.bridges, spec, own);
        }
        // the city transit lines (laid and graded now; their electric trains later): third-rail metro, electrified
        // commuter lines, streetcars in the street
        static const char* transitKinds[] = {"third-rail", "electric-main", "street"};
        for (const TransitLine& tr : m_transit)
        {
            const Sim::TrackPreset* preset = Sim::FindPreset(transitKinds[AZ::GetClamp(tr.spec.kind, 0, 2)]);
            lineOf(*tr.track, 0.0, {}, tr.spec.bridges, preset ? preset->spec : m_plan.main);
        }
        LayTurnouts();
        LayBridges();
        LayTerminal();
        LayStations();
        LayCrossings();
        LayLineside();
        if (m_geometry) PostSpeedBoards();
    }

    void TestLineComponent::LayStations()
    {
        // Every station (Tools/make_stations.py, from the map plan; Dec 5, the owner: "stations, platforms and town
        // buildings"): high platforms with shelters on the city lines, low ones with a small shelter at streetcar
        // stops, a combination depot behind a low platform in each town and at Redrock Union Station.
        namespace SD = Sim::StationData;
        auto model = [](const char* name)
        {
            AZStd::string l(name);
            AZStd::to_lower(l.begin(), l.end());
            return AZStd::string::format("assets/models/stations/%s/%s.fbx.azmodel", l.c_str(), l.c_str());
        };
        auto mat = [](const char* name)
        {
            AZStd::string l(name);
            AZStd::to_lower(l.begin(), l.end());
            return AZStd::string::format("assets/materials/%s.azmaterial", l.c_str());
        };
        // the station frame at s along a line: x along it (back: the other way), y to the left, z up from the rail top
        auto frameOn = [](const Sim::TrackSpline& line, double s, bool back)
        {
            const Sim::TrackPoint p = line.At(AZ::GetClamp(s, 0.0, line.Length()));
            AZ::Vector3 f = V(p.forward);
            f.SetZ(0.0f);
            f.Normalize();
            if (back) f = -f;
            return AZ::Transform::CreateFromQuaternionAndTranslation(Frame(f, AZ::Vector3::CreateAxisZ()), V(p.position));
        };
        static const char* const houseParts[] = {"Stone", "StoneTrim", "Trim", "Brick", "Plaster", "WindowPaint", "GlassClear", "Wood",
                                                 "Iron", "FloorWood", "Ceiling", "Light", "Slate", "Marble"};
        for (int i = 0; i < SD::Count; ++i)
        {
            const SD::Station& st = SD::Stations[i];
            const Sim::TrackSpline* line = st.line < 0 ? &m_track->Main()
                                         : (st.line < int(m_transit.size()) ? m_transit[st.line].track.get() : nullptr);
            if (!line) continue;
            const double L = line->Length();
            auto wrap = [&](double s) { return line->Closed() ? std::fmod(s + L, L) : s; };
            // on the right going along: the frame turned round (its left is then the track's right), laid from the far end
            const bool back = st.side < 0;
            const bool street = st.kind == 2;
            const bool high = !street && st.line >= 0;      // the city lines' platforms are high, the main's towns low
            const bool union_ = st.building && (st.kind == 3 || AZStd::string(st.name).find("Union Station") != AZStd::string::npos);
            const bool big = union_ && st.building == 1;
            const float halfBuilding = st.building ? (big ? 24.0f : 13.0f) + 1.0f : 0.0f;
            const int pieces = AZStd::max(street ? 1 : 2, int(std::round(st.length / 10.0)));
            const double first = st.along - pieces * 5.0;
            for (int k = 0; k < pieces; ++k)
            {
                const double s = back ? first + (k + 1) * 10.0 : first + k * 10.0;
                const AZ::Transform tm = frameOn(*line, wrap(s), back);
                if (high)
                {
                    m_trackQueue.push_back({model("PlatformSlab"), mat("PlatformConcrete"), tm});
                    m_trackQueue.push_back({model("PlatformFace"), mat("PlatformFace"), tm});
                    m_trackQueue.push_back({model("PlatformEdge"), mat("PlatformYellow"), tm});
                    m_trackQueue.push_back({model("PlatformCoping"), mat("PlatformCoping"), tm});
                    // the canopy, except where the building's own awning covers the platform
                    const double mid = first + k * 10.0 + 5.0 - st.along;
                    if (std::fabs(mid) > halfBuilding)
                    {
                        m_trackQueue.push_back({model("ShelterFrame"), mat("ShelterSteel"), tm});
                        m_trackQueue.push_back({model("ShelterWood"), mat("StationWood"), tm});
                        m_trackQueue.push_back({model("ShelterRoof"), mat("ShelterRoof"), tm});
                        m_trackQueue.push_back({model("ShelterLight"), mat("StationLight"), tm});
                    }
                }
                else
                {
                    m_trackQueue.push_back({model("LowSlab"), mat("PlatformPavers"), tm});
                    m_trackQueue.push_back({model("LowCurb"), mat("PlatformCoping"), tm});
                    m_trackQueue.push_back({model("LowEdge"), mat("PlatformYellow"), tm});
                }
            }
            const AZ::Transform mid = frameOn(*line, wrap(st.along), back);
            const AZStd::string board = AZStd::string::format("StationName_%s", st.board);
            if (street)
            {
                const AZ::Transform at = mid * AZ::Transform::CreateTranslation(AZ::Vector3(-4.0f, 0.0f, 0.0f));
                m_trackQueue.push_back({model("StopShelter"), mat("ShelterSteel"), at});
                m_trackQueue.push_back({model("StopShelterGlass"), mat("StationGlass"), at});
                const AZ::Transform sign = mid * AZ::Transform::CreateTranslation(AZ::Vector3(3.1f, 0.0f, 0.0f));
                m_trackQueue.push_back({model("NameBoardStop"), mat(board.c_str()), sign});
                m_trackQueue.push_back({model("NameBoardStopBack"), mat("ShelterSteel"), sign});
                continue;
            }
            if (st.building)
            {
                // the station building (Tools/make_station_buildings.py): a two-story house, or the union station
                const AZStd::string base = AZStd::string::format("%s%s", big ? "UnionStation" : "StationHouse", high ? "High" : "");
                for (const char* part : houseParts)
                {
                    if (!big && AZStd::string(part) == "Marble") continue;
                    const AZStd::string m = AZStd::string::format("Station%s", part);
                    m_trackQueue.push_back({model((base + part).c_str()), mat(m.c_str()), mid});
                }
                // its name board on the awning's fascia, facing the track
                const float floor = high ? 1.22f : 0.25f;
                const AZ::Transform sign = mid * AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, 0.0f, floor + 3.0f));
                m_trackQueue.push_back({model("NameBoardHouse"), mat(board.c_str()), sign});
                m_trackQueue.push_back({model("NameBoardHouseBack"), mat("StationTrim"), sign});
            }
        }
    }

    bool TestLineComponent::ConnectionJoin(int spur, int& transit, double& at, bool& endOn) const
    {
        // a connection ("<city line> connection", Tools/make_network.py) and where its own rails meet that city line
        const Sim::SpurSpec& sp = m_track->Spur(spur);
        if (sp.railsTo <= 0.0) return false;
        const AZStd::string name(sp.name);
        const size_t cut = name.rfind(" connection");
        if (cut == AZStd::string::npos) return false;
        const AZStd::string line = name.substr(0, cut);
        const Sim::TrackSpline& conn = m_track->SpurTrack(spur);
        const Sim::Vec3 j = conn.At(AZ::GetMin(sp.railsTo, conn.Length())).position;
        for (size_t n = 0; n < m_transit.size(); ++n)
        {
            if (line != m_transit[n].spec.name) continue;
            const Sim::TrackSpline& t = *m_transit[n].track;
            double best = 1e18;
            for (double d = 0.0; d <= t.Length(); d += 2.0)
            {
                const Sim::Vec3 q = t.At(d).position;
                const double e = (q.x - j.x) * (q.x - j.x) + (q.y - j.y) * (q.y - j.y);
                if (e < best) { best = e; at = d; }
            }
            transit = int(n);
            endOn = !m_transit[n].spec.closed && (at < 15.0 || at > t.Length() - 15.0);
            return true;
        }
        return false;
    }

    void TestLineComponent::LayTurnouts()
    {
        // At each end of each siding, its turnout (Tools/make_turnouts.py): built from the points along the straight
        // route with the siding leaving to one side, so the east end's is turned round and of the other hand. A hand-throw
        // stand beside the points on the far side from the siding, its target face-on along the track when lined for the
        // siding. Bumping posts at both ends of the line.
        const Sim::TrackSpline& main = m_track->Main();
        auto frameOn = [](const Sim::TrackSpline& line, double s, bool back)
        {
            const Sim::TrackPoint p = line.At(AZ::GetClamp(s, 0.0, line.Length()));
            AZ::Vector3 f = V(p.forward);
            if (back) f = -f;
            const AZ::Vector3 side = AZ::Vector3::CreateAxisZ().Cross(f).GetNormalized();
            const AZ::Vector3 up = AZ::Vector3::CreateAxisZ() * float(std::cos(p.bank)) + side * float(std::sin(back ? -p.bank : p.bank));
            return AZ::Transform::CreateFromQuaternionAndTranslation(Frame(f, up), V(p.position));
        };
        auto frameAt = [&](double s, bool back) { return frameOn(main, s, back); };
        auto model = [](const char* name) { return AZStd::string::format("assets/models/turnouts/%s/%s.fbx.azmodel", name, name); };
        // one turnout: switch number sw (SwitchLined), its frame at the points, the diverging track to the left or right
        auto addTurnout = [&](int sw, int number, bool left, const AZ::Transform& tm)
        {
            const AZStd::string tag = AZStd::string::format("%d%c", number, left ? 'l' : 'r');
            m_trackQueue.push_back({model(AZStd::string::format("turnoutties%s", tag.c_str()).c_str()), "assets/materials/tiewood.azmaterial", tm});
            m_trackQueue.push_back({model(AZStd::string::format("turnoutsteel%s", tag.c_str()).c_str()), "assets/materials/trackrails.azmaterial", tm});
            // the two switch points, each about its heel; the one on the diverging side lies closed when lined normal
            {
                static const AZStd::unordered_map<int, float> pointLen = {{6, 3.35f}, {8, 4.12f}, {10, 5.03f}, {12, 5.94f},
                                                                          {15, 7.16f}, {20, 9.14f}, {24, 11.89f}};
                const auto pl = pointLen.find(number);
                const float plen = pl == pointLen.end() ? 5.03f : pl->second;
                const float half = (1.435f + 0.074f) * 0.5f, back = half - (0.074f * 0.5f + 0.002f);
                SwitchPoints pts;
                pts.siding = sw;
                pts.divergeSide = left ? 1.0f : -1.0f;
                pts.angle = std::atan(0.12f / plen);
                pts.pos = SwitchLined(sw) ? 1.0f : 0.0f;
                for (int k = 0; k < 2; ++k)
                {
                    const float sd = k == 0 ? 1.0f : -1.0f;
                    pts.side[k] = sd;
                    pts.heel[k] = tm * AZ::Transform::CreateTranslation(AZ::Vector3(plen, sd * back, 0.0f));
                    TrackPiece p{model(AZStd::string::format("switchpoint%d%c", number, k == 0 ? 'l' : 'r').c_str()),
                                 "assets/materials/trackrails.azmaterial", pts.heel[k]};
                    p.live = pts.live[k] = m_liveCount++;
                    m_trackQueue.push_back(p);
                }
                m_switchPoints.push_back(pts);
            }
            // the stand: 7 ft out from the near rail on the side away from the diverging track, facing the track
            const float out = left ? -2.75f : 2.75f;
            AZ::Transform stand = tm * AZ::Transform::CreateTranslation(AZ::Vector3(0.6f, out, -0.19f));
            stand = stand * AZ::Transform::CreateRotationZ(left ? 0.0f : AZ::Constants::Pi);
            m_trackQueue.push_back({model("switchstand"), "assets/materials/switchstand.azmaterial", stand});
            const AZ::Transform reversed = stand;                                                    // disc face-on along the track
            const AZ::Transform normal = stand * AZ::Transform::CreateRotationZ(AZ::Constants::HalfPi);   // edge-on
            m_switchTargets.push_back({sw, normal, reversed});
            TrackPiece target{model("switchtarget"), "assets/materials/switchtargetred.azmaterial", SwitchLined(sw) ? reversed : normal};
            target.target = int(m_switchTargets.size()) - 1;
            m_trackQueue.push_back(target);
        };
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            const Sim::SidingSpec& sp = m_track->Siding(i);
            for (const bool east : {false, true})
            {
                // the siding is on the left going east if its offset is +; seen from the east end looking west, the other side
                const bool left = (sp.offset > 0) != east;
                addTurnout(i, sp.number, left, frameAt(east ? sp.to : sp.from, east));
            }
        }
        for (int k = 0; k < m_track->SpurCount(); ++k)
        {
            const Sim::SpurSpec& sp = m_track->Spur(k);
            // off the main, or off the spur it leaves (a yard's ladder, a branch's own spurs)
            addTurnout(-2 - k, sp.number, sp.side > 0,
                       sp.parent < 0 ? frameAt(sp.from, false) : frameOn(m_track->SpurTrack(sp.parent), sp.from, false));
        }
        // where a connection joins a city transit line (Dec 5, working track): a turnout on the city line, its points
        // toward the way the connection runs on, the connection coming in on the diverging side; thrown with the
        // connection's own switch
        for (int k = 0; k < m_track->SpurCount(); ++k)
        {
            const Sim::SpurSpec& sp = m_track->Spur(k);
            if (sp.railsTo <= 0.0) continue;
            int ti = -1;
            double at = 0.0;
            bool endOn = false;
            if (!ConnectionJoin(k, ti, at, endOn) || endOn) continue;   // joined end-on: the city line just runs on into it
            const Sim::TrackSpline& conn = m_track->SpurTrack(k);
            const Sim::TrackPoint join = conn.At(AZ::GetMin(sp.railsTo, conn.Length()));
            {
                const Sim::TrackSpline& t = *m_transit[ti].track;
                const Sim::Vec3 tf = t.At(at).forward;
                const bool same = tf.x * join.forward.x + tf.y * join.forward.y > 0.0;
                // the points a little on along the way it runs, facing back toward the connection
                const double pointsAt = AZ::GetClamp(at + (same ? 6.0 : -6.0), 0.0, t.Length());
                const Sim::Vec3 back = conn.At(AZ::GetMax(0.0, sp.railsTo - 40.0)).position;
                const Sim::Vec3 p = t.At(pointsAt).position;
                // seen from the points looking back along the city line, which side the connection comes in on
                const double fx = same ? -tf.x : tf.x, fy = same ? -tf.y : tf.y;
                const bool left = fx * (back.y - p.y) - fy * (back.x - p.x) > 0.0;
                addTurnout(-2 - k, 10, left, frameOn(t, pointsAt, same));
            }
        }
        // bumping posts a few feet short of each end of the main line, facing the trains coming at them (only when the
        // main has ends: on the loop its two ends are one place in the middle of the line, Dec 5)
        if (!main.Closed())
        for (const bool east : {false, true})
        {
            const AZ::Transform tm = frameAt(east ? main.Length() - 4.0 : 4.0, !east);
            m_trackQueue.push_back({model("bumpersteel"), "assets/materials/trackrails.azmaterial", tm});
            m_trackQueue.push_back({model("bumperblock"), "assets/materials/bumperblockred.azmaterial", tm});
        }
    }

    void TestLineComponent::LayCrossings()
    {
        // Each county road crossing (Tools/make_crossings.py): the crossing's concrete panels, the road's blacktop and
        // its lines out both ways along its profile, and the protection its kind calls for on each approach, on the
        // road's right: crossbucks; flashing lights; lights and a gate; or a cantilever over the road. A whistle post a
        // quarter mile out on the engineer's right each way. In the crossing's frame x runs with the track, y along the
        // road (to the track's left), z up from the rail tops.
        namespace CD = Sim::CrossingData;
        const Sim::TrackSpline& main = m_track->Main();
        auto model = [](const char* folder, const char* name)
        {
            const AZStd::string lower = AZStd::string(name);
            AZStd::string l = lower;
            AZStd::to_lower(l.begin(), l.end());
            return AZStd::string::format("assets/models/%s/%s/%s.fbx.azmodel", folder, l.c_str(), l.c_str());
        };
        auto mat = [](const char* name)
        {
            AZStd::string l(name);
            AZStd::to_lower(l.begin(), l.end());
            return AZStd::string::format("assets/materials/%s.azmaterial", l.c_str());
        };
        for (int ci = 0; ci < CD::Count; ++ci)
        {
            const CD::Entry& c = CD::Crossings[ci];
            if (c.station <= 0 || c.station >= main.Length()) continue;
            const Sim::TrackPoint p = main.At(c.station);
            AZ::Vector3 f = V(p.forward);
            f.SetZ(0);
            f.Normalize();
            const AZ::Vector3 n = AZ::Vector3::CreateAxisZ().Cross(f).GetNormalized();   // along the road (track's left)
            const AZ::Vector3 origin = V(p.position);
            const AZ::Transform frame = AZ::Transform::CreateFromQuaternionAndTranslation(Frame(f, AZ::Vector3::CreateAxisZ()), origin);
            const float hw = float(c.width * 0.5);

            // the panels, stretched along the track to the road's width plus a foot each side
            m_trackQueue.push_back({model("crossings", "CrossingPanels"), mat("CrossingConcrete"), frame, AZ::Vector3(float(c.width) + 0.6f, 1.0f, 1.0f)});

            // the road both ways from the panels' edges, a piece between each pair of profile heights
            auto roadZ = [&c](double y)
            {
                const double k = AZ::GetClamp((y + c.length) / CD::Step, 0.0, double(CD::Heights - 1));
                const int i = AZ::GetMin(int(k), CD::Heights - 2);
                return c.profile[i] + (c.profile[i + 1] - c.profile[i]) * (k - i);
            };
            for (const float side : {-1.0f, 1.0f})
            {
                AZStd::vector<double> ys = {2.16};   // from the panels' outer edges
                for (double y = CD::Step; y <= c.length + 0.01; y += CD::Step) ys.push_back(y);
                for (size_t k = 0; k + 1 < ys.size(); ++k)
                {
                    const AZ::Vector3 a = origin + n * float(side * ys[k]);
                    const AZ::Vector3 b = origin + n * float(side * ys[k + 1]);
                    const AZ::Vector3 A(a.GetX(), a.GetY(), float(roadZ(side * ys[k])));
                    const AZ::Vector3 B(b.GetX(), b.GetY(), float(roadZ(side * ys[k + 1])));
                    const AZ::Vector3 dir = (B - A).GetNormalized();
                    const AZ::Vector3 up = dir.Cross(f * -side).GetNormalized() * (side > 0 ? -1.0f : 1.0f);
                    const AZ::Vector3 upFixed = up.GetZ() < 0 ? -up : up;
                    const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(Frame(dir, upFixed), k == 0 ? A : A - dir * 0.05f);
                    const AZ::Vector3 scale(float((B - A).GetLength()) + 0.1f, float(c.width), 1.0f);
                    m_trackQueue.push_back({model("crossings", "RoadSegment"), mat("Asphalt"), tm, scale});
                    m_trackQueue.push_back({model("crossings", "RoadPaintWhite"), mat("RoadPaintWhite"), tm, scale});
                    m_trackQueue.push_back({model("crossings", "RoadPaintYellow"), mat("RoadPaintYellow"), tm, scale});
                    // its gravel shoulders and fill slopes, down to the ground each side
                    const AZ::Vector3 one(scale.GetX(), 1.0f, 1.0f);
                    m_trackQueue.push_back({model("crossings", "RoadShoulder"), mat("RoadGravel"), tm * AZ::Transform::CreateTranslation(AZ::Vector3(0, hw, 0)), one});
                    m_trackQueue.push_back({model("crossings", "RoadShoulder"), mat("RoadGravel"),
                        tm * AZ::Transform::CreateTranslation(AZ::Vector3(scale.GetX(), -hw, 0)) * AZ::Transform::CreateRotationZ(AZ::Constants::Pi), one});
                }
            }

            CrossingView view;
            view.station = c.station;
            view.kind = c.kind;
            // warning: about 30 s at the track speed there (federal minimum 20 s), never under 1,000 ft
            const double mph = m_zones.empty() ? 40.0 : Sim::ZoneMph(m_zones, c.station);
            view.warn = AZ::GetMax(305.0, mph * 0.44704 * 30.0);

            // each approach: traffic coming from -y (side -1) has its signal on its right, +x; from +y, turned round
            for (const float side : {-1.0f, 1.0f})
            {
                const float x = (hw + 1.0f) * -side;
                const float y = 4.6f * side;                                 // 15 ft from the track's centre
                const float groundZ = float(roadZ(y)) - float(origin.GetZ());
                AZ::Transform at = frame * AZ::Transform::CreateTranslation(AZ::Vector3(x, y, groundZ));
                if (side > 0) at = at * AZ::Transform::CreateRotationZ(AZ::Constants::Pi);
                auto put = [&](const char* m, const char* material, int* live = nullptr, const AZ::Transform* tm = nullptr)
                {
                    TrackPiece piece{model("crossings", m), mat(material), tm ? *tm : at};
                    if (live) { piece.live = m_liveCount++; *live = piece.live; }
                    m_trackQueue.push_back(piece);
                };
                if (c.kind == 0)
                {
                    put("CrossbuckPost", "CrossingSteel");
                    put("CrossbuckRailroad", "CrossbuckRailroad");
                    put("CrossbuckCrossing", "CrossbuckCrossing");
                    continue;
                }
                const bool canti = c.kind == 3;
                put(canti ? "CantileverMast" : "FlasherMast", "CrossingBlack");
                put(canti ? "CantileverBuckRailroad" : "FlasherBuckRailroad", canti ? "CantileverBuckRailroad" : "FlasherBuckRailroad");
                put(canti ? "CantileverBuckCrossing" : "FlasherBuckCrossing", canti ? "CantileverBuckCrossing" : "FlasherBuckCrossing");
                for (int lr = 0; lr < 2; ++lr)
                {
                    const char* lens = canti ? (lr == 0 ? "CantileverLampL" : "CantileverLampR") : (lr == 0 ? "FlasherLampL" : "FlasherLampR");
                    int id = -1;
                    put(lens, "CrossingLampDark", &id);
                    view.dark[lr].push_back(id);
                    put(lens, "CrossingLampLit", &id);
                    view.lit[lr].push_back(id);
                }
                if (c.kind == 2 || canti)
                {
                    put("GateMechanism", "CrossingBlack");
                    // the arm reaches back across the approach lane to the road's centre line
                    const AZ::Transform hub = at * AZ::Transform::CreateTranslation(AZ::Vector3(0.0f, -0.31f, 0.95f)) *
                                              AZ::Transform::CreateRotationZ(AZ::Constants::Pi);
                    const AZ::Vector3 scale(AZ::GetMax(0.3f, (hw + 0.7f) / 9.75f), 1.0f, 1.0f);
                    const AZ::Transform raised = hub * AZ::Transform::CreateRotationY(-AZ::Constants::HalfPi);
                    int arm = -1, lamps = -1, lampsLit = -1;
                    TrackPiece a{model("crossings", "GateArm"), mat("GateStripes"), raised, scale};
                    a.live = arm = m_liveCount++;
                    m_trackQueue.push_back(a);
                    TrackPiece l{model("crossings", "GateLamps"), mat("CrossingLampDark"), raised, scale};
                    l.live = lamps = m_liveCount++;
                    m_trackQueue.push_back(l);
                    TrackPiece ll{model("crossings", "GateLamps"), mat("CrossingLampLit"), raised, scale};
                    ll.live = lampsLit = m_liveCount++;
                    m_trackQueue.push_back(ll);
                    view.arms.push_back({arm, hub, scale});
                    view.arms.push_back({lamps, hub, scale});
                    view.arms.push_back({lampsLit, hub, scale});
                    view.dark[0].push_back(lamps);
                    view.lit[0].push_back(lampsLit);
                }
            }
            m_crossingViews.push_back(view);

            // whistle posts a quarter mile out, on the engineer's right each way, facing the trains
            for (const bool west : {false, true})
            {
                const double at = c.station + (west ? 402.3 : -402.3);
                if (at <= 0 || at >= main.Length()) continue;
                const Sim::TrackPoint q = main.At(at);
                AZ::Vector3 fw = V(q.forward);
                fw.SetZ(0);
                fw.Normalize();
                if (west) fw = -fw;
                const AZ::Vector3 right = fw.Cross(AZ::Vector3::CreateAxisZ()).GetNormalized();
                const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(Frame(fw, AZ::Vector3::CreateAxisZ()),
                    V(q.position) + right * 3.6f - AZ::Vector3(0, 0, 0.2f));
                m_trackQueue.push_back({model("signs", "WhistlePostPost"), mat("SignPost"), tm});
                m_trackQueue.push_back({model("signs", "WhistlePost"), mat("WhistlePost"), tm});
            }
        }
        AZ_Printf("IronHorizon", "Crossings: %zu", m_crossingViews.size());
    }

    void TestLineComponent::UpdatePoints(float dt)
    {
        // a hand-thrown switch: the points travel across in about a second and a quarter, the open one swung in about its
        // heel 4 3/4 in off its stock rail at the toe
        if (!m_trackRender || !m_trackRender->fp) return;
        TrackRender& r = *m_trackRender;
        for (SwitchPoints& p : m_switchPoints)
        {
            const float target = SwitchLined(p.siding) ? 1.0f : 0.0f;
            const float before = p.pos;
            const float step = dt / 1.25f;
            p.pos = target > p.pos ? AZ::GetMin(target, p.pos + step) : AZ::GetMax(target, p.pos - step);
            if (p.pos == before && p.shown) continue;
            const float ease = p.pos * p.pos * (3.0f - 2.0f * p.pos);
            int set = 0;
            for (int k = 0; k < 2; ++k)
            {
                const auto it = r.live.find(p.live[k]);
                if (it == r.live.end() || it->second >= r.handles.size()) continue;
                const float open = p.side[k] == p.divergeSide ? ease : 1.0f - ease;
                ++set;
                r.fp->SetTransform(r.handles[it->second], p.heel[k] * AZ::Transform::CreateRotationZ(p.side[k] * open * p.angle));
            }
            p.shown = set == 2;
        }
    }

    void TestLineComponent::UpdateCrossings(float dt)
    {
        // A crossing's circuit picks the train up about 30 s out; the lights wig-wag (45 flashes a minute each side),
        // the gates start down 4 s later and take 10 s, and go back up (8 s) once the train has cleared the road.
        if (m_crossingViews.empty() || !m_train || !m_trackRender || !m_trackRender->fp) return;
        TrackRender& r = *m_trackRender;
        const double head = m_train->HeadPosition(), tail = m_train->TailPosition();
        const double lo = AZ::GetMin(head, tail) - 20.0, hi = AZ::GetMax(head, tail) + 20.0;
        const double v = m_train->Speed();
        const double lead = v >= 0 ? hi : lo;
        auto handle = [&r](int live) -> AZ::Render::MeshFeatureProcessorInterface::MeshHandle*
        {
            auto it = r.live.find(live);
            return it == r.live.end() || it->second >= r.handles.size() ? nullptr : &r.handles[it->second];
        };
        for (CrossingView& c : m_crossingViews)
        {
            const bool on = (lo < c.station + 12.0 && hi > c.station - 12.0) ||
                            (v > 0.3 && lead < c.station && c.station - lead < c.warn) ||
                            (v < -0.3 && lead > c.station && lead - c.station < c.warn);
            if (on && !c.active) c.since = 0;
            c.active = on;
            c.since += dt;
            const float target = c.active && c.since > 4.0f ? 1.0f : 0.0f;
            const float rate = target > c.down ? dt / 10.0f : dt / 8.0f;
            const float before = c.down;
            c.down = target > c.down ? AZ::GetMin(1.0f, c.down + rate) : AZ::GetMax(0.0f, c.down - rate);
            const bool flashing = c.active || c.down > 0.0f;
            const int phase = flashing ? (int(c.since / 0.667f) % 2) : -1;
            if (phase != c.shown)
            {
                for (int side = 0; side < 2; ++side)
                {
                    const bool litNow = phase == side;
                    for (int id : c.lit[side]) if (auto* h = handle(id)) r.fp->SetVisible(*h, litNow);
                    for (int id : c.dark[side]) if (auto* h = handle(id)) r.fp->SetVisible(*h, !litNow);
                }
                c.shown = phase;
            }
            if (c.down != before || c.down > 0.0f)
            {
                // the arm swings down from upright about the hub (an eased motion, as the motor's gearing gives)
                const float e = c.down * c.down * (3.0f - 2.0f * c.down);
                const float angle = -AZ::Constants::HalfPi * (1.0f - e);
                for (const CrossingArm& a : c.arms)
                    if (auto* h = handle(a.live)) r.fp->SetTransform(*h, a.hub * AZ::Transform::CreateRotationY(angle), a.scale);
            }
        }
    }

    void TestLineComponent::LayLineside()
    {
        const Sim::TrackSpline& main = m_track->Main();
        auto model = [](const char* folder, const char* name)
        {
            AZStd::string l(name);
            AZStd::to_lower(l.begin(), l.end());
            return AZStd::string::format("assets/models/%s/%s/%s.fbx.azmodel", folder, l.c_str(), l.c_str());
        };
        // a level frame on a track at s, facing the way a train runs (back: the other way)
        auto level = [](const Sim::TrackSpline& t, double s, bool back, float right, float up)
        {
            const Sim::TrackPoint p = t.At(AZ::GetClamp(s, 0.0, t.Length()));
            AZ::Vector3 f = V(p.forward);
            f.SetZ(0);
            f.Normalize();
            if (back) f = -f;
            const AZ::Vector3 r = f.Cross(AZ::Vector3::CreateAxisZ()).GetNormalized();
            return AZ::Transform::CreateFromQuaternionAndTranslation(Frame(f, AZ::Vector3::CreateAxisZ()),
                V(p.position) + r * right + AZ::Vector3(0, 0, up));
        };

        // yard limits: where the main line runs into the west yard, for the trains heading into it (westbound)
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            const Sim::SidingSpec& sp = m_track->Siding(i);
            if (AZStd::string(sp.name).find("yard") == AZStd::string::npos && AZStd::string(sp.name).find("Yard") == AZStd::string::npos) continue;
            const AZ::Transform tm = level(main, sp.to + 450.0, true, 3.6f, -0.2f);
            m_trackQueue.push_back({model("signs", "YardLimitPost"), "assets/materials/signpost.azmaterial", tm});
            m_trackQueue.push_back({model("signs", "YardLimit"), "assets/materials/yardlimit.azmaterial", tm});
        }

        // each siding's derails: 150 ft in from each end, on the rail away from the main (its field side out), with
        // a derail sign facing the cars on the siding that would roll out onto the main
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            const Sim::SidingSpec& sp = m_track->Siding(i);
            const Sim::TrackSpline& t = m_track->SidingTrack(i);
            if (t.Length() < 200.0) continue;
            const bool left = sp.offset > 0;
            const float railY = 0.7545f;
            for (const bool east : {false, true})
            {
                const double s = east ? t.Length() - 46.0 : 46.0;
                const AZ::Transform frame = level(t, s, false, 0.0f, 0.0f);
                AZ::Transform derail = frame * AZ::Transform::CreateTranslation(AZ::Vector3(0, left ? railY : -railY, 0));
                if (left) derail = derail * AZ::Transform::CreateRotationZ(AZ::Constants::Pi);
                m_trackQueue.push_back({model("turnouts", "Derail"), "assets/materials/derailyellow.azmaterial", derail});
                // the sign 8 ft out on the same side, facing the cars coming toward the main end
                const AZ::Transform sign = level(t, s + (east ? -1.0 : 1.0), !east, 0.0f, -0.2f) *
                    AZ::Transform::CreateTranslation(AZ::Vector3(0, (left != !east) ? 2.5f : -2.5f, 0));
                m_trackQueue.push_back({model("turnouts", "DerailSignPost"), "assets/materials/signpost.azmaterial", sign});
                m_trackQueue.push_back({model("turnouts", "DerailSign"), "assets/materials/derailsign.azmaterial", sign});
            }
        }

        // the defect detectors: the scanners in the track, the bungalow and its radio mast 20 ft off on the right, its door to the track
        for (const double at : Sim::TestLineDetectors())
        {
            if (at <= 0 || at >= main.Length()) continue;
            const AZ::Transform frame = level(main, at, false, 0.0f, 0.0f);
            m_trackQueue.push_back({model("lineside", "DetectorHeads"), "assets/materials/detectorheads.azmaterial", frame});
            const AZ::Transform hut = level(main, at + 8.0, false, 6.5f, -0.95f) * AZ::Transform::CreateRotationZ(AZ::Constants::Pi);
            m_trackQueue.push_back({model("lineside", "DetectorHut"), "assets/materials/detectorhut.azmaterial", hut});
            m_trackQueue.push_back({model("lineside", "DetectorMast"), "assets/materials/signpost.azmaterial", hut});
            m_detectors.push_back({at});
        }
    }

    void TestLineComponent::UpdateDetectors()
    {
        // a detector reads the train while it's over the scanners, and once the last axle has passed it reports on the
        // radio (shown on screen for a while)
        if (m_detectors.empty() || !m_train) return;
        const double head = m_train->HeadPosition(), tail = m_train->TailPosition();
        const double lo = AZ::GetMin(head, tail) - 10.0, hi = AZ::GetMax(head, tail) + 10.0;
        for (DetectorView& d : m_detectors)
        {
            const bool over = d.station > lo && d.station < hi;
            if (over)
            {
                if (!d.passing) d.mph = std::fabs(m_train->Speed()) * 2.23694;   // the speed it read at the first axle
                d.passing = true;
                continue;
            }
            if (!d.passing) continue;
            d.passing = false;
            if (std::fabs(m_train->Speed()) < 0.3) continue;   // backed off it again: no report
            const Sim::DetectorReport r = Sim::ScanTrain(*m_train, d.station / MetresPerMile, d.mph);
            m_message = r.text.c_str();
            m_messageUntil = m_time + 9;
            AZ_Printf("IronHorizon", "Radio: %s", r.text.c_str());
        }
    }

    void TestLineComponent::WrapLap(Sim::Train& train, const Sim::TrackNetwork* route)
    {
        // each train by its own route: one with a spur lined has ends, and nothing wraps
        if (!route) route = m_track.get();
        if (!route || !route->RouteClosed()) return;
        // the main's loop wraps to 0; a spur's end loop (Dec 5) wraps to where the loop starts
        const double start = route->LoopStart();
        const double lap = route->Length() - start;
        const double lo = AZ::GetMin(train.HeadPosition(), train.TailPosition());
        const double hi = AZ::GetMax(train.HeadPosition(), train.TailPosition());
        if (lo > route->Length() + 30.0) train.Shift(-lap);
        else if (start <= 0.0 && hi < -30.0) train.Shift(lap);
    }

    void TestLineComponent::LayBridges()
    {
        // Every bridge in its own style (Tools/make_bridge_styles.py, Sim/BridgeStyles.h; Dec 5, the owner: "MANY
        // diffrent styles"): deck girders on concrete piers, the main's through trusses, steel viaducts, timber trestles,
        // concrete arches, concrete box girders on columns for the city lines, through plate girders, deck trusses. Spans
        // set end to end on the chords of the line; at each joint the style's support, stood on the lowest ground under
        // its footprint (from the height map, as the engine draws it) and sunk into it: "the feet all most be touching
        // the ground, well actully in the gound". An abutment at each end, with a pier under its seat where the ground
        // falls away below its wall.
        namespace BD = Sim::BridgeData;
        namespace BS = Sim::BridgeStyles;
        constexpr float In = 0.0254f, Ft = 0.3048f;
        constexpr float TieTop = -(7.3125f * In) - 0.016f, TieBottom = TieTop - 12.0f * In;
        constexpr float Embed = 1.5f;                     // feet and footings this far into the ground
        auto model = [](const char* name)
        {
            AZStd::string l(name);
            AZStd::to_lower(l.begin(), l.end());
            return AZStd::string::format("assets/models/bridges/%s/%s.fbx.azmodel", l.c_str(), l.c_str());
        };
        const char* steel = "assets/materials/bridgesteel.azmaterial";
        const char* ties = "assets/materials/bridgeties.azmaterial";
        const char* concrete = "assets/materials/bridgeconcrete.azmaterial";
        const char* rail = "assets/materials/bridgegalvanised.azmaterial";
        auto terrainAt = [](const AZ::Vector3& p, float fallback)
        {
            bool exists = false;
            float h = fallback;
            AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                p.GetX(), p.GetY(), AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
            return exists ? h : fallback;
        };
        auto styleOf = [](int line, int index) -> const BS::Bridge*
        {
            for (int i = 0; i < BS::BridgeCount; ++i)
                if (BS::Bridges[i].line == line && BS::Bridges[i].index == index) return &BS::Bridges[i];
            return nullptr;
        };
        int spans = 0, supports = 0;
        int counts[8] = {};

        const auto lay = [&](const Sim::TrackSpline& t, double from, double to, const BS::Bridge* sb, const BD::Bridge* mainData)
        {
            from = AZ::GetClamp(from, 0.0, t.Length());
            to = AZ::GetClamp(to, 0.0, t.Length());
            const int style = sb ? sb->style : BS::Girder;
            ++counts[AZ::GetClamp(style, 0, 7)];
            const auto at = [&t](double d) { return V(t.At(AZ::GetClamp(d, 0.0, t.Length())).position); };
            const auto level = [&t](double d)
            {
                AZ::Vector3 f = V(t.At(AZ::GetClamp(d, 0.0, t.Length())).forward);
                f.SetZ(0);
                return f.GetNormalized();
            };
            // the lowest ground under the support at d: the baked profile (both samples round d), never above what
            // the terrain itself says there; without either, far down (a support too long only goes deeper in)
            const auto groundAt = [&](double d)
            {
                const AZ::Vector3 p = at(d);
                float g = p.GetZ() - 80.0f;
                bool have = false;
                if (sb && sb->count > 0)
                {
                    const double u = (d - sb->from) / BS::Step;
                    const int i0 = AZ::GetClamp(int(std::floor(u)), 0, sb->count - 1);
                    const int i1 = AZ::GetClamp(i0 + 1, 0, sb->count - 1);
                    g = AZ::GetMin(BS::Ground[sb->first + i0], BS::Ground[sb->first + i1]);
                    have = true;
                }
                const float h = terrainAt(p, have ? g : p.GetZ() - 80.0f);
                return AZ::GetMin(g, h);
            };
            const auto upright = [](const AZ::Vector3& f, const AZ::Vector3& pos)
            { return AZ::Transform::CreateFromQuaternionAndTranslation(Frame(f, AZ::Vector3::CreateAxisZ()), pos); };
            // a concrete pier: cap at `top` (its seat), the shaft down into the ground, a spread footing at the ground
            const auto concretePier = [&](const AZ::Vector3& f, const AZ::Vector3& base, float top, float g)
            {
                const AZ::Vector3 c(base.GetX(), base.GetY(), top - 1.0f);
                m_trackQueue.push_back({model("ConcretePierCap"), concrete, upright(f, c)});
                m_trackQueue.push_back({model("ConcretePier"), concrete, upright(f, c), AZ::Vector3(1.0f, 1.0f, AZ::GetMax(0.5f, top - 1.0f - (g - Embed)))});
                m_trackQueue.push_back({model("PierFooting"), concrete, upright(f, AZ::Vector3(base.GetX(), base.GetY(), g + 0.2f))});
            };
            const auto support = [&](double d)
            {
                const AZ::Vector3 p = at(d), f = level(d);
                const float g = groundAt(d);
                ++supports;
                switch (style)
                {
                case BS::Steel:
                {
                    static const int heights[] = {8, 15, 25, 35, 50, 70};
                    const float top = p.GetZ() + TieBottom - 8.0f * Ft;
                    const float need = top - (g - 1.0f);
                    if (need <= 0.3f) return;
                    int h = heights[5];
                    for (int k : heights) if (k >= need) { h = k; break; }
                    const AZStd::string name = AZStd::string::format("SteelBent%d", h);
                    m_trackQueue.push_back({model(name.c_str()), steel, upright(f, AZ::Vector3(p.GetX(), p.GetY(), top)), AZ::Vector3(1.0f, 1.0f, need / float(h))});
                    return;
                }
                case BS::Timber:
                {
                    static const int heights[] = {4, 8, 12, 16, 22};
                    const float top = p.GetZ() + TieBottom - 16.0f * In;
                    const float need = top - g;               // the piles run 2 m (scaled) on below this, into the ground
                    if (need <= 0.2f) return;
                    int h = heights[4];
                    for (int k : heights) if (k >= need) { h = k; break; }
                    const AZStd::string name = AZStd::string::format("TimberBent%d", h);
                    m_trackQueue.push_back({model(name.c_str()), ties, upright(f, AZ::Vector3(p.GetX(), p.GetY(), top)), AZ::Vector3(1.0f, 1.0f, AZ::GetMax(need, 1.0f) / float(h))});
                    return;
                }
                case BS::Arch:
                {
                    const float top = p.GetZ() - 9.0f;
                    if (top - g < 0.3f) return;               // the springing's in the ground: the walls carry on down into it
                    m_trackQueue.push_back({model("ArchPier"), concrete, upright(f, AZ::Vector3(p.GetX(), p.GetY(), top)), AZ::Vector3(1.0f, 1.0f, top - (g - Embed))});
                    m_trackQueue.push_back({model("ArchFooting"), concrete, upright(f, AZ::Vector3(p.GetX(), p.GetY(), g + 0.2f))});
                    return;
                }
                case BS::Box:
                {
                    const float top = p.GetZ() + TieBottom - 8.0f * Ft;
                    m_trackQueue.push_back({model("ColumnCap"), concrete, upright(f, AZ::Vector3(p.GetX(), p.GetY(), top))});
                    const float col = top - 1.4f;
                    if (col - g > 0.1f)
                        m_trackQueue.push_back({model("ConcreteColumn"), concrete, upright(f, AZ::Vector3(p.GetX(), p.GetY(), col)), AZ::Vector3(1.0f, 1.0f, col - (g - Embed))});
                    m_trackQueue.push_back({model("ColumnFooting"), concrete, upright(f, AZ::Vector3(p.GetX(), p.GetY(), g + 0.2f))});
                    return;
                }
                case BS::Through: concretePier(f, p, p.GetZ() + TieBottom - 1.1f, g); return;
                case BS::DeckTruss: concretePier(f, p, p.GetZ() + TieBottom - 0.6f - 22.0f * Ft - 0.5f, g); return;
                default: concretePier(f, p, p.GetZ() - 3.1f, g); return;
                }
            };
            const auto span = [&](double a, double b, const char* deck, const char* deckMat, const char* tie, const char* hand, float length)
            {
                const AZ::Vector3 pa = at(a), pb = at(b);
                const AZ::Transform tm = upright((pb - pa).GetNormalized(), pa);
                const AZ::Vector3 stretch(float((b - a) / length), 1.0f, 1.0f);
                m_trackQueue.push_back({model(deck), deckMat, tm, stretch});
                if (tie) m_trackQueue.push_back({model(tie), ties, tm, stretch});
                if (hand) m_trackQueue.push_back({model(hand), rail, tm, stretch});
                ++spans;
            };
            if (style == BS::Truss && mainData)
            {
                // the main's own layout: 80 ft girders with a 160 ft through truss over the deepest part
                for (int k = 0; k < mainData->spans; ++k)
                {
                    const BD::Span& sp = BD::Spans[mainData->firstSpan + k];
                    const bool truss = sp.kind == 1;
                    span(sp.from, sp.from + sp.length, truss ? "ThroughTruss160" : "DeckGirder80", steel,
                         truss ? "ThroughTrussTies160" : "DeckGirderTies80", truss ? "Handrail160" : "Handrail80", float(sp.length));
                }
                for (int k = 0; k < mainData->piers; ++k) support(BD::Piers[mainData->firstPier + k].at);
            }
            else
            {
                struct Kind { const char* deck; const char* mat; const char* tie; const char* hand; float length; };
                Kind kind{"DeckGirder80", steel, "DeckGirderTies80", "Handrail80", 80.0f * Ft};
                switch (style)
                {
                case BS::Timber: kind = {"TimberStringers14", ties, "TimberTies14", "Handrail14", 14.0f * Ft}; break;
                case BS::Arch: kind = {"ArchSpan60", concrete, "ArchTies60", nullptr, 60.0f * Ft}; break;
                case BS::Box: kind = {"BoxGirder100", concrete, "BoxTies100", nullptr, 100.0f * Ft}; break;
                case BS::Through: kind = {"ThroughGirder60", steel, "ThroughTies60", nullptr, 60.0f * Ft}; break;
                case BS::DeckTruss: kind = {"DeckTruss120", steel, "DeckTrussTies120", "Handrail120", 120.0f * Ft}; break;
                default: break;
                }
                const int n = AZ::GetMax(1, int(std::lround((to - from) / kind.length)));
                const double step = (to - from) / n;
                for (int k = 0; k < n; ++k)
                {
                    const double a = from + k * step;
                    span(a, a + step, kind.deck, kind.mat, kind.tie, kind.hand, kind.length);
                    if (k > 0) support(a);
                }
            }
            for (const bool end : {false, true})
            {
                const double d = end ? to : from;
                AZ::Vector3 f = level(d);
                if (end) f = -f;
                const AZ::Vector3 p = at(d);
                m_trackQueue.push_back({model("Abutment"), concrete, upright(f, p)});
                // its breast wall reaches 10 m under the rail: below that, a pier down to the ground under the seat
                const float g = groundAt(d + (end ? -1.0 : 1.0));
                if (p.GetZ() - 10.0f - g > 0.3f)
                    concretePier(f, p + f * 1.0f, p.GetZ() - 9.0f, g);
            }
        };

        const Sim::TrackSpline& main = m_track->Main();
        for (int bi = 0; bi < BD::BridgeCount; ++bi)
        {
            const BD::Bridge& b = BD::Bridges[bi];
            if (b.from <= 0 || b.to >= main.Length()) continue;
            lay(main, b.from, b.to, styleOf(-1, bi), &b);
        }
        int others = 0;
        for (int i = 0; i < m_track->SpurCount(); ++i)
        {
            int j = 0;
            for (const auto& [a, b] : m_track->Spur(i).bridges) { lay(m_track->SpurTrack(i), a, b, styleOf(i, j++), nullptr); ++others; }
        }
        for (int k = 0; k < int(m_transit.size()); ++k)
        {
            int j = 0;
            for (const auto& [a, b] : m_transit[k].spec.bridges) { lay(*m_transit[k].track, a, b, styleOf(1000 + k, j++), nullptr); ++others; }
        }
        AZ_Printf("IronHorizon", "Bridges: %d on the main, %d on the spurs and transit lines, %d spans, %d supports; "
            "girder %d, truss %d, steel %d, timber %d, arch %d, box %d, through %d, deck truss %d",
            BD::BridgeCount, others, spans, supports, counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], counts[6], counts[7]);
    }

    void TestLineComponent::LayTerminal()
    {
        m_terminalTracks.clear();
        m_tables.clear();
        for (const TerminalSite& site : s_terminals)
        {
            const int k = SpurNamed(site.lead);
            if (k < 0) continue;
            // the lead's own line: where it meets the pit, so the table and the roundhouses face it
            const Sim::TrackSpline& t = m_track->SpurTrack(k);
            const AZ::Vector3 c(site.x, site.y, 0.0f);
            double pit = t.Length();
            for (double d = 0.0; d < t.Length(); d += 0.5)
            {
                AZ::Vector3 q = V(t.At(d).position) - c;
                q.SetZ(0);
                if (q.GetLength() < 18.29f + 0.1f) { pit = d; break; }
            }
            const AZ::Vector3 in = V(t.At(AZ::GetMax(0.0, pit - 10.0)).position);
            const float lead = std::atan2(in.GetY() - site.y, in.GetX() - site.x);
            LayTerminalAt(AZ::Vector3(site.x, site.y, float(t.At(pit).position.z)), lead, k, pit);
        }
    }

    void TestLineComponent::LayTerminalAt(const AZ::Vector3& centre, float lead, int spur, double pitIn)
    {
        TableView table;
        table.spur = spur;
        table.centre = centre;
        table.lead = lead;
        table.pitIn = pitIn;
        table.stops.push_back(0.0f);
        // A 120 ft turntable on its terrace, two seven-stall roundhouses fanned round it, a paved track into every stall
        // with an engine standing on it, and the lead out to the yard. Stalls are 7.5 degrees apart
        // (Tools/make_terminal.py STALL_ANGLE).
        const float stall = AZ::DegToRad(7.5f);
        const float ttR = 18.29f;
        auto model = [](const char* name)
        {
            AZStd::string l(name);
            AZStd::to_lower(l.begin(), l.end());
            return AZStd::string::format("assets/models/terminal/%s/%s.fbx.azmodel", l.c_str(), l.c_str());
        };
        auto at = [&centre](float angle, float r, float z = 0.0f)
        {
            return centre + AZ::Vector3(std::cos(angle) * r, std::sin(angle) * r, z);
        };
        auto turned = [&centre](float angle)
        {
            return AZ::Transform::CreateFromQuaternionAndTranslation(AZ::Quaternion::CreateRotationZ(angle), centre);
        };
        const Sim::TrackPreset* street = Sim::FindPreset("street");
        const Sim::TrackPreset* yard = Sim::FindPreset("yard");
        auto lay = [&](const AZ::Vector3& a, const AZ::Vector3& b, const Sim::TrackPreset* kind, int bed = 1)
        {
            m_terminalTracks.push_back(AZStd::make_unique<Sim::TrackSpline>(std::vector<Sim::Vec3>{
                {a.GetX(), a.GetY(), a.GetZ()}, {(a.GetX() + b.GetX()) * 0.5, (a.GetY() + b.GetY()) * 0.5, (a.GetZ() + b.GetZ()) * 0.5},
                {b.GetX(), b.GetY(), b.GetZ()}}));
            const Sim::TrackSpline& t = *m_terminalTracks.back();
            LayTrack(t, 0.0, t.Length(), kind ? kind->spec : m_plan.main, m_trackPieces, bed);
            return t.Length();
        };

        // the turntable, lined for the lead (northwest: the engine terminal lead, Tools/make_line.py spurs, comes in from
        // the yard's west end), its bridge's rails on it
        m_trackQueue.push_back({model("TurntablePit"), "assets/materials/terminalconcrete.azmaterial", turned(0.0f)});
        const size_t liveFrom = m_trackQueue.size();
        m_trackQueue.push_back({model("TurntableBridge"), "assets/materials/turntablesteel.azmaterial", turned(lead)});
        m_trackQueue.push_back({model("TurntableCab"), "assets/materials/terminalglass.azmaterial", turned(lead)});
        lay(at(lead + AZ::Constants::Pi, ttR - 0.3f), at(lead, ttR - 0.3f), yard, 2);   // rails on the bridge's own ties
        for (size_t i = liveFrom; i < m_trackQueue.size(); ++i)
        {
            // the bridge, its cab and its rails turn with the table
            m_trackQueue[i].live = m_liveCount++;
            table.parts.push_back({m_trackQueue[i].live, m_trackQueue[i].tm});
        }

        // two roundhouses: seven stalls each, fanned to the south-west and the south-east
        int engines = 0;
        for (const float first : {lead + AZ::DegToRad(65.0f), lead + AZ::DegToRad(150.0f)})
        {
            for (int k = 0; k < 7; ++k)
            {
                const float a = first + k * stall;
                const AZ::Transform tm = turned(a);
                m_trackQueue.push_back({model("StallBrick"), "assets/materials/terminalbrick.azmaterial", tm});
                m_trackQueue.push_back({model("StallRoof"), "assets/materials/terminalroof.azmaterial", tm});
                m_trackQueue.push_back({model("StallWindows"), "assets/materials/terminalglass.azmaterial", tm});
                m_trackQueue.push_back({model("StallDoors"), "assets/materials/terminaldoors.azmaterial", tm});
                m_trackQueue.push_back({model("StallDoorIron"), "assets/materials/turntablesteel.azmaterial", tm});
                m_trackQueue.push_back({model("StallFloor"), "assets/materials/terminalconcrete.azmaterial", tm});
                if (k == 6) m_trackQueue.push_back({model("StallEndWall"), "assets/materials/terminalbrick.azmaterial", tm});
                lay(at(a, ttR + 0.1f), at(a, 84.0f), street);   // to the back wall (174 ft stalls, Dec 5)
                // the stall straight across the table from the lead: the lead runs on into it and your engines start
                // there (Dec 5), so no engine is drawn standing in it
                const float across = lead + AZ::Constants::Pi;
                if (std::fabs(std::remainder(a - across, AZ::Constants::TwoPi)) < 0.01f)
                    continue;                    // (stop 0: lined for the lead, the table's far end faces this stall)
                if (k % 3 == 1)
                {
                    // an empty stall the table can turn to (Dec 5): the table's far end faces it at this turn
                    table.stops.push_back(float(std::remainder(a - across, AZ::Constants::TwoPi)));
                    continue;
                }
                // an engine in the stall, nose in, its middle 13 m inside the doors: road diesels and the big steamer
                const AZ::Transform loco = AZ::Transform::CreateFromQuaternionAndTranslation(AZ::Quaternion::CreateRotationZ(a), at(a, 33.0f + 13.0f));
                auto part = [&](const char* name, const char* material, float x)
                {
                    m_trackQueue.push_back({AZStd::string::format("assets/models/stock/%s/%s.fbx.azmodel", name, name),
                        AZStd::string::format("assets/materials/%s.azmaterial", material), loco * AZ::Transform::CreateTranslation(AZ::Vector3(x, 0, 0))});
                };
                // the roster's own engines (Tools/roster) take the stalls in turn when they're here
                // the whole roster's engines take the stalls in turn (Dec 5: 40 diesels, 40 steam, 40 electrics)
                static AZStd::vector<AZStd::string> have;
                if (have.empty())
                {
                    for (const AZStd::string& id : Content::List())
                    {
                        if (id.find("ih_") != 0 || id.find("_tender") != AZStd::string::npos) continue;
                        auto it = m_content.find(id);
                        if (it == m_content.end()) it = m_content.emplace(id, Content::Load(id)).first;
                        if (it->second.valid && it->second.kind == "engine") have.push_back(id);
                    }
                }
                const int stallNo = engines;
                if (!have.empty() && stallNo % 4 != 3)
                {
                    const AZStd::string& id = have[size_t(stallNo * 13 + int(std::fabs(centre.GetX()))) % have.size()];
                    auto it = m_content.find(id);
                    if (it == m_content.end()) it = m_content.emplace(id, Content::Load(id)).first;
                    for (const Content::Part& cp : it->second.parts)
                        m_trackQueue.push_back({cp.ModelAsset(id), cp.MaterialAsset(id), loco * AZ::Transform::CreateTranslation(cp.pivot)});
                }
                else if ((k + (first > 4.0f ? 1 : 0)) % 3 == 2)
                {
                    for (const char* n : {"steambody", "steamsmokebox", "steamrods", "steamglass"}) part(n, n, 0.0f);
                }
                else
                {
                    for (const char* n : {"dieselbody", "dieselstripe", "dieselframe", "dieselgrille", "dieselglass"}) part(n, n, 0.0f);
                    part("dieseltruck", "stocktruck", 7.1f);
                    part("dieseltruck", "stocktruck", -7.1f);
                }
                ++engines;
            }
        }
        AZ_Printf("IronHorizon", "Engine terminal: turntable, 2 roundhouses, %d engines, %d stalls to turn to", engines, int(table.stops.size()) - 1);
        if (spur >= 0) m_tables.push_back(AZStd::move(table));
    }

    void TestLineComponent::ShowSwitchTargets()
    {
        // the stands' targets turn with the points (face-on to the trains when lined for the siding)
        if (!m_trackRender || !m_trackRender->fp) return;
        for (const auto& [index, handle] : m_trackRender->targets)
        {
            if (index < 0 || index >= int(m_switchTargets.size()) || handle >= m_trackRender->handles.size()) continue;
            const SwitchTarget& t = m_switchTargets[index];
            m_trackRender->fp->SetTransform(m_trackRender->handles[handle], SwitchLined(t.siding) ? t.reversed : t.normal);
        }
    }

    void TestLineComponent::ClearTrack()
    {
        if (m_trackRender && m_trackRender->fp)
        {
            for (auto& h : m_trackRender->handles) m_trackRender->fp->ReleaseMesh(h);
            for (size_t i = 0; i < m_trackRender->streamHandles.size(); ++i)
                if (m_trackRender->streamOn[i] == 1) m_trackRender->fp->ReleaseMesh(m_trackRender->streamHandles[i]);
        }
        if (m_trackRender)
        {
            m_trackRender->handles.clear(); m_trackRender->targets.clear(); m_trackRender->live.clear();
            m_trackRender->stream.clear(); m_trackRender->streamHandles.clear(); m_trackRender->streamOn.clear();
            m_trackRender->cells.clear(); m_trackRender->cellOn.clear(); m_trackRender->on = 0;
        }
        m_trackQueue.clear();
        m_switchTargets.clear();
        m_switchPoints.clear();
        m_crossingViews.clear();
        m_detectors.clear();
        m_liveCount = 0;
    }

    void TestLineComponent::PlaceTrackPieces()
    {
        if (m_trackQueue.empty()) { StreamTrack(); return; }
        if (!m_trackRender) m_trackRender = AZStd::make_shared<TrackRender>();
        TrackRender& r = *m_trackRender;
        if (!r.fp)
        {
            AZ::RPI::Scene* scene = AZ::RPI::Scene::GetSceneForEntityId(GetEntityId());
            r.fp = scene ? scene->GetFeatureProcessor<AZ::Render::MeshFeatureProcessorInterface>() : nullptr;
            if (!r.fp) return;
        }
        // load each model and material once; a piece goes in once both are ready (up to a couple of thousand a frame)
        AZStd::vector<TrackPiece> waiting;
        int placed = 0;
        for (TrackPiece& piece : m_trackQueue)
        {
            if (piece.target < 0 && piece.live < 0)
            {
                // a plain piece: into the stream (drawn when the camera comes near)
                const AZ::Vector3 at = piece.tm.GetTranslation();
                r.cells[TrackRender::Cell(at.GetX(), at.GetY())].push_back(int(r.stream.size()));
                r.stream.push_back(AZStd::move(piece));
                r.streamHandles.emplace_back();
                r.streamOn.push_back(0);
                continue;
            }
            if (placed >= 2000) { waiting.push_back(AZStd::move(piece)); continue; }
            auto mit = r.models.find(piece.model);
            if (mit == r.models.end())
            {
                const AZ::Data::AssetId id = Find(piece.model.c_str());
                mit = r.models.emplace(piece.model, id.IsValid()
                    ? AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad)
                    : AZ::Data::Asset<AZ::RPI::ModelAsset>()).first;
            }
            auto ait = r.materials.find(piece.material);
            if (ait == r.materials.end())
            {
                const AZ::Data::AssetId id = Find(piece.material.c_str());
                ait = r.materials.emplace(piece.material, id.IsValid()
                    ? AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::MaterialAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad)
                    : AZ::Data::Asset<AZ::RPI::MaterialAsset>()).first;
            }
            if (!mit->second.GetId().IsValid() || !ait->second.GetId().IsValid()) continue;   // not built: dropped
            if (!mit->second.IsReady() || !ait->second.IsReady()) { waiting.push_back(AZStd::move(piece)); continue; }
            const auto material = AZ::RPI::Material::FindOrCreate(ait->second);
            if (!material) continue;
            AZ::Render::MeshHandleDescriptor desc(mit->second, material);
            desc.m_isRayTracingEnabled = false;
            auto handle = r.fp->AcquireMesh(desc);
            r.fp->SetTransform(handle, piece.tm, piece.scale);
            if (piece.target >= 0 && piece.target < int(m_switchTargets.size())) r.targets[piece.target] = r.handles.size();
            if (piece.live >= 0)
            {
                r.live[piece.live] = r.handles.size();
                if (piece.material.find("crossinglamplit") != AZStd::string::npos) r.fp->SetVisible(handle, false);
            }
            r.handles.push_back(AZStd::move(handle));
            ++placed;
        }
        m_trackQueue.swap(waiting);
        if (m_trackQueue.empty())
            AZ_Printf("IronHorizon", "Track: %zu moving and lit pieces drawn, %zu pieces streamed in %zu cells", r.handles.size(), r.stream.size(), r.cells.size());
        r.nextCheck = 0.0;
        StreamTrack();
    }

    void TestLineComponent::StreamTrack()
    {
        if (!m_trackRender || !m_trackRender->fp || m_trackRender->stream.empty()) return;
        TrackRender& r = *m_trackRender;
        if (m_time < r.nextCheck) return;
        r.nextCheck = m_time + 0.25;
        const AZ::Vector3 cam = m_streamCamera;
        const float cs = TrackRender::StreamCell;
        const auto cellCentre = [cs](int64_t key)
        {
            const int32_t cx = int32_t(uint32_t(key & 0xffffffffu)), cy = int32_t(key >> 32);
            return AZ::Vector2((float(cx) + 0.5f) * cs, (float(cy) + 0.5f) * cs);
        };
        int budget = 1500;   // meshes taken up a frame at most (the rest next time round)
        size_t released = 0;
        for (auto& [key, idx] : r.cells)
        {
            const AZ::Vector2 c = cellCentre(key);
            const float d = AZ::Vector2(c.GetX() - cam.GetX(), c.GetY() - cam.GetY()).GetLength();
            bool& shown = r.cellOn[key];
            if (d > TrackRender::StreamKeep && shown)
            {
                for (int i : idx)
                    if (r.streamOn[i] == 1) { r.fp->ReleaseMesh(r.streamHandles[i]); r.streamOn[i] = 0; --r.on; ++released; }
                shown = false;
            }
            else if (d < TrackRender::StreamReach && !shown && budget > 0)
            {
                bool all = true;
                for (int i : idx)
                {
                    if (r.streamOn[i]) continue;
                    if (budget <= 0) { all = false; break; }
                    TrackPiece& piece = r.stream[i];
                    auto mit = r.models.find(piece.model);
                    if (mit == r.models.end())
                    {
                        const AZ::Data::AssetId id = Find(piece.model.c_str());
                        mit = r.models.emplace(piece.model, id.IsValid()
                            ? AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::ModelAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad)
                            : AZ::Data::Asset<AZ::RPI::ModelAsset>()).first;
                    }
                    auto ait = r.materials.find(piece.material);
                    if (ait == r.materials.end())
                    {
                        const AZ::Data::AssetId id = Find(piece.material.c_str());
                        ait = r.materials.emplace(piece.material, id.IsValid()
                            ? AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::MaterialAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad)
                            : AZ::Data::Asset<AZ::RPI::MaterialAsset>()).first;
                    }
                    if (!mit->second.GetId().IsValid() || !ait->second.GetId().IsValid()) { r.streamOn[i] = 2; continue; }   // not built: never
                    if (!mit->second.IsReady() || !ait->second.IsReady()) { all = false; continue; }
                    const auto material = AZ::RPI::Material::FindOrCreate(ait->second);
                    if (!material) { r.streamOn[i] = 2; continue; }
                    AZ::Render::MeshHandleDescriptor desc(mit->second, material);
                    desc.m_isRayTracingEnabled = false;
                    r.streamHandles[i] = r.fp->AcquireMesh(desc);
                    r.fp->SetTransform(r.streamHandles[i], piece.tm, piece.scale);
                    r.streamOn[i] = 1;
                    ++r.on;
                    --budget;
                }
                if (all) shown = true;
            }
        }
        (void)released;
    }

    void TestLineComponent::PostSpeedBoards()
    {
        // A speed board where each limit starts, for each way, on the engineer's right (Dec 4: the limits come from
        // the track's class and its curves, Sim::PostedSpeeds; Tools/make_signs.py has a board for every 5 mph)
        auto destroy = [](AZ::Entity* e)
        {
            if (e) AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, e->GetId());
        };
        for (AZ::Entity* e : m_speedBoards) destroy(e);
        m_speedBoards.clear();
        auto place = [this](double metres, bool westbound, int mph)
        {
            const Sim::TrackPoint p = m_geometry->Main().At(AZ::GetClamp(metres, 0.0, m_geometry->Main().Length()));
            AZ::Vector3 forward = V(p.forward);
            forward.SetZ(0);
            forward.Normalize();
            if (westbound) forward = -forward;
            const AZ::Vector3 right = forward.Cross(AZ::Vector3::CreateAxisZ()).GetNormalized();
            const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(Frame(forward, AZ::Vector3::CreateAxisZ()),
                V(p.position) + right * 3.6f - AZ::Vector3(0, 0, 0.2f));
            const AZStd::pair<const char*, AZStd::string> parts[2] = {
                {"assets/models/signs/speedboardpost/speedboardpost.fbx.azmodel", "assets/materials/signpost.azmaterial"},
                {"assets/models/signs/speedboard/speedboard.fbx.azmodel", AZStd::string::format("assets/materials/speedboard%d.azmaterial", mph)}};
            for (const auto& [model, material] : parts)
            {
                if (AZ::Entity* e = Spawn("Sign", model, material.c_str()))
                {
                    AZ::TransformBus::Event(e->GetId(), &AZ::TransformBus::Events::SetWorldTM, tm);
                    m_speedBoards.push_back(e);
                }
            }
        };
        for (size_t i = 0; i + 1 < m_zones.size(); ++i)
        {
            const double at = m_zones[i].to;
            place(at, false, int(m_zones[i + 1].mph));   // eastbound: the limit it's coming into
            place(at, true, int(m_zones[i].mph));        // westbound
        }
        AZ_Printf("IronHorizon", "Speed boards: %zu zones", m_zones.size());
    }

    void TestLineComponent::BuildSignals()
    {
        // The railway's signals: at every block boundary, one facing each way, on the engineer's (right-hand) side of
        // the track for that direction; at a siding, the one on the siding's side stands beside the siding.
        m_geometry = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings(), Sim::TestLineSpurs());
        m_railway = AZStd::make_unique<Sim::Railway>(*m_geometry, 2400.0);
        static const float lensHeights[3] = {5.82f, 5.52f, 5.22f};  // green, yellow, red
        for (const Sim::Railway::SignalInfo& sig : m_railway->Signals())
        {
            const Sim::TrackPoint p = m_geometry->Main().At(sig.main);
            AZ::Vector3 forward = V(p.forward);
            forward.SetZ(0);
            forward.Normalize();
            if (sig.westbound) forward = -forward;
            const AZ::Vector3 right = forward.Cross(AZ::Vector3::CreateAxisZ()).GetNormalized();
            float outward = 3.4f;
            if (sig.zoneSiding >= 0)
            {
                // a siding on this side: stand beside it instead
                const double offset = m_geometry->Siding(sig.zoneSiding).offset;  // + is left of eastbound
                const bool sidingOnRight = sig.westbound ? offset > 0 : offset < 0;
                if (sidingOnRight) outward += float(std::fabs(offset));
            }
            const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(Frame(forward, AZ::Vector3::CreateAxisZ()),
                V(p.position) + right * outward - AZ::Vector3(0, 0, 0.2f));
            if (AZ::Entity* mast = Spawn("Signal", "assets/models/signals/signalmast/signalmast.fbx.azmodel", "assets/materials/signalmast.azmaterial"))
            {
                AZ::TransformBus::Event(mast->GetId(), &AZ::TransformBus::Events::SetWorldTM, tm);
                m_world.push_back(mast);
            }
            SignalView view;
            for (int k = 0; k < 3; ++k)
            {
                view.lamps[k] = Spawn("Lens", "assets/models/signals/signallamp/signallamp.fbx.azmodel", "assets/materials/signaldark.azmaterial");
                if (view.lamps[k])
                {
                    AZ::Transform lens = tm;
                    lens.SetTranslation(tm.TransformPoint(AZ::Vector3(0, 0, lensHeights[k])));
                    AZ::TransformBus::Event(view.lamps[k]->GetId(), &AZ::TransformBus::Events::SetWorldTM, lens);
                }
            }
            m_signalViews.push_back(view);
        }
        AZ_Printf("IronHorizon", "Signals: %zu", m_signalViews.size());
        BuildIndustries();
        // the lineside signs (Dec 4: "realism"; Tools/make_signs.py): the speed boards (PostSpeedBoards), and a milepost
        // every mile, numbered both ways
        {
            const double end = m_geometry->Length() / MetresPerMile;
            auto place = [&](double metres, bool westbound, float outward, const char* post, const char* postMat, const char* face,
                             const AZStd::string& faceMat)
            {
                const Sim::TrackPoint p = m_geometry->Main().At(AZ::GetClamp(metres, 0.0, m_geometry->Main().Length()));
                AZ::Vector3 forward = V(p.forward);
                forward.SetZ(0);
                forward.Normalize();
                if (westbound) forward = -forward;
                const AZ::Vector3 right = forward.Cross(AZ::Vector3::CreateAxisZ()).GetNormalized();
                const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(Frame(forward, AZ::Vector3::CreateAxisZ()),
                    V(p.position) + right * outward - AZ::Vector3(0, 0, 0.2f));
                for (const auto& [model, material] : {AZStd::pair<const char*, AZStd::string>{post, postMat}, {face, faceMat}})
                {
                    if (!model) continue;
                    if (AZ::Entity* e = Spawn("Sign", model, material.c_str()))
                    {
                        AZ::TransformBus::Event(e->GetId(), &AZ::TransformBus::Events::SetWorldTM, tm);
                        m_world.push_back(e);
                    }
                }
            };
            PostSpeedBoards();
            int posts = 0;
            for (int mile = 0; mile <= int(end) && mile <= 25; ++mile)
            {
                const AZStd::string mat = AZStd::string::format("assets/materials/milepost%d.azmaterial", mile);
                place(mile * MetresPerMile, false, 4.2f, "assets/models/signs/milepostpost/milepostpost.fbx.azmodel", "assets/materials/signpost.azmaterial",
                      "assets/models/signs/milepost/milepost.fbx.azmodel", mat);
                // the same post's other face, for the trains coming the other way (on their left)
                place(mile * MetresPerMile, true, -4.2f, nullptr, "", "assets/models/signs/milepost/milepost.fbx.azmodel", mat);
                ++posts;
            }
            AZ_Printf("IronHorizon", "Signs: %d mileposts", posts);
        }
    }

    void TestLineComponent::ShowSignals()
    {
        static const char* lit[3] = {"assets/materials/signalgreen.azmaterial", "assets/materials/signalyellow.azmaterial",
                                     "assets/materials/signalred.azmaterial"};
        const std::vector<Sim::Railway::SignalInfo> signals = m_railway->Signals();
        for (size_t i = 0; i < signals.size() && i < m_signalViews.size(); ++i)
        {
            // which lens: green for Clear, yellow for Approach, red for Stop
            const Sim::Aspect a = signals[i].aspect;
            const int lens = a == Sim::Aspect::Clear ? 0 : (a == Sim::Aspect::Approach ? 1 : 2);
            SignalView& view = m_signalViews[i];
            if (view.shown == lens) continue;
            for (int k = 0; k < 3; ++k)
            {
                if (!view.lamps[k]) continue;
                AZ::Render::MaterialComponentRequestBus::Event(view.lamps[k]->GetId(),
                    &AZ::Render::MaterialComponentRequests::SetMaterialAssetIdOnDefaultSlot,
                    Find(k == lens ? lit[k] : "assets/materials/signaldark.azmaterial"));
            }
            view.shown = lens;
        }
    }

    bool TestLineComponent::SwitchLined(int sw) const
    {
        if (sw >= 0) return sw < m_track->SidingCount() && m_track->Lined(sw);
        const int k = -2 - sw;
        return k >= 0 && k < m_track->SpurCount() && m_track->SpurLined(k);
    }

    double TestLineComponent::SwitchFrom(int sw) const
    {
        if (sw >= 0) return m_track->RouteFrom(sw);
        const int k = -2 - sw;
        double f = m_track->SpurRouteFrom(k);
        // on the loop, a spur's switch behind the train is still ahead of it, round the loop
        if (m_track->RouteClosed() && f < m_train->HeadPosition() - 1.0) f += m_track->Length();
        return f;
    }

    const char* TestLineComponent::SwitchName(int sw) const
    {
        return sw >= 0 ? m_track->Siding(sw).name : m_track->Spur(-2 - sw).name;
    }

    int TestLineComponent::NextSwitch() const
    {
        // the nearest switch whose points are ahead of the train (or that the train is on)
        int best = -1;
        double bestAt = 1e12;
        const double head = m_train->HeadPosition();
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            const double from = m_track->RouteFrom(i), to = m_track->RouteTo(i);
            if (to < head - 1.0) continue;
            if (from < bestAt) { best = i; bestAt = from; }
        }
        for (int k = 0; k < m_track->SpurCount(); ++k)
        {
            const int sw = -2 - k;
            const double from = SwitchFrom(sw), to = m_track->SpurLined(k) ? m_track->SpurRouteTo(k) : from;
            if (to < head - 1.0) continue;
            if (from < bestAt) { best = sw; bestAt = from; }
        }
        return best;
    }

    void TestLineComponent::ThrowNextSwitch()
    {
        const int i = NextSwitch();
        if (i == -1)
        {
            m_message = "No switch ahead";
            m_messageUntil = m_time + 3;
            return;
        }
        if (i <= -2)
        {
            // a spur's switch (the engine terminal lead). The points won't move with a train on them or anywhere on the
            // spur; lined from beyond it round the loop, the route keeps a whole lap ahead of the spur.
            const int k = -2 - i;
            const Sim::SpurSpec& sp = m_track->Spur(k);
            const bool lined = m_track->SpurLined(k);
            const double f = m_track->SpurRouteFrom(k);
            const double lo = AZ::GetMin(m_train->HeadPosition(), m_train->TailPosition());
            const double hi = AZ::GetMax(m_train->HeadPosition(), m_train->TailPosition());
            const double zone = 45.0;    // the points to past the turnout's long ties
            const bool before = hi < f - 5.0;
            const bool past = !lined && m_track->RouteClosed() && lo > f + zone;
            bool aiOn = false;
            auto near = [&](double a, double b) { return AZ::GetMax(a, b) > sp.from - 5.0 && AZ::GetMin(a, b) < sp.from + zone; };
            if (m_ai)
            {
                const double l = m_aiRoute->Length();
                aiOn = near(m_aiRoute->Locate(l - m_ai->HeadPosition()).main, m_aiRoute->Locate(l - m_ai->TailPosition()).main);
            }
            for (auto& cut : m_cuts)
            {
                if (cut->train->Cars().empty()) continue;
                const auto a = cut->route->Locate(cut->train->HeadPosition()), b = cut->route->Locate(cut->train->TailPosition());
                aiOn = aiOn || a.spur == k || b.spur == k || near(a.main, b.main);
            }
            if (aiOn || (!before && !past))
            {
                m_message = AZStd::string::format("%s: %s", sp.name, lined && !aiOn ? "the train is on the spur" : "the train is on the switch");
                m_messageUntil = m_time + 3;
                return;
            }
            m_track->LineSpur(k, !lined, past);
            ShowSwitchTargets();
            m_message = AZStd::string::format("%s: lined for the %s", sp.name, lined ? "main" : "spur");
            m_messageUntil = m_time + 3;
            return;
        }
        // Like a real interlock: the points won't move with a train standing on them.
        const double from = m_track->RouteFrom(i) - 5.0, to = m_track->RouteTo(i) + 5.0;
        const bool before = m_train->HeadPosition() < from;
        const bool past = m_train->TailPosition() > to;
        // the westbound freight, by main-line distance along its own route
        bool aiOn = false;
        if (m_ai)
        {
            const double l = m_aiRoute->Length();
            const double a = m_aiRoute->Locate(l - m_ai->HeadPosition()).main, b = m_aiRoute->Locate(l - m_ai->TailPosition()).main;
            const double lo = AZ::GetMin(a, b), hi = AZ::GetMax(a, b);
            const Sim::SidingSpec& spec = m_track->Siding(i);
            aiOn = hi > spec.from - 5.0 && lo < spec.to + 5.0;
        }
        for (auto& cut : m_cuts)
        {
            if (cut->train->Cars().empty()) continue;
            const double a = cut->route->Locate(cut->train->HeadPosition()).main, b = cut->route->Locate(cut->train->TailPosition()).main;
            const Sim::SidingSpec& spec = m_track->Siding(i);
            aiOn = aiOn || (AZ::GetMax(a, b) > spec.from - 5.0 && AZ::GetMin(a, b) < spec.to + 5.0);
        }
        if (aiOn || (!before && !past))
        {
            m_message = AZStd::string::format("%s: the train is on the switch", m_track->Siding(i).name);
            m_messageUntil = m_time + 3;
            return;
        }
        const bool siding = !m_track->Lined(i);
        const double change = m_track->Line(i, siding);
        ShowSwitchTargets();
        if (past)
        {
            m_train->Shift(change);
        }

        m_message = AZStd::string::format("%s: lined for the %s", m_track->Siding(i).name, siding ? "siding" : "main");
        m_messageUntil = m_time + 3;
    }

    void TestLineComponent::ClearTrain()
    {
        auto destroy = [](AZ::Entity* e)
        {
            if (e)
            {
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, e->GetId());
            }
        };
        (void)destroy;
        DestroyConsist(m_cars);
        m_train.reset();
    }

    void TestLineComponent::BuildTrain(double headAt)
    {
        ClearTrain();
        m_train = AZStd::make_unique<Sim::Train>(*m_track);
        if (m_power == Power::Content)
        {
            // copies: loading the tender can grow the cache and move what an iterator pointed at
            auto load = [this](const AZStd::string& id) -> Content::Vehicle
            {
                auto found = m_content.find(id);
                if (found == m_content.end()) found = m_content.emplace(id, Content::Load(id)).first;
                return found->second;
            };
            const Content::Vehicle engineVehicle = load(m_contentId);
            const Content::Vehicle tenderVehicle = engineVehicle.valid && !engineVehicle.tender.empty() ? load(engineVehicle.tender) : Content::Vehicle{};
            AZ_Printf("IronHorizon", "content engine %s: %s, tender %s: %s", m_contentId.c_str(), engineVehicle.valid ? "ok" : "not found",
                engineVehicle.tender.c_str(), tenderVehicle.valid ? "ok" : "none");
            if (engineVehicle.valid && engineVehicle.engineType == "steam" && tenderVehicle.valid)
            {
                // a steam engine with its own tender: our steam physics, its own size and weight
                Sim::CarSpec engine = Content::CarSpecFor(engineVehicle);
                Sim::CarSpec tenderSpec = Content::CarSpecFor(tenderVehicle);
                tenderSpec.emptyMass = Sim::SteamTender().emptyMass;   // and coal and water as ours carries
                tenderSpec.loadMass = Sim::SteamTender().loadMass;
                tenderSpec.axles = Sim::SteamTender().axles;
                m_train->AddSteamLocomotive(engine, Sim::ArticulatedSteamSpec(), tenderSpec);
            }
            else if (engineVehicle.valid)
            {
                for (int e = 0; e < m_engines; ++e) m_train->AddLocomotive(Content::CarSpecFor(engineVehicle), Content::LocomotiveSpecFor(engineVehicle));
            }
            else
            {
                m_power = Power::Diesel;
                for (int e = 0; e < m_engines; ++e) m_train->AddLocomotive(Sim::SixAxleDiesel(), Sim::SixAxleDieselPower());
            }
        }
        else if (m_power == Power::Steam)
        {
            m_train->AddSteamLocomotive(Sim::ArticulatedSteam(), Sim::ArticulatedSteamSpec(), Sim::SteamTender());
        }
        else
        {
            // Dec 4, the owner: "Add a second engine to the front": diesels run in multiple, every unit on the one throttle
            for (int e = 0; e < m_engines; ++e) m_train->AddLocomotive(Sim::SixAxleDiesel(), Sim::SixAxleDieselPower());
        }
        const int cars = 14;
        // the roster's own cars (Tools/roster) when they're here: a mixed freight, loaded to 286,000 lb a car, and a
        // caboose on the end; otherwise the simple built-in cars
        static const char* const mixed[] = {"ih_box60", "ih_hop3", "ih_tank30", "ih_box50", "ih_gon52", "ih_hop3", "ih_tank30"};
        AZStd::vector<AZStd::string> have;
        const AZStd::vector<AZStd::string> list = Content::List();
        for (const char* id : mixed)
            if (AZStd::find(list.begin(), list.end(), AZStd::string(id)) != list.end()) have.push_back(id);
        const bool caboose = AZStd::find(list.begin(), list.end(), AZStd::string("ih_cab")) != list.end();
        auto rosterCar = [this](const AZStd::string& id, bool loaded)
        {
            auto it = m_content.find(id);
            if (it == m_content.end()) it = m_content.emplace(id, Content::Load(id)).first;
            Sim::CarSpec spec = Content::CarSpecFor(it->second);
            spec.capacity = AZ::GetMax(0.0, 129700.0 - spec.emptyMass);
            spec.loadMass = loaded ? spec.capacity : 0.0;
            spec.kind = Sim::CarKindOfId(id.c_str());
            const Sim::Cargo aboard = Sim::DefaultCargo(spec.kind);
            if (loaded && aboard != Sim::Cargo::Count) { spec.cargo = int(aboard); spec.loadedX = -5000.0; spec.loadedY = 0.0; }
            return spec;
        };
        for (int i = 0; i < cars; ++i)
        {
            if (!have.empty())
            {
                if (caboose && i == cars - 1)
                {
                    Sim::CarSpec cab = rosterCar("ih_cab", false);
                    cab.capacity = 0;
                    m_train->AddCar(cab);
                }
                else
                {
                    m_train->AddCar(rosterCar(have[i % have.size()], true));
                }
            }
            else
            {
                m_train->AddCar(i % 3 == 2 ? Sim::Boxcar(true) : Sim::CoveredHopper(true));
            }
        }
        m_train->PlaceAt(headAt);
        m_controls = Sim::Controls{};
        m_controls.headlight = true;
        m_lightsOn = !m_controls.headlight;  // so PlaceLights sets every lamp for the new engine

        SpawnConsist(*m_train, m_cars);
        PlaceTrain();
    }

    void TestLineComponent::SpawnConsist(const Sim::Train& train, AZStd::vector<CarView>& views)
    {
        auto pieces = [this](CarView& view, std::initializer_list<const char*> parts)
        {
            for (const char* part : parts)
            {
                view.body.push_back({Spawn(part, AZStd::string::format("assets/models/stock/%s/%s.fbx.azmodel", part, part).c_str(),
                    AZStd::string::format("assets/materials/%s.azmaterial", part).c_str())});
            }
        };
        for (const Sim::Train::Car& car : train.Cars())
        {
            CarView view;
            if (SpawnContent(car, view))
            {
                views.push_back(view);
                continue;
            }
            const char* truck = "freighttruck";
            if (car.steam)
            {
                // the 4-8-8-4's wheels are part of its own model; it rides as one long body on its drivers
                view.truckCentres = 16.0;
                pieces(view, {"steambody", "steamsmokebox", "steamrods", "steamglass"});
                view.smokebox = int(view.body.size()) - 3;   // our own 4-8-8-4's stack stands on its smokebox's front
                view.smokeboxOn = 0;
                view.ownStack = true;
                truck = nullptr;
            }
            else if (car.isTender)
            {
                view.truckCentres = 14.0;
                pieces(view, {"tenderbody"});
                truck = "tendertruck";
            }
            else if (car.isLocomotive)
            {
                view.truckCentres = 14.2;  // 46 ft 6 in
                pieces(view, {"dieselbody", "dieselstripe", "dieselframe", "dieselgrille", "dieselglass"});
                truck = "dieseltruck";
            }
            else if (car.spec.name.find("opper") != std::string::npos)
            {
                view.truckCentres = 12.6;
                pieces(view, {"hopperbody"});
            }
            else
            {
                view.truckCentres = 12.3;  // 40 ft 6 in
                pieces(view, {"boxcarbody"});
            }
            if (truck)
            {
                const AZStd::string model = AZStd::string::format("assets/models/stock/%s/%s.fbx.azmodel", truck, truck);
                view.frontTruck.entity = Spawn("Truck", model.c_str(), "assets/materials/stocktruck.azmaterial");
                view.rearTruck.entity = Spawn("Truck", model.c_str(), "assets/materials/stocktruck.azmaterial");
            }
            views.push_back(view);
        }
    }

    bool TestLineComponent::SpawnContent(const Sim::Train::Car& car, CarView& view)
    {
        // An imported vehicle (Tools/ihcontent): every part where its vehicle.json puts it. Trucks swivel under the body,
        // wheelsets ride on their truck and turn, the rest rides on the body.
        const std::string& name = car.spec.name;
        if (name.rfind(Content::Prefix, 0) != 0)
        {
            return false;
        }
        const AZStd::string id(name.substr(strlen(Content::Prefix)).c_str());
        auto it = m_content.find(id);
        if (it == m_content.end()) it = m_content.emplace(id, Content::Load(id)).first;
        const Content::Vehicle& v = it->second;
        if (!v.valid)
        {
            return false;
        }
        // the trucks' pivots: the front one ahead of the middle, the rear one behind (or the articulated engine's own)
        AZ::Vector3 frontPivot = AZ::Vector3::CreateZero(), rearPivot = AZ::Vector3::CreateZero();
        bool haveFront = false, haveRear = false;
        if (v.hasPivots)
        {
            frontPivot = AZ::Vector3(v.frontPivot, 0, 0);
            rearPivot = AZ::Vector3(v.rearPivot, 0, 0);
            haveFront = haveRear = true;
        }
        for (const Content::Part& p : v.parts)
        {
            if (p.kind != "truck" || v.hasPivots) continue;
            if (p.pivot.GetX() >= 0 && !haveFront) { frontPivot = p.pivot; haveFront = true; }
            if (p.pivot.GetX() < 0 && !haveRear) { rearPivot = p.pivot; haveRear = true; }
        }
        view.truckCentres = haveFront && haveRear ? double(frontPivot.GetX() - rearPivot.GetX()) : v.truckCentres;
        const float middle = haveFront && haveRear ? 0.5f * (frontPivot.GetX() + rearPivot.GetX()) : 0.0f;
        // the place along the vehicle a part swings with, if it rides a truck (or the front or rear pivot) and not the body
        auto truckAt = [&v](const Content::Part& p, float& at) -> bool
        {
            if (p.kind == "truck") { at = p.pivot.GetX(); return true; }
            if (p.truck.empty()) return false;
            if (v.hasPivots && (p.truck == "front" || p.truck == "rear"))
            {
                at = p.truck == "front" ? v.frontPivot : v.rearPivot;
                return true;
            }
            for (const Content::Part& t : v.parts)
                if (t.kind == "truck" && t.part == p.truck) { at = t.pivot.GetX(); return true; }
            return false;
        };
        for (const Content::Part& p : v.parts)
        {
            Piece piece;
            piece.entity = Spawn(p.part.c_str(), p.ModelAsset(v.id).c_str(), p.MaterialAsset(v.id).c_str());
            if (v.kind == "car" && (p.part == "coal" || p.fillDepth > 0))   // an open hopper's or gondola's heaped load
            {
                piece.fill = 1;
                piece.fillDepth = p.fillDepth > 0 ? p.fillDepth : 1.0f;
            }
            else if (v.kind == "car" && p.part == "load") piece.fill = 2;   // lumber or plate on a flatcar's deck
            const bool gear = p.kind == "rod" && (!p.crank.IsZero() || !p.motion.empty());
            piece.spinRadius = p.kind == "wheels" || gear ? AZ::GetMax(p.wheelRadius, 0.2f) : 0.0f;
            if (gear)
            {
                piece.crank = p.crank;
                piece.motion = p.motion == "link" ? 1 : p.motion == "slide" ? 2 : p.motion == "rock" ? 3 : 0;
                piece.axle = p.axle;
                piece.guide = p.guide;
                piece.centre = p.centre;
                piece.gain = p.gain;
                if (piece.motion == 0 && p.crank.IsZero()) piece.spinRadius = 0;
            }
            float at = 0;
            if (truckAt(p, at))
            {
                // placed from its truck's pivot on the rail: the truck itself at its pivot height, the rest around it
                piece.local = AZ::Transform::CreateTranslation(p.pivot - AZ::Vector3(at, 0.0f, 0.0f));
                (at >= middle ? view.front : view.rear).push_back(piece);
            }
            else
            {
                piece.local = AZ::Transform::CreateTranslation(p.pivot - AZ::Vector3(middle, 0.0f, 0.0f));
                if (p.part == "smokebox") { view.smokebox = int(view.body.size()); view.smokeboxOn = 0; }
                view.body.push_back(piece);
            }
            if (p.part == "smokebox" && truckAt(p, at) && at >= middle) { view.smokebox = int(view.front.size()) - 1; view.smokeboxOn = 1; }
        }
        return true;
    }

    void TestLineComponent::DestroyConsist(AZStd::vector<CarView>& views)
    {
        auto destroy = [](AZ::Entity* e)
        {
            if (e)
            {
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, e->GetId());
            }
        };
        for (CarView& car : views)
        {
            for (Piece& p : car.body) destroy(p.entity);
            for (Piece& p : car.front) destroy(p.entity);
            for (Piece& p : car.rear) destroy(p.entity);
            destroy(car.frontTruck.entity);
            destroy(car.rearTruck.entity);
        }
        views.clear();
    }

    void TestLineComponent::BuildShuttles()
    {
        for (auto& sh : m_shuttles) DestroyConsist(sh->views);
        m_shuttles.clear();
        const AZStd::vector<AZStd::string> list = Content::List();
        const auto have = [&list](const char* id) { return AZStd::find(list.begin(), list.end(), AZStd::string(id)) != list.end(); };
        const auto vehicle = [this](const AZStd::string& id) -> const Content::Vehicle&
        {
            auto it = m_content.find(id);
            if (it == m_content.end()) it = m_content.emplace(id, Content::Load(id)).first;
            return it->second;
        };
        // powered cars (a metro car, a streetcar, an EMU) pull with an electric motor's power per car
        const auto power = [](double kw, double kn)
        {
            Sim::LocomotiveSpec p = Sim::SixAxleDieselPower();
            p.power = kw * 1000.0;
            p.maxTractiveEffort = kn * 1000.0;
            p.autoSand = false;
            return p;
        };
        const auto add = [&](const Sim::Track& track, const char* name, bool loop, double limitMph, double stopEvery,
                             const AZStd::vector<AZStd::pair<const char*, bool>>& consist, double startAt)
        {
            auto sh = AZStd::make_unique<Shuttle>();
            sh->name = name;
            sh->track = &track;
            sh->loop = loop;
            sh->limit = limitMph / Mph;
            sh->stopEvery = stopEvery;
            sh->train = AZStd::make_unique<Sim::Train>(track);
            for (const auto& [id, powered] : consist)
            {
                if (!have(id)) return;   // not built on this PC yet: no train here
                const Content::Vehicle& v = vehicle(id);
                if (powered)
                {
                    const bool loco = v.kind == "engine";
                    sh->train->AddLocomotive(Content::CarSpecFor(v), loco ? Content::LocomotiveSpecFor(v) : power(600.0, 80.0));
                }
                else
                {
                    sh->train->AddCar(Content::CarSpecFor(v));
                }
            }
            sh->train->PlaceAt(0.0);
            const double length = std::fabs(sh->train->HeadPosition() - sh->train->TailPosition());
            sh->train->PlaceAt(AZ::GetClamp(startAt, length + 20.0, AZ::GetMax(length + 20.0, track.Length() - 20.0)));
            sh->nextStop = sh->train->HeadPosition() + stopEvery * 0.5;
            SpawnConsist(*sh->train, sh->views);
            PlaceCars(*sh->train, track, sh->views);
            m_shuttles.push_back(AZStd::move(sh));
        };
        // the transit lines: metros of four cars, commuter trains (a cab car, bilevels, an engine), single streetcars
        int n = 0;
        for (size_t ti = 0; ti < m_transit.size(); ++ti)
        {
            const TransitLine& tr = m_transit[ti];
            const size_t before = m_shuttles.size();
            const Sim::Track& t = *tr.track;
            const bool loop = tr.spec.closed;
            const double start = t.Length() * (0.15 + 0.13 * (n++ % 5));
            if (tr.spec.kind == 0)
            {
                const char* car = AZStd::string(tr.spec.name).find("Redrock") != AZStd::string::npos ? "ih_metro_rr" : "ih_metro_lk";
                add(t, tr.spec.name, loop, 55.0, 1300.0, {{car, true}, {car, true}, {car, true}, {car, true}}, start);
            }
            else if (tr.spec.kind == 1)
            {
                if (have("ih_emu") && AZStd::string(tr.spec.name).find("Copper") != AZStd::string::npos)
                    add(t, tr.spec.name, loop, 70.0, 3000.0, {{"ih_emu", true}, {"ih_emu", true}, {"ih_emu", true}}, start);
                else
                    add(t, tr.spec.name, loop, 70.0, 3200.0, {{"ih_bilevel_cab", false}, {"ih_bilevel", false}, {"ih_bilevel", false},
                                                              {"ih_bilevel", false}, {"ih_gs30", true}}, start);
            }
            else
            {
                add(t, tr.spec.name, loop, 25.0, 450.0, {{"ih_street", true}}, start);
            }
            if (m_shuttles.size() > before)
            {
                // it stops at its line's stations (Tools/make_stations.py), not every so far
                Shuttle& sh = *m_shuttles.back();
                sh.line = int(ti);
                sh.seats = int(sh.train->Cars().size()) * 80;
                for (int k = 0; k < Sim::StationData::Count; ++k)
                    if (Sim::StationData::Stations[k].line == int(ti)) sh.stops.push_back(Sim::StationData::Stations[k].along);
                AZStd::sort(sh.stops.begin(), sh.stops.end());
                sh.nextStop = NextStop(sh, sh.dir > 0 ? sh.train->HeadPosition() : sh.train->TailPosition());
            }
        }
        // the branches: a local freight working each of the longest freight branches, back and forth
        AZStd::vector<AZStd::pair<double, int>> branches;
        for (int i = 0; i < m_track->SpurCount(); ++i)
            if (m_track->Spur(i).kind == 0 && m_track->SpurTrack(i).Length() > 1800.0) branches.push_back({m_track->SpurTrack(i).Length(), i});
        AZStd::sort(branches.begin(), branches.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        static const char* const engines[] = {"ih_sd30", "ih_gs20", "ih_dc40w", "ih_gs30"};
        for (size_t k = 0; k < branches.size() && k < 6; ++k)
        {
            const int i = branches[k].second;
            const char* engine = engines[k % 4];
            add(m_track->SpurTrack(i), m_track->Spur(i).name, false, 25.0, 1e9,
                {{engine, true}, {"ih_box50", false}, {"ih_hop3", false}, {"ih_tank30", false}, {"ih_gon52", false}, {"ih_box60", false}},
                m_track->SpurTrack(i).Length() * 0.5);
        }
        AZ_Printf("IronHorizon", "Shuttles: %zu trains on the transit lines and branches", m_shuttles.size());
    }

    double TestLineComponent::NextStop(const Shuttle& sh, double front) const
    {
        // where its front stops for the next station ahead: the train's middle at the platform's middle
        if (sh.stops.empty()) return front + sh.dir * sh.stopEvery;
        const double L = sh.track->Length();
        const double half = 0.5 * std::fabs(sh.train->HeadPosition() - sh.train->TailPosition());
        double best = sh.dir * 1e12;
        for (const double a : sh.stops)
        {
            for (const double wrap : {-L, 0.0, L})
            {
                if (!sh.loop && wrap != 0.0) continue;
                const double target = a + wrap + sh.dir * half;
                if ((target - front) * sh.dir > 8.0 && (target - best) * sh.dir < 0.0) best = target;
            }
        }
        return best;
    }

    void TestLineComponent::StepShuttles(double dt)
    {
        // m/s² a transit train plans its stop with: under what its brakes give, since air brakes take a moment to
        // apply (Dec 5: at 0.6 the trains ran past their platforms and crept back to them for a minute)
        constexpr double Decel = 0.4;
        for (auto& shp : m_shuttles)
        {
            Shuttle& sh = *shp;
            Sim::Train& tr = *sh.train;
            const double L = sh.track->Length();
            const double v = tr.Speed();
            const double front = sh.dir > 0 ? tr.HeadPosition() : tr.TailPosition();
            double target = sh.limit;
            double brake = 0.0;
            if (sh.dwell > 0.0)
            {
                sh.dwell -= dt;
                target = 0.0;
                brake = 1.0;                     // held standing at the platform (on a grade too)
                if (sh.dwell <= 0.0)
                {
                    sh.nextStop = NextStop(sh, front);
                }
            }
            else
            {
                // the next place to stop: a station, or (end to end) the end of the line
                double stopAt = sh.nextStop;
                if (!sh.loop)
                {
                    const double end = sh.dir > 0 ? L - 25.0 : 25.0;
                    if ((end - stopAt) * sh.dir < 0.0) stopAt = end;
                }
                const double left = (stopAt - front) * sh.dir;
                target = AZ::GetMin(target, std::sqrt(2.0 * Decel * AZ::GetMax(0.0, left - 3.0)));
                if (left < 1.0 && std::fabs(v) > 0.3) brake = 1.0;     // at or past the mark: stop now
                if (left < 6.0 && std::fabs(v) < 0.3)
                {
                    const bool atEnd = !sh.loop && (sh.dir > 0 ? front > L - 40.0 : front < 40.0);
                    sh.dwell = atEnd ? 40.0 : 22.0;
                    ShuttleAtStop(sh, front);       // riders off and on, and the town sees a train call
                    if (atEnd) sh.dir = -sh.dir;    // and back the other way after a while
                    sh.nextStop = atEnd ? NextStop(sh, sh.dir > 0 ? tr.HeadPosition() : tr.TailPosition()) : front;
                }
            }
            const Sim::Controls c = sh.driver.Drive(tr, target * sh.dir, AZ::GetMax(brake, target <= 0.05 ? 0.6 : 0.0), dt);
            tr.Step(dt, c, m_weather);
            if (sh.loop)
            {
                const double lo = AZ::GetMin(tr.HeadPosition(), tr.TailPosition());
                const double hi = AZ::GetMax(tr.HeadPosition(), tr.TailPosition());
                if (lo > L + 30.0) { tr.Shift(-L); sh.nextStop -= L; }
                else if (hi < -30.0) { tr.Shift(L); sh.nextStop += L; }
            }
        }
    }

    void TestLineComponent::BuildAiTrain(double headAt)
    {
        DestroyConsist(m_aiCars);
        // its own route: the line lined into the summit siding, run westward (kept when the train is rebuilt, since the
        // railway holds on to it)
        if (!m_aiRoute)
        {
            m_aiRoute = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings());
            m_aiRoute->Line(0, true);
            m_aiTrack = AZStd::make_unique<Sim::ReversedTrack>(*m_aiRoute);
        }
        m_ai = AZStd::make_unique<Sim::Train>(*m_aiTrack);
        m_ai->AddLocomotive(Sim::SixAxleDiesel(), Sim::SixAxleDieselPower());
        for (int i = 0; i < 20; ++i)
        {
            m_ai->AddCar(i % 2 ? Sim::Boxcar(true) : Sim::CoveredHopper(true));
        }
        m_ai->PlaceAt(m_aiRoute->Length() - headAt);  // headAt: main-line distance of its head
        m_aiDriver = Sim::AutoDriver{};
        SpawnConsist(*m_ai, m_aiCars);
        PlaceCars(*m_ai, *m_aiTrack, m_aiCars);
    }

    void TestLineComponent::TurnTable(int stop)
    {
        // The player's engines must be wholly on a table and stopped (Dec 5: a 120 ft table takes one big engine, or
        // two short ones). Each press turns it to the next empty stall, then back to the lead.
        for (TableView& t : m_tables)
        {
            const double lo = AZ::GetMin(m_train->HeadPosition(), m_train->TailPosition());
            const double hi = AZ::GetMax(m_train->HeadPosition(), m_train->TailPosition());
            const auto h = m_track->Locate(hi), l = m_track->Locate(lo);
            if (h.spur != t.spur || l.spur != t.spur) continue;
            const double front = m_train->Cars().front().spec.length * 0.5, back = m_train->Cars().back().spec.length * 0.5;
            const double table = 2.0 * 18.29 - 0.6;
            const double a = h.along + front, b = l.along - back;
            if (b < t.pitIn - 0.3 || a > t.pitIn + table + 0.3)
            {
                m_message = "Stop with the whole engine on the turntable to turn it";
                m_messageUntil = m_time + 4;
                return;
            }
            if (std::fabs(m_train->Speed()) > 0.05) { m_message = "Stop first to turn the table"; m_messageUntil = m_time + 3; return; }
            int now = 0;
            for (int i = 0; i < int(t.stops.size()); ++i)
                if (std::fabs(t.stops[i] - t.target) < 1e-3) now = i;
            const int next = stop >= 0 ? AZ::GetMin(stop, int(t.stops.size()) - 1) : (now + 1) % int(t.stops.size());
            t.target = t.stops[next];
            m_message = next == 0 ? "Turntable: turning to the lead" : AZStd::string::format("Turntable: turning to stall %d", next);
            m_messageUntil = m_time + 4;
            return;
        }
        m_message = "Not on a turntable";
        m_messageUntil = m_time + 3;
    }

    void TestLineComponent::StepTables(float dt)
    {
        constexpr double rate = 0.035;    // about 2 degrees a second, as a real one turns
        for (TableView& t : m_tables)
        {
            if (t.angle != t.target)
            {
                const double d = t.target - t.angle;
                t.angle = std::fabs(d) <= rate * dt ? t.target : t.angle + (d > 0 ? 1 : -1) * rate * dt;
                m_track->SetTable(t.spur, t.centre.GetX(), t.centre.GetY(), t.pitIn, t.angle);
                if (m_trackRender && m_trackRender->fp)
                {
                    const AZ::Transform turn = AZ::Transform::CreateTranslation(t.centre) * AZ::Transform::CreateRotationZ(float(t.angle)) *
                                               AZ::Transform::CreateTranslation(-t.centre);
                    for (const auto& [live, base] : t.parts)
                    {
                        auto it = m_trackRender->live.find(live);
                        if (it != m_trackRender->live.end() && it->second < m_trackRender->handles.size())
                            m_trackRender->fp->SetTransform(m_trackRender->handles[it->second], turn * base);
                    }
                }
            }
            // a train on the table stays on it while the table's turned off the lead: not past the pit's edge on the
            // lead's side, and not moving at all while it turns
            if (t.angle == 0.0 || !m_train) continue;
            const double lo = AZ::GetMin(m_train->HeadPosition(), m_train->TailPosition());
            const auto l = m_track->Locate(lo);
            const double back = m_train->Cars().back().spec.length * 0.5;
            if (l.spur == t.spur && (t.angle != t.target || l.along - back < t.pitIn))
            {
                m_train->SetSpeed(0);
                if (l.along - back < t.pitIn) m_train->Shift(t.pitIn - (l.along - back) + 0.05);
            }
        }
    }

    int TestLineComponent::SpurNamed(const char* name) const
    {
        for (int i = 0; i < m_track->SpurCount(); ++i)
            if (AZStd::string(m_track->Spur(i).name) == name) return i;
        return -1;
    }

    bool TestLineComponent::SetUpStart()
    {
        // The day starts in the roundhouse (Dec 5, the owner): your engines in the stall straight across the turntable
        // from the lead (Tools/make_line.py runs the lead on into it), your cars standing on Lakeport yard track 1 with
        // their brakes set. The lead's switch is lined for the lead a whole lap round, so backing out carries on onto
        // the main past the seam; then it's yours to throw.
        int yard = -1;
        for (int i = 0; i < m_track->SidingCount(); ++i)
            if (AZStd::string(m_track->Siding(i).name) == "Lakeport yard track 1") yard = i;
        if (yard < 0 || m_track->SpurCount() == 0 || !m_train) return false;
        m_track->LineSpur(0, true, true);
        BuildTrain(m_track->SpurRouteTo(0) - 3.0);
        int engines = 0;
        const auto& cars = m_train->Cars();
        while (engines < int(cars.size()) && (cars[engines].isLocomotive || cars[engines].isTender)) ++engines;
        if (engines == 0 || engines >= int(cars.size())) return false;
        m_startEngines = engines;
        auto cut = AZStd::make_unique<Cut>();
        cut->route = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings(), Sim::TestLineSpurs());
        cut->route->Line(yard, true);
        cut->train = AZStd::unique_ptr<Sim::Train>(m_train->Uncouple(engines - 1, *cut->route).release());
        cut->train->PlaceAt(cut->route->RouteTo(yard) - 90.0);
        cut->train->SetSpeed(0);
        cut->train->SetHandbrakes(true);
        cut->views.assign(m_cars.begin() + engines, m_cars.end());
        m_cars.erase(m_cars.begin() + engines, m_cars.end());
        PlaceCars(*cut->train, *cut->route, cut->views);
        m_cuts.insert(m_cuts.begin(), AZStd::move(cut));
        PlaceTrain();
        ShowSwitchTargets();
        ParkTrains();
        return true;
    }

    void TestLineComponent::ParkTrains()
    {
        // Trains stored on the yard tracks (Dec 5, the owner: "trains stored on the lines"): cuts of the roster's cars,
        // some with engines on the front, standing with their brakes on at the far end of each track (so you can couple
        // to them too)
        // every freight car type in the roster (Dec 5: 100 types), and its diesels and electrics for the heads
        const AZStd::vector<AZStd::string> list = Content::List();
        AZStd::vector<AZStd::string> have, heads;
        for (const AZStd::string& id : list)
        {
            if (id.find("ih_") != 0) continue;
            auto it = m_content.find(id);
            if (it == m_content.end()) it = m_content.emplace(id, Content::Load(id)).first;
            const Content::Vehicle& cv = it->second;
            if (!cv.valid) continue;
            const bool transit = id.find("ih_pas") == 0 || id.find("ih_metro") == 0 || id.find("ih_street") == 0 ||
                                 id.find("ih_coach") == 0 || id.find("ih_bilevel") == 0 || id.find("ih_emu") == 0;
            if (cv.kind == "car" && !transit && id.find("ih_cab") != 0) have.push_back(id);
            else if (cv.kind == "engine" && cv.engineType != "steam") heads.push_back(id);
        }
        auto spec = [this](const AZStd::string& id, bool loaded)
        {
            auto it = m_content.find(id);
            if (it == m_content.end()) it = m_content.emplace(id, Content::Load(id)).first;
            Sim::CarSpec c = Content::CarSpecFor(it->second);
            c.capacity = AZ::GetMax(0.0, 129700.0 - c.emptyMass);
            c.loadMass = loaded ? c.capacity : 0.0;
            c.kind = Sim::CarKindOfId(id.c_str());
            const Sim::Cargo aboard = Sim::DefaultCargo(c.kind);
            if (loaded && aboard != Sim::Cargo::Count) { c.cargo = int(aboard); c.loadedX = -5000.0; c.loadedY = 0.0; }
            return c;
        };
        struct Stored { const char* track; int cars; int engines; bool siding; };
        static const Stored stored[] = {
            {"Lakeport yard track 2", 18, 2, true},
            {"Lakeport storage track 2", 22, 0, false}, {"Lakeport storage track 3", 16, 1, false},
            {"Lakeport storage track 4", 24, 0, false}, {"Lakeport storage track 5", 14, 2, false},
            {"Redrock receiving track 2", 24, 0, false}, {"Redrock receiving track 4", 20, 2, false},
            {"Redrock receiving track 6", 26, 0, false}, {"Redrock departure track 2", 22, 3, false},
            {"Redrock departure track 4", 18, 0, false}, {"Redrock departure track 6", 24, 2, false},
        };
        int parked = 0, n = 0;
        for (const Stored& st : stored)
        {
            auto cut = AZStd::make_unique<Cut>();
            cut->route = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings(), Sim::TestLineSpurs());
            double head = 0.0;
            if (st.siding)
            {
                int k = -1;
                for (int i = 0; i < cut->route->SidingCount(); ++i)
                    if (AZStd::string(cut->route->Siding(i).name) == st.track) k = i;
                if (k < 0) continue;
                cut->route->Line(k, true);
                head = cut->route->RouteTo(k) - 60.0;
            }
            else
            {
                const int k = SpurNamed(st.track);
                if (k < 0) continue;
                // line the chain from the main out to it (a ladder's tracks leave its first track)
                AZStd::vector<int> chain;
                for (int c = k; c >= 0; c = cut->route->Spur(c).parent) chain.push_back(c);
                for (auto it = chain.rbegin(); it != chain.rend(); ++it) cut->route->LineSpur(*it, true);
                head = cut->route->SpurRouteTo(k) - 25.0;
            }
            cut->train = AZStd::make_unique<Sim::Train>(*cut->route);
            for (int e = 0; e < st.engines; ++e)
            {
                if (!heads.empty())
                {
                    const Content::Vehicle& hv = m_content[heads[(n * 7 + e * 0) % heads.size()]];
                    cut->train->AddLocomotive(Content::CarSpecFor(hv), Content::LocomotiveSpecFor(hv));
                }
                else cut->train->AddLocomotive(Sim::SixAxleDiesel(), Sim::SixAxleDieselPower());
            }
            for (int c = 0; c < st.cars; ++c)
            {
                // a block of each kind, as a real train's cars come in groups from the same shippers
                if (!have.empty()) cut->train->AddCar(spec(have[(c / 3 + 11 * n) % have.size()], (c + n) % 3 != 0));
                else cut->train->AddCar(c % 3 == 2 ? Sim::Boxcar(true) : Sim::CoveredHopper(true));
            }
            cut->train->PlaceAt(head);
            cut->train->SetSpeed(0);
            cut->train->SetHandbrakes(true);
            SpawnConsist(*cut->train, cut->views);
            PlaceCars(*cut->train, *cut->route, cut->views);
            parked += int(cut->train->Cars().size());
            m_cuts.push_back(AZStd::move(cut));
            ++n;
        }
        AZ_Printf("IronHorizon", "Stored trains: %d, %d cars and engines", n, parked);
    }

    void TestLineComponent::CheckCollision()
    {
        // You ran into the other train: both stop where they are, brakes in emergency.
        if (!m_ai || !m_railway->Clash() || (std::fabs(m_train->Speed()) < 0.05 && std::fabs(m_ai->Speed()) < 0.05)) return;
        const double closing = (std::fabs(m_train->Speed()) + std::fabs(m_ai->Speed())) * Mph;
        m_train->SetSpeed(0);
        m_ai->SetSpeed(0);
        m_controls.emergency = true;
        m_message = AZStd::string::format("Collision with the other train at %.0f mph", closing);
        m_messageUntil = m_time + 6;
    }

    void TestLineComponent::UncoupleHere()
    {
        // behind the engine (and tender) and m_keep cars, standing still
        int engine = 0;
        while (engine + 1 < int(m_train->Cars().size()) && (m_train->Cars()[engine + 1].isTender)) ++engine;
        const int index = engine + m_keep;
        if (std::fabs(m_train->Speed()) > 0.05 || index + 1 >= int(m_train->Cars().size()))
        {
            m_message = std::fabs(m_train->Speed()) > 0.05 ? "Stop first to uncouple" : "No cars behind there";
            m_messageUntil = m_time + 3;
            return;
        }
        auto cut = AZStd::make_unique<Cut>();
        cut->route = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings(), Sim::TestLineSpurs());
        for (int i = 0; i < m_track->SidingCount(); ++i) cut->route->Line(i, m_track->Lined(i));
        for (int i = 0; i < m_track->SpurCount(); ++i)
            if (m_track->SpurLined(i)) cut->route->LineSpur(i, true, m_track->SpurLap(i));
        cut->train = AZStd::unique_ptr<Sim::Train>(m_train->Uncouple(index, *cut->route).release());
        cut->views.assign(m_cars.begin() + index + 1, m_cars.end());
        m_cars.erase(m_cars.begin() + index + 1, m_cars.end());
        cut->move = m_railway->Add(cut->train.get(), cut->route.get(), false);
        m_message = AZStd::string::format("Uncoupled: %zu cars left standing", cut->train->Cars().size());
        m_messageUntil = m_time + 4;
        m_cuts.push_back(AZStd::move(cut));
    }

    void TestLineComponent::CoupleUp()
    {
        // backing onto standing cars: couple when the knuckles meet (same track, by main-line distance)
        if (m_train->Speed() > -0.02) return;
        const auto& tail = m_train->Cars().back();
        const Sim::TrackNetwork::Place us = m_track->Locate(tail.position - tail.spec.length * 0.5);
        for (size_t c = 0; c < m_cuts.size(); ++c)
        {
            Cut& cut = *m_cuts[c];
            if (cut.train->Cars().empty()) continue;
            const auto& head = cut.train->Cars().front();
            const Sim::TrackNetwork::Place them = cut.route->Locate(head.position + head.spec.length * 0.5);
            if (them.siding != us.siding || std::fabs(them.main - us.main) > 0.5) continue;
            const Sim::Train::Coupling how = m_train->CoupleBehind(*cut.train, true);
            for (CarView& view : cut.views) m_cars.push_back(view);
            cut.views.clear();
            m_railway->SetTrain(cut.move, nullptr);
            m_message = how == Sim::Train::Coupling::Hard ? "HARD COUPLING: over 4 mph" : "Coupled";
            m_messageUntil = m_time + 4;
            m_cuts.erase(m_cuts.begin() + c);
            return;
        }
    }

    void TestLineComponent::CheckWork()
    {
        for (Work& job : m_work)
        {
            if (job.done) continue;
            if (job.kind != 0)
            {
                // the start's steps, one at a time
                bool now = false;
                if (job.kind == 1)
                {
                    const auto h = m_track->Locate(m_train->HeadPosition()), t = m_track->Locate(m_train->TailPosition());
                    now = h.spur != 0 && t.spur != 0 && std::fabs(m_train->Speed()) < 0.3;
                }
                else if (job.kind == 2)
                {
                    now = int(m_train->Cars().size()) > m_startEngines;
                }
                if (now)
                {
                    job.done = true;
                    m_message = AZStd::string::format("Done: %s", job.text.c_str());
                    m_messageUntil = m_time + 6;
                }
                break;
            }
            bool all = !job.cars.empty();
            for (int id : job.cars)
            {
                bool placed = false;
                for (auto& cut : m_cuts)
                {
                    const Sim::Train::Car* car = cut->train->FindCar(id);
                    if (!car) continue;
                    const Sim::TrackNetwork::Place a = cut->route->Locate(car->position - car->spec.length * 0.5);
                    const Sim::TrackNetwork::Place b = cut->route->Locate(car->position + car->spec.length * 0.5);
                    placed = std::fabs(car->speed) < 0.05 && a.siding == job.siding && b.siding == job.siding &&
                             AZ::GetMin(a.main, b.main) >= job.from && AZ::GetMax(a.main, b.main) <= job.to;
                }
                all = all && placed;
            }
            if (all)
            {
                job.done = true;
                m_message = AZStd::string::format("Job done: %s", job.text.c_str());
                m_messageUntil = m_time + 6;
            }
        }
    }

    void TestLineComponent::EmitSpray(const Sim::Train& train, const Sim::Track& track, float dt)
    {
        // Each truck standing in water (deeper than the ballast's top, ~7 in under the rail head) throws it; the leading
        // end makes the bow wave and the wake. The water's surface is where the train feels it (Sim::Train car.water).
        const auto& cars = train.Cars();
        if (cars.empty()) return;
        const double v = train.Speed();
        if (std::fabs(v) < 0.2) return;
        for (size_t i = 0; i < cars.size(); ++i)
        {
            const auto& car = cars[i];
            const bool test = m_sprayTest > 0.0f && &train == m_train.get();
            const double water = test ? double(m_sprayTestDepth) : car.water;
            const float wetted = float(water + 0.18);
            if (water < -0.17 || wetted <= 0.01f) continue;
            const double half = car.spec.length * 0.33;
            const AZ::Vector3 front = OnTrackOf(track, car.position + half, 0).GetTranslation();
            const AZ::Vector3 rear = OnTrackOf(track, car.position - half, 0).GetTranslation();
            AZ::Vector3 fwd = (front - rear);
            if (fwd.GetLengthSq() < 1e-4f) continue;
            fwd.Normalize();
            if (v < 0) fwd = -fwd;
            for (const bool isFront : {true, false})
            {
                AZ::Vector3 at = isFront ? front : rear;
                at.SetZ(at.GetZ() + float(water));                     // up to the water's surface
                const bool leading = (v > 0) ? (i == 0 && isFront) : (i + 1 == cars.size() && !isFront);
                m_spray.Emit(at, fwd, float(std::fabs(v)), wetted, leading, !(test && m_sprayTestClear), dt);
            }
        }
    }

    void TestLineComponent::PlaceTrain()
    {
        m_stacks.clear();
        PlaceCars(*m_train, *m_track, m_cars);
        if (m_ai) PlaceCars(*m_ai, *m_aiTrack, m_aiCars);
        for (auto& sh : m_shuttles) PlaceCars(*sh->train, *sh->track, sh->views);
        for (auto& cut : m_cuts) PlaceCars(*cut->train, *cut->route, cut->views);
    }

    void TestLineComponent::PlaceCars(const Sim::Train& train, const Sim::Track& track, AZStd::vector<CarView>& views)
    {
        const auto& cars = train.Cars();
        for (size_t i = 0; i < cars.size() && i < views.size(); ++i)
        {
            CarView& view = views[i];
            // (FPS) a car of another train that hasn't moved since it was last placed stays as it is: every part's new
            // place costs the renderer (the yards' and sidings' standing cuts were ~2,000 parts placed every frame)
            if (&train != m_train.get() && view.placed && std::fabs(cars[i].position - view.placedAt) < 1.0e-4) continue;
            view.placed = true;
            view.placedAt = cars[i].position;
            const double half = view.truckCentres * 0.5;
            const AZ::Transform front = OnTrackOf(track, cars[i].position + half, 0);
            const AZ::Transform rear = OnTrackOf(track, cars[i].position - half, 0);
            if (view.frontTruck.entity)
                AZ::TransformBus::Event(view.frontTruck.entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, front);
            if (view.rearTruck.entity)
                AZ::TransformBus::Event(view.rearTruck.entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, rear);
            // The body sits on its two trucks: centred between them, pointing from the rear one to the front one, so
            // on a curve it overhangs the inside of the curve at its middle and the outside at its ends, like a real car.
            const AZ::Vector3 mid = (front.GetTranslation() + rear.GetTranslation()) * 0.5f;
            const AZ::Vector3 up = (front.GetBasisZ() + rear.GetBasisZ()).GetNormalized();
            const AZ::Transform body = AZ::Transform::CreateFromQuaternionAndTranslation(
                Frame(front.GetTranslation() - rear.GetTranslation(), up), mid);
            // wheels turn by the distance the car has rolled over their radius (its place along the line)
            auto spin = [&cars, i](const Piece& p)
            {
                if (p.spinRadius <= 0) return AZ::Transform::CreateIdentity();
                const double turns = std::fmod(cars[i].position / double(p.spinRadius), AZ::Constants::TwoPi);
                const AZ::Transform turn = AZ::Transform::CreateRotationY(float(turns));
                if (p.crank.IsZero() && p.motion == 0) return turn;
                // a rod rides its crank pin round the axle and stays level
                if (p.motion == 0) return AZ::Transform::CreateTranslation(turn.TransformVector(p.crank) - p.crank);
                // the rest follow a rod whose one end goes round on the pin and whose other end keeps to its guide's height
                const AZ::Vector3 pin0 = p.axle + p.crank, pin = p.axle + turn.TransformVector(p.crank);
                const float length = (p.guide - pin0).GetLength();
                const float rise = p.guide.GetZ() - pin.GetZ();
                const float along = std::sqrt(AZ::GetMax(length * length - rise * rise, 0.0f));
                const AZ::Vector3 end(pin.GetX() + (p.guide.GetX() >= pin0.GetX() ? along : -along), p.guide.GetY(), p.guide.GetZ());
                const float moved = end.GetX() - p.guide.GetX();
                if (p.motion == 1)
                {
                    // the rod itself: turned so it still runs from pin to end, then carried from the old pin to the new
                    const AZ::Quaternion swing = AZ::Quaternion::CreateShortestArc(
                        (p.guide - pin0).GetNormalizedSafe(), (end - pin).GetNormalizedSafe());
                    return AZ::Transform::CreateTranslation(pin) * AZ::Transform::CreateFromQuaternion(swing) *
                        AZ::Transform::CreateTranslation(-pin0);
                }
                if (p.motion == 2) return AZ::Transform::CreateTranslation(AZ::Vector3(p.gain * moved, 0, 0));
                // rock: about its centre, so its point at the guide follows the end along
                const AZ::Vector3 from = p.guide - p.centre, to = from + AZ::Vector3(p.gain * moved, 0, 0);
                const AZ::Quaternion swing = AZ::Quaternion::CreateShortestArc(from.GetNormalizedSafe(), to.GetNormalizedSafe());
                return AZ::Transform::CreateTranslation(p.centre) * AZ::Transform::CreateFromQuaternion(swing) *
                    AZ::Transform::CreateTranslation(-p.centre);
            };
            const Sim::CarSpec& spec = cars[i].spec;
            const float full = spec.capacity > 0 ? AZ::GetClamp(float(spec.loadMass / spec.capacity), 0.0f, 1.0f) : 1.0f;
            for (Piece& p : view.body)
            {
                if (!p.entity) continue;
                AZ::Transform local = p.local;
                CarLoad* load = nullptr;
                if (p.fill == 1 && &train == m_train.get())
                    for (auto& cl : m_carLoads)
                        if (cl->car == int(i) && m_time - cl->fed < 600.0) load = cl.get();
                if (load)
                {
                    // a car the chute's filling (or just filled): its load is a block of real ground, poured into where the
                    // chute is as the car creeps under it, so it heaps, runs and leaves the loaf a real loadout leaves
                    CarLoad& cl = *load;
                    if (!cl.patch)
                    {
                        AZ::Aabb box = AZ::Aabb::CreateNull();
                        AZ::Render::MeshComponentRequestBus::EventResult(box, p.entity->GetId(),
                            &AZ::Render::MeshComponentRequests::GetLocalBounds);
                        if (box.IsValid() && box.GetXExtent() > 2.0f)
                        {
                            const AZ::Vector3 lo = p.local.TransformPoint(box.GetMin()), hi = p.local.TransformPoint(box.GetMax());
                            const float len = std::fabs(hi.GetX() - lo.GetX()), wid = std::fabs(hi.GetY() - lo.GetY());
                            cl.top = AZ::GetMax(lo.GetZ(), hi.GetZ());
                            cl.floor = cl.top - p.fillDepth - 0.1f;
                            cl.inside = (lo + hi) * 0.5f;
                            const double cell = 0.25;   // 10 in: fine enough to see the heap form and run
                            const int nx = AZ::GetMax(8, int(len / cell)), ny = AZ::GetMax(4, int(wid / cell));
                            const int nz = int((p.fillDepth + 1.6) / cell) + 1;
                            cl.patch = AZStd::make_unique<GroundPatch>(AZ::Vector3::CreateZero(), nx, ny, nz, cell, false);
                            cl.patch->SetRebuildEvery(0.08f);
                            // what's in it already (a car topped up) lies level in the bottom
                            const double depth = spec.loadMass / cl.density / (nx * ny * cell * cell);
                            const int full = int(depth / cell);
                            if (full > 0) cl.patch->Ground().FillBox(0, nx - 1, 0, ny - 1, 0, AZ::GetMin(full, nz) - 1, Sim::Material(cl.material));
                            cl.patch->Changed();
                        }
                    }
                    if (cl.patch)
                    {
                        Sim::Ground& gr = cl.patch->Ground();
                        const double cell = gr.CellSize();
                        const AZ::Vector3 corner(cl.inside.GetX() - float(gr.NX() * cell) * 0.5f,
                                                 cl.inside.GetY() - float(gr.NY() * cell) * 0.5f, cl.floor);
                        const AZ::Transform place = body * AZ::Transform::CreateTranslation(corner);
                        if (cl.owed > 0.004)
                        {
                            // the chute's mouth (7 ft square) in the block: the load comes out across it
                            const AZ::Vector3 in = place.GetInverse().TransformPoint(cl.chute);
                            const int ci = int(in.GetX() / cell), cj = gr.NY() / 2, half = int(1.05 / cell);
                            int cells = 0;
                            for (int di = -half; di <= half; ++di)
                                for (int dj = -half; dj <= half; ++dj)
                                    if (ci + di >= 0 && ci + di < gr.NX() && cj + dj >= 0 && cj + dj < gr.NY()) ++cells;
                            if (cells > 0)
                            {
                                for (int di = -half; di <= half; ++di)
                                    for (int dj = -half; dj <= half; ++dj)
                                        if (ci + di >= 0 && ci + di < gr.NX() && cj + dj >= 0 && cj + dj < gr.NY())
                                            gr.Pour(ci + di, cj + dj, Sim::Material(cl.material), cl.owed / cells, false);
                                cl.owed = 0;
                                cl.patch->Changed();
                            }
                        }
                        cl.patch->Step(4);
                        cl.patch->Update(1.0f / 60.0f);
                        cl.patch->Place(place);
                        local.SetTranslation(local.GetTranslation() + AZ::Vector3(0, 0, -60.0f));   // the block shows the load
                    }
                    else
                        local.SetTranslation(local.GetTranslation() + AZ::Vector3(0, 0, full < 0.02f ? -60.0f : -(1.0f - full) * p.fillDepth));
                }
                else if (p.fill == 1)
                {
                    // the load's surface sinks into the hopper as it empties (and rises as the chute fills it); gone when empty
                    local.SetTranslation(local.GetTranslation() + AZ::Vector3(0, 0, full < 0.02f ? -60.0f : -(1.0f - full) * p.fillDepth));
                    const int cargo = spec.cargo;
                    if (cargo != p.shownCargo && full >= 0.02f)
                    {
                        p.shownCargo = cargo;
                        const char* look = cargo == int(Sim::Cargo::Stone) ? "assets/materials/quarrystone.azmaterial"
                                         : cargo == int(Sim::Cargo::IronOre) ? "assets/materials/orepile.azmaterial"
                                         : "assets/materials/coalpile.azmaterial";
                        AZ::Render::MaterialComponentRequestBus::Event(p.entity->GetId(),
                            &AZ::Render::MaterialComponentRequests::SetMaterialAssetIdOnDefaultSlot, Find(look));
                    }
                }
                else if (p.fill == 2 && full < 0.05f)
                    local.SetTranslation(local.GetTranslation() + AZ::Vector3(0, 0, -60.0f));   // an empty deck
                AZ::TransformBus::Event(p.entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, body * local * spin(p));
            }
            for (Piece& p : view.front)
            {
                if (p.entity)
                    AZ::TransformBus::Event(p.entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, front * p.local * spin(p));
            }
            // a steam engine's stack top: the highest point of its smokebox piece (the stack stands on it), 0.55 m back
            // from the smokebox's front (Tools/roster/steam.py); found from the piece's shape once it's loaded
            if (&train == m_train.get() && view.smokebox >= 0)
            {
                AZStd::vector<Piece>& list = view.smokeboxOn ? view.front : view.body;
                if (size_t(view.smokebox) < list.size() && list[size_t(view.smokebox)].entity)
                {
                    const AZ::EntityId sid = list[size_t(view.smokebox)].entity->GetId();
                    if (!view.stackFound)
                    {
                        AZ::Aabb box = AZ::Aabb::CreateNull();
                        AZ::Render::MeshComponentRequestBus::EventResult(box, sid, &AZ::Render::MeshComponentRequests::GetLocalBounds);
                        if (box.IsValid() && box.GetZExtent() > 0.5f)
                        {
                            if (view.ownStack)
                            {
                                // our own 4-8-8-4 (Tools' model): the smokebox piece is the shell only; the stack is in
                                // the body, 0.9 m back from the smokebox's front, its lip 5.07 m up
                                const bool ahead = box.GetCenter().GetX() > 0.0f;
                                view.stackTop = AZ::Vector3(ahead ? box.GetMax().GetX() - 0.9f : box.GetMin().GetX() + 0.9f, 0.0f, 5.07f);
                            }
                            else
                            {
                                view.stackTop = AZ::Vector3(box.GetMax().GetX() - 0.55f, 0.0f, box.GetMax().GetZ() - 0.05f);
                            }
                            view.stackFound = true;
                        }
                    }
                    if (view.stackFound)
                    {
                        AZ::Transform tm = AZ::Transform::CreateIdentity();
                        AZ::TransformBus::EventResult(tm, sid, &AZ::TransformBus::Events::GetWorldTM);
                        const AZ::Vector3 fwd = (front.GetTranslation() - rear.GetTranslation()).GetNormalizedSafe();
                        m_stacks.push_back({tm.TransformPoint(view.stackTop), fwd * float(cars[i].speed)});
                    }
                }
            }
            for (Piece& p : view.rear)
            {
                if (p.entity)
                    AZ::TransformBus::Event(p.entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, rear * p.local * spin(p));
            }
        }
    }

    bool TestLineComponent::OnInputChannelEventFiltered(const AzFramework::InputChannel& input)
    {
        using Key = AzFramework::InputDeviceKeyboard::Key;
        using Mouse = AzFramework::InputDeviceMouse;
        const AzFramework::InputChannelId& id = input.GetInputChannelId();
        const bool began = input.IsStateBegan();
        const bool held = input.IsActive();
        auto& c = m_controls;

        if (id == Mouse::Movement::X && m_looking) { m_lookYaw -= input.GetValue() * 0.0025f; return false; }
        if (id == Mouse::Movement::Y && m_looking) { m_lookPitch = AZ::GetClamp(m_lookPitch - input.GetValue() * 0.0025f, -1.2f, 1.0f); return false; }
        if (id == Mouse::Button::Right) { m_looking = held; ShowCursor(!held); return false; }
        if (m_easyMode && id == Mouse::Button::Left)
        {
            if (!held) { m_dialDrag = false; return false; }
            if (!began) return false;
            const AZ::Vector2 at = CursorInHud();
            for (const HudButton& b : m_hudButtons)
            {
                if (at.GetX() < b.x || at.GetX() > b.x + b.w || at.GetY() < b.y || at.GetY() > b.y + b.h) continue;
                HudClick(b.id);
                return true;
            }
            const float d = at.GetDistance(m_dialCentre);
            if (m_dialRadius > 0 && d > m_dialRadius - 45 && d < m_dialRadius + 25)
            {
                m_dialDrag = true;
                DialTo(at);
                return true;
            }
            return false;
        }
        if (m_dialDrag && (id == Mouse::Movement::X || id == Mouse::Movement::Y)) { DialTo(CursorInHud()); return false; }

        if (id == Key::Function01 && began) { m_easyMode = !m_easyMode; m_easySpeed = std::fabs(m_train->Speed()); EndDriverCommand(false); ShowCursor(!m_looking); return true; }
        if (id == Key::Function02 && began && std::fabs(m_train->Speed()) < 0.1)
        {
            // Change engines, standing still: the 4-8-8-4 or the AC diesel on the same train.
            m_power = m_power == Power::Diesel ? Power::Steam : Power::Diesel;
            BuildTrain(m_train->HeadPosition());
            if (m_railway && m_playerMove >= 0) m_railway->SetTrain(m_playerMove, m_train.get());
            for (Work& job : m_work)
            {
                // the new train's last four cars take over the job
                if (job.done) continue;
                job.cars.clear();
                const auto& cars = m_train->Cars();
                for (size_t i = cars.size() >= 4 ? cars.size() - 4 : 0; i < cars.size(); ++i) job.cars.push_back(cars[i].id);
            }
            return true;
        }
        if ((id == Key::EditTab || id == Key::AlphanumericC) && began)
        {
            // chase, lineside (and the ground patch when there is one); no cab view till there's an inside model
            m_view = m_view == View::Chase ? View::Lineside : (m_view == View::Lineside && m_patch ? View::Ground : View::Chase);
            m_linesideAt = -1;
            return true;
        }
        if (id == Key::EditSpace) { c.horn = held; c.steam.whistle = held; return true; }
        if (id == Key::AlphanumericB && began) { c.bell = !c.bell; return true; }
        if (id == Key::AlphanumericT && began) { ThrowNextSwitch(); return true; }
        if (id == Key::AlphanumericY && began) { TurnTable(-1); return true; }   // turn the turntable you're on
        if (id == Key::AlphanumericV && began)
        {
            // watch the other trains in turn: each shuttle, then your own again
            m_watch = m_watch + 1 >= int(m_shuttles.size()) ? -1 : m_watch + 1;
            m_message = m_watch >= 0 ? AZStd::string::format("Watching: %s (V for the next)", m_shuttles[m_watch]->name.c_str())
                                     : AZStd::string("Watching your own train");
            m_messageUntil = m_time + 4;
            return true;
        }
        if (id == Key::NavigationPageUp && began) { m_keep = AZ::GetMin(m_keep + 1, int(m_train->Cars().size()) - 1); return true; }
        if (id == Key::NavigationPageDown && began) { m_keep = AZ::GetMax(m_keep - 1, 0); return true; }
        if (id == Key::AlphanumericU && began) { UncoupleHere(); return true; }
        if (id == Key::AlphanumericH && began) { c.headlight = !c.headlight; return true; }
        if (id == Key::AlphanumericN && began) { m_townCard = !m_townCard; return true; }
        if (id == Key::AlphanumericX) { c.sand = held; return true; }
        if (id == Key::EditBackspace && began) { c.emergency = !c.emergency; return true; }

        if (m_easyMode)
        {
            if (id == Key::AlphanumericW) { m_speedUp = held; if (held) EndDriverCommand(false); return true; }
            if (id == Key::AlphanumericS) { m_speedDown = held; if (held) EndDriverCommand(false); return true; }
            if (id == Key::AlphanumericD && began) { m_easyBack = false; m_easySpeed = std::fabs(m_easySpeed); EndDriverCommand(false); return true; }
            if (id == Key::AlphanumericA && began) { m_easyBack = true; m_easySpeed = -std::fabs(m_easySpeed); EndDriverCommand(false); return true; }
            if (id == Key::PunctuationBracketR) { m_brakeMore = held; return true; }
            if (id == Key::PunctuationBracketL) { m_brakeLess = held; return true; }
            return false;
        }
        if (m_train->Steam() && SteamInput(input))
        {
            return true;
        }
        // Full sim: the throttle and reverser click one notch at a time, the brakes move while you hold the key.
        if (id == Key::AlphanumericW && began) { c.throttle = AZ::GetMin(8, c.throttle + 1); if (c.throttle > 0) c.dynamicBrake = 0; return true; }
        if (id == Key::AlphanumericS && began) { c.throttle = AZ::GetMax(0, c.throttle - 1); return true; }
        if (id == Key::AlphanumericD && began && c.throttle == 0)
        {
            c.reverser = c.reverser == Sim::Reverser::Reverse ? Sim::Reverser::Neutral : Sim::Reverser::Forward;
            return true;
        }
        if (id == Key::AlphanumericA && began && c.throttle == 0)
        {
            c.reverser = c.reverser == Sim::Reverser::Forward ? Sim::Reverser::Neutral : Sim::Reverser::Reverse;
            return true;
        }
        if (id == Key::PunctuationBracketR) { m_brakeMore = held; return true; }
        if (id == Key::PunctuationBracketL) { m_brakeLess = held; return true; }
        if (id == Key::PunctuationApostrophe) { m_indMore = held; return true; }
        if (id == Key::PunctuationSemicolon) { m_indLess = held; return true; }
        if (id == Key::PunctuationPeriod) { m_dynMore = held; return true; }
        if (id == Key::PunctuationComma) { m_dynLess = held; return true; }
        return false;
    }

    bool TestLineComponent::SteamInput(const AzFramework::InputChannel& input)
    {
        // Steam, full sim: W/S regulator, A/D the reverser (cut-off, through mid-gear), R/F the fire, I the injector,
        // G the fireman on or off, O the cylinder cocks. The brakes are the same keys as the diesel's.
        using Key = AzFramework::InputDeviceKeyboard::Key;
        const AzFramework::InputChannelId& id = input.GetInputChannelId();
        const bool began = input.IsStateBegan();
        const bool held = input.IsActive();
        auto& st = m_controls.steam;
        if (id == Key::AlphanumericW) { m_regUp = held; return true; }
        if (id == Key::AlphanumericS) { m_regDown = held; return true; }
        if (id == Key::AlphanumericD) { m_cutFwd = held; return true; }
        if (id == Key::AlphanumericA) { m_cutBack = held; return true; }
        if (id == Key::AlphanumericR) { m_fireUp = held; return true; }
        if (id == Key::AlphanumericF) { m_fireDown = held; return true; }
        if (id == Key::AlphanumericI && began) { st.injector = !st.injector; return true; }
        if (id == Key::AlphanumericG && began) { st.autoFireman = !st.autoFireman; return true; }
        if (id == Key::AlphanumericO && began) { st.cylinderCocks = !st.cylinderCocks; return true; }
        return false;
    }

    void TestLineComponent::OnTick(float deltaTime, [[maybe_unused]] AZ::ScriptTimePoint time)
    {
        // the frame times of the last 10 s or so, for ih_fps (the real ones, before the clamp below)
        if (m_frameTimes.empty()) m_frameTimes.assign(4000, 0.0f);
        m_frameTimes[m_frameAt++ % m_frameTimes.size()] = float(deltaTime);
        PlaceTrackPieces();
        UpdateCrossings(deltaTime);
        UpdatePoints(deltaTime);
        UpdateDetectors();
        // ih_gpu: gathering each pass's GPU time (the leaves, and the top-level groups)
        if (m_gpuFrames > 0)
        {
            if (auto* passes = AZ::RPI::PassSystemInterface::Get(); passes && ++m_gpuSeen > 0)
            {
                AZStd::function<void(AZ::RPI::Pass*, int, const AZStd::string&)> walk = [&](AZ::RPI::Pass* pass, int depth, const AZStd::string& group)
                {
                    const AZ::RPI::ParentPass* parent = pass->AsParent();
                    const AZStd::string name(pass->GetName().GetStringView());
                    const AZStd::string g = depth == 2 ? name : group;
                    if (!parent || parent->GetChildren().empty())
                    {
                        const double ms = double(pass->GetLatestTimestampResult().GetDurationInNanoseconds()) / 1.0e6;
                        m_gpuTotals[AZStd::string::format("%s / %s", g.c_str(), name.c_str())] += ms;
                        m_gpuTotals[AZStd::string::format("[group] %s", g.c_str())] += ms;
                        return;
                    }
                    for (const auto& child : parent->GetChildren()) walk(child.get(), depth + 1, g);
                };
                walk(passes->GetRootPass().get(), 0, "");
                if (m_gpuSeen >= m_gpuFrames)
                {
                    passes->GetRootPass()->SetTimestampQueryEnabled(false);
                    AZStd::vector<AZStd::pair<double, AZStd::string>> list;
                    for (const auto& [k, v] : m_gpuTotals) list.push_back({v / m_gpuFrames, k});
                    AZStd::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                    double total = 0;
                    for (const auto& [ms, k] : list) if (k.starts_with("[group]")) total += ms;
                    AZ_Printf("IronHorizon", "ih_gpu: %.2f ms of GPU work a frame (%d frames); the biggest:", total, m_gpuFrames);
                    int shown = 0;
                    for (const auto& [ms, k] : list)
                    {
                        if (ms < 0.05 || ++shown > 40) break;
                        AZ_Printf("IronHorizon", "ih_gpu: %6.2f ms  %s", ms, k.c_str());
                    }
                    m_gpuFrames = 0;
                }
            }
        }
        // ih_spikes: a slow frame, and what the game did in it and the frame before (the renderer's work for what the game
        // does in a frame lands in the next one)
        {
            const AZStd::string now = m_forest ? m_forest->FrameEvents() : AZStd::string("no forest");
            const int uploads = GroundPatch::Uploads() - m_uploadsSeen;
            m_uploadsSeen = GroundPatch::Uploads();
            const AZStd::string withMeshes = uploads > 0 ? AZStd::string::format("%s, %d ground meshes", now.c_str(), uploads) : now;
            if (m_spikeMs > 0.0f && deltaTime * 1000.0f > m_spikeMs)
            {
                float game = 0;
                for (float ms : m_partLast) game += ms;
                AZ_Printf("IronHorizon", "spike %.0f ms (game %.1f: physics %.1f, ground/hud %.1f, forest %.1f): the frame before: %s; two before: %s",
                    deltaTime * 1000.0f, game, m_partLast[2], m_partLast[7], m_partLast[6], m_eventsBefore.c_str(), m_eventsTwoBefore.c_str());
            }
            m_eventsTwoBefore = m_eventsBefore;
            m_eventsBefore = withMeshes;
        }
        const double dt = AZ::GetClamp(double(deltaTime), 0.0, 0.1);
        m_time += dt;
        // where the game's own frame time goes (ih_fps prints it): a running average of each part, in ms
        auto clock = std::chrono::steady_clock::now();
        const auto lap = [this, &clock](int part)
        {
            const auto now = std::chrono::steady_clock::now();
            const float ms = float(std::chrono::duration<double, std::milli>(now - clock).count());
            m_partMs[part] += (ms - m_partMs[part]) * 0.05f;
            m_partLast[part] = ms;
            clock = now;
        };
        lap(0);
        auto& c = m_controls;
        auto move = [dt](double& v, bool up, bool down, double rate)
        {
            if (up) v += rate * dt;
            if (down) v -= rate * dt;
            v = AZ::GetClamp(v, 0.0, 1.0);
        };
        Sim::Controls drive;
        if (m_easyMode)
        {
            const double accel = 2.0 / Mph;  // the lever moves the asked-for speed 2 mph a second
            if (m_speedUp) m_easySpeed += ((m_easySpeed > 0 || (m_easySpeed == 0 && !m_easyBack)) ? accel : -accel) * dt;
            if (m_speedDown) m_easySpeed -= (m_easySpeed >= 0 ? accel : -accel) * dt;
            m_easySpeed = AZ::GetClamp(m_easySpeed, -10.0 / Mph, (m_train->Steam() ? 80.0 : 70.0) / Mph);   // up to the engine's top speed
            move(m_easyBrake, m_brakeMore, m_brakeLess, 0.5);
            // easy controls set to 0 hold the train where it stands (full service once at walking pace), so it doesn't
            // roll away on a grade
            const double easyBrake = std::fabs(m_easySpeed) < 0.05 && std::fabs(m_train->Speed()) < 2.0 ? AZStd::max(m_easyBrake, 1.0) : m_easyBrake;
            drive = m_driverCommand >= 0 ? RunDriverCommand(dt) : m_easy.Drive(*m_train, m_easySpeed, easyBrake, dt);
            {
                // the driver's status into the log when it changes (what an order did, for checking it afterwards)
                static AZStd::string logged;
                static double loggedAt = -1e9;
                const AZStd::string head = m_driverStatus.substr(0, AZStd::min<size_t>(m_driverStatus.size(), 22));
                if (head != logged || (!m_driverStatus.empty() && m_time - loggedAt > 10.0))
                {
                    logged = head;
                    loggedAt = m_time;
                    AZ_Printf("IronHorizon", "driver: %s (at %.1f m, %.1f mph, %.0f tons)", m_driverStatus.c_str(), m_train->HeadPosition(),
                        m_train->Speed() * Mph, m_train->TotalMass() / 907.2);
                }
            }
            drive.horn = c.horn; drive.bell = c.bell; drive.headlight = c.headlight; drive.sand = c.sand; drive.emergency = c.emergency;
        }
        else
        {
            move(c.trainBrake, m_brakeMore, m_brakeLess, 0.4);
            move(c.independentBrake, m_indMore, m_indLess, 0.6);
            move(c.dynamicBrake, m_dynMore && c.throttle == 0, m_dynLess, 0.5);
            if (m_train->Steam())
            {
                auto& st = c.steam;
                move(st.regulator, m_regUp, m_regDown, 0.35);
                if (m_cutFwd) st.cutoff = AZ::GetMin(0.75, st.cutoff + 0.30 * dt);
                if (m_cutBack) st.cutoff = AZ::GetMax(-0.75, st.cutoff - 0.30 * dt);
                move(st.firing, m_fireUp, m_fireDown, 0.25);
                c.dynamicBrake = 0;
                c.throttle = 0;
            }
            drive = c;
        }
        if (!m_photoreal)
        {
            m_photoreal = Photoreal::Apply(m_environment, RayTracing::IsOn(), true);
        }
        // the seasons in real time (ih_seasons): the calendar runs a season every m_seasonSeconds, and the trees and
        // grass change when the calendar crosses into the next season (spring from 20 March, summer 21 June, autumn
        // 22 September, winter 21 December); the living ground grows and rests by the same calendar
        if (m_seasonSeconds > 0)
        {
            m_day += dt * (365.0 / 4.0) / m_seasonSeconds;
            const double d = std::fmod(m_day, 365.0);
            const int season = d >= 79 && d < 172 ? 0 : (d >= 172 && d < 265 ? 1 : (d >= 265 && d < 355 ? 2 : 3));
            if (season != m_shownSeason)
            {
                m_shownSeason = season;
                if (m_forest) m_forest->SetSeason(season);
                AZ_Printf("IronHorizon", "season: %s (day %.0f)", season == 0 ? "spring" : season == 1 ? "summer" : season == 2 ? "autumn" : "winter", d);
            }
        }
        // the ground's season (the terrain's material, ihSnow and ihAutumn 0-1): the grass turns to straw from early
        // September to late October and greens again through April; snow comes in December, lies through February
        // and melts in March
        {
            const double d = std::fmod(m_day, 365.0);
            const auto ramp = [](double x, double a, double b) { return AZ::GetClamp((x - a) / (b - a), 0.0, 1.0); };
            const float straw = float(d < 120 ? 1.0 - ramp(d, 80, 120) : ramp(d, 245, 300));
            // the calendar's snow, or the snow the weather has laid (white from about an inch)
            const float snow = AZStd::max(float(d < 90 ? 1.0 - ramp(d, 60, 88) : ramp(d, 335, 358)), AZStd::min(1.0f, m_sky.SnowDepth() * 40.0f));
            // in steps of 0.1 (each change has the terrain draw its ground again), and once more on reaching all or nothing (so the end of a change isn't left short)
            const auto ends = [](float now, float was) { return (now == 0.0f || now == 1.0f) && now != was; };
            // and how wet it is (Dec 4: rain darkens the soil, makes it shine, and stands in puddles on the flats)
            const float wet = std::round(m_sky.Wetness() * 10.0f) / 10.0f;
            // and the snow line on the mountains, in 50 m steps (only where there's ground that high: up to ~3,500 ft)
            const float snowLine = AZ::GetClamp(std::round(m_sky.FreezingLevel() / 50.0f) * 50.0f, -100.0f, 1500.0f);
            if (std::abs(straw - m_groundAutumn) > 0.1f || std::abs(snow - m_groundSnow) > 0.1f || wet != m_groundWet || snowLine != m_groundSnowLine ||
                ends(straw, m_groundAutumn) || ends(snow, m_groundSnow))
            {
                if (!s_terrainMaterial)
                {
                    AZ::Data::AssetId id;
                    AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath,
                        "materials/terrain/defaultpbrterrain.azmaterial", AZ::Data::s_invalidAssetType, false);
                    if (id.IsValid())
                    {
                        auto asset = AZ::Data::AssetManager::Instance().GetAsset<AZ::RPI::MaterialAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
                        asset.BlockUntilLoadComplete();
                        if (asset.IsReady())
                        {
                            // the same instance the terrain draws with (materials are shared per asset)
                            s_terrainMaterial = AZ::RPI::Material::FindOrCreate(asset);
                        }
                    }
                }
                if (s_terrainMaterial)
                {
                    const auto snowIndex = s_terrainMaterial->FindPropertyIndex(AZ::Name{"settings.ihSnow"});
                    const auto strawIndex = s_terrainMaterial->FindPropertyIndex(AZ::Name{"settings.ihAutumn"});
                    if (snowIndex.IsValid() && strawIndex.IsValid())
                    {
                        const auto wetIndex = s_terrainMaterial->FindPropertyIndex(AZ::Name{"settings.ihWet"});
                        if (wetIndex.IsValid()) s_terrainMaterial->SetPropertyValue(wetIndex, wet);
                        const auto lineIndex = s_terrainMaterial->FindPropertyIndex(AZ::Name{"settings.ihSnowLine"});
                        if (lineIndex.IsValid()) s_terrainMaterial->SetPropertyValue(lineIndex, snowLine >= 1500.0f ? 100000.0f : snowLine);
                        s_terrainMaterial->SetPropertyValue(snowIndex, snow);
                        s_terrainMaterial->SetPropertyValue(strawIndex, straw);
                        const auto t0 = std::chrono::steady_clock::now();
                        s_terrainMaterial->Compile();
                        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        AZ_Printf("IronHorizon", "ground: straw %.2f, snow %.2f, wet %.1f, snow line %.0f ft (%.1f ms)", straw, snow, wet, snowLine * 3.281f, ms);
                    }
                }
                m_groundAutumn = straw;
                m_groundSnow = snow;
                m_groundWet = wet;
                m_groundSnowLine = snowLine;
            }
        }
        // the time of day: the clock runs at m_hourRate; the sky is worked out again a few times a second at most
        if (m_hourRate != 0)
        {
            m_day += m_hourRate * dt / 24.0;
            m_hours = std::fmod(m_hours + m_hourRate * dt + 24.0, 24.0);
            m_skyDirty = true;
        }
        m_skyWait -= float(dt);
        if (m_skyDirty && m_skyWait <= 0 && m_photoreal)
        {
            if (Sky::Apply({m_sun, m_globalSky, m_environment}, m_hours))
            {
                m_skyDirty = false;
                m_skyWait = 0.2f;
            }
        }
        lap(1);   // controls, seasons, sky
        const double before = m_train->HeadPosition();
        m_train->Step(dt, drive, m_weather);
        WrapLap(*m_train);
        m_drive = drive;
        // high water over the rails shorts the track circuits: those blocks' signals show Stop (checked a few times a second)
        m_foulCheck -= float(dt);
        if (m_railway && m_forest && m_foulCheck <= 0.0f)
        {
            m_foulCheck = 0.5f;
            for (int b = 0; b < m_railway->BlockCount(); ++b)
            {
                const auto [from, to] = m_railway->BlockRange(b);
                bool wet = false;
                for (double s = from; s <= to && !wet; s += 25.0)
                {
                    const Sim::TrackPoint p = m_geometry->Main().At(s);
                    wet = m_forest->WaterLevelOnLine(float(p.position.x), float(p.position.y)) > float(p.position.z) + 0.01f;
                }
                m_railway->SetFouled(b, wet);
            }
        }
        // the industries: the quarry crushes and loads, the plant takes in and uses; a car is worked while it stands
        // still under the chute or over the pit (only on that industry's own track)
        {
            const Sim::TrackNetwork::Place at = m_railway ? m_railway->HeadPlace(m_playerMove) : Sim::TrackNetwork::Place{};
            for (size_t i = 0; i < m_industries.size(); ++i)
            {
                IndustrySite& site = m_industries[i];
                // while the switch is lined into its track the cars run on it (the head may be past its end while
                // spotting the last cars)
                site.sim.spot = (at.siding == site.siding || m_track->Lined(site.siding)) ? IndustrySpot(site) : -1.0e9;
                // the plant's pile (or room in its bins) is the economy's; the chute or pit only moves it
                Sim::World* w = m_towns && site.plant >= 0 ? &m_towns->World() : nullptr;
                const Sim::Cargo cargo = Sim::Cargo(site.sim.cargo);
                site.sim.make = 0;
                site.sim.clock = m_time;
                if (w)
                {
                    Sim::Plant& plant = w->plants[size_t(site.plant)];
                    if (site.sim.ships) site.sim.stock = site.sim.capacity = plant.stock[size_t(cargo)] * 907.2;
                    else { site.sim.stock = 0; site.sim.capacity = AZ::GetMax(0.0, plant.Capacity() - plant.stock[size_t(cargo)]) * 907.2; }
                }
                else site.sim.stock = site.sim.capacity = 0;
                const Sim::Spotting worked = Sim::Work(site.sim, *m_train, dt);
                if (w && worked.moved > 0)
                {
                    if (site.sim.ships) Sim::Collect(*w, site.station, cargo, worked.moved / 907.2);
                    else
                    {
                        const double pay = Sim::Deliver(*w, site.station, cargo, worked.moved / 907.2, worked.fromX, worked.fromY,
                                                        AZ::GetMax(0.0, m_time - worked.loadedAt) / 3600.0);
                        site.earned += pay;
                    }
                }
                if (worked.car >= 0 && worked.done && int(i) == m_commandSite) ++m_commandWorked;
                if (worked.moved > 0 && site.sim.ships) site.pouring = m_time;
                if (worked.moved > 0 && site.sim.ships && site.stream.IsValid()) FeedCarLoad(i, worked.car, site.sim.cargo, worked.moved);
                // a bulk pit: the car's doors open over the grate and it drops a few feet into the pit
                if (worked.moved > 0 && !site.sim.ships &&
                    (cargo == Sim::Cargo::Coal || cargo == Sim::Cargo::Stone || cargo == Sim::Cargo::IronOre))
                    DustFrom(site.sim.cargo, site.railPoint + AZ::Vector3(0, 0, 0.3f), worked.moved, 1.5f, 3.0f);
                // the telescoping spout: lowered to the car's rim while it loads (and a few seconds after), lifted clear
                // between trains, at about a foot a second
                if (site.stream.IsValid())
                {
                    const bool lowered = m_time - site.pouring < 3.0 || (m_flooding && int(i) == m_commandSite);
                    const float was = site.chuteLow;
                    site.chuteLow = AZ::GetClamp(site.chuteLow + (lowered ? 1.0f : -1.0f) * float(dt) * 0.15f, 0.0f, 1.0f);
                    site.streamShown = site.chuteLow > 0.5f;
                    if (site.chuteLow != was || !site.chutePlaced)
                    {
                        site.chutePlaced = true;
                        AZ::Transform tm = site.streamTm;
                        const float mouth = 6.3f - 2.25f * site.chuteLow;   // m over the rail: 6.3 lifted, 4.05 at a car's rim
                        tm.SetTranslation(tm.GetTranslation() + AZ::Vector3(0, 0, mouth));
                        AZ::TransformBus::Event(site.stream, &AZ::TransformBus::Events::SetWorldTM, tm);
                    }
                }
            }
        }
        m_railway->Update();
        ShowPiles();
        SyncPilePatches(float(dt));
        StepShuttles(dt);
        PlayerAtStop();
        if (!m_townsBuilt && m_trackRender && m_trackRender->fp && m_trackQueue.empty()) { m_townsBuilt = true; BuildTowns(); }
        if (m_towns) m_towns->Update(float(dt), m_streamCamera, m_time);
        StepTables(dt);
        if (m_ai)
        {
            m_ai->Step(dt, Sim::DriveOnRailway(m_aiDriver, *m_ai, *m_railway, m_aiMove, m_aiLimit, dt), m_weather);
            WrapLap(*m_ai, m_aiRoute.get());
        }
        for (auto& cut : m_cuts)
        {
            cut->train->Step(dt, Sim::Controls{}, m_weather);
            WrapLap(*cut->train, cut->route.get());
        }
        CoupleUp();
        CheckCollision();
        CheckWork();
        m_odometer += std::fabs(m_train->HeadPosition() - before);
        lap(2);   // the physics, the railway, the other trains
        PlaceTrain();
        lap(3);
        ShowSignals();
        UpdateCamera(float(dt));
        lap(4);
        UpdateSound(float(dt));
        lap(5);
        if (m_forest && m_camera.IsValid())
        {
            AZ::Transform cam = AZ::Transform::CreateIdentity();
            AZ::TransformBus::EventResult(cam, m_camera, &AZ::TransformBus::Events::GetWorldTM);
            m_forest->SetDay(m_day);
            m_forest->Update(cam.GetTranslation());
        }
        if (m_camera.IsValid())
        {
            AZ::Transform cam = AZ::Transform::CreateIdentity();
            AZ::TransformBus::EventResult(cam, m_camera, &AZ::TransformBus::Events::GetWorldTM);
            m_streamCamera = cam.GetTranslation();
        }
        lap(6);
        if (m_patch)
        {
            m_patch->Step(3);   // a few passes a frame: you see it slide and slump
            m_patch->Weather(m_sky.RainFall(), float(dt));   // rain on it runs off, soaks in and carries the ground away
            m_patch->Update(float(dt));
        }
        // the weather: the sky follows it, the rails get wet, the rain or snow falls round the camera
        m_sky.SetClock(std::fmod(m_day, 365.0), m_hours);
        if (m_sky.Update(dt)) m_skyDirty = true;
        // the lake freezes over in the cold (Dec 4): clear ice once it's ~2 in thick, white once snow lies on it; open
        // water again when it melts
        if (m_lake)
        {
            const int state = m_sky.LakeIce() < 0.05f ? 0 : (m_sky.SnowDepth() > 0.02f ? 2 : 1);
            if (state != m_lakeState)
            {
                static const char* mats[] = {"assets/materials/lakewater.azmaterial", "assets/materials/lakeice.azmaterial", "assets/materials/terrainsnow.azmaterial"};
                AZ::Data::AssetId id;
                AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath, mats[state], AZ::Data::s_invalidAssetType, false);
                if (id.IsValid())
                {
                    AZ::Render::MaterialComponentRequestBus::Event(m_lake->GetId(), &AZ::Render::MaterialComponentRequests::SetMaterialAssetIdOnDefaultSlot, id);
                    m_lakeState = state;
                }
            }
            if (m_lakeState == 0) UpdateLakeSurface(float(dt));
        }
        // snow on the track (Dec 4): it builds up on the track bed as everywhere, and the lead unit ploughs it off as it
        // goes; then it builds up again behind. The train feels what's lying where each car stands (Sim::Train).
        {
            const size_t segments = size_t(m_track->Length() / 10.0) + 1;
            if (m_trackSnow.size() != segments) m_trackSnow.assign(segments, m_sky.SnowDepth());
            const float depth = m_sky.SnowDepth();
            const float fell = AZStd::max(0.0f, depth - m_trackSnowWas);
            for (float& t : m_trackSnow) t = AZStd::min(t + fell, depth);   // falls as everywhere; melts as everywhere
            m_trackSnowWas = depth;
            auto plough = [&](const Sim::Train& train)
            {
                const double a = AZStd::min(train.HeadPosition(), train.TailPosition()), b = AZStd::max(train.HeadPosition(), train.TailPosition());
                for (size_t k = size_t(AZStd::max(0.0, a / 10.0)); k < segments && k * 10.0 <= b + 10.0; ++k) m_trackSnow[k] = 0.0f;
            };
            plough(*m_train);
            if (m_ai) plough(*m_ai);
            auto* snow = &m_trackSnow;
            m_weather.snowOnTrack = [snow](double s) { const size_t k = size_t(AZStd::max(0.0, s / 10.0)); return k < snow->size() ? double((*snow)[k]) : 0.0; };
            UpdateLeaves();
            // and the track bed drawn as the snow lies on it near the camera
            float track = 1.0f;
            if (depth > 0.004f)
            {
                // the nearest spot of the line to the camera, near enough (the train's own spot, or where the lineside shot looks)
                const double s = m_view == View::Lineside && m_linesideAt >= 0 ? m_linesideAt : m_train->HeadPosition();
                const size_t k = size_t(AZStd::max(0.0, s / 10.0));
                track = k < segments ? m_trackSnow[k] / depth : 1.0f;
            }
            if (m_forest) m_forest->SetSnow(depth, track);
            if (m_forest) m_forest->SetWet(m_sky.Wetness() * AZStd::min(1.0f, m_sky.Rain() * 3.0f + 0.3f));
            if (m_forest) m_forest->SetSnowLine(m_sky.FreezingLevel() > 1500.0f ? 100000.0f : m_sky.FreezingLevel());
            // the wind: trees and grass sway with it (a gale several times a breeze), and it pushes on the train (a head
            // wind adds to the air drag, a tail wind takes from it)
            if (m_forest)
            {
                const float strength = AZ::GetClamp(std::pow(m_sky.Wind() / 5.0f, 1.5f), 0.1f, 4.0f);
                m_forest->SetWind(strength, AZ::Vector2(std::cos(m_sky.WindDirection()), std::sin(m_sky.WindDirection())));
            }
            {
                AZ::Vector3 heading = OnTrack(m_train->HeadPosition(), 0).GetBasisX();
                if (m_train->Speed() < 0.0) heading = -heading;
                const AZ::Vector2 windTo(std::cos(m_sky.WindDirection()), std::sin(m_sky.WindDirection()));
                // the train's air drag works on the wind along it at about car height (~70% of the tree-top figure)
                m_weather.windAlong = -0.7 * double(m_sky.Wind()) * double(windTo.GetX() * heading.GetX() + windTo.GetY() * heading.GetY());
            }
            // the trains (Dec 4): snow settles on the roofs while it snows and the train stands or crawls, and blows off
            // once it's going (from ~25 mph); rain wets the paint while it rains, and it dries off
            {
                const float mph = float(std::fabs(m_train->Speed()) * Mph);
                const float settle = m_sky.Snow() > 0.05f && mph < 20.0f ? m_sky.Snow() * float(dt) / 90.0f : 0.0f;
                const float blow = mph > 25.0f ? float(dt) * (mph - 25.0f) / 400.0f : 0.0f;
                const float melt = m_sky.Snow() < 0.05f ? float(dt) / 900.0f : 0.0f;
                m_stockSnow = AZ::GetClamp(m_stockSnow + settle - blow - melt, 0.0f, 1.0f);
                m_stockWet = m_sky.Rain() > 0.05f ? AZStd::min(1.0f, m_stockWet + m_sky.Rain() * float(dt) / 20.0f) : AZStd::max(0.0f, m_stockWet - float(dt) / 300.0f);
                if (std::fabs(m_stockSnow - m_stockSnowSent) > 0.03f || std::fabs(m_stockWet - m_stockWetSent) > 0.05f ||
                    (m_stockSnow == 0.0f && m_stockSnowSent > 0.0f) || (m_stockWet == 0.0f && m_stockWetSent > 0.0f))
                {
                    static const char* stock[] = {"dieselbody", "dieselstripe", "dieselframe", "stocktruck", "steambody", "steamsmokebox",
                                                  "tenderbody", "boxcarbody", "hopperbody"};
                    for (const char* name : stock)
                    {
                        AZ::Data::AssetId id;
                        AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath,
                            AZStd::string::format("assets/materials/%s.azmaterial", name).c_str(), AZ::Data::s_invalidAssetType, false);
                        if (!id.IsValid()) continue;
                        auto asset = AZ::Data::AssetManager::Instance().FindAsset<AZ::RPI::MaterialAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
                        if (!asset.IsReady()) continue;
                        auto mat = AZ::RPI::Material::FindOrCreate(asset);   // the instance the stock draws with (shared per asset)
                        if (!mat) continue;
                        const auto snow = mat->FindPropertyIndex(AZ::Name("wind.snowCover"));
                        const auto wet = mat->FindPropertyIndex(AZ::Name("wind.wetness"));
                        if (snow.IsValid()) mat->SetPropertyValue(snow, m_stockSnow);
                        if (wet.IsValid()) mat->SetPropertyValue(wet, m_stockWet);
                        mat->Compile();
                    }
                    m_stockSnowSent = m_stockSnow;
                    m_stockWetSent = m_stockWet;
                }
            }
        }
        // the water: the sun dries it (higher sun, more; less in winter), the flood water and the lake follow it
        {
            const double d = std::fmod(m_day, 365.0);
            const float summer = float(0.5 - 0.5 * std::cos((d - 15.0) / 365.0 * 6.2832));   // 0 mid-January .. 1 mid-July
            const float sun = AZ::GetClamp(float(Sky::SunElevation(m_hours)) / 50.0f, 0.0f, 1.0f);
            m_sky.SetSun(sun * (0.25f + 0.75f * summer));
        }
        // the graphics settings: read once (a first run gets the High preset fitted to this route, and saves it), applied
        // once the forest's materials are in
        if (!m_graphicsLoaded)
        {
            bool existed = false;
            if (!m_graphics.Load("@user@/IronHorizon/graphics.cfg", existed) && !existed)
            {
                m_graphics = GraphicsSettings::Make(GraphicsSettings::High, m_track->Length() / MetresPerMile);
                m_graphics.Save("@user@/IronHorizon/graphics.cfg");
            }
            m_graphicsLoaded = true;
        }
        if (!m_graphicsApplied && m_forest && m_forest->GrassReady()) ApplyGraphics();
        if (m_forest)
        {
            // the front 80 m (the engines and first cars, where the blast is; a straight line stays on the track that short)
            const double back = m_train->HeadPosition() > m_train->TailPosition() ? -80.0 : 80.0;
            const AZ::Vector3 head = OnTrack(m_train->HeadPosition(), 0).GetTranslation(), tail = OnTrack(AZ::GetMax(0.0, m_train->HeadPosition() + back), 0).GetTranslation();
            m_forest->SetTrain(AZ::Vector4(head.GetX(), head.GetY(), tail.GetX(), tail.GetY()), float(std::fabs(m_train->Speed())));
            // shallow water freezes long before the lake: the ponds and floods are iced over by the time the lake has
            // an inch and a half (and thaw with it)
            m_forest->SetWater(m_sky.Flood(), m_sky.FloodRiver(), m_sky.Lake(), m_sky.Groundwater(), AZStd::min(1.0f, m_sky.LakeIce() / 0.04f));
            m_forest->StepPonds(dt, m_sky.Runoff(), m_sky.RainFall(), m_sky.PondLoss());
        }
        if (m_lake && std::fabs(m_sky.Lake() - m_lakeShown) > 0.005f)
        {
            // the lake's own water moves up and down its bed (empty at its 79 ft deepest; over its shore the flood
            // water carries on round it)
            m_lakeShown = m_sky.Lake();
            AZ::TransformBus::Event(m_lake->GetId(), &AZ::TransformBus::Events::SetWorldTranslation, AZ::Vector3(0.0f, 0.0f, m_lakeShown));
        }
        m_weather.wetRail = m_sky.WetRail();
        // floods and ponds over the line: the train feels the water where each car stands (Sim::Train)
        if (m_forest)
        {
            Forest* forest = m_forest.get();
            m_weather.waterOverRail = [forest](const Sim::Vec3& rail) { return double(forest->WaterLevelOnLine(float(rail.x), float(rail.y))) - rail.z; };
        }
        {
            AZ::Transform eye = AZ::Transform::CreateIdentity();
            AZ::TransformBus::EventResult(eye, m_camera, &AZ::TransformBus::Events::GetWorldTM);
            m_sky.Draw(AZ::RPI::Scene::GetSceneForEntityId(GetEntityId()), eye.GetTranslation(), m_time);
            // the water the trains throw in the floods (the player's, the AI freight)
            {
                const float sdt = AZStd::min(float(dt), 0.05f);
                if (m_sprayTest > 0.0f) m_sprayTest = AZStd::max(0.0f, m_sprayTest - sdt);
                EmitSpray(*m_train, *m_track, sdt);
                if (m_ai && m_aiTrack) EmitSpray(*m_ai, *m_aiTrack, sdt);
                for (auto& sh : m_shuttles) EmitSpray(*sh->train, *sh->track, sdt);
                const float wd = m_sky.WindDirection(), ws = m_sky.Wind();
                m_spray.Step(sdt, AZ::Vector3(std::cos(wd) * ws, std::sin(wd) * ws, 0.0f));
                m_spray.Draw(AZ::RPI::Scene::GetSceneForEntityId(GetEntityId()), eye.GetTranslation(), m_time);
                if (m_dustTest > 0.0f && m_dustTestSite >= 0 && size_t(m_dustTestSite) < m_industries.size())
                {
                    const IndustrySite& site = m_industries[size_t(m_dustTestSite)];
                    const double t = AZ::GetMin(double(m_dustTest), 1.0 * sdt * 60.0);
                    m_dustTest -= float(t);
                    DustFrom(site.sim.cargo, site.railPoint + AZ::Vector3(0, 0, 4.0f), t * 1000.0, m_dustTestDrop, 2.1f);
                    if (m_dustTest <= 0.0f)
                        AZ_Printf("IronHorizon", "ih_industry: dust test dropped; %zu puffs, %.3f kg in the air", m_dust.Count(), m_dust.Airborne());
                }
                EmitExhaust(sdt);
                // the dust from loadouts, piles and pits
                m_dust.Step(sdt, AZ::Vector3(std::cos(wd) * ws, std::sin(wd) * ws, 0.0f), -1.0e9f);
                m_dust.Draw(eye.GetTranslation(), sdt);
                GroundPatch::SetCamera(eye.GetTranslation());
            }
            // drops and frost on the "lens" (outside views; there's no cab view)
            float aspect = 16.0f / 9.0f;
            if (auto* viewports = AZ::Interface<AZ::RPI::ViewportContextRequestsInterface>::Get())
            {
                if (auto viewport = viewports->GetDefaultViewportContext())
                {
                    const auto size = viewport->GetViewportSize();
                    if (size.m_height > 0) aspect = float(size.m_width) / float(size.m_height);
                }
            }
            const float cameraSpeed = eye.GetTranslation().GetDistance(m_lastEye) / float(AZ::GetMax(dt, 0.001));
            m_lastEye = eye.GetTranslation();
            m_sky.DrawScreen(AZ::RPI::Scene::GetSceneForEntityId(GetEntityId()), aspect, m_time, AZ::GetMin(cameraSpeed, 40.0f));
        }
        if (m_hud) DrawHud();
        m_bridge.Tick(deltaTime);
        lap(7);
    }

    void TestLineComponent::UpdateSound(float dt)
    {
        if (!m_train || !m_camera.IsValid() || m_cars.empty() || m_cars.front().body.empty() || !m_cars.front().body.front().entity)
        {
            return;
        }
        if (!m_sound.Running())
        {
            m_sound.Start();
        }
        AZ::Transform cam = AZ::Transform::CreateIdentity(), loco = AZ::Transform::CreateIdentity();
        AZ::TransformBus::EventResult(cam, m_camera, &AZ::TransformBus::Events::GetWorldTM);
        AZ::TransformBus::EventResult(loco, m_cars.front().body.front().entity->GetId(), &AZ::TransformBus::Events::GetWorldTM);
        Sound::State s;
        s.speed = m_train->Speed();
        s.travelled = m_odometer;
        s.steam = m_train->Steam() != nullptr;
        s.work = s.steam ? m_drive.steam.regulator : m_drive.throttle / 8.0;
        s.whistle = m_drive.horn || m_drive.steam.whistle;
        s.bell = m_drive.bell;
        s.braking = AZ::GetMax(m_drive.trainBrake, m_drive.independentBrake);
        if (m_power == Power::Content)
        {
            const auto it = m_content.find(m_contentId);
            if (it != m_content.end())
            {
                if (it->second.wheelRadius > 0.3) s.driver = it->second.wheelRadius * 2.0;
                s.engines = it->second.hasPivots ? 2 : 1;
            }
        }
        else if (m_power == Power::Steam)
        {
            s.engines = 2;   // our own 4-8-8-4
        }
        // the stack is near the front of a steam engine, the prime mover in the middle of a diesel: near enough
        s.distance = cam.GetTranslation().GetDistance(loco.GetTranslation());
        s.inCab = m_view == View::Cab;
        s.rain = m_sky.Rain();
        s.wind = m_sky.Wind();
        m_sound.Update(dt, s);
        float thunder = 0.0f;
        while (m_sky.TakeThunder(thunder)) m_sound.Thunder(thunder);
    }

    void TestLineComponent::UpdateCamera(float dt)
    {
        if (!m_camera.IsValid() || m_cars.empty() || m_cars.front().body.empty() || !m_cars.front().body.front().entity)
        {
            return;
        }
        if (m_tourSeconds > 0)
        {
            m_tourLeft -= dt;
            if (m_tourLeft <= 0)
            {
                // cab, chase, low beside the line (the train runs past), chase, high on the bank looking down
                struct Shot { View view; float side, height; };
                // (the high shot stays inside the cleared right of way, ~50 ft each side: the woods start ~65 ft out; Dec 4,
                // a shot at 90 ft out put the camera inside a tree)
                static const Shot shots[] = {{View::Chase, 0, 0}, {View::Lineside, 6.5f, 1.6f}, {View::Chase, 0, 0}, {View::Lineside, 15.0f, 9.0f}};
                const Shot& shot = shots[m_tourStep++ % 4];
                m_view = shot.view;
                m_lookYaw = 0;
                m_lookPitch = 0;
                if (shot.view == View::Lineside)
                {
                    // far enough ahead that the train comes up to it and past during the shot
                    const double ahead = AZ::GetMax(120.0, m_train->Speed() * m_tourSeconds * 0.6);
                    m_linesideAt = AZ::GetMin(m_train->HeadPosition() + ahead, m_track->Length() - 1.0);
                    m_linesideSide = (m_tourStep / 4) % 2 ? -shot.side : shot.side;
                    m_linesideHeight = shot.height;
                }
                m_tourLeft = m_tourSeconds;
            }
        }
        AZ::Transform loco = AZ::Transform::CreateIdentity();
        AZ::TransformBus::EventResult(loco, m_cars.front().body.front().entity->GetId(), &AZ::TransformBus::Events::GetWorldTM);
        PlaceLights(loco);
        AZ::Transform view = loco;
        if (m_view == View::Cab)
        {
            // The engineer's seat: the right-hand side of the cab, looking ahead through the windshield. An imported
            // steam engine's cab is at its back end (the Big Boy: the last 4 m of its 25.7 m), its eye about 3.9 m up.
            AZ::Vector3 seat = m_train->Steam() ? AZ::Vector3(-11.2f, -0.95f, 4.05f) : AZ::Vector3(7.55f, -0.72f, 3.55f);
            if (m_power == Power::Content && m_train->Steam())
            {
                const auto it = m_content.find(m_contentId);
                if (it != m_content.end() && it->second.length > 0)
                {
                    seat = AZ::Vector3(float(-it->second.length * 0.5 + 2.6), -0.85f, 3.9f);
                }
            }
            view.SetTranslation(loco.TransformPoint(seat));
            const AZ::Quaternion look = AZ::Quaternion::CreateRotationZ(m_lookYaw) * AZ::Quaternion::CreateRotationY(-m_lookPitch);
            // the camera looks along its +Y; the loco faces +X
            view.SetRotation(loco.GetRotation() * look * AZ::Quaternion::CreateRotationZ(-AZ::Constants::HalfPi));
        }
        else if (m_view == View::Chase)
        {
            static AZ::Vector3 smooth = AZ::Vector3::CreateZero();
            const AZ::Vector3 want = loco.GetTranslation() - loco.GetBasisX() * 38.0f + AZ::Vector3(0, 0, 14.0f) + loco.GetBasisY() * 10.0f;
            smooth = smooth.IsZero() ? want : smooth.Lerp(want, AZ::GetMin(1.0f, dt * 2.0f));
            const AZ::Vector3 target = loco.GetTranslation() + AZ::Vector3(0, 0, 3.0f);
            view = AZ::Transform::CreateLookAt(smooth, target);
        }
        else if (m_view == View::Ground && m_patch)
        {
            // looking down at the patch from a corner, as you'd stand watching a digger
            const AZ::Vector3 centre = m_patch->Centre();
            view = AZ::Transform::CreateLookAt(centre + AZ::Vector3(-8.0f, -11.0f, 6.0f), centre - AZ::Vector3(0, 0, 1.2f));
        }
        else
        {
            const double head = m_train->HeadPosition();
            if (m_linesideAt < 0 || head > m_linesideAt + 220 || head < m_linesideAt - 900)
            {
                m_linesideAt = AZ::GetMin(head + 350.0, m_track->Length() - 1.0);
            }
            const AZ::Transform spot = OnTrack(m_linesideAt, 0);
            const auto ground = [](float x, float y, float fallback)
            {
                bool exists = false;
                float h = 0.0f;
                AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                    x, y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                return exists ? h : fallback;
            };
            // Dec 5 (the line raised on banks, cut into hillsides): stand on the side whose ground is lower (unless the
            // filming asked for a side), never under the ground, and high enough to see the train over the bank or the
            // cut's edge between
            float side = m_linesideSide;
            const float railZ = spot.GetTranslation().GetZ();
            if (m_tourSeconds <= 0.0f)
            {
                const AZ::Vector3 a = spot.GetTranslation() + spot.GetBasisY() * side, b = spot.GetTranslation() - spot.GetBasisY() * side;
                if (ground(b.GetX(), b.GetY(), railZ) + 1.0f < ground(a.GetX(), a.GetY(), railZ)) side = -side;
            }
            AZ::Vector3 eye = spot.GetTranslation() + spot.GetBasisY() * side + AZ::Vector3(0, 0, m_linesideHeight);
            eye.SetZ(AZ::GetMax(eye.GetZ(), ground(eye.GetX(), eye.GetY(), -1e6f) + m_linesideHeight));
            const AZ::Vector3 target = loco.GetTranslation() + AZ::Vector3(0, 0, 2.5f);
            for (int pass = 0; pass < 3; ++pass)
            {
                float lift = 0.0f;
                for (int k = 1; k < 10; ++k)
                {
                    const float t = float(k) / 10.0f;
                    const AZ::Vector3 q = eye + (target - eye) * t;
                    const float clear = ground(q.GetX(), q.GetY(), -1e6f) + 0.6f - q.GetZ();
                    if (clear > 0.0f) lift = AZ::GetMax(lift, clear / AZ::GetMax(0.1f, 1.0f - t));   // raise the eye so the sight line clears it
                }
                if (lift <= 0.0f) break;
                eye.SetZ(eye.GetZ() + AZ::GetMin(lift, 40.0f));
            }
            view = AZ::Transform::CreateLookAt(eye, target);
        }
        if (m_watch >= 0 && m_watch < int(m_shuttles.size()) && m_shuttles[m_watch]->train && m_shuttles[m_watch]->track)
        {
            // watching one of the other trains (Dec 5, the owner: "so i can watch the train on them"): from behind and
            // above its lead car, the way it's going
            const Shuttle& sh = *m_shuttles[m_watch];
            const double head = sh.dir >= 0 ? sh.train->HeadPosition() : sh.train->TailPosition();
            const Sim::TrackPoint tp = sh.track->At(head);
            AZ::Vector3 f = V(tp.forward) * float(sh.dir >= 0 ? 1 : -1);
            f.SetZ(0);
            f.NormalizeSafe();
            const AZ::Vector3 side = AZ::Vector3::CreateAxisZ().Cross(f).GetNormalizedSafe();
            const AZ::Vector3 at = V(tp.position) + AZ::Vector3(0, 0, 2.0f);
            view = AZ::Transform::CreateLookAt(at - f * 38.0f + side * 14.0f + AZ::Vector3(0, 0, 12.0f), at + f * 25.0f);
        }
        if (m_camFixed)
        {
            view = AZ::Transform::CreateLookAt(m_camEye, m_camAt);
        }
        if (m_freeze)
        {
            AZ::Transform held = AZ::Transform::CreateIdentity();
            AZ::TransformBus::EventResult(held, m_camera, &AZ::TransformBus::Events::GetWorldTM);
            if (m_freezeSpin != 0)
            {
                held.SetRotation(AZ::Quaternion::CreateRotationZ(AZ::DegToRad(m_freezeSpin) * dt) * held.GetRotation());
                AZ::TransformBus::Event(m_camera, &AZ::TransformBus::Events::SetWorldTM, held);
            }
            return;
        }
        if (m_portrait)
        {
            // roll about the camera's look axis (+Y)
            view.SetRotation(view.GetRotation() * AZ::Quaternion::CreateRotationY(AZ::Constants::HalfPi));
        }
        AZ::TransformBus::Event(m_camera, &AZ::TransformBus::Events::SetWorldTM, view);
    }

    void TestLineComponent::PlaceLights(const AZ::Transform& loco)
    {
        // Where they sit on our AC diesel (Tools/make_world.py): the headlight pair high on the nose, the ditch lights
        // out wide on the pilot, all aimed a few degrees down the track. A spot light shines along its +Z.
        struct Mount { float x, y, z, pitch; };
        static const Mount diesel[4] = {{10.92f, 0.22f, 2.76f, 2.0f}, {10.92f, -0.22f, 2.76f, 2.0f},
                                        {11.45f, 1.20f, 1.26f, 5.0f}, {11.45f, -1.20f, 1.26f, 5.0f}};
        // the 4-8-8-4: one big headlight on the smokebox; the other lamps stay dark
        static const Mount steam[4] = {{12.30f, 0.0f, 4.25f, 1.5f}, {12.30f, 0.0f, 4.25f, 1.5f},
                                       {12.30f, 0.0f, 4.25f, 1.5f}, {12.30f, 0.0f, 4.25f, 1.5f}};
        const bool isSteam = m_train && m_train->Steam();
        const Mount* mounts = isSteam ? steam : diesel;
        if (m_lightIntensity.empty())
        {
            for (const AZ::EntityId& id : m_lights)
            {
                float intensity = 0;
                AZ::Render::AreaLightRequestBus::EventResult(intensity, id, &AZ::Render::AreaLightRequests::GetIntensity);
                m_lightIntensity.push_back(intensity);
            }
        }
        if (m_lightsOn != m_controls.headlight)
        {
            m_lightsOn = m_controls.headlight;
            for (size_t i = 0; i < m_lights.size(); ++i)
            {
                const bool lit = m_lightsOn && (!isSteam || i == 0);
                const float intensity = lit ? m_lightIntensity[i] * (isSteam ? 1.3f : 1.0f) : 0.0f;
                AZ::Render::AreaLightRequestBus::Event(m_lights[i], [intensity](AZ::Render::AreaLightRequests* light) { light->SetIntensity(intensity); });
            }
        }
        for (size_t i = 0; i < m_lights.size() && i < 4; ++i)
        {
            const Mount& m = mounts[i];
            AZ::Transform tm = loco;
            tm.SetTranslation(loco.TransformPoint(AZ::Vector3(m.x, m.y, m.z)));
            tm.SetRotation(loco.GetRotation() * AZ::Quaternion::CreateRotationY(AZ::DegToRad(90.0f + m.pitch)));
            AZ::TransformBus::Event(m_lights[i], &AZ::TransformBus::Events::SetWorldTM, tm);
        }
    }

    void TestLineComponent::DrawSteamGauges(const AZStd::function<void(const AZStd::string&, const AZ::Color&, float)>& line)
    {
        const Sim::SteamEngine* b = m_train->Steam();
        const auto& st = m_controls.steam;
        const AZ::Color white(0.95f, 0.95f, 0.92f, 1.0f), dim(0.7f, 0.72f, 0.75f, 1.0f), amber(1.0f, 0.72f, 0.25f, 1.0f), red(1.0f, 0.35f, 0.3f, 1.0f);
        const double cut = st.cutoff * 100;
        if (!m_easyMode)
        {
            line(AZStd::string::format("Regulator %.0f%%  ·  cut-off %s %.0f%%", st.regulator * 100,
                cut > 2 ? "fwd" : (cut < -2 ? "back" : "mid"), std::fabs(cut)), white, 1.0f);
        }
        line(AZStd::string::format("Boiler %.0f psi  ·  chest %.0f psi%s", b->BoilerPressure(), b->SteamChest(),
            b->SafetyValves() ? "  ·  SAFETY VALVES" : ""), b->SafetyValves() ? amber : white, 1.0f);
        const AZ::Color glass = b->Dead() ? red : (b->LowWater() ? red : white);
        line(AZStd::string::format("Water glass %.0f%%  ·  fire %.0f%%%s%s", b->WaterGlass(), b->FireHeat() * 100,
            st.injector || (st.autoFireman && b->WaterGlass() < 80) ? "  ·  injector" : "",
            b->Dead() ? "  ·  FUSIBLE PLUG GONE" : (b->LowWater() ? "  ·  LOW WATER" : "")), glass, 1.0f);
        line(AZStd::string::format("Tender %.0f gal  ·  %.1f t coal  ·  %s%s%s", b->TenderWater() / 3.785, b->TenderCoal() / 1000,
            st.autoFireman ? "fireman firing" : "you're firing", st.cylinderCocks ? "  ·  cocks open" : "",
            m_train->Slipping() ? "  ·  SLIPPING" : ""), m_train->Slipping() ? red : dim, 1.0f);
    }

    AZ::Vector2 TestLineComponent::CursorInHud() const
    {
        AZ::Vector2 n = AZ::Vector2::CreateZero();
        AzFramework::InputSystemCursorRequestBus::EventResult(n, AzFramework::InputDeviceMouse::Id,
            &AzFramework::InputSystemCursorRequests::GetSystemCursorPositionNormalized);
        return AZ::Vector2(n.GetX() * m_hudW, n.GetY() * 1080.0f);
    }

    void TestLineComponent::ShowCursor(bool show)
    {
        // the pointer shows in easy mode (for the speed ring and the buttons) except while looking round
        const bool want = show && m_easyMode;
        if (want == m_cursorShown) return;
        m_cursorShown = want;
        AzFramework::InputSystemCursorRequestBus::Event(AzFramework::InputDeviceMouse::Id,
            &AzFramework::InputSystemCursorRequests::SetSystemCursorState,
            want ? AzFramework::SystemCursorState::UnconstrainedAndVisible : AzFramework::SystemCursorState::ConstrainedAndHidden);
    }

    void TestLineComponent::DialTo(const AZ::Vector2& at)
    {
        // the ring runs from 0 at the lower left, clockwise over the top, to top speed at the lower right
        const float a0 = 3.14159265f * 0.75f, sweep = 3.14159265f * 1.5f;
        float a = std::atan2(at.GetY() - m_dialCentre.GetY(), at.GetX() - m_dialCentre.GetX()) - a0;
        while (a < 0) a += 6.2831853f;
        float t = a / sweep;
        if (t > 1.0f) t = t > 1.0f + (6.2831853f - sweep) / sweep * 0.5f ? 0.0f : 1.0f;   // the gap at the bottom: the nearer end
        const double top = (m_train->Steam() ? 80.0 : 70.0) / Mph;
        m_easySpeed = (m_easyBack ? -1.0 : 1.0) * t * top;
        m_easyBrake = 0;
        EndDriverCommand(false);
    }

    void TestLineComponent::HudClick(int id)
    {
        if (id == 100 || id == 102)
        {
            // back / forward: that way, at least walking pace (the ring sets how fast)
            m_easyBack = id == 100;
            const double v = AZ::GetMax(std::fabs(m_easySpeed), 5.0 / Mph);
            m_easySpeed = m_easyBack ? -v : v;
            m_easyBrake = 0;
            EndDriverCommand(false);
            return;
        }
        if (id == 101)
        {
            m_easySpeed = 0;
            EndDriverCommand(false);
            return;
        }
        if (id >= 0 && id <= 6)
        {
            StartDriverCommand(id);
        }
    }

    void TestLineComponent::StartDriverCommand(int command)
    {
        m_driverCommand = command;
        m_commandTime = 0;
        m_commandCuts = m_cuts.size();
        m_commandFrom = m_train->HeadPosition();
        m_playerDriver = Sim::AutoDriver();
        m_driverStatus.clear();
        if (command == 0)
        {
            // Drive to: the next siding ahead, stopping at its far end (or near the end of the line)
            m_commandTarget = m_track->Length() - 150.0;
            m_commandPlace = "the end of the line";
            for (int i = 0; i < m_track->SidingCount(); ++i)
            {
                const double end = m_track->RouteTo(i) - 40.0;
                if (end > m_train->HeadPosition() + 300.0 && end < m_commandTarget)
                {
                    m_commandTarget = end;
                    m_commandPlace = m_track->Siding(i).name;
                }
            }
        }
        if (command == 1 && m_cuts.empty())
        {
            Say("Couple: no cars standing to couple to");
            m_driverCommand = -1;
        }
        if (command == 5)
        {
            // Load (or unload): at an industry's track, spot the cars under its chute or over its pit one by one
            m_commandSite = -1;
            m_commandWorked = 0;
            m_flooding = false;
            const Sim::TrackNetwork::Place at = m_railway->HeadPlace(m_playerMove);
            // on this track, the site with a car to work (the nearest), else any (to say why there's nothing to do)
            double best = 1.0e18;
            for (size_t i = 0; i < m_industries.size(); ++i)
            {
                const int k = m_industries[i].siding;
                const double h = m_train->HeadPosition();
                if (at.siding != k && !(m_track->Lined(k) && h > m_track->RouteFrom(k) - 300.0 && h < m_track->RouteTo(k) + 300.0)) continue;
                const double next = Sim::NextSpot(m_industries[i].sim, *m_train);
                const double d = next < -1.0e8 ? 1.0e17 : std::fabs(next - m_train->HeadPosition());
                if (d < best) { best = d; m_commandSite = int(i); }
            }
            // not at an industry: at a town's depot, its team track takes what the town needs (food, goods, fuel,
            // lumber, concrete), unloaded into trucks a car at a time
            if (m_commandSite < 0 && m_towns)
            {
                const Sim::World& w = m_towns->World();
                const AZ::Vector3 head = OnTrack(m_train->HeadPosition(), 0.0).GetTranslation();
                float nearest = 600.0f;
                m_commandTown = -1;
                for (size_t i = 0; i < w.stations.size(); ++i)
                {
                    const Sim::Station& st = w.stations[i];
                    if (st.town < 0) continue;
                    const float d = AZ::Vector2(float(st.x) - head.GetX(), float(st.y) - head.GetY()).GetLength();
                    if (d < nearest) { nearest = d; m_commandTown = int(i); }
                }
                bool any = false;
                if (m_commandTown >= 0)
                    for (const auto& car : m_train->Cars())
                        any = any || (car.spec.cargo >= 0 && car.spec.loadMass > 1.0 && Sim::Accepts(w, m_commandTown, Sim::Cargo(car.spec.cargo)));
                if (any) { m_commandSite = -2; m_commandPay = 0; m_commandTime = 0; return; }
            }
            if (m_commandSite < 0)
            {
                AZStd::string where;
                for (const IndustrySite& site : m_industries)
                {
                    if (where.find(site.sim.name.c_str()) != AZStd::string::npos) continue;
                    where += AZStd::string::format("%s%s (%s)", where.empty() ? "" : ", ", site.sim.name.c_str(), m_track->Siding(site.siding).name);
                }
                Say(AZStd::string::format("Load: pull onto an industry's track (%s), or stop at a town's depot with what it needs", where.c_str()));
                m_driverCommand = -1;
            }
        }
        m_easyBack = command == 1;
    }

    void TestLineComponent::EndDriverCommand(bool finished)
    {
        if (m_driverCommand < 0) return;
        if (!finished) Say("You have the controls");
        m_driverCommand = -1;
        m_driverStatus.clear();
    }

    void TestLineComponent::Say(const AZStd::string& text)
    {
        m_message = text;
        m_messageUntil = m_time + 5;
    }

    Sim::Controls TestLineComponent::RunDriverCommand(double dt)
    {
        m_commandTime += dt;
        const double v = m_train->Speed();
        const bool stopped = std::fabs(v) < 0.15;
        // stopping, and holding once nearly stopped: the brake is set harder at walking pace so a heavy train stands on a
        // grade (half service won't hold 2,300 tons on 2%: it rolls back, as a real one would)
        auto stopHere = [&](double brake)
        {
            Sim::Controls c = m_easy.Drive(*m_train, 0.0, std::fabs(v) < 2.0 ? AZStd::max(brake, 1.0) : brake, dt);
            if (std::fabs(v) < 2.0) c.independentBrake = 1.0;   // and the engine's own brake, holding it
            m_spotPower = 1.0;
            return c;
        };
        auto finish = [&](const AZStd::string& said, double easy)
        {
            Say(said);
            m_easySpeed = easy;
            m_driverCommand = -1;
            m_driverStatus.clear();
        };
        switch (m_driverCommand)
        {
        case 0:   // Drive to
        case 3:   // Drive via: on along the line, to the speed limits and the signals, not stopping
        {
            double limit = SpeedLimitMph() / Mph;
            // the timetable's rule: slow for a lower limit before it starts, keep to it till the rear is past it
            {
                const int dir = m_train->Speed() < -0.1 ? -1 : 1;
                const double head = m_track->Locate(m_train->HeadPosition()).main, rear = m_track->Locate(m_train->TailPosition()).main;
                if (m_railway->HeadPlace(m_playerMove).siding < 0) limit = AZ::GetMin(limit, Sim::AllowedMph(m_zones, head, rear, dir) / Mph);
            }
            // water over the line (Dec 4; railroads' rule): through water near the rail head at 5 mph at most; water over
            // it, stop short and wait for it to go down. The autopilot's rule only (Dec 5, the owner): the player driving
            // the train himself can always plough through, whatever the signals show
            if (m_forest)
            {
                const double dir = m_train->Speed() < -0.1 ? -1.0 : 1.0;
                for (double ahead = 0.0; ahead <= 800.0; ahead += 20.0)
                {
                    const double at = m_train->HeadPosition() + ahead * dir;
                    if (at < 0.0 || at > m_track->Length()) break;
                    const AZ::Vector3 rail = OnTrack(at, 0).GetTranslation();
                    const float over = m_forest->WaterLevelOnLine(rail.GetX(), rail.GetY()) - rail.GetZ();
                    if (over > 0.0f)
                    {
                        limit = AZ::GetMin(limit, std::sqrt(2.0 * 0.11 * AZ::GetMax(0.0, ahead - 60.0)));
                        if (ahead < 80.0) m_driverStatus = "Waiting: water over the line ahead";
                        break;
                    }
                    if (over > -0.15f)
                    {
                        limit = AZ::GetMin(limit, AZ::GetMax(5.0 / Mph, std::sqrt(2.0 * 0.11 * AZ::GetMax(0.0, ahead - 30.0)) + 5.0 / Mph));
                    }
                }
            }
            double allowed = limit;
            if (m_driverCommand == 0)
            {
                // ease down to a stop at the place: about 0.25 mph a second of braking for a heavy freight
                const double left = m_commandTarget - m_train->HeadPosition();
                allowed = AZ::GetMin(limit, AZ::GetMax(std::sqrt(2.0 * 0.11 * AZ::GetMax(0.0, left - 10.0)), left > 15.0 ? 1.5 : 0.0));
                m_driverStatus = AZStd::string::format("Driving to %s, %.1f mi", m_commandPlace.c_str(), AZ::GetMax(0.0, left) / MetresPerMile);
                if (left < 25.0 && stopped)
                {
                    finish(AZStd::string::format("Arrived at %s", m_commandPlace.c_str()), 0.0);
                    return stopHere(0.5);
                }
            }
            else
            {
                m_driverStatus = AZStd::string::format("Driving on, %.0f mph limit", SpeedLimitMph());
                if (m_train->HeadPosition() > m_track->Length() - 400.0) { finish("Drive via: the end of the line", 0.0); return stopHere(0.6); }
            }
            return Sim::DriveOnRailway(m_playerDriver, *m_train, *m_railway, m_playerMove, allowed, dt);
        }
        case 1:   // Couple: back onto the cars standing behind, at walking pace
            m_driverStatus = "Backing up to couple";
            if (m_cuts.size() < m_commandCuts) { finish("Coupled", 0.0); return stopHere(0.4); }
            if (std::fabs(m_train->HeadPosition() - m_commandFrom) > 3.0 * MetresPerMile) { finish("Couple: no cars found behind", 0.0); return stopHere(0.5); }
            return m_easy.Drive(*m_train, -3.0 / Mph, 0.0, dt);
        case 2:   // Decouple: stop, then cut off behind the chosen car
            m_driverStatus = "Stopping to uncouple";
            if (stopped) { UncoupleHere(); m_driverCommand = -1; m_driverStatus.clear(); m_easySpeed = 0; }
            return stopHere(0.5);
        case 4:   // Wait: stop and wait a minute
            if (!stopped) { m_driverStatus = "Stopping to wait"; m_commandTime = 0; return stopHere(0.5); }
            m_driverStatus = AZStd::string::format("Waiting, %.0f s", AZ::GetMax(0.0, 60.0 - m_commandTime));
            if (m_commandTime > 60.0) finish("Done waiting", 0.0);
            return stopHere(0.3);
        case 5:   // Load / unload: spot each car in turn under the chute (or over the pit) and wait while it's worked
        {
            if (m_commandSite == -2 && m_towns && m_commandTown >= 0)
            {
                // a town's team track: stop, then trucks take a car's load every two minutes
                Sim::World& w = m_towns->World();
                const Sim::Station& st = w.stations[size_t(m_commandTown)];
                if (!stopped) { m_driverStatus = AZStd::string::format("Stopping at %s to unload", st.name.c_str()); m_commandTime = 0; return stopHere(0.5); }
                auto& cars = m_train->Cars();
                int next = -1;
                for (size_t i = 0; i < cars.size() && next < 0; ++i)
                    if (cars[i].spec.cargo >= 0 && cars[i].spec.loadMass > 1.0 && Sim::Accepts(w, m_commandTown, Sim::Cargo(cars[i].spec.cargo))) next = int(i);
                if (next < 0)
                {
                    finish(AZStd::string::format("Unloaded at %s: %d %s, paid $$%.0f", st.name.c_str(), m_commandWorked,
                        m_commandWorked == 1 ? "car" : "cars", m_commandPay), 0.0);
                    return stopHere(0.5);
                }
                auto& car = cars[size_t(next)].spec;
                AZStd::string what = Sim::Info(Sim::Cargo(car.cargo)).name;
                AZStd::to_lower(what.begin(), what.end());
                m_driverStatus = AZStd::string::format("Unloading %s into trucks at %s (%.0f s)", what.c_str(), st.name.c_str(), AZ::GetMax(0.0, 120.0 - m_commandTime));
                if (m_commandTime >= 120.0)
                {
                    m_commandPay += Sim::Deliver(w, m_commandTown, Sim::Cargo(car.cargo), car.loadMass / 907.2, car.loadedX, car.loadedY,
                                                 AZ::GetMax(0.0, m_time - car.loadedAt) / 3600.0);
                    car.loadMass = 0;
                    car.cargo = -1;
                    ++m_commandWorked;
                    m_commandTime = 0;
                }
                return stopHere(0.5);
            }
            if (m_commandSite < 0 || m_commandSite >= int(m_industries.size())) { finish("Load: no industry here", 0.0); return stopHere(0.5); }
            IndustrySite& site = m_industries[size_t(m_commandSite)];
            const double next = Sim::NextSpot(site.sim, *m_train);
            const char* verb = site.sim.ships ? "Loading" : "Unloading";
            AZStd::string product = site.sim.product.c_str();
            AZStd::to_lower(product.begin(), product.end());
            if (next < -1.0e8 || (site.sim.ships && site.sim.stock < 1000.0)) m_flooding = false;
            if (next < -1.0e8)
            {
                // this site's done: another on the same track with work goes next (a sawmill: unload logs, load lumber)
                for (size_t i = 0; i < m_industries.size(); ++i)
                    if (int(i) != m_commandSite && m_industries[i].siding == site.siding && Sim::NextSpot(m_industries[i].sim, *m_train) > -1.0e8)
                    {
                        Say(AZStd::string::format("%s done: %d %s. Now %s %s", verb, m_commandWorked, m_commandWorked == 1 ? "car" : "cars",
                            m_industries[i].sim.ships ? "loading" : "unloading", m_industries[i].sim.product.c_str()));
                        m_commandSite = int(i);
                        m_commandWorked = 0;
                        return stopHere(0.5);
                    }
                finish(m_commandWorked == 0
                    ? AZStd::string::format("Nothing to %s at %s: no %s here for %s", site.sim.ships ? "load" : "unload", site.sim.name.c_str(),
                          site.sim.ships ? "empty cars that carry" : "cars of", product.c_str())
                    : AZStd::string::format("%s done at %s: %d %s of %s", verb, site.sim.name.c_str(), m_commandWorked,
                          m_commandWorked == 1 ? "car" : "cars", product.c_str()), 0.0);
                return stopHere(0.5);
            }
            if (site.sim.ships && site.sim.stock < 1000.0)
            {
                m_driverStatus = AZStd::string::format("Waiting for %s: %s has none ready", product.c_str(), site.sim.name.c_str());
                return stopHere(0.4);
            }
            if (!site.sim.ships && site.sim.capacity < 1000.0)
            {
                m_driverStatus = AZStd::string::format("Waiting: %s's bins are full of %s", site.sim.name.c_str(), product.c_str());
                return stopHere(0.4);
            }
            const double left = next - m_train->HeadPosition();
            // A flood loadout (Dec 7; research: hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-dust):
            // the train doesn't stop. It's brought up so the first empty is at the chute, then kept creeping through at
            // half a mile an hour while each car fills as it passes under (real loadouts: 0.1-0.7 mph, a car a minute
            // or so), the engineer holding the speed with the throttle and the engine brake
            if (site.sim.flood && site.sim.ships)
            {
                const double reach = 8.0;   // about half a car's inside: the chute starts on it this far before its middle
                if (!m_flooding && std::fabs(left) < reach + 4.0)
                {
                    m_flooding = true;
                    m_floodBrake = 0.0;
                    m_floodDir = left >= 0 ? 1.0 : -1.0;
                }
                if (m_flooding && left * m_floodDir < -(reach + 3.0)) m_flooding = false;   // passed it unfilled: spot it instead
                if (m_flooding)
                {
                    const double creep = 0.5 / Mph;
                    const double e = creep - v * m_floodDir;   // positive: too slow (or rolling back)
                    // held at the creep as an engineer does on a grade: down a grade a light train-brake application
                    // the whole cut holds against (the engine's own brake can't hold 900 tons on 2%), eased off and on a
                    // little at a time (the air is slow), with the throttle worked against it to keep the slack stretched
                    m_floodBrake = AZ::GetClamp(m_floodBrake - e * dt * 0.35, 0.0, 0.7);
                    m_spotPower = AZ::GetClamp(m_spotPower + e * dt * 1.5, m_floodBrake > 0.05 ? 1.0 : 0.0, 5.0);
                    Sim::Controls c;
                    c.reverser = m_floodDir > 0 ? Sim::Reverser::Forward : Sim::Reverser::Reverse;
                    c.throttle = int(std::lround(m_spotPower));
                    c.trainBrake = m_floodBrake;
                    c.independentBrake = e < -0.15 ? AZ::GetClamp(-e * 2.0, 0.0, 1.0) : 0.0;
                    int left_cars = 0;
                    for (const auto& car : m_train->Cars())
                        if (car.spec.capacity > 0 && car.spec.loadMass < car.spec.capacity - 1.0 && Sim::Carries(car.spec.kind, Sim::Cargo(site.sim.cargo)))
                            ++left_cars;
                    m_driverStatus = AZStd::string::format("Flood loading %s at %s, %.1f mph, %d %s to go (%.0f tons ready)", product.c_str(),
                        site.sim.name.c_str(), std::fabs(v) * Mph, left_cars, left_cars == 1 ? "car" : "cars", site.sim.stock / 907.2);
                    return c;
                }
            }
            // within the chute's or pit's reach (1.5 m): hold it there while it's worked. Once held it stays held while the
            // slack runs in and out (a long cut surges a yard or so against its brakes), or it would throttle up into it
            if (std::fabs(left) < (m_spotHeld ? 1.45 : 1.2))
            {
                m_spotHeld = true;
                m_spotPower = 1.0;
                m_driverStatus = site.sim.ships
                    ? AZStd::string::format("Loading %s at %s (%.0f tons ready)", product.c_str(), site.sim.name.c_str(), site.sim.stock / 907.2)
                    : AZStd::string::format("Unloading %s at %s", product.c_str(), site.sim.name.c_str());
                return stopHere(0.5);
            }
            if (m_spotHeld && !stopped) return stopHere(0.6);   // let it settle before creeping on
            m_spotHeld = false;
            // a flood loadout: brought up at no more than a walk, slowing to the half-mile-an-hour creep by the time the
            // first car's end reaches the spout (a heavy train on a grade can't shed speed in a few yards)
            const bool floodSite = site.sim.flood && site.sim.ships;
            const double reachF = 8.0, creepF = 0.5 / Mph;
            m_driverStatus = floodSite
                ? AZStd::string::format("Bringing the cars up to the loadout, %.0f ft", AZ::GetMax(0.0, std::fabs(left) - reachF) * 3.281)
                : AZStd::string::format("Spotting the next car, %.0f ft", std::fabs(left) * 3.281);
            // a slow creep, easing in to stop with the car's middle at the spot (or to the creep at a flood loadout)
            const double want = floodSite
                ? AZ::GetMin(6.0 / Mph, std::sqrt(creepF * creepF + 2.0 * 0.08 * AZ::GetMax(0.0, std::fabs(left) - reachF - 1.0)))
                : AZ::GetMin(6.0 / Mph, std::sqrt(2.0 * 0.08 * AZ::GetMax(0.0, std::fabs(left) - 0.3)));   // up to 6 mph, easing in to the spot
            if (!floodSite && std::fabs(left) < 1.0 && !stopped) return stopHere(0.6);
            if (!floodSite && std::fabs(left) < 15.0)
            {
                // the last few yards, as an engineer spots a car: train brakes off (the air is too slow for inches), the
                // throttle worked a notch at a time against the grade and the engine's own brake to check it
                const double dir = left > 0 ? 1.0 : -1.0;
                const double crawl = AZ::GetMin(1.5 / Mph, want);
                const double e = crawl - v * dir;   // positive: too slow (or rolling back)
                m_spotPower = AZ::GetClamp(m_spotPower + e * dt * 1.2, 0.0, 5.0);
                Sim::Controls c;
                c.reverser = dir > 0 ? Sim::Reverser::Forward : Sim::Reverser::Reverse;
                c.throttle = int(std::lround(m_spotPower));
                c.independentBrake = e < -0.15 ? AZ::GetClamp(-e * 1.5, 0.0, 1.0) : 0.0;
                if (e < -1.0) c.trainBrake = 0.4;   // running away on the grade: the air as well
                return c;
            }
            m_spotPower = 1.0;
            // on a grade the train runs on by itself: brake if it's rolling the wrong way or faster than the creep
            const double signedWant = left > 0 ? want : -want;
            if ((v * signedWant < 0.0 && std::fabs(v) > 0.5) || std::fabs(v) > want + (floodSite ? 0.25 : 0.8)) return stopHere(0.6);
            Sim::Controls creep = m_easy.Drive(*m_train, signedWant, 0.0, dt);
            // from a stand on a grade it needs power at once (the train rolls back while the notches come up one by one)
            if (std::fabs(v) < want * 0.5 && std::fabs(left) > 3.0 && !m_train->Steam()) creep.throttle = AZStd::max(creep.throttle, 3);
            return creep;
        }
        case 6:   // Stop
        default:
            m_driverStatus = "Stopping";
            if (stopped) finish("Stopped", 0.0);
            return stopHere(0.6);
        }
    }

    void TestLineComponent::UpdateLeaves()
    {
        // Leaves on the line (realism; railroads call it "slippery rail" or "leaf fall season"). In autumn broadleaf trees
        // drop their leaves (here around mid-October, the aspens and oaks of the front range); those that land on the
        // rails are crushed by the next wheels into a hard black film that grips far less than clean steel. More trains
        // over the loose leaves build the film up; a good rain washes it off over hours, and passing wheels and sun wear
        // it slowly away. Snow on the line stops new leaves reaching the rail.
        if (!m_forest || !m_track) return;
        const size_t segments = size_t(m_track->Length() / 50.0) + 1;
        if (m_leafSource.size() != segments)
        {
            m_leafSource.assign(segments, 0.0f);
            for (size_t k = 0; k < segments; ++k)
            {
                const AZ::Vector3 p = OnTrack(AZStd::min(k * 50.0 + 25.0, m_track->Length() - 1.0), 0).GetTranslation();
                // leaves blow in from trees up to ~150 ft off the line (the right-of-way is cleared ~50 ft each side)
                m_leafSource[k] = AZStd::min(1.0f, float(m_forest->BroadleavesNear(p.GetX(), p.GetY(), 45.0f)) / 25.0f);
            }
            m_leafLoose.assign(segments, 0.0f);
            m_leafFilm.assign(segments, 0.0f);
            m_leafDayWas = m_day;
        }
        const double days = m_day - m_leafDayWas;
        if (days < 0.0 || days > 30.0) { m_leafDayWas = m_day; return; }   // the calendar set by hand: start from here
        const double d = std::fmod(m_day, 365.0);
        const float fall = float(std::exp(-std::pow((d - 288.0) / 14.0, 2.0)));   // leaf fall: peaks about 15 October
        const bool snowed = m_sky.SnowDepth() > 0.05f;
        const float rain = m_sky.Rain();
        const float wind = m_sky.Wind();
        if (days > 0.0)
        {
            const float landed = snowed ? 0.0f : float(days) * fall * 0.6f * (1.0f + wind / 10.0f);   // gusts bring more down
            const float washed = rain > 0.5f ? float(days) * 24.0f * 0.08f * rain : 0.0f;              // a soaking rain: hours
            const float worn = float(days) * 0.05f;
            for (size_t k = 0; k < segments; ++k)
            {
                m_leafLoose[k] = AZStd::min(1.0f, m_leafLoose[k] + landed * m_leafSource[k]) * (rain > 0.5f ? AZStd::max(0.0f, 1.0f - washed) : 1.0f);
                m_leafFilm[k] = AZStd::max(0.0f, m_leafFilm[k] - washed - worn);
            }
            m_leafDayWas = m_day;
        }
        // the wheels crush what's lying under them into the film
        auto crush = [&](const Sim::Train& train)
        {
            if (std::fabs(train.Speed()) < 0.3) return;
            const double a = AZStd::min(train.HeadPosition(), train.TailPosition()), b = AZStd::max(train.HeadPosition(), train.TailPosition());
            for (size_t k = size_t(AZStd::max(0.0, a / 50.0)); k < segments && k * 50.0 <= b; ++k)
            {
                m_leafFilm[k] = AZStd::min(1.0f, m_leafFilm[k] + m_leafLoose[k] * 0.6f);
                m_leafLoose[k] *= 0.4f;
            }
        };
        crush(*m_train);
        if (m_ai) crush(*m_ai);
        auto* film = &m_leafFilm;
        m_weather.railFilm = [film](double s) { const size_t k = size_t(AZStd::max(0.0, s / 50.0)); return k < film->size() ? double((*film)[k]) : 0.0; };
    }

    void TestLineComponent::UpdateLakeSurface(float dt)
    {
        // Real lake water by the weather: in a calm it's a mirror (the hills and sky in it); a breeze roughens it into
        // small waves that run downwind (short wind waves move ~1-3 ft a second, faster as the wind rises) and dull
        // the reflections; rain pocks the whole surface with rings. Waves move in real time (not the weather's
        // quickened clock). Sent ~20 times a second.
        const float wind = m_sky.Wind(), rain = m_sky.Rain();
        const float dir = m_sky.WindDirection();
        const float ux = std::cos(dir), uy = std::sin(dir);
        const float breeze = AZ::GetClamp(wind / 15.0f, 0.0f, 1.0f);
        // the drift of the long ripples (their tile repeats every 4.6 m) and the fine ones (0.79 m, turned 37 degrees)
        const float bigSpeed = 0.25f + 0.11f * wind, fineSpeed = 0.12f + 0.05f * wind;   // m/s
        m_lakeWave[0] += ux * bigSpeed * dt / 4.625f;
        m_lakeWave[1] += uy * bigSpeed * dt / 4.625f;
        const float c37 = 0.7986f, s37 = 0.6018f;
        m_lakeWave[2] += (ux * c37 + uy * s37) * fineSpeed * dt / 0.7875f;
        m_lakeWave[3] += (-ux * s37 + uy * c37) * fineSpeed * dt / 0.7875f;
        for (float& w : m_lakeWave) w -= std::floor(w);
        m_lakeWaveTime += dt;
        const float calm = breeze + rain;
        if (m_lakeWaveTime < 0.05f && std::fabs(calm - m_lakeCalm) < 0.02f) return;
        m_lakeWaveTime = 0;
        m_lakeCalm = calm;
        AZ::Data::AssetId id;
        AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath,
            "assets/materials/lakewater.azmaterial", AZ::Data::s_invalidAssetType, false);
        if (!id.IsValid()) return;
        auto asset = AZ::Data::AssetManager::Instance().FindAsset<AZ::RPI::MaterialAsset>(id, AZ::Data::AssetLoadBehavior::PreLoad);
        if (!asset.IsReady()) return;
        auto mat = AZ::RPI::Material::FindOrCreate(asset);   // the instance the lake draws with
        if (!mat) return;
        auto set = [&](const char* name, float v)
        {
            const auto i = mat->FindPropertyIndex(AZ::Name(name));
            if (i.IsValid()) mat->SetPropertyValue(i, v);
        };
        set("uv.offsetU", m_lakeWave[0]);
        set("uv.offsetV", m_lakeWave[1]);
        // (the detail layer's own UV group, by its current name only: the old "detailUV." one warned every frame and
        // filled the log, 95,000 lines a morning)
        set("detailLayerGroup.detailUV.offsetU", m_lakeWave[2]);
        set("detailLayerGroup.detailUV.offsetV", m_lakeWave[3]);
        // calm: glassy; a fresh breeze (~15 mph): choppy, the reflections broken up; a gale: rough and grey
        set("normal.factor", AZ::GetMin(0.08f + 0.6f * breeze + 0.15f * rain, 0.9f));
        set("detailLayerGroup.normalDetailStrength", AZ::GetMin(0.25f + 0.55f * breeze + 0.9f * rain, 1.6f));
        set("roughness.factor", AZ::GetMin(0.02f + 0.09f * breeze + 0.12f * rain, 0.25f));
        mat->Compile();
    }

    void TestLineComponent::ApplyGraphics()
    {
        const GraphicsSettings& g = m_graphics;
        if (m_forest) m_forest->SetDistances(g.grass, g.trees, g.forest, g.water);
        m_sky.SetDetail(g.weather, g.lens);
        if (auto* console = AZ::Interface<AZ::IConsole>::Get())
        {
            console->PerformCommand(AZStd::string::format("gfx_set Ssr %d", g.reflections == 1 ? 1 : 0).c_str());
            console->PerformCommand(AZStd::string::format("gfx_set RtReflections %d", g.reflections == 2 ? 1 : 0).c_str());
            console->PerformCommand(AZStd::string::format("gfx_set Gtao %d", g.occlusion ? 1 : 0).c_str());
            console->PerformCommand(AZStd::string::format("gfx_set EyeAdaptation %d", g.eye ? 1 : 0).c_str());
            console->PerformCommand(AZStd::string::format("gfx_set MotionBlur %d", g.motionBlur ? 1 : 0).c_str());
            console->PerformCommand(AZStd::string::format("sys_MaxFPS %d", g.fpsLimit).c_str());
        }
        if (AZ::RPI::Scene* scene = AZ::RPI::Scene::GetSceneForEntityId(GetEntityId()))
        {
            if (auto pipeline = scene->GetDefaultRenderPipeline()) pipeline->SetActiveAAMethod(g.taa ? "TAA" : "None");
        }
        m_graphicsApplied = true;
        AZ_Printf("IronHorizon", "graphics: %s", g.Describe().c_str());
    }

    double TestLineComponent::IndustrySpot(const IndustrySite& site) const
    {
        return m_track->RouteFrom(site.siding) + site.along * (m_track->RouteTo(site.siding) - m_track->RouteFrom(site.siding));
    }

    void TestLineComponent::BuildIndustries()
    {
        // The industries (Dec 4: a quarry and a concrete plant; Dec 6: the economy's chains, Sim/Economy). Each site is a
        // loadout, a pit or a dock on a siding, with its plant's buildings out beyond it (Tools/make_industry.py). They
        // join the towns' economy once that's built (LinkIndustries): stone, coal, logs, lumber, grain, food, concrete.
        using K = Sim::IndustryKind;
        using C = Sim::Cargo;
        struct Part { const char* model; const char* material; float outward; bool onGround; };
        struct Def
        {
            const char* siding; double along; const char* plant; K kind; C cargo; bool ships; double rate;
            float yardOut, yardRadius;
            Part parts[5];
        };
        static const char* const steel = "industrysteel", *conc = "industryconcrete", *silo = "siloconcrete",
                                 *siding = "industrysiding", *brick = "industrybrick";
        // rates (kg/s): a bulk flood loadout fills a 110-ton car in ~80 s (~4,800 tons an hour, as a real one does), a grain spout in ~5; a log loader or a dock's
        // forklifts take ~12 minutes a car; a pit ~6
        static const Def defs[] = {
            {"Lakeport yard track 2", 0.55, "Granite quarry", K::Quarry, C::Stone, true, 1220.0, 55.0f, 60.0f,
             {{"quarryloadout", steel, 0.0f, false}, {"quarrypile", "quarrystone", 70.0f, true}, {"quarryhouse", conc, 43.0f, true}}},
            {"Summit siding", 0.45, "Summit concrete plant", K::ConcretePlant, C::Stone, false, 300.0, 42.0f, 40.0f,
             {{"plantshed", steel, 0.0f, false}, {"plantsilos", silo, 40.0f, true}}},
            {"Summit siding", 0.8, "Summit concrete plant", K::ConcretePlant, C::Concrete, true, 120.0, 12.0f, 26.0f,
             {{"loadingdock", conc, 0.0f, false}, {"dockcanopy", steel, 0.0f, false}}},
            {"Pinecrest siding", 0.4, "Pinecrest logging camp", K::LoggingCamp, C::Logs, true, 120.0, 22.0f, 60.0f,
             {{"logloader", steel, 0.0f, false}, {"logdeck", "logbark", 18.0f, true}}},
            {"Timber Ridge siding", 0.3, "Timber Ridge sawmill", K::Sawmill, C::Logs, false, 120.0, 22.0f, 55.0f,
             {{"logloader", steel, 0.0f, false}, {"logdeck", "logbark", 18.0f, true}}},
            {"Timber Ridge siding", 0.65, "Timber Ridge sawmill", K::Sawmill, C::Lumber, true, 120.0, 45.0f, 75.0f,
             {{"loadingdock", conc, 0.0f, false}, {"dockcanopy", steel, 0.0f, false}, {"millshed", siding, 36.0f, true},
              {"lumberstacks", "lumberwood", 57.0f, true}, {"teepeeburner", siding, 62.0f, true}}},
            {"Granite Gap siding", 0.93, "Granite Gap coal mine", K::CoalMine, C::Coal, true, 1220.0, 50.0f, 70.0f,
             {{"coaltipple", steel, 0.0f, false}, {"minehead", steel, 57.0f, true}, {"minehouse", siding, 76.0f, true},
              {"coalpile", "coalpile", 40.0f, true}}},
            {"Fourmile siding", 0.5, "Fourmile power plant", K::PowerPlant, C::Coal, false, 300.0, 70.0f, 85.0f,
             {{"plantshed", steel, 0.0f, false}, {"powercoalpile", "coalpile", 28.0f, true}, {"boilerhouse", brick, 64.0f, true},
              {"plantstack", conc, 112.0f, true}}},
            {"Foothills siding", 0.5, "Juniper Flats grain elevator", K::Farm, C::Grain, true, 380.0, 22.0f, 36.0f,
             {{"grainspout", steel, 0.0f, false}, {"grainelevator", silo, 22.0f, true}}},
            {"Lakeport yard track 1", 0.3, "Lakeport food plant", K::FoodPlant, C::Grain, false, 300.0, 50.0f, 40.0f,
             {{"plantshed", steel, 0.0f, false}, {"foodsilos", silo, 64.0f, true}}},
            {"Lakeport yard track 1", 0.62, "Lakeport food plant", K::FoodPlant, C::Food, true, 120.0, 39.0f, 50.0f,
             {{"loadingdock", conc, 0.0f, false}, {"dockcanopy", steel, 0.0f, false}, {"foodbuilding", brick, 39.0f, true}}},
        };
        auto groundAt = [](float x, float y, float fallback)
        {
            bool exists = false;
            float h = fallback;
            AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                x, y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
            return exists ? h : fallback;
        };
        m_industries.clear();
        for (const Def& d : defs)
        {
            int index = -1;
            for (int i = 0; i < m_track->SidingCount(); ++i)
                if (AZStd::string(m_track->Siding(i).name) == d.siding) index = i;
            if (index < 0) continue;
            IndustrySite site;
            site.siding = index;
            site.along = d.along;
            site.kind = int(d.kind);
            site.plantName = d.plant;
            site.sim.name = d.plant;
            site.sim.product = Sim::Info(d.cargo).name;
            site.sim.ships = d.ships;
            site.sim.rate = d.rate;
            site.sim.cargo = int(d.cargo);
            // where it is: the chute or pit over the industry track, the models' +y the outward side (away from the main)
            const Sim::SidingSpec& spec = m_track->Siding(index);
            const double main = spec.from + d.along * (spec.to - spec.from);
            const Sim::TrackPoint p = m_geometry->Main().At(main);
            AZ::Vector3 forward = V(p.forward);
            forward.SetZ(0);
            forward.Normalize();
            const AZ::Vector3 left = AZ::Vector3::CreateAxisZ().Cross(forward).GetNormalized();
            const AZ::Vector3 rail = V(p.position) + left * float(spec.offset);
            const AZ::Vector3 out = spec.offset < 0 ? -left : left;
            const AZ::Vector3 along = out.Cross(AZ::Vector3::CreateAxisZ());   // so the model's +y (Z x along) is out
            const AZ::Quaternion turn = Frame(along, AZ::Vector3::CreateAxisZ());
            site.railPoint = rail;
            const AZ::Vector3 yard = rail + out * d.yardOut;
            site.yard = AZ::Vector3(yard.GetX(), yard.GetY(), groundAt(yard.GetX(), yard.GetY(), rail.GetZ()));
            site.sim.x = yard.GetX();
            site.sim.y = yard.GetY();
            // the site is cleared of trees round the track part and round the yard
            site.clear.push_back(AZ::Vector3(rail.GetX(), rail.GetY(), 20.0f));
            site.clear.push_back(AZ::Vector3(yard.GetX(), yard.GetY(), d.yardRadius));
            for (float k : {-1.0f, 1.0f})   // and along the track either side of it (log decks, lumber stacks, piles run long)
            {
                const AZ::Vector3 c = yard + along * (k * d.yardRadius * 0.7f);
                site.clear.push_back(AZ::Vector3(c.GetX(), c.GetY(), d.yardRadius * 0.75f));
            }
            for (const Part& part : d.parts)
                if (part.model && part.onGround)
                {
                    const AZ::Vector3 c = rail + out * part.outward;
                    site.clear.push_back(AZ::Vector3(c.GetX(), c.GetY(), 28.0f));
                }
            if (m_forest) for (const AZ::Vector3& c : site.clear) m_forest->AddClearing(c.GetX(), c.GetY(), c.GetZ());
            for (const Part& part : d.parts)
            {
                if (!part.model) continue;
                float z = rail.GetZ();
                if (part.onGround)
                {
                    const AZ::Vector3 at = rail + out * part.outward;
                    z = groundAt(at.GetX(), at.GetY(), z);
                }
                const AZStd::string model = AZStd::string::format("assets/models/industry/%s/%s.fbx.azmodel", part.model, part.model);
                const AZStd::string material = AZStd::string::format("assets/materials/%s.azmaterial", part.material);
                if (AZ::Entity* e = Spawn(d.plant, model.c_str(), material.c_str()))
                {
                    const AZ::Transform tm = AZ::Transform::CreateFromQuaternionAndTranslation(turn, AZ::Vector3(rail.GetX(), rail.GetY(), z));
                    AZ::TransformBus::Event(e->GetId(), &AZ::TransformBus::Events::SetWorldTM, tm);
                    m_world.push_back(e);
                    if (part.onGround)
                    {
                        const AZ::Vector3 at = rail + out * part.outward;
                        IndustrySite::Grounded g{e->GetId(), tm, at.GetX(), at.GetY()};
                        // the piles (cones in Tools/make_industry.py, their middles in the model's own frame)
                        const AZStd::string m = part.model;
                        using M = Sim::Material;
                        auto pile = [&g](float x, float y, float r, float h, M mat)
                        { g.pile = true; g.centre = AZ::Vector3(x, y, -1.0f); g.pileR = r; g.pileH = h; g.pileMat = int(mat); };
                        if (m == "quarrypile") pile(0.0f, 70.0f, 24.0f, 20.0f, M::Gravel);          // crushed stone
                        else if (m == "coalpile") pile(-10.0f, 40.0f, 22.0f, 15.0f, M::Coal);
                        else if (m == "powercoalpile") pile(-10.0f, 28.0f, 18.0f, 12.0f, M::Coal);
                        site.grounded.push_back(g);
                    }
                }
            }
            // a bulk loadout's telescoping spout (lowered into the car while it loads)
            if (d.ships && (d.cargo == C::Stone || d.cargo == C::Coal || d.cargo == C::IronOre))
            {
                site.sim.flood = true;   // loaded on the move, as real unit-train loadouts are
                if (AZ::Entity* e = Spawn(d.plant, "assets/models/industry/chutestream/chutestream.fbx.azmodel",
                                          "assets/materials/industrysteel.azmaterial"))
                {
                    site.stream = e->GetId();
                    site.streamTm = AZ::Transform::CreateFromQuaternionAndTranslation(turn, AZ::Vector3(rail.GetX(), rail.GetY(), rail.GetZ()));
                    AZ::TransformBus::Event(site.stream, &AZ::TransformBus::Events::SetWorldTM,
                        AZ::Transform::CreateTranslation(AZ::Vector3(rail.GetX(), rail.GetY(), rail.GetZ() - 200.0f)));
                    m_world.push_back(e);
                }
            }
            m_industries.push_back(site);
        }
        AZ_Printf("IronHorizon", "Industries: %zu sites", m_industries.size());
    }

    void TestLineComponent::LinkIndustries()
    {
        // each plant joins the economy with its own station (its sidings), starting with half a pile of what it makes
        if (!m_towns) return;
        Sim::World& w = m_towns->World();
        for (size_t i = 0; i < m_industries.size(); ++i)
        {
            IndustrySite& site = m_industries[i];
            if (m_forest) for (const AZ::Vector3& c : site.clear) m_forest->AddClearing(c.GetX(), c.GetY(), c.GetZ());   // the forest's up by now
            // the terrain's heights are in by now too (they weren't when the industries were built): stand the yard's
            // buildings and piles on the ground where they are
            for (IndustrySite::Grounded& g : site.grounded)
            {
                bool exists = false;
                float h = 0.0f;
                AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                    g.x, g.y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                if (!exists) continue;
                AZ::Vector3 t = g.tm.GetTranslation();
                t.SetZ(h);
                g.tm.SetTranslation(t);
                AZ::TransformBus::Event(g.id, &AZ::TransformBus::Events::SetWorldTM, g.tm);
            }
            {
                bool exists = false;
                float h = 0.0f;
                AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                    site.yard.GetX(), site.yard.GetY(), AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                if (exists) site.yard.SetZ(h);
            }
            for (size_t j = 0; j < i; ++j)
                if (m_industries[j].plantName == site.plantName) { site.plant = m_industries[j].plant; site.station = m_industries[j].station; }
            if (site.plant >= 0) continue;
            site.station = Sim::AddStation(w, site.plantName.c_str(), site.yard.GetX(), site.yard.GetY());
            site.plant = Sim::AddPlant(w, Sim::IndustryKind(site.kind), site.plantName.c_str(), site.yard.GetX(), site.yard.GetY(), site.station,
                                       site.kind == int(Sim::IndustryKind::CoalMine) || site.kind == int(Sim::IndustryKind::Quarry) ? 2 : 1);
            Sim::Plant& plant = w.plants[size_t(site.plant)];
            for (const Sim::Flow& f : Sim::Info(plant.kind).out)
                if (f.cargo != Sim::Cargo::Count) plant.stock[size_t(f.cargo)] = plant.Capacity() * 0.5;
        }
        AZ_Printf("IronHorizon", "Industries: %zu plants in the economy", w.plants.size());
        BuildPilePatches();
    }

    void TestLineComponent::BuildPilePatches()
    {
        if (!m_pilePatches.empty()) return;
        auto height = [](float x, float y, float fallback)
        {
            bool exists = false;
            float h = fallback;
            AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                x, y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
            return exists ? h : fallback;
        };
        for (size_t i = 0; i < m_industries.size(); ++i)
            for (size_t n = 0; n < m_industries[i].grounded.size(); ++n)
            {
                IndustrySite::Grounded& g = m_industries[i].grounded[n];
                if (!g.pile || g.pileR <= 0) continue;
                const AZ::Vector3 mid = g.tm.TransformPoint(AZ::Vector3(g.centre.GetX(), g.centre.GetY(), 0.0f));
                // the floor: the lowest ground under the pile, so it never floats (its foot just goes into the higher side)
                float floor = height(mid.GetX(), mid.GetY(), mid.GetZ());
                for (int a = 0; a < 12; ++a)
                {
                    const float ang = float(a) * 0.5236f, rr = g.pileR * 0.85f;
                    floor = AZ::GetMin(floor, height(mid.GetX() + std::cos(ang) * rr, mid.GetY() + std::sin(ang) * rr, floor));
                }
                floor -= 0.3f;
                const double cell = 1.0;   // 3.3 ft: fine enough for a pile 150 ft across, light enough to settle each frame
                const int size = int(2.3 * g.pileR / cell) + 2, nz = int(g.pileH * 1.15 / cell) + 3;
                auto pp = AZStd::make_unique<PilePatch>();
                pp->site = i;
                pp->grounded = n;
                pp->material = g.pileMat;
                pp->radius = g.pileR;
                pp->height = g.pileH;
                pp->centre = AZ::Vector3(mid.GetX(), mid.GetY(), floor);
                pp->maxVolume = 3.14159265 * g.pileR * g.pileR * g.pileH / 3.0;
                const float half = float(size * cell) * 0.5f;
                pp->patch = AZStd::make_unique<GroundPatch>(AZ::Vector3(mid.GetX() - half, mid.GetY() - half, floor), size, size, nz, cell, false);
                // the cone goes; the real pile takes its place
                g.ground = true;
                AZ::TransformBus::Event(g.id, &AZ::TransformBus::Events::SetWorldTM,
                    AZ::Transform::CreateTranslation(g.tm.GetTranslation() - AZ::Vector3(0, 0, 300.0f)));
                AZ_Printf("IronHorizon", "Pile %s: real ground %dx%dx%d at %.0f %.0f", m_industries[i].plantName.c_str(), size, size, nz,
                    mid.GetX(), mid.GetY());
                m_pilePatches.push_back(AZStd::move(pp));
            }
    }

    void TestLineComponent::EmitExhaust(float dt)
    {
        // A steam engine's exhaust (Dec 7, the owner: "Steam engines need plumes of smoke coming from them as well").
        // Every beat (the sound's, four a turn of the drivers for each engine) blasts the steam the cylinders used since
        // the last one up the stack with the fire's gas; standing, the blower draws the fire and a little steam goes up
        // all the time. The smoke's darkness is the firing: a fire that's behind what it's being fed (fresh coal on,
        // the stoker turned up) burns smoky, black; a fire that's caught up burns nearly clean (railroad practice: a
        // good fireman keeps a light grey haze). Research: the trains.com and forum notes in
        // hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-dust and the plan there.
        const int beats = m_sound.TakeBeats();
        const Sim::SteamEngine* steam = m_train ? m_train->Steam() : nullptr;
        if (!steam || m_stacks.empty() || !m_exhaustOn) { m_exhaustSteam = m_exhaustCoal = 0; return; }
        // what's gone up since the last puff: the cylinders' steam, the coal burned for it (about 7 kg of steam a kg of
        // coal), and the blower and the fire's idling when standing (about 0.08 kg of steam and 0.03 kg of coal a second)
        const double use = steam->SteamUse();
        m_exhaustSteam += (use + 0.08) * dt;
        m_exhaustCoal += (use / 7.0 + 0.03 * steam->FireHeat()) * dt;
        m_sinceExhaust += dt;
        if (beats == 0 && m_sinceExhaust < (std::fabs(m_train->Speed()) < 0.3 ? 0.35 : 1.0)) return;
        m_sinceExhaust = 0;
        const int puffs = AZ::GetMax(1, beats);
        const double firing = m_drive.steam.firing, fire = steam->FireHeat();
        // soot: about 0.5% of the coal burning clean, up to ~5% fed faster than the fire can take it
        const double sootShare = 0.005 + 0.045 * AZ::GetClamp((firing - fire + 0.05) / 0.35, 0.0, 1.0);
        // the air: the day's temperature; humid in rain or fog, damp at dawn, otherwise middling
        const float rh = m_sky.Rain() > 0.1f || m_sky.Fog() > 0.3f ? 0.97f : AZ::GetClamp(0.55f + 0.35f * m_sky.Dew(), 0.0f, 0.95f);
        const float work = float(AZ::GetClamp(m_drive.steam.regulator, 0.0, 1.0));
        for (const StackNow& st : m_stacks)
            for (int b = 0; b < puffs; ++b)
            {
                const double share = 1.0 / (double(puffs) * double(m_stacks.size()));
                const double coal = m_exhaustCoal * share;
                // the blast: about 38 m/s out of the stack working hard (blastpipe ~100 m/s; research
                // iron-horizon/research/2026-12-07-steam-exhaust), less on a light throttle; drifting, the blower's lazy column
                const float jet = beats > 0 ? 10.0f + 28.0f * work : 3.0f;
                m_dust.Exhaust(st.at, st.vel, jet, m_exhaustSteam * share, coal * 13.0, coal * sootShare, m_sky.Temperature(), rh);
            }
        m_exhaustSteam = m_exhaustCoal = 0;
    }

    void TestLineComponent::DustFrom(int cargo, const AZ::Vector3& at, double kg, float drop, float spread)
    {
        using C = Sim::Cargo;
        const Dust::Kind kind = cargo == int(C::Coal) ? Dust::Coal : cargo == int(C::IronOre) ? Dust::Ore : Dust::Stone;
        // as handled: washed coal about 6% water, crushed granite about 1.5%, ore about 4%; rain soaks a load
        const float dry = kind == Dust::Coal ? 6.0f : kind == Dust::Ore ? 4.0f : 1.5f;
        float moisture = dry + 10.0f * m_sky.Wetness() + 8.0f * m_sky.Rain();
        if (m_dustTest > 0.0f && m_dustTestMoisture >= 0.0f) moisture = m_dustTestMoisture;
        m_dust.Drop(kind, at, kg / 1000.0, drop, spread, m_sky.Wind(), moisture);
    }

    void TestLineComponent::FeedCarLoad(size_t site, int car, int cargo, double kg)
    {
        using C = Sim::Cargo;
        if (car < 0) return;
        const Sim::Material mat = cargo == int(C::Coal) ? Sim::Material::Coal
                                : cargo == int(C::IronOre) ? Sim::Material::Ore : Sim::Material::Gravel;
        CarLoad* load = nullptr;
        for (auto& cl : m_carLoads)
            if (cl->car == car && cl->site == int(site) && cl->material == int(mat)) load = cl.get();
        if (!load)
        {
            // a new car under the chute; the two before it keep their real loads till they're well away
            while (m_carLoads.size() >= 3) m_carLoads.erase(m_carLoads.begin());
            m_carLoads.push_back(AZStd::make_unique<CarLoad>());
            load = m_carLoads.back().get();
            load->car = car;
            load->site = int(site);
            load->material = int(mat);
            // as loaded, not packed: coal ~53 lb/cu ft, crushed stone ~100, ore ~145
            load->density = mat == Sim::Material::Coal ? 850.0 : mat == Sim::Material::Ore ? 2300.0 : 1600.0;
        }
        load->owed += kg / load->density;
        load->fed = m_time;
        load->chute = m_industries[site].streamTm.GetTranslation();
        const AZ::Vector3 mouth = load->chute + AZ::Vector3(0, 0, 6.3f - 2.25f * m_industries[site].chuteLow);
        DustFrom(cargo, mouth, kg, 0.6f, 2.1f);
    }

    void TestLineComponent::SyncPilePatches(float dt)
    {
        if (m_pilePatches.empty() || !m_towns) return;
        const Sim::World& w = m_towns->World();
        for (auto& ptr : m_pilePatches)
        {
            PilePatch& p = *ptr;
            Sim::Ground& gr = p.patch->Ground();
            const double cell = gr.CellSize();
            const Sim::Material mat = Sim::Material(p.material);
            const double density = Sim::Info(mat).density;
            p.due -= dt;
            const IndustrySite& site = m_industries[p.site];
            if (p.due <= 0 && site.plant >= 0 && site.sim.cargo >= 0)
            {
                p.due = 0.5f;
                const Sim::Plant& plant = w.plants[size_t(site.plant)];
                const double share = AZ::GetClamp(plant.stock[size_t(site.sim.cargo)] / AZ::GetMax(1.0, plant.Capacity()), 0.0, 0.92);
                const double target = share * p.maxVolume;
                const double mid = gr.NX() * 0.5;   // the pile's middle, in cells
                if (p.built) p.volume = gr.Mass() / density;   // what's really in it (nothing's counted twice or lost)
                if (!p.built)
                {
                    // the pile the plant starts with, laid straight in as a cone at its angle of repose
                    const double s = std::cbrt(AZ::GetMax(share, 0.001));
                    const double R = p.radius * s, H = p.height * s;
                    for (int j = 0; j < gr.NY(); ++j)
                        for (int i = 0; i < gr.NX(); ++i)
                        {
                            const double d = std::hypot((i + 0.5 - mid) * cell, (j + 0.5 - mid) * cell);
                            const double top = d < R ? H * (1.0 - d / R) + 0.3 : 0.0;   // (0.3: the foot below the floor's lip)
                            const int full = int(top / cell);
                            if (full > 0) gr.FillBox(i, i, j, j, 0, AZ::GetMin(full, gr.NZ()) - 1, mat);
                            const double part = top / cell - full;
                            if (part > 0.02 && full < gr.NZ())
                            {
                                Sim::Cell& c = gr.At(i, j, full);
                                c = Sim::Cell{mat, float(part), 0.0f, float(density), 1.0f};
                            }
                            p.volume += top * cell * cell;
                        }
                    p.built = true;
                    p.patch->Changed();
                }
                else if (target > p.volume + 2.0)
                {
                    // the stacker drops it on the peak; it runs down the sides
                    const double v = AZ::GetMin(target - p.volume, 10.0);
                    const int jitter = (p.pours++ % 3) - 1;
                    gr.Pour(int(mid) + jitter, int(mid) - jitter, mat, v, false);
                    p.volume += v;
                    // the stacker's drop onto the peak (its conveyor head a few metres over the pile)
                    DustFrom(site.sim.cargo, p.patch->Corner() + AZ::Vector3(float(mid * cell), float(mid * cell),
                        float(gr.Surface(int(mid), int(mid)))), v * density, 5.0f, 2.0f);
                    p.patch->Changed();
                }
                else if (target < p.volume - 2.0)
                {
                    // the yard's loaders and dozers draw it down as real ones do: round the pile's foot, a bucket from where it
                    // stands a bucket high, every other one sweeping up the spill at its edge, each time a little further
                    // round (the golden angle) so the whole pile goes down evenly and keeps its cone at coal's own angle
                    // (digging the middle or one face only lets it collapse into a low ring, as the first tries showed)
                    for (int bucket = 0; bucket < 2 && target < p.volume - 2.0; ++bucket)
                    {
                        double peak = 0;
                        for (int j = 0; j < gr.NY(); ++j)
                            for (int i = 0; i < gr.NX(); ++i) peak = AZ::GetMax(peak, gr.Surface(i, j));
                        const double want = (p.digs % 2) ? 0.4 : AZ::GetMin(2.0, AZ::GetMax(0.8, peak * 0.5));
                        const double ang = p.digs * 2.39996;
                        ++p.digs;
                        double fi = mid, fj = mid, top = 0;
                        for (double t = mid - 1.0; t >= 0.0; t -= 0.5)
                        {
                            const double i = mid + std::cos(ang) * t, j = mid + std::sin(ang) * t;
                            const double h = gr.Surface(int(i), int(j));
                            if (h < want && t > 0.5) continue;
                            top = h; fi = i; fj = j;
                            break;
                        }
                        if (top < 0.35) break;   // nothing left to dig
                        const double kg = gr.Dig(fi, fj, AZ::GetMax(0.3, (top - 0.9) / cell), 1.8 / cell, false);
                        p.volume -= kg / density;
                        // the bucket's load tipped into the reclaim hopper
                        DustFrom(site.sim.cargo, p.patch->Corner() + AZ::Vector3(float(fi * cell), float(fj * cell), 0.3f), kg, 1.5f, 2.0f);
                        p.patch->Changed();
                    }
                }
            }
            p.patch->Step(2);
            p.patch->Update(dt);
        }
    }


    void TestLineComponent::ShowPiles()
    {
        // a pile's size follows the plant's stock of its cargo (its volume, so its height and width by the cube root),
        // so loading a train takes the pile down and unloading builds it up, as the yard's loader and conveyors do
        if (!m_towns) return;
        const Sim::World& w = m_towns->World();
        for (IndustrySite& site : m_industries)
        {
            if (site.plant < 0 || site.sim.cargo < 0) continue;
            const Sim::Plant& plant = w.plants[size_t(site.plant)];
            const float share = AZ::GetClamp(float(plant.stock[size_t(site.sim.cargo)] / AZ::GetMax(1.0, plant.Capacity())), 0.0f, 1.0f);
            for (IndustrySite::Grounded& g : site.grounded)
            {
                if (!g.pile || g.ground) continue;   // (real ground piles follow the stock themselves: SyncPilePatches)
                const float s = AZ::GetMax(0.12f, std::cbrt(AZ::GetMax(share, 0.002f)) * 1.15f);
                if (std::fabs(s - g.shown) < 0.01f) continue;
                g.shown = s;
                AZ::Transform scale = AZ::Transform::CreateIdentity();
                scale.SetUniformScale(s);
                const AZ::Transform about = AZ::Transform::CreateTranslation(g.centre) * scale * AZ::Transform::CreateTranslation(-g.centre);
                AZ::TransformBus::Event(g.id, &AZ::TransformBus::Events::SetWorldTM, g.tm * about);
            }
        }
    }

    void TestLineComponent::BuildTowns()
    {
        // The towns (Dec 6): one round each station that has a town (Towns::Build picks), laid out on the ground clear
        // of the railway, drawn near the camera and growing with the trains' service (Sim/Economy).
        AZ::RPI::Scene* scene = AZ::RPI::Scene::GetSceneForEntityId(GetEntityId());
        auto* fp = scene ? scene->GetFeatureProcessor<AZ::Render::MeshFeatureProcessorInterface>() : nullptr;
        if (!fp) { m_townsBuilt = false; return; }
        namespace SD = Sim::StationData;
        AZStd::vector<Towns::StationPlace> places;
        for (int i = 0; i < SD::Count; ++i)
        {
            const SD::Station& st = SD::Stations[i];
            const Sim::TrackSpline* line = st.line < 0 ? &m_track->Main()
                                         : (st.line < int(m_transit.size()) ? m_transit[st.line].track.get() : nullptr);
            Towns::StationPlace p;
            p.name = st.name;
            p.kind = st.kind;
            p.line = st.line;
            p.union_ = st.building && (st.kind == 3 || AZStd::string(st.name).find("Union Station") != AZStd::string::npos);
            if (line)
            {
                const Sim::TrackPoint tp = line->At(AZ::GetClamp(double(st.along), 0.0, line->Length()));
                p.at = V(tp.position);
                p.angle = float(std::atan2(tp.forward.y, tp.forward.x));
            }
            else
                p.kind = 2;   // no line: no town
            places.push_back(p);
        }
        // what's taken already: every track (8 m samples in 50 m cells), the stations, the engine terminals, industries
        struct Taken
        {
            AZStd::unordered_map<int64_t, AZStd::vector<AZ::Vector2>> cells;
            AZStd::vector<AZ::Vector3> discs;   // x, y, radius
            static int64_t Key(float x, float y) { return (int64_t(int32_t(std::floor(y / 50.0f))) << 32) | int64_t(uint32_t(int32_t(std::floor(x / 50.0f)))); }
        };
        auto taken = AZStd::make_shared<Taken>();
        auto sample = [&](const Sim::TrackSpline& t)
        {
            for (double s = 0.0; s <= t.Length(); s += 8.0)
            {
                const Sim::Vec3 q = t.At(s).position;
                taken->cells[Taken::Key(float(q.x), float(q.y))].push_back(AZ::Vector2(float(q.x), float(q.y)));
            }
        };
        sample(m_track->Main());
        for (int i = 0; i < m_track->SpurCount(); ++i) sample(m_track->SpurTrack(i));
        for (const TransitLine& t : m_transit) if (t.track) sample(*t.track);
        for (const Towns::StationPlace& p : places) taken->discs.push_back(AZ::Vector3(p.at.GetX(), p.at.GetY(), 22.0f));   // the depot itself
        for (const TerminalSite& t : s_terminals) taken->discs.push_back(AZ::Vector3(t.x, t.y, 180.0f));
        for (const IndustrySite& s : m_industries) for (const AZ::Vector3& d : s.clear) taken->discs.push_back(d);
        if (!m_towns) m_towns = AZStd::make_unique<Towns>();
        m_towns->ground = [](float x, float y, float& z)
        {
            bool exists = false;
            AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(z, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                x, y, AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
            return exists;
        };
        m_towns->taken = [taken](float x, float y, float r)
        {
            const float reach = r + 9.0f;    // the track's half width and a margin
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    auto it = taken->cells.find(Taken::Key(x + dx * 50.0f, y + dy * 50.0f));
                    if (it == taken->cells.end()) continue;
                    for (const AZ::Vector2& q : it->second)
                        if ((q.GetX() - x) * (q.GetX() - x) + (q.GetY() - y) * (q.GetY() - y) < reach * reach) return true;
                }
            for (const AZ::Vector3& d : taken->discs)
                if (std::hypot(d.GetX() - x, d.GetY() - y) < d.GetZ() + r) return true;
            return false;
        };
        m_towns->clearTrees = [this](float x, float y, float r) { if (m_forest) m_forest->AddClearing(x, y, r); };
        m_towns->Build(fp, places);
        LinkIndustries();
    }

    void TestLineComponent::ShuttleAtStop(Shuttle& sh, double front)
    {
        // a city train calls: the town sees it, riders for here get off (and pay), riders for its other stops get on
        if (!m_towns || sh.line < 0) return;
        Sim::World& w = m_towns->World();
        namespace SD = Sim::StationData;
        int here = -1;
        double best = 90.0;
        std::vector<int> others;
        const double L = sh.track->Length();
        for (int k = 0; k < SD::Count; ++k)
        {
            if (SD::Stations[k].line != sh.line) continue;
            double d = std::fabs(SD::Stations[k].along - front);
            if (sh.loop) d = AZ::GetMin(d, AZ::GetMin(std::fabs(SD::Stations[k].along - front + L), std::fabs(SD::Stations[k].along - front - L)));
            const int e = m_towns->StationOf(k);
            if (e < 0) continue;
            if (d < best) { best = d; here = e; }
            others.push_back(e);
        }
        if (here < 0) return;
        Sim::Stopped(w, here);
        int aboard = 0;
        for (size_t i = 0; i < sh.riders.size();)
        {
            Shuttle::Riders& r = sh.riders[i];
            if (r.to == here)
            {
                Sim::Fare(w, r.from, here, r.count, (m_time - r.since) / 3600.0);
                sh.riders.erase(sh.riders.begin() + i);
                continue;
            }
            aboard += r.count;
            ++i;
        }
        others.erase(std::remove(others.begin(), others.end(), here), others.end());
        std::vector<int> got;
        if (Sim::Board(w, here, others, sh.seats - aboard, got) > 0)
            for (size_t k = 0; k < others.size(); ++k)
                if (got[k] > 0) sh.riders.push_back({here, others[k], got[k], m_time});
    }

    void TestLineComponent::PlayerAtStop()
    {
        if (!m_towns || !m_train || !m_railway || m_playerMove < 0) return;
        Sim::World& w = m_towns->World();
        const Sim::TrackNetwork::Place at = m_railway->HeadPlace(m_playerMove);
        if (at.spur >= 0) return;
        // left the last depot behind: it may count again next time
        if (m_playerStop >= 0 && std::fabs(at.main - m_playerStopMain) > 600.0) m_playerStop = -1;
        if (std::fabs(m_train->Speed()) > 0.2) return;
        namespace SD = Sim::StationData;
        // the depot it's standing at: within its train's length of the platform (the main line's depots)
        double best = 250.0;
        int here = -1;
        std::vector<int> others;
        for (int k = 0; k < SD::Count; ++k)
        {
            if (SD::Stations[k].line != -1) continue;
            const int e = m_towns->StationOf(k);
            if (e < 0) continue;
            others.push_back(e);
            const double d = std::fabs(SD::Stations[k].along - at.main);
            if (d < best) { best = d; here = e; }
        }
        if (here < 0 || here == m_playerStop) return;
        m_playerStop = here;
        m_playerStopMain = at.main;
        Sim::Stopped(w, here);
        // riders: in coaches only (80 seats each)
        int seats = 0;
        for (const auto& car : m_train->Cars()) if (car.spec.kind == "coach") seats += 80;
        int off = 0, aboard = 0;
        double fares = 0;
        for (size_t i = 0; i < m_playerRiders.size();)
        {
            if (m_playerRiders[i].to == here)
            {
                fares += Sim::Fare(w, m_playerRiders[i].from, here, m_playerRiders[i].count, (m_time - m_playerRiders[i].since) / 3600.0);
                off += m_playerRiders[i].count;
                m_playerRiders.erase(m_playerRiders.begin() + i);
                continue;
            }
            aboard += m_playerRiders[i].count;
            ++i;
        }
        others.erase(std::remove(others.begin(), others.end(), here), others.end());
        int on = 0;
        if (seats > aboard)
        {
            std::vector<int> got;
            on = Sim::Board(w, here, others, seats - aboard, got);
            for (size_t k = 0; k < others.size(); ++k)
                if (k < got.size() && got[k] > 0) m_playerRiders.push_back({here, others[k], got[k], m_time});
        }
        const Sim::Station& st = w.stations[size_t(here)];
        if (seats > 0)
            Say(AZStd::string::format("%s: %d off (fares $$%.0f), %d on", st.name.c_str(), off, fares, on));
        AZ_Printf("IronHorizon", "stopped at %s: service counted, %d off ($%.0f), %d on, %d seats", st.name.c_str(), off, fares, on, seats);
    }

    double TestLineComponent::SpeedLimitMph() const
    {
        // the posted limit at the head (Dec 4: from the track itself, Sim::PostedSpeeds); in a siding, the siding's own
        // track and its turnouts' diverging speed
        const Sim::TrackNetwork::Place at = m_railway->HeadPlace(m_playerMove);
        if (at.siding >= 0) return AZ::GetMin(Sim::TrackMaxMph(m_plan.SidingSpec(at.siding), false), Sim::TurnoutMph(m_plan.turnoutNumber));
        return Sim::ZoneMph(m_zones, at.main);
    }

    void TestLineComponent::DrawHud()
    {
        // The driver's panel (Dec 3, the owner: "make it like trainz 22 and trains 2010"): our own look, laid out the
        // way those games do it. A round speedometer and the levers at the bottom right, the road ahead (signal,
        // grade, switch, work) at the top left, the engine's gauges at the top right, the keys small at the bottom.
        auto* viewports = AZ::Interface<AZ::RPI::ViewportContextRequestsInterface>::Get();
        AZ::RPI::ViewportContextPtr viewport = viewports ? viewports->GetDefaultViewportContext() : nullptr;
        auto* fonts = AZ::Interface<AzFramework::FontQueryInterface>::Get();
        AzFramework::FontDrawInterface* font = fonts ? fonts->GetDefaultFontDrawInterface() : nullptr;
        if (!viewport || !font || !viewport->GetRenderScene())
        {
            return;
        }
        const AzFramework::WindowSize size = viewport->GetViewportSize();
        const float w = float(size.m_width), h = float(size.m_height);
        const float unit = h / 1080.0f;   // everything is laid out on a 1080-high screen
        const float W = w / unit;          // the screen's width in those units
        m_hudW = W;

        // shapes: gathered into one list of coloured triangles, drawn once
        AZStd::vector<AZ::Vector3> verts;
        AZStd::vector<AZ::Color> colours;
        auto P = [&](float x, float y) { return AZ::Vector3(x * unit / w, y * unit / h, 0.0f); };
        auto tri = [&](float ax, float ay, float bx, float by, float cx, float cy, const AZ::Color& c)
        {
            verts.push_back(P(ax, ay)); verts.push_back(P(bx, by)); verts.push_back(P(cx, cy));
            colours.push_back(c); colours.push_back(c); colours.push_back(c);
        };
        auto rect = [&](float x, float y, float rw, float rh, const AZ::Color& c)
        {
            tri(x, y, x + rw, y, x + rw, y + rh, c);
            tri(x, y, x + rw, y + rh, x, y + rh, c);
        };
        // a rounded card: a rectangle with its corners cut by quarter circles
        auto card = [&](float x, float y, float rw, float rh, const AZ::Color& c, float r = 10.0f)
        {
            rect(x + r, y, rw - 2 * r, rh, c);
            rect(x, y + r, r, rh - 2 * r, c);
            rect(x + rw - r, y + r, r, rh - 2 * r, c);
            const float cx[4] = {x + r, x + rw - r, x + rw - r, x + r}, cy[4] = {y + r, y + r, y + rh - r, y + rh - r};
            for (int k = 0; k < 4; ++k)
            {
                const float a0 = 3.14159265f * (1.0f + 0.5f * k);
                for (int s = 0; s < 6; ++s)
                {
                    const float a = a0 + 0.5f * 3.14159265f * s / 6, b = a0 + 0.5f * 3.14159265f * (s + 1) / 6;
                    tri(cx[k], cy[k], cx[k] + r * std::cos(a), cy[k] + r * std::sin(a), cx[k] + r * std::cos(b), cy[k] + r * std::sin(b), c);
                }
            }
        };
        // a ring segment from angle a to b (radians, screen y down), between radii r0 and r1
        auto arc = [&](float cx, float cy, float r0, float r1, float a, float b, const AZ::Color& c)
        {
            const int n = AZStd::max(2, int(std::fabs(b - a) * 24));
            for (int s = 0; s < n; ++s)
            {
                const float u = a + (b - a) * s / n, v = a + (b - a) * (s + 1) / n;
                tri(cx + r0 * std::cos(u), cy + r0 * std::sin(u), cx + r1 * std::cos(u), cy + r1 * std::sin(u), cx + r1 * std::cos(v), cy + r1 * std::sin(v), c);
                tri(cx + r0 * std::cos(u), cy + r0 * std::sin(u), cx + r1 * std::cos(v), cy + r1 * std::sin(v), cx + r0 * std::cos(v), cy + r0 * std::sin(v), c);
            }
        };
        auto disc = [&](float cx, float cy, float r, const AZ::Color& c) { arc(cx, cy, 0.0f, r, 0.0f, 6.2831853f, c); };
        auto bar = [&](float x0, float y0, float x1, float y1, float thick, const AZ::Color& c)
        {
            const float dx = x1 - x0, dy = y1 - y0, len = AZStd::max(0.001f, std::sqrt(dx * dx + dy * dy));
            const float nx = -dy / len * thick * 0.5f, ny = dx / len * thick * 0.5f;
            tri(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c);
            tri(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
        };
        // text, drawn after the shapes so it sits on top
        struct Text { float x, y, size; AZ::Color colour; AzFramework::TextHorizontalAlignment align; AZStd::string text; };
        AZStd::vector<Text> texts;
        using Align = AzFramework::TextHorizontalAlignment;
        auto text = [&](float x, float y, float sz, const AZ::Color& c, Align a, const AZStd::string& s) { texts.push_back({x, y, sz, c, a, s}); };

        const AZ::Color white(0.95f, 0.95f, 0.92f, 1.0f), dim(0.66f, 0.69f, 0.72f, 1.0f), faint(0.45f, 0.48f, 0.52f, 1.0f);
        const AZ::Color amber(1.0f, 0.72f, 0.25f, 1.0f), red(1.0f, 0.33f, 0.28f, 1.0f), green(0.45f, 1.0f, 0.6f, 1.0f), yellow(1.0f, 0.85f, 0.3f, 1.0f);
        const AZ::Color handle(0.86f, 0.87f, 0.88f, 1.0f);
        const AZ::Color fillGo(0.32f, 0.78f, 0.45f, 1.0f), fillBrake(0.92f, 0.36f, 0.26f, 1.0f), fillDyn(0.95f, 0.66f, 0.2f, 1.0f), fillBlue(0.35f, 0.62f, 0.95f, 1.0f);

        const Sim::SteamEngine* boiler = m_train->Steam();
        const auto& c = m_controls;
        const auto& lead = m_train->Cars().front();
        const Sim::TrackPoint here = m_track->At(m_train->HeadPosition());
        const float mph = float(std::fabs(m_train->Speed()) * Mph);
        const float topMph = boiler ? 80.0f : 70.0f;
        auto flush = [&](float textScale = 1.0f)
        {
            if (AZ::RPI::AuxGeomDrawPtr draw = AZ::RPI::AuxGeomFeatureProcessorInterface::GetDrawQueueForScene(viewport->GetRenderScene()); draw && !verts.empty())
            {
                AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
                args.m_verts = verts.data();
                args.m_vertCount = uint32_t(verts.size());
                args.m_colors = colours.data();
                args.m_colorCount = uint32_t(colours.size());
                args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Translucent;
                args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::Off;
                args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::Off;
                args.m_viewProjectionOverrideIndex = draw->GetOrAdd2DViewProjOverride();
                draw->DrawTriangles(args);
            }
            for (const Text& t : texts)
            {
                AzFramework::TextDrawParameters p;
                p.m_drawViewportId = viewport->GetId();
                p.m_position = AZ::Vector3(t.x * unit, t.y * unit, 1.0f);
                p.m_color = t.colour;
                p.m_textSizeFactor = t.size * unit * textScale;
                p.m_hAlign = t.align;
                p.m_vAlign = AzFramework::TextVerticalAlignment::Center;
                font->DrawScreenAlignedText2d(p, t.text);
            }
        };
        // ---- Easy (DCC) mode: the approved T4 layout (Dec 3, hearth-workspace iron-horizon/mockups/2026-12-03-driver-hud/t4-dcc-radar.jpg):
        // the speed controller ring at the bottom right with back / stop / forward beside it, the round map at the bottom left,
        // the speed limit, signal and junction in a column at the top right, the job card at the top left, the driver
        // commands along the bottom. The only layout now (Dec 5, the owner: "get rid of [the old UI] and use the new
        // ui"); with full controls (F1) the ring shows the throttle and a control card sits beside it.
        {
            const AZ::Color grey(0.227f, 0.243f, 0.267f, 0.84f), greyDark(0.133f, 0.145f, 0.161f, 0.9f), edge(0.47f, 0.494f, 0.525f, 1.0f);
            const AZ::Color black(0.047f, 0.047f, 0.047f, 1.0f), signWhite(0.96f, 0.96f, 0.94f, 1.0f), ringGreen(0.31f, 0.78f, 0.43f, 1.0f);
            m_hudButtons.clear();
            // the job card
            {
                AZStd::string jobText = "No work given";
                AZ::Color jobColour = dim;
                for (const Work& job : m_work)
                {
                    jobText = AZStd::string::format("%s %s", job.done ? "Done:" : "Job:", job.text.c_str());
                    jobColour = job.done ? green : white;
                    if (!job.done) break;
                }
                // water over the line (Dec 4): where the train stands, or the first spot ahead within a quarter mile
                AZStd::string waterText;
                AZ::Color waterColour = amber;
                if (m_forest)
                {
                    bool drowned = false;
                    double deepest = -1.0;
                    for (const auto& car : m_train->Cars()) { drowned = drowned || car.drowned; deepest = AZStd::max(deepest, car.water); }
                    if (drowned)
                    {
                        waterText = AZStd::string::format("Water %.0f in over the rail: the motors are cut out", deepest * 39.37);
                        waterColour = red;
                    }
                    else if (deepest > -0.02)
                    {
                        waterText = AZStd::string::format("Wading: water %.0f in %s the rail head", std::fabs(deepest) * 39.37, deepest > 0 ? "over" : "under");
                    }
                    else
                    {
                        for (double ahead = 20.0; ahead <= 400.0; ahead += 20.0)
                        {
                            const double at = m_train->HeadPosition() + ahead * (m_train->Speed() < -0.1 ? -1.0 : 1.0);
                            if (at < 0.0 || at > m_track->Length()) break;
                            const AZ::Vector3 rail = OnTrack(at, 0).GetTranslation();
                            const float over = m_forest->WaterLevelOnLine(rail.GetX(), rail.GetY()) - rail.GetZ();
                            if (over > -0.05f)
                            {
                                waterText = AZStd::string::format("Water over the line ahead: %.0f in %s the rail, %.0f ft on", std::fabs(over) * 39.37f,
                                    over > 0 ? "over" : "just under", ahead * 3.281);
                                break;
                            }
                        }
                    }
                }
                // leaves crushed on the rail (Dec 4): the engineer's warning, as a real crew is told of slippery rail
                if (waterText.empty() && !m_leafFilm.empty())
                {
                    const size_t k = size_t(AZStd::max(0.0, m_train->HeadPosition() / 50.0));
                    if (k < m_leafFilm.size() && m_leafFilm[k] > 0.35f)
                    {
                        waterText = m_leafFilm[k] > 0.7f ? "Slippery rail: leaves crushed on the line (sand, and brake early)"
                                                        : "Leaves on the line: the rail is slick (sand helps)";
                        waterColour = amber;
                    }
                }
                // the train the camera follows (V): its line, speed and what it's doing
                if (waterText.empty() && m_watch >= 0 && m_watch < int(m_shuttles.size()))
                {
                    const Shuttle& sh = *m_shuttles[m_watch];
                    const double front = sh.dir > 0 ? sh.train->HeadPosition() : sh.train->TailPosition();
                    waterText = AZStd::string::format("Watching: %s, %.0f mph, %s, next stop %.2f mi (V next, ih_watch -1 back to yours)", sh.name.c_str(),
                        std::fabs(sh.train->Speed()) * Mph, sh.dwell > 0.0 ? AZStd::string::format("at a stop, leaves in %.0f s", sh.dwell).c_str()
                        : AZStd::string::format("%.2f of %.2f mi", front / MetresPerMile, sh.track->Length() / MetresPerMile).c_str(),
                        sh.nextStop / MetresPerMile);
                    waterColour = green;
                }
                const bool message = m_time < m_messageUntil || !waterText.empty();
                const AZStd::string facts = AZStd::string::format("Grade %+.1f%%   Milepost %.2f   %.0f tons, %zu cars", here.grade * 100,
                    m_train->HeadPosition() / MetresPerMile, m_train->TotalMass() / 907.2, m_train->Cars().size());
                // the card as wide as its longest line (the HUD's font is monospaced, ~0.8 of its size a letter), never
                // narrower than before, so a long job or warning stays on it
                float wide = AZStd::max(jobText.size() * 0.8f * 17.0f, facts.size() * 0.8f * 15.0f);
                if (message) wide = AZStd::max(wide, (waterText.empty() ? m_message.size() : waterText.size()) * 0.8f * 15.0f);
                card(24, 24, AZStd::max(560.0f, wide + 44.0f), message ? 98 : 70, grey, 10);
                text(44, 48, 17, jobColour, Align::Left, jobText);
                text(44, 74, 15, dim, Align::Left, facts);
                if (!waterText.empty()) text(44, 100, 15, waterColour, Align::Left, waterText);
                else if (message) text(44, 100, 15, amber, Align::Left, m_message);
            }
            // the town card (Dec 6): the nearest town's people and jobs, its demand bars (the Cities: Skylines ones), what
            // its shops and builders have, and its riders waiting; the company's earnings. N hides it.
            if (m_towns && m_townCard)
            {
                const Sim::World& w = m_towns->World();
                const int ti = m_towns->NearestTown(m_streamCamera, 2200.0f);
                const float cw = 560.0f, cx = 24.0f, cy = 134.0f;   // under the job card
                if (ti >= 0)
                {
                    const Sim::Town& t = w.towns[size_t(ti)];
                    card(cx, cy, cw, 200, grey, 10);
                    text(cx + 20, cy + 22, 18, white, Align::Left, AZStd::string(t.name.c_str()));
                    text(cx + 20, cy + 44, 14, dim, Align::Left,
                         AZStd::string::format("%d people   %d jobs   %.1f trains an hour", t.population, t.jobs, t.service));
                    // demand: a bar each for homes, shops, works, offices (up: wanted, down: too many)
                    static const char* const zoneNames[4] = {"Homes", "Shops", "Works", "Offices"};
                    const AZ::Color zoneColours[4] = {AZ::Color(0.36f, 0.8f, 0.42f, 1.0f), AZ::Color(0.35f, 0.62f, 0.95f, 1.0f),
                                                      AZ::Color(0.95f, 0.78f, 0.25f, 1.0f), AZ::Color(0.4f, 0.85f, 0.85f, 1.0f)};
                    for (int z = 0; z < 4; ++z)
                    {
                        const float bx = cx + 24 + z * 58.0f, base = cy + 112.0f;   // bars from y 68 to 156
                        const float d = AZ::GetClamp(float(t.demand[size_t(z + 1)]), -1.0f, 1.0f);
                        rect(bx, base - 44, 30, 88, AZ::Color(0.1f, 0.11f, 0.12f, 0.9f));
                        if (d >= 0) rect(bx, base - 44 * d, 30, 44 * d, zoneColours[z]);
                        else rect(bx, base, 30, -44 * d, AZ::Color(0.6f, 0.25f, 0.22f, 1.0f));
                        rect(bx - 2, base - 1, 34, 2, faint);
                        text(bx + 15, cy + 162, 12, dim, Align::Center, zoneNames[z]);
                    }
                    // supplies: how much of each need is met (trucks cover a little; your trains the rest)
                    static const char* const needNames[Sim::NeedCount] = {"Food", "Goods", "Fuel", "Lumber", "Concrete"};
                    for (int n = 0; n < Sim::NeedCount; ++n)
                    {
                        const float sx = cx + 290, sy = cy + 58 + n * 17.0f;
                        const float met = AZ::GetClamp(float(t.satisfied[size_t(n)]), 0.0f, 1.0f);
                        text(sx, sy + 7, 13, dim, Align::Left, needNames[n]);
                        rect(sx + 72, sy + 1, 150, 12, AZ::Color(0.1f, 0.11f, 0.12f, 0.9f));
                        rect(sx + 72, sy + 1, 150 * met, 12, met > 0.7f ? fillGo : met > 0.45f ? fillDyn : fillBrake);
                    }
                    const double waiting = t.station >= 0 ? w.stations[size_t(t.station)].waiting[size_t(Sim::Cargo::Passengers)] : 0.0;
                    text(cx + 290, cy + 152, 13, dim, Align::Left, AZStd::string::format("Riders waiting: %.0f", waiting));
                }
                const AZStd::string money = AZStd::string::format("Earned: $$%s", [](double v) {
                    AZStd::string s = AZStd::string::format("%.0f", v), out;
                    for (size_t i = 0; i < s.size(); ++i) { if (i && (s.size() - i) % 3 == 0) out += ','; out += s[i]; }
                    return out; }(w.money).c_str());
                text(cx + 20, cy + (ti >= 0 ? 186 : 18), 15, green, Align::Left, money);
                // the industry card (Dec 6): the nearest plant within a third of a mile: what it has, makes and takes
                int near_ = -1;
                float bestDist = 550.0f;
                for (size_t i = 0; i < m_industries.size(); ++i)
                {
                    const float d = (m_industries[i].yard - m_streamCamera).GetLength();
                    if (m_industries[i].plant >= 0 && d < bestDist) { bestDist = d; near_ = int(i); }
                }
                if (near_ >= 0)
                {
                    const IndustrySite& site = m_industries[size_t(near_)];
                    const Sim::Plant& p = w.plants[size_t(site.plant)];
                    const Sim::IndustryInfo& info = Sim::Info(p.kind);
                    const float iy = cy + (ti >= 0 ? 212.0f : 46.0f);
                    card(cx, iy, cw, 110, grey, 10);
                    text(cx + 20, iy + 22, 18, white, Align::Left, AZStd::string(site.plantName.c_str()));
                    text(cx + 20, iy + 44, 14, dim, Align::Left, AZStd::string::format("%s, level %d   %d jobs", info.name, p.level, info.jobs * p.level));
                    auto flows = [&](const std::array<Sim::Flow, 2>& fl)
                    {
                        AZStd::string out;
                        for (const Sim::Flow& f : fl)
                            if (f.cargo != Sim::Cargo::Count)
                                out += AZStd::string::format("%s%s %.0f tons", out.empty() ? "" : ",  ", Sim::Info(f.cargo).name, p.stock[size_t(f.cargo)]);
                        return out;
                    };
                    const AZStd::string makes = flows(info.out), takes = flows(info.in);
                    text(cx + 20, iy + 68, 14, white, Align::Left, makes.empty() ? AZStd::string("Makes nothing to ship (it burns what it takes)") : "Ready to ship: " + makes);
                    text(cx + 20, iy + 90, 14, dim, Align::Left, takes.empty() ? AZStd::string("Needs nothing brought in") : "Has in: " + takes +
                        AZStd::string::format("   (%.0f%% supplied)", p.supplied * 100.0));
                }
            }
            // the column: speed limit sign, signal head, junction
            {
                const float cx = W - 24 - 110;
                card(cx, 24, 110, 330, grey, 12);
                // US speed limit sign: white, black border, SPEED LIMIT over the number
                const float sx = cx + 20, sy = 40;
                // the limits are for the autopilot; the player isn't held to them, but going over turns the sign red
                // (the owner, Dec 3: "dont enforece them on the player just show a warning")
                const double limit = SpeedLimitMph();
                const bool over = mph > limit + 1.0;
                const bool flash = over && std::fmod(m_time, 1.0) < 0.6;
                const AZ::Color face = over ? (flash ? AZ::Color(0.86f, 0.12f, 0.1f, 1.0f) : AZ::Color(0.62f, 0.08f, 0.07f, 1.0f)) : signWhite;
                const AZ::Color ink = over ? signWhite : black;
                card(sx, sy, 70, 90, face, 6);
                card(sx + 4, sy + 4, 62, 82, ink, 4);
                card(sx + 6.5f, sy + 6.5f, 57, 77, face, 3);
                text(sx + 35, sy + 18, 11, ink, Align::Center, "SPEED");
                text(sx + 35, sy + 31, 11, ink, Align::Center, "LIMIT");
                text(sx + 35, sy + 51, 34, ink, Align::Center, AZStd::string::format("%.0f", limit));   // centred in the space under LIMIT
                // the signal ahead: a three-light head, the lit one in its colour
                const float hx = cx + 38, hy = 146;
                card(hx, hy, 34, 90, black, 10);
                AZ::Color lit = faint;
                int which = -1;
                AZStd::string dist = "--";
                if (const Sim::Railway::Ahead ahead = m_railway->SignalsAhead(m_playerMove); ahead.valid)
                {
                    which = ahead.aspect == Sim::Aspect::Clear ? 0 : (ahead.aspect == Sim::Aspect::Approach ? 1 : 2);
                    lit = which == 0 ? green : (which == 1 ? yellow : red);
                    dist = AZStd::string::format("%.1f mi", ahead.distance / MetresPerMile);
                }
                const AZ::Color lamp[3] = {green, yellow, red};
                for (int i = 0; i < 3; ++i) disc(hx + 17, hy + 17 + i * 28, 10, i == which ? lamp[i] : AZ::Color(0.16f, 0.16f, 0.16f, 1.0f));
                text(cx + 55, 254, 15, lit, Align::Center, dist);
                // the next switch: the straight road and the turnout, the way it's lined drawn bright
                const float jx = cx + 25, jy = 272;
                card(jx, jy, 60, 60, greyDark, 8);
                const int sw = NextSwitch();
                const bool toSiding = sw != -1 && SwitchLined(sw);
                bar(jx + 30, jy + 52, jx + 30, jy + 10, 5, sw == -1 || !toSiding ? white : faint);
                bar(jx + 30, jy + 36, jx + 12, jy + 14, 5, toSiding ? white : faint);
                if (sw != -1)
                {
                    const double ahead = SwitchFrom(sw) - m_train->HeadPosition();
                    text(cx + 55, jy + 48 + 26, 13, dim, Align::Center, ahead > 0 ? AZStd::string::format("%.1f mi", ahead / MetresPerMile) : "on it");
                }
            }
            // the round map, north up, 2 miles to the rim: the line, the sidings, the signals, the other train, us
            {
                const float R = 140, mcx = 24 + 150, mcy = 1080 - 24 - 150;
                disc(mcx, mcy, R + 6, edge);
                disc(mcx, mcy, R, AZ::Color(0.07f, 0.1f, 0.078f, 0.9f));
                arc(mcx, mcy, R * 0.33f - 0.5f, R * 0.33f + 0.5f, 0, 6.2831853f, AZ::Color(0.24f, 0.31f, 0.25f, 1.0f));
                arc(mcx, mcy, R * 0.66f - 0.5f, R * 0.66f + 0.5f, 0, 6.2831853f, AZ::Color(0.24f, 0.31f, 0.25f, 1.0f));
                const Sim::Vec3 me = m_track->At(m_train->HeadPosition()).position;
                const double reach = 2.0 * MetresPerMile;
                const float scale = float(R / reach);
                auto toMap = [&](const Sim::Vec3& v, float& x, float& y)
                {
                    x = mcx + float(v.x - me.x) * scale;
                    y = mcy - float(v.y - me.y) * scale;
                    const float dx = x - mcx, dy = y - mcy;
                    return dx * dx + dy * dy < (R - 4) * (R - 4);
                };
                auto drawLine = [&](const Sim::Track& t, double from, double to, float thick, const AZ::Color& col)
                {
                    float px = 0, py = 0;
                    bool had = false;
                    for (double d = AZStd::max(0.0, from); d <= AZStd::min(t.Length(), to); d += 40.0)
                    {
                        float x, y;
                        const bool in = toMap(t.At(d).position, x, y);
                        if (in && had) bar(px, py, x, y, thick, col);
                        px = x; py = y; had = in;
                    }
                };
                const AZ::Color railCol(0.82f, 0.82f, 0.78f, 1.0f);
                const Sim::TrackNetwork::Place us = m_railway->HeadPlace(m_playerMove);
                drawLine(m_geometry->Main(), us.main - reach * 1.5, us.main + reach * 1.5, 4, railCol);
                for (int i = 0; i < m_geometry->SidingCount(); ++i)
                {
                    const Sim::SidingSpec& s = m_geometry->Siding(i);
                    if (s.to < us.main - reach * 1.5 || s.from > us.main + reach * 1.5) continue;
                    drawLine(m_geometry->SidingTrack(i), 0, 1e9, 3, railCol);
                }
                for (int i = 0; i < m_geometry->SpurCount(); ++i) drawLine(m_geometry->SpurTrack(i), 0, 1e9, 3, railCol);
                for (const TransitLine& tr : m_transit) drawLine(*tr.track, 0, 1e9, 2, railCol);
                for (const Sim::Railway::SignalInfo& sig : m_railway->Signals())
                {
                    if (sig.westbound) continue;   // the ones facing us
                    float x, y;
                    if (toMap(m_geometry->Main().At(sig.main).position, x, y))
                        disc(x, y, 5, sig.aspect == Sim::Aspect::Clear ? green : (sig.aspect == Sim::Aspect::Approach ? yellow : red));
                }
                if (m_ai)
                {
                    float x, y;
                    if (toMap(m_geometry->Main().At(m_railway->HeadPlace(m_aiMove).main).position, x, y)) disc(x, y, 7, fillBlue);
                }
                // us: an arrow pointing the way the train faces
                const Sim::Vec3 f = m_track->At(m_train->HeadPosition()).forward;
                const float fl = AZStd::max(0.001f, float(std::sqrt(f.x * f.x + f.y * f.y)));
                const float fx = float(f.x) / fl, fy = -float(f.y) / fl;
                tri(mcx + fx * 14, mcy + fy * 14, mcx - fx * 8 - fy * 9, mcy - fy * 8 + fx * 9, mcx - fx * 8 + fy * 9, mcy - fy * 8 - fx * 9, amber);
                text(mcx, mcy - R + 16, 13, dim, Align::Center, "N");
                text(mcx, mcy + R - 16, 12, faint, Align::Center, "2 mi");
            }
            // the speed controller: a ring, green from 0 to the speed asked for, a knob there; the speed in the middle
            {
                const float R = 135, dcx = W - 215, dcy = 1080 - 240;
                const float a0 = 3.14159265f * 0.75f, sweep = 3.14159265f * 1.5f;
                const float set = float(std::fabs(m_easySpeed) * Mph);
                // with full controls the ring is the throttle (the regulator on a steamer) instead of the speed asked for
                const float power = boiler ? float(c.steam.regulator) : float(c.throttle) / 8.0f;
                const float t = m_easyMode ? AZStd::clamp(set / topMph, 0.0f, 1.0f) : AZStd::clamp(power, 0.0f, 1.0f);
                disc(dcx, dcy, R + 18, grey);
                arc(dcx, dcy, R + 3, R + 13, 0, 6.2831853f, edge);
                arc(dcx, dcy, R - 18, R + 2, a0, a0 + sweep, greyDark);
                arc(dcx, dcy, R - 18, R + 2, a0, a0 + sweep * t, ringGreen);
                const float ka = a0 + sweep * t;
                disc(dcx + (R - 8) * std::cos(ka), dcy + (R - 8) * std::sin(ka), 16, handle);
                disc(dcx, dcy, R - 34, greyDark);
                text(dcx, dcy - 30, 56, white, Align::Center, AZStd::string::format("%.0f", mph));
                text(dcx, dcy + 22, 16, dim, Align::Center, "MPH");
                text(dcx, dcy + 54, 16, amber, Align::Center, m_easyMode ? AZStd::string::format("set %.0f", set)
                    : (boiler ? AZStd::string::format("regulator %.0f%%", c.steam.regulator * 100) : AZStd::string::format("notch %d", c.throttle)));
                m_dialCentre = AZ::Vector2(dcx, dcy);
                m_dialRadius = R;
                // back / stop / forward
                // the direction buttons, named (the owner asked what the arrows were)
                const char* labels[3] = {"REVERSE", "STOP", "FORWARD"};
                bool lit[3] = {m_easyBack && set > 0.5f, set <= 0.5f, !m_easyBack && set > 0.5f};
                if (!m_easyMode)
                {
                    // full controls: the reverser (the cut-off on a steamer)
                    const double dir = boiler ? c.steam.cutoff : (c.reverser == Sim::Reverser::Forward ? 1.0 : (c.reverser == Sim::Reverser::Reverse ? -1.0 : 0.0));
                    lit[0] = dir < -0.02; lit[1] = std::fabs(dir) <= 0.02; lit[2] = dir > 0.02;
                }
                for (int i = 0; i < 3; ++i)
                {
                    // in a row under the ring (the owner, Dec 3)
                    const float bw = 96, bh = 32, bx = dcx - (3 * bw + 2 * 8) * 0.5f + i * (bw + 8), by = dcy + R + 26;
                    const AZ::Color on = i == 1 ? AZ::Color(0.86f, 0.3f, 0.24f, 0.9f) : AZ::Color(0.31f, 0.78f, 0.43f, 0.9f);
                    card(bx, by, bw, bh, lit[i] ? on : grey, 7);
                    text(bx + bw * 0.5f, by + bh * 0.5f, 15, white, Align::Center, labels[i]);
                    m_hudButtons.push_back({bx, by, bw, bh, 100 + i});
                }
            }
            // full controls (F1): the levers and the brake and engine gauges on a card beside the ring, in the same look
            if (!m_easyMode)
            {
                struct Row { const char* name; float t; AZ::Color fill; AZStd::string reading; };
                AZStd::vector<Row> rows;
                if (boiler)
                {
                    rows.push_back({"Regulator", float(c.steam.regulator), fillGo, AZStd::string::format("%.0f%%", c.steam.regulator * 100)});
                    rows.push_back({"Cut-off", float(std::fabs(c.steam.cutoff)), fillBlue, AZStd::string::format("%s %.0f%%", c.steam.cutoff > 0.02 ? "F" : (c.steam.cutoff < -0.02 ? "R" : "-"), std::fabs(c.steam.cutoff) * 100)});
                    rows.push_back({"Air brake", float(c.trainBrake), fillBrake, AZStd::string::format("%.0f%%", c.trainBrake * 100)});
                    rows.push_back({"Engine brake", float(c.independentBrake), fillBrake, AZStd::string::format("%.0f%%", c.independentBrake * 100)});
                    const float maxPsi = float(boiler->Spec().maxPressure);
                    rows.push_back({"Boiler", float(boiler->BoilerPressure() / maxPsi), boiler->SafetyValves() ? amber : fillBlue, AZStd::string::format("%.0f psi", boiler->BoilerPressure())});
                    rows.push_back({"Water glass", float(boiler->WaterGlass() / 100), boiler->LowWater() || boiler->Dead() ? red : fillBlue, AZStd::string::format("%.0f%%", boiler->WaterGlass())});
                    rows.push_back({"Fire", float(boiler->FireHeat()), fillDyn, AZStd::string::format("%.0f%%", boiler->FireHeat() * 100)});
                }
                else
                {
                    rows.push_back({"Throttle", float(c.throttle) / 8.0f, fillGo, AZStd::string::format("notch %d", c.throttle)});
                    rows.push_back({"Dynamic brake", float(c.dynamicBrake), fillDyn, AZStd::string::format("%.0f%%", c.dynamicBrake * 100)});
                    rows.push_back({"Air brake", float(c.trainBrake), fillBrake, AZStd::string::format("%.0f%%", c.trainBrake * 100)});
                    rows.push_back({"Independent", float(c.independentBrake), fillBrake, AZStd::string::format("%.0f%%", c.independentBrake * 100)});
                    rows.push_back({"Load", float(m_train->Amps() / 1300.0), m_train->Slipping() ? red : fillGo, AZStd::string::format("%.0f A", m_train->Amps())});
                }
                rows.push_back({"Brake pipe", float(lead.brakePipe / 110.0), fillGo, AZStd::string::format("%.0f psi", lead.brakePipe)});
                rows.push_back({"Brake cylinder", float(lead.cylinder / 75.0), fillBrake, AZStd::string::format("%.0f psi", lead.cylinder)});
                rows.push_back({"Main reservoir", float(m_train->MainReservoir() / 150.0), dim, AZStd::string::format("%.0f psi", m_train->MainReservoir())});
                const float cw = 380, ch = 26 + 30 * rows.size() + 62;
                const float cx0 = W - 215 - 135 - 18 - 16 - cw, cy0 = 1080 - 84 - ch;
                card(cx0, cy0, cw, ch, grey, 12);
                float y = cy0 + 24;
                for (const Row& r : rows)
                {
                    text(cx0 + 18, y + 6, 15, dim, Align::Left, r.name);
                    card(cx0 + 150, y, 130, 12, greyDark, 4);
                    rect(cx0 + 150, y, 130 * AZStd::clamp(r.t, 0.0f, 1.0f), 12, r.fill);
                    text(cx0 + cw - 18, y + 6, 15, white, Align::Right, r.reading);
                    y += 30;
                }
                // the lamps, and the keys for these controls
                struct Lamp { const char* name; bool on; AZ::Color colour; };
                const Lamp lamps[] = {{boiler ? "WHISTLE" : "HORN", c.horn, amber}, {"BELL", c.bell, amber}, {"LIGHT", c.headlight, yellow},
                                      {"SAND", c.sand || m_train->Sanding(), amber}, {"SLIP", m_train->Slipping(), red}, {"EMERG.", c.emergency, red}};
                float lx = cx0 + 14;
                for (const Lamp& l : lamps)
                {
                    card(lx, y, 54, 22, l.on ? AZ::Color(l.colour.GetR() * 0.55f, l.colour.GetG() * 0.55f, l.colour.GetB() * 0.55f, 0.95f) : greyDark, 6);
                    text(lx + 27, y + 11, 10, l.on ? white : faint, Align::Center, l.name);
                    lx += 59;
                }
                text(cx0 + 18, y + 42, 11, faint, Align::Left, boiler ? "W/S regulator  A/D cut-off  [ ] air  ; ' engine  R/F fire  I injector  G fireman"
                                                                     : "W/S throttle  A/D reverser  , . dynamic  [ ] air  ; ' independent  F1 easy");
            }
            // the driver commands
            {
                static const char* names[] = {"Drive to", "Couple", "Decouple", "Drive via", "Wait", "Load", "Stop"};
                const int n = 7;
                const float bw = 104, gap = 8, total = n * (bw + gap) + 12;
                const float x0 = W * 0.5f - total * 0.5f, y0 = 1080 - 70;
                card(x0, y0, total, 52, grey, 10);
                for (int i = 0; i < n; ++i)
                {
                    const float bx = x0 + 10 + i * (bw + gap);
                    const bool on = m_driverCommand == i;
                    card(bx, y0 + 6, bw, 40, on ? AZ::Color(0.31f, 0.78f, 0.43f, 0.9f) : greyDark, 6);
                    text(bx + bw * 0.5f, y0 + 26, 14, on ? white : dim, Align::Center, names[i]);
                    m_hudButtons.push_back({bx, y0 + 6, bw, 40, i});
                }
                if (m_driverCommand >= 0 && !m_driverStatus.empty())
                    text(W * 0.5f, y0 - 18, 16, white, Align::Center, m_driverStatus);
            }
            flush(0.74f);   // the engine's font runs larger than the mockup's
            return;
        }

    }
}
