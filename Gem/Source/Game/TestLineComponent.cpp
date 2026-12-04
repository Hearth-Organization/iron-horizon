#include "TestLineComponent.h"
#include "Forest.h"
#include "WorldAssets.h"
#include "../Render/Photoreal.h"
#include "../Render/RayTracing.h"
#include "../Render/Sky.h"

#include <AtomLyIntegration/CommonFeatures/CoreLights/AreaLightBus.h>

#include <Atom/RPI.Public/AuxGeom/AuxGeomDraw.h>
#include <Atom/RPI.Public/AuxGeom/AuxGeomFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/RPI.Public/RenderPipeline.h>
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

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <chrono>

// the terrain's shared material (its season settings, ihSnow and ihAutumn); kept here, not in the header, as the
// header is also built where Atom's RPI isn't linked
static AZ::Data::Instance<AZ::RPI::Material> s_terrainMaterial;

namespace IronHorizon
{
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
        void Haze(const AZ::ConsoleCommandContainer& a) { Run("ih_haze", a); }
        void Engine(const AZ::ConsoleCommandContainer& a) { Run("ih_engine", a); }
        void ContentList(const AZ::ConsoleCommandContainer& a) { Run("ih_content", a); }
        void Where(const AZ::ConsoleCommandContainer& a) { Run("ih_where", a); }
        void Lineside(const AZ::ConsoleCommandContainer& a) { Run("ih_lineside", a); }
        void GroundCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_ground", a); }
        void Pour(const AZ::ConsoleCommandContainer& a) { Run("ih_pour", a); }
        void ForestCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_forest", a); }
        void SeasonCmd(const AZ::ConsoleCommandContainer& a) { Run("ih_season", a); }
        void Dig(const AZ::ConsoleCommandContainer& a) { Run("ih_dig", a); }
        void Wet(const AZ::ConsoleCommandContainer& a) { Run("ih_wet", a); }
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
        AZ_CONSOLEFREEFUNC("ih_wet", Wet, AZ::ConsoleFunctorFlags::Null, "ih_wet <0..1> [x y half-size m]: wet the test patch or part of it (1 soaks it; dirt turns to mud)");
        AZ_CONSOLEFREEFUNC("ih_press", Press, AZ::ConsoleFunctorFlags::Null, "ih_press <kPa> [x y half-size m]: press the test patch down");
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
        AZ_CONSOLEFREEFUNC("ih_where", Where, AZ::ConsoleFunctorFlags::Null, "ih_where: print where the train is and how fast");
    }

    namespace
    {
        constexpr double MetresPerMile = 1609.344;
        constexpr double Mph = 2.236936;  // m/s to mph

        AZ::Vector3 V(const Sim::Vec3& v) { return AZ::Vector3(float(v.x), float(v.y), float(v.z)); }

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
            m_view = View(AZ::GetClamp(int(value), 0, int(View::Count) - 1));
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
        else if (name == "ih_pour" || name == "ih_dig" || name == "ih_wet" || name == "ih_press")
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
            const double at = AZ::GetClamp(value * MetresPerMile, 400.0, m_track->Length() - 50.0);
            m_easySpeed = 0;
            BuildTrain(at);
            if (m_railway && m_playerMove >= 0) m_railway->SetTrain(m_playerMove, m_train.get());
            m_linesideAt = -1;
        }
        else if (name == "ih_lights") { c.headlight = value != 0; }
        else if (name == "ih_horn") { c.horn = value != 0; c.steam.whistle = value != 0; }
        else if (name == "ih_hud") { m_hud = value != 0; }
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
        AZ_Printf("IronHorizon", "%s: train at %.3f miles, %.1f mph, %s", name.c_str(), m_train->HeadPosition() / MetresPerMile,
            std::fabs(m_train->Speed()) * Mph, m_easyMode ? "easy" : "full sim");
    }

    void TestLineComponent::Activate()
    {
        LineCommands::s_running = this;
        m_bridge.Start();
        Content::StartDropIn();
        m_track = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings());
        BuildWorld();
        BuildSignals();
        BuildTrain(m_startAt);
        BuildAiTrain(m_track->Siding(0).to + m_aiStartBelowTop);
        m_playerMove = m_railway->Add(m_train.get(), m_track.get(), false);
        {
            // the first job: leave the last four hoppers in the summit siding
            Work job;
            const auto& cars = m_train->Cars();
            for (size_t i = cars.size() >= 4 ? cars.size() - 4 : 0; i < cars.size(); ++i) job.cars.push_back(cars[i].id);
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
        m_forest.reset();
        for (SignalView& view : m_signalViews)
            for (AZ::Entity* lamp : view.lamps) destroy(lamp);
        m_signalViews.clear();
        DestroyConsist(m_aiCars);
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
        m_world.push_back(Spawn("Lake", "assets/models/water/lake/lake.fbx.azmodel", "assets/materials/lakewater.azmaterial"));
        // The forests (Tools/make_forest.py), streamed round the camera.
        if (AZ::RPI::Scene* scene = AZ::RPI::Scene::GetSceneForEntityId(GetEntityId()))
        {
            // smooth edges with TAA: leaves, grass blades, rails and wires shimmer and stair-step without it
            // (the pipeline's default, MSAA, can't smooth the cut-out edges of leaves and grass)
            if (auto pipeline = scene->GetDefaultRenderPipeline())
            {
                pipeline->SetActiveAAMethod("TAA");
            }
            if (auto* meshes = scene->GetFeatureProcessor<AZ::Render::MeshFeatureProcessorInterface>())
            {
                // tens of thousands of the same few trees: drawn instanced, as many as share a model in one go
                if (auto* console = AZ::Interface<AZ::IConsole>::Get())
                {
                    console->PerformCommand("r_meshInstancingEnabled true");
                }
                m_forest = AZStd::make_unique<Forest>(meshes);
                m_forest->SetDecals(scene->GetFeatureProcessor<AZ::Render::DecalFeatureProcessorInterface>());
                const bool near = m_forest->Load("@projectroot@/Assets/World/forest.bin");
                const bool far = m_forest->LoadFar("@projectroot@/Assets/World/far_forest.bin");
                m_forest->LoadGrass("@projectroot@/Assets/World/grass.bin");
                m_forest->LoadImpostors("@projectroot@/Assets/World/impostors.json");
                {
                    // the right-of-way along every track: mown short, the shoulder worn
                    AZStd::vector<AZ::Vector3> line;
                    const auto add = [&line](const Sim::TrackSpline& t)
                    {
                        for (double d = 0; d <= t.Length(); d += 3.0) line.push_back(V(t.At(d).position));
                    };
                    add(m_track->Main());
                    for (int i = 0; i < m_track->SidingCount(); ++i) add(m_track->SidingTrack(i));
                    m_forest->AddLine(line);
                }
                if (!near && !far)
                {
                    m_forest.reset();
                }
            }
        }
        // The track: the main line, then each siding beside it.
        LayTrack(m_track->Main(), 0, m_track->Main().Length());
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            LayTrack(m_track->SidingTrack(i), 0, m_track->SidingTrack(i).Length());
        }
    }

    void TestLineComponent::LayTrack(const Sim::TrackSpline& track, double from, double to)
    {
        // Panels laid end to end, each following the curve and the banking at its start: long panels where the line is
        // nearly straight, short ones on the curves so the rails never stray from the curve.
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
            const Sim::TrackPoint ahead = track.At(s + 30.0);
            const bool straight = (here.radius == 0 || here.radius > 2500) && (ahead.radius == 0 || ahead.radius > 2500) && s + 30.0 <= to;
            const PanelKind& kind = Panels[straight ? 1 : 0];
            const Sim::Vec3 a = here.position, b = track.At(s + kind.length).position;
            AZ::Transform tm = onTrack(s);
            tm.SetRotation(Frame(V(b - a), tm.GetBasisZ()));
            using Part = AZStd::pair<const char*, const char*>;
            const Part parts[3] = {Part(kind.rails, "assets/materials/trackrails.azmaterial"),
                                   Part(kind.ties, "assets/materials/trackties.azmaterial"),
                                   Part(kind.ballast, "assets/materials/trackballast.azmaterial")};
            for (const Part& part : parts)
            {
                if (AZ::Entity* e = Spawn("Track", part.first, part.second))
                {
                    AZ::TransformBus::Event(e->GetId(), &AZ::TransformBus::Events::SetWorldTM, tm);
                    m_world.push_back(e);
                }
            }
            s += kind.length;
            ++count;
        }
        AZ_Printf("IronHorizon", "Track: %d panels", count);
    }

    void TestLineComponent::BuildSignals()
    {
        // The railway's signals: at every block boundary, one facing each way, on the engineer's (right-hand) side of
        // the track for that direction; at a siding, the one on the siding's side stands beside the siding.
        m_geometry = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings());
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

    int TestLineComponent::NextSwitch() const
    {
        // the nearest siding whose points are ahead of the train (or that the train is on)
        int best = -1;
        double bestAt = 1e12;
        const double head = m_train->HeadPosition();
        for (int i = 0; i < m_track->SidingCount(); ++i)
        {
            const double from = m_track->RouteFrom(i), to = m_track->RouteTo(i);
            if (to < head - 1.0) continue;
            if (from < bestAt) { best = i; bestAt = from; }
        }
        return best;
    }

    void TestLineComponent::ThrowNextSwitch()
    {
        const int i = NextSwitch();
        if (i < 0)
        {
            m_message = "No switch ahead";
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
                m_train->AddLocomotive(Content::CarSpecFor(engineVehicle), Content::LocomotiveSpecFor(engineVehicle));
            }
            else
            {
                m_power = Power::Diesel;
                m_train->AddLocomotive(Sim::SixAxleDiesel(), Sim::SixAxleDieselPower());
            }
        }
        else if (m_power == Power::Steam)
        {
            m_train->AddSteamLocomotive(Sim::ArticulatedSteam(), Sim::ArticulatedSteamSpec(), Sim::SteamTender());
        }
        else
        {
            m_train->AddLocomotive(Sim::SixAxleDiesel(), Sim::SixAxleDieselPower());
        }
        const int cars = 14;
        for (int i = 0; i < cars; ++i)
        {
            m_train->AddCar(i % 3 == 2 ? Sim::Boxcar(true) : Sim::CoveredHopper(true));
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
                view.body.push_back(piece);
            }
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

    void TestLineComponent::BuildAiTrain(double headAt)
    {
        DestroyConsist(m_aiCars);
        // its own route: the line lined into the summit siding, run westward
        m_aiRoute = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings());
        m_aiRoute->Line(0, true);
        m_aiTrack = AZStd::make_unique<Sim::ReversedTrack>(*m_aiRoute);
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
        cut->route = AZStd::make_unique<Sim::TrackNetwork>(Sim::TestLinePoints(), Sim::TestLineSidings());
        for (int i = 0; i < m_track->SidingCount(); ++i) cut->route->Line(i, m_track->Lined(i));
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

    void TestLineComponent::PlaceTrain()
    {
        PlaceCars(*m_train, *m_track, m_cars);
        if (m_ai) PlaceCars(*m_ai, *m_aiTrack, m_aiCars);
        for (auto& cut : m_cuts) PlaceCars(*cut->train, *cut->route, cut->views);
    }

    void TestLineComponent::PlaceCars(const Sim::Train& train, const Sim::Track& track, AZStd::vector<CarView>& views)
    {
        const auto& cars = train.Cars();
        for (size_t i = 0; i < cars.size() && i < views.size(); ++i)
        {
            CarView& view = views[i];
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
            for (Piece& p : view.body)
            {
                if (p.entity)
                    AZ::TransformBus::Event(p.entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, body * p.local * spin(p));
            }
            for (Piece& p : view.front)
            {
                if (p.entity)
                    AZ::TransformBus::Event(p.entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, front * p.local * spin(p));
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
        if (id == Mouse::Button::Right) { m_looking = held; return false; }

        if (id == Key::Function01 && began) { m_easyMode = !m_easyMode; m_easySpeed = std::fabs(m_train->Speed()); return true; }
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
            m_view = View((int(m_view) + 1) % int(View::Count));
            m_linesideAt = -1;
            return true;
        }
        if (id == Key::EditSpace) { c.horn = held; c.steam.whistle = held; return true; }
        if (id == Key::AlphanumericB && began) { c.bell = !c.bell; return true; }
        if (id == Key::AlphanumericT && began) { ThrowNextSwitch(); return true; }
        if (id == Key::NavigationPageUp && began) { m_keep = AZ::GetMin(m_keep + 1, int(m_train->Cars().size()) - 1); return true; }
        if (id == Key::NavigationPageDown && began) { m_keep = AZ::GetMax(m_keep - 1, 0); return true; }
        if (id == Key::AlphanumericU && began) { UncoupleHere(); return true; }
        if (id == Key::AlphanumericH && began) { c.headlight = !c.headlight; return true; }
        if (id == Key::AlphanumericX) { c.sand = held; return true; }
        if (id == Key::EditBackspace && began) { c.emergency = !c.emergency; return true; }

        if (m_easyMode)
        {
            if (id == Key::AlphanumericW) { m_speedUp = held; return true; }
            if (id == Key::AlphanumericS) { m_speedDown = held; return true; }
            if (id == Key::AlphanumericD && began) { m_easySpeed = std::fabs(m_easySpeed); return true; }
            if (id == Key::AlphanumericA && began) { m_easySpeed = -std::fabs(m_easySpeed); return true; }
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
        const double dt = AZ::GetClamp(double(deltaTime), 0.0, 0.1);
        m_time += dt;
        // where the game's own frame time goes (ih_fps prints it): a running average of each part, in ms
        auto clock = std::chrono::steady_clock::now();
        const auto lap = [this, &clock](int part)
        {
            const auto now = std::chrono::steady_clock::now();
            const float ms = float(std::chrono::duration<double, std::milli>(now - clock).count());
            m_partMs[part] += (ms - m_partMs[part]) * 0.05f;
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
            if (m_speedUp) m_easySpeed += (m_easySpeed >= 0 ? accel : -accel) * dt;
            if (m_speedDown) m_easySpeed -= (m_easySpeed >= 0 ? accel : -accel) * dt;
            m_easySpeed = AZ::GetClamp(m_easySpeed, -10.0 / Mph, 60.0 / Mph);
            move(m_easyBrake, m_brakeMore, m_brakeLess, 0.5);
            drive = m_easy.Drive(*m_train, m_easySpeed, m_easyBrake, dt);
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
            const float snow = float(d < 90 ? 1.0 - ramp(d, 60, 88) : ramp(d, 335, 358));
            // in steps of 0.1 (each change has the terrain draw its ground again), and once more on reaching all or nothing (so the end of a change isn't left short)
            const auto ends = [](float now, float was) { return (now == 0.0f || now == 1.0f) && now != was; };
            if (std::abs(straw - m_groundAutumn) > 0.1f || std::abs(snow - m_groundSnow) > 0.1f ||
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
                        s_terrainMaterial->SetPropertyValue(snowIndex, snow);
                        s_terrainMaterial->SetPropertyValue(strawIndex, straw);
                        const auto t0 = std::chrono::steady_clock::now();
                        s_terrainMaterial->Compile();
                        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        AZ_Printf("IronHorizon", "ground: straw %.2f, snow %.2f (%.1f ms)", straw, snow, ms);
                    }
                }
                m_groundAutumn = straw;
                m_groundSnow = snow;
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
        m_drive = drive;
        m_railway->Update();
        if (m_ai)
        {
            m_ai->Step(dt, Sim::DriveOnRailway(m_aiDriver, *m_ai, *m_railway, m_aiMove, m_aiLimit, dt), m_weather);
        }
        for (auto& cut : m_cuts)
        {
            cut->train->Step(dt, Sim::Controls{}, m_weather);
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
        lap(6);
        if (m_patch)
        {
            m_patch->Step(3);   // a few passes a frame: you see it slide and slump
            m_patch->Update(float(dt));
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
        m_sound.Update(dt, s);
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
                static const Shot shots[] = {{View::Cab, 0, 0}, {View::Chase, 0, 0}, {View::Lineside, 6.5f, 1.6f},
                                             {View::Chase, 0, 0}, {View::Lineside, 28.0f, 14.0f}};
                const Shot& shot = shots[m_tourStep++ % 5];
                m_view = shot.view;
                m_lookYaw = 0;
                m_lookPitch = 0;
                if (shot.view == View::Lineside)
                {
                    // far enough ahead that the train comes up to it and past during the shot
                    const double ahead = AZ::GetMax(120.0, m_train->Speed() * m_tourSeconds * 0.6);
                    m_linesideAt = AZ::GetMin(m_train->HeadPosition() + ahead, m_track->Length() - 1.0);
                    m_linesideSide = (m_tourStep / 5) % 2 ? -shot.side : shot.side;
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
            AZ::Vector3 eye = spot.GetTranslation() + spot.GetBasisY() * m_linesideSide + AZ::Vector3(0, 0, m_linesideHeight);
            {
                // never under the ground: off the line the ground can rise above the rail
                bool exists = false;
                float h = 0.0f;
                AzFramework::Terrain::TerrainDataRequestBus::BroadcastResult(h, &AzFramework::Terrain::TerrainDataRequests::GetHeightFromFloats,
                    eye.GetX(), eye.GetY(), AzFramework::Terrain::TerrainDataRequests::Sampler::BILINEAR, &exists);
                if (exists) eye.SetZ(AZ::GetMax(eye.GetZ(), h + m_linesideHeight));
            }
            view = AZ::Transform::CreateLookAt(eye, loco.GetTranslation() + AZ::Vector3(0, 0, 2.5f));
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

    void TestLineComponent::DrawHud()
    {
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
        const float unit = h / 1080.0f;

        // A dark panel behind the gauges.
        if (AZ::RPI::AuxGeomDrawPtr draw = AZ::RPI::AuxGeomFeatureProcessorInterface::GetDrawQueueForScene(viewport->GetRenderScene()))
        {
            const int32_t overlay = draw->GetOrAdd2DViewProjOverride();
            const float x0 = 24 * unit / w, y0 = 24 * unit / h, x1 = 470 * unit / w, y1 = 410 * unit / h;
            const AZ::Vector3 pts[6] = {AZ::Vector3(x0, y0, 0), AZ::Vector3(x1, y0, 0), AZ::Vector3(x1, y1, 0),
                                        AZ::Vector3(x0, y0, 0), AZ::Vector3(x1, y1, 0), AZ::Vector3(x0, y1, 0)};
            const AZ::Color panel(0.02f, 0.03f, 0.04f, 0.62f);
            AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
            args.m_verts = pts;
            args.m_vertCount = 6;
            args.m_colors = &panel;
            args.m_colorCount = 1;
            args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Translucent;
            args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::Off;
            args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::Off;
            args.m_viewProjectionOverrideIndex = overlay;
            draw->DrawTriangles(args);
        }

        float y = 44 * unit;
        auto line = [&](const AZStd::string& text, const AZ::Color& colour, float scale = 1.0f)
        {
            AzFramework::TextDrawParameters p;
            p.m_drawViewportId = viewport->GetId();
            p.m_position = AZ::Vector3(44 * unit, y + 14 * unit * scale, 1.0f);
            p.m_color = colour;
            p.m_textSizeFactor = 22.0f * unit * scale;
            p.m_hAlign = AzFramework::TextHorizontalAlignment::Left;
            p.m_vAlign = AzFramework::TextVerticalAlignment::Center;
            font->DrawScreenAlignedText2d(p, text);
            y += 30 * unit * scale;
        };
        const AZ::Color white(0.95f, 0.95f, 0.92f, 1.0f), dim(0.7f, 0.72f, 0.75f, 1.0f), amber(1.0f, 0.72f, 0.25f, 1.0f), red(1.0f, 0.35f, 0.3f, 1.0f);
        const auto& lead = m_train->Cars().front();
        const Sim::TrackPoint here = m_track->At(m_train->HeadPosition());
        line(AZStd::string::format("%.0f mph", std::fabs(m_train->Speed()) * Mph), white, 2.0f);
        const char* reverser = m_controls.reverser == Sim::Reverser::Forward ? "Forward" : (m_controls.reverser == Sim::Reverser::Reverse ? "Reverse" : "Neutral");
        if (m_easyMode)
        {
            line(AZStd::string::format("Easy  ·  asking %.0f mph  ·  brake %.0f%%", m_easySpeed * Mph, m_easyBrake * 100), amber);
        }
        else if (!m_train->Steam())
        {
            line(AZStd::string::format("Notch %d  ·  %s  ·  dynamic %.0f%%", m_controls.throttle, reverser, m_controls.dynamicBrake * 100), white);
        }
        if (m_train->Steam())
        {
            DrawSteamGauges([&](const AZStd::string& text, const AZ::Color& colour, float scale) { line(text, colour, scale); });
        }
        else
        {
            line(AZStd::string::format("Amps %.0f%s", m_train->Amps(), m_train->Slipping() ? "   WHEEL SLIP" : ""), m_train->Slipping() ? red : white);
        }
        line(AZStd::string::format("Brake pipe %.0f  ·  cylinder %.0f psi", lead.brakePipe, lead.cylinder), white);
        line(AZStd::string::format("Equalizing %.0f  ·  main %.0f psi", m_train->EqualizingReservoir(), m_train->MainReservoir()), dim);
        line(AZStd::string::format("Train brake %.0f%%  ·  independent %.0f%%%s", m_controls.trainBrake * 100, m_controls.independentBrake * 100,
            m_controls.emergency ? "  ·  EMERGENCY" : ""), m_controls.emergency ? red : dim);
        line(AZStd::string::format("Grade %+.1f%%  ·  milepost %.2f", here.grade * 100, m_train->HeadPosition() / MetresPerMile), white);
        if (const Sim::Railway::Ahead ahead = m_railway->SignalsAhead(m_playerMove); ahead.valid)
        {
            const Sim::Aspect a = ahead.aspect;
            const AZ::Color green(0.45f, 1.0f, 0.6f, 1.0f), yellow(1.0f, 0.85f, 0.3f, 1.0f);
            line(AZStd::string::format("Signal ahead: %s, %.2f mi", a == Sim::Aspect::Clear ? "CLEAR" : (a == Sim::Aspect::Approach ? "APPROACH" : "STOP"),
                ahead.distance / MetresPerMile), a == Sim::Aspect::Clear ? green : (a == Sim::Aspect::Approach ? yellow : red));
        }
        if (const int sw = NextSwitch(); sw >= 0)
        {
            const double ahead = m_track->RouteFrom(sw) - m_train->HeadPosition();
            line(AZStd::string::format("Next switch: %s, lined for the %s%s", m_track->Siding(sw).name, m_track->Lined(sw) ? "siding" : "main",
                ahead > 0 ? AZStd::string::format(", %.1f mi (T)", ahead / MetresPerMile).c_str() : " (on it)"), dim);
        }
        if (m_ai)
        {
            const Sim::TrackNetwork::Place them = m_railway->HeadPlace(m_aiMove), us = m_railway->HeadPlace(m_playerMove);
            line(AZStd::string::format("Westbound freight: %.1f mi %s, %.0f mph%s", std::fabs(them.main - us.main) / MetresPerMile,
                them.main > us.main ? "ahead" : "behind", std::fabs(m_ai->Speed()) * Mph,
                them.siding >= 0 ? (std::fabs(m_ai->Speed()) < 0.05 ? ", waiting in the siding" : ", in the siding") : ""), dim);
        }
        line(AZStd::string::format("Uncouple behind car %d (PgUp/PgDn, U)%s", m_keep,
            m_cuts.empty() ? "" : AZStd::string::format("  ·  %zu cut%s standing", m_cuts.size(), m_cuts.size() == 1 ? "" : "s").c_str()), dim);
        for (const Work& job : m_work)
        {
            line(AZStd::string::format("%s %s", job.done ? "[done]" : "[job]", job.text.c_str()), job.done ? AZ::Color(0.45f, 1.0f, 0.6f, 1.0f) : amber);
        }
        if (m_time < m_messageUntil)
        {
            line(m_message, amber);
        }
        line(AZStd::string::format("%.0f t  ·  %zu cars  ·  %.1f mi driven", m_train->TotalMass() / 1000, m_train->Cars().size(), m_odometer / MetresPerMile), dim);
        line(AZStd::string::format("%s%s%s", m_controls.headlight ? "Headlight  " : "", m_controls.bell ? "Bell  " : "", m_controls.horn ? "HORN" : ""), dim);
        y += 6 * unit;
        if (m_easyMode)
            line("W/S speed  [ ] brake  A/D direction  F1 full sim  F2 change engine  Tab view", dim, 0.75f);
        else if (m_train->Steam())
            line("W/S regulator  A/D reverser  R/F fire  I injector  G fireman  O cocks  [ ] train brake  ; ' engine brake", dim, 0.75f);
        else
            line("W/S throttle  A/D reverser  [ ] train brake  ; ' independent  , . dynamic", dim, 0.75f);
        line(m_train->Steam() ? "Space whistle  B bell  H light  T switch  X sand  Backspace emergency  F1 easy  F2 diesel  Tab view  RMB look"
                              : "Space horn  B bell  H light  T switch  X sand  Backspace emergency  F1 easy  F2 steam  Tab view  RMB look", dim, 0.75f);
    }
}
