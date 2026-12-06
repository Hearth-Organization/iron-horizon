#pragma once
// Made by Tools/make_town_sites.py: the towns, at their stations (StationData index), their grid's
// heading (radians, along the track) and starting size. The ground under each is graded to a bench to match
// (make_world.py town_beds). Don't edit by hand.

namespace IronHorizon::Sim::TownSites
{
    // left, right: how many blocks a town reaches back from the track on its left (+v) and right (-v) (a mountainside
    // town is a shelf along the line, growing along it; 0: none that side); along: how many blocks each way along it
    struct Site { const char* name; int station; double x, y, angle; int size; int left, right, along; };
    inline constexpr Site Sites[] = {
        {"Redrock Union Station", 8, -3446.7, -3269.2, -0.99694, 4, 6, 6, 6},
        {"Union Station (Circle Line)", 9, -9232.5, 6335.9, -0.12280, 4, 6, 6, 6},
        {"Hollis", 0, -4410.9, 6170.0, 0.39378, 2, 4, 4, 4},
        {"Timber Ridge", 1, -2736.7, 6297.9, -0.00905, 2, 4, 0, 7},
        {"Pinecrest", 2, -4991.6, 3943.6, -1.52805, 2, 1, 0, 3},
        {"Saddleback", 3, 1923.1, 3794.3, -1.62923, 2, 0, 1, 7},
        {"Granite Gap", 4, -3559.0, 1649.5, -2.58582, 2, 1, 0, 3},
        {"Fourmile", 5, 976.0, -148.0, -1.47410, 2, 3, 4, 3},
        {"Juniper Flats", 6, -6936.5, -3017.3, 2.34612, 2, 4, 4, 4},
        {"Three Canyons", 7, -9198.5, 1148.4, 1.71277, 2, 4, 0, 7},
        {"Lakefront (Circle Line)", 11, -7296.7, 6928.4, 0.89949, 1, 3, 3, 3},
        {"North Hill (Circle Line)", 14, -8961.3, 8051.9, -2.98138, 1, 3, 3, 3},
        {"Westbrook", 20, -11900.8, 7592.4, 3.04192, 1, 3, 3, 3},
        {"Paper Mill Road", 23, -11201.6, 5207.2, -2.91674, 1, 3, 3, 3},
        {"Shoreview", 24, -6001.2, 7842.6, -0.15717, 1, 3, 3, 3},
        {"Redrock West (Metro Line 1)", 30, -6054.9, -4282.3, -0.34531, 1, 3, 3, 3},
        {"Fairgrounds (Metro Line 1)", 32, -4458.6, -4844.5, -0.09415, 1, 3, 3, 3},
        {"Eastside (Metro Line 1)", 35, -1071.6, -2716.8, 0.35116, 1, 3, 3, 3},
        {"College (Metro Line 2)", 38, -2509.4, -4439.4, -0.81227, 1, 3, 3, 3}
    };
    inline constexpr int Count = 19;
}
