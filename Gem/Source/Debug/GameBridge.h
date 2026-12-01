// A small file bridge into the running game, so Claude can take screenshots and film test drives on the owner's PC
// (the same bridge Noclip Protocol has). Requests in <project>/user/ClaudeBridge/game_inbox/*.json, answers in
// game_outbox/. Each request carries the token from game_session.json (new every run). Ops:
//   {"op":"console","command":"..."}        run a console command (ih_view, ih_speed, ih_goto, ...)
//   {"op":"screenshot","path":"/abs/x.png"} capture the screen
//   {"op":"record","dir":"/abs/dir","frames":N,"script":[[frame,"command"],...]}
//       a screenshot every frame (dir/f00000.png ...) and each frame's game time (dir/times.txt), the script's
//       console commands on their frames. The answer comes when it's done.
// Only in development and profile builds (not AZ_RELEASE_BUILD).
#pragma once

#include <AzCore/std/containers/vector.h>
#include <AzCore/std/string/string.h>
#include <AzCore/std/utils.h>

namespace IronHorizon
{
    class GameBridge
    {
    public:
        void Start();
        void Tick(float deltaTime);

    private:
        void Handle(const AZStd::string& name);
        void Record(float deltaTime);

        AZStd::string m_folder;  // <project>/user/ClaudeBridge
        AZStd::string m_token;
        float m_wait = 0.0f;
        struct Recording
        {
            AZStd::string m_id, m_dir;
            int m_frames = 0, m_frame = 0, m_failed = 0;
            AZStd::vector<AZStd::pair<int, AZStd::string>> m_script;
            AZStd::vector<float> m_times;
            float m_time = 0.0f;
        };
        Recording m_recording;
    };
} // namespace IronHorizon
