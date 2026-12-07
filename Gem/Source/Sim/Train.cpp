#include "Train.h"
#include "Track.h"
#include "SimMath.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    namespace
    {
        constexpr double G = 9.81;
        constexpr double FullServiceReduction = 26.0;  // psi
        constexpr double MinimumReduction = 6.0;       // psi, the smallest application the valve makes
        constexpr double ChargedPipe = 90.0;           // psi, freight brake pipe
        constexpr double CylinderFull = 64.0;          // psi at full service (90 psi charge, 2.5:1 reservoir)
        constexpr double CylinderEmergency = 77.0;     // psi, emergency adds the emergency reservoir
        constexpr double IndependentFull = 72.0;       // psi
        constexpr double CouplerSlack = 0.05;          // m free play each way per coupler
        constexpr double CouplerStiffness = 4.0e6;     // N/m once the slack is taken up (draft gear)
        constexpr double CouplerDamping = 2.0e5;       // N·s/m
        constexpr double StepSize = 1.0 / 400.0;        // s

    }

    int Train::s_nextId = 1;

    Train::Train(const Track& track) : m_track(track) {}

    std::unique_ptr<Train> Train::Uncouple(int index)
    {
        return Uncouple(index, m_track);
    }

    std::unique_ptr<Train> Train::Uncouple(int index, const Track& cutTrack)
    {
        auto cut = std::make_unique<Train>(cutTrack);
        if (index < 0 || index + 1 >= int(m_cars.size())) return cut;
        cut->m_cars.assign(m_cars.begin() + index + 1, m_cars.end());
        m_cars.erase(m_cars.begin() + index + 1, m_cars.end());
        for (Car& car : cut->m_cars)
        {
            car.brakePipe = 0;  // the hose parts: the pipe vents and the brakes go on in emergency
        }
        cut->m_equalizing = 0;
        cut->m_mainReservoir = 0;
        return cut;
    }

    Train::Coupling Train::CoupleBehind(Train& other, bool knucklesMet)
    {
        if (m_cars.empty() || other.m_cars.empty()) return Coupling::TooFar;
        const Car& tail = m_cars.back();
        const Car& head = other.m_cars.front();
        const double gap = (tail.position - tail.spec.length * 0.5) - (head.position + head.spec.length * 0.5);
        if (!knucklesMet && (gap > 0.5 || gap < -2.0)) return Coupling::TooFar;
        const double closing = other.m_cars.front().speed - tail.speed;  // + when they come together
        // momentum shared out across the joined train
        double momentum = 0, mass = 0;
        for (const Car& c : m_cars) { momentum += c.Mass() * c.speed; mass += c.Mass(); }
        for (const Car& c : other.m_cars) { momentum += c.Mass() * c.speed; mass += c.Mass(); }
        const double v = mass > 0 ? momentum / mass : 0;
        double at = tail.position - tail.spec.length * 0.5;
        for (Car c : other.m_cars)
        {
            at -= c.spec.length * 0.5;
            c.position = at;
            at -= c.spec.length * 0.5;
            m_cars.push_back(c);
        }
        for (Car& c : m_cars) c.speed = v;
        other.m_cars.clear();
        return std::fabs(closing) > 1.79 ? Coupling::Hard : Coupling::Coupled;
    }

    void Train::SetHandbrakes(bool on)
    {
        for (Car& car : m_cars) car.handbrake = on;
    }

    const Train::Car* Train::FindCar(int id) const
    {
        for (const Car& car : m_cars)
            if (car.id == id) return &car;
        return nullptr;
    }

    void Train::AddLocomotive(const CarSpec& body, const LocomotiveSpec& loco)
    {
        Car car;
        car.spec = body;
        car.isLocomotive = true;
        car.loco = loco;
        car.id = s_nextId++;
        m_cars.push_back(car);
    }

    void Train::AddSteamLocomotive(const CarSpec& engine, const SteamSpec& steam, const CarSpec& tender)
    {
        Car car;
        car.spec = engine;
        car.isLocomotive = true;
        car.steam = std::make_shared<SteamEngine>(steam);
        car.loco.maxAmps = 0;
        car.id = s_nextId++;
        m_cars.push_back(car);
        Car t;
        t.spec = tender;
        t.id = s_nextId++;
        t.isTender = true;
        t.spec.loadMass = steam.tenderWater + steam.tenderCoal;
        m_cars.push_back(t);
    }

    const SteamEngine* Train::Steam() const
    {
        for (const Car& car : m_cars)
        {
            if (car.steam) return car.steam.get();
        }
        return nullptr;
    }

    void Train::AddCar(const CarSpec& spec)
    {
        Car car;
        car.spec = spec;
        car.id = s_nextId++;
        m_cars.push_back(car);
    }

    void Train::PlaceAt(double headPosition)
    {
        double position = headPosition;
        for (size_t i = 0; i < m_cars.size(); ++i)
        {
            if (i > 0)
            {
                position -= (m_cars[i - 1].spec.length + m_cars[i].spec.length) * 0.5;
            }
            m_cars[i].position = position;
            m_cars[i].speed = 0;
        }
    }

    double Train::TotalMass() const
    {
        double mass = 0;
        for (const Car& car : m_cars) mass += car.Mass();
        return mass;
    }

    double Train::Amps() const
    {
        for (const Car& car : m_cars)
        {
            if (car.isLocomotive && !car.steam)
            {
                return car.tractiveEffort / car.loco.maxTractiveEffort * car.loco.maxAmps;
            }
        }
        return 0;
    }

    bool Train::Sanding() const
    {
        for (const Car& car : m_cars)
        {
            if (car.isLocomotive && car.sanding) return true;
        }
        return false;
    }

    bool Train::Slipping() const
    {
        for (const Car& car : m_cars)
        {
            if (car.isLocomotive && car.slipping) return true;
        }
        return false;
    }

    double Train::Adhesion(const Car& car, const Controls& controls, const Weather& weather) const
    {
        // Curtius-Kniffler: grip falls off with speed. Wet rail loses about a third; sand gives most of it back.
        const double kmh = std::fabs(car.speed) * 3.6;
        double mu = (car.isLocomotive ? car.loco.adhesionFactor : 0.9) * (0.161 + 7.5 / (kmh + 44.0));
        if (weather.wetRail) mu *= 0.65;
        if (car.snow > 0.15) mu *= 0.55;   // snow over the rail head, crushed to ice under the wheels
        // leaf film: grip down to about a third of clean rail, a fifth when damp (drizzle, dew: the slickest of all).
        // Sand under a locomotive's wheels cuts through most of it (the cars behind roll on what the engines left).
        double film = car.film;
        const bool sand = car.isLocomotive ? car.sanding : controls.sand;   // the cars behind roll on what the engines left
        if (sand && car.isLocomotive) film *= 0.35;
        mu *= 1.0 - film * (weather.wetRail ? 0.8 : 0.68);   // measured: ~0.05-0.1 dry, ~0.02-0.05 damp
        if (sand) mu = std::min(mu * 1.15 + 0.01, 0.36);
        return mu;
    }

    void Train::Step(double dt, const Controls& controls, const Weather& weather)
    {
        double left = dt;
        while (left > 1e-9)
        {
            const double h = std::min(StepSize, left);
            SubStep(h, controls, weather);
            left -= h;
        }
    }

    void Train::AirBrakes(double dt, const Controls& controls)
    {
        if (m_cars.empty()) return;

        // The compressor keeps the main reservoir up.
        m_mainReservoir = Approach(m_mainReservoir, 140.0, 2.0, dt);

        // The driver's brake valve sets the equalizing reservoir; the pipe at the head follows it.
        double target = ChargedPipe;
        if (controls.trainBrake > 0.001)
        {
            target = ChargedPipe - std::max(MinimumReduction, controls.trainBrake * FullServiceReduction);
        }
        m_equalizing = Approach(m_equalizing, target, m_equalizing > target ? 4.0 : 3.0, dt);

        Car& head = m_cars.front();
        bool powered = false;
        for (const Car& c : m_cars) powered = powered || c.isLocomotive;
        if (!powered)
        {
            // a cut of cars on its own: nothing feeds the pipe; it stays vented
            head.brakePipe = std::max(0.0, head.brakePipe - 60.0 * dt);
            m_mainReservoir = 0;
        }
        else if (controls.emergency)
        {
            head.brakePipe = Approach(head.brakePipe, 0.0, 60.0, dt);
        }
        else if (head.brakePipe > m_equalizing)
        {
            head.brakePipe = Approach(head.brakePipe, m_equalizing, 6.0, dt);
        }
        else if (m_mainReservoir > head.brakePipe)
        {
            // Charging comes out of the main reservoir, so it can't go faster than the compressor keeps up.
            const double before = head.brakePipe;
            head.brakePipe = Approach(head.brakePipe, std::min(m_equalizing, m_mainReservoir), 2.5, dt);
            m_mainReservoir -= (head.brakePipe - before) * 0.15 * double(m_cars.size()) / 10.0;
        }

        // Down the train: a reduction travels fast, a recharge slower; an emergency fastest of all.
        for (size_t i = 1; i < m_cars.size(); ++i)
        {
            const double ahead = m_cars[i - 1].brakePipe;
            double& pipe = m_cars[i].brakePipe;
            const double rate = ahead < pipe ? (controls.emergency || ahead < 30 ? 30.0 : 9.0) : 2.0;
            pipe += (ahead - pipe) * std::min(1.0, rate * dt);
        }

        // Each car's valve.
        for (Car& car : m_cars)
        {
            const bool emergency = car.brakePipe < 30.0 && car.reservoir > 40.0;
            if (emergency)
            {
                car.applied = true;
                car.cylinder = Approach(car.cylinder, CylinderEmergency, 40.0, dt);
                car.reservoir = std::max(car.reservoir - 10.0 * dt, car.cylinder);
            }
            else if (car.brakePipe < car.reservoir - 1.0 && car.cylinder < car.reservoir)
            {
                // Apply: air flows from the reservoir into the cylinder until the reservoir falls to the pipe
                // (2.5 psi in the cylinder for each psi out of the reservoir), or the two equalize.
                car.applied = true;
                const double out = std::min(car.reservoir - car.brakePipe, 8.0 * dt);
                car.reservoir -= out;
                car.cylinder = std::min(car.cylinder + out * 2.5, car.reservoir);
            }
            else if (car.brakePipe > car.reservoir + 1.5)
            {
                // Release (direct release, like US freight: it all comes off), and the reservoir recharges
                // slowly from the pipe.
                car.applied = false;
                car.cylinder = Approach(car.cylinder, 0.0, 6.0, dt);
                car.reservoir += (car.brakePipe - car.reservoir) * std::min(1.0, 0.04 * dt);
            }
            else if (!car.applied)
            {
                car.cylinder = Approach(car.cylinder, 0.0, 6.0, dt);
                car.reservoir += (car.brakePipe - car.reservoir) * std::min(1.0, 0.04 * dt);
            }
        }
    }

    void Train::SubStep(double dt, const Controls& controls, const Weather& weather)
    {
        AirBrakes(dt, controls);
        const size_t n = m_cars.size();
        if (n == 0) return;

        std::vector<double> drive(n, 0.0), friction(n, 0.0);
        for (size_t i = 0; i < n; ++i)
        {
            Car& car = m_cars[i];
            const TrackPoint at = m_track.At(car.position);
            const double mass = car.Mass();
            const double weight = mass * G;
            const double cosine = 1.0 / std::sqrt(1.0 + at.grade * at.grade);
            const double normal = weight * cosine;

            // Gravity along the grade.
            drive[i] -= weight * at.grade * cosine;

            // Resistance (Davis-style): bearings and rolling, flanges, air (more on the lead unit), curves.
            const double v = car.speed;
            const double relativeAir = v + weather.windAlong * Sign(v == 0 ? 1 : v);
            double resist = 0.0012 * normal + 130.0 * car.spec.axles + 0.00009 * weight * std::fabs(v) +
                            0.6 * car.spec.frontalDrag * (i == 0 ? 6.0 : 1.0) * relativeAir * relativeAir;
            if (at.radius > 0)
            {
                const double degreeOfCurve = 1746.4 / at.radius;  // degrees per 100 ft chord
                resist += 0.0004 * weight * degreeOfCurve;
            }
            // Snow on the track: the lead unit packs it ahead and shoves it aside. The pressure it takes to pack snow
            // (~25 kPa fresh) grows as it piles deeper ahead of the pilot, over the ~10 ft the pilot and trucks meet,
            // plus the snow's own momentum flung aside; the cars behind run in the cut the lead made
            car.snow = weather.snowOnTrack ? std::max(0.0, weather.snowOnTrack(car.position)) : 0.0;
            car.film = weather.railFilm ? std::clamp(weather.railFilm(car.position), 0.0, 1.0) : 0.0;
            if (i == 0 && car.snow > 0.18)
            {
                const double h = car.snow - 0.18;   // above the rail heads (the flanges cut what's below)
                resist += 25.0e3 * (1.0 + h) * 3.0 * h + 0.5 * 150.0 * 3.0 * h * v * v;
            }
            else if (car.snow > 0.02)
            {
                resist += 600.0 * std::min(car.snow, 0.3) * car.spec.axles;   // the flanges ploughing the packed cut
            }
            // Water over the line: it pushes on the wheels, trucks and underframe standing in it (drag, 1/2 rho Cd A v^2,
            // A = about 10 ft wide by the depth from the ballast's top, the rail standing ~7 in above it); the car ahead
            // breaks it for the ones behind
            car.water = weather.waterOverRail ? weather.waterOverRail(at.position) : -1.0;
            if (car.water > -0.18)
            {
                const double wetted = car.water + 0.18;
                resist += 0.5 * 1000.0 * 1.2 * 3.0 * wetted * v * v * (i == 0 ? 1.0 : 0.25) + 400.0 * wetted * car.spec.axles;
            }

            // Brakes: the train brake, and on locomotives the independent too.
            double cylinder = car.cylinder;
            if (car.handbrake)
            {
                cylinder = std::max(cylinder, CylinderFull * 0.6);  // a hand brake wound on holds about like a service application
            }
            if (car.isLocomotive)
            {
                cylinder = std::max(cylinder, controls.independentBrake * IndependentFull);
            }
            const double grossRail = car.isLocomotive ? mass : std::max(mass, 129700.0);
            // Shoe force times the shoe's friction (composition shoes, about 0.35).
            double brake = car.spec.brakeRatio * 0.35 * grossRail * G * std::clamp(cylinder / CylinderFull, 0.0, 1.25);
            // the sander: by hand, or (a diesel) by the slip control for a while after a slip, while there's sand left
            if (car.isLocomotive)
            {
                if (car.sandLeft < 0) car.sandLeft = car.loco.sandCapacity;
                car.sandingFor = std::max(0.0, car.sandingFor - dt);
                car.sanding = (controls.sand || car.sandingFor > 0) && car.sandLeft > 0;
                if (car.sanding) car.sandLeft = std::max(0.0, car.sandLeft - car.loco.sandRate * dt);
            }
            const double grip = Adhesion(car, controls, weather) * normal;
            if (brake > grip) brake = grip * 0.7;  // the wheels slide: sliding friction is less than grip
            car.brakeForce = brake;

            // The locomotive: tractive effort or dynamic brake.
            car.tractiveEffort = 0;
            car.slipping = false;
            car.drowned = car.isLocomotive && car.water > (car.steam ? SteamWaterLimit : DieselWaterLimit);
            if (car.drowned)
            {
                // in too deep: no power (the motors are cut out, or the fire's drowned), only the brakes
            }
            else if (car.isLocomotive && car.steam)
            {
                // Steam: the boiler and cylinders give the effort; only the drivers grip, and a steam engine's
                // pulses (two pushes a stroke on each side) make it slip sooner than a diesel.
                double effort = car.steam->Step(dt, controls.steam, v);
                const double driverGrip = grip * car.steam->Spec().driverWeightShare * 0.95;
                if (std::fabs(effort) > driverGrip)
                {
                    car.slipping = true;
                    effort = Sign(effort) * driverGrip * 0.7;
                }
                car.tractiveEffort = std::fabs(effort);
                drive[i] += effort;
                // the tender behind gets lighter as coal and water are used
                if (i + 1 < n && m_cars[i + 1].isTender)
                {
                    m_cars[i + 1].spec.loadMass = car.steam->TenderWater() + car.steam->TenderCoal();
                }
            }
            else if (car.isLocomotive)
            {
                const double direction = double(int(controls.reverser));
                const double speed = std::fabs(v);
                const double wanted = direction != 0 ? double(std::clamp(controls.throttle, 0, 8)) / 8.0 : 0.0;
                car.powerShare = Approach(car.powerShare, wanted, wanted > car.powerShare ? car.loco.loadUpRate : 0.5, dt);
                if (controls.throttle > 0 && direction != 0)
                {
                    const double share = car.powerShare;
                    double effort = std::min(car.loco.maxTractiveEffort * double(std::clamp(controls.throttle, 0, 8)) / 8.0,
                                             car.loco.power * share / std::max(speed, 0.5));
                    if (effort > grip)
                    {
                        car.slipping = true;
                        effort = grip * car.loco.slipCut;  // the wheel slip control cuts power back
                        if (car.loco.autoSand) car.sandingFor = 6.0;   // and drops sand for a few seconds
                    }
                    car.tractiveEffort = effort;
                    drive[i] += effort * direction;
                }
                else if (controls.dynamicBrake > 0 && speed > 0.1)
                {
                    const double peak = car.loco.dynamicBrakeForce * std::min(1.0, speed / 6.0);
                    const double dynamic = controls.dynamicBrake *
                                           std::min(peak, car.loco.dynamicBrakePower / speed);
                    car.tractiveEffort = -dynamic;
                    friction[i] += dynamic;
                }
            }
            friction[i] += resist + brake;
        }

        // Couplers: free inside their slack, then a stiff spring with damping.
        for (size_t i = 0; i + 1 < n; ++i)
        {
            Car& a = m_cars[i];
            Car& b = m_cars[i + 1];
            const double gap = (a.position - b.position) - (a.spec.length + b.spec.length) * 0.5;
            double force = 0;
            if (gap > CouplerSlack)
            {
                force = CouplerStiffness * (gap - CouplerSlack) + CouplerDamping * (a.speed - b.speed);
                force = std::max(force, 0.0);  // stretched: pulls a back and b on
            }
            else if (gap < -CouplerSlack)
            {
                force = CouplerStiffness * (gap + CouplerSlack) + CouplerDamping * (a.speed - b.speed);
                force = std::min(force, 0.0);  // bunched: pushes a on and b back
            }
            a.couplerForce = force;  // + is draft (pulling), - is buff (pushing)
            drive[i] -= force;
            drive[i + 1] += force;
        }

        // Move. Friction (brakes, resistance) can stop a car but never push it backwards.
        for (size_t i = 0; i < n; ++i)
        {
            Car& car = m_cars[i];
            const double mass = car.Mass();
            double v = car.speed + drive[i] / mass * dt;
            const double slow = friction[i] / mass * dt;
            if (std::fabs(v) <= slow)
            {
                v = 0;
            }
            else
            {
                v -= Sign(v) * slow;
            }
            car.speed = v;
            car.position += v * dt;
        }
    }

    Controls EasyDriver::Drive(const Train& train, double targetSpeed, double brake, double dt)
    {
        Controls c;
        c.trainBrake = std::clamp(brake, 0.0, 1.0);
        const double v = train.Speed();
        const double direction = targetSpeed > 0.05 ? 1.0 : (targetSpeed < -0.05 ? -1.0 : Sign(v));
        c.reverser = direction > 0 ? Reverser::Forward : (direction < 0 ? Reverser::Reverse : Reverser::Neutral);
        const double error = (std::fabs(targetSpeed) - std::fabs(v));
        if (std::fabs(targetSpeed) < 0.05 || brake > 0.05)
        {
            m_integral = 0;
            m_notch = 0;
            c.dynamicBrake = std::fabs(v) > 1.0 && std::fabs(targetSpeed) < 0.05 ? 1.0 : 0.0;
            // asked to stop while running: a service application as well (a steam engine has no dynamic brake at all)
            if (std::fabs(targetSpeed) < 0.05 && (std::fabs(v) > 1.0 || m_stopBrake > 0))
            {
                // ... and more if she isn't slowing (a heavy train down a grade), up to a full service application
                const double gaining = (std::fabs(v) - m_lastSpeed) / std::max(dt, 1e-3);
                m_stopBrake = std::max(m_stopBrake, train.Steam() ? 0.6 : 0.3);
                if (gaining > -0.15) m_stopBrake = std::min(1.0, m_stopBrake + 0.05 * dt);
                c.trainBrake = std::max(c.trainBrake, m_stopBrake);
            }
            else
            {
                m_stopBrake = 0;
            }
            m_lastSpeed = std::fabs(v);
            return c;
        }
        m_integral = std::clamp(m_integral + error * dt * 0.08, -3.0, 6.0);
        const double want = 1.2 * error + m_integral;
        // A careful driver moves the throttle one notch at a time and lets each one settle.
        m_notchHold -= dt;
        const int wanted = std::clamp(int(std::lround(want)), 0, 8);
        if (m_notchHold <= 0 && wanted != m_notch)
        {
            m_notch += wanted > m_notch ? 1 : -1;
            m_notchHold = 1.5;
        }
        c.throttle = m_notch;
        if (want < -1.0 && m_notch == 0)
        {
            c.dynamicBrake = std::clamp((-want - 1.0) / 4.0, 0.0, 1.0);
        }
        if (train.Steam())
        {
            // Steam, the way a good engineer runs it: full gear to start, the cut-off notched up as she gathers
            // speed, the regulator doing the rest; the fireman keeps the boiler.
            c.throttle = 0;
            c.dynamicBrake = 0;
            const double cut = std::clamp(0.75 - std::fabs(v) / 26.0 * 0.5, 0.25, 0.75);
            c.steam.cutoff = direction >= 0 ? cut : -cut;
            c.steam.regulator = std::clamp(want / 6.0, 0.0, 1.0);
            c.steam.autoFireman = true;
        }
        // Running away down a grade (a steam engine has no dynamic brake, and a diesel's can be too little for a heavy
        // train): the engineer sets the train brake and holds it, adding a little more if she still gains, and lets it
        // off once she's well under the speed asked for. Never let off and straight on again: the brake releases all
        // at once and the cars' reservoirs need time to recharge, so fanning it would run them out of air.
        const double over = std::fabs(v) - std::fabs(targetSpeed);
        m_released += dt;
        if (!m_holding && (over > 1.0 && (m_released > 40.0 || over > 2.0)))
        {
            m_holding = true;
            m_holdBrake = 0.12;   // a light set first (the minimum reduction)
        }
        const double gaining = (std::fabs(v) - m_lastSpeed) / std::max(dt, 1e-3);
        m_lastSpeed = std::fabs(v);
        if (m_holding)
        {
            // more only while she's over and still gaining: it settles on just enough to hold her
            if (over > 0.0 && gaining > 0.01) m_holdBrake = std::min(0.9, m_holdBrake + 0.008 * dt * (1.0 + 2.0 * over));
            if (over < -2.2)
            {
                m_holding = false;
                m_holdBrake = 0;
                m_released = 0;
            }
        }
        if (m_holding)
        {
            c.trainBrake = std::max(c.trainBrake, m_holdBrake);
            c.throttle = 0;
            c.steam.regulator = 0;
        }
        else if (m_released < 30.0 && over > -2.0)
        {
            // just let off: drift while the air recharges rather than open up again down the hill
            c.throttle = 0;
            c.steam.regulator = 0;
            m_integral = std::min(m_integral, 0.0);
        }
        return c;
    }

    CarSpec SixAxleDiesel()
    {
        CarSpec car;
        car.name = "Six-axle AC road diesel";
        car.length = 22.6;  // 74 ft
        car.emptyMass = 188000;  // 415,000 lb
        car.axles = 6;
        car.frontalDrag = 8.0;
        car.brakeRatio = 0.10;
        return car;
    }

    LocomotiveSpec SixAxleDieselPower() { return LocomotiveSpec{}; }

    CarSpec Boxcar(bool loaded)
    {
        CarSpec car;
        car.name = "50 ft boxcar";
        car.kind = "boxcar";
        car.length = 17.4;
        car.emptyMass = 31000;
        car.loadMass = loaded ? 85000 : 0;
        car.capacity = 85000;
        car.brakeRatio = 0.085;
        return car;
    }

    CarSpec ArticulatedSteam()
    {
        CarSpec car;
        car.name = "4-8-8-4 articulated steam";
        car.length = 26.0;          // engine alone, 85 ft
        car.emptyMass = 350000;     // 772,000 lb
        car.axles = 12;             // 2 leading, 8 driving, 2 trailing
        car.frontalDrag = 9.0;
        car.brakeRatio = 0.06;      // steam engines brake lightly; the train does the work
        return car;
    }

    SteamSpec ArticulatedSteamSpec() { return SteamSpec{}; }

    CarSpec SteamTender()
    {
        CarSpec car;
        car.name = "Twelve-wheel tender";
        car.length = 21.5;
        car.emptyMass = 75000;
        car.axles = 6;
        car.brakeRatio = 0.08;
        return car;
    }

    CarSpec CoveredHopper(bool loaded)
    {
        CarSpec car;
        car.name = "Covered hopper";
        car.kind = "covered hopper";
        car.length = 18.0;
        car.emptyMass = 29000;
        car.loadMass = loaded ? 100000 : 0;
        car.capacity = 100000;       // 110 short tons (a 286,000 lb car)
        car.bulk = true;
        car.brakeRatio = 0.085;
        return car;
    }
}
