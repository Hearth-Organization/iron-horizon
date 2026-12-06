#pragma once
// Iron Horizon: towns and industry (Dec 6, the owner: "that system needs to be like city skylines and transport
// freedom"; both: towns grow by themselves around good rail service and freight, like Transport Fever, and the player
// lays roads and zones land, like Cities: Skylines; industry chains come in with the towns). Plain C++, no AZ headers.
//
// Units are American: short tons, miles, dollars. Distances inside the world are metres (the map's), turned into miles
// for fares. Economy time runs in days, faster than the trains' clock (World::secondsPerDay, Transport Fever-like:
// a year in about 15 minutes by default) so towns visibly grow while you drive.
//
// Design note: hearth-workspace iron-horizon/notes/cities-industry/README.md
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace IronHorizon::Sim
{
    // ---------------------------------------------------------------------------------------------------------- cargo
    enum class Cargo : uint8_t
    {
        Passengers, Mail, Grain, Livestock, Food, Logs, Lumber, Coal, IronOre, Steel, Oil, Fuel, Stone, Concrete, Goods,
        Machinery, Count
    };
    constexpr int CargoCount = int(Cargo::Count);

    struct CargoInfo
    {
        const char* name;
        double perTonMile;      // $ a ton (a rider, for passengers; a sack-ton, for mail) carried a mile, when on time
        double freshHours;      // real hours on the way before a load starts paying less
        const char* car;        // the kind of car that carries it: "hopper", "boxcar", "flatcar", "tank", "stock", ...
    };
    const CargoInfo& Info(Cargo c);
    //! The kind of car a roster id is ("ih_chop54_2" a covered hopper, "ih_cbeam_gps" a centerbeam, ...; "" unknown).
    const char* CarKindOfId(const std::string& id);
    //! Whether a kind of car can carry a cargo (logs ride flatcars and gondolas, there being no log cars yet, ...).
    bool Carries(const std::string& carKind, Cargo c);
    //! What a car of this kind starting out loaded carries (Cargo::Count: nothing).
    Cargo DefaultCargo(const std::string& carKind);

    // ------------------------------------------------------------------------------------------------------- industry
    enum class IndustryKind : uint8_t
    {
        Farm, FoodPlant, LoggingCamp, Sawmill, CoalMine, IronMine, SteelMill, OilField, Refinery, Quarry, ConcretePlant,
        Factory, PowerPlant, Count
    };
    constexpr int IndustryKindCount = int(IndustryKind::Count);

    struct Flow { Cargo cargo = Cargo::Count; double share = 0; };   // Count: none

    struct IndustryInfo
    {
        const char* name;
        std::array<Flow, 2> in;     // tons of each input used per ton of work
        std::array<Flow, 2> out;    // tons of each output made per ton of work
        double tonsPerHour;         // work a level-1 plant does in a real hour with everything it needs
        int jobs;                   // workers a level-1 plant employs
        double smoke;               // how much it lowers land value around it (0..1)
    };
    const IndustryInfo& Info(IndustryKind k);

    struct Plant
    {
        IndustryKind kind = IndustryKind::Farm;
        std::string name;
        double x = 0, y = 0;            // map metres
        int station = -1;               // its siding's station (World::stations)
        int level = 1;                  // 1..5: more work, more jobs
        std::array<double, CargoCount> stock{};   // tons on hand (inputs waiting, outputs to ship)
        double shipped = 0.5;           // rolling share of what it makes that gets carried away (0..1)
        double taken = 0;               // tons collected since the last tick
        double supplied = 0.0;          // rolling share of the inputs it needed that it had (0..1)
        double machinery = 0;           // rolling machinery delivered an hour (farms, mines and camps grow with it)
        double growth = 0;              // -1..1 builds up; at 1 it levels up, at -1 down
        double Capacity() const;        // tons each pile holds (six hours' work)
    };

    // ---------------------------------------------------------------------------------------------------------- towns
    enum class Zone : uint8_t { None, Residential, Commercial, Industrial, Office };

    struct Road
    {
        std::vector<std::array<double, 2>> points;   // map metres
        double width = 9.0;             // 30 ft street; 15 m avenue
        bool built = false;             // laid by the player (false: the town laid it)
        int town = -1;
    };

    struct Lot
    {
        int town = -1, road = -1;
        Zone zone = Zone::None;
        double x = 0, y = 0, angle = 0; // the lot's middle and the way its front faces (radians, to the road)
        double width = 15.0, depth = 30.0;   // 50 ft by 100 ft
        int level = 0;                  // 0 empty; 1..5 the building's size
        int style = 0;                  // which design of building (stable per lot)
        double landValue = 0;           // 0..1
        double grow = 0;                // builds towards the next level (0..1); negative: decline
        bool playerZoned = false;
        bool blocked = false;           // the game found track, water or a cliff there: never built on
        int bi = 0, bj = 0;             // the town grid's block it belongs to (player lots: 0, 0)
        int Residents() const;
        int Jobs() const;
    };

    // what a town's people use (tons a real hour per 1000 residents; builders: tons a level built)
    enum class Need : uint8_t { Food, Goods, Fuel, Lumber, Concrete, Count };
    constexpr int NeedCount = int(Need::Count);
    Cargo NeedCargo(Need n);

    struct Town
    {
        std::string name;
        double x = 0, y = 0;            // the station's place, the middle of town
        int station = -1;
        double angle = 0;               // the way main street runs
        std::array<double, NeedCount> stock{};       // tons in the shops' and builders' yards
        std::array<double, NeedCount> satisfied{};   // rolling share of each need met (0..1)
        std::array<double, 5> demand{};              // by Zone (None unused): -1..1, the Cities: Skylines bars
        double service = 0;             // rolling trains stopping an hour (real time) at its station
        int population = 0, jobs = 0, workers = 0;
        int ring = 1;                   // how far its grid reaches (blocks)
        double ringDay = -1e9;          // when it last laid a ring of streets (economy days)
        int left = 9, right = 9;        // how many blocks it may reach back from the track on its left (+v) and right
        int along = 9;                  // and how many each way along it (a mountainside town is a shelf along the line)
        double Served() const;          // 0..1: how good its train service is (a train every 20 minutes is full)
    };

    struct Station
    {
        std::string name;
        double x = 0, y = 0;
        int town = -1;
        double stopsToday = 0;          // trains that stopped since the last day ticked (the game counts them)
        std::array<double, CargoCount> waiting{};    // cargo (riders) ready to go, all destinations
        std::vector<double> ridersTo;   // riders waiting for each other station
    };

    // ---------------------------------------------------------------------------------------------------------- world
    struct World
    {
        std::vector<Station> stations;
        std::vector<Town> towns;
        std::vector<Plant> plants;
        std::vector<Road> roads;
        std::vector<Lot> lots;
        std::vector<std::vector<char>> linked;   // [a][b]: a train runs between stations a and b (the game fills it)
        double day = 0;                 // economy days since the start
        double money = 0;               // the company's earnings ($)
        double secondsPerDay = 2.5;     // real seconds an economy day takes (2.5: a year in about 15 minutes)
        uint32_t seed = 1;
        int changed = 0;                // counts lot changes (the game redraws buildings when it moves)
        double carry = 0;               // part of a day not ticked yet
    };

    int AddStation(World& w, const std::string& name, double x, double y);

    //! Lays a town's starting grid around its station: main street along `angle` through the station, cross streets
    //! a block (400 ft) apart, lots both sides, zoned (shops along main street near the station, homes beyond, works
    //! by the track at the ends), built up to a size from 1 (hamlet) to 5 (city).
    int SeedTown(World& w, const std::string& name, int station, double angle, int size, int left = 9, int right = 9,
                 int along = 9);

    int AddPlant(World& w, IndustryKind kind, const std::string& name, double x, double y, int station, int level = 1);

    //! The player's road: lots are laid along both sides, unzoned (paint them with ZoneArea). The town it joins is the
    //! nearest within a mile. Returns the road's index.
    int AddRoad(World& w, const std::vector<std::array<double, 2>>& points, double width = 9.0);
    //! Paints a zone over the lots whose middles fall in a circle (Zone::None unzones; built lots of another zone are
    //! cleared). Returns how many lots changed.
    int ZoneArea(World& w, double x, double y, double radius, Zone zone);
    //! Clears the buildings (and with roads, the road and its lots) in a circle.
    int Bulldoze(World& w, double x, double y, double radius, bool roads);

    //! Advances the world by real seconds (ticks whole economy days).
    void Advance(World& w, double seconds);
    //! One economy day: industries work, towns use what they have, demand, land value, growth, riders.
    void Tick(World& w);

    // ------------------------------------------------------------------------------------------ the trains' side of it
    //! Cargo loaded at a station for its industries' (and town's) outputs: takes up to `tons` from the plants there.
    double Collect(World& w, int station, Cargo cargo, double tons);
    //! Cargo delivered at a station, `fromX/Y` where it was loaded and `hours` (real) on the way: plants (or the town)
    //! take it in, and it pays (the company's money goes up). Returns the pay ($); 0 if nobody there takes it.
    double Deliver(World& w, int station, Cargo cargo, double tons, double fromX, double fromY, double hours);
    //! Riders boarding at `station` for any of the stations the train will stop at (`to`), up to `seats`. Fills
    //! `aboard[k]` with how many are going to to[k]. Returns the total boarded.
    int Board(World& w, int station, const std::vector<int>& to, int seats, std::vector<int>& aboard);
    //! Pays for riders carried from one station to another (`hours` real on the way); the company's money goes up.
    double Fare(World& w, int from, int to, int riders, double hours);
    //! A train stopped at a station (towns grow with service).
    void Stopped(World& w, int station);
    //! Who takes a cargo at a station: true if a plant there uses it, or the town needs it.
    bool Accepts(const World& w, int station, Cargo cargo);

    double Miles(double metres);
    double LandValueAt(const World& w, double x, double y, int town);
}
