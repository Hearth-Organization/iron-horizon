#pragma once
// Iron Horizon: what track a line is built from, stretch by stretch, and the speed limits that follow from it (Dec 4).
// The limits come out of the track itself, the way a real railroad's timetable does: the track's FRA class and use,
// each curve's degree and superelevation (FRA 213.57), and the turnouts' numbers, rounded down to 5 mph and posted in
// zones long enough to drive to. Plain C++.

#include "Track.h"
#include "TrackKind.h"

#include <vector>

namespace IronHorizon::Sim
{
    struct TrackStretch
    {
        double from = 0, to = 0;   // main-line metres
        TrackSpec spec;
    };

    struct LinePlan
    {
        TrackSpec main;                       // the main line's own track
        std::vector<TrackStretch> stretches;  // stretches of other track on the main (yards, an old section), later ones win
        std::vector<TrackSpec> sidings;       // one per siding, in the network's order
        int turnoutNumber = 10;               // the sidings' switches
        double curveDesignMph = 40.0;         // the curves' superelevation is set for this speed (TrackSpline::DesignMph)
        const TrackSpec& MainAt(double main) const;
        const TrackSpec& SidingSpec(int siding) const;
    };

    // The diverging speed through a turnout of this number (No. 6: 10 mph .. No. 24: 50 mph).
    double TurnoutMph(int number);

    struct SpeedZone
    {
        double from = 0, to = 0, mph = 0;     // main-line metres
    };
    // The posted speed limits along the main line, for freight (passenger: false) or passenger trains.
    std::vector<SpeedZone> PostedSpeeds(const TrackSpline& main, const LinePlan& plan, bool passenger);
    double ZoneMph(const std::vector<SpeedZone>& zones, double main);
    // The fastest a train may run now: no faster than any zone its train is in (a train keeps to a limit until its rear
    // is past the end of it), and slow enough to brake (decel m/s^2) down to any lower limit ahead by the time its
    // head reaches it. dir +1: running toward higher main-line distances.
    double AllowedMph(const std::vector<SpeedZone>& zones, double headMain, double rearMain, int dir, double decel = 0.11);

    // The test line: modern main line, yard track at both ends and on yard sidings, the others passing sidings.
    LinePlan TestLinePlan(double mainLength, const std::vector<SidingSpec>& sidings);
}
