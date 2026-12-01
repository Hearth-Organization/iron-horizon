#include "Steam.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    namespace
    {
        constexpr double PsiToPa = 6894.76;
        constexpr double PsiPerKg = 0.045;        // how far boiler pressure moves for each kg of steam made or used
        constexpr double ClearanceShare = 0.08;   // steam lost to the cylinder clearance each stroke

        double Approach(double value, double target, double rate, double dt)
        {
            const double step = rate * dt;
            return value < target ? std::min(target, value + step) : std::max(target, value - step);
        }

        // Steam density, saturated, against gauge pressure (kg/m³): about 10.5 at 290 psi.
        double SteamDensity(double psi) { return 0.034 * (std::max(psi, 0.0) + 14.7); }

        // Mean effective pressure as a share of steam chest pressure for a cut-off: steam for that part of the
        // stroke, expanding for the rest, never more than the 85% of the rated-tractive-effort rule.
        double MepShare(double cutoff)
        {
            const double c = std::clamp(std::fabs(cutoff), 0.10, 0.75);
            return std::min(0.85, c * (1.0 + std::log(1.0 / c)) * 0.88);
        }
    }

    SteamEngine::SteamEngine(const SteamSpec& spec)
        : m_spec(spec)
        , m_tenderWater(spec.tenderWater)
        , m_tenderCoal(spec.tenderCoal)
    {
    }

    double SteamEngine::StartingEffort() const
    {
        const double d = m_spec.cylinderBore;
        return m_spec.engines * 0.85 * m_spec.maxPressure * PsiToPa * d * d * m_spec.stroke / m_spec.driverDiameter;
    }

    double SteamEngine::Step(double dt, const SteamControls& c, double speed)
    {
        const SteamSpec& s = m_spec;
        if (m_dead)
        {
            // The fusible plug has gone: the fire is out, the boiler loses its steam.
            m_fire = Approach(m_fire, 0.0, 0.05, dt);
            m_pressure = Approach(m_pressure, 0.0, 4.0, dt);
            m_chest = std::min(m_chest, m_pressure);
            m_safety = false;
            m_use = 0;
            return 0.0;
        }

        // The fireman: works the fire to hold the pressure just under the safety valves, and keeps the glass up.
        double firing = c.firing;
        bool injector = c.injector;
        if (c.autoFireman)
        {
            const double demand = m_use / s.evaporation;
            firing = std::clamp(0.30 + (s.maxPressure - 12.0 - m_pressure) / 50.0 + demand * 0.7, 0.12, 1.0);
            if (m_glass < 68.0) m_fireInjector = true;
            if (m_glass > 80.0) m_fireInjector = false;
            injector = m_fireInjector;
        }

        // The fire comes up slowly and dies down slower; no coal, no fire.
        if (m_tenderCoal <= 0) firing = 0;
        m_fire = Approach(m_fire, firing, firing > m_fire ? 1.0 / 45.0 : 1.0 / 90.0, dt);
        const double made = s.evaporation * m_fire;            // kg/s of steam
        m_tenderCoal = std::max(0.0, m_tenderCoal - made * s.coalPerSteam * dt);

        // Steam to the cylinders: the chest follows the regulator; each turn of the drivers fills each cylinder
        // twice (double acting) for the cut-off share of the stroke.
        const double chestWanted = m_pressure * std::pow(std::clamp(c.regulator, 0.0, 1.0), 0.6);
        m_chest = Approach(m_chest, chestWanted, 120.0, dt);
        const double revs = std::fabs(speed) / (M_PI * s.driverDiameter);
        const double fill = M_PI / 4 * s.cylinderBore * s.cylinderBore * s.stroke * (std::fabs(c.cutoff) + ClearanceShare);
        m_use = revs * 4.0 * s.engines * fill * SteamDensity(m_chest) * (c.cylinderCocks ? 1.15 : 1.0);
        if (c.regulator <= 0.001) m_use = 0;

        // The injector: water from the tender into the boiler, cooling it a little.
        double injected = 0;
        if (injector && m_tenderWater > 0)
        {
            injected = std::min(s.injectorRate, m_tenderWater / std::max(dt, 1e-6));
            m_tenderWater = std::max(0.0, m_tenderWater - injected * dt);
        }

        // The boiler: pressure from what's made against what's used; the safety valves hold the top.
        m_pressure += (made - m_use - injected * 0.12) * PsiPerKg * dt;
        m_safety = m_pressure >= s.maxPressure - 0.5 && made > m_use;
        m_pressure = std::clamp(m_pressure, 0.0, s.maxPressure);
        m_chest = std::min(m_chest, m_pressure);

        // The water glass: down as it boils, up with the injector. Too low and the crown sheet is bare.
        m_glass = std::clamp(m_glass + (injected - made) / s.boilerWater * 100.0 * dt, 0.0, 100.0);
        if (m_glass < 5.0)
        {
            m_dead = true;
            return 0.0;
        }

        // Tractive effort: chest pressure through the cylinders, falling off with speed as the steam can't get in
        // and out fast enough.
        if (c.regulator <= 0.001 || std::fabs(c.cutoff) < 0.05)
        {
            return 0.0;
        }
        const double d = s.cylinderBore;
        const double slowing = 1.0 / (1.0 + std::pow(std::fabs(speed) / 24.0, 1.7));
        double effort = s.engines * m_chest * PsiToPa * MepShare(c.cutoff) * slowing * d * d * s.stroke / s.driverDiameter;
        if (c.cylinderCocks) effort *= 0.9;
        return c.cutoff > 0 ? effort : -effort;
    }
}
