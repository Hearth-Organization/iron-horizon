#pragma once
// Iron Horizon content compatibility, game side: vehicles imported from other train games (Tools/ihcontent) live in
// Assets/Content/<id>/ with a vehicle.json saying what each part is. This reads them, so the game can put each part
// where it belongs (body, trucks that swivel, wheels that turn) and give the physics the vehicle's own numbers.

#include <AzCore/Math/Vector3.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/string/string.h>

#include "../Sim/Train.h"

namespace IronHorizon::Content
{
    struct Part
    {
        AZStd::string part, kind, model, material, truck;
        AZStd::string format = "fbx";   // the model file's kind: fbx (Blender-made) or glb (the drop-in importer)
        AZ::Vector3 pivot = AZ::Vector3::CreateZero();   // where it sits on the vehicle: x forward, y left, z up from the rail
        float wheelRadius = 0;
        float fillDepth = 0;   // a bulk load's surface: how far it sinks into the car from full to empty (m; 0 not a load)
        // a rod: where its crank pin sits from the axle when the model stands (x along, z up). It circles with the
        // wheels (wheelRadius is the driver it rides on), so the rod moves round with them and stays level.
        AZ::Vector3 crank = AZ::Vector3::CreateZero();
        // How a running-gear part moves (all in the vehicle's own coordinates, metres):
        //   "crank" (a rod with a crank and no motion given): rides its crank pin round, staying level;
        //   "link": a main or eccentric rod, one end on a pin going round axle + crank, the other on a guide that keeps
        //           to its height (the crosshead, the expansion link's foot) at guide when the model stands;
        //   "slide": moves along by gain x how far that guided end has moved (crosshead, piston, radius rod, valve rod);
        //   "rock": swings about centre so its point at guide follows that guided end along (an expansion link).
        AZStd::string motion;
        AZ::Vector3 axle = AZ::Vector3::CreateZero(), guide = AZ::Vector3::CreateZero(), centre = AZ::Vector3::CreateZero();
        float gain = 1.0f;
        // the product paths the game spawns
        AZStd::string ModelAsset(const AZStd::string& id) const;
        AZStd::string MaterialAsset(const AZStd::string& id) const;
    };

    struct Vehicle
    {
        bool valid = false;
        AZStd::string id, name, kind, engineType;
        AZStd::string tender;   // a steam engine's own tender, another imported vehicle's id
        double length = 0, mass = 0, wheelRadius = 0, maxPower = 0, maxForce = 0, truckCentres = 0;
        // An articulated engine with no truck parts of its own ("pivots": {"front": x, "rear": x}): the places along it
        // that follow the rails. Parts with "truck": "front" swing with the front one (the 4-8-8-4's front engine).
        bool hasPivots = false;
        float frontPivot = 0, rearPivot = 0;
        AZStd::vector<Part> parts;
        int Wheelsets() const;
    };

    // Assets/Content/<id>/vehicle.json, or an invalid Vehicle.
    Vehicle Load(const AZStd::string& id);
    // Every imported vehicle's id.
    AZStd::vector<AZStd::string> List();

    // The physics' view of it: its own length, weight, power and pull; the rest from our own stock of the same kind.
    Sim::CarSpec CarSpecFor(const Vehicle& vehicle);
    Sim::LocomotiveSpec LocomotiveSpecFor(const Vehicle& vehicle);

    // Cars made from content carry "content:<id>" as their spec name, so the view knows what to draw.
    // Imports anything new in ~/Iron Horizon/Drop trains here, in the background (Tools/ihcontent/dropin.py).
    void StartDropIn();

    inline constexpr const char* Prefix = "content:";
}
