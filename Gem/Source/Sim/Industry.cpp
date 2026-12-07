#include "Industry.h"
#include "Economy.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    namespace
    {
        bool Wants(const Industry& industry, const Train::Car& car)
        {
            if (car.spec.capacity <= 0) return false;
            if (industry.cargo < 0)
            {
                if (!car.spec.bulk) return false;
                return industry.ships ? car.spec.loadMass < car.spec.capacity - 1.0 : car.spec.loadMass > 1.0;
            }
            const Cargo c = Cargo(industry.cargo);
            if (industry.ships)
                return Carries(car.spec.kind, c) && car.spec.loadMass < car.spec.capacity - 1.0 &&
                       (car.spec.loadMass <= 1.0 || car.spec.cargo == industry.cargo);
            return car.spec.cargo == industry.cargo && car.spec.loadMass > 1.0;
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
            const bool flood = industry.flood && industry.ships;
            // a flood loadout fills the car while any of its inside is under the chute (its ends' 1 m walls aside), the
            // train creeping (up to about 1.3 mph); otherwise the car stands with its middle within 1.5 m of the spot
            const double inside = std::max(1.0, car.spec.length * 0.5 - 1.0);
            if (std::fabs(car.position - industry.spot) > (flood ? inside : 1.5) || std::fabs(car.speed) > (flood ? 0.6 : 0.05) ||
                !Wants(industry, car))
                continue;
            double amount = industry.rate * dt;
            if (flood) amount = std::max(amount, car.spec.capacity * std::fabs(car.speed) * dt / (2.0 * inside) * 1.08);
            if (industry.ships)
            {
                amount = std::min({amount, industry.stock, car.spec.capacity - car.spec.loadMass});
                if (car.spec.loadMass <= 1.0 && amount > 0 && industry.cargo >= 0)
                {
                    car.spec.cargo = industry.cargo;
                    car.spec.loadedX = industry.x; car.spec.loadedY = industry.y; car.spec.loadedAt = industry.clock;
                }
                car.spec.loadMass += amount;
                industry.stock -= amount;
                out.done = car.spec.loadMass >= car.spec.capacity - 1.0;
            }
            else
            {
                amount = std::min({amount, car.spec.loadMass, industry.capacity - industry.stock});
                out.fromX = car.spec.loadedX; out.fromY = car.spec.loadedY; out.loadedAt = car.spec.loadedAt;
                car.spec.loadMass -= amount;
                industry.stock += amount;
                out.done = car.spec.loadMass <= 1.0;
                if (out.done && industry.cargo >= 0) { car.spec.loadMass = 0; car.spec.cargo = -1; }
            }
            out.car = int(i);
            out.moved = amount;
            out.cargo = industry.cargo;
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
