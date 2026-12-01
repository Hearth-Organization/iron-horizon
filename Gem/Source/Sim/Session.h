#pragma once
// Iron Horizon: work to do on the railway, plain C++ (no engine headers).
//
// A job names cars by their numbers and where they have to go: done when every one of them is standing (stopped) in
// the place, set out (not coupled to a locomotive). Picking cars up is the same job seen from the other end: they
// start somewhere else and have to end up here.

#include "Train.h"

#include <string>
#include <vector>

namespace IronHorizon::Sim
{
    struct Job
    {
        std::string text;            // "Set out 4 loaded hoppers at the summit siding"
        std::vector<int> cars;       // car numbers
        double from = 0, to = 0;     // the place, by distance along the line
        bool done = false;
        double doneAt = -1;          // when (s)
    };

    class Session
    {
    public:
        int Add(const Job& job);
        // Looks at every train and cut on the line; marks jobs done.
        void Update(const std::vector<const Train*>& trains, double time);
        const std::vector<Job>& Jobs() const { return m_jobs; }
        int Done() const;

    private:
        std::vector<Job> m_jobs;
    };
}
