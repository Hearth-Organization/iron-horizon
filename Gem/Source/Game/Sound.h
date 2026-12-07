// The train's sound (Dec 3, 2026): steam chuffs at every beat of the drivers, the whistle or horn, the diesel's
// engine, wheels on rail and over the joints, the bell, brakes squealing, and the country round about. The sounds are
// made by Tools/make_sounds.py (Assets/Sounds) and played through the MiniAudio gem, each on an entity of its own.
// The engine's sounds aren't placed in 3D: how loud each is comes from how far the camera is from the engine (and
// whether it's in the cab), worked out here every frame.
#pragma once

#include <AzCore/Component/EntityId.h>
#include <AzCore/Asset/AssetCommon.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/string/string.h>

namespace AZ { class Entity; }

namespace IronHorizon
{
    class Sound
    {
    public:
        struct State
        {
            double speed = 0;          // m/s along the line
            double travelled = 0;      // m the engine has gone (for the beats and the rail joints)
            bool steam = false;
            double work = 0;           // 0..1: regulator (steam) or throttle notch / 8 (diesel)
            bool whistle = false;      // whistle or horn held
            bool bell = false;
            double braking = 0;        // 0..1
            double driver = 1.727;     // a steam engine's driving wheel, m across (the Big Boy's 68 in)
            int engines = 1;           // sets of cylinders (a 4-8-8-4 has two)
            float distance = 0;        // the camera from the engine, m
            bool inCab = false;
            float rain = 0;            // 0..1 falling
            float wind = 0;            // m/s
        };
        //! a clap of thunder (0..1 loud)
        void Thunder(float loudness);

        ~Sound();
        void Start();
        void Stop();
        void Update(float dt, const State& state);
        void SetVolume(float volume) { m_master = volume; }   // ih_sound <0..1>
        bool Running() const { return !m_voices.empty(); }
        //! the steam engine's exhaust beats since the last call (the smoke puffs go with them), and how hard the last was
        int TakeBeats() { const int b = m_beats; m_beats = 0; return b; }

    private:
        struct Voice
        {
            AZ::Entity* entity = nullptr;
            AZStd::string file;
            AZ::Data::Asset<AZ::Data::AssetData> asset;
            bool loop = false, set = false, playing = false;
            float volume = -1;
        };
        int Add(const char* file, bool loop);
        bool Ready(Voice& v);
        void Loop(int voice, float volume);        // a loop at this volume (0 stops it)
        void Shot(int first, int count, float volume);   // one of these one-shots, the next in turn

        AZStd::vector<Voice> m_voices;
        int m_chuff = -1, m_whistle = -1, m_horn = -1, m_idle = -1, m_run = -1, m_rail = -1, m_joint = -1, m_bell = -1,
            m_hiss = -1, m_brakes = -1, m_country = -1, m_rainLight = -1, m_rainHeavy = -1, m_windStrong = -1, m_thunder = -1;
        int m_nextThunder = 0;
        static constexpr int Chuffs = 8, Joints = 4;   // one-shots overlap: a few voices of each, taken in turn
        int m_nextChuff = 0, m_nextJoint = 0;
        int m_beats = 0;
        double m_beat[2] = {0, 0.37};              // each engine's beat, in quarter turns of the drivers
        double m_joints = 0;                        // rail joints passed by the engine's trucks
        double m_jointAt = -1;
        float m_master = 1.0f;
    };
}
