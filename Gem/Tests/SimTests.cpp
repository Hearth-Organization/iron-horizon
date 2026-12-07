// Iron Horizon: checks for the train physics and track, without the engine.
// Built and run by .github/workflows/sim-tests.yml:  g++ -std=c++17 -O2 -I Gem/Source ... && ./sim-tests
#include "Sim/Track.h"
#include "Sim/Train.h"
#include "Sim/Signals.h"
#include "Sim/Railway.h"
#include "Sim/Session.h"
#include "Sim/Ground.h"
#include "Sim/Cover.h"
#include "Sim/Ponds.h"
#include "Sim/Industry.h"
#include "Sim/TrackKind.h"
#include "Sim/LinePlan.h"
#include "Sim/Turnout.h"
#include "Sim/Detector.h"
#include "Sim/Economy.h"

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
    Check(miles > 31 && miles < 34 && line.Closed(), "the mountain line is a loop of about 32 real miles", miles);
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

    // ---- The engine terminal's lead: a spur off the main (Dec 5) ----
    {
        TrackNetwork net(TestLinePoints(), TestLineSidings(), TestLineSpurs());
        Check(net.SpurCount() > 40 && std::string(net.Spur(0).name) == "Engine terminal lead", "the line has its spurs, the engine terminal lead first", net.SpurCount());
        const double loopLength = net.Length();
        const SpurSpec& sp = net.Spur(0);
        const double spurLen = net.SpurTrack(0).Length();
        Check(spurLen > 300 && spurLen < 500, "the terminal lead is about 1,300 ft long, across the table into its stall (m)", spurLen);
        const Vec3 start = net.SpurTrack(0).At(0).position, onMain = net.Main().At(sp.from).position;
        Check((start - onMain).Length() < 0.05, "the spur starts on the main at its switch (m)", (start - onMain).Length());
        const Vec3 end = net.SpurTrack(0).At(spurLen).position;
        const double toTable = std::hypot(end.x + 7300.0, end.y - 5420.0);
        // on across the turntable into the stall opposite, to its back wall (Dec 5: 174 ft stalls, the whole engine inside)
        Check(toTable > 80.0 && toTable < 86.0, "it ends at the stall's back wall, about 270 ft past the table's centre (m)", toTable);
        double tight = 1e9;
        for (double s = 5; s < spurLen - 5; s += 2)
        {
            const TrackPoint p = net.SpurTrack(0).At(s);
            if (p.radius > 0) tight = std::min(tight, p.radius);
        }
        Check(tight > 180, "no curve on the lead tighter than about 600 ft (m)", tight);
        // lined from west of the switch: the route ends at the table, no loop, places west of the switch don't move
        const Vec3 before = net.At(10.0).position;
        net.LineSpur(0, true, false);
        Check(!net.RouteClosed() && std::fabs(net.Length() - (sp.from + spurLen)) < 0.5,
              "lined for the spur, the route ends at the turntable (m)", net.Length());
        Check((net.At(10.0).position - before).Length() < 1e-6, "west of the switch nothing moves");
        const Vec3 a = net.At(net.SpurRouteFrom(0) - 0.01).position, b = net.At(net.SpurRouteFrom(0) + 0.01).position;
        Check((a - b).Length() < 0.1, "no jump at the spur's points");
        Check(net.Locate(net.Length() - 5.0).spur == 0 && net.Locate(5.0).spur < 0, "the route knows where the spur is");
        // lined for a train coming round the loop from beyond the switch: a whole lap first, its place unchanged
        const double far = 20000.0;
        const Vec3 farBefore = net.Main().At(far).position;
        net.LineSpur(0, true, true);
        Check(std::fabs(net.Length() - (loopLength + sp.from + spurLen)) < 1.0 && (net.At(far).position - farBefore).Length() < 1e-6,
              "lined round the loop: a lap, then the spur; a train already past keeps its place (m)", net.Length());
        net.LineSpur(0, false);
        Check(net.RouteClosed() && std::fabs(net.Length() - loopLength) < 1e-6, "back to the main: the loop again");
    }

    // ---- Branches off branches (Dec 5: every planned line) ----
    {
        TrackNetwork net(TestLinePoints(), TestLineSidings(), TestLineSpurs());
        int branch = -1, belt = -1, docks = -1, bowl = -1;
        for (int i = 0; i < net.SpurCount(); ++i)
        {
            const std::string n = net.Spur(i).name;
            if (n == "Lakeport branch") branch = i;
            if (n == "Lakeport Belt Railway") belt = i;
            if (n == "Lakeport docks") docks = i;
            if (n == "Redrock bowl 2") bowl = i;
        }
        // (Dec 5, onto the map plan: the docks leave the Belt Railway's south end, the belt leaves the branch)
        Check(branch >= 0 && belt >= 0 && docks >= 0 && net.Spur(docks).parent == belt && net.Spur(belt).parent == branch,
              "the docks track leaves the Belt Railway, which leaves the Lakeport branch");
        bool chained = true, apart = true;
        for (int i = 0; i < net.SpurCount(); ++i)
        {
            const SpurSpec& sp = net.Spur(i);
            const Vec3 a = net.SpurTrack(i).At(0).position;
            const Vec3 b = sp.parent < 0 ? net.Main().At(sp.from).position : net.SpurTrack(sp.parent).At(sp.from).position;
            chained = chained && (sp.parent < i);
            apart = apart && (a - b).Length() < 0.6;
        }
        Check(chained && apart, "every spur starts on its parent, at its switch");
        Check(!net.SpurReachable(docks), "the docks switch can't be reached with the branch lined for the main");
        net.LineSpur(docks, true);
        Check(net.SpurLined(branch) && net.SpurLined(belt) && net.SpurLined(docks), "lining the docks lines the branch and the belt up to it");
        const double want = net.Spur(branch).from + net.Spur(belt).from + net.Spur(docks).from + net.SpurTrack(docks).Length();
        Check(std::fabs(net.Length() - want) < 1.0, "the route runs the main, the branch, the belt to the docks switch, then the docks (m)", net.Length());
        const Vec3 a = net.At(net.SpurRouteFrom(docks) - 0.01).position, b = net.At(net.SpurRouteFrom(docks) + 0.01).position;
        Check((a - b).Length() < 0.1 && net.Locate(net.Length() - 5).spur == docks, "no jump at the docks switch; the route knows it's on the docks");
        net.LineSpur(branch, false);
        Check(!net.SpurLined(docks) && net.RouteClosed(), "the branch back to the main puts the docks back too");
        net.LineSpur(bowl, true);
        int depth = 0;
        for (int k = bowl; k >= 0; k = net.Spur(k).parent) ++depth;
        Check(depth == 3 && net.Locate(net.Length() - 5).spur == bowl, "a bowl track three switches deep: hump lead, group lead, track", depth);
    }

    // ---- Sidings and switches ----
    {
        TrackNetwork net(TestLinePoints(), TestLineSidings());
        Check(net.SidingCount() == 9, "the line has its nine sidings (summit, foothills, Lakeport yard 1 and 2, four more, the valley second main)", net.SidingCount());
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

    // ---- Leaf film on the rail (Dec 4, realism): a train of empties (their brakes ask far more of the rail than loads
    //      do) stopping from 40 mph on a damp leaf-slick rail slides and runs well past where it stops on clean rail;
    //      a loaded freight's gentler brakes slide far less; starting, it slips at a notch that grips; sand helps ----
    {
        auto stopFrom40 = [&](double film, bool loaded)
        {
            Train train = MakeTrain(level, 24, loaded, 700);
            train.SetSpeed(17.88);
            Weather w;
            w.wetRail = true;   // damp leaves: the worst of it
            w.railFilm = [film](double) { return film; };
            Controls c;
            c.reverser = Reverser::Forward;
            c.trainBrake = 1.0;
            const double from = train.HeadPosition();
            Run(train, [&](double) { return c; }, [&] { return train.Speed() <= 0.01; }, 600, w);
            return train.HeadPosition() - from;
        };
        const double clean = stopFrom40(0.0, false), slick = stopFrom40(1.0, false);
        Check(slick > clean * 1.4, "a leaf film on the rail stretches a train of empties' stop from 40 mph (ft, clean " +
            std::to_string(int(clean * 3.281)) + ")", slick * 3.281);
        const double loadedClean = stopFrom40(0.0, true), loadedSlick = stopFrom40(1.0, true);
        Check(loadedSlick / loadedClean < slick / clean, "a loaded freight's stop stretches far less than the empties' (ft, clean " +
            std::to_string(int(loadedClean * 3.281)) + ")", loadedSlick * 3.281);
        Train train = MakeTrain(level, 24, true, 700);
        Controls c;
        c.reverser = Reverser::Forward;
        c.throttle = 5;
        Weather w;
        w.railFilm = [](double) { return 1.0; };
        bool slipped = false;
        Run(train, [&](double) { return c; }, [&] { slipped = slipped || train.Slipping(); return slipped; }, 30, w);
        Check(slipped, "notch 5 from a stand on a leaf-slick rail slips");
        Train sanded = MakeTrain(level, 24, true, 700);
        c.sand = true;
        bool sandSlip = false;
        Run(sanded, [&](double) { return c; }, [&] { sandSlip = sandSlip || sanded.Slipping(); return false; }, 30, w);
        Check(sanded.Speed() > train.Speed(), "sanding gets it moving faster on the leaves (mph)", Mph(sanded.Speed()));
    }

    // ---- The sander (Dec 4, realism): a diesel's slip control sands by itself when the wheels let go, which gets a
    //      train going on a leaf-slick rail better than one without; and the sand boxes run dry ----
    {
        auto start = [&](bool autoSand)
        {
            Train train = MakeTrain(level, 24, true, 700);
            for (auto& car : train.Cars()) if (car.isLocomotive) car.loco.autoSand = autoSand;
            Controls c;
            c.reverser = Reverser::Forward;
            c.throttle = 8;
            Weather w;
            w.railFilm = [](double) { return 1.0; };
            bool sanded = false;
            Run(train, [&](double) { return c; }, [&] { for (const auto& car : train.Cars()) sanded = sanded || car.sanding; return false; }, 60, w);
            return std::make_pair(train.Speed(), sanded);
        };
        const auto withSander = start(true), without = start(false);
        Check(withSander.second, "the slip control drops sand when the wheels slip on the leaves");
        Check(withSander.first > without.first, "and the train gets going faster for it (mph after a minute)", Mph(withSander.first));
        Train train = MakeTrain(level, 24, true, 700);
        for (auto& car : train.Cars()) if (car.isLocomotive) car.loco.sandCapacity = 20.0;   // 20 kg: dry in under a minute
        Controls c;
        c.reverser = Reverser::Forward;
        c.sand = true;
        Run(train, [&](double) { return c; }, [] { return false; }, 120);
        bool dry = true, sandingDry = false;
        for (const auto& car : train.Cars()) if (car.isLocomotive) { dry = dry && car.sandLeft <= 0.0; sandingDry = sandingDry || car.sanding; }
        Check(dry && !sandingDry, "held on, the sand boxes run dry and the sanding stops");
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

    // ---- Switching: uncouple, set out, couple up, a job ----
    {
        Train train = MakeTrain(level, 10, true, 2000);
        std::vector<int> rear;
        for (size_t i = 7; i < train.Cars().size(); ++i) rear.push_back(train.Cars()[i].id);
        Session session;
        Job job;
        job.text = "Set out the last 4 cars between 6,000 and 6,400 m";
        job.cars = rear;
        job.from = 6000;
        job.to = 6400;
        session.Add(job);
        // pull down so the rear 4 sit inside the place, stop
        Controls c;
        c.reverser = Reverser::Forward;
        c.throttle = 3;
        Run(train, [&](double) { return c; }, [&] { return train.Cars()[7].position + train.Cars()[7].spec.length / 2 > 5560; }, 900);
        Controls stop;
        stop.trainBrake = 0.7;
        Run(train, [&](double) { return stop; }, [&] { return train.Speed() == 0; }, 300);
        Check(train.Cars()[7].position < 6400 && train.Cars().back().position > 6000, "the train stops with the last 4 cars in the place");
        auto cut = train.Uncouple(6);
        Check(cut->Cars().size() == 4 && train.Cars().size() == 7, "uncoupled behind the 6th car: 4 cars stand on their own");
        const double cutAt = cut->Cars().front().position;
        // release and pull away; the cut's brakes hold it
        c.throttle = 4;
        double t = 0;
        while (t < 75) { train.Step(0.05, c); cut->Step(0.05, Controls{}); session.Update({&train, cut.get()}, t); t += 0.05; }
        Check(std::fabs(cut->Cars().front().position - cutAt) < 0.5, "the cut stays put, its brakes on in emergency (m moved)", cut->Cars().front().position - cutAt);
        Check(train.HeadPosition() > cutAt + 200, "the engine pulls away");
        Run(train, [&](double) { return stop; }, [&] { return train.Speed() == 0; }, 300);
        Check(session.Done() == 1, "the job is done: the cars are set out in the place");

        // back down and couple up again, gently
        Controls back;
        back.reverser = Reverser::Reverse;
        back.throttle = 2;
        Controls ease;
        ease.reverser = Reverser::Reverse;
        Run(train, [&](double) { return std::fabs(train.Speed()) < 1.2 ? back : ease; },
            [&] { return train.Cars().back().position - train.Cars().back().spec.length / 2 < cut->Cars().front().position + cut->Cars().front().spec.length / 2 + 0.4; }, 2400);
        const Train::Coupling joined = train.CoupleBehind(*cut);
        Check(joined == Train::Coupling::Coupled, "backing on gently, it couples");
        Check(train.Cars().size() == 11 && cut->Cars().empty(), "the 4 cars are on the train again");
        // the brakes charge from the engine and come off; then it can pull them
        Controls pull;
        pull.reverser = Reverser::Forward;
        double wait = 0;
        while (wait < 240 && train.Cars().back().cylinder > 3) { train.Step(0.05, Controls{}); wait += 0.05; }
        Check(train.Cars().back().cylinder <= 3, "the brake pipe recharges and the cut's brakes release (s)", wait);
        pull.throttle = 4;
        const double before = train.HeadPosition();
        Run(train, [&](double) { return pull; }, [] { return false; }, 120);
        Check(train.HeadPosition() > before + 150, "and the whole train pulls away together (m)", train.HeadPosition() - before);

        // a hard coupling
        Train a = MakeTrain(level, 2, false, 12000);
        Train b = MakeTrain(level, 2, false, 11960);
        auto standing = b.Uncouple(-1);
        (void)standing;
        a.SetSpeed(-3.0);  // backing at nearly 7 mph
        Train lone(level);
        lone.AddCar(Boxcar(false));
        lone.PlaceAt(a.Cars().back().position - a.Cars().back().spec.length / 2 - lone.Cars().front().spec.length / 2 - 0.2);
        Check(a.CoupleBehind(lone) == Train::Coupling::Hard, "backing on at 7 mph is a hard coupling");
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

        // down a 2% with the easy lever at 30 mph: she's held there on the train brake, not run away
        {
            const TrackSpline down({{0, 0, 0}, {6000, 0, -120}, {12000, 0, -240}});
            Train fall(down);
            fall.AddSteamLocomotive(ArticulatedSteam(), ArticulatedSteamSpec(), SteamTender());
            for (int i = 0; i < 16; ++i) fall.AddCar(CoveredHopper(true));
            fall.PlaceAt(1500);
            EasyDriver lever;
            double fastest = 0;
            Run(fall, [&](double) { fastest = std::max(fastest, fall.Speed()); return lever.Drive(fall, 13.41, 0, 0.05); },
                [&] { return fall.HeadPosition() > 9000; }, 1500);
            Check(fastest < 13.41 + 3.6, "down the 2% the easy lever holds her near 30 mph on the train brake, never 8 mph over (top mph)", Mph(fastest));
            Check(fall.HeadPosition() > 9000, "and she still gets down the hill (m)", fall.HeadPosition());
            // then told to stop on the hill: she stops
            Train halt(down);
            halt.AddSteamLocomotive(ArticulatedSteam(), ArticulatedSteamSpec(), SteamTender());
            for (int i = 0; i < 16; ++i) halt.AddCar(CoveredHopper(true));
            halt.PlaceAt(4000);
            halt.SetSpeed(17.9);   // 40 mph
            EasyDriver stopper;
            Run(halt, [&](double) { return stopper.Drive(halt, 0.0, 0, 0.05); }, [&] { return std::fabs(halt.Speed()) < 0.1; }, 400);
            Check(std::fabs(halt.Speed()) < 0.5, "set to 0 at 40 mph down the 2%, she stops (mph)", Mph(halt.Speed()));

        }
    }

    // ---- Real ground: materials pile, stand, collapse and pack like the real thing ----
    {
        const double kPi = 3.14159265358979;
        // the slope of a pile's flank along +x, between a quarter and three quarters of the way to its foot
        auto flank = [&](const Ground& g, int c, double floor) {
            int foot = c;
            while (foot < g.NX() - 1 && g.Surface(foot, c) > floor + 0.01) ++foot;
            const int a = c + (foot - c) / 4, b = c + 3 * (foot - c) / 4;
            return std::atan((g.Surface(a, c) - g.Surface(b, c)) / ((b - a) * g.CellSize())) * 180 / kPi;
        };
        struct Pile { Material m; double lo, hi; const char* what; };
        for (const Pile& pile : {Pile{Material::Sand, 31, 37, "dry sand piles at its angle of repose, 34 deg"},
                                 Pile{Material::Gravel, 37, 43, "gravel piles at about 40 deg"},
                                 Pile{Material::Snow, 34, 42, "fresh snow piles at about 38 deg"},
                                 Pile{Material::Dirt, 33, 45, "dumped dirt piles at 35 to 45 deg"},
                                 Pile{Material::Mud, 6, 16, "mud slumps flat, about 12 deg"},
                                 Pile{Material::Coal, 35, 41, "dumped coal piles at about 38 deg (the yards' piles)"},
                                 Pile{Material::Ore, 33, 39, "crushed ore piles at about 36 deg"}})
        {
            Ground g(41, 41, 40, 0.1);
            g.FillTo(0.3, Material::Bedrock);
            const double before = g.Mass();
            g.Pour(20, 20, pile.m, 0.12);
            Check(flank(g, 20, 0.3) > pile.lo && flank(g, 20, 0.3) < pile.hi, pile.what, flank(g, 20, 0.3));
            Check(std::fabs(g.Mass() - before - 0.12 * Info(pile.m).density) < 0.5,
                  std::string("pouring ") + Info(pile.m).name + " makes and loses nothing (kg off)",
                  g.Mass() - before - 0.12 * Info(pile.m).density);
        }

        // undisturbed dirt holds a vertical cut up to its critical height (about 2.9 m), not beyond
        auto cut = [&](double depth) {
            Ground g(40, 4, 36, 0.25);
            g.FillTo(8.0, Material::Dirt);
            for (int j = 0; j < 4; ++j)
                for (int i = 20; i < 40; ++i)
                    for (int k = int((8.0 - depth) / 0.25); k < 36; ++k) g.At(i, j, k) = Cell{};
            g.Settle();
            return g.Surface(19, 1) - g.Surface(21, 1);   // the step at the cut's edge
        };
        Check(cut(2.0) > 1.9, "a 2 m vertical cut in undisturbed dirt stands", cut(2.0));
        Check(cut(5.0) < 3.4, "a 5 m vertical cut in dirt fails back to about its critical height", cut(5.0));

        // damp sand holds a small vertical face (a sandcastle), dry sand doesn't
        auto sandHole = [&](double water) {
            Ground g(30, 4, 20, 0.1);
            g.FillTo(1.0, Material::Sand);
            g.Wet(0, 29, 0, 3, water);
            for (int j = 0; j < 4; ++j)
                for (int i = 15; i < 30; ++i)
                    for (int k = 7; k < 20; ++k) g.At(i, j, k) = Cell{};
            g.Settle();
            return g.Surface(14, 1) - g.Surface(16, 1);
        };
        Check(sandHole(0.3) > 0.25, "damp sand holds a 0.3 m vertical face", sandHole(0.3));
        Check(sandHole(0.0) < 0.15, "dry sand won't: it slides to its slope", sandHole(0.0));

        // fresh snow packs down hard under a load, keeping its mass
        {
            Ground g(6, 6, 40, 0.05);
            g.FillTo(0.2, Material::Bedrock);
            for (int k = 4; k < 24; ++k)
                for (int j = 0; j < 6; ++j)
                    for (int i = 0; i < 6; ++i)
                    {
                        Cell& c = g.At(i, j, k);
                        c.material = Material::Snow;
                        c.fill = 1;
                        c.density = 100;
                        c.bond = 0.3f;
                    }
            const double mass = g.Mass(), depth = g.Surface(3, 3) - 0.2;
            g.Press(0, 5, 0, 5, 100e3);   // a loaded wheel or a plow's weight on it
            const double after = g.Surface(3, 3) - 0.2;
            Check(after < depth * 0.4, "1 m of fresh snow packs to under 0.4 m under 100 kPa (m)", after);
            Check(std::fabs(g.Mass() - mass) < 0.01 * mass, "packing snow keeps its mass (kg)", g.Mass() - mass);
            Check(Ground::CriticalHeight(g.At(3, 3, 5)) > 3.0, "packed snow stands a tall vertical face (m)",
                  Ground::CriticalHeight(g.At(3, 3, 5)));
        }

        // pressing snow on dirt packs both, and the snow stays a layer on top (it doesn't vanish into the dirt)
        {
            Ground g(4, 4, 20, 0.25);
            g.FillTo(0.5, Material::Bedrock);
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i)
                {
                    for (int k = 2; k < 10; ++k) g.At(i, j, k) = Cell{Material::Dirt, 1, 0.1f, 1400, 1};
                    g.At(i, j, 10) = Cell{Material::Snow, 1, 0, 250, 0.6f};
                }
            g.Press(0, 3, 0, 3, 150e3);
            Check(g.TopMaterial(1, 1) == Material::Snow, "pressed snow stays on top of the dirt");
        }

        // soaked dirt turns to mud and slumps out
        {
            Ground g(41, 41, 30, 0.1);
            g.FillTo(0.3, Material::Bedrock);
            g.Pour(20, 20, Material::Dirt, 0.1);
            const double steep = flank(g, 20, 0.3);
            g.Wet(0, 40, 0, 40, 1.0);
            Check(g.TopMaterial(20, 20) == Material::Mud, "soaked dirt turns to mud");
            Check(flank(g, 20, 0.3) < steep - 15, "and the pile slumps out flat (deg)", flank(g, 20, 0.3));
        }

        // digging beside piles on layered ground comes to rest, and nothing spreads into slivers up the air
        {
            Ground g(24, 24, 24, 0.25);
            g.FillTo(1.0, Material::Bedrock);
            for (int j = 0; j < 24; ++j)
                for (int i = 0; i < 24; ++i)
                    for (int k = 4; k < 11; ++k) g.At(i, j, k) = k < 10 ? Cell{Material::Dirt, 1, 0.1f, 1400, 1} : Cell{Material::Snow, 1, 0, 250, 0.6f};
            g.Pour(7, 12, Material::Sand, 0.8, false);
            g.Pour(16, 12, Material::Gravel, 0.8, false);
            g.Settle();
            const double before = g.Mass();
            const double dug = g.Dig(12.5, 6.5, 8.0, 1.0, false);
            const int passes = g.Settle(4000);
            int cells = 0;
            double top = 0;
            for (int k = 0; k < 24; ++k)
                for (int j = 0; j < 24; ++j)
                    for (int i = 0; i < 24; ++i)
                        if (g.At(i, j, k).material != Material::Air) { ++cells; top = std::max(top, (k + 1) * 0.25); }
            Check(passes < 4000, "a dig beside two piles comes to rest (passes)", passes);
            Check(top < 3.6, "and nothing climbs into the air (highest m)", top);
            Check(std::fabs(g.Mass() + dug - before) < 1.0, "and the mass adds up (kg off)", g.Mass() + dug - before);
        }

        // rock holds an overhang; loose ground with nothing under it falls in
        {
            Ground g(20, 4, 20, 0.25);
            g.FillTo(3.0, Material::Sand);
            g.FillBox(0, 19, 0, 3, 12, 13, Material::Rock);   // a rock layer 3.0 to 3.5 m up
            g.FillBox(0, 19, 0, 3, 14, 15, Material::Sand);    // sand on top of it
            g.Dig(10, 2, 8, 0.75);                              // dig a hole in the sand just under the rock
            Check(g.At(10, 1, 12).material == Material::Rock, "the rock over the hole stays up (an overhang)");
            Ground h(20, 4, 20, 0.25);
            h.FillTo(4.0, Material::Sand);
            const double mass = h.Mass();
            const double dug = h.Dig(10, 2, 6, 1.0);   // a hole deep in sand
            bool pocket = false;
            for (int k = 0; k < 15; ++k)
                if (h.At(10, 1, k).material == Material::Air && h.At(10, 1, k + 1).material == Material::Sand) pocket = true;
            Check(!pocket, "sand over a hole falls in: no pocket left under it");
            Check(std::fabs(h.Mass() + dug - mass) < 1.0, "what's dug out plus what's left is what was there (kg off)",
                  h.Mass() + dug - mass);
        }
    }

    // Living ground cover: dug ground is bare, greens over in the growing season, waits out the winter
    {
        Cover cover;
        cover.SetBase(std::vector<std::uint8_t>(64 * 64, 255), 64, 0.0, 0.0, 4.0);   // a full meadow, 256 m across
        cover.SetDay(150);                                                          // the end of May
        Check(std::fabs(cover.Grass(100, 100) - 1.0) < 1e-9, "untouched meadow stands full");
        cover.Clear(100, 100, 3.0);
        Check(cover.Grass(100, 100) < 1e-6, "dug ground is bare");
        Check(cover.Grass(110, 100) > 0.999, "a few metres off the hole the grass is untouched");
        Check(cover.TakeChanges().size() == 1 && cover.TakeChanges().empty(), "the change is reported once");
        cover.SetDay(150 + 14);
        const double twoWeeks = cover.Grass(100, 100);
        Check(twoWeeks > 0.35 && twoWeeks < 0.6, "about half back two weeks into summer", twoWeeks);
        cover.SetDay(150 + 60);
        Check(cover.Grass(100, 100) > 0.9, "nearly all back after two summer months", cover.Grass(100, 100));
        Cover winter;
        winter.SetBase(std::vector<std::uint8_t>(64 * 64, 255), 64, 0.0, 0.0, 4.0);
        winter.SetDay(340);                                                         // early December
        winter.Clear(50, 50, 2.0);
        winter.SetDay(340 + 60);                                                    // early February
        Check(winter.Grass(50, 50) < 0.01, "nothing grows back over the winter", winter.Grass(50, 50));
        winter.SetDay(340 + 200);                                                   // the next June
        Check(winter.Grass(50, 50) > 0.3, "it comes back the next spring", winter.Grass(50, 50));
        Check(Cover::GrowingDays(0, 365) > 120 && Cover::GrowingDays(0, 365) < 200, "a growing season of four to six months",
              Cover::GrowingDays(0, 365));
        Cover trodden;
        trodden.SetBase(std::vector<std::uint8_t>(64 * 64, 128), 64, 0.0, 0.0, 4.0);  // a thin meadow
        trodden.Trample(30, 30, 1.0, 0.6);
        const double t = trodden.Grass(30.25, 30.25);
        Check(t > 0.15 && t < 0.3, "trampling flattens most of what stands, in proportion", t);
        Check(trodden.AnyPatchIn(20, 20, 40, 40) && !trodden.AnyPatchIn(100, 100, 120, 120), "patches only where something happened");
    }

    // ---- Floods over the line (Dec 4) ----
    {
        // a flooded valley floor from 1,500 m to 3,500 m (over a mile); a 20-car train coming at it in notch 8
        auto through = [&](double overRail)
        {
            Train train = MakeTrain(level, 20, true, 1000);
            Weather w;
            w.waterOverRail = [overRail](const Vec3& p) { return p.x > 1500 && p.x < 3500 ? overRail : -1.0; };
            Controls c;
            c.reverser = Reverser::Forward;
            c.throttle = 8;
            train.SetSpeed(8.0);
            Run(train, [&](double) { return c; }, [&] { return train.TailPosition() > 3550; }, 1800, w);
            return train;
        };
        const Train shallow = through(-0.05), deep = through(0.15);
        Check(shallow.TailPosition() > 3550, "water just under the rail head: the train wades through", shallow.TailPosition());
        Check(deep.HeadPosition() < 3500 && deep.Speed() < 0.1, "6 in over the rail: the diesel's motors cut out and it coasts to a stand in the water",
              deep.HeadPosition());
    }

    // ---- High water shorts the track circuits (Dec 4) ----
    {
        TrackNetwork net(TestLinePoints(), TestLineSidings());
        Railway railway(net, 2400.0);
        railway.Update();
        auto stops = [&]() { int n = 0; for (const auto& sig : railway.Signals()) n += sig.aspect == Aspect::Stop ? 1 : 0; return n; };
        const int before = stops();
        const int block = railway.BlockCount() / 2;
        railway.SetFouled(block, true);
        railway.Update();
        const int during = stops();
        railway.SetFouled(block, false);
        railway.Update();
        Check(during >= before + 2 && stops() == before, "water over the rails in a block sets the signals into it to Stop, both ways (and clears after)", during - before);
    }

    // ---- Industries: a quarry loads hoppers, a plant empties them (Dec 4) ----
    {
        TrackSpline flat({{0, 0, 0}, {10000, 0, 0}, {20000, 0, 0}});
        Train train(flat);
        train.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
        for (int c = 0; c < 5; ++c) train.AddCar(CoveredHopper(false));
        train.AddCar(Boxcar(false));   // not a hopper: the chute passes it by
        train.PlaceAt(2000);
        Industry quarry{"Granite quarry", "crushed stone", true, 1500.0, 458.0, 2.0e6, 4.0e6, 83.0};
        const double before = train.TotalMass() + quarry.stock;
        double t = 0;
        int spotted = 0;
        // spot each car in turn: move the train so the car's under the chute (here, by placing it), let it fill
        for (double next = NextSpot(quarry, train); next > -1e8 && t < 7200; next = NextSpot(quarry, train))
        {
            train.PlaceAt(next);
            ++spotted;
            Spotting s;
            for (int k = 0; k < 20000 && !s.done; ++k) { s = Work(quarry, train, 0.1); t += 0.1; }
        }
        Check(spotted == 5, "the quarry loads each of the five hoppers in turn, not the boxcar", spotted);
        bool full = true;
        for (const auto& car : train.Cars()) if (car.spec.bulk) full = full && car.spec.loadMass >= car.spec.capacity - 1.0;
        Check(full, "every hopper leaves full (110 tons each)");
        Check(t > 5 * 200 && t < 5 * 260, "about 4 minutes a car under the chute (s for five)", t);
        Check(std::fabs(train.TotalMass() + quarry.stock - before - 83.0 * t) < 1000.0, "what goes into the cars came off the pile (and the crusher kept going)");
        Industry plant{"Ready-mix plant", "crushed stone", false, 1500.0, 300.0, 0.0, 1.0e6, 11.0};
        t = 0;
        for (double next = NextSpot(plant, train); next > -1e8 && t < 7200; next = NextSpot(plant, train))
        {
            train.PlaceAt(next);
            Spotting s;
            for (int k = 0; k < 20000 && !s.done; ++k) { s = Work(plant, train, 0.1); t += 0.1; }
        }
        bool empty = true;
        for (const auto& car : train.Cars()) if (car.spec.bulk) empty = empty && car.spec.loadMass <= 1.0;
        Check(empty, "the plant empties every hopper");
        Check(plant.stock > 4.0e5 && plant.stock < 5.5e5, "and has the stone in its bins, less what it's used (t)", plant.stock / 907.2);
    }

    // ---- Industries carry the economy's cargo in the right cars (Dec 6) ----
    {
        TrackSpline flat({{0, 0, 0}, {10000, 0, 0}, {20000, 0, 0}});
        Train train(flat);
        train.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
        CarSpec hopper = CoveredHopper(false);
        hopper.kind = CarKindOfId("ih_ohop1");
        CarSpec flatcar = Boxcar(false);
        flatcar.kind = CarKindOfId("ih_flat60_cbr");
        train.AddCar(hopper);
        train.AddCar(flatcar);
        train.AddCar(flatcar);
        train.PlaceAt(2000);
        Industry camp{"Logging camp", "logs", true, 1500.0, 300.0, 2.0e5, 4.0e5, 0.0};
        camp.cargo = int(Cargo::Logs);
        camp.x = 100; camp.y = 200; camp.clock = 50;
        int loaded = 0;
        for (double next = NextSpot(camp, train); next > -1e8 && loaded < 10; next = NextSpot(camp, train))
        {
            train.PlaceAt(next);
            ++loaded;
            Spotting s;
            for (int k = 0; k < 20000 && !s.done; ++k) s = Work(camp, train, 0.1);
        }
        Check(loaded == 2 && train.Cars()[1].spec.loadMass < 1.0, "logs go on the two flatcars, not in the hopper", loaded);
        Check(train.Cars()[2].spec.cargo == int(Cargo::Logs) && train.Cars()[2].spec.loadedX == 100 && train.Cars()[2].spec.loadedAt == 50,
              "a loaded car remembers its cargo and where and when it was loaded");
        Industry stone{"Ready-mix plant", "stone", false, 1500.0, 300.0, 0.0, 1.0e6, 0.0};
        stone.cargo = int(Cargo::Stone);
        Check(NextSpot(stone, train) < -1e8, "a stone pit has nothing to take from cars of logs");
        Industry mill{"Sawmill", "logs", false, 1500.0, 300.0, 0.0, 1.0e6, 0.0};
        mill.cargo = int(Cargo::Logs);
        double tons = 0, fromX = 0;
        for (double next = NextSpot(mill, train); next > -1e8 && tons < 1e6; next = NextSpot(mill, train))
        {
            train.PlaceAt(next);
            Spotting s;
            for (int k = 0; k < 20000 && !s.done; ++k) { s = Work(mill, train, 0.1); tons += s.moved / 907.2; if (s.car >= 0) fromX = s.fromX; }
        }
        Check(std::fabs(tons - 2 * 85000 / 907.2) < 1.0 && fromX == 100, "the sawmill takes in both cars of logs and knows where they came from", tons);
        Check(train.Cars()[2].spec.cargo == -1, "an emptied car is free for another load");
        Check(Carries("centerbeam", Cargo::Lumber) && Carries("tank car", Cargo::Oil) && !Carries("tank car", Cargo::Coal) &&
              DefaultCargo("covered hopper") == Cargo::Grain, "which cars carry what");
    }

    // ---- A flood loadout fills cars as the train creeps under it (Dec 7) ----
    {
        // research: hearth-workspace iron-horizon/research/2026-12-07-bulk-loading-and-dust (0.1-0.7 mph, 60-180 s a car)
        TrackSpline flat({{0, 0, 0}, {10000, 0, 0}, {20000, 0, 0}});
        Train train(flat);
        train.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
        CarSpec hopper = CoveredHopper(false);
        hopper.kind = CarKindOfId("ih_ohop1");
        for (int c = 0; c < 5; ++c) train.AddCar(hopper);
        Industry mine{"Coal mine", "coal", true, 3000.0, 1220.0, 1.0e7, 2.0e7, 0.0};
        mine.cargo = int(Cargo::Coal);
        mine.flood = true;
        const double creep = 0.5 * 0.44704;   // 0.5 mph
        train.PlaceAt(1000.0);
        double head = NextSpot(mine, train) - hopper.length * 0.5 - 2.0;   // the first car's leading end just short of the chute
        train.PlaceAt(head);
        double seconds = 0, firstFull = -1;
        for (int k = 0; k < 20000; ++k)
        {
            head += creep * 0.1;   // pulling through, the first car first
            train.PlaceAt(head);
            train.SetSpeed(creep);
            Work(mine, train, 0.1);
            seconds += 0.1;
            if (firstFull < 0 && train.Cars()[1].spec.loadMass >= train.Cars()[1].spec.capacity - 1.0) firstFull = seconds;
            if (train.Cars()[5].position > mine.spot + hopper.length) break;
        }
        bool allFull = true;
        for (int c = 1; c <= 5; ++c) allFull = allFull && train.Cars()[c].spec.loadMass >= train.Cars()[c].spec.capacity - 1.0;
        Check(allFull, "a flood loadout fills every car without the train stopping", seconds);
        Check(firstFull > 40.0 && firstFull < 180.0, "a car fills in about a minute at half a mile an hour (60-180 s at real loadouts)", firstFull);
    }

    // ---- Snow on the track (Dec 4) ----
    {
        // two diesels and 20 loaded cars at 30 mph into a stretch of snow from 1,500 m on
        auto into = [&](double depth)
        {
            TrackSpline flat({{0, 0, 0}, {10000, 0, 0}, {20000, 0, 0}});
            Train train(flat);
            train.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
            train.AddLocomotive(SixAxleDiesel(), SixAxleDieselPower());
            for (int c = 0; c < 20; ++c) train.AddCar(Boxcar(true));
            train.PlaceAt(1000);
            train.SetSpeed(13.4);
            Weather w;
            w.snowOnTrack = [depth](double s) { return s > 1500 ? depth : 0.0; };
            Controls c;
            c.reverser = Reverser::Forward;
            c.throttle = 8;
            double t = 0;
            while (t < 600 && train.HeadPosition() < 4000)
            {
                train.Step(0.05, c, w);
                t += 0.05;
            }
            return train;
        };
        const Train dusting = into(0.1), deep = into(0.9), drift = into(3.0);
        Check(dusting.HeadPosition() >= 4000, "4 in of snow: no trouble", dusting.HeadPosition());
        Check(deep.HeadPosition() >= 4000 && Mph(deep.Speed()) < Mph(dusting.Speed()) - 5, "3 ft of snow: it gets through, slower (mph)", Mph(deep.Speed()));
        Check(drift.HeadPosition() < 4000 && drift.Speed() < 0.5, "a 10 ft drift stops it (m in)", drift.HeadPosition() - 1500);
    }

    // ---- Erosion: running water carries the ground away (Dec 4) ----
    {
        // a 10 m ramp at 1 in 5 of the given material on bedrock, open at its foot, in an inch-an-hour storm for a
        // quarter of an hour of real time with a gully's stream (~2.5 gal a second) coming in at its top
        struct Result { double lost, massError, waterError, footRise; };
        auto storm = [](Material m, bool openFoot)
        {
            Ground g(40, 3, 16, 0.25);
            for (int i = 0; i < 40; ++i)
            {
                const double top = 0.5 + 0.2 * (i * 0.25);   // rises 1 in 5 to the east
                g.FillBox(i, i, 0, 2, 0, 0, Material::Bedrock);
                const int k = int(top / 0.25);
                g.FillBox(i, i, 0, 2, 1, k - 1, m);
                for (int j = 0; j < 3; ++j) g.Pour(i, j, m, (top - k * 0.25) * 0.0625, false);   // a smooth slope
            }
            g.SetOpenEdges(openFoot);
            const double mass0 = g.Mass();
            double upper0 = 0, foot0 = 0;
            for (int i = 20; i < 40; ++i) upper0 += g.Surface(i, 1);
            for (int i = 0; i < 20; ++i) foot0 += g.Surface(i, 1);
            const double inchPerSecond = 0.0254 / 3600.0;
            double rained = 0;
            for (int s = 0; s < 900; ++s)
            {
                g.Rain(inchPerSecond * 1.0);
                rained += inchPerSecond * 40 * 3 * 0.0625;
                // a stream from up the hill coming in at the top end (the ground above drains here)
                for (int j = 0; j < 3; ++j) g.AddWater(39, j, 0.05);
                rained += 3 * 0.05 * 0.0625;
                g.FlowStep(1.0);
            }
            double upper = 0, foot = 0;
            for (int i = 20; i < 40; ++i) upper += g.Surface(i, 1);
            for (int i = 0; i < 20; ++i) foot += g.Surface(i, 1);
            Result r;
            r.lost = (upper0 - upper) / 20.0;
            r.massError = std::fabs(g.Mass() + g.Sediment() + g.SedimentExported() - mass0) / mass0;
            r.waterError = std::fabs(g.WaterVolume() + g.WaterSoaked() + g.WaterExported() - rained) / rained;
            r.footRise = (foot - foot0) / 20.0;
            return r;
        };
        const Result sand = storm(Material::Sand, true), gravel = storm(Material::Gravel, true),
                     rock = storm(Material::Rock, true), dirt = storm(Material::Dirt, true), basin = storm(Material::Sand, false);
        Check(sand.massError < 1e-6, "erosion makes and loses no ground (held + carried + carried off)", sand.massError);
        Check(sand.waterError < 1e-6, "no water made or lost (standing + soaked in + run off)", sand.waterError);
        Check(sand.lost > 0.005, "running water cuts into a sand slope (m off the upper half)", sand.lost);
        Check(dirt.lost < sand.lost, "dirt holds better than sand (cohesion)", dirt.lost);
        Check(gravel.lost < sand.lost * 0.5, "gravel needs far faster water to move", gravel.lost);
        Check(std::fabs(rock.lost) < 1e-9 && rock.massError < 1e-9, "rock doesn't wash away", rock.lost);
        Check(basin.footRise > 0.0, "what the stream cuts from the slope settles where it meets standing water (m built up under the pond)", basin.footRise);
    }

    // ---- Ponds: water trapped in hollows (Dec 4) ----
    {
        // a bowl 100 m across and 3 m deep (a cone), with 10 acres of slope draining into it
        Ponds::Basin bowl;
        bowl.bottom = 100.0f;
        bowl.brim = 103.0f;
        bowl.catchment = 40000.0f;
        for (int k = 0; k < Ponds::Levels; ++k)
        {
            const double d = 3.0 * k / (Ponds::Levels - 1), r = 50.0 * d / 3.0;
            bowl.area[k] = float(3.14159 * r * r);
            bowl.volume[k] = float(3.14159 * r * r * d / 3.0);
        }
        Ponds ponds;
        ponds.Add(bowl);
        const double inch = 0.0254, hour = 3600.0;
        // an inch an hour of heavy rain for an hour, half of it running off the slope (real numbers, real clock)
        ponds.Step(hour, 0.5 * inch / hour, inch / hour, 0.0);
        const double after = ponds.Water(0);
        Check(std::fabs(after - (0.5 * inch * (40000.0 - 0.0) + 0.0)) < 30.0, "a storm's run-off gathers in the hollow, by volume", after);
        Check(ponds.Level(0) > 100.0f && ponds.Level(0) < 103.0f, "it stands as a pond part way up", ponds.Level(0) - 100.0f);
        // keep it raining: it fills to the brim, and everything past that spills on downstream (none is lost or made)
        double in = after;
        for (int h = 0; h < 30; ++h)
        {
            const double a = ponds.Area(0);
            in += (0.5 * inch * (40000.0 - a) + inch * a);
            ponds.Step(hour, 0.5 * inch / hour, inch / hour, 0.0);
        }
        const double spilled = ponds.TakeSpilled();
        Check(ponds.Full() == 1, "a long wet spell fills it to the brim", ponds.Water(0) / ponds.Capacity(0));
        Check(std::fabs(in - (ponds.Water(0) + spilled)) < in * 0.03, "water in = water held + water spilled", (ponds.Water(0) + spilled) / in);
        // dry weather: a quarter inch a day from its surface; a 3 ft deep pond lasts months, not hours
        int days = 0;
        while (ponds.Wet() && days < 2000)
        {
            ponds.Step(86400.0, 0.0, 0.0, 0.25 * inch / 86400.0);
            ++days;
        }
        Check(days > 60 && days < 1500, "a brim-full pond dries out over months of dry weather", days);
    }

    // Track kinds (Dec 4, the owner: "just as many types of track like trainz 22"): real US rules
    {
        Check(ClassMaxMph(4, false) == 60.0 && ClassMaxMph(4, true) == 80.0, "FRA Class 4: 60 mph freight, 80 passenger");
        Check(ClassMaxMph(1, false) == 10.0 && ClassMaxMph(0, true) == 0.0, "Class 1 freight 10 mph; no passengers on excepted track");
        Check(std::fabs(DegreeOfCurve(RadiusForDegree(6.0)) - 6.0) < 1e-6, "degree of curve and radius turn round");
        Check(std::fabs(RadiusForDegree(1.0) - 5729.65) < 0.5, "a 1 degree curve is 5,730 ft radius (chord)", RadiusForDegree(1.0));
        // our 300 m horseshoes: about a 5.8 degree curve; with 4 in of elevation and 3 in unbalance, about 41 mph
        const double d = DegreeOfCurve(300.0 / 0.3048);
        Check(d > 5.7 && d < 5.95, "300 m is about a 5.8 degree curve", d);
        const double v = CurveMaxMph(d, 4.0);
        Check(v > 39.0 && v < 43.0, "the horseshoe with 4 in elevation is good for about 41 mph", v);
        Check(DesignElevationInches(1.0, 70.0) == 2.0, "a 1 degree curve at 70 mph gets 2 in (balanced 3.4 less 1.5)", DesignElevationInches(1.0, 70.0));
        Check(DesignElevationInches(10.0, 80.0) == 6.0, "elevation stops at 6 in");
        Check(SpiralLengthFt(4.0, 3.0, 40.0) >= 248.0, "a 4 in curve at 40 mph needs at least a 248 ft spiral", SpiralLengthFt(4.0, 3.0, 40.0));
        TrackSpec yard = FindPreset("yard")->spec;
        Check(TrackMaxMph(yard, false) == 10.0, "yard track is restricted speed, 10 mph");
        Check(TrackMaxMph(FindPreset("modern-main")->spec, true) == 80.0, "a modern main (Class 4) is good for 80 passenger");
        Check(RailFor(136).height > 7.2 && RailFor(90).height < 5.7, "136 lb rail stands 7 5/16 in, 90 lb 5 5/8 in");
        Check(TrackPresets().size() >= 14, "at least 14 ready-made kinds of track", double(TrackPresets().size()));
        // the ride: worn track lies far rougher than new, and never past the FRA limit for its class
        TrackSpec good = FindPreset("modern-main")->spec, worn = good;
        good.condition = 1.0;
        worn.condition = 0.0;
        double roughGood = 0, roughWorn = 0, worst = 0;
        for (double x = 0; x < 5000.0; x += 1.0)
        {
            roughGood = std::max(roughGood, std::fabs(LieAt(good, x).verticalFt));
            roughWorn = std::max(roughWorn, std::fabs(LieAt(worn, x).verticalFt));
            worst = std::max(worst, std::fabs(LieAt(worn, x).verticalFt - LieAt(worn, x + 62.0).verticalFt * 0.5 - LieAt(worn, x - 62.0).verticalFt * 0.5) * 12.0);
        }
        Check(roughWorn > 3.0 * roughGood, "worn track lies at least 3 times rougher than freshly surfaced", roughWorn / roughGood);
        Check(worst <= SurfaceLimitInches(4) * 1.05, "even worn out it stays inside the Class 4 surface limit (2 in in 62 ft)", worst);
        // jointed rail clicks every 19.5 ft (staggered 39 ft rails); welded never
        int clicks = 0, weldedClicks = 0;
        bool was = false;
        for (double x = 0; x < 390.0; x += 0.1)
        {
            const bool at = LieAt(FindPreset("1950s-main")->spec, x).atJoint;
            if (at && !was) ++clicks;
            was = at;
            if (LieAt(good, x).atJoint) ++weldedClicks;
        }
        Check(clicks >= 20 && clicks <= 21, "390 ft of jointed rail: 20 joints under a wheel", clicks);
        Check(weldedClicks == 0, "welded rail has no joints");
        // wear: 30 million tons takes a modern main from 85% to about 55%; a weedy branch wears many times faster
        const double after = Wear(FindPreset("modern-main")->spec, 30e6);
        Check(after > 0.5 && after < 0.6, "30 million gross tons wears a modern main to about 55%", after);
        TrackSpec weedy = FindPreset("weedy-branch")->spec;
        Check((weedy.condition - Wear(weedy, 1e6)) > 8.0 * (0.85 - Wear(FindPreset("modern-main")->spec, 1e6)), "a weedy branch wears many times faster");
        std::printf("     %s\n", Describe(FindPreset("1950s-main")->spec).c_str());
    }

    // The test line's speed limits, from its track and curves (no hand-written limits)
    {
        const TrackSpline main(TestLinePoints());
        const LinePlan plan = TestLinePlan(main.Length(), TestLineSidings());
        const std::vector<SpeedZone> zones = PostedSpeeds(main, plan, false);
        double lo = 1e9, hi = 0, shortestInside = 1e9;
        for (size_t i = 0; i < zones.size(); ++i)
        {
            lo = std::min(lo, zones[i].mph);
            hi = std::max(hi, zones[i].mph);
            if (i > 0 && i + 1 < zones.size()) shortestInside = std::min(shortestInside, zones[i].to - zones[i].from);
            std::printf("     %5.2f - %5.2f mi: %.0f mph\n", zones[i].from / 1609.344, zones[i].to / 1609.344, zones[i].mph);
        }
        Check(ZoneMph(zones, 100.0) == 10.0, "the yard is 10 mph");
        Check(hi == 60.0, "the open main is Class 4 freight speed, 60 mph", hi);
        Check(lo == 10.0, "nothing slower than the yards", lo);
        Check(zones.size() >= 5 && zones.size() <= 30, "a timetable's worth of zones, not hundreds", double(zones.size()));
        Check(shortestInside >= 0.4 * 1609.344 - 1.0 || zones.size() <= 2, "no posted zone shorter than 0.4 mi", shortestInside / 1609.344);
        // the 300 m horseshoes (5.8 degrees) are elevated 5 in for 40 mph: good for 44, posted 40
        bool horseshoe40 = false;
        for (double s = 0; s < main.Length(); s += 50.0)
        {
            const TrackPoint p = main.At(s);
            if (p.radius > 0 && p.radius < 320.0)
            {
                horseshoe40 = horseshoe40 || ZoneMph(zones, s) == 40.0;
                Check(ZoneMph(zones, s) <= 40.0, "never faster than 40 on a horseshoe");
                const double inches = std::sin(std::fabs(p.bank)) * 1.509 / 0.0254;
                Check(inches > 4.5 && inches <= 6.0, "a horseshoe is elevated about 5 in", inches);
                break;
            }
        }
        Check(horseshoe40, "a horseshoe is posted 40 mph");
        // AREMA spirals: the line's 150 m easements are long enough for its tightest curves at their posted speed
        const double degree = DegreeOfCurve(300.0 / 0.3048), ea = DesignElevationInches(degree, 40.0);
        const double eu = std::max(0.0, 0.0007 * degree * 40.0 * 40.0 - ea);
        Check(150.0 / 0.3048 >= SpiralLengthFt(ea, eu, 40.0), "150 m easements meet AREMA for the 5.8 degree curves", SpiralLengthFt(ea, eu, 40.0));
        // the timetable rule: a train slows for a lower limit before reaching it, and keeps to it until its rear clears
        const std::vector<SpeedZone> test = {{0, 3000, 60}, {3000, 5000, 40}, {5000, 9000, 60}};
        Check(AllowedMph(test, 1000, 0, 1) == 60.0, "far from the curve: 60");
        const double near = AllowedMph(test, 2700, 1700, 1);
        Check(near > 40.0 && near < 45.0, "300 m short of a 40: braking down to it", near);
        Check(AllowedMph(test, 5300, 4500, 1) == 40.0, "head past the end, rear still in it: 40");
        Check(AllowedMph(test, 6000, 5200, 1) == 60.0, "rear clear: back to 60");
        Check(AllowedMph(test, 4900, 5700, -1) == 40.0, "westbound in the 40 too");
        Check(TurnoutMph(10) == 20.0 && TurnoutMph(20) == 40.0, "No. 10 turnout 20 mph, No. 20 40 mph");
    }

    // A loop (the owner, Dec 4: "connect in a massive loop"): distances wrap, no kink at the join
    {
        std::vector<Vec3> ring;
        for (int i = 0; i <= 72; ++i) ring.push_back({500.0 * std::cos(i * M_PI / 36), 500.0 * std::sin(i * M_PI / 36), 0});
        const TrackSpline loop(ring);
        const TrackPoint a = loop.At(5.0), b = loop.At(loop.Length() + 5.0), c = loop.At(-loop.Length() + 5.0);
        const TrackPoint j0 = loop.At(loop.Length() - 0.5), j1 = loop.At(0.5);
        Check(loop.Closed() && (a.position - b.position).Length() < 1e-6 && (a.position - c.position).Length() < 1e-6 &&
              j0.forward.Dot(j1.forward) > 0.9999 && std::fabs(loop.Length() - 2 * M_PI * 500) < 2.0,
              "a loop wraps its distances and runs through the join with no kink");
    }

    // Defect detectors (track plan step 3)
    Check(TestDetector(), "a detector counts the axles, reads the speed, and calls a braked car's hot wheels by axle");

    // Turnouts by number (track plan step 2)
    {
        const TurnoutGeometry t10 = TurnoutFor(10);
        Check(std::fabs(t10.frogAngleDeg - 5.725) < 0.01, "a No. 10 frog is 5 deg 43 min", t10.frogAngleDeg);
        Check(t10.leadRadiusFt > 850.0 && t10.leadRadiusFt < 1050.0, "a No. 10's lead curve is about 950 ft (6 degrees)", t10.leadRadiusFt);
        Check(t10.divergingMph == 20.0, "No. 10: 20 mph diverging");
        double last = 0;
        bool gentler = true;
        for (int n : TurnoutNumbers()) { const TurnoutGeometry t = TurnoutFor(n); gentler = gentler && t.leadRadiusFt > last; last = t.leadRadiusFt; }
        Check(gentler, "each bigger number is a gentler curve");
        Check(TurnoutFor(6).degreeOfCurve > 10.0 && TurnoutFor(20).degreeOfCurve < 2.5, "a No. 6 is a yard-tight curve, a No. 20 main-line gentle");
        // the diverging rail reaches the gauge's width out at the frog
        Check(std::fabs(TurnoutOffsetFt(t10, t10.leadFt) - 56.5 / 12.0) < 0.15, "the diverging rail is a gauge out at the frog", TurnoutOffsetFt(t10, t10.leadFt));
        const double fouling = FoulingPointFt(t10);
        Check(fouling > t10.leadFt && fouling < 250.0, "a No. 10's fouling point is past the frog, under 250 ft", fouling);
        const double x10 = CrossoverLengthFt(10);
        Check(x10 > 2.0 * t10.leadFt && x10 < 300.0, "a No. 10 crossover between 14 ft centres is under 300 ft", x10);
        Check(DiamondFor(90.0) == DiamondKind::Rigid && DiamondFor(8.0) == DiamondKind::MovablePoint && DiamondFor(3.0) == DiamondKind::TooFlat,
              "rigid diamonds down to 14 degrees, movable points below, none flatter than about 5.5");
        // the test line's 80 m siding turnouts: about what a No. 10 needs to reach 14 ft centres
        const double reach = FoulingPointFt(t10, 14.0);
        Check(reach * 0.3048 > 55.0 && reach * 0.3048 < 90.0, "a No. 10 reaches 14 ft centres in about 80 m, as the test line's sidings do", reach * 0.3048);
    }


    // ----------------------------------------------------------------------------- towns and industry (Dec 6)
    {
        // a world with two towns 10 miles apart, each with a station; a farm and a food plant on their sidings
        auto build = [](bool linked, bool fed) {
            World w;
            const int a = AddStation(w, "Hollis", 0, 0);
            const int b = AddStation(w, "Pinecrest", 16093, 0);
            SeedTown(w, "Hollis", a, 0.0, 2);
            SeedTown(w, "Pinecrest", b, 0.0, 2);
            if (linked) { w.linked[size_t(a)][size_t(b)] = 1; w.linked[size_t(b)][size_t(a)] = 1; }
            (void)fed;
            return w;
        };
        World w = build(false, false);
        Check(w.towns.size() == 2 && w.roads.size() > 8 && w.lots.size() > 40, "a seeded town lays a street grid with lots", double(w.lots.size()));
        int built = 0, shops = 0, homes = 0;
        for (const Lot& l : w.lots)
        {
            built += l.level > 0;
            shops += l.zone == Zone::Commercial;
            homes += l.zone == Zone::Residential;
        }
        Check(built > 10 && shops > 0 && homes > shops, "it starts built up, with homes and a main street of shops", double(built));
        Tick(w);
        Check(w.towns[0].population > 50 && w.towns[0].population < 2000, "a size-2 town starts with a few hundred people", double(w.towns[0].population));

        // industry: a farm makes grain and livestock, a food plant makes food only once it gets both
        {
            World f;
            const int s1 = AddStation(f, "Farm siding", 0, 0);
            const int s2 = AddStation(f, "Plant siding", 32186, 0);   // 20 miles
            const int farm = AddPlant(f, IndustryKind::Farm, "Kessler Farms", 0, 0, s1);
            const int mill = AddPlant(f, IndustryKind::FoodPlant, "Valley Foods", 32186, 0, s2);
            for (int i = 0; i < 1440; ++i) Tick(f);   // an hour of real time
            const double grain = f.plants[size_t(farm)].stock[size_t(Cargo::Grain)];
            Check(grain > 190 && grain < 300, "a farm grows about 210 tons of grain an hour (a bit more as it grows)", grain);
            Check(f.plants[size_t(mill)].stock[size_t(Cargo::Food)] == 0.0, "a food plant with nothing coming in makes nothing");
            const double g = Collect(f, s1, Cargo::Grain, 100.0);
            const double l = Collect(f, s1, Cargo::Livestock, 43.0);
            Check(std::fabs(g - 100.0) < 1e-6 && l > 40.0, "cars load what the farm has on hand", g + l);
            const double pay = Deliver(f, s2, Cargo::Grain, g, 0, 0, 1.0);
            Deliver(f, s2, Cargo::Livestock, l, 0, 0, 1.0);
            Check(pay > 100.0 && pay < 140.0, "100 tons of grain 20 miles on time pays about $120", pay);
            const double late = Deliver(f, s2, Cargo::Grain, 0.0, 0, 0, 1.0);
            Check(late == 0.0, "an empty delivery pays nothing");
            for (int i = 0; i < 200; ++i) Tick(f);
            Check(f.plants[size_t(mill)].stock[size_t(Cargo::Food)] > 25.0, "with both delivered the food plant makes food",
                  f.plants[size_t(mill)].stock[size_t(Cargo::Food)]);
            Check(Deliver(f, s2, Cargo::Coal, 50, 0, 0, 1.0) == 0.0, "nobody at the food plant takes coal: no pay");
            // a load that takes too long pays less (livestock: fresh 4 hours)
            World f2 = f;
            const double quick = Deliver(f, s2, Cargo::Livestock, 10, 0, 0, 2.0);
            const double slow = Deliver(f2, s2, Cargo::Livestock, 10, 0, 0, 10.0);
            Check(slow < quick * 0.6, "livestock 10 hours on the way pays much less than in 2", slow / quick);
            // a farm nobody serves piles up and shrinks; one whose grain is carried away grows
            World idle = f, busy = f;
            idle.plants[size_t(farm)].level = 2;
            busy.plants[size_t(farm)].level = 2;
            for (int i = 0; i < 1440 * 14; ++i)    // 14 hours: the idle farm's piles fill in about 6
            {
                Tick(idle);
                Tick(busy);
                Collect(busy, s1, Cargo::Grain, 1e9);
                Collect(busy, s1, Cargo::Livestock, 1e9);
            }
            Check(idle.plants[size_t(farm)].level == 1, "a farm nobody serves shrinks", idle.plants[size_t(farm)].level);
            Check(busy.plants[size_t(farm)].level >= 3, "a farm whose output is carried away grows", busy.plants[size_t(farm)].level);
        }

        // towns: one served well and fed grows; one with no trains stalls
        {
            World served = build(true, true), lonely = build(false, false);
            const int a = 0, b = 1;
            Tick(served); Tick(lonely);
            const int start = served.towns[0].population;
            double hours = 0;
            for (int day = 0; day < 1800; ++day)   // 75 minutes of real time
            {
                hours += served.secondsPerDay / 3600.0;
                // a train each way every 15 minutes, with food, goods, fuel, lumber and concrete
                if (day % 360 == 0)
                {
                    for (int s : {a, b})
                    {
                        Stopped(served, s);
                        for (Cargo c : {Cargo::Food, Cargo::Goods, Cargo::Fuel, Cargo::Lumber, Cargo::Concrete})
                            Deliver(served, s, c, 120.0, 30000, 0, 1.0);
                    }
                }
                Tick(served);
                Tick(lonely);
            }
            const int grown = served.towns[0].population, stalled = lonely.towns[0].population;
            Check(served.towns[0].Served() > 0.5, "four trains an hour is good service", served.towns[0].Served());
            Check(grown > start * 1.5, "a served, supplied town grows", double(grown) / start);
            Check(grown > stalled * 1.3, "it outgrows a town with no trains", double(grown) / std::max(1, stalled));
            int big = 0;
            for (const Lot& l : served.lots) big += l.town == 0 && l.level >= 3;
            Check(big > 5, "its buildings level up to 3 and more near the station", big);
            Check(served.towns[0].ring >= 3 || served.towns[1].ring >= 3, "a growing town lays new streets by itself",
                  served.towns[0].ring);
            // riders: none between unlinked towns, plenty between linked ones
            Check(lonely.stations[0].waiting[size_t(Cargo::Passengers)] == 0.0, "no riders where no train links the towns");
            Check(served.stations[0].ridersTo[1] > 5.0, "riders wait for the linked town", served.stations[0].ridersTo[1]);
            std::vector<int> aboard;
            const int got = Board(served, a, {b}, 40, aboard);
            Check(got > 0 && got <= 40 && aboard[0] == got, "a train boards riders up to its seats", got);
            const double before = served.money;
            const double fare = Fare(served, a, b, got, 0.5);
            Check(fare > 0 && std::fabs(served.money - before - fare) < 1e-6, "fares go to the company", fare);
        }

        // the player: a road lays lots, zoning paints them, they build when there's demand, bulldozing clears
        {
            World p = build(true, true);
            const size_t before = p.lots.size();
            const int r = AddRoad(p, {{{-300.0, 900.0}}, {{300.0, 900.0}}});
            Check(r >= 0 && p.roads[size_t(r)].built && p.lots.size() >= before + 60, "a player road gets lots along both sides",
                  double(p.lots.size() - before));
            Check(p.roads[size_t(r)].town == 0, "the road joins the nearest town");
            const int z = ZoneArea(p, 0, 900, 400, Zone::Residential);
            Check(z >= 60, "zoning paints the road's lots", z);
            p.towns[0].demand[size_t(Zone::Residential)] = 1.0;
            for (int i = 0; i < 400; ++i)
            {
                p.towns[0].stock = {500, 500, 500, 500, 500};
                Tick(p);
                p.towns[0].demand[size_t(Zone::Residential)] = std::max(p.towns[0].demand[size_t(Zone::Residential)], 0.5);
            }
            int up = 0;
            for (size_t i = before; i < p.lots.size(); ++i) up += p.lots[i].level > 0;
            Check(up > 10, "zoned lots build when the town wants homes", up);
            const int cleared = Bulldoze(p, 0, 900, 50, false);
            Check(cleared > 0, "bulldozing clears buildings", cleared);
            const int roads = Bulldoze(p, 300, 900, 5, true);
            Check(roads == 1 && p.roads[size_t(r)].points.empty(), "bulldozing a road's end removes it");
        }

        // the same seed grows the same towns
        {
            World x = build(true, true), y = build(true, true);
            for (int i = 0; i < 300; ++i) { Stopped(x, 0); Stopped(y, 0); Tick(x); Tick(y); }
            bool same = x.lots.size() == y.lots.size();
            for (size_t i = 0; same && i < x.lots.size(); ++i) same = x.lots[i].level == y.lots[i].level;
            Check(same, "the same seed grows the same town");
        }
    }

    std::printf(g_failed ? "%d failed\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
