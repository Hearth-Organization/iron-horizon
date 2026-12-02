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
        // a rod: where its crank pin sits from the axle when the model stands (x along, z up). It circles with the
        // wheels (wheelRadius is the driver it rides on), so the rod moves round with them and stays level.
        AZ::Vector3 crank = AZ::Vector3::CreateZero();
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
