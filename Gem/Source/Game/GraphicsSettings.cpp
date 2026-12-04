#include "GraphicsSettings.h"

#include <AzCore/IO/FileIO.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/std/containers/vector.h>

#include <cstdlib>
#include <cstring>

namespace IronHorizon
{
    namespace
    {
        AZStd::string Resolve(const char* path)
        {
            char resolved[1024] = {};
            if (auto* io = AZ::IO::FileIOBase::GetInstance()) io->ResolvePath(path, resolved, sizeof(resolved));
            return resolved[0] ? AZStd::string(resolved) : AZStd::string(path);
        }
        const char* PresetName(int p)
        {
            static const char* names[] = {"low", "medium", "high", "ultra", "custom"};
            return names[p < 0 || p > 4 ? 4 : p];
        }
    }

    GraphicsSettings GraphicsSettings::Make(int preset, double routeMiles, bool fitRoute)
    {
        GraphicsSettings g;
        g.preset = preset;
        g.fitRoute = fitRoute;
        int p = preset;
        // a small route (the owner: "5 or 6 square long or wide", ~2-2.5 mi) holds far less: it can see one step farther
        if (fitRoute && routeMiles < 5.0 && p < Ultra) ++p;
        switch (p)
        {
        case Low:    g.grass = 0.6f; g.trees = 70.0f;  g.forest = 1500.0f; g.water = 200.0f; g.weather = 0.4f; g.shadows = 0; g.reflections = 0; g.occlusion = false; break;
        case Medium: g.grass = 0.8f; g.trees = 100.0f; g.forest = 2200.0f; g.water = 280.0f; g.weather = 0.7f; g.shadows = 1; g.reflections = 1; break;
        case Ultra:  g.grass = 1.4f; g.trees = 180.0f; g.forest = 5000.0f; g.water = 600.0f; g.weather = 1.0f; g.shadows = 2; g.reflections = 2; break;
        default: break;   // High: the defaults above (what the showcase line runs at ~30 fps)
        }
        return g;
    }

    bool GraphicsSettings::Set(const AZStd::string& name, const AZStd::string& value)
    {
        const float f = float(std::atof(value.c_str()));
        const int i = std::atoi(value.c_str());
        const bool on = value == "1" || value == "on" || value == "true";
        if (name == "grass") grass = f;
        else if (name == "trees") trees = f;
        else if (name == "forest") forest = f;
        else if (name == "water") water = f;
        else if (name == "weather") weather = f;
        else if (name == "lens") lens = on;
        else if (name == "shadows") shadows = i;
        else if (name == "reflections") reflections = i;
        else if (name == "occlusion") occlusion = on;
        else if (name == "eye") eye = on;
        else if (name == "taa") taa = on;
        else if (name == "motionblur") motionBlur = on;
        else if (name == "fpslimit") fpsLimit = i;
        else if (name == "fitroute") fitRoute = on;
        else if (name == "preset") { for (int p = 0; p < 5; ++p) if (value == PresetName(p)) preset = p; return true; }
        else return false;
        preset = Custom;
        return true;
    }

    AZStd::string GraphicsSettings::Describe() const
    {
        return AZStd::string::format("preset %s; grass x%.2f, trees %.0f ft, forest %.1f mi, water %.0f ft, rain/snow %.0f%%, lens %s, "
            "shadows %d, reflections %s, occlusion %s, eye %s, TAA %s, motion blur %s, fps limit %s, fit to route %s",
            PresetName(preset), grass, trees * 3.281f, forest / 1609.3f, water * 3.281f, weather * 100.0f, lens ? "on" : "off", shadows,
            reflections == 0 ? "off" : (reflections == 1 ? "screen" : "ray traced"), occlusion ? "on" : "off", eye ? "on" : "off",
            taa ? "on" : "off", motionBlur ? "on" : "off", fpsLimit ? AZStd::to_string(fpsLimit).c_str() : "none", fitRoute ? "on" : "off");
    }

    bool GraphicsSettings::Save(const char* path) const
    {
        const AZStd::string file = Resolve(path), tmp = file + ".new", bak = file + ".bak";
        const AZStd::string text = AZStd::string::format(
            "# Iron Horizon graphics settings\npreset=%s\ngrass=%.3f\ntrees=%.1f\nforest=%.1f\nwater=%.1f\nweather=%.3f\nlens=%d\nshadows=%d\n"
            "reflections=%d\nocclusion=%d\neye=%d\ntaa=%d\nmotionblur=%d\nfpslimit=%d\nfitroute=%d\n",
            PresetName(preset), grass, trees, forest, water, weather, lens, shadows, reflections, occlusion, eye, taa, motionBlur, fpsLimit, fitRoute);
        {
            AZ::IO::SystemFile out;
            if (!out.Open(tmp.c_str(), AZ::IO::SystemFile::SF_OPEN_CREATE | AZ::IO::SystemFile::SF_OPEN_CREATE_PATH | AZ::IO::SystemFile::SF_OPEN_WRITE_ONLY)) return false;
            if (out.Write(text.data(), text.size()) != text.size()) return false;
            out.Flush();
        }
        // keep the last good copy, then swap the new one in
        if (AZ::IO::SystemFile::Exists(file.c_str()))
        {
            if (AZ::IO::SystemFile::Exists(bak.c_str())) AZ::IO::SystemFile::Delete(bak.c_str());
            AZ::IO::SystemFile::Rename(file.c_str(), bak.c_str());
        }
        return AZ::IO::SystemFile::Rename(tmp.c_str(), file.c_str());
    }

    bool GraphicsSettings::Load(const char* path, bool& existed)
    {
        const AZStd::string file = Resolve(path);
        existed = false;
        for (const AZStd::string& candidate : {file, file + ".bak"})
        {
            AZ::IO::SystemFile in;
            if (!in.Open(candidate.c_str(), AZ::IO::SystemFile::SF_OPEN_READ_ONLY)) continue;
            existed = true;
            AZStd::vector<char> buffer(size_t(in.Length()));
            if (in.Read(buffer.size(), buffer.data()) != buffer.size()) continue;
            const AZStd::string text(buffer.begin(), buffer.end());
            GraphicsSettings read = *this;
            int lines = 0;
            size_t at = 0;
            int preset = -1;
            while (at < text.size())
            {
                const size_t end = text.find('\n', at);
                const AZStd::string line = text.substr(at, end == AZStd::string::npos ? AZStd::string::npos : end - at);
                at = end == AZStd::string::npos ? text.size() : end + 1;
                const size_t eq = line.find('=');
                if (line.empty() || line[0] == '#' || eq == AZStd::string::npos) continue;
                const AZStd::string key = line.substr(0, eq), value = line.substr(eq + 1);
                if (key == "preset") { for (int p = 0; p < 5; ++p) if (value == PresetName(p)) preset = p; ++lines; continue; }
                if (read.Set(key, value)) ++lines;
            }
            if (lines < 3) continue;   // not a settings file: try the last good copy
            if (preset >= 0) read.preset = preset;
            *this = read;
            return true;
        }
        return false;   // nothing readable: keep what we have (never write defaults over a file that failed)
    }
}
