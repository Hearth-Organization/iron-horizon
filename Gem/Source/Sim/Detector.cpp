#include "Detector.h"

#include <cmath>
#include <cstdio>

namespace IronHorizon::Sim
{
    DetectorReport ScanTrain(const Train& train, double milepost, double mph)
    {
        DetectorReport r;
        r.mph = int(std::lround(std::fabs(mph)));
        int axle = 0;
        // the cars as the detector meets them: from the head end if the train is moving forward, else from the rear
        const auto& cars = train.Cars();
        const bool forward = train.Speed() >= 0;
        for (size_t k = 0; k < cars.size(); ++k)
        {
            const Train::Car& car = cars[forward ? k : cars.size() - 1 - k];
            for (int a = 0; a < car.spec.axles; ++a)
            {
                ++axle;
                // a hauled car with its handbrake set slides or drags its wheels: they heat up within a few miles
                if (car.handbrake && r.mph >= 5) r.hotWheels.push_back(axle);
            }
        }
        r.axles = axle;
        char buf[256];
        std::snprintf(buf, sizeof buf, "Iron Horizon detector, milepost %.1f. ", milepost);
        r.text = buf;
        if (r.hotWheels.empty())
            r.text += "No defects. ";
        else
        {
            const size_t shown = r.hotWheels.size() > 3 ? 3 : r.hotWheels.size();
            for (size_t i = 0; i < shown; ++i)
            {
                std::snprintf(buf, sizeof buf, "Hot wheel, axle %d. ", r.hotWheels[i]);
                r.text += buf;
            }
            if (r.hotWheels.size() > shown)
            {
                std::snprintf(buf, sizeof buf, "%zu more. ", r.hotWheels.size() - shown);
                r.text += buf;
            }
        }
        std::snprintf(buf, sizeof buf, "Total axles %d. Train speed %d.", r.axles, r.mph);
        r.text += buf;
        return r;
    }

    std::vector<double> TestLineDetectors()
    {
        // miles 6.6 and 16.0 on the climb and descent, 26.4 on the way home: clear of the sidings, crossings and bridges
        return {6.6 * 1609.344, 16.0 * 1609.344, 26.4 * 1609.344};
    }

    bool TestDetector()
    {
        const TrackSpline line({{0, 0, 0}, {1000, 0, 0}, {2000, 0, 0}});
        Train t(line);
        CarSpec loco;
        loco.axles = 6;
        CarSpec car;
        car.axles = 4;
        t.AddLocomotive(loco, LocomotiveSpec{});
        t.AddCar(car);
        t.AddCar(car);
        DetectorReport ok = ScanTrain(t, 8.24, 47.6);
        if (ok.axles != 14 || !ok.hotWheels.empty() || ok.mph != 48) return false;
        if (ok.text != "Iron Horizon detector, milepost 8.2. No defects. Total axles 14. Train speed 48.") return false;
        t.Cars()[2].handbrake = true;                  // the last car's handbrake left on
        DetectorReport hot = ScanTrain(t, 8.24, 40);
        if (hot.hotWheels.size() != 4 || hot.hotWheels.front() != 11) return false;
        if (hot.text.find("Hot wheel, axle 11.") == std::string::npos) return false;
        return true;
    }
}
