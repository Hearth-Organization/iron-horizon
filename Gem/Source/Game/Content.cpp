#include "Content.h"

#include <AzCore/IO/FileIO.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/JSON/document.h>
#include <AzCore/Settings/SettingsRegistry.h>
#include <AzCore/Settings/SettingsRegistryMergeUtils.h>

#include <cstdlib>

namespace IronHorizon::Content
{
    namespace ContentFiles
    {
        AZStd::string Root()
        {
            char resolved[AZ_MAX_PATH_LEN] = {};
            if (auto* io = AZ::IO::FileIOBase::GetInstance())
            {
                io->ResolvePath("@projectroot@/Assets/Content", resolved, sizeof(resolved));
            }
            return resolved;
        }

        AZStd::string ReadAll(const AZStd::string& path)
        {
            AZStd::string text;
            AZ::IO::SystemFile file;
            if (file.Open(path.c_str(), AZ::IO::SystemFile::SF_OPEN_READ_ONLY))
            {
                text.resize(file.Length());
                file.Read(text.size(), text.data());
                file.Close();
            }
            return text;
        }

        double Number(const rapidjson::Value& o, const char* key, double fallback = 0)
        {
            return o.HasMember(key) && o[key].IsNumber() ? o[key].GetDouble() : fallback;
        }

        AZStd::string Text(const rapidjson::Value& o, const char* key)
        {
            return o.HasMember(key) && o[key].IsString() ? AZStd::string(o[key].GetString()) : AZStd::string();
        }
    }

    AZStd::string Part::ModelAsset(const AZStd::string& id) const
    {
        return AZStd::string::format("assets/content/%s/%s/%s.%s.azmodel", id.c_str(), model.c_str(), model.c_str(), format.c_str());
    }

    AZStd::string Part::MaterialAsset(const AZStd::string& id) const
    {
        return AZStd::string::format("assets/content/%s/materials/%s.azmaterial", id.c_str(), material.c_str());
    }

    int Vehicle::Wheelsets() const
    {
        int n = 0;
        for (const Part& p : parts)
        {
            n += p.kind == "wheels" ? 1 : 0;
        }
        return n;
    }

    Vehicle Load(const AZStd::string& id)
    {
        using namespace ContentFiles;
        Vehicle v;
        const AZStd::string text = ReadAll(Root() + "/" + id + "/vehicle.json");
        rapidjson::Document doc;
        doc.Parse(text.c_str());
        if (text.empty() || !doc.IsObject())
        {
            AZ_Warning("IronHorizon", false, "Content %s: no vehicle.json", id.c_str());
            return v;
        }
        v.id = id;
        v.name = Text(doc, "name");
        v.kind = Text(doc, "kind");
        v.engineType = Text(doc, "engine_type");
        v.length = Number(doc, "length");
        v.mass = Number(doc, "mass");
        v.wheelRadius = Number(doc, "wheel_radius");
        v.maxPower = Number(doc, "max_power");
        v.maxForce = Number(doc, "max_force");
        v.truckCentres = Number(doc, "truck_centres");
        v.tender = Text(doc, "tender");
        if (doc.HasMember("pivots") && doc["pivots"].IsObject())
        {
            const auto& pv = doc["pivots"];
            if (pv.HasMember("front") && pv["front"].IsNumber() && pv.HasMember("rear") && pv["rear"].IsNumber())
            {
                v.hasPivots = true;
                v.frontPivot = float(pv["front"].GetDouble());
                v.rearPivot = float(pv["rear"].GetDouble());
            }
        }
        if (doc.HasMember("parts") && doc["parts"].IsArray())
        {
            for (const auto& p : doc["parts"].GetArray())
            {
                if (!p.IsObject())
                {
                    continue;
                }
                Part part;
                part.part = Text(p, "part");
                part.kind = Text(p, "kind");
                part.model = Text(p, "model");
                part.material = Text(p, "material");
                part.truck = Text(p, "truck");
                part.format = Text(doc, "model_format").empty() ? AZStd::string("fbx") : Text(doc, "model_format");
                part.wheelRadius = float(Number(p, "wheel_radius"));
                part.fillDepth = float(Number(p, "fill_depth"));
                if (p.HasMember("pivot") && p["pivot"].IsArray() && p["pivot"].Size() == 3)
                {
                    part.pivot = AZ::Vector3(float(p["pivot"][0].GetDouble()), float(p["pivot"][1].GetDouble()), float(p["pivot"][2].GetDouble()));
                }
                auto vec = [&p](const char* key, AZ::Vector3& out)
                {
                    if (p.HasMember(key) && p[key].IsArray() && p[key].Size() == 3 && p[key][0].IsNumber())
                    {
                        out = AZ::Vector3(float(p[key][0].GetDouble()), float(p[key][1].GetDouble()), float(p[key][2].GetDouble()));
                    }
                };
                vec("crank", part.crank);
                vec("axle", part.axle);
                vec("guide", part.guide);
                vec("centre", part.centre);
                part.motion = Text(p, "motion");
                if (p.HasMember("gain") && p["gain"].IsNumber()) part.gain = float(p["gain"].GetDouble());
                v.parts.push_back(part);
            }
        }
        v.valid = !v.parts.empty() && v.length > 1.0;
        return v;
    }

    AZStd::vector<AZStd::string> List()
    {
        AZStd::vector<AZStd::string> ids;
        const AZStd::string root = ContentFiles::Root();
        AZ::IO::SystemFile::FindFiles((root + "/*").c_str(), [&ids, &root](const char* name, bool isFile)
        {
            if (!isFile && name[0] != '.' && AZ::IO::SystemFile::Exists((root + "/" + name + "/vehicle.json").c_str()))
            {
                ids.push_back(name);
            }
            return true;
        });
        return ids;
    }

    Sim::CarSpec CarSpecFor(const Vehicle& v)
    {
        Sim::CarSpec spec = v.kind == "engine" ? Sim::SixAxleDiesel() : Sim::Boxcar(false);
        spec.name = std::string(Prefix) + v.id.c_str();
        if (v.length > 1.0) spec.length = v.length;
        if (v.mass > 100.0) spec.emptyMass = v.mass;
        if (v.Wheelsets() > 0) spec.axles = v.Wheelsets();
        return spec;
    }

    Sim::LocomotiveSpec LocomotiveSpecFor(const Vehicle& v)
    {
        Sim::LocomotiveSpec spec = Sim::SixAxleDieselPower();
        if (v.maxPower > 1000.0) spec.power = v.maxPower;
        if (v.maxForce > 1000.0) spec.maxTractiveEffort = v.maxForce;
        return spec;
    }

    void StartDropIn()
    {
        // ~/Iron Horizon/Drop trains here: Tools/ihcontent/dropin.py imports anything new, with the engine's own Python
        // (it has numpy and Pillow), in the background so the game starts as usual. The asset processor then builds
        // what it wrote; ih_content lists it a minute later.
#if defined(AZ_PLATFORM_LINUX)
        AZ::IO::FixedMaxPath engine, project;
        if (auto* registry = AZ::SettingsRegistry::Get())
        {
            registry->Get(engine.Native(), AZ::SettingsRegistryMergeUtils::FilePathKey_EngineRootFolder);
            registry->Get(project.Native(), AZ::SettingsRegistryMergeUtils::FilePathKey_ProjectPath);
        }
        const AZStd::string python = AZStd::string(engine.c_str()) + "/python/python.sh";
        const AZStd::string script = AZStd::string(project.c_str()) + "/Tools/ihcontent/dropin.py";
        if (engine.empty() || project.empty() || !AZ::IO::SystemFile::Exists(python.c_str()) || !AZ::IO::SystemFile::Exists(script.c_str()))
        {
            AZ_Printf("IronHorizon", "drop-in folder: no engine Python or importer here, skipped");
            return;
        }
        const AZStd::string logFile = AZStd::string(project.c_str()) + "/user/ContentImport/run.log";
        AZ::IO::SystemFile::CreateDir((AZStd::string(project.c_str()) + "/user/ContentImport").c_str());
        const AZStd::string command = AZStd::string::format("nohup '%s' '%s' '%s' > '%s' 2>&1 &", python.c_str(), script.c_str(),
            project.c_str(), logFile.c_str());
        const int started = std::system(command.c_str());
        AZ_Printf("IronHorizon", "drop-in folder: importer started (%d), log %s", started, logFile.c_str());
#endif
    }
}
