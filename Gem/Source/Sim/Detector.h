#pragma once
// Iron Horizon: wayside defect detectors (Dec 4, track plan step 3). A US main line has one every 15 to 30 miles:
// scanners on the ties read each passing axle's bearings and wheels for heat, paddles between the rails catch anything
// dragging, and when the train's last axle has passed, the detector reads its findings to the crew over the radio:
// "Iron Horizon detector, milepost 8.2. No defects. Total axles 312. Train speed 48." A wheel whose car has its
// handbrake on (a car left braked and hauled) runs hot and is called out by its axle number, counted from the head end.
#include <string>
#include <vector>

#include "Train.h"

namespace IronHorizon::Sim
{
    struct DetectorReport
    {
        int axles = 0;
        int mph = 0;
        std::vector<int> hotWheels;     // axle numbers from the head end
        std::string text;               // what the detector says on the radio
    };

    //! What a detector at milepost `milepost` reports for this train passing it at `mph`.
    DetectorReport ScanTrain(const Train& train, double milepost, double mph);

    //! Where the test line's detectors stand (metres along the main): clear of sidings, turnouts and crossings.
    std::vector<double> TestLineDetectors();

    bool TestDetector();   // self-checks (SimTests)
}
