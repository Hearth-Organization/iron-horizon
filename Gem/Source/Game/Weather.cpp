#include "Weather.h"
#include "../Render/Sky.h"

#include <Atom/RPI.Public/AuxGeom/AuxGeomDraw.h>
#include <Atom/RPI.Public/AuxGeom/AuxGeomFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Scene.h>
#include <AzCore/Math/Color.h>
#include <AzCore/std/containers/vector.h>

#include <cmath>

namespace IronHorizon
{
    namespace
    {
        struct Target { float cloud, fog, rain, snow; };
        // the wind each weather brings, m/s at about tree-top height (fog: nearly still; a storm's ~35 mph with gusts)
        float WindOf(Weather::Kind kind)
        {
            switch (kind)
            {
            case Weather::Kind::Cloudy: return 5.0f;
            case Weather::Kind::Fog: return 1.2f;
            case Weather::Kind::Rain: return 7.0f;
            case Weather::Kind::Storm: return 15.5f;
            case Weather::Kind::Snow: return 8.0f;
            case Weather::Kind::Blizzard: return 17.0f;   // a winter storm: ~38 mph, gusting past 50
            default: return 3.0f;
            }
        }
        Target TargetOf(Weather::Kind kind)
        {
            switch (kind)
            {
            case Weather::Kind::Cloudy: return {0.75f, 0.0f, 0.0f, 0.0f};
            case Weather::Kind::Fog: return {0.6f, 1.0f, 0.0f, 0.0f};
            case Weather::Kind::Rain: return {0.85f, 0.15f, 0.45f, 0.0f};
            case Weather::Kind::Storm: return {1.0f, 0.3f, 1.0f, 0.0f};
            case Weather::Kind::Snow: return {0.9f, 0.25f, 0.0f, 0.8f};
            // a winter storm (Dec 5, the owner: "turn it into a winter storm"): the heaviest snow, blowing, the far
            // side of a valley gone white
            case Weather::Kind::Blizzard: return {1.0f, 0.7f, 0.0f, 1.0f};
            default: return {0.0f, 0.0f, 0.0f, 0.0f};
            }
        }
        float Toward(float now, float want, float step) { return now < want ? AZStd::min(want, now + step) : AZStd::max(want, now - step); }
        float Hash(unsigned n)
        {
            n = (n << 13u) ^ n;
            n = n * (n * n * 15731u + 789221u) + 1376312589u;
            return float(n & 0x7fffffffu) / float(0x7fffffff);
        }
    }

    const char* Weather::Name(Kind kind)
    {
        static const char* names[] = {"sunny", "cloudy", "fog", "rain", "storm", "snow", "blizzard"};
        return names[int(kind) < int(Kind::Count) ? int(kind) : 0];
    }

    bool Weather::Parse(const AZStd::string& text, Kind& kind)
    {
        for (int k = 0; k < int(Kind::Count); ++k)
        {
            if (text == Name(Kind(k))) { kind = Kind(k); return true; }
        }
        if (text == "clear") { kind = Kind::Sunny; return true; }
        if (text == "heavyrain") { kind = Kind::Storm; return true; }
        if (text == "foggy") { kind = Kind::Fog; return true; }
        if (text == "winterstorm" || text == "winter_storm" || text == "snowstorm") { kind = Kind::Blizzard; return true; }
        return false;
    }

    bool Weather::Update(double dt)
    {
        if (m_autoMinutes > 0.0f)
        {
            m_autoLeft -= float(dt);
            if (m_autoLeft <= 0.0f)
            {
                // the next weather: mostly fair, sometimes worse (snow only when it's already cold enough to snow)
                m_autoSeed = m_autoSeed * 1664525u + 1013904223u;
                const float pick = Hash(m_autoSeed);
                m_want = pick < 0.35f ? Kind::Sunny : (pick < 0.6f ? Kind::Cloudy : (pick < 0.72f ? Kind::Fog : (pick < 0.88f ? Kind::Rain : (pick < 0.95f ? Kind::Storm : Kind::Snow))));
                // what falls depends on the cold: rain in the cold falls as snow, and snow doesn't come in warm weather
                if (m_temp < 0.5f && m_want == Kind::Rain) m_want = Kind::Snow;
                if (m_temp < 0.5f && m_want == Kind::Storm) m_want = Kind::Blizzard;
                if (m_temp > 3.0f && m_want == Kind::Snow) m_want = Kind::Rain;
                if (m_temp > 3.0f && m_want == Kind::Blizzard) m_want = Kind::Storm;
                m_autoLeft = m_autoMinutes * 60.0f;
            }
        }
        // the sky clouds over in about 40 s; rain and snow come and go in about 20 s
        // what falls is by the cold, whoever asked for it: rain below freezing comes down as snow, a storm as a blizzard
        Kind falls = m_want;
        if (m_temp < 0.5f && falls == Kind::Rain) falls = Kind::Snow;
        if (m_temp < 0.5f && falls == Kind::Storm) falls = Kind::Blizzard;
        const Target t = TargetOf(falls);
        const float slow = float(dt) / 40.0f, fast = float(dt) / 20.0f;
        m_cloud = Toward(m_cloud, t.cloud, slow);
        m_fog = Toward(m_fog, t.fog, slow);
        // rain waits for the cloud (and stops before it clears)
        m_rain = Toward(m_rain, m_cloud > 0.6f ? t.rain : 0.0f, fast);
        m_snow = Toward(m_snow, m_cloud > 0.6f ? t.snow : 0.0f, fast);
        // the air temperature (Dec 4, "realism"): a mountain line's year, ~-7 C in mid-January to ~22 C in mid-July,
        // warmest mid-afternoon and coldest at dawn (cloud keeps the day cooler and the night warmer), rain a few
        // degrees cooler, and a snowfall's air at or below freezing
        {
            const double season = std::cos((m_dayOfYear - 200.0) / 365.0 * 6.2832);   // 1 mid-July, -1 mid-January
            const double daily = std::cos((m_hours - 15.0) / 24.0 * 6.2832);          // 1 at 3 pm, -1 at 3 am
            float target = float(7.5 + 14.5 * season + 6.5 * daily * (1.0 - 0.6 * m_cloud)) - 3.0f * m_rain;
            if (m_snow > 0.3f) target = AZStd::min(target, -1.5f - 3.0f * m_snow);
            m_temp += (target - m_temp) * AZStd::min(1.0f, float(dt) / 30.0f);
        }
        // what lies on the ground: snow builds while it snows (no limit: the owner, Dec 4); once it stops it melts by
        // the warmth (about 4 mm a degree C a day, as snow does; faster in rain), on the weather's 60x clock
        float melt = 0.0f;   // m/s of water from melting snow (snow is about a tenth water)
        if (m_snow > 0.05f) m_snowDepth += m_snow * float(dt) * 0.0009f;
        else
        {
            const float before = m_snowDepth;
            const float degrees = AZStd::max(0.0f, m_temp) + (m_rain > 0.1f ? 4.0f * m_rain : 0.0f);
            m_snowDepth = AZStd::max(0.0f, m_snowDepth - float(dt) * degrees * 2.8e-6f * (m_drying > 0.5f ? 1.3f : 1.0f));
            melt = (before - m_snowDepth) * 0.1f / AZStd::max(float(dt), 1e-4f);
        }
        // lake ice: below freezing it thickens as the square root of the cold it's had (~1 in for one degree-day C,
        // 4 in after 16, 1 ft after ~140; real lake ice); above it melts back ~0.4 in a degree a day
        {
            const float days = float(dt) * 60.0f / 86400.0f;
            if (m_temp < 0.0f) m_ice = std::sqrt(m_ice * m_ice + 7.29e-4f * (-m_temp) * days);
            else m_ice = AZStd::max(0.0f, m_ice - 0.01f * m_temp * days - (m_rain > 0.1f ? 0.002f * days : 0.0f));
        }
        // dew (Dec 4, realism): on a clear, calm night the ground and the rails radiate their warmth to the sky and cool
        // below the air's dew point, more so in damp air (after rain, with the ground water up); cloud keeps the warmth
        // in, a breeze keeps the air stirred. It forms through the night and the morning sun dries it in a couple of
        // hours. Below freezing it's frost. (On the weather's 60x clock.)
        {
            const double daily = std::cos((m_hours - 15.0) / 24.0 * 6.2832);   // -1 at 3 am
            const bool night = m_hours < 7.5 || m_hours > 19.5;
            const float clear = 1.0f - m_cloud, calm = AZStd::clamp((4.5f - m_wind) / 3.0f, 0.0f, 1.0f);
            const float damp = 0.4f + 0.4f * m_groundwater + 0.4f * m_wet;
            const float forms = night ? clear * calm * damp * float(0.5 - 0.5 * daily) : 0.0f;
            const float dries = (m_hours > 6.5 && m_hours < 18.0) ? float(0.5 + 0.5 * daily) * (0.4f + 0.6f * clear) : 0.0f;
            const float minutes = float(dt) * 60.0f / 60.0f;   // game minutes this step
            m_dew = AZStd::clamp(m_dew + forms * minutes / 120.0f - dries * minutes / 50.0f - (m_wind > 6.0f ? minutes / 60.0f : 0.0f), 0.0f, 1.0f);
            if (m_rain > 0.3f) m_dew = 0.0f;   // rain's wetter than dew: the rails are wet anyway
        }
        if (m_rain > 0.05f) m_wet = AZStd::min(1.0f, m_wet + m_rain * float(dt) / 150.0f);
        else m_wet = AZStd::max(0.0f, m_wet - float(dt) / 900.0f);
        // Water. The game runs weather about 60x faster than life (a heavy storm here drops in a minute what a real one
        // drops in an hour), and the water keeps to the same clock: heavy rain, an inch an hour in life, is 0.4 mm a
        // second here. On dry ground most of it soaks in; on soaked ground most of it runs off.
        const float rain = m_rain > 0.05f ? m_rain * 0.0004f : 0.0f;              // m/s falling (storm 1.0)
        // melt water runs off too (the owner, Dec 4: "when snow melts the water runs down hill from the mountains"): the
        // ground under snow is cold and soaked, so most of it runs
        const float runoff = rain * (0.15f + 0.85f * m_wet) + melt * 0.7f;
        // the streams: a downpour's run-off (an inch an hour, most of it running off: 0.00034 m/s here) holds a small
        // gully ~6 in deep; each level heads for that in proportion to the run-off, the gullies within about an hour
        // of the weather's clock (60 s here), the big valleys over about a day (1440 s)
        const float target = runoff / 0.00034f * 0.15f;
        m_flood += (target - m_flood) * AZStd::min(1.0f, float(dt) / 60.0f);
        m_floodRiver += (target - m_floodRiver) * AZStd::min(1.0f, float(dt) / 1440.0f);
        // the ground water: what soaks in refills it (rain and melt), and it seeps out into the streams over months (a
        // dry summer runs it down; on the weather's 60x clock a real month is ~12 real hours)
        {
            const float soaked = (rain - runoff * 0.85f) + melt * 0.3f;   // m/s into the ground
            m_groundwater = AZStd::clamp(m_groundwater + AZStd::max(0.0f, soaked) * float(dt) * 40.0f - m_groundwater * float(dt) / 43200.0f
                                         - m_drying * (1.0f - m_cloud) * float(dt) / 172800.0f, 0.0f, 1.0f);
        }
        // the hollows (Sim::Ponds keeps each one's water): run-off and rain fill them; they lose it only to the sun
        // (as the lake) and to the soil under them (~0.1 in a day in life: a pond's bed silts up and seals)
        m_runoff = runoff;
        m_rainFall = rain;
        m_pondLoss = 1.0e-7f * 60.0f * m_drying * (1.0f - m_cloud) + 2.9e-8f * 60.0f;
        // the lake: rain on it and run-off from the hills round it; what rises over its usual level spills out over
        // its outlet (more the higher it stands); the sun dries it (a quarter inch a sunny day in life, at the same
        // 60x); towns draw from it
        const float in = rain + runoff * LakeCatchment;
        // (Dec 5: the river out of it carries a big storm away fast enough that the lake tops out ~5 ft over its shore,
        // as a big lake does, not the 12 ft it reached: the west valley yard and the engine terminal stand above that,
        // Tools/flood_grade.py LAKE_RISE)
        const float spill = m_lake > 0.0f ? m_lake / 730.0f : 0.0f;
        const float sun = 1.0e-7f * 60.0f * m_drying * (1.0f - m_cloud);
        const float draw = m_lakeDraw / LakeArea;
        SetLake(m_lake + (in - spill - sun - draw) * float(dt));
        // lightning in a thunderstorm (Dec 4): a strike every half minute to a couple of minutes, 1 to 10 km off; the flash
        // lights the sky at once, the thunder comes later, ~3 s a km (sound's speed), quieter the farther it was
        if (m_rain > 0.7f && m_cloud > 0.9f)
        {
            m_nextStrike -= float(dt);
            if (m_nextStrike <= 0.0f)
            {
                m_autoSeed = m_autoSeed * 1664525u + 1013904223u;
                const float km = 1.0f + 9.0f * Hash(m_autoSeed) * Hash(m_autoSeed ^ 0x9e3779b9u);
                m_flash = 1.0f / (0.6f + km * 0.15f);
                m_rumbles.push_back({m_clock + km / 0.343, AZStd::min(1.0f, 1.6f / km)});
                m_nextStrike = 25.0f + 90.0f * Hash(m_autoSeed * 7u + 3u);
            }
        }
        m_flash = AZStd::max(0.0f, m_flash - float(dt) * 4.0f);
        // the wind: eases to the weather's over a minute or so, gusting (gusts ~40% over the mean, as real wind does), its
        // direction wandering slowly
        m_clock += dt;
        // on a clear night the wind near the ground dies down (realism: the ground cools, the cold air settles under the
        // breeze above and goes near calm till the morning sun stirs it); cloud keeps it blowing
        const bool dark = m_hours < 7.5 || m_hours > 20.0;
        const float settled = dark ? 1.0f - 0.65f * (1.0f - m_cloud) : 1.0f;
        m_windMean += (WindOf(m_temp < 0.5f && m_want == Kind::Storm ? Kind::Blizzard : m_want) * settled - m_windMean) * AZStd::min(1.0f, float(dt) / 50.0f);
        const float gust = 1.0f + 0.25f * float(std::sin(m_clock * 0.31) * std::sin(m_clock * 0.093 + 1.3)) + 0.15f * float(std::sin(m_clock * 1.7));
        m_wind = AZStd::max(0.0f, m_windMean * gust);
        m_windDir = 0.65f + 0.35f * float(std::sin(m_clock * 0.004));   // radians, the way it blows to
        // valley fog (Dec 4, realism): after a clear, calm, damp night, once the dew's heavy, the cold air pooled in the
        // valley bottoms reaches its dew point and a layer of fog fills them by dawn, the ridges standing clear above;
        // the sun burns it off from mid-morning (sooner on a bright day), and a breeze stirs it away
        {
            const float minutes = float(dt);   // game minutes (the weather's 60x clock)
            const bool night = m_hours < 7.5 || m_hours > 21.0;
            const float calm = AZStd::clamp((4.0f - m_wind) / 2.5f, 0.0f, 1.0f);
            const float forms = night && m_dew > 0.6f ? (1.0f - m_cloud) * calm * (m_dew - 0.6f) / 0.4f : 0.0f;
            const float burns = m_hours > 8.0 && m_hours < 18.0 ? (0.5f + 0.5f * (1.0f - m_cloud)) : 0.0f;
            m_valleyFog = AZStd::clamp(m_valleyFog + forms * minutes / 90.0f - burns * minutes / 75.0f - (m_wind > 5.0f ? minutes / 30.0f : 0.0f), 0.0f, 1.0f);
        }
        if (std::fabs(m_cloud - m_sentCloud) > 0.02f || std::fabs(m_fog - m_sentFog) > 0.02f || std::fabs(m_valleyFog - m_sentValley) > 0.02f)
        {
            Sky::SetWeather(m_cloud, m_fog);
            Sky::SetValleyFog(m_valleyFog);
            m_sentCloud = m_cloud;
            m_sentFog = m_fog;
            m_sentValley = m_valleyFog;
            return true;
        }
        return false;
    }

    bool Weather::TakeThunder(float& loudness)
    {
        for (size_t i = 0; i < m_rumbles.size(); ++i)
        {
            if (m_rumbles[i].at <= m_clock)
            {
                loudness = m_rumbles[i].loudness;
                m_rumbles.erase(m_rumbles.begin() + i);
                return true;
            }
        }
        return false;
    }

    void Weather::Draw(AZ::RPI::Scene* scene, const AZ::Vector3& camera, double time) const
    {
        if (!scene || (m_rain < 0.01f && m_snow < 0.01f)) return;
        AZ::RPI::AuxGeomDrawPtr draw = AZ::RPI::AuxGeomFeatureProcessorInterface::GetDrawQueueForScene(scene);
        if (!draw) return;
        // drops in a box round the camera, anchored to the world (they don't slide along with the camera), each falling
        // through the box and starting again at the top
        const float size = 36.0f, height = 22.0f;
        AZStd::vector<AZ::Vector3> lines;
        AZStd::vector<AZ::Color> colours;
        auto place = [&](unsigned i, float speed, float drift, float& x, float& y, float& z)
        {
            const float hx = Hash(i * 3u + 1u) * size, hy = Hash(i * 3u + 2u) * size, hz = Hash(i * 3u + 3u) * height;
            // carried along by the wind as it falls (snow drifts with nearly all of it, rain with some)
            const float wx = float(time) * drift * std::cos(m_windDir), wy = float(time) * drift * std::sin(m_windDir);
            x = camera.GetX() - size * 0.5f + std::fmod(std::fmod(hx + wx - camera.GetX(), size) + size, size);
            y = camera.GetY() - size * 0.5f + std::fmod(std::fmod(hy + wy - camera.GetY(), size) + size, size);
            z = camera.GetZ() + height * 0.6f - std::fmod(hz + float(time) * speed, height);
        };
        const int rain = int(m_rain * 5000.0f * m_amount);
        for (int i = 0; i < rain; ++i)
        {
            float x, y, z;
            place(unsigned(i), 9.0f, 0.55f * m_wind, x, y, z);
            // a streak the length the eye sees a falling drop in a frame or two, leaning with the wind
            lines.push_back(AZ::Vector3(x, y, z));
            const float lean = 0.55f / 9.0f;   // the streak's horizontal run per metre falling, at the wind's speed
            lines.push_back(AZ::Vector3(x + std::cos(m_windDir) * m_wind * lean * 0.55f, y + std::sin(m_windDir) * m_wind * lean * 0.55f, z - 0.55f));
        }
        // a blizzard (Dec 5): the heaviest snow comes thicker (up to 2.5x the flakes), and in its wind each flake is a
        // streak blown along (what the eye sees of a flake crossing in a frame), with a dense swirl right round you
        const float heavy = AZStd::clamp((m_snow - 0.8f) / 0.2f, 0.0f, 1.0f);
        const float blow = AZStd::max(0.0f, m_wind - 6.0f) * 0.014f;      // m of streak per m/s over a breeze
        const float bx = std::cos(m_windDir) * blow, by = std::sin(m_windDir) * blow;
        const int snow = int(m_snow * 6000.0f * m_amount * (1.0f + 1.5f * heavy));
        for (int i = 0; i < snow; ++i)
        {
            float x, y, z;
            place(unsigned(i) + 100000u, 1.1f, 0.9f * m_wind, x, y, z);   // snow drifts with the wind
            // a flake wanders as it falls
            const float wob = std::sin(float(time) * 1.7f + float(i)) * 0.25f;
            x += wob;
            y += std::cos(float(time) * 1.3f + float(i) * 0.7f) * 0.2f;
            lines.push_back(AZ::Vector3(x, y, z));
            lines.push_back(AZ::Vector3(x + 0.03f + bx, y + 0.02f + by, z - 0.03f - blow * 0.15f));
        }
        const int swirl = int(heavy * 3000.0f * m_amount);
        for (int i = 0; i < swirl; ++i)
        {
            // a box 30 ft round the camera, the flakes racing through it on the wind and eddying
            const float s2 = 9.0f, h2 = 6.0f;
            const float hx = Hash(unsigned(i) * 5u + 900001u) * s2, hy = Hash(unsigned(i) * 5u + 900002u) * s2, hz = Hash(unsigned(i) * 5u + 900003u) * h2;
            const float run = float(time) * m_wind * 0.95f;
            const float x = camera.GetX() - s2 * 0.5f + std::fmod(std::fmod(hx + run * std::cos(m_windDir) - camera.GetX(), s2) + s2, s2)
                          + std::sin(float(time) * 2.3f + float(i)) * 0.4f;
            const float y = camera.GetY() - s2 * 0.5f + std::fmod(std::fmod(hy + run * std::sin(m_windDir) - camera.GetY(), s2) + s2, s2)
                          + std::cos(float(time) * 1.9f + float(i) * 0.6f) * 0.4f;
            const float z = camera.GetZ() + h2 * 0.5f - std::fmod(hz + float(time) * 1.4f, h2);
            lines.push_back(AZ::Vector3(x, y, z));
            lines.push_back(AZ::Vector3(x + bx * 1.4f, y + by * 1.4f, z - 0.05f));
        }
        if (lines.empty()) return;
        const AZ::Color colour = m_snow > m_rain ? AZ::Color(0.95f, 0.96f, 1.0f, 0.85f) : AZ::Color(0.7f, 0.74f, 0.8f, 0.28f);
        AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
        args.m_verts = lines.data();
        args.m_vertCount = uint32_t(lines.size());
        args.m_colors = &colour;
        args.m_colorCount = 1;
        args.m_size = m_snow > m_rain ? 3 : 1;
        args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Translucent;
        args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::On;
        args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::Off;
        draw->DrawLines(args);
    }

    void Weather::DrawScreen(AZ::RPI::Scene* scene, float aspect, double time, float speed)
    {
        const float dt = m_lastScreen < 0 ? 0.0f : AZStd::min(float(time - m_lastScreen), 0.1f);
        m_lastScreen = time;
        // frost grows over a couple of minutes of snow, and thaws over a few once it stops
        m_frost = m_snow > 0.2f ? AZStd::min(1.0f, m_frost + dt * m_snow / 120.0f) : AZStd::max(0.0f, m_frost - dt / 240.0f);
        if (!scene || ((!m_lens || (m_rain < 0.02f && m_frost < 0.02f)) && m_flash < 0.01f)) return;
        AZ::RPI::AuxGeomDrawPtr draw = AZ::RPI::AuxGeomFeatureProcessorInterface::GetDrawQueueForScene(scene);
        if (!draw) return;
        AZStd::vector<AZ::Vector3> verts;
        AZStd::vector<AZ::Color> colours;
        // a lightning flash: the whole scene lit blue-white for a moment, flickering (a strike is several strokes)
        if (m_flash > 0.01f)
        {
            const float flicker = m_flash * (0.6f + 0.4f * float(std::sin(time * 60.0)));
            const AZ::Color c(0.85f, 0.88f, 1.0f, AZ::GetClamp(flicker * 0.55f, 0.0f, 0.6f));
            verts.push_back(AZ::Vector3(0, 0, 0)); verts.push_back(AZ::Vector3(1, 0, 0)); verts.push_back(AZ::Vector3(1, 1, 0));
            verts.push_back(AZ::Vector3(0, 0, 0)); verts.push_back(AZ::Vector3(1, 1, 0)); verts.push_back(AZ::Vector3(0, 1, 0));
            for (int k = 0; k < 6; ++k) colours.push_back(c);
        }
        // screen units: y 0..1 down, x 0..1 across; circles are made round with the aspect
        auto tri = [&](float ax, float ay, float bx, float by, float cx, float cy, const AZ::Color& ca, const AZ::Color& cb, const AZ::Color& cc)
        {
            verts.push_back(AZ::Vector3(ax, ay, 0)); verts.push_back(AZ::Vector3(bx, by, 0)); verts.push_back(AZ::Vector3(cx, cy, 0));
            colours.push_back(ca); colours.push_back(cb); colours.push_back(cc);
        };
        auto blob = [&](float x, float y, float r, const AZ::Color& middle, const AZ::Color& rim, float stretch)
        {
            const int n = 14;
            for (int k = 0; k < n; ++k)
            {
                const float a = 6.2831853f * k / n, b = 6.2831853f * (k + 1) / n;
                tri(x, y, x + std::cos(a) * r / aspect, y + std::sin(a) * r * (std::sin(a) > 0 ? stretch : 1.0f),
                    x + std::cos(b) * r / aspect, y + std::sin(b) * r * (std::sin(b) > 0 ? stretch : 1.0f), middle, rim, rim);
            }
        };
        // rain on the lens: a drop lands at a random spot, sits a few seconds, then runs down (quicker as the train goes
        // faster, and blown back across the screen at speed), and fades; a bright edge and a darker middle like a lens
        if (m_rain > 0.02f)
        {
            const int drops = int(m_rain * 70.0f);
            for (int i = 0; i < drops; ++i)
            {
                const float life = 4.0f + Hash(unsigned(i) * 7u + 1u) * 5.0f;
                const float born = Hash(unsigned(i) * 7u + 2u) * life;
                const float age = std::fmod(float(time) + born, life);
                const unsigned cycle = unsigned((float(time) + born) / life);
                const float x = Hash(unsigned(i) * 131u + cycle * 7919u);
                const float y0 = Hash(unsigned(i) * 151u + cycle * 104729u) * 0.9f;
                const float r = 0.004f + Hash(unsigned(i) * 17u + cycle) * 0.011f;
                const float sit = 1.5f;
                const float run = AZStd::max(0.0f, age - sit);
                const float y = y0 + run * run * (0.02f + speed * 0.004f);
                const float xs = x - run * speed * 0.004f;
                const float fade = AZStd::min(1.0f, (life - age) / 1.0f) * AZStd::min(1.0f, age / 0.1f);
                if (y > 1.05f || xs < -0.05f) continue;
                blob(xs, y, r, AZ::Color(0.55f, 0.6f, 0.66f, 0.10f * fade), AZ::Color(0.9f, 0.93f, 1.0f, 0.38f * fade), run > 0 ? 1.6f : 1.0f);
                if (run > 0.2f)   // the wet trail it leaves
                {
                    const float w = r * 0.35f / aspect;
                    tri(xs - w, y, xs + w, y, x, y0, AZ::Color(0.8f, 0.85f, 0.9f, 0.10f * fade), AZ::Color(0.8f, 0.85f, 0.9f, 0.10f * fade), AZ::Color(0.8f, 0.85f, 0.9f, 0.0f));
                }
            }
        }
        // frost: white creeping in from the edges, thickest in the corners, with ragged ice feathers
        if (m_frost > 0.02f)
        {
            const AZ::Color ice(0.86f, 0.92f, 0.97f, 0.55f * m_frost), clear(0.86f, 0.92f, 0.97f, 0.0f);
            const float depth = 0.05f + 0.13f * m_frost;
            const int steps = 40;
            for (int k = 0; k < steps; ++k)
            {
                // round all four edges; how far in it reaches wanders (feathers), more at the corners
                const float a = float(k) / steps, b = float(k + 1) / steps;
                auto reach = [&](float t, unsigned side) { return depth * (0.6f + 0.8f * Hash(unsigned(t * 997.0f) + side * 31u)) * (1.0f + 1.5f * std::pow(std::fabs(t - 0.5f) * 2.0f, 4.0f)); };
                const float ra = reach(a, 1u), rb = reach(b, 1u), rc = reach(a, 2u), rd = reach(b, 2u);
                tri(a, 0, b, 0, b, rb, ice, ice, clear); tri(a, 0, b, rb, a, ra, ice, clear, clear);           // top
                tri(a, 1, a, 1 - rc, b, 1 - rd, ice, clear, clear); tri(a, 1, b, 1 - rd, b, 1, ice, clear, ice);   // bottom
                const float re = reach(a, 3u) / aspect, rf = reach(b, 3u) / aspect, rg = reach(a, 4u) / aspect, rh = reach(b, 4u) / aspect;
                tri(0, a, re, a, rf, b, ice, clear, clear); tri(0, a, rf, b, 0, b, ice, clear, ice);              // left
                tri(1, a, 1, b, 1 - rh, b, ice, ice, clear); tri(1, a, 1 - rh, b, 1 - rg, a, ice, clear, clear);   // right
            }
        }
        if (verts.empty()) return;
        AZ::RPI::AuxGeomDraw::AuxGeomDynamicDrawArguments args;
        args.m_verts = verts.data();
        args.m_vertCount = uint32_t(verts.size());
        args.m_colors = colours.data();
        args.m_colorCount = uint32_t(colours.size());
        args.m_opacityType = AZ::RPI::AuxGeomDraw::OpacityType::Translucent;
        args.m_depthTest = AZ::RPI::AuxGeomDraw::DepthTest::Off;
        args.m_depthWrite = AZ::RPI::AuxGeomDraw::DepthWrite::Off;
        args.m_viewProjectionOverrideIndex = draw->GetOrAdd2DViewProjOverride();
        draw->DrawTriangles(args);
    }

    AZStd::string Weather::Describe() const
    {
        return AZStd::string::format("%s%s (cloud %.0f%%, fog %.0f%%, rain %.0f%%, snow %.0f%%), %.1f in of snow lying, ground %.0f%% wet, streams %.1f ft (gullies) and %.1f ft (rivers) up, ground water %.0f%%, lake %+.1f ft, wind %.0f mph, %.0f F, lake ice %.1f in%s%s", Name(m_want),
            m_autoMinutes > 0 ? ", changing by itself" : "", m_cloud * 100, m_fog * 100, m_rain * 100, m_snow * 100, m_snowDepth * 39.37f, m_wet * 100, m_flood * 3.281f, m_floodRiver * 3.281f * 36.0f, m_groundwater * 100.0f, m_lake * 3.281f, m_wind * 2.237f, m_temp * 1.8f + 32.0f, m_ice * 39.37f,
            m_valleyFog > 0.1f ? AZStd::string::format(", fog in the valleys (%.0f%%)", m_valleyFog * 100.0f).c_str() : "",
            WetRail() ? (m_rain > 0.3f || m_snow > 0.3f ? ", rails wet" : (m_temp < 0.0f ? ", frost on the rails" : ", dew on the rails")) : "");
    }
}
