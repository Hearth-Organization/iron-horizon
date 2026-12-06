#pragma once
// Made by Tools/make_stations.py from the map plan: every station. Don't edit by hand.

namespace IronHorizon::Sim::StationData
{
    // line: -1 the main, else a city transit line (TestLineData::Transits); along: m along it, the platform's
    // middle; side: 1 on the left going along, -1 the right; kind: 0 town depot, 1 high platform, 2 streetcar stop,
    // 3 union station; length: the platform's (m); building: 1 with its station building (room for it on that
    // side), 2 a union station with only room for the smaller house; board: its name board's material (StationName_<board>)
    struct Station { const char* name; int line; double along; int side; int kind; double length; int building; const char* board; };
    inline constexpr Station Stations[] = {
        {"Hollis", -1, 3300.0, 1, 0, 60, 1, "Hollis"},
        {"Timber Ridge", -1, 5000.0, -1, 0, 60, 1, "TimberRidge"},
        {"Pinecrest", -1, 11300.0, -1, 0, 60, 1, "Pinecrest"},
        {"Saddleback", -1, 19330.0, -1, 0, 60, 1, "Saddleback"},
        {"Granite Gap", -1, 26230.0, 1, 0, 60, 1, "GraniteGap"},
        {"Fourmile", -1, 31700.0, 1, 0, 60, 1, "Fourmile"},
        {"Juniper Flats", -1, 40830.0, 1, 0, 60, 1, "JuniperFlats"},
        {"Three Canyons", -1, 46000.0, -1, 0, 60, 1, "ThreeCanyons"},
        {"Redrock Union Station", 8, 120.0, 1, 3, 120, 1, "RedrockUnionStation"},
        {"Union Station (Circle Line)", 0, 5206.0, 1, 1, 100, 1, "UnionStationCircleLine"},
        {"Riverside (Circle Line)", 0, 6230.4, 1, 1, 100, 1, "RiversideCircleLine"},
        {"Lakefront (Circle Line)", 0, 7312.1, -1, 1, 100, 1, "LakefrontCircleLine"},
        {"Harbor (Circle Line)", 0, 154.8, 1, 1, 100, 1, "HarborCircleLine"},
        {"Civic Center (Circle Line)", 0, 917.8, 1, 1, 100, 1, "CivicCenterCircleLine"},
        {"North Hill (Circle Line)", 0, 2117.9, 1, 1, 100, 1, "NorthHillCircleLine"},
        {"Park Avenue (Circle Line)", 0, 3080.2, 1, 1, 100, 1, "ParkAvenueCircleLine"},
        {"Westgate (Circle Line)", 0, 3808.7, 1, 1, 100, 1, "WestgateCircleLine"},
        {"Mill Street (Circle Line)", 0, 4383.6, 1, 1, 100, 1, "MillStreetCircleLine"},
        {"Market Street (Circle Line)", 0, 5692.7, 1, 1, 100, 1, "MarketStreetCircleLine"},
        {"Northgate", 1, 1235.2, 1, 1, 130, 1, "Northgate"},
        {"Westbrook", 2, 1724.1, 1, 1, 130, 1, "Westbrook"},
        {"Elm Park", 2, 982.0, 1, 1, 130, 1, "ElmPark"},
        {"Riverbend", 3, 1229.0, -1, 1, 130, 1, "Riverbend"},
        {"Paper Mill Road", 3, 2324.7, 1, 1, 130, 1, "PaperMillRoad"},
        {"Shoreview", 4, 1791.0, 1, 1, 130, 1, "Shoreview"},
        {"East Shore", 4, 3230.5, 1, 1, 130, 1, "EastShore"},
        {"North Line terminal", 1, 120.0, 1, 1, 130, 1, "NorthLineTerminal"},
        {"Westbrook Line terminal", 2, 80.0, 1, 1, 130, 1, "WestbrookLineTerminal"},
        {"Copper River Line terminal", 3, 80.0, 1, 1, 130, 1, "CopperRiverLineTerminal"},
        {"North Shore Line terminal", 4, 80.0, 1, 1, 130, 1, "NorthShoreLineTerminal"},
        {"Redrock West (Metro Line 1)", 7, 100.0, 1, 1, 100, 1, "RedrockWestMetroLine1"},
        {"West New Town (Metro Line 1)", 7, 742.8, 1, 1, 100, 1, "WestNewTownMetroLine1"},
        {"Fairgrounds (Metro Line 1)", 7, 1792.8, 1, 1, 100, 1, "FairgroundsMetroLine1"},
        {"Downtown (Metro Line 1)", 7, 3552.5, 1, 1, 100, 1, "DowntownMetroLine1"},
        {"Courthouse (Metro Line 1)", 7, 4616.5, 1, 1, 100, 1, "CourthouseMetroLine1"},
        {"Eastside (Metro Line 1)", 7, 5819.7, 1, 1, 100, 1, "EastsideMetroLine1"},
        {"Airport (Metro Line 1)", 7, 7052.0, 1, 1, 100, 1, "AirportMetroLine1"},
        {"Downtown (Metro Line 2)", 8, 840.5, 1, 1, 100, 1, "DowntownMetroLine2"},
        {"College (Metro Line 2)", 8, 1625.1, 1, 1, 100, 1, "CollegeMetroLine2"},
        {"South Gate (Metro Line 2)", 8, 2348.0, 1, 1, 100, 1, "SouthGateMetroLine2"},
        {"Lakefront stop 1", 5, 30.0, 1, 2, 20, 0, "LakefrontStop1"},
        {"Lakefront stop 2", 5, 420.2, 1, 2, 20, 0, "LakefrontStop2"},
        {"Lakefront stop 3", 5, 810.3, 1, 2, 20, 0, "LakefrontStop3"},
        {"Lakefront stop 4", 5, 1200.5, 1, 2, 20, 0, "LakefrontStop4"},
        {"Crosstown stop 1", 6, 30.0, 1, 2, 20, 0, "CrosstownStop1"},
        {"Crosstown stop 2", 6, 438.3, 1, 2, 20, 0, "CrosstownStop2"},
        {"Crosstown stop 3", 6, 846.6, 1, 2, 20, 0, "CrosstownStop3"},
        {"Crosstown stop 4", 6, 1254.9, 1, 2, 20, 0, "CrosstownStop4"},
        {"Crosstown stop 5", 6, 1663.2, 1, 2, 20, 0, "CrosstownStop5"},
        {"Crosstown stop 6", 6, 2071.6, 1, 2, 20, 0, "CrosstownStop6"},
        {"Crosstown stop 7", 6, 2479.9, 1, 2, 20, 0, "CrosstownStop7"},
        {"Crosstown stop 8", 6, 2888.2, 1, 2, 20, 0, "CrosstownStop8"},
        {"Crosstown stop 9", 6, 3296.5, 1, 2, 20, 0, "CrosstownStop9"},
        {"Juniper Flats stop 1", 9, 30.0, 1, 2, 20, 0, "JuniperFlatsStop1"},
        {"Juniper Flats stop 2", 9, 474.0, 1, 2, 20, 0, "JuniperFlatsStop2"},
        {"Juniper Flats stop 3", 9, 918.0, 1, 2, 20, 0, "JuniperFlatsStop3"},
        {"Juniper Flats stop 4", 9, 1362.0, 1, 2, 20, 0, "JuniperFlatsStop4"}
    };
    inline constexpr int Count = 57;
}
