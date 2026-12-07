#include "Sound.h"

#include <AzCore/Asset/AssetManager.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Math/MathUtils.h>
#include <AzFramework/Components/TransformComponent.h>
#include <AzFramework/Entity/GameEntityContextBus.h>
#include <MiniAudio/MiniAudioConstants.h>
#include <MiniAudio/MiniAudioPlaybackBus.h>
#include <MiniAudio/SoundAsset.h>

#include <cmath>

namespace IronHorizon
{
    namespace
    {
        // The MiniAudio builder's product for a sound: tried as it names it in either form
        AZ::Data::AssetId FindSound(const AZStd::string& file)
        {
            const AZStd::string stem = file.substr(0, file.find_last_of('.'));
            for (const AZStd::string& path : {AZStd::string::format("assets/sounds/%s.miniaudio", file.c_str()),
                                              AZStd::string::format("assets/sounds/%s.miniaudio", stem.c_str()),
                                              AZStd::string::format("sounds/%s.miniaudio", file.c_str()),
                                              AZStd::string::format("sounds/%s.miniaudio", stem.c_str())})
            {
                AZ::Data::AssetId id;
                AZ::Data::AssetCatalogRequestBus::BroadcastResult(id, &AZ::Data::AssetCatalogRequests::GetAssetIdByPath, path.c_str(),
                    AZ::Data::s_invalidAssetType, false);
                if (id.IsValid())
                {
                    return id;
                }
            }
            return {};
        }

        // how loud the engine is from the camera: full within ~15 m, falling off like sound in the open beyond
        float Falloff(float distance, float reach)
        {
            return 1.0f / (1.0f + AZ::GetMax(0.0f, distance - 15.0f) / reach);
        }
    }

    Sound::~Sound()
    {
        Stop();
    }

    int Sound::Add(const char* file, bool loop)
    {
        Voice v;
        v.file = file;
        v.loop = loop;
        AzFramework::GameEntityContextRequestBus::BroadcastResult(v.entity, &AzFramework::GameEntityContextRequestBus::Events::CreateGameEntity,
            (AZStd::string("Sound ") + file).c_str());
        if (v.entity)
        {
            if (v.entity->GetState() == AZ::Entity::State::Constructed) v.entity->Init();
            if (v.entity->GetState() == AZ::Entity::State::Active) v.entity->Deactivate();
            v.entity->CreateComponent<AzFramework::TransformComponent>();
            v.entity->CreateComponent(AZ::Uuid(MiniAudio::MiniAudioPlaybackComponentTypeId));
            v.entity->Activate();
        }
        const AZ::Data::AssetId id = FindSound(file);
        if (id.IsValid())
        {
            v.asset = AZ::Data::AssetManager::Instance().GetAsset(id, azrtti_typeid<MiniAudio::SoundAsset>(), AZ::Data::AssetLoadBehavior::QueueLoad);
        }
        else
        {
            AZ_Warning("IronHorizon", false, "sound: %s not built yet (Tools/make_sounds.py, then the Asset Processor)", file);
        }
        m_voices.push_back(AZStd::move(v));
        return int(m_voices.size()) - 1;
    }

    void Sound::Start()
    {
        if (Running())
        {
            return;
        }
        m_chuff = Add("chuff1.wav", false);
        for (int i = 1; i < Chuffs; ++i)
        {
            Add(AZStd::string::format("chuff%d.wav", i % 4 + 1).c_str(), false);
        }
        m_joint = Add("joint.wav", false);
        for (int i = 1; i < Joints; ++i)
        {
            Add("joint.wav", false);
        }
        m_whistle = Add("whistle.wav", true);
        m_horn = Add("horn.wav", true);
        m_idle = Add("diesel_idle.wav", true);
        m_run = Add("diesel_run.wav", true);
        m_rail = Add("rail.wav", true);
        m_bell = Add("bell.wav", true);
        m_hiss = Add("hiss.wav", true);
        m_brakes = Add("brakes.wav", true);
        m_country = Add("country.wav", true);
        m_rainLight = Add("rain_light.wav", true);
        m_rainHeavy = Add("rain_heavy.wav", true);
        m_windStrong = Add("wind_strong.wav", true);
        m_thunder = int(m_voices.size());
        Add("thunder1.wav", false);
        Add("thunder2.wav", false);
        Add("thunder3.wav", false);
        int found = 0;
        for (const Voice& v : m_voices) found += v.asset.GetId().IsValid() ? 1 : 0;
        AZ_Printf("IronHorizon", "sound: %d of %zu voices have their sound", found, m_voices.size());
    }

    void Sound::Stop()
    {
        for (Voice& v : m_voices)
        {
            if (v.entity)
            {
                MiniAudio::MiniAudioPlaybackRequestBus::Event(v.entity->GetId(), &MiniAudio::MiniAudioPlaybackRequests::Stop);
                AzFramework::GameEntityContextRequestBus::Broadcast(&AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity,
                    v.entity->GetId());
            }
        }
        m_voices.clear();
    }

    bool Sound::Ready(Voice& v)
    {
        if (!v.entity || !v.asset.GetId().IsValid())
        {
            return false;
        }
        if (!v.set)
        {
            if (!v.asset.IsReady())
            {
                return false;
            }
            const AZ::EntityId id = v.entity->GetId();
            MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::SetSoundAsset,
                AZ::Data::Asset<MiniAudio::SoundAsset>(v.asset));
            MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::SetLooping, v.loop);
            v.set = true;
        }
        return true;
    }

    void Sound::Loop(int index, float volume)
    {
        if (index < 0 || index >= int(m_voices.size()))
        {
            return;
        }
        Voice& v = m_voices[index];
        if (!Ready(v))
        {
            return;
        }
        const AZ::EntityId id = v.entity->GetId();
        volume = AZ::GetClamp(volume * m_master, 0.0f, 1.0f);
        if (volume < 0.003f)
        {
            if (v.playing)
            {
                MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::Stop);
                v.playing = false;
            }
            return;
        }
        if (std::fabs(volume - v.volume) > 0.004f)
        {
            MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::SetVolumePercentage, volume * 100.0f);
            v.volume = volume;
        }
        if (!v.playing)
        {
            MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::Play);
            v.playing = true;
        }
    }

    void Sound::Shot(int first, int count, float volume)
    {
        int& next = first == m_chuff ? m_nextChuff : (first == m_thunder ? m_nextThunder : m_nextJoint);
        const int index = first + next;
        next = (next + 1) % count;
        if (index < 0 || index >= int(m_voices.size()))
        {
            return;
        }
        Voice& v = m_voices[index];
        volume = AZ::GetClamp(volume * m_master, 0.0f, 1.0f);
        if (volume < 0.003f || !Ready(v))
        {
            return;
        }
        const AZ::EntityId id = v.entity->GetId();
        MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::SetVolumePercentage, volume * 100.0f);
        MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::Stop);
        MiniAudio::MiniAudioPlaybackRequestBus::Event(id, &MiniAudio::MiniAudioPlaybackRequests::Play);
    }

    void Sound::Thunder(float loudness)
    {
        if (!Running() || m_thunder < 0) return;
        Shot(m_thunder, 3, AZ::GetClamp(loudness, 0.05f, 1.0f));
    }

    void Sound::Update(float dt, const State& s)
    {
        if (!Running())
        {
            return;
        }
        const double speed = std::fabs(s.speed);
        const float near = Falloff(s.distance, 60.0f);          // the engine's own sounds
        const float far = Falloff(s.distance, 250.0f);          // the whistle and horn carry
        const float cab = s.inCab ? 0.75f : 1.0f;               // inside, the stack is behind the boiler

        // the country: always there, a little lower as the train gets loud near you
        Loop(m_country, 0.55f - 0.2f * near * AZ::GetMin(1.0f, float(speed / 20.0)));
        // the weather: rain on everything (the light hiss fading into the heavy roar), a strong wind roaring in the trees
        Loop(m_rainLight, AZ::GetClamp(s.rain * 2.2f, 0.0f, 1.0f) * (1.0f - AZ::GetClamp((s.rain - 0.5f) * 2.0f, 0.0f, 1.0f)) * 0.6f);
        Loop(m_rainHeavy, AZ::GetClamp((s.rain - 0.35f) * 1.5f, 0.0f, 1.0f) * 0.8f);
        Loop(m_windStrong, AZ::GetClamp((s.wind - 6.0f) / 12.0f, 0.0f, 1.0f) * 0.7f);

        // steam: a beat at every quarter turn of the drivers, for each engine; the beat drifts between the two
        if (s.steam)
        {
            const double turns = (s.travelled - (m_jointAt < 0 ? s.travelled : m_jointAt)) / (3.14159265 * s.driver);
            for (int e = 0; e < AZ::GetMin(2, s.engines); ++e)
            {
                const double before = m_beat[e];
                m_beat[e] += turns * 4.0 * (e == 0 ? 1.0 : 1.0031);
                if (std::floor(m_beat[e]) != std::floor(before) && speed > 0.15)
                {
                    // hard working: loud sharp beats; drifting with the regulator shut: soft ones
                    const float effort = float(0.18 + 0.82 * AZ::GetClamp(s.work, 0.0, 1.0));
                    // fast running blurs the beats together: each a bit quieter
                    const float blur = 1.0f / (1.0f + float(speed) / 25.0f);
                    Shot(m_chuff, Chuffs, effort * (0.55f + 0.45f * blur) * near * cab);
                    ++m_beats;
                }
            }
            Loop(m_hiss, (0.35f - 0.25f * AZ::GetMin(1.0f, float(speed / 6.0))) * near);
            Loop(m_whistle, s.whistle ? 0.95f * far : 0.0f);
            Loop(m_horn, 0.0f);
            Loop(m_idle, 0.0f);
            Loop(m_run, 0.0f);
        }
        else
        {
            const float work = float(AZ::GetClamp(s.work, 0.0, 1.0));
            Loop(m_idle, (0.55f * (1.0f - work) + 0.1f) * near * cab);
            Loop(m_run, 0.75f * work * near * cab);
            Loop(m_horn, s.whistle ? 0.95f * far : 0.0f);
            Loop(m_whistle, 0.0f);
            Loop(m_hiss, 0.0f);
        }

        // wheels on rail: louder with speed; over a joint every 39 ft (front and back trucks of the engine)
        const float rolling = AZ::GetMin(1.0f, float(speed / 25.0));
        Loop(m_rail, (0.08f + 0.6f * rolling) * AZ::GetMin(1.0f, float(speed / 1.5)) * Falloff(s.distance, 90.0f) * (s.inCab ? 0.6f : 1.0f));
        if (m_jointAt >= 0)
        {
            constexpr double Rail = 11.887;   // 39 ft
            const double before = m_joints;
            m_joints += (s.travelled - m_jointAt) / Rail;
            if (std::floor(m_joints) != std::floor(before) && speed > 0.5)
            {
                Shot(m_joint, Joints, (0.25f + 0.45f * rolling) * near * (s.inCab ? 0.7f : 1.0f));
            }
        }
        m_jointAt = s.travelled;

        Loop(m_bell, s.bell ? 0.5f * Falloff(s.distance, 120.0f) : 0.0f);
        // the shoes squeal as a braking train comes down through the last few mph
        const float squeal = float(AZ::GetClamp(s.braking, 0.0, 1.0)) * (speed > 0.3 && speed < 9.0 ? float(1.0 - speed / 9.0) : 0.0f);
        Loop(m_brakes, squeal * 0.6f * Falloff(s.distance, 80.0f));
        (void)dt;
    }
}
