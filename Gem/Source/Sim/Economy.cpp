// Iron Horizon: towns and industry. See Economy.h and hearth-workspace iron-horizon/notes/cities-industry/README.md.
#include "Economy.h"

#include <algorithm>
#include <cmath>

namespace IronHorizon::Sim
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr double Block = 120.0;         // 400 ft between streets
        constexpr double Corridor = 40.0;       // the railroad's land each side of the station track to Front Street
        constexpr double LotW = 15.0, LotD = 30.0;

        // how an hour's flow shows in the rolling shares: a three-hour memory
        double Blend(double hours, double window) { return std::min(1.0, hours / window); }

        uint32_t Hash(uint32_t a, uint32_t b)
        {
            uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
            h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
            return h;
        }
        double Unit(uint32_t h) { return (h & 0xFFFFFF) / double(0x1000000); }

        double Dist(double ax, double ay, double bx, double by) { return std::hypot(ax - bx, ay - by); }
    }

    // ------------------------------------------------------------------------------------------------------ the tables
    const CargoInfo& Info(Cargo c)
    {
        // pay a ton-mile (a rider-mile) on time; real hours before it pays less; the car it rides in
        static const CargoInfo table[CargoCount] = {
            {"Passengers", 0.25, 1.5, "coach"},   {"Mail", 0.90, 2.0, "baggage"},     {"Grain", 0.06, 24.0, "covered hopper"},
            {"Livestock", 0.14, 4.0, "stock car"}, {"Food", 0.16, 6.0, "reefer"},       {"Logs", 0.05, 24.0, "log car"},
            {"Lumber", 0.08, 24.0, "flatcar"},    {"Coal", 0.04, 48.0, "hopper"},       {"Iron ore", 0.045, 48.0, "ore car"},
            {"Steel", 0.10, 24.0, "gondola"},     {"Crude oil", 0.07, 24.0, "tank car"}, {"Fuel", 0.11, 12.0, "tank car"},
            {"Stone", 0.04, 48.0, "hopper"},      {"Concrete", 0.09, 8.0, "flatcar"},   {"Goods", 0.20, 8.0, "boxcar"},
            {"Machinery", 0.25, 12.0, "flatcar"},
        };
        return table[int(c)];
    }

    const char* CarKindOfId(const std::string& id)
    {
        static const struct { const char* prefix; const char* kind; } table[] = {
            {"ih_chop", "covered hopper"}, {"ih_ohop", "hopper"}, {"ih_hop", "covered hopper"}, {"ih_box", "boxcar"},   // ih_hop3 is a covered grain hopper
            {"ih_cbeam", "centerbeam"}, {"ih_flat", "flatcar"}, {"ih_gon", "gondola"}, {"ih_tank", "tank car"},
            {"ih_reefer", "reefer"}, {"ih_pas", "coach"}, {"ih_coach", "coach"}, {"ih_bilevel", "coach"}, {"ih_emu", "coach"}, {"ih_well", "well car"}, {"ih_rack", "autorack"}, {"ih_stock", "stock car"},
        };
        for (const auto& t : table)
            if (id.compare(0, std::char_traits<char>::length(t.prefix), t.prefix) == 0) return t.kind;
        return "";
    }

    bool Carries(const std::string& kind, Cargo c)
    {
        if (kind.empty() || c == Cargo::Count) return false;
        if (kind == Info(c).car) return true;
        using C = Cargo;
        switch (c)
        {
        case C::Livestock: return kind == "boxcar";
        case C::Food: return kind == "boxcar";
        case C::Logs: return kind == "flatcar" || kind == "gondola";
        case C::Lumber: return kind == "centerbeam" || kind == "boxcar";
        case C::Coal: case C::IronOre: case C::Stone: return kind == "hopper" || kind == "gondola";
        case C::Steel: return kind == "flatcar";
        case C::Concrete: return kind == "covered hopper";
        case C::Goods: return kind == "well car" || kind == "autorack";
        case C::Machinery: return kind == "well car";
        default: return false;
        }
    }

    Cargo DefaultCargo(const std::string& kind)
    {
        using C = Cargo;
        if (kind == "hopper") return C::Stone;
        if (kind == "covered hopper") return C::Grain;
        if (kind == "boxcar" || kind == "well car" || kind == "autorack") return C::Goods;
        if (kind == "tank car") return C::Fuel;
        if (kind == "gondola") return C::Steel;
        if (kind == "flatcar" || kind == "centerbeam") return C::Lumber;
        if (kind == "reefer") return C::Food;
        return C::Count;
    }

    const IndustryInfo& Info(IndustryKind k)
    {
        using C = Cargo;
        static const IndustryInfo table[IndustryKindCount] = {
            {"Farm", {}, {Flow{C::Grain, 0.7}, Flow{C::Livestock, 0.3}}, 300, 12, 0.05},
            {"Food plant", {Flow{C::Grain, 0.7}, Flow{C::Livestock, 0.3}}, {Flow{C::Food, 0.8}, Flow{}}, 300, 60, 0.2},
            {"Logging camp", {}, {Flow{C::Logs, 1.0}, Flow{}}, 400, 20, 0.1},
            {"Sawmill", {Flow{C::Logs, 1.0}, Flow{}}, {Flow{C::Lumber, 0.6}, Flow{}}, 400, 40, 0.25},
            {"Coal mine", {}, {Flow{C::Coal, 1.0}, Flow{}}, 1200, 80, 0.35},
            {"Iron mine", {}, {Flow{C::IronOre, 1.0}, Flow{}}, 1000, 60, 0.35},
            {"Steel mill", {Flow{C::Coal, 0.5}, Flow{C::IronOre, 0.5}}, {Flow{C::Steel, 0.6}, Flow{}}, 1000, 300, 0.8},
            {"Oil field", {}, {Flow{C::Oil, 1.0}, Flow{}}, 800, 15, 0.2},
            {"Refinery", {Flow{C::Oil, 1.0}, Flow{}}, {Flow{C::Fuel, 0.85}, Flow{}}, 800, 120, 0.7},
            {"Quarry", {}, {Flow{C::Stone, 1.0}, Flow{}}, 1000, 25, 0.35},
            {"Concrete plant", {Flow{C::Stone, 1.0}, Flow{}}, {Flow{C::Concrete, 1.2}, Flow{}}, 300, 20, 0.25},
            {"Factory", {Flow{C::Steel, 0.5}, Flow{C::Lumber, 0.5}}, {Flow{C::Goods, 0.8}, Flow{C::Machinery, 0.2}}, 300, 200, 0.4},
            {"Power plant", {Flow{C::Coal, 1.0}, Flow{}}, {Flow{}, Flow{}}, 1000, 60, 0.7},
        };
        return table[int(k)];
    }

    Cargo NeedCargo(Need n)
    {
        static const Cargo table[NeedCount] = {Cargo::Food, Cargo::Goods, Cargo::Fuel, Cargo::Lumber, Cargo::Concrete};
        return table[int(n)];
    }

    // tons a real hour per 1000 residents (food, goods, fuel); builders' lumber and concrete are used per level built
    static const double kNeedPerHour[NeedCount] = {10.0, 6.0, 8.0, 0.0, 0.0};
    static const double kLumberPerLevel = 25.0, kConcretePerLevel = 40.0;
    // what towns get by road without a train (trucks): a share of each need met anyway
    static const double kByRoad = 0.3;

    double Plant::Capacity() const { return Info(kind).tonsPerHour * level * 6.0; }

    int Lot::Residents() const
    {
        static const int r[6] = {0, 4, 9, 22, 60, 160};        // cottage .. apartments
        static const int c[6] = {0, 0, 0, 6, 14, 30};          // flats over the bigger stores
        return zone == Zone::Residential ? r[level] : zone == Zone::Commercial ? c[level] : 0;
    }

    int Lot::Jobs() const
    {
        static const int c[6] = {0, 4, 10, 25, 60, 120};
        static const int i[6] = {0, 10, 25, 50, 90, 150};
        static const int o[6] = {0, 10, 30, 80, 200, 500};
        switch (zone)
        {
        case Zone::Commercial: return c[level];
        case Zone::Industrial: return i[level];
        case Zone::Office: return o[level];
        default: return 0;
        }
    }

    double Town::Served() const { return std::min(1.0, service / 3.0); }

    double Miles(double metres) { return metres / 1609.344; }

    // ---------------------------------------------------------------------------------------------------------- build
    int AddStation(World& w, const std::string& name, double x, double y)
    {
        Station s;
        s.name = name; s.x = x; s.y = y;
        w.stations.push_back(s);
        for (Station& t : w.stations) t.ridersTo.resize(w.stations.size(), 0.0);
        w.linked.resize(w.stations.size());
        for (auto& row : w.linked) row.resize(w.stations.size(), 0);
        return int(w.stations.size()) - 1;
    }

    namespace
    {
        // a town's grid frame: u along the track (Town::angle), v across it
        void ToMap(const Town& t, double u, double v, double& x, double& y)
        {
            const double c = std::cos(t.angle), s = std::sin(t.angle);
            x = t.x + u * c - v * s;
            y = t.y + u * s + v * c;
        }

        // the v of the street line j (0: Front Street) on a side (+1 / -1)
        double StreetV(int j, int side) { return side * (Corridor + j * Block); }

        bool HasBlock(const World& w, int town, int bi, int bj)
        {
            for (const Lot& l : w.lots)
                if (l.town == town && l.road < 0 && l.bi == bi && l.bj == bj) return true;
            return false;
        }

        Zone StartZone(int bi, int bj, int ring, double h)
        {
            const int aj = std::abs(bj);
            if (aj == 1 && (bi == 0 || (std::abs(bi) == 1 && ring >= 2))) return Zone::Commercial;   // main street, by the depot
            if (aj == 1 && std::abs(bi) >= ring && ring >= 2 && h < 0.5) return Zone::Industrial;   // a works by the track
            if (aj == 2 && std::abs(bi) == 0 && ring >= 3) return Zone::Commercial;
            if (h < 0.06 && aj >= 2) return Zone::Commercial;                         // a corner store here and there
            return Zone::Residential;
        }

        // the block (bi, bj): bi along the track (its u from bi*Block to (bi+1)*Block, centred), bj = +-1, +-2 ... across.
        // Lots face the streets on its two long sides; the streets around it are added once.
        void LayBlock(World& w, int ti, int bi, int bj, bool zone)
        {
            Town& t = w.towns[size_t(ti)];
            const int side = bj > 0 ? 1 : -1, aj = std::abs(bj);
            const double u0 = (bi - 0.5) * Block, u1 = (bi + 0.5) * Block;
            const double vin = StreetV(aj - 1, side), vout = StreetV(aj, side);
            // its streets: the two along the track (inner, outer) and the two across (left, right); dedupe by their ends
            auto street = [&](double ua, double va, double ub, double vb, double width) {
                double ax, ay, bx, by;
                ToMap(t, ua, va, ax, ay);
                ToMap(t, ub, vb, bx, by);
                for (const Road& r : w.roads)
                    if (r.town == ti && r.points.size() == 2 &&
                        ((Dist(r.points[0][0], r.points[0][1], ax, ay) < 1 && Dist(r.points[1][0], r.points[1][1], bx, by) < 1) ||
                         (Dist(r.points[0][0], r.points[0][1], bx, by) < 1 && Dist(r.points[1][0], r.points[1][1], ax, ay) < 1)))
                        return;
                Road r;
                r.points = {{ax, ay}, {bx, by}};
                r.width = width;
                r.town = ti;
                w.roads.push_back(r);
            };
            street(u0, vin, u1, vin, aj == 1 ? 15.0 : 9.0);      // Front Street is an avenue
            street(u0, vout, u1, vout, 9.0);
            street(u0, vin, u0, vout, bi == 0 || bi == 1 ? 15.0 : 9.0);   // Main Street crosses at the depot
            street(u1, vin, u1, vout, bi == 0 || bi == -1 ? 15.0 : 9.0);
            if (!zone) return;
            // lots: a row facing the inner street and a row facing the outer, 7 a side, 100 ft deep
            const double half = 4.5;                     // half a street
            const int n = 7;
            const double span = Block - 2 * half;
            for (int row = 0; row < 2; ++row)
            {
                const double v = row == 0 ? vin + side * (half + LotD / 2) : vout - side * (half + LotD / 2);
                const double face = row == 0 ? -side : side;  // which way across the front looks (to its street)
                for (int k = 0; k < n; ++k)
                {
                    const double u = u0 + half + span * (k + 0.5) / n;
                    Lot l;
                    l.town = ti;
                    l.bi = bi; l.bj = bj;
                    ToMap(t, u, v, l.x, l.y);
                    // where another town's lots already stand (towns grown into each other), none here
                    bool clash = false;
                    for (const Lot& o : w.lots)
                        if (o.town != ti && std::fabs(o.x - l.x) < 14.0 && std::fabs(o.y - l.y) < 14.0) { clash = true; break; }
                    if (clash) continue;
                    l.angle = t.angle + (face > 0 ? Pi / 2 : -Pi / 2);
                    l.width = span / n; l.depth = LotD;
                    const uint32_t h = Hash(w.seed, uint32_t(w.lots.size()) * 2654435761u + uint32_t(ti));
                    l.style = int(h % 997);
                    l.zone = StartZone(bi, bj, t.ring, Unit(Hash(h, 7)));
                    w.lots.push_back(l);
                }
            }
        }

        void LayRing(World& w, int ti)
        {
            const Town& t = w.towns[size_t(ti)];
            const int ring = t.ring;
            for (int bj = 1; bj <= ring; ++bj)
                for (int side : {1, -1})
                {
                    if (bj > (side > 0 ? t.left : t.right)) continue;    // no further back than its site allows
                    for (int bi = -ring; bi <= ring; ++bi)
                        if (std::abs(bi) <= t.along && std::max(std::abs(bi), bj) <= ring && !HasBlock(w, ti, bi, side * bj))
                            LayBlock(w, ti, bi, side * bj, true);
                }
        }
    }

    int SeedTown(World& w, const std::string& name, int station, double angle, int size, int left, int right, int along)
    {
        size = std::clamp(size, 1, 5);
        Town t;
        t.name = name;
        t.station = station;
        if (station >= 0 && station < int(w.stations.size()))
        {
            t.x = w.stations[size_t(station)].x;
            t.y = w.stations[size_t(station)].y;
            w.stations[size_t(station)].town = int(w.towns.size());
        }
        t.angle = angle;
        t.ring = size;
        t.left = left; t.right = right; t.along = along;
        for (double& s : t.satisfied) s = kByRoad;
        w.towns.push_back(t);
        const int ti = int(w.towns.size()) - 1;
        LayRing(w, ti);
        // built up: the nearer the depot, the bigger and the fuller
        for (Lot& l : w.lots)
        {
            if (l.town != ti) continue;
            const int far = std::max(std::abs(l.bi), std::abs(l.bj) - 1);
            const double h = Unit(Hash(w.seed ^ 0xA5A5u, uint32_t(l.style) * 31u + uint32_t(far)));
            if (h < 0.92 - 0.1 * far)
                l.level = std::clamp(size - far - (h > 0.5 ? 1 : 0), 1, 3);
        }
        ++w.changed;
        return ti;
    }

    int AddPlant(World& w, IndustryKind kind, const std::string& name, double x, double y, int station, int level)
    {
        Plant p;
        p.kind = kind; p.name = name; p.x = x; p.y = y; p.station = station; p.level = std::clamp(level, 1, 5);
        w.plants.push_back(p);
        return int(w.plants.size()) - 1;
    }

    int AddRoad(World& w, const std::vector<std::array<double, 2>>& points, double width)
    {
        if (points.size() < 2) return -1;
        Road r;
        r.points = points;
        r.width = width;
        r.built = true;
        // the town it joins: the nearest within a mile of its middle
        const auto& mid = points[points.size() / 2];
        double best = 1609.0;
        for (size_t i = 0; i < w.towns.size(); ++i)
        {
            const double d = Dist(w.towns[i].x, w.towns[i].y, mid[0], mid[1]);
            if (d < best) { best = d; r.town = int(i); }
        }
        w.roads.push_back(r);
        const int ri = int(w.roads.size()) - 1;
        // lots along both sides, every 50 ft, where they don't overlap a lot already there
        for (size_t k = 0; k + 1 < points.size(); ++k)
        {
            const double ax = points[k][0], ay = points[k][1], bx = points[k + 1][0], by = points[k + 1][1];
            const double len = Dist(ax, ay, bx, by);
            if (len < 1) continue;
            const double dx = (bx - ax) / len, dy = (by - ay) / len;
            const int n = int(len / LotW);
            for (int i = 0; i < n; ++i)
            {
                const double s = (i + 0.5) * len / n;
                for (int side : {1, -1})
                {
                    const double off = width / 2 + LotD / 2;
                    const double x = ax + dx * s - dy * off * side, y = ay + dy * s + dx * off * side;
                    bool clash = false;
                    for (const Lot& o : w.lots)
                        if (Dist(o.x, o.y, x, y) < 13.0) { clash = true; break; }
                    if (clash) continue;
                    Lot l;
                    l.town = r.town; l.road = ri;
                    l.x = x; l.y = y;
                    l.angle = std::atan2(-dx * side, dy * side);   // its front looks back across to the road
                    l.width = len / n; l.depth = LotD;
                    l.style = int(Hash(w.seed, uint32_t(w.lots.size()) * 977u) % 997);
                    w.lots.push_back(l);
                }
            }
        }
        ++w.changed;
        return ri;
    }

    int ZoneArea(World& w, double x, double y, double radius, Zone zone)
    {
        int n = 0;
        for (Lot& l : w.lots)
        {
            if (l.blocked || Dist(l.x, l.y, x, y) > radius || l.zone == zone) continue;
            if (l.level > 0 && l.zone != zone) l.level = 0;   // a different zone clears what stood there
            l.zone = zone;
            l.playerZoned = true;
            l.grow = 0;
            ++n;
        }
        if (n) ++w.changed;
        return n;
    }

    int Bulldoze(World& w, double x, double y, double radius, bool roads)
    {
        int n = 0;
        for (Lot& l : w.lots)
            if (l.level > 0 && Dist(l.x, l.y, x, y) <= radius) { l.level = 0; l.grow = 0; ++n; }
        if (roads)
        {
            for (size_t ri = 0; ri < w.roads.size(); ++ri)
            {
                Road& r = w.roads[ri];
                bool hit = false;
                for (const auto& p : r.points)
                    if (Dist(p[0], p[1], x, y) <= radius) hit = true;
                if (!hit || r.points.empty()) continue;
                r.points.clear();             // kept as an empty slot so road indexes stay put
                for (Lot& l : w.lots)
                    if (l.road == int(ri)) { l.zone = Zone::None; l.level = 0; l.blocked = true; }
                ++n;
            }
        }
        if (n) ++w.changed;
        return n;
    }

    double LandValueAt(const World& w, double x, double y, int town)
    {
        double v = 0.12;
        if (town >= 0 && town < int(w.towns.size()))
        {
            const Town& t = w.towns[size_t(town)];
            const double d = Dist(t.x, t.y, x, y);
            const double walk = std::clamp(1.0 - (d - 400.0) / 1200.0, 0.0, 1.0);   // a quarter mile: all; a mile: none
            const double served = t.Served();
            double goods = 0;
            for (int n = 0; n < 3; ++n) goods += t.satisfied[size_t(n)];
            goods /= 3.0;
            const double reach = std::max(Block, (t.ring + 0.5) * Block);
            const double centre = std::clamp(1.0 - d / reach, 0.0, 1.0);
            v += 0.30 * walk * (0.25 + 0.75 * served) + 0.28 * goods + 0.18 * centre;
            // riders can get to jobs in the towns its trains link it to
            if (t.station >= 0)
            {
                int linked = 0;
                for (size_t s = 0; s < w.stations.size(); ++s)
                    if (w.linked[size_t(t.station)][s] && w.stations[s].town >= 0) ++linked;
                v += 0.12 * std::min(1.0, linked / 3.0) * served;
            }
        }
        double smoke = 0;
        for (const Plant& p : w.plants)
        {
            const double d = Dist(p.x, p.y, x, y);
            if (d < 1000.0) smoke += Info(p.kind).smoke * (1.0 - d / 1000.0) * (0.6 + 0.1 * p.level);
        }
        return std::clamp(v - 0.45 * smoke, 0.0, 1.0);
    }

    // ----------------------------------------------------------------------------------------------------------- time
    void Advance(World& w, double seconds)
    {
        w.carry += seconds;
        int guard = 0;
        while (w.carry >= w.secondsPerDay && guard++ < 1000)
        {
            w.carry -= w.secondsPerDay;
            Tick(w);
        }
    }

    namespace
    {
        void WorkPlants(World& w, double hours)
        {
            for (Plant& p : w.plants)
            {
                const IndustryInfo& info = Info(p.kind);
                const double cap = p.Capacity();
                double work = info.tonsPerHour * p.level * hours;
                // inputs: work no more than the scarcest input allows
                bool needs = false;
                for (const Flow& f : info.in)
                    if (f.cargo != Cargo::Count)
                    {
                        needs = true;
                        work = std::min(work, p.stock[size_t(f.cargo)] / f.share);
                    }
                // outputs: stop when the piles are full
                for (const Flow& f : info.out)
                    if (f.cargo != Cargo::Count)
                        work = std::min(work, std::max(0.0, cap - p.stock[size_t(f.cargo)]) / f.share);
                work = std::max(0.0, work);
                for (const Flow& f : info.in)
                    if (f.cargo != Cargo::Count) p.stock[size_t(f.cargo)] -= work * f.share;
                for (const Flow& f : info.out)
                    if (f.cargo != Cargo::Count) p.stock[size_t(f.cargo)] += work * f.share;
                const double full = info.tonsPerHour * p.level * hours;
                const double a = Blend(hours, 0.5);
                if (needs) p.supplied += a * (work / full - p.supplied);
                else p.supplied = 1.0;
                double fill = 0, made = 0; int outs = 0;
                for (const Flow& f : info.out)
                    if (f.cargo != Cargo::Count) { fill += p.stock[size_t(f.cargo)] / cap; made += work * f.share; ++outs; }
                fill = outs ? fill / outs : 0.0;
                // carried away: what was collected against what was made; piles full and nothing taken is none
                double kept = made > 1e-9 ? std::min(1.0, p.taken / made) : (fill > 0.95 ? (p.taken > 0 ? 1.0 : 0.0) : p.shipped);
                if (outs == 0) kept = 1.0;                                // a power plant has no piles
                p.shipped += a * (kept - p.shipped);
                p.taken = 0;
                p.machinery *= 1.0 - Blend(hours, 6.0);
                // growth (Transport Fever): kept busy and carried away grows it; idle or piled up shrinks it
                const bool primary = !needs;
                // (per real hour: kept fully busy, about a level every half hour)
                double g = primary ? (p.shipped - 0.45) * 3.6 + std::min(1.0, p.machinery / 20.0) * 2.0
                                   : (std::min(p.supplied, p.shipped) - 0.45) * 3.6;
                if (outs == 0) g = (p.supplied - 0.45) * 3.6;
                g *= hours;
                p.growth = std::clamp(p.growth + g, -1.0, 1.0);
                if (p.growth >= 1.0 && p.level < 5) { ++p.level; p.growth = 0; ++w.changed; }
                if (p.growth <= -1.0 && p.level > 1) { --p.level; p.growth = 0; ++w.changed; }
                if (p.level == 5) p.growth = std::min(p.growth, 0.99);
                if (p.level == 1) p.growth = std::max(p.growth, -0.99);
            }
        }

        void Townsfolk(World& w, double hours)
        {
            for (Town& t : w.towns)
            {
                t.population = 0; t.jobs = 0;
            }
            std::vector<std::array<int, 5>> zoneJobs(w.towns.size(), std::array<int, 5>{});
            for (const Lot& l : w.lots)
                if (l.town >= 0 && l.level > 0)
                {
                    Town& t = w.towns[size_t(l.town)];
                    t.population += l.Residents();
                    t.jobs += l.Jobs();
                    zoneJobs[size_t(l.town)][size_t(l.zone)] += l.Jobs();
                }
            for (const Plant& p : w.plants)
            {
                // a plant's workers live in the nearest town within 2 miles
                int best = -1; double bd = 3200.0;
                for (size_t i = 0; i < w.towns.size(); ++i)
                {
                    const double d = Dist(w.towns[i].x, w.towns[i].y, p.x, p.y);
                    if (d < bd) { bd = d; best = int(i); }
                }
                if (best >= 0) w.towns[size_t(best)].jobs += Info(p.kind).jobs * p.level;
            }
            for (size_t ti = 0; ti < w.towns.size(); ++ti)
            {
                Town& t = w.towns[ti];
                t.workers = int(t.population * 0.55);
                // the shops use what they have; whatever trucks bring by road covers a share (a 20-minute memory)
                const double a = Blend(hours, 0.33);
                for (int n = 0; n < 3; ++n)
                {
                    const double need = kNeedPerHour[n] * t.population / 1000.0 * hours;
                    double& st = t.stock[size_t(n)];
                    const double used = std::min(st, need);
                    st -= used;
                    const double met = need > 0 ? kByRoad + (1.0 - kByRoad) * used / need : t.satisfied[size_t(n)];
                    t.satisfied[size_t(n)] += a * (met - t.satisfied[size_t(n)]);
                }
                // trucks bring the builders a trickle by road: a load of lumber an hour, concrete every two
                t.stock[size_t(Need::Lumber)] += 12.0 * hours;
                t.stock[size_t(Need::Concrete)] += 10.0 * hours;
                for (int n = 3; n < 5; ++n)                      // builders: met while their yard has some on hand
                {
                    const double per = n == 3 ? kLumberPerLevel : kConcretePerLevel;
                    const double met = kByRoad + (1.0 - kByRoad) * std::min(1.0, t.stock[size_t(n)] / per);
                    t.satisfied[size_t(n)] += Blend(hours, 0.5) * (met - t.satisfied[size_t(n)]);
                }
                // commuters: spare jobs in the towns the trains link it to count towards its own
                double away = 0;
                if (t.station >= 0)
                    for (size_t s = 0; s < w.stations.size(); ++s)
                        if (w.linked[size_t(t.station)][s] && w.stations[s].town >= 0 && w.stations[s].town != int(ti))
                        {
                            const Town& o = w.towns[size_t(w.stations[s].town)];
                            away += std::max(0, o.jobs - o.workers) * 0.3 * t.Served();
                        }
                const double served = t.Served();
                const double goods = (t.satisfied[0] + t.satisfied[1] + t.satisfied[2]) / 3.0;
                const double jobsAll = t.jobs + away;
                auto clampd = [](double v) { return std::clamp(v, -1.0, 1.0); };
                // the Cities: Skylines bars. Without trains a town holds its own (Transport Fever): service and supplies
                // are what make it want more
                const double gap = (jobsAll - t.workers) / std::max(150.0, double(t.workers));
                t.demand[size_t(Zone::Residential)] = clampd(gap + 0.6 * served + 0.4 * (goods - 0.5) - 0.25);
                const double shops = t.population * 0.12;
                t.demand[size_t(Zone::Commercial)] =
                    clampd((shops - zoneJobs[ti][size_t(Zone::Commercial)]) / std::max(40.0, shops) + 0.8 * (goods - 0.5) +
                           0.3 * served - 0.15);
                t.demand[size_t(Zone::Industrial)] = clampd(-gap + 0.5 * served - 0.25);
                // growth goes at the pace the trains and supplies allow: a town with none barely moves
                for (int z = 1; z < 4; ++z)
                    if (t.demand[size_t(z)] > 0) t.demand[size_t(z)] *= 0.2 + 0.5 * served + 0.3 * goods;
                const double offices = std::max(0.0, t.population - 1200.0) * 0.15 * (0.3 + 0.7 * served);
                t.demand[size_t(Zone::Office)] =
                    clampd((offices - zoneJobs[ti][size_t(Zone::Office)]) / std::max(50.0, offices) * (offices > 0 ? 1.0 : 0.0) -
                           (offices > 0 ? 0.0 : 0.3));
            }
        }

        void Grow(World& w)
        {
            const uint32_t day = uint32_t(w.day);
            std::vector<int> empty(w.towns.size(), 0);
            for (size_t li = 0; li < w.lots.size(); ++li)
            {
                Lot& l = w.lots[li];
                if (l.blocked || l.zone == Zone::None || l.town < 0) continue;
                Town& t = w.towns[size_t(l.town)];
                const double dem = t.demand[size_t(l.zone)];
                // industry wants freight service and doesn't mind smoke; the rest want what LandValueAt measures
                l.landValue = l.zone == Zone::Industrial ? std::clamp(0.2 + 0.5 * t.Served() + 0.3 * t.satisfied[2], 0.0, 1.0)
                                                         : LandValueAt(w, l.x, l.y, l.town);
                int target = std::clamp(int(std::lround(l.landValue * 5.0)), 1, 5);
                const double roll = Unit(Hash(uint32_t(li) * 7919u + w.seed, day));
                if (l.level == 0)
                {
                    if (dem > 0.05) ++empty[size_t(l.town)];   // room left for what the town wants
                    if (dem > 0.05 && roll < 0.002 + 0.01 * dem) { l.level = 1; l.grow = 0; ++w.changed; }   // 4 to 20 minutes
                    continue;
                }
                if (l.level < target && dem > -0.6)
                {
                    // from level 3 up the builders need lumber in the town's yard (and concrete from level 4), brought
                    // by train (trucks bring a trickle: Townsfolk)
                    const bool lumber = l.level + 1 < 3 || t.stock[size_t(Need::Lumber)] >= kLumberPerLevel;
                    const bool concrete = l.level + 1 < 4 || t.stock[size_t(Need::Concrete)] >= kConcretePerLevel;
                    // about 12 to 45 minutes of real time a level
                    l.grow = std::min(1.0, l.grow + 0.0015 + 0.005 * std::max(0.0, dem));
                    if (l.grow >= 1.0 && lumber && concrete)
                    {
                        if (l.level + 1 >= 3)
                            t.stock[size_t(Need::Lumber)] = std::max(0.0, t.stock[size_t(Need::Lumber)] - kLumberPerLevel);
                        if (l.level + 1 >= 4)
                            t.stock[size_t(Need::Concrete)] = std::max(0.0, t.stock[size_t(Need::Concrete)] - kConcretePerLevel);
                        ++l.level;
                        l.grow = 0;
                        l.style = int(Hash(uint32_t(l.style), uint32_t(l.level)) % 997);   // a new building
                        ++w.changed;
                    }
                }
                else if (l.level > target + 1 || (dem < -0.6 && l.level >= target))
                {
                    l.grow -= 0.004;
                    if (l.grow <= -1.0) { --l.level; l.grow = 0; ++w.changed; }
                }
                else
                    l.grow *= 0.98;
            }
            // Transport Fever: a town that's filling up lays its next ring of streets by itself
            for (size_t ti = 0; ti < w.towns.size(); ++ti)
            {
                Town& t = w.towns[ti];
                const double want = std::max(t.demand[size_t(Zone::Residential)], t.demand[size_t(Zone::Commercial)]);
                if (empty[ti] < 4 && want > 0.3 && t.Served() > 0.3 && t.ring < std::max({t.along, t.left, t.right}) && w.day - t.ringDay > 480.0)
                {
                    ++t.ring;
                    t.ringDay = w.day;
                    LayRing(w, int(ti));
                    // offices zone themselves near the depot once a town is big enough to want them
                    if (t.demand[size_t(Zone::Office)] > 0.2)
                        for (Lot& l : w.lots)
                            if (l.town == int(ti) && !l.playerZoned && l.level == 0 && std::abs(l.bj) == 2 && std::abs(l.bi) <= 1)
                                l.zone = Zone::Office;
                    ++w.changed;
                }
            }
        }

        void Riders(World& w, double hours)
        {
            const size_t n = w.stations.size();
            for (size_t a = 0; a < n; ++a)
            {
                Station& sa = w.stations[a];
                if (sa.town < 0) continue;
                const Town& ta = w.towns[size_t(sa.town)];
                for (size_t b = 0; b < n; ++b)
                {
                    if (a == b || !w.linked[a][b] || w.stations[b].town < 0) continue;
                    const Town& tb = w.towns[size_t(w.stations[b].town)];
                    const double miles = std::max(0.5, Miles(Dist(sa.x, sa.y, w.stations[b].x, w.stations[b].y)));
                    // more people, closer, better service: more riders (a gravity model), an hour of real time
                    const double perHour = 0.0004 * ta.population * tb.population / (1.0 + std::pow(miles, 1.2)) *
                                           (0.3 + 0.7 * ta.Served());
                    double& q = sa.ridersTo[b];
                    q = std::min(q + perHour * hours, perHour * 3.0 + 5.0);   // they give up after about 3 hours
                }
                double all = 0;
                for (double q : sa.ridersTo) all += q;
                sa.waiting[size_t(Cargo::Passengers)] = all;
                sa.waiting[size_t(Cargo::Mail)] = std::min(sa.waiting[size_t(Cargo::Mail)] + all * 0.0005 * hours, 40.0);
            }
        }
    }

    void Tick(World& w)
    {
        const double hours = w.secondsPerDay / 3600.0;
        // service: trains stopping an hour, remembered over about half an hour of real time
        for (Station& s : w.stations)
        {
            if (s.town >= 0)
            {
                Town& t = w.towns[size_t(s.town)];
                const double rate = s.stopsToday / hours;
                t.service += Blend(hours, 0.5) * (rate - t.service);
            }
            s.stopsToday = 0;
        }
        WorkPlants(w, hours);
        Townsfolk(w, hours);
        Grow(w);
        Riders(w, hours);
        w.day += 1.0;
    }

    // --------------------------------------------------------------------------------------------- the trains' side
    void Stopped(World& w, int station)
    {
        if (station >= 0 && station < int(w.stations.size())) w.stations[size_t(station)].stopsToday += 1.0;
    }

    double Collect(World& w, int station, Cargo cargo, double tons)
    {
        double got = 0;
        for (Plant& p : w.plants)
        {
            if (p.station != station || got >= tons) continue;
            for (const Flow& f : Info(p.kind).out)
                if (f.cargo == cargo)
                {
                    const double take = std::min(tons - got, p.stock[size_t(cargo)]);
                    p.stock[size_t(cargo)] -= take;
                    p.taken += take;
                    got += take;
                }
        }
        if (cargo == Cargo::Mail && station >= 0 && station < int(w.stations.size()))
        {
            double& m = w.stations[size_t(station)].waiting[size_t(Cargo::Mail)];
            const double take = std::min(tons - got, m);
            m -= take;
            got += take;
        }
        return got;
    }

    bool Accepts(const World& w, int station, Cargo cargo)
    {
        for (const Plant& p : w.plants)
        {
            if (p.station != station) continue;
            for (const Flow& f : Info(p.kind).in)
                if (f.cargo == cargo) return true;
            if (cargo == Cargo::Machinery && Info(p.kind).in[0].cargo == Cargo::Count && Info(p.kind).out[0].cargo != Cargo::Count)
                return true;
        }
        if (station >= 0 && station < int(w.stations.size()) && w.stations[size_t(station)].town >= 0)
        {
            for (int n = 0; n < NeedCount; ++n)
                if (NeedCargo(Need(n)) == cargo) return true;
            if (cargo == Cargo::Mail) return true;
        }
        return false;
    }

    namespace
    {
        double Fresh(Cargo c, double hours)
        {
            const double f = Info(c).freshHours;
            return hours <= f ? 1.0 : std::max(0.25, 1.0 - (hours - f) / (f * 3.0));
        }
    }

    double Deliver(World& w, int station, Cargo cargo, double tons, double fromX, double fromY, double hours)
    {
        if (station < 0 || station >= int(w.stations.size()) || tons <= 0) return 0.0;
        double taken = 0;
        for (Plant& p : w.plants)
        {
            if (p.station != station || taken >= tons) continue;
            const IndustryInfo& info = Info(p.kind);
            for (const Flow& f : info.in)
                if (f.cargo == cargo)
                {
                    const double room = std::max(0.0, p.Capacity() - p.stock[size_t(cargo)]);
                    const double take = std::min(tons - taken, room);
                    p.stock[size_t(cargo)] += take;
                    taken += take;
                }
            if (cargo == Cargo::Machinery && info.in[0].cargo == Cargo::Count && info.out[0].cargo != Cargo::Count)
            {
                const double take = tons - taken;
                p.machinery += take;
                taken += take;
            }
        }
        const Station& s = w.stations[size_t(station)];
        if (taken < tons && s.town >= 0)
        {
            Town& t = w.towns[size_t(s.town)];
            for (int n = 0; n < NeedCount; ++n)
                if (NeedCargo(Need(n)) == cargo)
                {
                    const double room = std::max(0.0, std::max(60.0, kNeedPerHour[n] * t.population / 1000.0 * 12.0) +
                                                          (n >= 3 ? 200.0 : 0.0) - t.stock[size_t(n)]);
                    const double take = std::min(tons - taken, room);
                    t.stock[size_t(n)] += take;
                    taken += take;
                }
            if (cargo == Cargo::Mail) taken = tons;
        }
        const double miles = Miles(Dist(fromX, fromY, s.x, s.y));
        const double pay = Info(cargo).perTonMile * taken * miles * Fresh(cargo, hours);
        w.money += pay;
        return pay;
    }

    int Board(World& w, int station, const std::vector<int>& to, int seats, std::vector<int>& aboard)
    {
        aboard.assign(to.size(), 0);
        if (station < 0 || station >= int(w.stations.size()) || seats <= 0) return 0;
        Station& s = w.stations[size_t(station)];
        int total = 0;
        // fill the seats in proportion to who's waiting for each stop
        double want = 0;
        for (int b : to)
            if (b >= 0 && b < int(s.ridersTo.size()) && b != station) want += s.ridersTo[size_t(b)];
        if (want <= 0) return 0;
        const double share = std::min(1.0, seats / want);
        for (size_t k = 0; k < to.size(); ++k)
        {
            const int b = to[k];
            if (b < 0 || b >= int(s.ridersTo.size()) || b == station) continue;
            const int go = int(std::floor(s.ridersTo[size_t(b)] * share));
            aboard[k] = go;
            s.ridersTo[size_t(b)] -= go;
            total += go;
        }
        s.waiting[size_t(Cargo::Passengers)] = std::max(0.0, s.waiting[size_t(Cargo::Passengers)] - total);
        return total;
    }

    double Fare(World& w, int from, int to, int riders, double hours)
    {
        if (from < 0 || to < 0 || from >= int(w.stations.size()) || to >= int(w.stations.size())) return 0.0;
        const Station& a = w.stations[size_t(from)];
        const Station& b = w.stations[size_t(to)];
        const double pay = Info(Cargo::Passengers).perTonMile * riders * Miles(Dist(a.x, a.y, b.x, b.y)) * Fresh(Cargo::Passengers, hours);
        w.money += pay;
        return pay;
    }
}
