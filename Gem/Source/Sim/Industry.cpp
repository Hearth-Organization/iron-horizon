#include "Industry.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    namespace
    {
        bool Wants(const Industry& industry, const Train::Car& car)
        {
            if (!car.spec.bulk || car.spec.capacity <= 0) return false;
            return industry.ships ? car.spec.loadMass < car.spec.capacity - 1.0 : car.spec.loadMass > 1.0;
        }
    }

    Spotting Work(Industry& industry, Train& train, double dt)
    {
        // the quarry crushes into its pile (till it's full); the plant uses from its bins (while it has some)
        if (industry.ships) industry.stock = std::min(industry.capacity, industry.stock + industry.make * dt);
        else industry.stock = std::max(0.0, industry.stock - industry.make * dt);
        Spotting out;
        auto& cars = train.Cars();
        for (size_t i = 0; i < cars.size(); ++i)
        {
            Train::Car& car = cars[i];
            if (std::fabs(car.position - industry.spot) > 1.5 || std::fabs(car.speed) > 0.05 || !Wants(industry, car)) continue;
            double amount = industry.rate * dt;
            if (industry.ships)
            {
                amount = std::min({amount, industry.stock, car.spec.capacity - car.spec.loadMass});
                car.spec.loadMass += amount;
                industry.stock -= amount;
                out.done = car.spec.loadMass >= car.spec.capacity - 1.0;
            }
            else
            {
                amount = std::min({amount, car.spec.loadMass, industry.capacity - industry.stock});
                car.spec.loadMass -= amount;
                industry.stock += amount;
                out.done = car.spec.loadMass <= 1.0;
            }
            out.car = int(i);
            out.moved = amount;
            break;
        }
        return out;
    }

    double NextSpot(const Industry& industry, const Train& train)
    {
        const auto& cars = train.Cars();
        for (const Train::Car& car : cars)
        {
            if (!Wants(industry, car)) continue;
            // stand the train so this car's middle is at the spot
            return train.HeadPosition() + (industry.spot - car.position);
        }
        return -1.0e9;
    }
}
