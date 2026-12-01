#include "GameBridge.h"

#include "FrameCaptureBus.h"
#include <AzCore/Console/IConsole.h>
#include <AzCore/IO/Path/Path.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/JSON/document.h>
#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/JSON/writer.h>
#include <AzCore/Settings/SettingsRegistry.h>
#include <AzCore/Settings/SettingsRegistryMergeUtils.h>
#include <AzCore/std/sort.h>

#include <cstdio>
#include <random>

namespace IronHorizon
{
    namespace BridgeFiles
    {
        bool WriteText(const AZStd::string& path, const AZStd::string& text)
        {
            const AZStd::string tmp = path + ".tmp";
            FILE* f = std::fopen(tmp.c_str(), "wb");
            if (!f)
            {
                return false;
            }
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
            return std::rename(tmp.c_str(), path.c_str()) == 0;
        }

        AZStd::string ReadText(const AZStd::string& path)
        {
            AZStd::string text;
            FILE* f = std::fopen(path.c_str(), "rb");
            if (!f)
            {
                return text;
            }
            char buffer[4096];
            size_t n;
            while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0)
            {
                text.append(buffer, n);
            }
            std::fclose(f);
            return text;
        }

        AZStd::string Escape(const AZStd::string& value)
        {
            rapidjson::StringBuffer buffer;
            rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
            writer.String(value.c_str(), static_cast<rapidjson::SizeType>(value.size()));
            return buffer.GetString();
        }

        bool Capture(const AZStd::string& path, AZStd::string* error = nullptr)
        {
            AZ::Render::FrameCaptureOutcome outcome;
            AZ::Render::FrameCaptureRequestBus::BroadcastResult(outcome, &AZ::Render::FrameCaptureRequestBus::Events::CaptureScreenshot, path);
            if (!outcome.IsSuccess() && error)
            {
                *error = outcome.GetError().m_errorMessage;
            }
            return outcome.IsSuccess();
        }
    } // namespace BridgeFiles

    void GameBridge::Start()
    {
#if !defined(AZ_RELEASE_BUILD)
        AZ::IO::FixedMaxPath project;
        if (auto* registry = AZ::SettingsRegistry::Get())
        {
            registry->Get(project.Native(), AZ::SettingsRegistryMergeUtils::FilePathKey_ProjectPath);
        }
        if (project.empty())
        {
            return;
        }
        m_folder = AZStd::string(project.c_str()) + "/user/ClaudeBridge";
        AZ::IO::SystemFile::CreateDir((m_folder + "/game_inbox").c_str());
        AZ::IO::SystemFile::CreateDir((m_folder + "/game_outbox").c_str());
        std::random_device random;
        m_token = AZStd::string::format("%08x%08x%08x", random(), random(), random());
        BridgeFiles::WriteText(m_folder + "/game_session.json", AZStd::string::format("{\"token\": \"%s\"}\n", m_token.c_str()));
#endif
    }

    void GameBridge::Record(float deltaTime)
    {
        Recording& r = m_recording;
        auto* console = AZ::Interface<AZ::IConsole>::Get();
        if (r.m_frame > 0)
        {
            r.m_time += deltaTime;
        }
        r.m_times.push_back(r.m_time);
        for (const auto& step : r.m_script)
        {
            if (step.first == r.m_frame && console)
            {
                console->PerformCommand(step.second.c_str());
            }
        }
        if (!BridgeFiles::Capture(AZStd::string::format("%s/f%05d.png", r.m_dir.c_str(), r.m_frame)))
        {
            ++r.m_failed;
        }
        if (++r.m_frame >= r.m_frames)
        {
            AZStd::string times;
            for (float t : r.m_times)
            {
                times += AZStd::string::format("%.5f\n", t);
            }
            BridgeFiles::WriteText(r.m_dir + "/times.txt", times);
            BridgeFiles::WriteText(m_folder + "/game_outbox/" + r.m_id + ".json",
                AZStd::string::format("{\"ok\": true, \"frames\": %d, \"failed\": %d, \"dir\": %s}\n", r.m_frames, r.m_failed,
                    BridgeFiles::Escape(r.m_dir).c_str()));
            r = Recording();
        }
    }

    void GameBridge::Tick(float deltaTime)
    {
        if (m_folder.empty())
        {
            return;
        }
        if (m_recording.m_frames > 0)
        {
            Record(deltaTime);
        }
        m_wait -= deltaTime;
        if (m_wait > 0.0f)
        {
            return;
        }
        m_wait = 0.25f;
        AZStd::vector<AZStd::string> files;
        AZ::IO::SystemFile::FindFiles((m_folder + "/game_inbox/*.json").c_str(), [&files](const char* name, bool isFile)
        {
            if (isFile)
            {
                files.push_back(name);
            }
            return true;
        });
        AZStd::sort(files.begin(), files.end());
        for (const AZStd::string& name : files)
        {
            Handle(name);
        }
    }

    void GameBridge::Handle(const AZStd::string& name)
    {
        const AZStd::string path = m_folder + "/game_inbox/" + name;
        const AZStd::string text = BridgeFiles::ReadText(path);
        AZ::IO::SystemFile::Delete(path.c_str());
        const AZStd::string id = name.substr(0, name.size() - 5);
        rapidjson::Document request;
        request.Parse(text.c_str());
        auto str = [&request](const char* key) -> AZStd::string
        {
            return request.IsObject() && request.HasMember(key) && request[key].IsString() ? AZStd::string(request[key].GetString()) : AZStd::string();
        };
        AZStd::string answer;
        if (!request.IsObject() || str("token") != m_token)
        {
            answer = "{\"ok\": false, \"error\": \"bad request or token\"}";
        }
        else if (str("op") == "console")
        {
            const AZStd::string command = str("command");
            bool ran = false;
            if (auto* console = AZ::Interface<AZ::IConsole>::Get())
            {
                ran = static_cast<bool>(console->PerformCommand(command.c_str()));
            }
            answer = AZStd::string::format("{\"ok\": %s, \"command\": %s}", ran ? "true" : "false", BridgeFiles::Escape(command).c_str());
        }
        else if (str("op") == "screenshot")
        {
            const AZStd::string shot = str("path");
            AZStd::string error;
            answer = BridgeFiles::Capture(shot, &error)
                ? AZStd::string::format("{\"ok\": true, \"path\": %s}", BridgeFiles::Escape(shot).c_str())
                : AZStd::string::format("{\"ok\": false, \"error\": %s}", BridgeFiles::Escape(error).c_str());
        }
        else if (str("op") == "record")
        {
            Recording r;
            r.m_id = id;
            r.m_dir = str("dir");
            r.m_frames = request.HasMember("frames") && request["frames"].IsInt() ? request["frames"].GetInt() : 0;
            if (request.HasMember("script") && request["script"].IsArray())
            {
                for (const auto& step : request["script"].GetArray())
                {
                    if (step.IsArray() && step.Size() == 2 && step[0].IsInt() && step[1].IsString())
                    {
                        r.m_script.push_back({ step[0].GetInt(), AZStd::string(step[1].GetString()) });
                    }
                }
            }
            if (r.m_dir.empty() || r.m_frames <= 0)
            {
                answer = "{\"ok\": false, \"error\": \"record needs dir and frames\"}";
            }
            else
            {
                AZ::IO::SystemFile::CreateDir(r.m_dir.c_str());
                m_recording = AZStd::move(r);
                return;  // answered when the last frame is taken
            }
        }
        else
        {
            answer = "{\"ok\": false, \"error\": \"unknown op\"}";
        }
        BridgeFiles::WriteText(m_folder + "/game_outbox/" + id + ".json", answer + "\n");
    }
} // namespace IronHorizon
