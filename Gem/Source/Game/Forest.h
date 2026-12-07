#pragma once
// The mountain line's forests: every tree Tools/make_forest.py placed (Assets/World/forest.bin), drawn round the
// camera straight through the mesh feature processor (no entities: tens of thousands of trees, drawn instanced).
// Near the camera every tree, with its trunk; further out one tree in THIN, crowns only (the terrain's own forest
// colour fills between them). The models' own lower levels of detail take over with distance.
#include <Atom/Feature/Decals/DecalFeatureProcessorInterface.h>
#include <Atom/Feature/Mesh/MeshFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Material/Material.h>
#include <Atom/RPI.Public/Image/StreamingImage.h>
#include <AzCore/Math/Vector2.h>
#include <Atom/RPI.Reflect/Material/MaterialAsset.h>
#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/Math/Vector4.h>
#include "../Sim/Cover.h"
#include "../Sim/Ponds.h"
#include <AzCore/std/containers/unordered_map.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/string/string.h>

namespace IronHorizon
{
    class Forest
    {
    public:
        static constexpr int Kinds = 17;      // make_forest.py KINDS, in that order (after the trees: shrubs, boulders, logs, stumps, ferns)
        static constexpr int Variants = 3;
        static constexpr int Seasons = 4;     // spring, summer, autumn, winter

        explicit Forest(AZ::Render::MeshFeatureProcessorInterface* meshes);
        ~Forest();
        Forest(const Forest&) = delete;
        Forest& operator=(const Forest&) = delete;

        bool Load(const char* path);
        // The far stand-ins (Tools/make_forest.py far_forest.bin): a flat picture of each tree, over the whole map,
        // drawn past where the real trees stop, one mesh per 512 m cell, built as the camera comes in range.
        bool LoadFar(const char* path);
        // Real grass round the camera (Tools/make_grass.py grass.bin and GrassClump models): clumps of blades on a
        // jittered grid where the map says grass grows, out to GRASS_REACH m.
        bool LoadGrass(const char* path);
        //! the closed hollows that hold rain as ponds (Tools/make_flood_map.py: Assets/World/ponds.bin)
        bool LoadPonds(const char* path);
        //! each hollow's water: run-off and rain in, sun and soil out (Weather's rates, m/s), spilling over when full
        void StepPonds(double dt, float runoff, float rain, float loss)
        {
            // four times a second is plenty (16,700 hollows)
            m_pondClock += dt; m_pondDue += dt;
            if (m_pondDue >= 0.25) { m_ponds.Step(m_pondDue, runoff, rain, loss); m_pondDue = 0.0; }
        }
        Sim::Ponds& Ponds() { return m_ponds; }
        //! where the water would stand under the line (Tools/make_flood_map.py: Assets/World/track_water.bin)
        bool LoadTrackWater(const char* path);
        //! the water's level at a spot on the line now (m; very low where there's none): the stream or hollow it drains
        //! to plus the run-off standing there, the lake's level beside the lake, or the pond it's in
        float WaterLevelOnLine(float x, float y) const;
        // Streams cells in and out round the camera (a few cells a frame, nearest first).
        void Update(const AZ::Vector3& camera);
        // Swaps every crown to that season's foliage (0 spring .. 3 winter).
        void SetSeason(int season);
        AZ::RPI::Cullable::LodConfiguration TreeLod() const;
        // The living ground cover (Sim/Cover.h): how much grass stands where; the grass round the camera follows it.
        Sim::Cover& Cover() { return m_cover; }
        void SetDay(double day) { m_cover.SetDay(day); }
        // Bare ground shows as soil (decals, Tools/make_bare_soil.py) where the cover was dug, poured over or worn,
        // fading as the grass grows back.
        void SetDecals(AZ::Render::DecalFeatureProcessorInterface* decals) { m_decals = decals; }
        // The line's centre (points a few metres apart): the right-of-way beside it is mown short, and the shoulder
        // walked by track crews is worn thin.
        void AddLine(const AZStd::vector<AZ::Vector3>& points);
        // How far (m) a spot is from the nearest track, up to MownReach (further than that: MownReach).
        float LineDistance(float x, float y) const;
        //! broadleaf trees (the ones that drop their leaves in autumn: aspen, birch, oaks, maples, cottonwood,
        //! serviceberry) standing within r m of (x, y), not felled
        int BroadleavesNear(float x, float y, float r) const;
        static constexpr float MownReach = 24.0f;
        int Season() const { return m_season; }
        // Console ih_forest [near m] [far m] [thin]: how far trees are drawn. Returns what it's set to.
        AZStd::string Command(const AZStd::vector<AZStd::string>& args);
        int Drawn() const { return m_drawn; }
        size_t Trees() const { return m_trees.size(); }

    private:
        struct Tree { uint16_t x, y, z; uint8_t kindVariant, yawSize; };
        struct Handle { AZ::Render::MeshFeatureProcessorInterface::MeshHandle mesh; uint8_t kind; bool foliage; uint8_t variant; int8_t season = -1; uint32_t tree = 0; };
        // A cell changes from ring `from` to ring `ring` a few meshes a frame (Step): first what the new ring doesn't
        // want is put by (`removeAt` walks the handles), then what it wants and the old ring didn't is added
        // (`cursor` walks the trees, two meshes each: crown, then trunk)
        struct Cell { int ring = 0; int from = 0; bool busy = false; size_t removeAt = 0; uint32_t cursor = 0; int season = 1; AZStd::vector<Handle> handles; };
        bool Wanted(uint32_t tree, bool foliage, int ring) const;
    public:
        //! no trees within r m of (x, y): a building, a yard (Dec 4: the industries' sites are cleared, as real ones are)
        void AddClearing(float x, float y, float r) { m_clearings.push_back(AZ::Vector3(x, y, r)); ApplyClearings(); }
        //! no trees standing lower than `z` within this box (a lake's low shore, under its water)
        void AddLowClearing(float x0, float y0, float x1, float y1, float z) { m_lowClearings.push_back({x0, y0, x1, y1, z}); ApplyClearings(); }
    private:
        AZStd::vector<AZ::Vector3> m_clearings;   // x, y, radius
        struct LowClearing { float x0, y0, x1, y1, z; };
        AZStd::vector<LowClearing> m_lowClearings;
        AZStd::vector<bool> m_felled;             // trees inside a clearing
        AZStd::vector<int> m_dirty;               // drawn cells a clearing changed: dropped, then drawn again without the felled trees
        void ApplyClearings();
        bool Step(int cell);   // true when the cell has finished changing
        AZStd::vector<int> m_busy;   // cells part-way through a change

        void UpdateFar(const AZ::Vector3& camera);
        void UpdateGrass(const AZ::Vector3& camera);
        void ShowGrass(int gx, int gy, int band);
        bool BuildGrass(int64_t key);   // carries on building a patch, a few clumps a frame; true when done
        int GrassBand(int gx, int gy, const AZ::Vector3& camera) const;
        void BuildFar(int cell);
        AZ::Data::Asset<AZ::RPI::MaterialAsset> QueueMaterial(const AZStd::string& path);
        bool MaterialsReady();   // true once every material has loaded (or failed); never blocks a frame

        AZ::Render::MeshFeatureProcessorInterface* m_meshes = nullptr;
        float m_cellSize = 64.0f, m_originX = 0.0f, m_originY = 0.0f;
        int m_cellsX = 0, m_cellsY = 0;
        AZStd::vector<uint32_t> m_offsets;
        AZStd::vector<Tree> m_trees;
        AZStd::unordered_map<int, Cell> m_cells;
        AZ::Data::Asset<AZ::RPI::ModelAsset> m_wood[Kinds][Variants], m_foliage[Kinds][Variants];
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_barkAsset[Kinds], m_leavesAsset[Kinds][Seasons];
        AZ::Data::Instance<AZ::RPI::Material> m_bark[Kinds], m_leaves[Kinds][Seasons];
        bool m_ready = false;
        int m_season = 1;
        float m_near = 120.0f, m_far = 120.0f, m_keep = 150.0f;   // m_keep: drawn trees stay this far past m_near   // m_far > m_near brings back the old thinned ring of single crowns
          // Dec 3: was 550 / 1500, then 400 / 900 (60 fps minimum: each tree streamed in costs ~1 ms)
        int m_thin = 4;
        // how soon trees step down to their simpler models (Atom's LOD quality decay, 0-1: higher is sooner) and the
        // smallest a tree may be on screen before it isn't drawn at all; ih_forest lod <decay> [cover px] tunes them
        float m_lodDecay = 0.8f, m_minCoverPx = 3.0f;
        int m_drawn = 0;
        // Dec 3: moving the camera was building ~2000 meshes a frame (4 fps); now each frame gets a budget of new
        // meshes (trees and grass) and of season changes, so nothing builds all at once
        int m_meshesPerFrame = 40, m_restylePerFrame = 30, m_treesPerFrame = 8;   // ih_forest budget <meshes> [restyles]; Dec 3: each costs ~0.2 ms of the renderer's frame
        int m_treeEvery = 8;   // the trees change every this many frames, in one batch (ih_forest budget m r t every)
        int m_hold = 0;   // ih_forest hold <0|1|mask>: 1 everything; else 2 grass + 4 far stand-ins, 8 trees only (testing)
        // Dec 3: making or freeing a mesh costs the renderer far more than moving one (a moving camera streamed the
        // forest at 7 fps; held still, 94). So nothing is freed while the game runs: a tree or a clump of grass going
        // out of reach is put by, out of sight, and the next one of its kind coming into reach takes it over.
        using MeshHandle = AZ::Render::MeshFeatureProcessorInterface::MeshHandle;
        struct Pooled { MeshHandle mesh; int season; };
        AZStd::unordered_map<uint32_t, AZStd::vector<Pooled>> m_pool;
        static uint32_t TreeKey(int kind, int variant, bool foliage) { return (1u << 24) | (uint32_t(kind) << 16) | (uint32_t(variant) << 8) | (foliage ? 1u : 0u); }
        static uint32_t GrassKey(int clump) { return (2u << 24) | uint32_t(clump); }
        static uint32_t LitterKey(int litter) { return (3u << 24) | uint32_t(litter); }
        // a mesh of this kind: one put by if there is one (cheap), else a new one (costly: counts 10 against the budget)
        MeshHandle Take(uint32_t key, const AZ::Render::MeshHandleDescriptor& desc, int& season);
        void PutBy(uint32_t key, MeshHandle&& mesh, int season);
        int m_updates = 0, m_catchUp = 0;
        AZ::Vector3 m_camStep = AZ::Vector3::CreateZero(), m_grassLead = AZ::Vector3::CreateZero();
        AZ::Vector3 m_grassAhead = AZ::Vector3(1.0f, 0.0f, 1.0f);   // the way the camera heads (x, y), how much farther the grass reaches that way (z)
        float m_grassAheadSent = 1.0f;
        AZ::RPI::MaterialPropertyIndex m_grassAheadIndex;
        int m_grassPerFrame = 130;   // the grass's share a frame while moving
        // GPU grass (Dec 3, the owner: like Trainz 22's TurfFX): 19.2 m tiles of tufts that the grass shader stands on
        // the ground itself (Tools/make_grass.py, make_grass_map.py). Near tiles (full tufts), mid, far; the game only
        // lays whole tiles round the camera, a few a frame. ih_forest gpu <0|1> switches back to the old clumps.
        static constexpr float GpuTileSize = 19.2f;
        // near, mid, far grass, and the wildflowers (laid with the near grass, Tools/make_grass.py flower_tile)
        static constexpr int GpuLods = 4, FlowerLod = 3;
        float m_grassScale = 1.0f;
        void ScaleGrassMaterials();
        float m_gpuNear = 45.0f, m_gpuMid = 95.0f, m_gpuFar = 130.0f;   // oval metres (farther ahead), see GrassBand
        bool m_gpuGrass = true, m_gpuOn = false;
        AZ::Data::Asset<AZ::RPI::ModelAsset> m_tileModel[GpuLods];
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_tileAsset[Seasons][GpuLods];
        AZ::Data::Instance<AZ::RPI::Material> m_tileMaterial[Seasons][GpuLods];
        struct GpuTile { int lod = -1; int season = -1; MeshHandle mesh; };
        AZStd::unordered_map<int64_t, GpuTile> m_tiles;
        AZStd::vector<GpuTile> m_tilePool[GpuLods];
        int m_tilesPerFrame = 10, m_tilesMade = 0;
        bool GpuGrassReady() const;
        float Oval(float x, float y, const AZ::Vector3& camera) const;
        void UpdateGpuGrass(const AZ::Vector3& camera);
        void ClearCpuGrass();
        // The living ground round the camera for the GPU grass (Dec 4): a 256 m square, half a metre a texel, of how
        // much grass is left (dug, trampled; it grows back), remade when the camera has gone 64 m or the ground changed.
        // The start of the shared ground map (snow depth and packed snow come next).
        static constexpr int LiveTexels = 512;
        static constexpr float LiveSize = 256.0f;
        AZ::Data::Instance<AZ::RPI::StreamingImage> m_liveImage;
        AZ::Vector3 m_liveCentre = AZ::Vector3(1e9f, 1e9f, 0.0f);
        bool m_liveDirty = true;
        double m_liveDay = -1.0;
        void UpdateLive(const AZ::Vector3& camera);
    public:
        //! The snow lying (metres; Weather builds it up) and how much of it lies on the track bed (the plow clears it).
        void SetSnow(float depth, float track) { m_snowDepth = depth; m_snowTrack = track; }
        //! how wet the trees and rocks are from rain (0-1)
        void SetWet(float wet) { m_wet = wet; }
        //! the freezing level, m: above it trees and rocks hold snow
        void SetSnowLine(float metres) { m_snowLine = metres; }
        //! the weather's wind for everything that sways: against a fresh breeze (1), and the way it blows
        void SetWind(float strength, const AZ::Vector2& direction) { m_windStrength = strength; m_windDirection = direction; }
    private:
        // the snow layer: 19.2 m tiles of fine grid the wind type's snow branch stands on the ground and lifts by the
        // depth, laid round the camera out to its reach (an oval, farther ahead), only while snow lies
        AZ::Data::Asset<AZ::RPI::ModelAsset> m_snowModel;
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_snowAsset;
        AZ::Data::Instance<AZ::RPI::Material> m_snowMaterial;
        AZStd::unordered_map<int64_t, MeshHandle> m_snowTiles;
        AZStd::vector<MeshHandle> m_snowPool;
        AZ::Vector4 m_trainLine = AZ::Vector4::CreateZero(), m_trainLineSent = AZ::Vector4::CreateZero();
        float m_trainSpeed = 0.0f, m_trainSpeedSent = -1.0f;
        float m_windStrength = 1.0f, m_windStrengthSent = 1.0f; AZ::Vector2 m_windDirection = AZ::Vector2(0.8f, 0.6f);
        float m_snowLine = 100000.0f, m_snowLineSent = 100000.0f, m_wet = 0.0f, m_wetSent = 0.0f, m_coverSent = 0.0f, m_snowDepth = 0.0f, m_snowTrack = 1.0f, m_snowSent = -1.0f, m_snowTrackSent = -1.0f, m_snowReach = 130.0f;
        void UpdateSnow(const AZ::Vector3& camera);
    public:
        //! Standing water (Weather::Flood, Weather::Lake): metres of run-off in the smallest gullies, and the lake's level
        //! against its usual shore.
        //! Graphics settings (Dec 4): how far the GPU grass reaches (x its usual 160 m oval), trees in full detail (m),
        //! the impostor forest (m), the flood water and snow layers (m)
        void SetDistances(float grassScale, float treesNear, float forestFar, float waterReach);
        bool GrassReady() const { return GpuGrassReady(); }   // (the GPU grass materials are in: settings can be applied)
        //! the train for the grass to blow aside (its head and tail on the ground, m/s)
        //! what it did since last asked (ih_spikes: what was going on in a slow frame)
        AZStd::string FrameEvents();
        void SetTrain(const AZ::Vector4& line, float speed) { m_trainLine = line; m_trainSpeed = speed; }
        void SetWater(float flood, float river, float lake, float baseflow, float ice = 0.0f) { m_flood = flood; m_floodRiver = river; m_lakeRise = lake; m_baseflow = baseflow; m_waterIce = ice; }
    private:
        // the flood water: 76.8 m tiles of grid the wind type's flood branch raises to the water's level where the
        // ground is lower (Tools/make_flood_map.py), laid out to 350 m while there's run-off or the lake is up
        static constexpr float FloodTile = 76.8f;
        AZ::Data::Asset<AZ::RPI::ModelAsset> m_floodModel;
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_floodAsset;
        AZ::Data::Instance<AZ::RPI::Material> m_floodMaterial;
        AZStd::unordered_map<int64_t, MeshHandle> m_floodTiles;
        AZStd::vector<MeshHandle> m_floodPool;
        float m_waterIce = 0.0f, m_iceSent = -1.0f;
        float m_baseflow = 0.6f, m_baseflowSent = -1.0f, m_flood = 0.0f, m_floodRiver = 0.0f, m_riverSent = -1.0f, m_lakeRise = 0.0f, m_floodSent = -1.0f, m_lakeSent = -1e9f, m_floodReach = 350.0f;
        // the ponds: each hollow's water level, sent to the flood water as a small float texture (texel = hollow number)
        Sim::Ponds m_ponds;
        AZ::Data::Instance<AZ::RPI::StreamingImage> m_pondImage;
        AZ::u32 m_pondVersionSent = ~0u;
        double m_pondSentAt = -1e9, m_pondClock = 0.0, m_pondDue = 0.0;
        void UpdatePondImage();
        struct LineWater { float x, y, drainZ, gain, lakeSide; int basin; };
        AZStd::vector<LineWater> m_lineWater;
        AZStd::unordered_map<int64_t, AZStd::vector<int>> m_lineWaterCells;   // 16 m squares to the samples in them
        void UpdateFlood(const AZ::Vector3& camera);
        AZ::Vector3 m_lastCamera = AZ::Vector3::CreateZero(), m_grassCameraAt = AZ::Vector3::CreateZero();
        float m_feedCamera = 25.0f, m_feedTrain = 12.0f;  // m moved before the grass materials are told (ih_forest feed)
        AZ::Vector3 m_grassAheadDirSent = AZ::Vector3::CreateZero();
        AZ::RPI::MaterialPropertyIndex m_grassCameraIndex;   // the first fill round the camera, at load, isn't held to the budget
        int m_made = 0, m_reused = 0;   // meshes made and taken over since the last ih_forest stats
        int m_madeSeen = 0, m_reusedSeen = 0, m_impSeen = 0, m_midSeen = 0, m_frameFlags = 0;   // for FrameEvents
        // Memory (the owner, Dec 3: "use up to 16 GB of ram out of my 32"): spare frames make tree meshes ahead of
        // time and put them by, so a tree coming into reach is taken over (cheap) instead of made (costly). The
        // game's memory is read every second; near the cap nothing more is made, and over it the oldest put-by
        // meshes are freed a few a frame and drawn trees aren't kept past the edge. ih_forest mem [cap GB] [per kind]
        float m_memCapGB = 16.0f, m_rssGB = 0.0f, m_keepWas = 150.0f;
        int m_prewarmPerKey = 60, m_prewarmNext = 0, m_prewarmMade = 0;
        bool m_overCap = false;
        void Memory();
        void Prewarm();

        // The middle distance (Dec 3): past the real trees, each 64 m cell's trees are merged into ONE mesh at their
        // simplest level of detail (one mesh brought in per cell, not one per tree: a tree costs the renderer ~1 ms
        // to bring in, so trees one by one can't stream past a train at 60 fps). Every tree to m_midAll, one in
        // m_midThin (crowns only) to m_midFar; the flat stand-ins beyond.
        struct LowMesh { AZStd::vector<float> pos, nrm, tan, bit, uv; AZStd::vector<uint32_t> idx; bool tried = false; bool ok = false; };
        LowMesh m_low[Kinds][Variants][2];   // [kind][variant][0 wood, 1 foliage]: the lowest level of detail, read once
        const LowMesh& Low(int kind, int variant, bool foliage);
        struct MidCell { int level = 0; bool built = false; MeshHandle mesh; };
        AZStd::unordered_map<int, MidCell> m_mid;
        float m_midAll = 0.0f, m_midFar = 0.0f;   // off by default (Dec 3: too heavy to draw); impostors instead
        int m_midThin = 3, m_midPerFrame = 2;
        void UpdateMid(const AZ::Vector3& camera);
        void BuildMid(int cell, int level);
        int m_midMade = 0;
        // One live leaf material per kind (the near trees) and one still one (the merged cells: no wind, their
        // vertices are in world space): a season change copies that season's leaves into them, nothing per tree
        AZ::Data::Instance<AZ::RPI::Material> m_liveLeaves[Kinds], m_midLeaves[Kinds], m_midBark[Kinds];
        void ApplySeason();

        // Impostors (Dec 3, Tools/make_tree_impostors.py): past the real trees, each tree is 4 crossed cards showing
        // photos of its kind from 8 sides, with normal maps so the game's sun lights them. Merged into one mesh per
        // block of 4 x 4 cells (~840 ft), each block leaving out the cells whose real trees are drawn.
    public:
        bool LoadImpostors(const char* path);
    private:
        static constexpr int ImpKinds = 11, ImpBlock = 4;
        float m_impSize[ImpKinds][2] = {};   // card height, width (m)
        int m_impCols = 8, m_impRows = 6, m_impViews = 4;
        bool m_impLoaded = false;
        float m_impFar = 3000.0f;            // m: impostors to here, the flat stand-ins beyond
        int m_impPerFrame = 2;
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_impAsset[Seasons];
        AZ::Data::Instance<AZ::RPI::Material> m_impSeason[Seasons], m_impLive;
        struct ImpBlock_ { bool built = false; uint32_t skip = 0; MeshHandle mesh; };
        AZStd::unordered_map<int, ImpBlock_> m_imp;   // by block index
        void UpdateImpostors(const AZ::Vector3& camera);
        void BuildImpostors(int block, uint32_t skip);
        uint32_t NearMask(int block) const;   // the block's cells whose real trees are all drawn (bit per cell)
        int m_impMade = 0;
        int m_budget = 0;
        bool m_restyle = false;
        void Restyle();

        struct FarCell { bool built = false; bool shown = false; int season = 1; AZ::Render::MeshFeatureProcessorInterface::MeshHandle mesh; };
        float m_farCellSize = 512.0f, m_farOriginX = 0.0f, m_farOriginY = 0.0f;
        int m_farCellsX = 0, m_farCellsY = 0;
        float m_farSize[Kinds][2] = {};          // each kind's picture: width, height (m)
        AZStd::vector<uint32_t> m_farOffsets;
        AZStd::vector<Tree> m_farTrees;
        AZStd::unordered_map<int, FarCell> m_farCells;
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_farAsset[Seasons];
        AZ::Data::Instance<AZ::RPI::Material> m_farMaterial[Seasons];
        static constexpr int GrassClumps = 3;
        // full grass to GrassFull, then fewer but wider clumps (each standing for several) out to GrassReach.
        // Dec 3: was full to 40 m, thinning to 150 m, a clump every 0.6 m: at train speed that rebuilt ~28,000 clumps
        // a second (each costs the renderer ~0.1 ms). Now one even meadow to 60 m, a clump every 0.85 m (wider), built
        // once as it comes into reach; the ground's own grass picture carries on beyond.
        static constexpr float GrassCell = 8.0f, GrassReach = 55.0f, GrassFull = 45.0f, GrassSpacing = 1.2f, GrassWiden = 1.75f;   // Dec 3: half the clumps, each bigger, so a train at speed outruns it less
        int m_grassN = 0;
        float m_grassOriginX = 0.0f, m_grassOriginY = 0.0f, m_grassMapCell = 8.0f;
        AZStd::vector<uint8_t> m_grassMap;
        AZStd::vector<uint8_t> m_soilMap;   // make_grass.py: 0 topsoil, 1 forest humus, 2 gravel (empty: all topsoil)
        int SoilAt(float x, float y) const;
        AZ::Data::Asset<AZ::RPI::ModelAsset> m_grassModels[GrassClumps];
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_grassAsset[Seasons];
        AZ::Data::Instance<AZ::RPI::Material> m_grassMaterial[Seasons];
        struct GrassPatch { int band = 0; double day = 0; int season = 1; int cursor = 0; bool busy = false; AZStd::vector<AZ::Render::MeshFeatureProcessorInterface::MeshHandle> handles; AZStd::vector<uint32_t> keys; };
        AZStd::vector<int64_t> m_grassBusy;   // patches part-way built
        struct Queued { uint32_t key; AZ::Render::MeshFeatureProcessorInterface::MeshHandle mesh; int season; };
        AZStd::vector<Queued> m_putQueue;     // grass to put by, a few a frame (it stands where it is till then)
        Sim::Cover m_cover;
        // Small things on the ground round the camera (Tools/make_litter.py): wildflowers, pebbles, cones and twigs
        static constexpr int LitterModels = 8;   // Flower0-2, Pebbles0-2, Debris0-1
        AZ::Data::Asset<AZ::RPI::ModelAsset> m_litterModels[LitterModels];
        AZ::Data::Asset<AZ::RPI::MaterialAsset> m_litterAsset[3];   // flowers, rock, wood
        AZ::Data::Instance<AZ::RPI::Material> m_litterMaterial[3];
        struct BareSpot { AZ::Render::DecalFeatureProcessorInterface::DecalHandle handle; float x, y; };
        AZStd::vector<BareSpot> m_bare;
        AZ::Render::DecalFeatureProcessorInterface* m_decals = nullptr;
        AZ::Data::AssetId m_bareMaterial[3];   // a bare-ground decal per soil
        void AddBare(float x, float y, float radius);
        void UpdateBare();
        AZStd::unordered_map<int64_t, GrassPatch> m_grassCells;
        AZStd::unordered_map<int64_t, float> m_lineDistance;   // 2 m cells near the track: distance to its centre
        float m_farStart = 2900.0f, m_farEnd = 9000.0f;   // Dec 3: was from 1250 m   // stand-ins from here (nearest edge of a cell) out to here
    };
}
