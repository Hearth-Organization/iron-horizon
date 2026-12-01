#include "Session.h"

#include <cmath>

namespace IronHorizon::Sim
{
    int Session::Add(const Job& job)
    {
        m_jobs.push_back(job);
        return int(m_jobs.size()) - 1;
    }

    int Session::Done() const
    {
        int n = 0;
        for (const Job& job : m_jobs) n += job.done ? 1 : 0;
        return n;
    }

    void Session::Update(const std::vector<const Train*>& trains, double time)
    {
        for (Job& job : m_jobs)
        {
            if (job.done) continue;
            bool all = !job.cars.empty();
            for (int id : job.cars)
            {
                bool placed = false;
                for (const Train* train : trains)
                {
                    const Train::Car* car = train->FindCar(id);
                    if (!car) continue;
                    bool powered = false;
                    for (const Train::Car& c : train->Cars()) powered = powered || c.isLocomotive;
                    const double half = car->spec.length * 0.5;
                    placed = !powered && std::fabs(car->speed) < 0.05 && car->position - half >= job.from && car->position + half <= job.to;
                }
                all = all && placed;
            }
            if (all)
            {
                job.done = true;
                job.doneAt = time;
            }
        }
    }
}
