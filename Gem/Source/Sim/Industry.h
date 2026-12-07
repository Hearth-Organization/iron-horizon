#pragma once
// Iron Horizon: industries along the line (Dec 4: the first chain, so "Load" has somewhere to go). Plain C++.
//
// A quarry crushes stone into a stockpile and loads it into hoppers through a chute over its siding; a concrete plant
// up the line takes it in, emptying hoppers through their bottom gates into a pit under the track, and uses it up.
// Real rates: a quarry's loadout chute fills a 110-ton hopper in about 4 minutes (~1,650 tons an hour); a pit
// conveyor takes ~6 minutes a car; the quarry crushes ~300 tons an hour; a ready-mix plant uses ~40 tons an hour.
// A car fills (or empties) only while it stands still with its middle under the chute or over the pit, so the train is
// moved a car length at a time (spotting), as at a real loadout.
#include "Train.h"

#include <string>
#include <vector>

namespace IronHorizon::Sim
{
    struct Industry
    {
        std::string name, product;
        bool ships = true;          // true: loads cars (a quarry); false: empties them (a plant)
        double spot = 0;            // m along the track where the chute or pit is (on the same track the train's on)
        double rate = 450.0;        // kg/s through the chute or into the pit
        double stock = 0;           // kg on hand (in the pile, or in the plant's bins)
        double capacity = 0;        // kg the pile or bins hold
        double make = 0;            // kg/s the quarry crushes (shipping) or the plant uses (receiving)
        // the economy's side (Dec 6): the cargo it ships or takes (Sim::Cargo; -1: any bulk load, the first chain), only
        // into or out of cars that carry it (Sim::Carries); where it is (map m) and the game's clock (s), so a car
        // loaded here remembers where and when
        int cargo = -1;
        double x = 0, y = 0, clock = 0;
        // a flood loadout (Dec 7; research: hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-dust):
        // the train keeps moving under the chute (0.1-0.7 mph) and each car fills while its inside passes under it,
        // the delivery matched to the train's speed so it's full as it leaves (a car standing still fills at `rate`)
        bool flood = false;
    };

    //! What an industry did this step to the car under it: -1 none; otherwise the car, and whether it's now full
    //! (shipping) or empty (receiving)
    struct Spotting
    {
        int car = -1; bool done = false; double moved = 0;
        int cargo = -1; double fromX = 0, fromY = 0, loadedAt = 0;   // what was moved, and (unloading) where and when it was loaded
    };

    //! Works one industry for dt seconds: makes or uses its product, and loads or empties the bulk car standing
    //! still with its middle within 1.5 m of the spot. `trackDistance(car)` says where a car's middle is on the
    //! industry's track (m), or a large negative if it's on another track.
    Spotting Work(Industry& industry, Train& train, double dt);

    //! Where to stand the train so the next car needing work is under the spot (its head's position then), or a
    //! large negative if every car is done. Cars are worked from the head end back.
    double NextSpot(const Industry& industry, const Train& train);
}
