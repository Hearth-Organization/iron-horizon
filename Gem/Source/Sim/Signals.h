#pragma once
// Iron Horizon: automatic block signals and an AI driver that obeys them, plain C++ (no engine headers).
//
// The main line is split into blocks, a signal at the start of each. Like US automatic block signaling (ABS),
// three aspects: Clear (green, the next two blocks are empty), Approach (yellow, the next block is empty but the one
// after isn't: be ready to stop at the next signal) and Stop (red, a train is in the block ahead). For now trains run
// one way along the line (increasing distance); signals for both directions come with meets on the sidings.

#include "Train.h"

#include <vector>

namespace IronHorizon::Sim
{
    enum class Aspect { Stop, Approach, Clear };

    class SignalSystem
    {
    public:
        // Signals at these distances along the route (sorted), the last block running to the end of the line.
        SignalSystem(const Track& track, std::vector<double> positions);

        // Signals every `spacing` metres, and one just before each siding's points (the home signal).
        static std::vector<double> Layout(double length, double spacing, const std::vector<double>& homes);

        void Update(const std::vector<const Train*>& trains);
        int Count() const { return int(m_at.size()); }
        double At(int i) const { return m_at[i]; }
        Aspect AspectOf(int i) const { return m_aspect[i]; }
        bool Occupied(int block) const { return m_occupied[block]; }
        // The first signal ahead of this distance, or -1.
        int Next(double position) const;

    private:
        const Track& m_track;
        std::vector<double> m_at;
        std::vector<Aspect> m_aspect;
        std::vector<bool> m_occupied;
    };

    // A careful engineer who runs to the speed limit and obeys the signals: slows to 30 mph on an Approach, so it can
    // stop at the next signal, and brakes to a stop short of a Stop signal, never passing it.
    class AutoDriver
    {
    public:
        Controls Drive(const Train& train, const SignalSystem& signals, double speedLimit, double dt);
        // The same, from what the engineer can see: the next signal (how far, what it shows, which one) and the one
        // after it. nextDistance < 0: no signal ahead.
        Controls DriveTo(const Train& train, double nextDistance, Aspect next, double afterDistance, Aspect after,
                         double nextId, double speedLimit, double dt);
        double TargetSpeed() const { return m_target; }

    private:
        EasyDriver m_easy;
        double m_target = 0;
        double m_brake = 0;
        double m_lastNext = -1e9;
        Aspect m_lastSeen = Aspect::Clear;  // what the signal ahead showed as the train came up to it
        bool m_restricted = false;  // passed a yellow: 30 mph until the next signal
    };
}
