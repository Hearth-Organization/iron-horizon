#include "Sky.h"

#include <Atom/Feature/PostProcess/PostProcessFeatureProcessorInterface.h>
#include <Atom/Feature/PostProcess/PostProcessSettingsInterface.h>
#include <Atom/Feature/ScreenSpace/DeferredFogSettingsInterface.h>
#include <Atom/RPI.Public/Scene.h>
#include <AtomLyIntegration/CommonFeatures/CoreLights/DirectionalLightBus.h>
#include <AtomLyIntegration/CommonFeatures/ImageBasedLights/ImageBasedLightComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/SkyBox/PhysicalSkyBus.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/Math/Color.h>
#include <AzCore/Math/MathUtils.h>
#include <AzCore/Math/Quaternion.h>

#include <AzCore/std/string/string.h>

#include <cmath>

namespace IronHorizon::Sky
{
    namespace
    {
        constexpr double Latitude = 40.0;     // degrees north: the Rockies' front range
        constexpr double Declination = 6.0;   // degrees: early autumn

        // what each was set to in the level, kept the first time so every hour is worked out from the same start
        struct Base
        {
            bool kept = false;
            float light = 5.0f, sky = 0, sunDisc = 0, sunRadius = 1.0f, ambient = 1.0f, fogDensity = 0.35f;
        };
        Base s_base;
        struct Tune { float light = 0.8f, sky = 0.2f, ambient = 0.8f;   // by eye for the green valley (the dawn snow tune was 0 0 0)
                       float fogDensity = -1, fogTop = 700; };   // the haze fills the air up to 700 m: clear sky overhead
        Tune s_tune;
        // the weather on top (Game/Weather): cloud cover and fog, 0..1 each
        float s_cloud = 0.0f, s_fog = 0.0f, s_valley = 0.0f;
        // the sky images for the light from all round (SetSkyImages): ours (0 clear, 1 overcast) or the level's photo (-1)
        bool s_ours = true;
        float s_imageStops[2] = {-2.25f, -2.25f};   // by eye and by measure against the photo (Dec 4: shade and meadow within ~1/3 stop)
        int s_imageShown = -2;
        AZStd::string s_photoSpecular, s_photoDiffuse;

        double Rad(double d) { return d * AZ::Constants::Pi / 180.0; }

        // smooth 0..1 between a and b
        float Ramp(double x, double a, double b)
        {
            const double t = AZ::GetClamp((x - a) / (b - a), 0.0, 1.0);
            return float(t * t * (3 - 2 * t));
        }

        // the overloads these buses have, picked out (no unit: the component's own)
        using SkyRequests = AZ::Render::PhysicalSkyRequests;
        using LightRequests = AZ::Render::DirectionalLightRequests;
        float (SkyRequests::*const GetSky)() = &SkyRequests::GetSkyIntensity;
        float (SkyRequests::*const GetSun)() = &SkyRequests::GetSunIntensity;
        void (SkyRequests::*const SetSky)(float) = &SkyRequests::SetSkyIntensity;
        void (SkyRequests::*const SetSun)(float) = &SkyRequests::SetSunIntensity;
        void (LightRequests::*const SetLight)(float) = &LightRequests::SetIntensity;

        AZ::Vector3 Mix(const AZ::Vector3& a, const AZ::Vector3& b, float t) { return a + (b - a) * t; }
    }

    void Tune(float light, float sky, float ambient)
    {
        s_tune.light = light;
        s_tune.sky = sky;
        s_tune.ambient = ambient;
    }

    void SetSkyImages(bool ours, float clearStops, float overcastStops)
    {
        s_ours = ours;
        s_imageStops[0] = clearStops;
        s_imageStops[1] = overcastStops;
    }

    void SetValleyFog(float amount) { s_valley = AZ::GetClamp(amount, 0.0f, 1.0f); }

    void SetWeather(float cloud, float fog)
    {
        s_cloud = AZ::GetClamp(cloud, 0.0f, 1.0f);
        s_fog = AZ::GetClamp(fog, 0.0f, 1.0f);
    }

    void TuneHaze(float density, float top)
    {
        s_tune.fogDensity = density;
        s_tune.fogTop = top;
    }

    double SunElevation(double hours)
    {
        const double h = Rad((hours - 12.0) * 15.0), lat = Rad(Latitude), dec = Rad(Declination);
        return std::asin(std::sin(lat) * std::sin(dec) + std::cos(lat) * std::cos(dec) * std::cos(h)) * 180.0 / AZ::Constants::Pi;
    }

    bool Apply(const Entities& e, double hours)
    {
        if (!e.sun.IsValid())
        {
            return false;
        }
        hours = std::fmod(std::fmod(hours, 24.0) + 24.0, 24.0);
        const double h = Rad((hours - 12.0) * 15.0), lat = Rad(Latitude), dec = Rad(Declination);
        const double elevation = SunElevation(hours);
        // azimuth from north, clockwise (east = 90); the world's +y is north and +x east
        const double azimuth = std::atan2(std::sin(h), std::cos(h) * std::sin(lat) - std::tan(dec) * std::cos(lat)) + AZ::Constants::Pi;

        if (!s_base.kept)
        {
            AZ::Render::DirectionalLightRequestBus::EventResult(s_base.light, e.sun, &AZ::Render::DirectionalLightRequests::GetIntensity);
            AZ::Render::PhysicalSkyRequestBus::EventResult(s_base.sky, e.sun, GetSky);
            AZ::Render::PhysicalSkyRequestBus::EventResult(s_base.sunDisc, e.sun, GetSun);
            AZ::Render::PhysicalSkyRequestBus::EventResult(s_base.sunRadius, e.sun, &AZ::Render::PhysicalSkyRequests::GetSunRadiusFactor);
            if (!(s_base.sunRadius > 0.0f)) s_base.sunRadius = 1.0f;
            if (e.globalSky.IsValid())
            {
                AZ::Render::ImageBasedLightComponentRequestBus::EventResult(
                    s_base.ambient, e.globalSky, &AZ::Render::ImageBasedLightComponentRequests::GetExposure);
                AZ::Render::ImageBasedLightComponentRequestBus::EventResult(
                    s_photoSpecular, e.globalSky, &AZ::Render::ImageBasedLightComponentRequests::GetSpecularImageAssetPath);
                AZ::Render::ImageBasedLightComponentRequestBus::EventResult(
                    s_photoDiffuse, e.globalSky, &AZ::Render::ImageBasedLightComponentRequests::GetDiffuseImageAssetPath);
            }
            s_base.kept = true;
        }

        // The light shines along its entity's +y, so turn +y to point from the sun: down by the elevation, then round
        // to the azimuth's opposite. Below the horizon the light stays just under it (the moon takes over, dimly).
        const double shineFrom = AZ::GetMax(elevation, 4.0);   // keeps night shadows long but not flat along the ground
        const float yaw = float(AZ::Constants::Pi - azimuth);
        const AZ::Quaternion turn = AZ::Quaternion::CreateRotationZ(yaw) *
            AZ::Quaternion::CreateRotationX(float(-Rad(elevation > -2.0 ? AZ::GetMax(elevation, 0.5) : shineFrom)));
        AZ::Transform place = AZ::Transform::CreateIdentity();
        AZ::TransformBus::EventResult(place, e.sun, &AZ::TransformBus::Events::GetWorldTM);
        place.SetRotation(turn);
        AZ::TransformBus::Event(e.sun, &AZ::TransformBus::Events::SetWorldTM, place);

        // How much light reaches the ground, in stops against the dawn the level was lit for (sun 3 degrees up). The
        // light itself is set so the ground gets that much: a sun low down hits the ground at a slant and lights it far
        // less, so the light's own strength comes down as the sun climbs. The eye (exposure, up to 3 stops) takes up
        // most of the rest, so midday is bright but not blinding.
        const float day = Ramp(elevation, -7.0, 2.0);          // 0 at night, 1 once the sun is up
        const double up = AZ::GetMax(elevation, 3.0);
        const float stops = float(AZ::GetMin(std::log2(up / 3.0) * 0.8, 3.2)) * day + s_tune.light;
        const float slant = float(std::sin(Rad(3.0)) / std::sin(Rad(up)));
        // Sunlight: red-orange on the horizon, the level's warm dawn at 3 degrees, near white by mid morning. Moonlight
        // at night: cold and dim.
        AZ::Vector3 colour = Mix(AZ::Vector3(1.0f, 0.50f, 0.26f), AZ::Vector3(1.0f, 0.76f, 0.56f), Ramp(elevation, 0.0, 3.0));
        colour = Mix(colour, AZ::Vector3(1.0f, 0.95f, 0.88f), Ramp(elevation, 3.0, 30.0));
        colour = Mix(AZ::Vector3(0.55f, 0.65f, 1.0f), colour, day);
        // overcast: the sun's own light is mostly blocked (about 3 stops at full cloud), and greyer
        const float overcast = std::pow(2.0f, -3.0f * s_cloud);
        colour = Mix(colour, AZ::Vector3(0.85f, 0.88f, 0.92f), s_cloud * 0.7f);
        const float light = s_base.light * (day * slant * std::pow(2.0f, stops) + (1.0f - day) * 0.009f) * overcast;
        AZ::Render::DirectionalLightRequestBus::Event(e.sun, &AZ::Render::DirectionalLightRequests::SetColor,
            AZ::Color(colour.GetX(), colour.GetY(), colour.GetZ(), 1.0f));
        AZ::Render::DirectionalLightRequestBus::Event(e.sun, SetLight, light);

        // The sky (its intensity is in stops). The physical sky brightens by itself as the sun climbs (Preetham's zenith
        // brightness), so that is taken off to land on the same stops as the ground; at night it goes dark.
        auto zenith = [](double elevationDeg)
        {
            const double t = 3.0, theta = Rad(90.0 - AZ::GetClamp(elevationDeg, 0.5, 89.0));
            const double chi = (4.0 / 9.0 - t / 120.0) * (AZ::Constants::Pi - 2.0 * theta);
            return (4.0453 * t - 4.9710) * std::tan(chi) - 0.2155 * t + 2.4192;
        };
        const float own = float(std::log2(zenith(up) / zenith(3.0)));
        const float skyStops = (stops - own) * day - (1.0f - day) * 6.0f + s_tune.sky - 1.3f * s_cloud;
        AZ::Render::PhysicalSkyRequestBus::Event(e.sun, SetSky, s_base.sky + skyStops);
        // The disc behind cloud: it fades and shrinks away rather than going darker than the sky round it (turned
        // down 8 stops it drew as a grey-black disc in front of an overcast or snowy sky). Never below the sky's own
        // brightness while it shows.
        const float hidden = Ramp(s_cloud, 0.25, 0.75);
        AZ::Render::PhysicalSkyRequestBus::Event(e.sun, &AZ::Render::PhysicalSkyRequests::SetSunRadiusFactor,
            s_base.sunRadius * AZ::GetMax(1.0f - hidden, 0.001f));
        AZ::Render::PhysicalSkyRequestBus::Event(e.sun, SetSun,
            s_base.sunDisc + skyStops - (1.0f - day) * 6.0f - 2.0f * AZ::GetMin(s_cloud, 0.5f));
        // Light from all round the sky (the image-based light): it follows the ground's light, so shade is lit at noon
        // and dark at night.
        if (e.globalSky.IsValid())
        {
            // which sky: ours, clear or (past about half cover) the overcast one; or the level's photo
            const int image = s_ours ? (s_cloud > 0.55f ? 1 : 0) : -1;
            if (image != s_imageShown)
            {
                static const char* const specular[2] = {"assets/sky/ihclear_iblglobalcm_iblspecular.exr.streamingimage",
                                                        "assets/sky/ihovercast_iblglobalcm_iblspecular.exr.streamingimage"};
                static const char* const diffuse[2] = {"assets/sky/ihclear_iblglobalcm_ibldiffuse.exr.streamingimage",
                                                       "assets/sky/ihovercast_iblglobalcm_ibldiffuse.exr.streamingimage"};
                const AZStd::string spec = image >= 0 ? AZStd::string(specular[image]) : s_photoSpecular;
                const AZStd::string diff = image >= 0 ? AZStd::string(diffuse[image]) : s_photoDiffuse;
                if (!spec.empty() && !diff.empty())
                {
                    AZ::Render::ImageBasedLightComponentRequestBus::Event(e.globalSky,
                        &AZ::Render::ImageBasedLightComponentRequests::SetSpecularImageAssetPath, spec);
                    AZ::Render::ImageBasedLightComponentRequestBus::Event(e.globalSky,
                        &AZ::Render::ImageBasedLightComponentRequests::SetDiffuseImageAssetPath, diff);
                }
                s_imageShown = image;
            }
            AZ::Render::ImageBasedLightComponentRequestBus::Event(e.globalSky,
                &AZ::Render::ImageBasedLightComponentRequests::SetExposure,
                s_base.ambient + stops * day - (1.0f - day) * 5.0f + s_tune.ambient - 0.7f * s_cloud +
                    (image >= 0 ? s_imageStops[image] : 0.0f));
        }
        const float strength = std::pow(2.0f, stops * day);

        // The haze takes the horizon's colour: warm grey at dawn and dusk, pale blue by day, near black at night.
        if (e.environment.IsValid())
        {
            if (AZ::RPI::Scene* scene = AZ::RPI::Scene::GetSceneForEntityId(e.environment))
            {
                if (auto* postFx = scene->GetFeatureProcessor<AZ::Render::PostProcessFeatureProcessorInterface>())
                {
                    if (auto* settings = postFx->GetOrCreateSettingsInterface(e.environment))
                    {
                        if (auto* fog = settings->GetOrCreateDeferredFogSettingsInterface())
                        {
                            // our own noise for the fog layer (Tools/make_fog_noise.py): the engine's is a .jpg that
                            // won't build here, and without it the layer drew nothing
                            fog->SetNoiseTexture("assets/textures/fog_noise_lutrgba8.png.streamingimage");
                            fog->SetEnabled(true);   // (the level's own fog settings may start it switched off)
                            AZ::Vector3 haze = Mix(AZ::Vector3(0.72f, 0.58f, 0.50f), AZ::Vector3(0.60f, 0.70f, 0.84f), Ramp(elevation, 3.0, 25.0));
                            haze = Mix(AZ::Vector3(0.03f, 0.035f, 0.05f), haze, day) * AZ::GetMin(strength, 3.0f) * 0.6f;
                            // cloud greys the haze; fog thickens it and fills all the air
                            const float grey = (haze.GetX() + haze.GetY() + haze.GetZ()) / 3.0f;
                            haze = Mix(haze, AZ::Vector3(grey, grey, grey * 1.05f), AZ::GetMax(s_cloud, s_fog) * 0.8f);
                            // valley fog: pale and bright in the morning light (water droplets scatter all colours alike)
                            haze = Mix(haze, AZ::Vector3(grey, grey, grey) * 1.25f, s_valley * 0.7f);
                            fog->SetFogColor(haze);
                            const float density = (s_tune.fogDensity >= 0 ? s_tune.fogDensity : s_base.fogDensity) * (1.0f + 1.5f * s_cloud) + 2.5f * s_fog
                                + 5.0f * s_valley;
                            if (s_tune.fogDensity >= 0 || s_cloud > 0.0f || s_fog > 0.0f || s_valley > 0.0f) fog->SetFogDensity(density);
                            // a layer: haze only in the air near the ground, thinning upward, so the sky overhead stays clear;
                            // valley fog lies far lower (~300 ft over the valley floor), the line climbing out of it
                            const float top = s_fog > 0.05f ? 0.0f : (s_valley > 0.02f ? AZ::Lerp(s_tune.fogTop, 90.0f, AZ::GetMin(1.0f, s_valley * 3.0f)) : s_tune.fogTop);
                            fog->SetEnableFogLayerShaderOption(top > 0);
                            if (top > 0)
                            {
                                fog->SetFogMinHeight(-200.0f);
                                fog->SetFogMaxHeight(top);
                            }
                            fog->OnSettingsChanged();
                        }
                    }
                }
            }
        }
        return true;
    }
} // namespace IronHorizon::Sky
