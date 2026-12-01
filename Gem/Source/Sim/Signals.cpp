#include "Signals.h"
#include "Track.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    SignalSystem::SignalSystem(const Track& track, std::vector<double> positions)
        : m_track(track)
        , m_at(std::move(positions))
    {
        std::sort(m_at.begin(), m_at.end());
        m_aspect.assign(m_at.size(), Aspect::Clear);
        m_occupied.assign(m_at.size(), false);
    }

    std::vector<double> SignalSystem::Layout(double length, double spacing, const std::vector<double>& homes)
    {
        std::vector<double> at;
        for (double s = spacing; s < length - 200.0; s += spacing)
        {
            at.push_back(s);
        }
        for (double home : homes)
        {
            const double h = home - 60.0;  // the home signal stands a little before the points
            // an automatic signal too close to the home signal makes a uselessly short block: drop it
            at.erase(std::remove_if(at.begin(), at.end(), [h, spacing](double s) { return std::fabs(s - h) < spacing * 0.4; }), at.end());
            at.push_back(h);
        }
        std::sort(at.begin(), at.end());
        return at;
    }

    void SignalSystem::Update(const std::vector<const Train*>& trains)
    {
        const size_t n = m_at.size();
        std::fill(m_occupied.begin(), m_occupied.end(), false);
        auto blockOf = [this](double s) -> int
        {
            const auto it = std::upper_bound(m_at.begin(), m_at.end(), s);
            return int(it - m_at.begin()) - 1;  // -1: before the first signal
        };
        for (const Train* train : trains)
        {
            for (const Train::Car& car : train->Cars())
            {
                const int a = blockOf(car.position - car.spec.length * 0.5);
                const int b = blockOf(car.position + car.spec.length * 0.5);
                for (int k = std::max(a, 0); k <= b && k < int(n); ++k)
                {
                    m_occupied[k] = true;
                }
            }
        }
        for (size_t i = 0; i < n; ++i)
        {
            if (m_occupied[i]) m_aspect[i] = Aspect::Stop;
            else if (i + 1 < n && m_occupied[i + 1]) m_aspect[i] = Aspect::Approach;
            else m_aspect[i] = Aspect::Clear;
        }
    }

    int SignalSystem::Next(double position) const
    {
        const auto it = std::upper_bound(m_at.begin(), m_at.end(), position);
        return it == m_at.end() ? -1 : int(it - m_at.begin());
    }

    Controls AutoDriver::Drive(const Train& train, const SignalSystem& signals, double speedLimit, double dt)
    {
        constexpr double Decel = 0.12;       // m/s² it plans to stop with: gentle, for a heavy freight train
        constexpr double Reaction = 8.0;     // s for the brakes to set down the train
        constexpr double StopShort = 45.0;   // m short of a red signal
        constexpr double Restricted = 13.4;  // 30 mph after a yellow
        const double head = train.HeadPosition();
        const double v = std::fabs(train.Speed());
        auto stopAt = [&](double where)
        {
            const double room = where - StopShort - head - v * Reaction;
            return room <= 0 ? 0.0 : std::sqrt(2.0 * Decel * room);
        };
        const int next = signals.Next(head + 1.0);
        if (next != m_lastNext)
        {
            // just passed a signal: remember whether it was yellow
            m_restricted = m_lastNext >= 0 && next == m_lastNext + 1 && m_lastSeen != Aspect::Clear;
            m_lastNext = next;
        }
        if (next >= 0)
        {
            m_lastSeen = signals.AspectOf(next);
        }
        double target = speedLimit;
        if (m_restricted) target = std::min(target, Restricted);
        if (next >= 0)
        {
            const Aspect aspect = signals.AspectOf(next);
            if (aspect == Aspect::Stop)
            {
                target = std::min(target, stopAt(signals.At(next)));
            }
            else if (aspect == Aspect::Approach)
            {
                target = std::min(target, std::max(Restricted, stopAt(signals.At(next)) ));
                if (next + 1 < signals.Count())
                {
                    target = std::min(target, std::max(stopAt(signals.At(next + 1)), 0.0));
                }
            }
            else if (m_restricted && aspect == Aspect::Clear)
            {
                // the signal ahead has cleared: carry on at 30 mph to it, then back up to speed
            }
        }
        m_target = target;
        // Freight air brakes can't be eased off a little: set enough to get down to the target, then release
        // all of it once comfortably under. Hold the train once stopped.
        const double over = v - target;
        if (target < 0.3 && v < 0.5)
        {
            m_brake = std::max(m_brake, 0.5);
        }
        else if (over > 0.4)
        {
            m_brake = std::max(m_brake, std::clamp(0.3 + over * 0.15, 0.3, 1.0));
        }
        else if (v < target - 1.5)
        {
            m_brake = 0;
        }
        (void)dt;
        return m_easy.Drive(train, target, m_brake, dt);
    }
}
