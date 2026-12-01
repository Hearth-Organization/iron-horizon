// Iron Horizon: checks for the train physics and track, without the engine.
// Built and run by .github/workflows/sim-tests.yml:  g++ -std=c++17 -O2 -I Gem/Source ... && ./sim-tests
#include "Sim/Track.h"
#include "Sim/Train.h"
#include "Sim/Signals.h"
#include "Sim/Railway.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace IronHorizon::Sim;

static int g_failed = 0;
static void Check(bool ok, const std::string& what, double value = NAN)
{
    if (std::isnan(value)) std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    else std::printf("%s %s (%.3f)\n", ok ? "ok  " : "FAIL", what.c_str(), value);
    if (!ok)
    {
        ++g_failed;
        std::printf("::error title=Sim test failed::%s (%.3f)\n", what.c_str(), value);
    }
}

static double Mph(double ms) { return ms * 2.23694; }

// Runs until done() or the time runs out; returns the time taken.
static double Run(Train& train, const std::function<Controls(double)>& controls, const std::function<bool()>& done,
                  double limit, Weather weather = {})
{
    double t = 0;
    while (t < limit && !done())
    {
        train.Step(0.05, controls(t), weather);
        t += 0.05;
    }
    return t;
}

static Train MakeTrain(const TrackSpline& track, int cars, bool loaded, double head)
{
    Train train(track);
    train.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
    for (int i = 0; i < cars; ++i) train.AddCar(i % 2 ? Boxcar(loaded) : CoveredHopper(loaded));
    train.PlaceAt(head);
    return train;
}

int main()
{
    // ---- Track: the mountain line ----
    const TrackSpline line(TestLinePoints());
    const double miles = line.Length() / 1609.344;
    Check(miles > 23 && miles < 26, "the mountain line is about 24.5 real miles", miles);
    double top = -1e9, steepest = 0, tightest = 1e9;
    for (double s = 0; s < line.Length(); s += 10)
    {
        const TrackPoint p = line.At(s);
        top = std::max(top, p.position.z);
        steepest = std::max(steepest, std::fabs(p.grade));
        if (p.radius > 0) tightest = std::min(tightest, p.radius);
    }
    Check(top > 330 && top < 360, "it tops out about 348 m (1,142 ft) above the valleys", top);
    Check(steepest < 0.0205, "no grade steeper than 2%", steepest * 100);
    Check(tightest > 280 && tightest < 330, "the horseshoes are about 300 m radius", tightest);
    Check(line.At(300).radius == 0 && line.At(300).grade == 0, "the west valley yard is level and straight");
    Check(std::fabs(line.At(1500).forward.Length() - 1.0) < 1e-6, "forward is a unit vector");
    const TrackPoint horseshoe = line.At(306 * 20.0 + 470);
    Check(std::fabs(horseshoe.bank) > 0.01 && std::fabs(horseshoe.bank) <= std::asin(0.1524 / TrackSpline::Gauge) + 1e-9,
          "curves are banked, at most 6 inches", std::fabs(horseshoe.bank));

    // ---- Sidings and switches ----
    {
        TrackNetwork net(TestLinePoints(), TestLineSidings());
        Check(net.SidingCount() == 2, "the line has its two sidings (summit, west yard)");
        const double mainLength = net.Length();
        const SidingSpec top = net.Siding(0);
        Check(top.to - top.from > 1000, "the summit siding holds a long train (m)", top.to - top.from);
        // through the siding: the middle is 14 ft over from the main, the ends meet it again
        const double change = net.Line(0, true);
        Check(change > 0 && change < 2.0, "lined for the siding, the route is a little longer (m)", change);
        const double mid = net.RouteFrom(0) + (net.RouteTo(0) - net.RouteFrom(0)) / 2;
        const Vec3 onSiding = net.At(mid).position;
        const Vec3 onMain = net.Main().At(top.from + (top.to - top.from) / 2).position;
        Check(std::fabs((onSiding - onMain).Length() - 4.27) < 0.05, "the siding runs 14 ft from the main (m)", (onSiding - onMain).Length());
        const Vec3 a = net.At(net.RouteFrom(0) - 0.01).position, b = net.At(net.RouteFrom(0) + 0.01).position;
        Check((a - b).Length() < 0.1, "no jump at the points going in");
        const Vec3 c2 = net.At(net.RouteTo(0) - 0.01).position, d2 = net.At(net.RouteTo(0) + 0.01).position;
        Check((c2 - d2).Length() < 0.1, "no jump at the points coming out");
        // a train runs through it and out onto the main beyond
        Train t(net);
        t.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
        for (int i = 0; i < 8; ++i) t.AddCar(Boxcar(false));
        t.PlaceAt(net.RouteFrom(0) - 300);
        t.SetSpeed(11.0);
        Controls coast;
        coast.reverser = Reverser::Forward;
        coast.throttle = 3;
        Run(t, [&](double) { return coast; }, [&] { return t.TailPosition() > net.RouteTo(0) + 50; }, 600);
        Check(t.TailPosition() > net.RouteTo(0) + 50, "a train runs through the siding and out the far end");
        net.Line(0, false);
        Check(std::fabs(net.Length() - mainLength) < 1e-6, "lined back to the main, the route is the main line again");
    }

    // A long straight level track for the tests that aren't about the hill.
    const TrackSpline level({{0, 0, 0}, {10000, 0, 0}, {20000, 0, 0}});

    // ---- Pulling on the level ----
    {
        Train train = MakeTrain(level, 20, true, 700);
        Controls c;
        c.reverser = Reverser::Forward;
        c.throttle = 8;
        const double t = Run(train, [&](double) { return c; }, [&] { return train.Speed() > 8.94; }, 900);
        Check(t > 40 && t < 600, "20 loaded cars reach 20 mph on the level in notch 8 (s)", t);
        bool ordered = true;
        for (size_t i = 1; i < train.Cars().size(); ++i)
        {
            const auto& a = train.Cars()[i - 1];
            const auto& b = train.Cars()[i];
            const double gap = (a.position - b.position) - (a.spec.length + b.spec.length) * 0.5;
            ordered = ordered && std::fabs(gap) < 0.2;
        }
        Check(ordered, "couplers stay inside their slack and springs");
        Check(train.Amps() > 200 && train.Amps() < 1300, "the load meter reads amps", train.Amps());
        std::printf("     train: %.0f t\n", train.TotalMass() / 1000);
    }

    // ---- The climb: a heavy train stalls on the 2%, a light one makes it ----
    {
        Controls c;
        c.reverser = Reverser::Forward;
        c.throttle = 8;
        c.sand = true;
        const double onTheGrade = 2600;  // well up the climb, the whole train on 2%
        Train heavy = MakeTrain(line, 40, true, onTheGrade);
        Run(heavy, [&](double) { return c; }, [] { return false; }, 300);
        Check(heavy.HeadPosition() < onTheGrade + 100, "40 loaded cars stall on the 2% with one unit (m gained)", heavy.HeadPosition() - onTheGrade);

        Train light = MakeTrain(line, 10, false, onTheGrade);
        Run(light, [&](double) { return c; }, [&] { return light.HeadPosition() > onTheGrade + 1500; }, 900);
        Check(light.HeadPosition() > onTheGrade + 1500, "10 empty cars climb it", light.HeadPosition() - onTheGrade);
        Check(Mph(light.Speed()) > 10, "and keep moving at a fair speed (mph)", Mph(light.Speed()));
    }

    // ---- Braking ----
    auto stoppingDistance = [&](bool emergency)
    {
        Train train = MakeTrain(level, 20, true, 300);
        train.SetSpeed(17.88);  // 40 mph
        Controls c;
        c.reverser = Reverser::Forward;
        c.trainBrake = emergency ? 0 : 1;
        c.emergency = emergency;
        const double start = train.HeadPosition();
        Run(train, [&](double) { return c; }, [&] { return train.Speed() <= 0.0; }, 600);
        return train.HeadPosition() - start;
    };
    const double service = stoppingDistance(false), emergency = stoppingDistance(true);
    Check(service > 400 && service < 2000, "full service stop from 40 mph, 20 loaded cars (m)", service);
    Check(emergency < service, "an emergency stop is shorter", emergency);

    // ---- The air brake: the reduction travels down the train, and air runs out ----
    {
        Train train = MakeTrain(level, 30, true, 900);
        Controls c;
        c.trainBrake = 0.5;
        double firstAt = -1, lastAt = -1, t = 0;
        while (t < 30)
        {
            train.Step(0.05, c);
            t += 0.05;
            if (firstAt < 0 && train.Cars().front().cylinder > 5) firstAt = t;
            if (lastAt < 0 && train.Cars().back().cylinder > 5) lastAt = t;
        }
        Check(firstAt >= 0 && lastAt > firstAt + 1.0, "the last car's brakes set after the first's (s later)",
              lastAt - firstAt);
        const double before = train.Cars().back().cylinder;
        c.trainBrake = 0;
        Run(train, [&](double) { return c; }, [] { return false; }, 15);  // a short release
        c.trainBrake = 1;
        Run(train, [&](double) { return c; }, [] { return false; }, 30);  // then straight back on, full
        const double again = train.Cars().back().cylinder;
        c.trainBrake = 0;
        Run(train, [&](double) { return c; }, [] { return false; }, 15);
        Train fresh = MakeTrain(level, 30, true, 900);
        Controls full;
        full.trainBrake = 1;
        Run(fresh, [&](double) { return full; }, [] { return false; }, 30);
        Check(again < fresh.Cars().back().cylinder - 3, "braking again before the reservoirs recharge gives less",
              fresh.Cars().back().cylinder - again);
        Check(before > 15 && before < 45, "a half application sets about 30 psi", before);
    }

    // ---- Wheel slip ----
    {
        Train train = MakeTrain(level, 24, true, 700);
        Controls c;
        c.reverser = Reverser::Forward;
        c.throttle = 8;
        Weather wet;
        wet.wetRail = true;
        bool slipped = false;
        Run(train, [&](double) { return c; }, [&] { slipped = slipped || train.Slipping(); return slipped; }, 30, wet);
        Check(slipped, "notch 8 from a stand on wet rail slips");
        Train sanded = MakeTrain(level, 24, true, 700);
        c.sand = true;
        double dry = 0, sandedSpeed = 0;
        Run(train, [&](double) { Controls x = c; x.sand = false; return x; }, [] { return false; }, 60, wet);
        Run(sanded, [&](double) { return c; }, [] { return false; }, 90, wet);
        dry = train.Speed();
        sandedSpeed = sanded.Speed();
        Check(sandedSpeed >= dry * 0.95, "sanding helps on wet rail (mph)", Mph(sandedSpeed));
    }

    // ---- The easy controls ----
    {
        Train train = MakeTrain(level, 15, true, 700);
        EasyDriver easy;
        Run(train, [&](double) { return easy.Drive(train, 13.41, 0, 0.05); }, [] { return false; }, 400);
        Check(std::fabs(train.Speed() - 13.41) < 1.0, "the easy lever holds 30 mph (mph)", Mph(train.Speed()));
        Run(train, [&](double) { return easy.Drive(train, 0, 0, 0.05); }, [&] { return train.Speed() <= 0; }, 900);
        Check(train.Speed() <= 0.01, "and brings the train to a stop");
    }

    // ---- Signals: an AI train following another stops at the red and goes on when it clears ----
    {
        SignalSystem signals(level, SignalSystem::Layout(level.Length(), 2000.0, {}));
        Train leader = MakeTrain(level, 10, true, 9000);   // standing, its block [8000, 10000) is occupied
        Train follower = MakeTrain(level, 20, true, 600);
        AutoDriver ai;
        Controls hold;
        hold.trainBrake = 0.6;
        double furthest = 0;
        double t = 0;
        while (t < 1400)
        {
            signals.Update({&leader, &follower});
            follower.Step(0.05, ai.Drive(follower, signals, 17.9, 0.05));  // 40 mph limit
            leader.Step(0.05, hold);
            furthest = std::max(furthest, follower.HeadPosition());
            t += 0.05;
        }
        const int red = signals.Next(follower.HeadPosition());
        Check(signals.At(red) == 8000.0 && signals.AspectOf(red) == Aspect::Stop, "the signal behind the standing train shows red");
        Check(furthest < 8000.0, "the following train never passes the red signal (m short)", 8000.0 - furthest);
        Check(follower.Speed() == 0 && furthest > 7850.0, "it stops close up to it, not miles back (m short)", 8000.0 - furthest);
        // the leader moves off and out of the way: the signal clears and the follower goes on
        leader.PlaceAt(17000);
        t = 0;
        while (t < 600 && follower.HeadPosition() < 9000)
        {
            signals.Update({&leader, &follower});
            follower.Step(0.05, ai.Drive(follower, signals, 17.9, 0.05));
            t += 0.05;
        }
        Check(follower.HeadPosition() >= 9000, "when the block clears, it goes on past the signal");
        Check(signals.AspectOf(signals.Next(follower.HeadPosition())) == Aspect::Approach || signals.AspectOf(signals.Next(follower.HeadPosition())) == Aspect::Clear,
              "the next signal ahead shows yellow or green");
    }

    // ---- A meet at the summit siding: trains both ways on single track ----
    {
        TrackNetwork geometry(TestLinePoints(), TestLineSidings());
        TrackNetwork eastRoute(TestLinePoints(), TestLineSidings());   // eastbound: the main all the way
        TrackNetwork westRoute(TestLinePoints(), TestLineSidings());   // westbound: into the summit siding
        westRoute.Line(0, true);
        ReversedTrack westTrack(westRoute);
        Railway railway(geometry, 2400.0);
        const SidingSpec top = geometry.Siding(0);
        Train east(eastRoute);
        east.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
        for (int i = 0; i < 8; ++i) east.AddCar(Boxcar(true));
        east.PlaceAt(top.from - 4500);                                 // climbing the north face, 2.8 mi below the top
        Train west(westTrack);
        west.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
        for (int i = 0; i < 8; ++i) west.AddCar(Boxcar(true));
        west.PlaceAt(westRoute.Length() - (top.to + 2500));            // coming up the south face, 1.6 mi below the top
        const int e = railway.Add(&east, &eastRoute, false);
        const int w = railway.Add(&west, &westRoute, true);
        AutoDriver eastDriver, westDriver;
        bool clash = false, westWaited = false, eastPassed = false, westOnAfter = false;
        double t = 0;
        while (t < 2400 && !westOnAfter)
        {
            railway.Update();
            clash = clash || railway.Clash();
            east.Step(0.1, DriveOnRailway(eastDriver, east, railway, e, 17.9, 0.1));
            west.Step(0.1, DriveOnRailway(westDriver, west, railway, w, 17.9, 0.1));
            const TrackNetwork::Place wp = railway.HeadPlace(w);
            if (wp.siding == 0 && std::fabs(west.Speed()) < 0.05 && !eastPassed) westWaited = true;
            if (railway.HeadPlace(e).main > top.to + 200) eastPassed = true;
            if (eastPassed && wp.siding < 0 && wp.main < top.from - 300) westOnAfter = true;
            t += 0.1;
        }
        Check(!clash, "the two trains never meet head-on or run into each other");
        Check(westWaited, "the westbound waits in the summit siding");
        Check(eastPassed, "the eastbound goes by on the main and over the top");
        Check(westOnAfter, "then the westbound pulls out and heads down the north face (s)", t);
    }

    // ---- Steam: the 4-8-8-4 ----
    {
        SteamEngine boiler;
        const double te = boiler.StartingEffort();
        Check(te > 520e3 && te < 640e3, "the 4-8-8-4's rated tractive effort is about 130,000 lbf (kN)", te / 1000);

        auto steamTrain = [&](int cars, double head)
        {
            Train t(line);
            t.AddSteamLocomotive(ArticulatedSteam(), ArticulatedSteamSpec(), SteamTender());
            for (int i = 0; i < cars; ++i) t.AddCar(i % 3 == 2 ? Boxcar(true) : CoveredHopper(true));
            t.PlaceAt(head);
            return t;
        };
        // standing with the fire up and the regulator shut: the safety valves lift
        Train standing = steamTrain(0, 700);
        Controls idle;
        idle.steam.autoFireman = false;
        idle.steam.firing = 0.8;
        bool lifted = false;
        Run(standing, [&](double) { return idle; }, [&] { lifted = standing.Steam()->SafetyValves(); return lifted; }, 600);
        Check(lifted, "standing with a hot fire, the safety valves lift");

        // working hard with the fire low: pressure falls
        Train hard = steamTrain(15, 700);
        Controls work;
        work.steam.autoFireman = false;
        work.steam.firing = 0.3;
        work.steam.regulator = 1.0;
        work.steam.cutoff = 0.6;
        Run(hard, [&](double) { return work; }, [] { return false; }, 240);
        Check(hard.Steam()->BoilerPressure() < 250, "worked hard on a low fire, boiler pressure falls (psi)", hard.Steam()->BoilerPressure());

        // no injector: the water glass drops
        Check(hard.Steam()->WaterGlass() < 73, "without the injector the water glass drops from 75% (%)", hard.Steam()->WaterGlass());

        // with the fireman: she climbs the 2% with 12 loaded cars and holds her steam
        Train climb = steamTrain(12, 2600);
        EasyDriver easy;
        Run(climb, [&](double) { return easy.Drive(climb, 8.0, 0, 0.05); }, [&] { return climb.HeadPosition() > 2600 + 2000; }, 1200);
        Check(climb.HeadPosition() > 2600 + 2000, "with the fireman, 12 loaded cars go up the 2% (m)", climb.HeadPosition() - 2600);
        Check(climb.Steam()->BoilerPressure() > 200, "and the fireman keeps the steam up (psi)", climb.Steam()->BoilerPressure());
        Check(climb.Steam()->WaterGlass() > 40, "and the water in the glass (%)", climb.Steam()->WaterGlass());
        Check(climb.Steam()->TenderCoal() < ArticulatedSteamSpec().tenderCoal, "coal is used from the tender");

        // too many cars for one engine on the 2%
        Train heavy = steamTrain(36, 2600);
        Controls full;
        full.steam.regulator = 1;
        full.steam.cutoff = 0.75;
        full.sand = true;
        Run(heavy, [&](double) { return full; }, [] { return false; }, 300);
        Check(heavy.HeadPosition() < 2600 + 150, "36 loaded cars stall her on the 2% (m)", heavy.HeadPosition() - 2600);
    }

    std::printf(g_failed ? "%d failed\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
