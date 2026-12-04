#pragma once
// Iron Horizon: running a single-track railway with trains both ways, plain C++ (no engine headers).
//
// Signals stand at every block boundary facing both ways. Each siding is a passing place: around it (its zone) the
// main and the siding are separate blocks. Between the sidings the single track runs in stretches, and a stretch can
// only be used one way at a time: the first train to ask for it gets it for its direction, and the signals at the
// other end show Stop to anything going the other way until that train is clear of the stretch (like absolute
// permissive block). So two trains meet at a siding: one is lined into it and waits at its far signal while the
// other goes by on the main.
//
// Every train runs along its own route (its own copy of the line, lined through the sidings it takes; a westbound
// train runs along that route turned round), and all of them are placed on the one railway by main-line distance.

#include "Signals.h"
#include "Track.h"

#include <vector>

namespace IronHorizon::Sim
{
    class Railway
    {
    public:
        Railway(const TrackNetwork& line, double spacing);

        // A train on the railway: its own route (lined for the sidings it takes), and which way it runs. A westbound
        // train's own distances run along a ReversedTrack of that route.
        int Add(const Train* train, const TrackNetwork* route, bool westbound);

        // The train for a movement was rebuilt (a different engine on the same route).
        void SetTrain(int movement, const Train* train) { m_moves[movement].train = train; }

        void Update();

        struct Ahead
        {
            bool valid = false;
            double distance = 0, afterDistance = 0;   // along the train's own route, m
            Aspect aspect = Aspect::Clear, after = Aspect::Clear;
            double id = 0;                            // which signal (its main-line position)
        };
        Ahead SignalsAhead(int movement) const;

        struct SignalInfo { double main; bool westbound; Aspect aspect; int zoneSiding; };  // zoneSiding: the siding beside it, or -1
        // every signal and what it shows to a train lined along the main
        std::vector<SignalInfo> Signals() const;

        // Track circuits shorted by water over the rail (Dec 4: floods): a block with water standing over its rails reads as
        // occupied, so the signals into it show Stop, as real track circuits do in high water.
        int BlockCount() const { return int(m_bounds.size()) + 1; }
        // the stretch of main line a block covers, m
        std::pair<double, double> BlockRange(int block) const;
        void SetFouled(int block, bool fouled);
        bool Fouled(int block) const { return block >= 0 && block < int(m_fouled.size()) && m_fouled[block]; }

        // Two trains on the same track at the same place: a collision.
        bool Clash() const { return m_clash; }
        // Where a train is, by main-line distance, and on which siding (-1: main) its head is.
        TrackNetwork::Place HeadPlace(int movement) const;

    private:
        struct Movement { const Train* train; const TrackNetwork* route; bool westbound; };
        struct Zone { double start, end; int siding; };
        struct Section { int block = -1; int siding = -1; };    // a main block, or a siding

        TrackNetwork::Place PlaceOf(const Movement& m, double routeDistance) const;
        double MainToRoute(const Movement& m, double main) const;
        int BlockAt(double main) const;
        int StretchOfBlock(int block) const;
        int ZoneOfBlock(int block) const;
        Aspect AspectFor(int movement, int boundary, bool westbound, int depth) const;

        const TrackNetwork& m_line;
        std::vector<double> m_bounds;          // block boundaries, main-line distance
        std::vector<Zone> m_zones;
        std::vector<std::pair<double, double>> m_stretches;
        std::vector<Movement> m_moves;
        // occupancy: which movements are in each main block and each siding
        std::vector<std::vector<int>> m_blockUsers, m_sidingUsers;
        std::vector<int> m_stretchHolder;      // the movement holding each stretch, or -1
        std::vector<bool> m_fouled;            // blocks with water over the rail
        bool m_clash = false;
    };

    // The AI driver, for a train on a Railway.
    Controls DriveOnRailway(AutoDriver& driver, const Train& train, const Railway& railway, int movement, double speedLimit, double dt);
}
