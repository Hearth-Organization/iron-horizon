#pragma once
// Iron Horizon: a steam locomotive's boiler, fire, cylinders and tender, plain C++ (no engine headers).
//
// Our own giant 4-8-8-4 articulated freight engine (in the class of the biggest American steam): two engines (four
// cylinders) under one huge boiler, a twelve-wheel tender. What makes steam steam:
//   - the fire makes steam; the boiler holds it as pressure; working hard uses it faster than the fire can make it,
//     so pressure falls; standing with a hot fire it rises until the safety valves lift
//   - the regulator lets steam to the cylinders; the reverser's cut-off sets how much of each stroke takes steam:
//     long cut-off pulls hard but drinks steam, short cut-off is how you run at speed
//   - the boiler's water boils away; the injector puts water back (and cools the boiler a little); too low and the
//     crown sheet is uncovered, the fusible plug melts, and the engine is dead
//   - coal and water come from the tender and run out
// The fireman (on by default) keeps the fire and the water for you; turn him off to do it yourself.
//
// SI units inside; pressures in psi, the water glass in percent, because that's what the gauges show.

namespace IronHorizon::Sim
{
    struct SteamSpec
    {
        int engines = 2;                 // articulated: two sets of cylinders and drivers
        double cylinderBore = 0.610;     // m (24 in)
        double stroke = 0.813;           // m (32 in)
        double driverDiameter = 1.778;   // m (70 in)
        double maxPressure = 290.0;      // psi, where the safety valves lift
        double evaporation = 13.0;       // kg of steam a second the boiler can make, flat out
        double boilerWater = 21000.0;    // kg of water in the boiler at a full glass
        double tenderWater = 94600.0;    // kg (25,000 US gallons)
        double tenderCoal = 28000.0;     // kg
        double coalPerSteam = 0.14;      // kg of coal for each kg of steam
        double injectorRate = 16.0;      // kg of water a second
        double driverWeightShare = 0.70; // of the engine's weight, on the driving wheels
    };

    struct SteamControls
    {
        double regulator = 0;            // 0..1, the throttle
        double cutoff = 0;               // -0.75 .. +0.75: reverser, forward or back, and how much of the stroke
        double firing = 0.5;             // 0..1, how hard the fire is worked (stoker and blower)
        bool injector = false;
        bool autoFireman = true;         // the fireman keeps the fire and the water
        bool whistle = false;
        bool cylinderCocks = false;      // open to clear water when starting (loses steam)
    };

    class SteamEngine
    {
    public:
        explicit SteamEngine(const SteamSpec& spec = {});

        // Moves the boiler on by dt at this speed (m/s along the track); returns the tractive effort in newtons
        // (signed with the reverser).
        double Step(double dt, const SteamControls& controls, double speed);

        // the gauges
        double BoilerPressure() const { return m_pressure; }      // psi
        double SteamChest() const { return m_chest; }             // psi
        double WaterGlass() const { return m_glass; }             // percent
        double FireHeat() const { return m_fire; }                // 0..1
        double TenderWater() const { return m_tenderWater; }      // kg
        double TenderCoal() const { return m_tenderCoal; }        // kg
        bool SafetyValves() const { return m_safety; }
        bool LowWater() const { return m_glass < 20.0; }
        bool Dead() const { return m_dead; }                      // the fusible plug went
        double SteamUse() const { return m_use; }                 // kg/s to the cylinders
        double StartingEffort() const;                            // N, rated at 85% of boiler pressure
        const SteamSpec& Spec() const { return m_spec; }

    private:
        SteamSpec m_spec;
        double m_pressure = 270.0, m_chest = 0, m_glass = 75.0, m_fire = 0.55;
        double m_tenderWater, m_tenderCoal;
        double m_use = 0;
        bool m_safety = false, m_dead = false;
        bool m_fireInjector = false;
    };
}
