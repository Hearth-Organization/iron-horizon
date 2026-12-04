#pragma once
// Iron Horizon: the weather (Dec 4, the owner: "Rain, Heavy rain, sunny, foggy"). Sunny, cloudy, fog, light rain,
// heavy rain and snowfall, each blending into the next over a minute or so, or changing by itself now and then (auto).
// It darkens and greys the sky and thickens the haze (Render/Sky), draws the rain or snow falling round the camera,
// and wets the rails (less grip: wheels slip sooner).

#include <AzCore/Math/Vector3.h>
#include <AzCore/std/string/string.h>

namespace AZ::RPI { class Scene; }

namespace IronHorizon
{
    class Weather
    {
    public:
        enum class Kind { Sunny, Cloudy, Fog, Rain, Storm, Snow, Count };
        static const char* Name(Kind kind);
        static bool Parse(const AZStd::string& text, Kind& kind);

        void Set(Kind kind) { m_want = kind; }
        //! changes by itself every so many minutes (0: stays as set)
        void SetAuto(float minutes) { m_autoMinutes = minutes; m_autoLeft = minutes * 60.0f; }
        Kind Wanted() const { return m_want; }

        //! moves toward the wanted weather; returns true when the sky needs working out again
        bool Update(double dt);
        //! the falling rain or snow round the camera
        void Draw(AZ::RPI::Scene* scene, const AZ::Vector3& camera, double time) const;
        //! On the "lens" (the owner, Dec 4: "rain drops hit the screen", "the screen icing over some"): drops that land,
        //! sit and run down in rain, faster with the train's speed; frost creeping in from the edges and corners in snow.
        //! In screen space over the picture (under the HUD). speed: m/s the camera moves.
        void DrawScreen(AZ::RPI::Scene* scene, float aspect, double time, float speed);

        float Cloud() const { return m_cloud; }
        float Fog() const { return m_fog; }
        float Rain() const { return m_rain; }
        float Snow() const { return m_snow; }
        bool WetRail() const { return m_rain > 0.3f || m_snow > 0.3f; }
        AZStd::string Describe() const;

    private:
        Kind m_want = Kind::Sunny;
        float m_cloud = 0.0f, m_fog = 0.0f, m_rain = 0.0f, m_snow = 0.0f;
        float m_autoMinutes = 0.0f, m_autoLeft = 0.0f;
        unsigned m_autoSeed = 12345u;
        float m_sentCloud = -1.0f, m_sentFog = -1.0f;
        float m_frost = 0.0f;   // builds up while it snows, thaws slowly after
        double m_lastScreen = -1.0;
    };
}
