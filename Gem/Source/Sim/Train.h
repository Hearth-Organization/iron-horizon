#pragma once
// Iron Horizon: train physics, plain C++ (no engine headers) so it can be tested on its own.
//
// A train is a string of cars along one track, each with its own position and speed, joined by couplers that
// have slack (they stretch and bunch). Every car feels gravity on the grade under it, rolling and air
// resistance, curve resistance and its own brakes. The locomotive adds tractive effort from its throttle, limited
// by adhesion (wheel slip), and a dynamic brake. The air brake is modelled the way it works: the brake pipe runs
// the length of the train, a reduction travels down it car by car, each car's valve sets its brake cylinder
// from its own reservoir, and a release recharges the reservoirs slowly, so braking again too soon has less air.
//
// SI units inside (metres, kilograms, newtons, seconds); pressures in psi because that's what the gauges show.

#include "Steam.h"
#include "Track.h"

#include <memory>
#include <string>
#include <functional>
#include <vector>

namespace IronHorizon::Sim
{
    class Track;

    struct CarSpec
    {
        std::string name;
        double length = 15.5;        // over the couplers, m
        double emptyMass = 30000;    // kg
        double loadMass = 0;         // kg of cargo
        double capacity = 0;         // kg it can carry (0: it carries nothing loose)
        bool bulk = false;           // a hopper: loaded from a chute, emptied through its gates
        int axles = 4;
        double frontalDrag = 1.0;    // Cd x area, m² (the lead unit gets more)
        double brakeRatio = 0.09;    // brake shoe force at full service, as a share of gross rail load (US NBR)
        // what it is and what's aboard (Dec 6, industries): the kind of car ("hopper", "boxcar", "tank car", ...; empty:
        // any bulk car), the cargo in it (Sim::Cargo, -1 none), where it was loaded (map m) and when (game seconds)
        std::string kind;
        int cargo = -1;
        double loadedX = 0, loadedY = 0, loadedAt = 0;
    };

    struct LocomotiveSpec
    {
        double power = 3.20e6;       // W at the rail in notch 8 (a 4,400 hp engine, after the generator and motors)
        double maxTractiveEffort = 850e3; // N starting (about 191,000 lbf, AC traction)
        double adhesionFactor = 1.0; // AC traction's creep control holds the rail better than DC (about 0.9)
        double slipCut = 0.92;       // how much of the grip the slip control keeps once the wheels let go
        //! the sander (Dec 4, realism): a modern diesel's wheel slip control drops sand under the leading wheels by
        //! itself the moment they slip (and the engineer can sand by hand); its boxes hold ~3 tons, and run dry
        bool autoSand = true;
        double sandCapacity = 2700.0;   // kg
        double sandRate = 0.4;          // kg/s while sanding (all the sanders together)
        double dynamicBrakeForce = 400e3; // N at its best speed
        double dynamicBrakePower = 3.0e6; // W it can turn into heat
        double maxAmps = 1300;       // what the load meter reads at full tractive effort
        double loadUpRate = 0.08;    // share of full power the engine can add each second (it revs and loads up)
    };

    enum class Reverser { Reverse = -1, Neutral = 0, Forward = 1 };

    // Everything the driver works in the cab.
    struct Controls
    {
        int throttle = 0;            // 0 (idle) to 8
        Reverser reverser = Reverser::Neutral;
        double trainBrake = 0;       // 0 release, 1 full service (a 26 psi reduction)
        bool emergency = false;      // vents the brake pipe
        double independentBrake = 0; // 0..1, the locomotive's own brakes
        double dynamicBrake = 0;     // 0..1
        bool sand = false;
        bool horn = false, bell = false, headlight = true;
        SteamControls steam;         // on a steam engine: regulator, reverser cut-off, fire, injector
    };

    struct Weather
    {
        bool wetRail = false;
        double windAlong = 0;        // m/s, head wind positive
        //! Water standing over the top of the rail at a spot on the line, given the rail head's position there (m;
        //! negative: the rail head's that far clear),
        //! from the floods and ponds (Dec 4). Empty: none anywhere. Water pushes back on every car standing in it, and
        //! a diesel's traction motors sit low: railroads stop trains once water's over ~3 in above the rail head (the
        //! motors flash over); a steam engine's ash pan and fire go out somewhat deeper.
        std::function<double(const Vec3& railHead)> waterOverRail;
        //! Snow lying on the track bed at a distance along the train's track (m; Dec 4: snow builds up with no limit
        //! while it snows). The lead unit has to shove it aside: it packs ahead of the pilot and pushes back harder the
        //! deeper it is (a few inches is nothing, 3 ft slows a freight, a 10 ft drift stops it); snow on the rail
        //! head is crushed to ice under the wheels and halves the grip. Cars behind run in the cut the lead made.
        std::function<double(double position)> snowOnTrack;
        //! The leaf film on the rail heads at a distance along the train's track, 0 (clean) .. 1 (Dec 4, realism: in
        //! autumn, leaves that fall on the line are crushed by the wheels into a hard, slick film; grip drops from ~0.3
        //! to as little as ~0.05-0.1, so trains slip starting and slide stopping until the rail's sanded or scrubbed).
        std::function<double(double position)> railFilm;
    };
    //! water over the rail head that stops a diesel's traction motors (about 3 in), and a steam engine's fire (about 8 in)
    constexpr double DieselWaterLimit = 0.076, SteamWaterLimit = 0.20;

    class Train
    {
    public:
        struct Car
        {
            CarSpec spec;
            bool isLocomotive = false;
            double water = -1;        // m of water over the rail head where it stands (negative: clear)
            bool drowned = false;     // a locomotive in too deep: its motors (or fire) are out
            double snow = 0;          // m of snow on the track bed where it stands
            double film = 0;          // the leaf film on the rail heads where it stands, 0..1
            LocomotiveSpec loco;
            std::shared_ptr<SteamEngine> steam;  // a steam locomotive's boiler and cylinders (null on a diesel)
            bool isTender = false;
            int id = 0;              // every car has its own number, kept through coupling and uncoupling
            bool handbrake = false;  // set by hand on cars left standing
            double position = 0;     // distance along the track of the car's centre, m
            double speed = 0;        // m/s along the track
            // Air brake
            double brakePipe = 90;   // psi
            double reservoir = 90;   // auxiliary reservoir, psi
            double cylinder = 0;     // brake cylinder, psi
            bool applied = false;
            // Read-outs
            double tractiveEffort = 0, brakeForce = 0, couplerForce = 0;
            double powerShare = 0;   // how far the engine has loaded up, 0..1
            bool slipping = false;
            double sandLeft = -1;      // kg in the sand boxes (a locomotive; -1 until first used: full)
            double sandingFor = 0;     // s the slip control keeps sanding for after a slip
            bool sanding = false;      // sand going down under it now
            double Mass() const { return spec.emptyMass + spec.loadMass; }
        };

        explicit Train(const Track& track);

        // Builds the train front to back with its lead car's centre at headPosition.
        void AddLocomotive(const CarSpec& body, const LocomotiveSpec& loco);
        void AddSteamLocomotive(const CarSpec& engine, const SteamSpec& steam, const CarSpec& tender);
        void AddCar(const CarSpec& car);
        void PlaceAt(double headPosition);
        // Every car rolling at this speed (m/s), for starting a scene already on the move.
        void SetSpeed(double speed) { for (Car& car : m_cars) car.speed = speed; }
        // Uncouples behind car `index` (0 is the front): the cars behind become a train of their own, which it returns.
        // The angle cocks are closed on the train's end; the cut's brake pipe vents, so its brakes go on in
        // emergency and it stays put.
        std::unique_ptr<Train> Uncouple(int index);
        // The same, the cut running on a track of its own (its own route, lined as it was when it was left).
        std::unique_ptr<Train> Uncouple(int index, const Track& cutTrack);
        enum class Coupling { TooFar, Coupled, Hard };
        // Backs onto a cut standing behind: couples if the knuckles meet (within half a metre), at walking speed it's a
        // normal coupling; over 4 mph a hard one (still coupled, but it's a hard hit). The cut's cars join this train
        // (their brakes then charge from the locomotive); `other` is left empty.
        Coupling CoupleBehind(Train& other, bool knucklesMet = false);
        // Hand brakes on every car (for a cut left standing), or off.
        void SetHandbrakes(bool on);
        const Car* FindCar(int id) const;

        // Moves every car by ds along the track (after a switch is thrown behind them and distances change).
        void Shift(double ds) { for (Car& car : m_cars) car.position += ds; }
        double TailPosition() const { return m_cars.empty() ? 0 : m_cars.back().position; }

        // Moves time on by dt seconds (sub-stepped inside for stable couplers).
        void Step(double dt, const Controls& controls, const Weather& weather = {});

        const std::vector<Car>& Cars() const { return m_cars; }
        std::vector<Car>& Cars() { return m_cars; }   // (industries load and unload cars in place)
        double Speed() const { return m_cars.empty() ? 0 : m_cars.front().speed; }  // the lead unit's
        double HeadPosition() const { return m_cars.empty() ? 0 : m_cars.front().position; }
        double TotalMass() const;
        double Amps() const;                 // the lead locomotive's load meter
        double EqualizingReservoir() const { return m_equalizing; }
        double MainReservoir() const { return m_mainReservoir; }
        bool Slipping() const;
        //! sand going down under any locomotive (by hand or by the slip control)
        bool Sanding() const;
        const SteamEngine* Steam() const;    // the lead steam engine, if there is one

    private:
        void SubStep(double dt, const Controls& controls, const Weather& weather);
        void AirBrakes(double dt, const Controls& controls);
        double Adhesion(const Car& car, const Controls& controls, const Weather& weather) const;

        const Track& m_track;
        std::vector<Car> m_cars;
        double m_equalizing = 90;    // the driver's brake valve sets this; the pipe follows it
        double m_mainReservoir = 140;
        static int s_nextId;
    };

    // The easy controls: one speed lever and one brake, the same physics underneath. The lever asks for a speed;
    // this picks the throttle notch and dynamic brake to get there and hold it, like a careful driver would.
    class EasyDriver
    {
    public:
        // targetSpeed m/s (negative = backwards), brake 0..1 maps straight to the train brake.
        Controls Drive(const Train& train, double targetSpeed, double brake, double dt);

    private:
        double m_integral = 0;
        double m_notchHold = 0;
        int m_notch = 0;
        bool m_holding = false;     // holding her back on the train brake down a grade
        double m_holdBrake = 0;
        double m_lastSpeed = 0;
        double m_stopBrake = 0;    // the application when told to stop
        double m_released = 100;   // seconds since the train brake was let off
    };

    // Ready-made rolling stock for the first build (our own designs, no real railroad's).
    CarSpec SixAxleDiesel();
    LocomotiveSpec SixAxleDieselPower();
    CarSpec Boxcar(bool loaded);
    CarSpec CoveredHopper(bool loaded);
    // Our own 4-8-8-4 articulated freight steam engine and its twelve-wheel tender (old era).
    CarSpec ArticulatedSteam();
    SteamSpec ArticulatedSteamSpec();
    CarSpec SteamTender();
}
