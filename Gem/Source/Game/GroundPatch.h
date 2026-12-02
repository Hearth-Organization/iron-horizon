#pragma once
// A test patch of the real ground (plan item 10) beside the line: a block of Sim::Ground you can pour onto, dig,
// wet and press from the console, drawn as its surface (rebuilt whenever the ground moves) and settling a few passes
// each frame so you watch it slide and slump. A first look before the GPU material simulation and proper materials;
// the drawing is plain shaded colour for now.
#include "../Sim/Ground.h"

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
        GroundPatch(const AZ::Vector3& corner, int nx, int ny, int nz, double cell);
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
        void Changed() { m_dirty = true; m_resting = false; }
        bool Resting() const { return m_resting; }

        // Console: ih_pour <material> <m3> [x y in m from the corner], ih_dig [x y] [radius], ih_wet <0..1>,
        // ih_press <kPa> [x y half-size]. Returns a line saying what happened.
        AZStd::string Command(const AZStd::string& name, const AZStd::vector<AZStd::string>& args);

        // one mesh each: rock (and bedrock), gravel, dirt, sand, mud, snow, packed snow, slush, wet dirt, wet sand
        static constexpr int Kinds = 10;

    private:
        struct MeshData
        {
            AZStd::vector<float> positions, normals, tangents, bitangents, uvs;
            AZStd::vector<uint32_t> indices;
        };
        void Rebuild();
        void Upload(int kind, const MeshData& mesh);

        AZ::Vector3 m_corner;
        Sim::Ground m_ground;
        bool m_dirty = true;
        bool m_resting = false;
        float m_sinceBuild = 1.0f;
        AZ::EntityId m_entities[Kinds];
        int m_builds = 0;
    };
}
