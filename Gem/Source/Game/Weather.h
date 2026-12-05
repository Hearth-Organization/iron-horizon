#pragma once
// Iron Horizon: the weather (Dec 4, the owner: "Rain, Heavy rain, sunny, foggy"). Sunny, cloudy, fog, light rain,
// heavy rain and snowfall, each blending into the next over a minute or so, or changing by itself now and then (auto).
// It darkens and greys the sky and thickens the haze (Render/Sky), draws the rain or snow falling round the camera,
// and wets the rails (less grip: wheels slip sooner).

#include <AzCore/Math/Vector3.h>
#include <AzCore/std/string/string.h>
#include <AzCore/std/containers/vector.h>

namespace AZ::RPI { class Scene; }

namespace IronHorizon
{
    class Weather
    {
    public:
        enum class Kind { Sunny, Cloudy, Fog, Rain, Storm, Snow, Blizzard, Count };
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

        //! graphics settings: how much of the falling rain and snow is drawn (0-1), and the drops and frost on the lens
        void SetDetail(float amount, bool lens) { m_amount = amount; m_lens = lens; }
        //! the wind now (m/s, gusting) and the way it blows to (radians from +x)
        float Wind() const { return m_wind; }
        //! thunder due now from an earlier flash (its loudness 0-1, by how far the strike was); false if none
        bool TakeThunder(float& loudness);
        float WindDirection() const { return m_windDir; }
        float Cloud() const { return m_cloud; }
        float Fog() const { return m_fog; }
        float Rain() const { return m_rain; }
        float Snow() const { return m_snow; }
        //! the rail heads wet: rain, falling snow, or dew (frost below freezing) on a clear calm night until the sun dries it
        bool WetRail() const { return m_rain > 0.3f || m_snow > 0.3f || m_dew > 0.5f; }
        //! dew (or frost) on the ground, the grass and the rails, 0..1 (Dec 4, realism: clear, calm nights cool the
        //! ground below the air's dew point; it's gone a couple of hours after the sun's up)
        float Dew() const { return m_dew; }
        //! fog lying in the valleys at dawn after a clear calm night, 0..1 (burns off by mid-morning)
        float ValleyFog() const { return m_valleyFog; }
        //! metres of snow lying: builds up the longer it snows (about 3 ft in 20 minutes of heavy snow, no limit while it snows), settles and
        //! melts slowly once it stops (the owner, Dec 4: "it can build up over everything the longer it snows")
        float SnowDepth() const { return m_snowDepth; }
        //! how wet the ground is, 0..1: soaks up over a few minutes of rain, dries over a quarter of an hour (puddles and
        //! floods come from this later)
        float Wetness() const { return m_wet; }
        void SetSnowDepth(float metres) { m_snowDepth = metres; }

        //! Standing water in the streams (the owner, Dec 4: "the longer it rains the more water builds up and makes
        //! rivers, flooded areas", "everything has to be based off of realism"). Real streams rise with the run-off
        //! from the ground draining to them: a small gully in a downpour runs ~6 in deep and answers within the hour;
        //! a river draining the whole map rises ~18 ft and takes a day or two to crest and as long again to fall.
        //! Kept as two levels, in metres the smallest gullies would stand at: Flood() answers fast (about an hour on
        //! the weather's clock), FloodRiver() slowly (about a day). The flood map (Tools/make_flood_map.py) blends them
        //! by how big a valley a spot drains to and multiplies up to ~36x for the biggest, and lays the water over
        //! every spot lower than that above its stream. Rain soaks in first and runs off once the ground's wet.
        float Flood() const { return m_flood; }
        float FloodRiver() const { return m_floodRiver; }
        //! the ground water feeding the streams between rains, 0 (a long drought) .. 1 (a wet spring): the big valleys'
        //! rivers and creeks keep running on it, the small gullies dry up
        float Groundwater() const { return m_groundwater; }
        void SetGroundwater(float level) { m_groundwater = AZStd::clamp(level, 0.0f, 1.0f); }
        void SetFlood(float metres) { m_flood = m_floodRiver = AZStd::max(0.0f, metres); }
        //! What the water's doing now, for the ponds (Sim::Ponds, Dec 4: water trapped in hollows makes ponds, and
        //! lakes if it lasts): m/s running off the ground, m/s of rain falling, and m/s the sun and soil take from water
        //! standing in a hollow. On the weather's clock (about 60x life).
        float Runoff() const { return m_runoff; }
        float RainFall() const { return m_rainFall; }
        float PondLoss() const { return m_pondLoss; }
        //! The lake's level against its usual shore, metres (Dec 4, the owner: "the lakes will rise with rain, and when
        //! it's been sunny for a long time or a city is using the water they go down and empty"). Rain on the hills round
        //! it fills it, water over its usual level spills out downstream, the sun dries it, towns draw from it. It can
        //! empty to its bed (LakeDepth below).
        float Lake() const { return m_lake; }
        void SetLake(float metres) { m_lake = AZStd::clamp(metres, -LakeDepth, 60.0f); }
        //! how strongly the sun dries things now, 0..1 (sun height, cloud, season: set by the game each frame)
        void SetSun(float drying) { m_drying = drying; }
        //! the calendar and clock (days since 1 January, solar hours), for the temperature
        void SetClock(double day, double hours) { m_dayOfYear = day; m_hours = hours; }
        //! the air temperature now, deg C (season, time of day, cloud; a snowfall's air is at or below freezing)
        float Temperature() const { return m_temp; }
        //! the height the air's at freezing, m (the temperature's for the line, ~330 ft up; ~6.5 C colder a km higher)
        float FreezingLevel() const { return 100.0f + m_temp / 0.0065f; }
        //! ice on the lake, m (it grows as the square root of the cold it's had, as real lake ice does, and melts back)
        float LakeIce() const { return m_ice; }
        void SetLakeIce(float metres) { m_ice = AZStd::max(0.0f, metres); }
        //! water towns and industry take from the lake, cubic metres a second (cities come later; ih_lakedraw for now)
        void SetLakeDraw(float cubicMetresPerSecond) { m_lakeDraw = AZStd::max(0.0f, cubicMetresPerSecond); }
        float LakeDraw() const { return m_lakeDraw; }
        static constexpr float LakeDepth = 24.0f;      // its deepest water (Tools/make_world.py LAKE_DEPTH)
        static constexpr float LakeArea = 2.4e6f;      // m^2: about 2.8 km by 1.1 km
        static constexpr float LakeCatchment = 4.0f;   // the hills draining into it, times the lake's own area
        AZStd::string Describe() const;

    private:
        Kind m_want = Kind::Sunny;
        float m_cloud = 0.0f, m_fog = 0.0f, m_rain = 0.0f, m_snow = 0.0f;
        float m_autoMinutes = 0.0f, m_autoLeft = 0.0f;
        unsigned m_autoSeed = 12345u;
        float m_sentCloud = -1.0f, m_sentFog = -1.0f;
        float m_frost = 0.0f;
        float m_snowDepth = 0.0f, m_wet = 0.0f;   // builds up while it snows, thaws slowly after
        float m_groundwater = 0.6f, m_flood = 0.0f, m_floodRiver = 0.0f, m_runoff = 0.0f, m_rainFall = 0.0f, m_pondLoss = 0.0f, m_lake = 0.0f, m_drying = 0.0f, m_lakeDraw = 0.0f;
        double m_lastScreen = -1.0;
        float m_amount = 1.0f;
        float m_nextStrike = 30.0f, m_flash = 0.0f;
        struct Rumble { double at; float loudness; };
        AZStd::vector<Rumble> m_rumbles;
        double m_dayOfYear = 180.0, m_hours = 12.0;
        float m_temp = 15.0f, m_ice = 0.0f;
        float m_dew = 0.0f, m_valleyFog = 0.0f, m_sentValley = -1.0f;
        float m_wind = 3.0f, m_windMean = 3.0f, m_windDir = 0.65f;
        double m_clock = 0.0;
        bool m_lens = true;
    };
}
