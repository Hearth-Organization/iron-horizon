#pragma once
// Iron Horizon: the mountain test line in the game. Put on one entity in the level, with the level's camera.
//
// It lays the world out from the files Tools/make_world.py made (terrain tiles, tunnels, 10 m track panels bent
// piece by piece along the curve), puts the train on the rails, runs the physics (Sim/Train) every frame, moves every
// car and truck to where the physics says, and lets you drive: full sim (throttle, reverser, train brake,
// independent, dynamic, sand, horn, bell, lights) or easy controls (one speed lever, one brake), with cab, chase and
// lineside cameras and a HUD.

#include <AzCore/Component/Component.h>
#include <AzCore/Component/EntityId.h>
#include <AzCore/Component/TickBus.h>
#include <AzCore/Math/Color.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/Math/Vector2.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/containers/unordered_map.h>
#include <AzCore/std/functional.h>
#include <AzCore/std/string/string.h>
#include "Towns.h"
#include <AzCore/std/smart_ptr/unique_ptr.h>
#include <AzFramework/Input/Events/InputChannelEventListener.h>

#include "../Sim/Track.h"
#include "../Sim/Train.h"
#include "../Sim/Signals.h"
#include "../Sim/Railway.h"
#include "../Sim/Industry.h"
#include "../Sim/LinePlan.h"
#include <AzCore/std/smart_ptr/shared_ptr.h>
#include "../Debug/GameBridge.h"
#include "Content.h"
#include "GroundPatch.h"
#include "Dust.h"
#include "Sound.h"
#include "Weather.h"
#include "Spray.h"
#include "GraphicsSettings.h"

namespace AZ
{
    class Entity;
}

namespace IronHorizon
{
    class Forest;   // Forest.h needs the Atom feature headers, which only the game's own library sees

    class TestLineComponent
        : public AZ::Component
        , public AZ::TickBus::Handler
        , public AzFramework::InputChannelEventListener
    {
    public:
        AZ_COMPONENT(TestLineComponent, "{6B0E2A51-3C47-4F1D-9A8B-2E5D7C9F1A34}");
        static void Reflect(AZ::ReflectContext* context);
        TestLineComponent();
        ~TestLineComponent() override;

        // The test line running now (for the ih_* console commands), or null.
        static TestLineComponent* Running();
        // ih_* console commands (so test drives can be scripted and filmed through the game bridge).
        void Command(const AZStd::string& name, const AZStd::vector<AZStd::string>& args);

        void Activate() override;
        void Deactivate() override;

        void OnTick(float deltaTime, AZ::ScriptTimePoint time) override;
        bool OnInputChannelEventFiltered(const AzFramework::InputChannel& inputChannel) override;

    private:
        struct Piece
        {
            AZ::Entity* entity = nullptr;
            AZ::Transform local = AZ::Transform::CreateIdentity();  // offset from the car body or truck
            float spinRadius = 0;   // a wheelset: turns about its axle (local y) by the distance rolled over this radius
            AZ::Vector3 crank = AZ::Vector3::CreateZero();   // a rod: its crank pin at rest; it circles with the wheels
            // a load you can see (Dec 6): 1 a bulk load's surface (coal, stone) that rises and falls with how full the car
            // is, 2 a load on the deck (lumber, plate) shown while it's loaded; 0 not a load
            int fill = 0;
            int shownCargo = -1;      // the cargo its material shows (the bulk surface takes the look of what's in it)
            float fillDepth = 1.0f;   // how far the bulk surface sinks from full to empty (m)
            // running gear beyond a plain crank (Content::Part's motion): 0 crank, 1 link, 2 slide, 3 rock
            int motion = 0;
            AZ::Vector3 axle = AZ::Vector3::CreateZero(), guide = AZ::Vector3::CreateZero(), centre = AZ::Vector3::CreateZero();
            float gain = 1.0f;
        };
        struct CarView
        {
            AZStd::vector<Piece> body;
            Piece frontTruck, rearTruck;
            AZStd::vector<Piece> front, rear;   // parts riding on each truck (imported trucks and their wheelsets)
            double truckCentres = 0;  // distance between truck centres, m
            // a steam engine's smokebox (the body piece the stack's on, -1 none; 1 if it rides the front engine of an
            // articulated) and its stack's top in that piece's own frame, found from its shape once it's loaded
            int smokebox = -1, smokeboxOn = 0;
            bool stackFound = false;
            bool ownStack = false;   // our own 4-8-8-4: the stack's place is known from its model
            bool placed = false;     // placed at least once, and where (a standing car isn't placed again)
            double placedAt = 0.0;
            AZ::Vector3 stackTop = AZ::Vector3::CreateZero();
        };
        // the stacks of the player's steam engines this frame: where, and how fast the engine's going (world)
        struct StackNow { AZ::Vector3 at, vel; };
        AZStd::vector<StackNow> m_stacks;
        double m_exhaustSteam = 0, m_exhaustCoal = 0, m_sinceExhaust = 0;
        void EmitExhaust(float dt);
        bool m_exhaustOn = true;   // ih_industry exhaust <0|1> (a test)
        enum class View { Cab, Chase, Lineside, Ground, Count };   // Ground: the real-ground test patch
        enum class Power { Diesel, Steam, Content };
        bool SpawnContent(const Sim::Train::Car& car, CarView& view);
        AZStd::unordered_map<AZStd::string, Content::Vehicle> m_content;  // imported vehicles, by id
        AZStd::string m_contentId;   // the lead engine when m_power is Content

        AZ::Entity* Spawn(const char* name, const char* model, const char* material);
        void BuildWorld();
        // Lays one track's panels from its kind (Sim::TrackSpec: rail, ties, fastenings, ballast) into `out`.
        void LayTrack(const Sim::TrackSpline& track, double from, double to, const Sim::TrackSpec& spec, AZStd::vector<AZ::Entity*>& out,
                      int bed = 1);   // 1 ballast and ties, 0 ballast only (a turnout's own ties), 2 rails only (a bridge's open deck)
        // the turnouts' own parts at each siding's ends (switch ties, points, frog, guard rails, stand and target)
        void LayTurnouts();
        void ShowSwitchTargets();
        // Lays the whole line from m_plan, and posts its speed limits (taking up any track and boards laid before).
        void LayLine();
        // The track drawn straight through the renderer, not as game entities (Dec 4, the FPS hunt: 7,600 track entities
        // cost the CPU about 9 ms a frame): pieces wait in a queue until their model and material are loaded.
        void PlaceTrackPieces();
        void ClearTrack();
        void PostSpeedBoards();
        void BuildSignals();
        void ShowSignals();
        void ThrowNextSwitch();
        int NextSwitch() const;
        // switches by one number: a siding's index (>= 0), or -2 - k for spur k (the engine terminal lead); -1 none
        bool SwitchLined(int sw) const;
        double SwitchFrom(int sw) const;            // its points along the route, ahead of the train (round the loop)
        const char* SwitchName(int sw) const;
        void BuildTrain(double headAt);
        void ClearTrain();
        bool SteamInput(const AzFramework::InputChannel& input);
        void DrawSteamGauges(const AZStd::function<void(const AZStd::string&, const AZ::Color&, float)>& line);
        void PlaceTrain();
        void PlaceCars(const Sim::Train& train, const Sim::Track& track, AZStd::vector<CarView>& views);
        void SpawnConsist(const Sim::Train& train, AZStd::vector<CarView>& views);
        void DestroyConsist(AZStd::vector<CarView>& views);
        void BuildAiTrain(double headAt);
        void CheckCollision();
        void UncoupleHere();
        void CoupleUp();
        void CheckWork();
        Sim::TrackNetwork::Place PlaceOn(const Sim::TrackNetwork& route, double distance) const { return route.Locate(distance); }
        void UpdateCamera(float dt);
        void UpdateSound(float dt);
        void DrawHud();
        double SpeedLimitMph() const;
        // the HUD's buttons (screen units of a 1080-high screen) for the mouse: id 0-6 driver commands, 100-102 back/stop/forward
        struct HudButton { float x, y, w, h; int id; };
        AZStd::vector<HudButton> m_hudButtons;
        AZ::Vector2 m_dialCentre = AZ::Vector2::CreateZero();
        float m_dialRadius = 0.0f;
        int m_driverCommand = -1;          // the driver command running (0 Drive to ... 6 Stop), -1 none
        AZStd::string m_driverStatus;
        AZStd::string m_commandPlace;
        double m_commandTarget = 0, m_commandTime = 0, m_commandFrom = 0;
        size_t m_commandCuts = 0;
        // the industries (Dec 4): a quarry on West yard track 2 loads hoppers, a ready-mix plant on the summit siding
        // empties them (Sim::Industry); Load spots the train car by car
        // an industry's loadout or pit on its own track; several can belong to one plant (a sawmill takes logs at one and
        // ships lumber from another). `plant` and `station` are its plant's in the towns' economy once that's built.
        struct IndustrySite
        {
            Sim::Industry sim; int siding = 0; double along = 0.5; AZStd::vector<AZ::Vector3> clear;
            int kind = -1;                  // Sim::IndustryKind
            AZStd::string plantName;        // the plant it belongs to
            AZ::Vector3 yard = AZ::Vector3::CreateZero();   // the plant's middle (its yard), on the ground
            int plant = -1, station = -1;
            double earned = 0;              // what deliveries here have paid ($)
            // parts stood on the ground (placed again once the terrain's height is known): entity, where it stands
            struct Grounded { AZ::EntityId id; AZ::Transform tm; float x = 0, y = 0; bool pile = false; AZ::Vector3 centre = AZ::Vector3::CreateZero(); float shown = -1.0f;
                // its size (m) and what it is, and whether it's real ground now (a GroundPatch) instead of the cone
                float pileR = 0, pileH = 0; int pileMat = 0; bool ground = false; };
            AZStd::vector<Grounded> grounded;
            AZ::EntityId stream;            // the load pouring from the chute (bulk loadouts), shown while a car fills
            AZ::Transform streamTm = AZ::Transform::CreateIdentity();
            double pouring = -1e9;          // when it last moved a load (game seconds)
            bool streamShown = false;
            AZ::Vector3 railPoint = AZ::Vector3::CreateZero();   // the chute's or pit's place on the track
            float chuteLow = 0.0f;      // the spout: 0 lifted, 1 lowered to a car's rim
            bool chutePlaced = false;
        };
        void LinkIndustries();
        void ShowPiles();   // the yards' piles grow and shrink with what the plant has on hand
        // The yards' piles as real ground (Dec 7, the owner: "We have fully moldable terrains, might as well have the
        // train cars be able to be live loaded with them"): each pile is a block of Sim::Ground the stacker pours onto
        // and the loader digs out of, following the plant's stock, so it slumps and slides as real coal and stone do.
        struct PilePatch
        {
            size_t site = 0, grounded = 0;
            AZStd::unique_ptr<GroundPatch> patch;
            int material = 0;                      // Sim::Material
            float radius = 0, height = 0;          // the full pile (m)
            AZ::Vector3 centre;                    // world, on the patch's floor
            double volume = 0, maxVolume = 0;      // m^3 in it now, and in a full pile
            float due = 0;
            bool built = false;
            int pours = 0, digs = 0;
        };
        AZStd::vector<AZStd::unique_ptr<PilePatch>> m_pilePatches;
        // The car under a bulk chute (Dec 7, the owner: "it needs to be faster and look like real material piling up"):
        // its load is real ground too while it's filled, a block the size of the car's inside that the chute pours
        // into as it shuttles from end to end, so the load lands, heaps and runs down at its own angle
        struct CarLoad
        {
            AZStd::unique_ptr<GroundPatch> patch;
            int car = -1, site = -1, material = 0;
            double density = 1000.0;   // kg/m^3 of the load as it lies
            double owed = 0;           // m^3 poured by the chute and not yet in the block
            double fed = -1.0e9;       // when the chute last poured
            float floor = 0, top = 0;  // the inside's floor and rim height in the car's frame (m)
            AZ::Vector3 inside = AZ::Vector3::CreateZero();   // the inside's middle in the car's frame
            AZ::Vector3 chute = AZ::Vector3::CreateZero();    // the chute's mouth in the world (where it pours)
        };
        AZStd::vector<AZStd::unique_ptr<CarLoad>> m_carLoads;   // the car under the chute and the last two filled
        void FeedCarLoad(size_t site, int car, int cargo, double kg);
        Dust m_dust;
        float m_dustTest = 0, m_dustTestDrop = 0.6f, m_dustTestMoisture = -1.0f;   // ih_industry <n> dust: tons still to drop, and how far
        int m_dustTestSite = -1;   // the dust bulk loading, piles and pits put in the air (Dust.h)
        // what's dropped somewhere: its dust, by the weather (the wind, and the load's wetness: rain soaks it)
        void DustFrom(int cargo, const AZ::Vector3& at, double kg, float drop, float spread);
        void BuildPilePatches();
        void SyncPilePatches(float dt);
        AZStd::vector<IndustrySite> m_industries;
        int m_commandSite = -1, m_commandWorked = 0;   // m_commandSite -2: unloading at a town's team track
        int m_commandTown = -1;                        // the economy station whose town is being unloaded to
        double m_spotPower = 1.0;                      // the throttle worked while spotting the last few yards
        bool m_spotHeld = false;      // a car's at the chute or pit and being held there
        bool m_flooding = false;      // creeping a cut through under a flood loadout
        double m_floodDir = 1.0;
        double m_floodBrake = 0.0;    // the light train-brake application holding the creep on a grade
        double m_commandPay = 0;
        double IndustrySpot(const IndustrySite& site) const;   // the chute or pit, m along the train's route
        void BuildIndustries();
        Sim::AutoDriver m_playerDriver;    // the autopilot for the player's train (keeps the speed limits and signals)
        bool m_easyBack = false, m_dialDrag = false, m_cursorShown = false;
        float m_hudW = 1920.0f;
        AZ::Vector2 CursorInHud() const;
        void ShowCursor(bool show);
        void DialTo(const AZ::Vector2& at);
        void HudClick(int id);
        void StartDriverCommand(int command);
        void EndDriverCommand(bool finished);
        void Say(const AZStd::string& text);
        Sim::Controls RunDriverCommand(double dt);
        void PlaceLights(const AZ::Transform& loco);
        AZ::Transform OnTrack(double distance, double up) const;
        static AZ::Transform OnTrackOf(const Sim::Track& track, double distance, double up);

        AZ::EntityId m_camera;
        AZ::EntityId m_environment;              // the level's Atom Default Environment, for the photoreal look
        AZStd::vector<AZ::EntityId> m_lights;    // headlight L, R, ditch light L, R (spot lights in the level)
        bool m_photoreal = false;
        AZ::EntityId m_sun;                      // the level's sun (directional light and physical sky), for the time of day
        AZ::EntityId m_globalSky;                // the level's image-based light
        double m_hours = 6.4;                    // time of day, solar hours (ih_time)
        double m_hourRate = 0;                   // game hours per real second (0: the clock stands still)
        double m_day = 180;                      // game days since 1 January of year 0 (the living ground grows by it)
        double m_seasonSeconds = 0;              // ih_seasons: real seconds a season lasts (0: the calendar only moves with the clock)
        int m_shownSeason = 1;                   // the season the trees and grass are wearing
        float m_groundSnow = -1, m_groundAutumn = -1, m_groundWet = -1, m_groundSnowLine = -1e6f;  // the ground's season last given to the terrain's material (0-1)
        // ih_fps: frame times over the last few seconds (for the 60 fps minimum)
        AZStd::vector<float> m_frameTimes;
        size_t m_frameAt = 0;
        bool m_freeze = false;    // ih_freeze: the camera held still (testing)
        float m_freezeSpin = 0;
        float m_partLast[8] = {};   // ih_spikes: each part of the last frame, ms
        int m_uploadsSeen = 0;
        float m_partMs[8] = {};   // ih_fps: each part of the game's own frame, ms (a running average)
        bool m_skyDirty = true;
        float m_skyWait = 0;
        bool m_lightsOn = true;
        AZStd::vector<float> m_lightIntensity;
        double m_startAt = 600.0;  // where the train starts, m along the line

        AZStd::unique_ptr<Sim::TrackNetwork> m_track;
        AZStd::unique_ptr<Sim::Train> m_train;
        Sound m_sound;                           // the train's sound and the country's (Sound.h; ih_sound)
        Sim::Controls m_drive;                   // what the train was last driven with (for the sound)
        AZStd::unique_ptr<Forest> m_forest;      // the mountain line's forests, streamed round the camera
        AZStd::unique_ptr<GroundPatch> m_patch;  // the real-ground test patch (ih_ground), when it's out
        // the railway: both directions' signals, the single-track stretches, meets at the sidings
        // the city transit lines (Dec 5): laid and drawn; not yet in the network the trains run on
        struct TransitLine { Sim::TransitSpec spec; AZStd::shared_ptr<Sim::TrackSpline> track; };
        AZStd::vector<TransitLine> m_transit;
        // Trains of their own on the transit lines and the branches (Dec 5, the owner: "connect them, so i can watch the
        // train on them"): each runs its own line, stopping at its stations, round a loop or back and forth end to end
        struct Shuttle
        {
            AZStd::string name;
            const Sim::Track* track = nullptr;
            AZStd::unique_ptr<Sim::Train> train;
            AZStd::vector<CarView> views;
            Sim::EasyDriver driver;
            int line = -1;                     // its city line (m_transit), or -1
            struct Riders { int from, to, count; double since; };
            AZStd::vector<Riders> riders;      // aboard, by where they got on and where they're going
            int seats = 0;
            double limit = 20.0;               // m/s
            double stopEvery = 1500.0;         // m between its stations
            double dwell = 0.0;                // s left standing at a station
            double nextStop = -1.0;            // the next station's distance along its line
            int dir = 1;
            bool loop = false;
            AZStd::vector<double> stops;       // its line's stations (m along it), Tools/make_stations.py
        };
        double NextStop(const Shuttle& sh, double front) const;
        AZStd::vector<AZStd::unique_ptr<Shuttle>> m_shuttles;
        int m_watch = -1;                      // the shuttle the camera follows (V key, ih_watch), -1: your own train
        void BuildShuttles();
        void StepShuttles(double dt);
        // the towns and their economy (Dec 6, Towns.h, Sim/Economy.h): drawn near the camera, growing with service
        AZStd::unique_ptr<Towns> m_towns;
        bool m_townsBuilt = false, m_townCard = true;
        void BuildTowns();
        void ShuttleAtStop(Shuttle& sh, double front);
        // your own train at the line's depots (Dec 6): the towns count it as service, and riders in its coaches get off
        // (and pay) or on
        void PlayerAtStop();
        AZStd::vector<Shuttle::Riders> m_playerRiders;
        int m_playerStop = -1;          // the depot it last stopped at (economy station), till it's left it behind
        double m_playerStopMain = 0;
        AZStd::unique_ptr<Sim::TrackNetwork> m_geometry;   // the line itself, for the railway's blocks
        AZStd::unique_ptr<Sim::Railway> m_railway;
        int m_playerMove = -1, m_aiMove = -1;
        struct SignalView { AZ::Entity* lamps[3] = {nullptr, nullptr, nullptr}; int shown = -1; };
        AZStd::vector<SignalView> m_signalViews;
        Sim::Controls m_controls;
        Sim::Weather m_weather;
        GraphicsSettings m_graphics;          // Dec 4: presets and settings, kept in @user@/IronHorizon/graphics.cfg
        bool m_graphicsLoaded = false, m_graphicsApplied = false;
        void ApplyGraphics();
        AZStd::vector<float> m_trackSnow;    // m of snow on the track bed, every 10 m along the line (ploughed by trains)
        // leaves on the line (Dec 4, realism): every 50 m along it, how many broadleaf trees stand near (0..1), the loose
        // leaves lying on the rails, and the film the wheels have crushed them into (0..1, Sim::Weather::railFilm)
        AZStd::vector<float> m_leafSource, m_leafLoose, m_leafFilm;
        double m_leafDayWas = -1;
        void UpdateLeaves();
        float m_trackSnowWas = 0.0f;
        float m_stockSnow = 0.0f, m_stockWet = 0.0f, m_stockSnowSent = 0.0f, m_stockWetSent = 0.0f;   // snow and rain on the trains (0-1)
        Weather m_sky;
        Spray m_spray;                 // water thrown by the trains in floods (Dec 5)
        float m_sprayTest = 0.0f, m_sprayTestDepth = 0.0f;   // ih_spray
        bool m_sprayTestClear = false;
        void EmitSpray(const Sim::Train& train, const Sim::Track& track, float dt);
        AZ::Vector3 m_lastEye = AZ::Vector3::CreateZero();   // sunny, cloudy, fog, rain, storm, snow (ih_weather)
        Sim::EasyDriver m_easy;
        bool m_easyMode = true;     // starts with the easy controls and the new HUD (Dec 5)
        int m_engines = 2;   // diesels at the head, in multiple (the owner, Dec 4: double the power)
        double m_easySpeed = 0;     // m/s the easy lever asks for
        double m_easyBrake = 0;

        AZStd::vector<AZ::Entity*> m_world;
        // the track's kinds stretch by stretch, and the speed limits they give (Dec 4: track kinds); laid and posted
        // apart from the rest of the world so a stretch can be re-laid
        Sim::LinePlan m_plan;
        std::vector<Sim::SpeedZone> m_zones;
        AZStd::vector<AZ::Entity*> m_trackPieces, m_speedBoards;
        struct TrackPiece { AZStd::string model, material; AZ::Transform tm; AZ::Vector3 scale = AZ::Vector3::CreateOne(); int target = -1; int live = -1; };
        // grade crossings (Tools/make_crossings.py, Sim/CrossingData.h): the parts that move or light are 'live' pieces
        struct CrossingArm { int live; AZ::Transform hub; AZ::Vector3 scale; };
        struct CrossingView
        {
            double station = 0; int kind = 0; double warn = 400;
            AZStd::vector<int> lit[2], dark[2];      // the two flashing sides' lit and dark lenses (live ids)
            AZStd::vector<CrossingArm> arms;
            bool active = false; float since = 0, down = 0; int shown = -1;
        };
        AZStd::vector<CrossingView> m_crossingViews;
        int m_liveCount = 0;
        void LayCrossings();
        // yard limit boards, the sidings' derails and their signs, the defect detectors (Tools/make_lineside.py)
        void LayLineside();
        // the line's bridges (Tools/make_bridges.py, Sim/BridgeData.h): spans, their decks and walkways, piers, abutments
        void LayBridges();
        // the engine terminal by the west valley yard (Tools/make_terminal.py): the turntable, two roundhouses, their
        // stall tracks and the lead, an engine standing in every stall
        void LayTerminal();
        void LayStations();                    // Tools/make_stations.py (Dec 5)
        bool ConnectionJoin(int spur, int& transit, double& at, bool& endOn) const;   // where a connection meets its city line
        void LayTerminalAt(const AZ::Vector3& centre, float lead, int spur = -1, double pitIn = 0.0);
        // the turntables (Dec 5: "a turntable that actually turns"): each turns the end of its lead spur (the bridge and
        // the stall beyond, Sim::TrackNetwork::SetTable); its bridge, cab and rails are live pieces turned with it
        struct TableView
        {
            int spur = -1;
            AZ::Vector3 centre;
            float lead = 0;
            double pitIn = 0;                 // m along the spur where it meets the pit on the lead's side
            double angle = 0, target = 0;     // turned from lined-for-the-lead, radians
            AZStd::vector<AZStd::pair<int, AZ::Transform>> parts;   // live piece, its transform lined for the lead
            AZStd::vector<float> stops;       // the angles it can stop at: 0 (the lead) and every empty stall
        };
        AZStd::vector<TableView> m_tables;
        void TurnTable(int stop);             // the table the player's engine is on, to stop n (0: the lead), or the next
        void StepTables(float dt);
        AZStd::vector<AZStd::unique_ptr<Sim::TrackSpline>> m_terminalTracks;
        // on a loop: a train wholly past the join is moved back a lap (its distances stay within one lap)
        void WrapLap(Sim::Train& train, const Sim::TrackNetwork* route = nullptr);
        void UpdateDetectors();
        struct DetectorView { double station = 0; bool passing = false; double mph = 0; };
        AZStd::vector<DetectorView> m_detectors;
        void UpdateCrossings(float dt);
        struct SwitchTarget { int siding; AZ::Transform normal, reversed; };   // siding: a switch number (SwitchLined)
        AZStd::vector<SwitchTarget> m_switchTargets;   // the switch stands' targets (TrackPiece::target indexes them)
        // the switch points (Tools/make_turnouts.py point_rail): live pieces swung about their heels when a switch is thrown
        struct SwitchPoints { int siding;   /* a switch number */ int live[2]; AZ::Transform heel[2]; float side[2]; float divergeSide; float angle; float pos; bool shown = false; };
        AZStd::vector<SwitchPoints> m_switchPoints;
        void UpdatePoints(float dt);
        AZStd::vector<TrackPiece> m_trackQueue;
        struct TrackRender;                          // the renderer's side (TestLineComponent.cpp: Atom headers live there)
        void StreamTrack();                          // the plain track pieces near the camera drawn, far ones given back
        AZ::Vector3 m_streamCamera = AZ::Vector3::CreateZero();
        AZStd::shared_ptr<TrackRender> m_trackRender;
        float m_spikeMs = 0.0f;                                  // ih_spikes
        int m_gpuFrames = 0, m_gpuSeen = 0;                      // ih_gpu
        AZStd::unordered_map<AZStd::string, double> m_gpuTotals;
        AZStd::string m_eventsBefore, m_eventsTwoBefore;
        AZ::Entity* m_lake = nullptr;   // the lake's water (its level follows Weather::Lake)
        float m_lakeShown = 0.0f;
        int m_lakeState = 0;   // 0 open water, 1 ice, 2 snow on the ice
        float m_iblClear = -2.25f, m_iblOvercast = -2.25f;   // our skies' brightness against the level's photo (ih_ibl), stops
        // the open lake's surface by the weather (Dec 4): ripples drift downwind, rougher in wind, pocked by rain
        float m_lakeWave[4] = {0, 0, 0, 0}, m_lakeWaveTime = 0, m_lakeCalm = -1;
        void UpdateLakeSurface(float dt);
        float m_foulCheck = 0.0f;   // next check of the track circuits for high water
        AZStd::vector<CarView> m_cars;
        // the AI freight coming the other way, up the south face, lined into the summit siding for the meet
        AZStd::unique_ptr<Sim::TrackNetwork> m_aiRoute;
        AZStd::unique_ptr<Sim::ReversedTrack> m_aiTrack;
        AZStd::unique_ptr<Sim::Train> m_ai;
        AZStd::vector<CarView> m_aiCars;
        Sim::AutoDriver m_aiDriver;
        // cars you've set out, each standing on its own route (lined as it was when you left it)
        struct Cut
        {
            AZStd::unique_ptr<Sim::TrackNetwork> route;
            AZStd::unique_ptr<Sim::Train> train;
            AZStd::vector<CarView> views;
            int move = -1;
        };
        AZStd::vector<AZStd::unique_ptr<Cut>> m_cuts;
        int m_keep = 4;                  // uncouple behind this many cars (behind the engine)
        // the work: set out these cars in that siding, between those main-line distances
        // kind 0: set the cars out on the siding between from and to; 1: get your engines out of the roundhouse onto the
        // main (off spur 0); 2: couple up to your train (more than m_startEngines cars)
        struct Work { AZStd::string text; AZStd::vector<int> cars; int siding; double from, to; bool done = false; int kind = 0; };
        int m_startEngines = 0;
        // the start (Dec 5): your engines in the roundhouse, your cars on Lakeport yard track 1, trains stored in the yards
        bool SetUpStart();
        void ParkTrains();
        int SpurNamed(const char* name) const;
        AZStd::vector<Work> m_work;
        double m_aiStartBelowTop = 2500.0;  // m below the summit siding on the south face when the level starts
        double m_aiLimit = 17.9;         // 40 mph

        // held keys
        bool m_brakeMore = false, m_brakeLess = false, m_indMore = false, m_indLess = false;
        bool m_dynMore = false, m_dynLess = false, m_speedUp = false, m_speedDown = false;
        float m_lookYaw = 0, m_lookPitch = 0;
        bool m_looking = false;

        View m_view = View::Chase;
        Power m_power = Power::Diesel;
        // held steam keys
        bool m_regUp = false, m_regDown = false, m_cutFwd = false, m_cutBack = false, m_fireUp = false, m_fireDown = false;
        double m_linesideAt = -1;   // where the lineside camera stands, m along the line
        // ih_tour <seconds>: the camera moves on by itself (cab, chase, lineside low, chase, lineside high), 0 stops it
        float m_tourSeconds = 0, m_tourLeft = 0;
        int m_tourStep = 0;
        float m_linesideSide = 11.0f;   // and how far to the side and how high (ih_lineside)
        float m_linesideHeight = 2.2f;
        // ih_cam: a camera fixed at a world point looking at another (for filming anything, not just the train)
        bool m_camFixed = false;
        AZ::Vector3 m_camEye = AZ::Vector3::CreateZero(), m_camAt = AZ::Vector3::CreateZero();
        double m_time = 0;
        double m_odometer = 0;
        AZStd::string m_message;   // a short note on screen (a switch thrown, or why it can't be)
        double m_messageUntil = 0;
        bool m_hud = true;
        bool m_portrait = false;   // ih_portrait: camera rolled a quarter turn, for filming 9:16 at full size
        GameBridge m_bridge;
    };
}
