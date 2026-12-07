#pragma once
// A test patch of the real ground (plan item 10) beside the line: a block of Sim::Ground you can pour onto, dig,
// wet and press from the console, drawn as its surface (rebuilt whenever the ground moves) and settling a few passes
// each frame so you watch it slide and slump. A first look before the GPU material simulation and proper materials;
// the drawing is plain shaded colour for now.
#include "../Sim/Ground.h"

#include <AzCore/Asset/AssetCommon.h>
#include <AzCore/Component/EntityId.h>
#include <AzCore/Math/Vector2.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/string/string.h>

namespace IronHorizon
{
    class GroundPatch
    {
    public:
        // corner: the block's lowest south-west corner in the world
        // (mountain: a slice of mountain ground to start; false: empty, for a yard's pile poured on the ground)
        GroundPatch(const AZ::Vector3& corner, int nx, int ny, int nz, double cell, bool mountain = true);
        ~GroundPatch();
        GroundPatch(const GroundPatch&) = delete;
        GroundPatch& operator=(const GroundPatch&) = delete;

        Sim::Ground& Ground() { return m_ground; }
        AZ::Vector3 Centre() const;
        AZ::Vector3 Corner() const { return m_corner; }
        double Size() const { return m_ground.NX() * m_ground.CellSize(); }

        // A few passes of falling and sliding (call each frame); marks the surface to be rebuilt when anything moved.
        void Step(int passes);
        // Rebuilds the meshes when the ground has moved (no more than a few times a second while it's moving).
        void Update(float dt);
        static int Uploads();   // meshes uploaded so far, all patches (ih_spikes)
        static void SetCamera(const AZ::Vector3& camera);   // where the eye is (far patches redraw less often)
        void Changed() { m_dirty = true; m_resting = false; }
        //! The weather on the patch (Dec 4): rain falls on it (m/s), runs over it, soaks in and carries the ground
        //! away (Sim::Ground's water and erosion), a few steps a second
        void Weather(float rain, float dt);
        bool Resting() const { return m_resting; }
        // Where the block sits (Dec 7: a car's load rides with the car): its corner's world transform, turned with it.
        // Unset, the block sits square at its corner.
        void Place(const AZ::Transform& tm);
        // how often a new mesh at most while it moves (s; a car filling under a chute wants it smooth)
        void SetRebuildEvery(float seconds) { m_rebuildEvery = seconds; }

        // Console: ih_pour <material> <m3> [x y in m from the corner], ih_dig [x y] [radius], ih_wet <0..1>,
        // ih_press <kPa> [x y half-size], ih_stream <gallons a second> [x y]. Returns a line saying what happened.
        AZStd::string Command(const AZStd::string& name, const AZStd::vector<AZStd::string>& args);

        // one mesh each: rock (and bedrock), gravel, dirt, sand, mud, snow, packed snow, slush, wet dirt, wet sand,
        // and the water standing or running on it
        // (and coal and ore, the yards' piles)
        static constexpr int Kinds = 13;

        // a mesh as it's uploaded (the dust's puffs use it too)
        struct MeshData
        {
            AZStd::vector<float> positions, normals, tangents, bitangents, uvs;
            AZStd::vector<uint32_t> indices;
        };

    private:
        void Rebuild();
        void Upload(int kind, const MeshData& mesh);

        AZ::Vector3 m_corner;
        Sim::Ground m_ground;
        bool m_dirty = true;
        bool m_resting = false;
        float m_sinceBuild = 1.0f;
        float m_rebuildEvery = 0.25f;
        bool m_placed = false;
        AZ::Transform m_place = AZ::Transform::CreateIdentity();
        AZ::EntityId m_entities[Kinds];
        AZ::EntityId m_back[Kinds];             // the next mesh, shown once loaded
        AZ::Data::AssetId m_pending[Kinds];
        uint64_t m_sentHash[Kinds] = {};
        int m_builds = 0;
        float m_flowDue = 0.0f, m_sinceWaterBuild = 0.0f;
        double m_spring = 0.0;   // m^3/s of stream running onto the patch (ih_stream)
        int m_springI = 0, m_springJ = 0;
    };
}
