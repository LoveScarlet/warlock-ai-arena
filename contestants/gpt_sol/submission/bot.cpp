// Warlock AI Arena submission.
// The first section is the organizer's public protocol and collision helper code.
// The contestant policy starts in namespace arena_bot.

#ifndef WARLOCK_HPP
#define WARLOCK_HPP

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace warlock {

inline constexpr double DT = 0.05, BODY_R = 0.45, RUN_V = 5.0, MAX_HP = 160.0;
inline constexpr int DELAY = 4, MAX_TICKS = 1500, MAX_PLAYERS = 8, GCD = 7, GOLD = 10;
inline constexpr double EPS = 1e-8, INF = std::numeric_limits<double>::infinity();
inline constexpr double PI = 3.14159265358979323846;

struct Vec {
    double x = 0, y = 0;
    Vec operator+(Vec b) const { return {x + b.x, y + b.y}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y}; }
    Vec operator*(double a) const { return {x * a, y * a}; }
    Vec operator/(double a) const { return {x / a, y / a}; }
    Vec& operator+=(Vec b) { x += b.x; y += b.y; return *this; }
};
inline double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y; }
inline double norm2(Vec a) { return dot(a, a); }
inline double norm(Vec a) { return std::hypot(a.x, a.y); }
inline bool finite(Vec a) { return std::isfinite(a.x) && std::isfinite(a.y); }
inline Vec unit(Vec a) {
    const double scale = std::max(std::abs(a.x), std::abs(a.y));
    return scale > EPS ? (a / scale) / norm(a / scale) : Vec{};
}
inline Vec limit(Vec a, double cap) { return norm2(a) > cap * cap ? unit(a) * cap : a; }
inline Vec rotate(Vec a, double radians) {
    double c = std::cos(radians), s = std::sin(radians);
    return {c * a.x - s * a.y, s * a.x + c * a.y};
}

enum SkillId {
    FIREBALL, FROSTBOLT, FIRE_MINE, DRAIN, SHOCKWAVE, RUSH, LIGHTNING,
    MAGMA_ORB, METEOR, GRAVITY, SWAP, SHIELD, TELEPORT, FIRE_BARRAGE,
    HOOK, BOOMERANG, WIND_STEP, ARCANE_LANCE, SKILL_COUNT
};
struct Skill {
    const char* key;
    int cost, cooldown, windup; // ticks
    double speed, range, radius, damage, knockback;
    int power;
};
inline constexpr std::array<Skill, SKILL_COUNT> SKILLS{{
    {"fireball",     0,  52, 3, 23.0, 17.0, .36, 12, 27.0, 2},
    {"frostbolt",    2,  50, 3, 29.0, 19.0, .28,  5,  9.0, 1},
    {"fire_mine",    2, 100, 3,  0.0,  7.0, 2.4, 12, 32.0, 0},
    {"drain",        2, 210, 4,  0.0,  0.0, 0.0,-20,  0.0, 0},
    {"shockwave",    4,  96, 2,  0.0,  0.0, 3.1,  8, 40.0, 0},
    {"rush",         3, 120, 2, 16.0,  4.8, 0.3, 10, 36.0, 0},
    {"lightning",    3, 108, 3,  0.0, 16.0,.375, 28,  8.0, 0},
    {"magma_orb",    3, 120, 5, 17.5, 18.0, .62, 14, 44.0, 4},
    {"meteor",       4, 152, 3,  0.0, 17.0, 2.5, 40, 46.0, 0},
    {"gravity",      4, 110, 7,  0.0, 15.0, 3.5,  8, 28.0, 0},
    {"swap",         3, 144, 3, 35.0, 18.0, .32,  4,  0.0, 2},
    {"shield",       5,  90, 0,  0.0,  0.0, .65,  0,  0.0, 0},
    {"teleport",     5, 140, 1,  0.0,  7.2, 0.0,  0,  0.0, 0},
    {"fire_barrage", 3, 108, 1, 22.0,  9.5, .24,  6, 13.0, 1},
    {"hook",         3, 110, 3, 28.0, 16.0, .34,  6, 26.0, 2},
    {"boomerang",    2, 112, 2, 21.0, 11.5, .38,  9, 20.0, 2},
    {"wind_step",    2, 200, 1,  0.0,  4.2, 0.0,  0,  0.0, 0},
    {"arcane_lance", 4, 130, 5,  8.0, 12.0, .26, 20, 28.0, 3},
}};

struct Circle { Vec pos; double radius = 0; };
struct Map {
    std::string name;
    double bound = 36; // distance from the origin to each of the four outer walls
    double ice_from = 0; // fractional initial radius; zero disables ice
    std::vector<Circle> walls, islands, ices;
    double bridge_length = 0, bridge_width = 0; // half extents
    int bridge_until = 0;                      // real tick, exclusive
    double scale = 1;

    bool safe(Vec p, double ring, int tick) const {
        if (ring <= 0 || norm2(p) > ring * ring + EPS) return false;
        if (islands.empty()) return true;
        if (tick < bridge_until && std::abs(p.x) <= bridge_length + EPS &&
            std::abs(p.y) <= bridge_width + EPS) return true;
        for (const auto& a : islands)
            if (norm2(p - a.pos) <= a.radius * a.radius + EPS) return true;
        return false;
    }
    bool open(Vec p, double r = BODY_R) const {
        if (std::abs(p.x) + r > bound + EPS || std::abs(p.y) + r > bound + EPS) return false;
        for (const auto& w : walls)
            if (norm(p - w.pos) < w.radius + r - EPS) return false;
        return true;
    }
    double friction(Vec p, double ring, double initial_ring, int tick) const {
        if (!safe(p, ring, tick)) return .88;
        if (ice_from > 0 && norm(p) >= initial_ring * ice_from) return .92;
        for (const auto& c : ices)
            if (norm2(p - c.pos) <= c.radius * c.radius + EPS) return .92;
        return .88;
    }
};

inline Map read_map(std::istream& in) {
    Map map;
    std::string key;
    int version;
    if (!(in >> key >> version) || key != "WARLOCK_MAP" || version != 1)
        throw std::runtime_error("expected WARLOCK_MAP 1");
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        std::istringstream row(line);
        row.imbue(std::locale::classic());
        if (!(row >> key)) continue;
        if (key == "name") row >> map.name;
        else if (key == "bounds") row >> map.bound;
        else if (key == "ice_from") row >> map.ice_from;
        else if (key == "wall" || key == "island" || key == "ice") {
            Circle c;
            row >> c.pos.x >> c.pos.y >> c.radius;
            if (!finite(c.pos) || !std::isfinite(c.radius) || c.radius <= 0)
                throw std::runtime_error("invalid map circle");
            if (key == "wall") map.walls.push_back(c);
            else if (key == "island") map.islands.push_back(c);
            else map.ices.push_back(c);
        } else if (key == "bridge") row >> map.bridge_length >> map.bridge_width >> map.bridge_until;
        else throw std::runtime_error("unknown map directive: " + key);
        if (!row) throw std::runtime_error("malformed map directive: " + key);
        std::string extra;
        if (row >> extra) throw std::runtime_error("extra map token: " + extra);
    }
    if (map.name.empty() || !std::isfinite(map.bound) || map.bound < 16 || map.bound > 100 ||
        !std::isfinite(map.ice_from) || map.ice_from < 0 || map.ice_from >= 1 ||
        !std::isfinite(map.bridge_length) || !std::isfinite(map.bridge_width) ||
        map.bridge_length < 0 || map.bridge_width < 0 || map.bridge_until < 0 ||
        map.walls.size() > 64 || map.islands.size() > 16 || map.ices.size() > 32)
        throw std::runtime_error("invalid map configuration");
    return map;
}

using Build = std::vector<int>; // shop skills only; fireball is granted by the referee
inline bool valid_build(const Build& build) {
    if (build.size() > 3) return false;
    std::bitset<SKILL_COUNT> chosen;
    int price = 0;
    for (int skill : build) {
        if (skill <= FIREBALL || skill >= SKILL_COUNT || chosen.test(skill)) return false;
        chosen.set(skill);
        price += SKILLS[skill].cost;
    }
    return price <= GOLD;
}

struct GameInfo {
    int mode = 0, seat = 0, count = 2;
    double initial_ring = 14;
    Map map;
    std::vector<int> teams;
    std::vector<Vec> spawns;
    std::vector<Build> builds; // populated by BUILDS before init; includes fireball
};
struct Action {
    Vec move;                   // direction and magnitude in the unit disk
    int skill = -1;              // SkillId, or -1 for no cast
    Vec target;                  // world-space point; aimed skills lock its direction on acceptance
    std::uint16_t msg = 0;
};
struct PlayerView {
    int seat = 0, team = 0, sample_tick = 0;
    bool alive = true;
    double hp = MAX_HP;
    Vec pos, velocity, knockback;
    int gcd_end = 0, shield_end = 0, slow_end = 0, armor_end = 0, rush_end = 0;
    int cast = -1, cast_end = 0; // -1: idle; 0..SKILL_COUNT-1: allied skill id; SKILL_COUNT: enemy casting (skill hidden)
    Vec aim, target;
    std::array<int, SKILL_COUNT> cd_end{};
    std::uint16_t msg = 0;
};
struct ProjectileView {
    int id = 0, owner = 0, sample_tick = 0, skill = 0, power = 0;
    Vec pos, velocity;
    double radius = 0, remaining = 0, damage = 0, knockback = 0;
    bool reflected = false;
};
struct MineView {
    int id = 0, owner = 0, sample_tick = 0, arm_tick = 0, expire_tick = 0;
    double detonate_at = -1; // measured in ticks, including the swept contact fraction
    Vec pos;
};
struct FieldView {
    int id = 0, owner = 0, sample_tick = 0, end_tick = 0;
    Vec pos;
    double radius = 3.5, damage = 6, knockback = 8, end_at = 0;
};
struct WarningView {
    int id = 0, owner = 0, sample_tick = 0, skill = 0, fire_tick = 0;
    Vec pos, direction;
    double radius = 0, range = 0;
};
struct RuneView {
    int id = 0, kind = 0;
    Vec pos;
    double radius = 0.9;
};
struct Observation {
    int tick = 0, seat = 0, delayed_tick = 0;
    double radius = 14;
    bool bridge_active = false;
    std::vector<PlayerView> players; // indexed by seat; compare expiry fields with sample_tick
    std::vector<ProjectileView> projectiles;
    std::vector<MineView> mines;
    std::vector<FieldView> fields;
    std::vector<WarningView> warnings;
    std::vector<RuneView> runes;

    const PlayerView& self() const { return players.at(seat); }
};
using Obs = Observation;

namespace wire {
inline std::ostream& put(std::ostream& o, Vec a) { return o << ' ' << a.x << ' ' << a.y; }
inline std::istream& get(std::istream& i, Vec& a) { return i >> a.x >> a.y; }

inline void put_map(std::ostream& o, const Map& m) {
    o << ' ' << m.name << ' ' << m.bound << ' ' << m.ice_from << ' ' << m.scale
      << ' ' << m.bridge_length << ' ' << m.bridge_width << ' ' << m.bridge_until;
    for (const auto* group : {&m.walls, &m.islands, &m.ices}) {
        o << ' ' << group->size();
        for (const auto& c : *group) put(o, c.pos) << ' ' << c.radius;
    }
}
inline void get_map(std::istream& i, Map& m) {
    i >> m.name >> m.bound >> m.ice_from >> m.scale >> m.bridge_length >> m.bridge_width >> m.bridge_until;
    for (auto* group : {&m.walls, &m.islands, &m.ices}) {
        unsigned size = 0;
        if (!(i >> size) || size > 64) throw std::runtime_error("invalid map list");
        group->resize(size);
        for (auto& c : *group) get(i, c.pos) >> c.radius;
    }
}
inline void configure(std::ios& stream) { stream.imbue(std::locale::classic()); }
inline std::string init_line(const GameInfo& gi) {
    std::ostringstream o;
    configure(o);
    o << std::setprecision(17) << "INIT 1.2 " << gi.mode << ' ' << gi.seat << ' ' << gi.count
      << ' ' << gi.initial_ring;
    put_map(o, gi.map);
    for (int n = 0; n < gi.count; ++n) put(o << ' ' << gi.teams[n], gi.spawns[n]);
    return o.str();
}
inline std::string builds_line(const GameInfo& gi) {
    std::ostringstream o;
    o << "BUILDS";
    for (const auto& b : gi.builds) {
        o << ' ' << b.size();
        for (int s : b) o << ' ' << s;
    }
    return o.str();
}

inline void put_player(std::ostream& o, const PlayerView& p) {
    o << ' ' << p.seat << ' ' << p.team << ' ' << p.sample_tick << ' ' << p.alive << ' ' << p.hp;
    put(o, p.pos); put(o, p.velocity); put(o, p.knockback);
    o << ' ' << p.gcd_end << ' ' << p.shield_end << ' ' << p.slow_end << ' ' << p.armor_end
      << ' ' << p.rush_end << ' ' << p.cast << ' ' << p.cast_end;
    put(o, p.aim); put(o, p.target);
    for (int cd : p.cd_end) o << ' ' << cd;
    o << ' ' << p.msg;
}
inline void get_player(std::istream& i, PlayerView& p) {
    i >> p.seat >> p.team >> p.sample_tick >> p.alive >> p.hp;
    get(i, p.pos); get(i, p.velocity); get(i, p.knockback);
    i >> p.gcd_end >> p.shield_end >> p.slow_end >> p.armor_end >> p.rush_end >> p.cast >> p.cast_end;
    get(i, p.aim); get(i, p.target);
    for (int& cd : p.cd_end) i >> cd;
    i >> p.msg;
}
template<class T, class F>
inline void put_list(std::ostream& o, const std::vector<T>& list, F put_one) {
    o << ' ' << list.size();
    for (const auto& a : list) put_one(o, a);
}
template<class T, class F>
inline void get_list(std::istream& i, std::vector<T>& list, F get_one, unsigned max = 2048) {
    unsigned count = 0;
    if (!(i >> count) || count > max) throw std::runtime_error("invalid OBS list size");
    list.resize(count);
    for (auto& a : list) get_one(i, a);
}
inline std::string obs_line(const Observation& b) {
    std::ostringstream o;
    configure(o);
    o << std::setprecision(17) << "OBS " << b.tick << ' ' << b.seat << ' ' << b.delayed_tick
      << ' ' << b.radius << ' ' << b.bridge_active;
    put_list(o, b.players, put_player);
    put_list(o, b.projectiles, [](auto& os, const auto& a) {
        os << ' ' << a.id << ' ' << a.owner << ' ' << a.sample_tick << ' ' << a.skill << ' ' << a.power;
        put(os, a.pos); put(os, a.velocity);
        os << ' ' << a.radius << ' ' << a.remaining << ' ' << a.damage << ' ' << a.knockback << ' ' << a.reflected;
    });
    put_list(o, b.mines, [](auto& os, const auto& a) {
        os << ' ' << a.id << ' ' << a.owner << ' ' << a.sample_tick << ' ' << a.arm_tick
           << ' ' << a.expire_tick << ' ' << a.detonate_at;
        put(os, a.pos);
    });
    put_list(o, b.fields, [](auto& os, const auto& a) {
        os << ' ' << a.id << ' ' << a.owner << ' ' << a.sample_tick << ' ' << a.end_tick;
        put(os, a.pos) << ' ' << a.radius << ' ' << a.damage << ' ' << a.knockback << ' ' << a.end_at;
    });
    put_list(o, b.warnings, [](auto& os, const auto& a) {
        os << ' ' << a.id << ' ' << a.owner << ' ' << a.sample_tick << ' ' << a.skill << ' ' << a.fire_tick;
        put(os, a.pos); put(os, a.direction) << ' ' << a.radius << ' ' << a.range;
    });
    put_list(o, b.runes, [](auto& os, const auto& a) {
        os << ' ' << a.id << ' ' << a.kind;
        put(os, a.pos) << ' ' << a.radius;
    });
    return o.str();
}
inline bool read_obs(std::istream& i, Observation& b) {
    i >> b.tick >> b.seat >> b.delayed_tick >> b.radius >> b.bridge_active;
    get_list(i, b.players, get_player, MAX_PLAYERS);
    get_list(i, b.projectiles, [](auto& is, auto& a) {
        is >> a.id >> a.owner >> a.sample_tick >> a.skill >> a.power;
        get(is, a.pos); get(is, a.velocity);
        is >> a.radius >> a.remaining >> a.damage >> a.knockback >> a.reflected;
    });
    get_list(i, b.mines, [](auto& is, auto& a) {
        is >> a.id >> a.owner >> a.sample_tick >> a.arm_tick >> a.expire_tick >> a.detonate_at;
        get(is, a.pos);
    });
    get_list(i, b.fields, [](auto& is, auto& a) {
        is >> a.id >> a.owner >> a.sample_tick >> a.end_tick;
        get(is, a.pos) >> a.radius >> a.damage >> a.knockback >> a.end_at;
    });
    get_list(i, b.warnings, [](auto& is, auto& a) {
        is >> a.id >> a.owner >> a.sample_tick >> a.skill >> a.fire_tick;
        get(is, a.pos); get(is, a.direction) >> a.radius >> a.range;
    });
    get_list(i, b.runes, [](auto& is, auto& a) {
        is >> a.id >> a.kind;
        get(is, a.pos) >> a.radius;
    });
    return bool(i) && b.seat >= 0 && b.seat < static_cast<int>(b.players.size());
}

template<class Bot>
int player_main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    configure(std::cin); configure(std::cout);
    std::cout << std::setprecision(17);
    try {
        Bot bot;
        std::string tag, version;
        GameInfo gi;
        if (!(std::cin >> tag >> version >> gi.mode >> gi.seat >> gi.count >> gi.initial_ring) ||
            tag != "INIT" || version != "1.2" || gi.count < 2 || gi.count > MAX_PLAYERS) return 2;
        get_map(std::cin, gi.map);
        gi.teams.resize(gi.count);
        gi.spawns.resize(gi.count);
        for (int n = 0; n < gi.count; ++n) get(std::cin >> gi.teams[n], gi.spawns[n]);
        Build chosen = bot.choose_build(gi);
        std::cout << "BUILD " << chosen.size();
        for (int s : chosen) std::cout << ' ' << s;
        std::cout << std::endl;
        if (!(std::cin >> tag) || tag != "BUILDS") return 2;
        gi.builds.resize(gi.count);
        for (auto& b : gi.builds) {
            unsigned n = 0;
            if (!(std::cin >> n) || n > 4) return 2;
            b.resize(n);
            for (int& s : b) std::cin >> s;
        }
        bot.init(gi);
        Observation obs;
        while (std::cin >> tag) {
            if (tag == "END") return 0;
            if (tag != "OBS" || !read_obs(std::cin, obs)) return 2;
            const Action a = bot.decide(obs);
            put(put(std::cout << "ACT " << obs.tick, a.move) << ' ' << a.skill, a.target) << ' ' << a.msg << std::endl;
        }
        return 0;
    } catch (...) {
        return 2;
    }
}
} // namespace wire

#define WARLOCK_MAIN(Bot) int main() { return ::warlock::wire::player_main<Bot>(); }
namespace physics {

// Earliest contact of a moving relative point with a disk. The velocity is in m/s.
inline double contact(Vec offset, Vec velocity, double radius, double horizon) {
    const double c = norm2(offset) - radius * radius;
    if (c <= EPS) return 0;
    const double a = norm2(velocity), b = dot(offset, velocity);
    if (a <= EPS || b >= 0) return INF;
    const double discriminant = b * b - a * c;
    if (discriminant < -EPS) return INF;
    const double time = c / (-b + std::sqrt(std::max(0.0, discriminant)));
    return time <= horizon + EPS ? std::clamp(time, 0.0, horizon) : INF;
}

struct WallHit { double time; Vec normal; };
inline std::vector<WallHit> walls(const Map& map, Vec p, Vec v, double radius, double horizon) {
    std::vector<WallHit> hits;
    const double bound = map.bound - radius;
    auto plane = [&](double coordinate, double speed, Vec normal) {
        if (speed <= EPS) return;
        const double time = (bound - coordinate) / speed;
        if (time <= horizon + EPS) hits.push_back({std::clamp(time, 0.0, horizon), normal});
    };
    plane(p.x, v.x, {-1, 0}); plane(-p.x, -v.x, {1, 0});
    plane(p.y, v.y, {0, -1}); plane(-p.y, -v.y, {0, 1});
    for (const auto& c : map.walls) {
        const Vec offset = p - c.pos;
        const double r = radius + c.radius;
        if (norm2(offset) <= r * r + EPS && dot(offset, v) >= -EPS) continue;
        const double t = contact(offset, v, r, horizon);
        if (std::isfinite(t)) hits.push_back({t, unit(offset + v * t)});
    }
    return hits;
}
inline Vec along_wall(Vec v, Vec normal) { return v - normal * std::min(0.0, dot(v, normal)); }

inline Vec blink_landing(const Map& map, Vec p, Vec target, double range) {
    const Vec step = limit(target - p, range);
    const double length = norm(step);
    if (length <= EPS || map.open(p + step)) return p + step;
    const Vec d = unit(step);
    std::vector<double> candidates{0};
    for (const auto& h : walls(map, p, d, BODY_R, length)) candidates.push_back(h.time);
    std::sort(candidates.rbegin(), candidates.rend());
    for (double t : candidates) {
        const Vec point = p + d * t;
        if (map.open(point)) return point;
    }
    return p;
}

inline std::uint64_t next_random(std::uint64_t& seed) {
    std::uint64_t z = (seed += UINT64_C(0x9e3779b97f4a7c15));
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}
} // namespace physics
} // namespace warlock
#endif // WARLOCK_HPP

namespace arena_bot {
using namespace warlock;

constexpr int LOOK = 36, BRANCHES = 9, PLAN = 22;
constexpr double BIG = 1e9;
double len(Vec a) { return std::sqrt(norm2(a)); }
double cross(Vec a, Vec b) { return a.x * b.y - a.y * b.x; }
Vec perp(Vec a) { return {-a.y, a.x}; }
double clip(double x, double a = 0, double b = 1) { return std::clamp(x, a, b); }

struct Surface {
    const Map* map = nullptr;
    int tick = 0;
    double ring = 0, shrink = .02;

    double future_ring(int step) const { return std::max(0.0, ring - shrink * step); }

    double margin(Vec p, int step = 0) const {
        const double radial = future_ring(step) - len(p);
        if (map->islands.empty()) return radial;
        double ground = -BIG;
        if (tick + step < map->bridge_until && map->bridge_width > 0) {
            const double x = map->bridge_length - std::abs(p.x), y = map->bridge_width - std::abs(p.y);
            ground = x < 0 && y < 0 ? -std::hypot(x, y) : std::min(x, y);
        }
        for (const auto& a : map->islands) ground = std::max(ground, a.radius - len(p - a.pos));
        return std::min(radial, ground);
    }

    double friction(Vec p, double initial, int step) const {
        if (margin(p, step) < 0) return .88;
        if (map->ice_from > 0 && norm2(p) >= std::pow(initial * map->ice_from, 2)) return .92;
        for (const auto& c : map->ices) if (norm2(p - c.pos) <= c.radius * c.radius) return .92;
        return .88;
    }
};

struct Collision { double t = INF; Vec normal; };

Collision first_wall(const Map& map, Vec p, Vec v, double padding, double time) {
    Collision best;
    const double bound = map.bound - padding;
    auto plane = [&](double x, double speed, Vec n) {
        if (speed <= EPS) return;
        const double t = std::max(0.0, (bound - x) / speed);
        if (t <= time + EPS && t < best.t) best = {t, n};
    };
    plane(p.x, v.x, {-1, 0}); plane(-p.x, -v.x, {1, 0});
    plane(p.y, v.y, {0, -1}); plane(-p.y, -v.y, {0, 1});
    for (const auto& w : map.walls) {
        const Vec offset = p - w.pos;
        const double r = w.radius + padding;
        if (dot(offset, v) >= -EPS) continue;
        const double t = physics::contact(offset, v, r, std::min(time, best.t));
        if (t < best.t) best = {t, unit(offset + v * t)};
    }
    return best;
}

bool clear_path(const Map& map, Vec from, Vec to, double padding) {
    return !std::isfinite(first_wall(map, from, to - from, padding, 1).t);
}

struct Body { Vec pos, knock, pull; };

void advance_body(const Map& map, Body& b, Vec drive, double seconds = DT) {
    Vec velocity = drive + b.knock + b.pull;
    for (int i = 0; i < 3 && seconds > EPS; ++i) {
        const auto hit = first_wall(map, b.pos, velocity, BODY_R, seconds);
        if (!std::isfinite(hit.t)) {
            b.pos += velocity * seconds;
            return;
        }
        b.pos += velocity * hit.t + hit.normal * 1e-6;
        seconds -= hit.t;
        velocity = physics::along_wall(velocity, hit.normal);
        b.knock = physics::along_wall(b.knock, hit.normal);
        b.pull = physics::along_wall(b.pull, hit.normal);
    }
}

double speed_fraction(Vec knock, bool casting, double slow) {
    return std::min(casting ? .5 : 1.0, norm2(knock) > RUN_V * RUN_V ? .30 : 1.0) * slow;
}

struct Enemy {
    const PlayerView* view = nullptr;
    std::array<std::array<Body, LOOK + 1>, BRANCHES> future;
    std::array<double, BRANCHES> mass{};
    Vec drive, previous_drive, turn, average_drive;
    struct Prediction {
        int tick = -100;
        std::array<Vec, BRANCHES> pos{};
    };
    std::array<Prediction, 24> validation;
    std::array<double, BRANCHES> reliability{};
    std::array<int, SKILL_COUNT> estimated_fire{};
    std::array<bool, SKILL_COUNT> repertoire{};
    double predict_error = .45;
    int cast_since = -100, shield_ready = 0, slow_end = 0, intent_tick = -100;
    int last_attack = -100, last_attack_skill = -1;
    double slow = 1;
    bool live = false, has_shield = false, has_barrage = false, has_gravity = false;

    const Body& at(int step, int branch = 0) const {
        return future[branch][std::clamp(step, 0, LOOK)];
    }
};

struct Trace {
    ProjectileView shot;
    std::array<Vec, PLAN + 2> pos{};
    int until = -1, blast_tick = -1, clash_tick = PLAN + 4;
    double clash_survival = 1.;
    Vec blast;
    bool hostile = false, uncertain = false;
};

struct Hazard {
    Vec pos, direction;
    double radius, range, damage, push, time;
    int owner, skill;
    double probability = 1.;
};

struct Cue {
    Vec origin, target;
    double weight, width, time, speed, release;
    bool beam;
};

struct Goal { Vec pos; double reward = 1.0; bool rune = false, aggressive = false; };

struct Move {
    Vec input, aim;
    int skill = -1;
    double cost = BIG, impact = 0, urgent = 0, terrain = 0, phantom = 0, interrupt = 0;
    Vec early, mid, end;
};

struct Attack {
    int skill = -1, seat = -1;
    Vec target;
    double score = -BIG, chance = 0;
};

struct Config {
    double tempo = 1, rune = 1, avoid = 1, sit = 1, aggression = 1, brace = 1, turn = 1;
};

struct Bot {
    GameInfo info;
    const Config cfg{};
    Surface surf;
    const Obs* obs = nullptr;
    std::array<Enemy, MAX_PLAYERS> enemies;
    std::array<PlayerView, 32> self_history{};
    std::vector<Trace> traces;
    std::vector<Hazard> hazards;
    std::vector<Cue> cues;
    std::vector<Vec> nav;
    std::vector<std::vector<std::pair<int, double>>> edges;
    std::array<Vec, 24> dirs;
    Vec previous_input, anchor, last_guide, catch_pos;
    bool can_catch = false, can_brawl = false;
    Goal goal;
    int focus = -1, old_focus = -1, alive_count = 0, anchor_tick = -100;
    int weave = 1, weave_until = 0;
    int last_tick = -1;
    double old_ring = 0, self_slow = 1.0, preferred = 5.0;
    int self_slow_end = 0;
    std::uint64_t move_rng = 0x133974e91e667a95ULL;

    // One ten-gold build for both formats and every seat.
    Build choose_build(const GameInfo&) { return {SHOCKWAVE, BOOMERANG, RUSH}; }

    bool learned(int s) const {
        const auto& b = info.builds[info.seat];
        return std::find(b.begin(), b.end(), s) != b.end();
    }

    const PlayerView& me() const { return obs->self(); }
    const Map& map() const { return info.map; }
    int now() const { return obs->tick; }
    bool hostile(int owner) const { return info.teams[owner] != info.teams[info.seat]; }
    bool ready(int s) const { return learned(s) && me().cd_end[s] <= now(); }
    bool can_cast() const { return me().gcd_end <= now() && me().cast < 0 && me().rush_end <= now(); }

    void init(const GameInfo& gi) {
        info = gi;
        old_ring = gi.initial_ring;
        can_brawl = learned(SHOCKWAVE);
        for (int i = 0; i < int(dirs.size()); ++i) dirs[i] = rotate({1, 0}, i * (2 * PI / dirs.size()));
        move_rng ^= (2654435761ULL * (gi.seat + 1));
        for (int i = 0; i < gi.count; ++i) {
            const auto& b = gi.builds[i];
            auto includes = [&](int s) { return std::find(b.begin(), b.end(), s) != b.end(); };
            for (int s : b) enemies[i].repertoire[s] = true;
            enemies[i].estimated_fire.fill(-1000);
            enemies[i].has_shield = includes(SHIELD);
            enemies[i].has_barrage = includes(FIRE_BARRAGE);
            enemies[i].has_gravity = includes(GRAVITY);
        }
        build_navigation();
    }

    void build_navigation() {
        surf = {&map(), 0, info.initial_ring, 0.0};
        const auto add = [&](Vec p) {
            if (!map().open(p, BODY_R + .07) || surf.margin(p) < -.25) return;
            for (Vec old : nav) if (norm2(old - p) < .20) return;
            nav.push_back(p);
        };
        add({});
        for (const auto& island : map().islands) {
            add(island.pos);
            for (int i = 0; i < 12; ++i) add(island.pos + dirs[i * 2] * (island.radius * .72));
        }
        for (const auto& wall : map().walls) {
            for (int i = 0; i < 8; ++i) add(wall.pos + dirs[i * 3] * (wall.radius + BODY_R + .30));
        }
        if (map().bridge_width > 0) {
            for (double f : {-1., -.65, -.3, .3, .65, 1.}) add({f * map().bridge_length, 0});
        }
        for (int j = 1; j <= 3; ++j)
            for (int i = 0; i < 12; ++i) add(dirs[i * 2] * (info.initial_ring * .24 * j));
        edges.resize(nav.size());
        for (int i = 0; i < int(nav.size()); ++i) for (int j = i + 1; j < int(nav.size()); ++j) {
            const double dist = len(nav[i] - nav[j]);
            if (dist > 9.1 || !clear_path(map(), nav[i], nav[j], BODY_R + .06)) continue;
            edges[i].emplace_back(j, dist);
            edges[j].emplace_back(i, dist);
        }
    }

    double path_cost(Vec a, Vec b, double dist, int delay, bool urgent) const {
        if (map().islands.empty()) return dist;
        const int n = std::max(2, int(dist / 1.1) + 1);
        double extra = 0;
        for (int i = 1; i <= n; ++i) {
            const double t = (double(i) - .5) / n;
            const double m = surf.margin(a + (b - a) * t, delay + int(t * dist * 4));
            if (m < 0) extra += (urgent ? 1.6 : 3.9) + clip(-m, 0., 3.) * .6;
            else if (m < .75) extra += (.75 - m) * .8;
        }
        return dist * (1 + extra / n);
    }

    // Visibility edges route around pillars. Reprice their ground at arrival time.
    Vec waypoint(Vec from, Vec to, bool urgent) const {
        const double diagonal = len(to - from);
        const double direct = path_cost(from, to, diagonal, 0, urgent);
        if (clear_path(map(), from, to, BODY_R + .035) && direct <= diagonal * 1.15 + .6) return to;
        std::vector<double> dist(nav.size(), BIG), h(nav.size());
        std::vector<Vec> first(nav.size());
        std::vector<char> closed(nav.size());
        Vec result = to;
        double best = clear_path(map(), from, to, BODY_R) ? direct : BIG;
        for (int i = 0; i < int(nav.size()); ++i) {
            h[i] = len(nav[i] - to);
            const double d = len(nav[i] - from);
            if (d > 9.8 || d < .28 || surf.margin(nav[i], int(d * 4)) < -.9 || d + h[i] >= best) continue;
            if (clear_path(map(), from, nav[i], BODY_R + .035)) {
                dist[i] = path_cost(from, nav[i], d, 0, urgent);
                first[i] = nav[i];
            }
        }
        for (int k = 0; k < 48; ++k) {
            int i = -1;
            double low = best;
            for (int j = 0; j < int(nav.size()); ++j) if (!closed[j] && dist[j] + h[j] < low) {
                low = dist[j] + h[j]; i = j;
            }
            if (i < 0) break;
            closed[i] = 1;
            const int delay = int(dist[i] * 3.3);
            if (clear_path(map(), nav[i], to, BODY_R + .04)) {
                const double total = dist[i] + path_cost(nav[i], to, h[i], delay, urgent);
                if (total < best) { best = total; result = first[i]; }
            }
            for (const auto& [j, d] : edges[i]) {
                if (closed[j] || dist[i] + d >= dist[j] || surf.margin(nav[j], delay + int(d * 4)) < -.65) continue;
                const double next = dist[i] + path_cost(nav[i], nav[j], d, delay, urgent);
                if (next < dist[j]) { dist[j] = next; first[j] = first[i]; }
            }
        }
        return result;
    }

    Vec recovery_point(Vec p, int step) const {
        const double ring = std::max(.0, surf.future_ring(step) - .35);
        if (map().islands.empty()) return limit(p, std::max(0., ring - .7));
        Vec best{};
        double cost = BIG;
        for (const auto& a : map().islands) {
            Vec q = p;
            const double r = std::max(.05, a.radius - .62);
            for (int j = 0; j < 3; ++j) {
                q = a.pos + limit(q - a.pos, r);
                q = limit(q, ring);
            }
            const double penalty = std::max(0.0, len(q - a.pos) - r);
            const double v = norm2(q - p) + (penalty > .04 ? 100 + 40 * penalty : 0);
            if (v < cost) { cost = v; best = q; }
        }
        if (now() + step < map().bridge_until - 2 && map().bridge_width > .1 && map().bridge_length > .1) {
            Vec q{std::clamp(p.x, -map().bridge_length + .10, map().bridge_length - .10),
                  std::clamp(p.y, -map().bridge_width + .10, map().bridge_width - .10)};
            q = limit(q, ring);
            const double v = norm2(q - p) + .45;
            if (v < cost) best = q;
        }
        return best;
    }

    Vec active_pull(Vec p, Vec last, int step) const {
        const FieldView* closest = nullptr;
        double near = INF;
        for (const auto& f : obs->fields) {
            if (!hostile(f.owner) || f.end_at <= now() + step) continue;
            const double d = norm2(f.pos - p);
            if (d < near && d <= std::pow(f.radius + BODY_R, 2)) { near = d; closest = &f; }
        }
        return closest ? limit(last + unit(closest->pos - p) * .575, 5.5) : Vec{};
    }

    bool locked(Vec p, int step) const {
        for (const auto& f : obs->fields) {
            if (hostile(f.owner) && f.end_at > now() + step &&
                norm2(f.pos - p) <= std::pow(f.radius + BODY_R, 2)) return true;
        }
        return false;
    }

    void track_self() {
        if (me().slow_end <= now()) self_slow = 1.;
        else if (me().slow_end != self_slow_end) self_slow = me().slow_end - now() >= 21 ? .30 : .75;
        self_slow_end = me().slow_end;
        self_history[now() % self_history.size()] = me();
    }

    // Opponents are stamped four ticks in the past. Keep several plausible controls
    // and reweight them when their previously predicted positions become observable.
    void predict_enemies() {
        for (const auto& p : obs->players) {
            if (!hostile(p.seat)) continue;
            auto& e = enemies[p.seat];
            e.view = &p;
            e.live = p.alive;
            if (!p.alive) continue;
            if (e.intent_tick != p.sample_tick) {
                if (p.cast < 0) e.cast_since = -100;
                else if (e.cast_since < 0) e.cast_since = p.sample_tick;
                if (p.shield_end > p.sample_tick) e.shield_ready = std::max(e.shield_ready, p.shield_end + 80);
                if (p.slow_end <= p.sample_tick) e.slow = 1;
                else if (p.slow_end != e.slow_end) e.slow = p.slow_end - p.sample_tick >= 21 ? .30 : .75;
                e.slow_end = p.slow_end;
                const Vec drive = p.velocity - p.knockback;
                e.turn = e.turn * .72 + limit(drive - e.previous_drive, 5.) * .28;
                e.previous_drive = drive;
                auto& proof = e.validation[p.sample_tick % e.validation.size()];
                if (proof.tick == p.sample_tick) {
                    const bool impact = len(p.knockback) > 10. && p.sample_tick > 5;
                    double nearest = 50.;
                    for (int i = 0; i < BRANCHES; ++i) {
                        const double error = len(proof.pos[i] - p.pos);
                        nearest = std::min(nearest, error);
                        if (!impact) e.reliability[i] = e.reliability[i] * .96 +
                            .04 * std::exp(-error * error / 1.1);
                    }
                    if (!impact) e.predict_error = .96 * e.predict_error + .04 * std::min(nearest, 2.);
                }
                e.intent_tick = p.sample_tick;
            }
            const bool casting = p.cast >= 0 && !(e.has_barrage && p.sample_tick - e.cast_since >= 4);
            Vec drive = p.velocity - p.knockback;
            if (p.rush_end > p.sample_tick) drive = unit(drive) * RUN_V;
            const double fraction = speed_fraction(p.knockback, casting, e.slow);
            drive = limit(drive / (RUN_V * fraction), 1.);
            if (p.cast >= 0 && len(drive) < .25) drive = e.drive * .7 + drive * .3;
            e.drive = drive;
            e.average_drive = e.average_drive * .89 + drive * .11;
            Vec travel = unit(drive);
            if (norm2(travel) < EPS) travel = unit(me().pos - p.pos);
            const Vec lateral = perp(unit(p.pos - me().pos));
            e.mass = {.32, .11, .11, .08, .065, .065, .055, .085, .11};
            const double mobile = len(drive);
            if (mobile < .35 && (casting || norm2(p.knockback) > 25)) {
                const double increment = .1 * (1 - mobile);
                e.mass[0] += increment;
                e.mass[4] -= increment * .5;
                e.mass[5] -= increment * .5;
            }
            Vec tactical = unit(recovery_point(p.pos, 4) - p.pos);
            if (norm2(tactical) < .01) {
                const Vec apparent = me().pos - me().velocity * (DT * DELAY);
                if (len(apparent - p.pos) > 5.5) tactical = unit(apparent - p.pos);
                else if (len(apparent - p.pos) < 2.5) tactical = unit(p.pos - apparent);
                else tactical = e.average_drive;
            }
            for (const auto& r : obs->runes) {
                if (norm2(r.pos - p.pos) < 55. && dot(r.pos - p.pos, drive) > 0.) {
                    tactical = unit(r.pos - p.pos);
                    break;
                }
            }
            std::array<Vec, BRANCHES> plans{{
                drive, rotate(travel, .57) * std::max(.7, mobile),
                rotate(travel, -.57) * std::max(.7, mobile),
                drive * .17, lateral * .92, lateral * -.92, travel * -.82, e.average_drive, tactical
            }};
            if (len(e.turn) > .45 && mobile > .35) {
                plans[0] = limit(drive + e.turn * .045, 1.);
                const double sign = cross(drive, e.turn);
                if (std::abs(sign) > .14) {
                    e.mass[sign > 0 ? 1 : 2] += .04;
                    e.mass[sign > 0 ? 2 : 1] -= .04;
                }
            }
            double sum_mass = 0.;
            for (int i = 0; i < BRANCHES; ++i) {
                e.mass[i] *= .30 + e.reliability[i];
                sum_mass += e.mass[i];
            }
            for (auto& m : e.mass) m /= sum_mass;
            const int age = now() - p.sample_tick;
            for (int h = 0; h < BRANCHES; ++h) {
                Body b{p.pos, p.knockback, {}};
                for (int t = -age; t <= LOOK; ++t) {
                    if (t >= 0) e.future[h][t] = b;
                    if (t == LOOK) break;
                    const int sim_tick = now() + t;
                    const double m = surf.margin(b.pos, t);
                    Vec input = sim_tick < p.sample_tick + 2 ? drive : plans[h];
                    if (m < 1.0 && h != 4 && h != 5) {
                        const Vec inward = unit(recovery_point(b.pos, t) - b.pos);
                        const double urgency = clip(.63 - m * .50, .05, .96);
                        if (dot(input, inward) < .65) input = limit(input * (1. - urgency) + inward * urgency, 1.);
                    }
                    const bool holding = casting && sim_tick < e.cast_since + 4;
                    const double slow = sim_tick < p.slow_end ? e.slow : 1.0;
                    const Vec run = p.rush_end > sim_tick
                        ? unit(p.velocity - p.knockback) * SKILLS[RUSH].speed
                        : input * (RUN_V * speed_fraction(b.knock, holding, slow));
                    const double f = surf.friction(b.pos, info.initial_ring, t);
                    if (h <= 2) {
                        const FieldView* pulled = nullptr;
                        double d = INF;
                        for (const auto& fld : obs->fields) {
                            if (info.teams[fld.owner] == p.team || fld.end_at <= sim_tick) continue;
                            const double d2 = norm2(fld.pos - b.pos);
                            if (d2 < d && d2 <= std::pow(fld.radius + BODY_R, 2)) { pulled = &fld; d = d2; }
                        }
                        b.pull = pulled ? limit(b.pull + unit(pulled->pos - b.pos) * .575, 5.5) : Vec{};
                    }
                    advance_body(map(), b, run);
                    b.knock = b.knock * f;
                }
            }
            const int record_tick = now() + 5;
            auto& record = e.validation[record_tick % e.validation.size()];
            record.tick = record_tick;
            for (int h = 0; h < BRANCHES; ++h) record.pos[h] = e.at(5, h).pos;
        }
    }

    Vec projectile_step(const ProjectileView& a, Vec p, Vec& v, double& remaining,
                        double dt, bool& live) const {
        for (int bounce = 0; bounce < 4 && dt > EPS; ++bounce) {
            const double speed = len(v);
            if (speed < EPS) return p;
            const double frame = std::min(dt, remaining / speed);
            const auto wall = a.skill == MAGMA_ORB ? Collision{} : first_wall(map(), p, v, a.radius, frame);
            if (!std::isfinite(wall.t)) {
                p += v * frame;
                remaining -= speed * frame;
                live = remaining > EPS;
                return p;
            }
            p += v * wall.t;
            remaining -= speed * wall.t;
            dt -= wall.t;
            if (a.skill != FIREBALL) { live = false; return p; }
            v = v - wall.normal * (2 * dot(v, wall.normal));
            p += wall.normal * 1e-4;
        }
        return p;
    }

    // Advance stale projectile samples through the public collision geometry.
    // Warnings and our own projectiles already have their actual sample times.
    void read_hazards() {
        traces.clear();
        hazards.clear();
        cues.clear();
        for (const auto& w : obs->warnings) if (w.fire_tick >= now()) {
            if (!hostile(w.owner) && w.skill != METEOR) continue;
            const auto& b = SKILLS[w.skill];
            const bool self = w.owner == info.seat;
            hazards.push_back({w.pos, w.direction, w.radius, w.range, self ? 9. : b.damage,
                               self ? 9. : b.knockback, double(w.fire_tick - now()), w.owner, w.skill});
        }
        for (const auto& m : obs->mines) {
            if (!hostile(m.owner) || m.detonate_at < now() - EPS) continue;
            const auto& b = SKILLS[FIRE_MINE];
            hazards.push_back({m.pos, {}, b.radius, 0., b.damage, b.knockback,
                               m.detonate_at - now(), m.owner, FIRE_MINE});
        }
        for (const auto& f : obs->fields) {
            if (!hostile(f.owner) || f.end_at < now() - EPS) continue;
            hazards.push_back({f.pos, {}, 1.2, 0., f.damage + 14., f.knockback, f.end_at - now(), f.owner, GRAVITY});
        }
        can_catch = false;
        double catch_cost = BIG;
        for (const auto& a : obs->projectiles) {
            const bool foe = hostile(a.owner);
            if (a.skill == BOOMERANG && len(a.velocity) < 16.0) {
                if (a.owner != info.seat || norm2(a.velocity) < 1. ||
                    me().cd_end[BOOMERANG] <= now() + 15 || len(a.pos - me().pos) > 8.6) continue;
                const Vec direction = unit(a.velocity);
                const double ahead = dot(me().pos - a.pos, direction);
                const double distance = std::min({8.25, a.remaining - .1, std::max(0., ahead + .50)});
                const Vec target = a.pos + direction * distance;
                const double self_distance = len(target - me().pos);
                const double value = self_distance * .8 + .12 * distance;
                const double inside = surf.margin(target, int(distance / (DT * 10.5)) + 3);
                if (self_distance > 2.65 || inside < .6 ||
                    self_distance * 1.8 > distance + 1. || !map().open(target) ||
                    !clear_path(map(), me().pos, target, BODY_R) || value > catch_cost) continue;
                can_catch = true;
                catch_cost = value;
                catch_pos = target;
                continue;
            }
            if (a.skill == BOOMERANG && len(a.velocity) < 18.0) continue;
            if (norm2(a.pos - me().pos) > std::pow(a.remaining + 9., 2)) continue;
            if (foe && !a.reflected) {
                auto& e = enemies[a.owner];
                const int start = a.sample_tick - int((SKILLS[a.skill].range - a.remaining) /
                                                       (DT * std::max(1., len(a.velocity))));
                if (start > e.last_attack) { e.last_attack = start; e.last_attack_skill = a.skill; }
                e.estimated_fire[a.skill] = std::max(e.estimated_fire[a.skill], start);
            }
            Trace track;
            track.shot = a;
            track.hostile = foe;
            track.uncertain = a.skill == ARCANE_LANCE && !a.reflected;
            Vec p = a.pos, v = a.velocity;
            double remaining = a.remaining;
            bool live = true;
            for (int t = a.sample_tick - now(); t <= PLAN && live; ++t) {
                if (t >= 0) track.pos[t] = p;
                if (track.uncertain) {
                    Vec target;
                    double d = INF;
                    for (const auto& q : obs->players) if (q.alive && q.team != info.teams[a.owner]) {
                        Vec at = hostile(q.seat) ? enemies[q.seat].at(t).pos : q.pos;
                        if (q.seat == info.seat) {
                            if (t < 0) {
                                const auto& old = self_history[(now() + t) % self_history.size()];
                                if (old.sample_tick == now() + t) at = old.pos;
                            } else at = q.pos + limit(q.velocity, 7.5) * (DT * t);
                        }
                        const double dist = norm2(at - p);
                        if (dist < d) { d = dist; target = at; }
                    }
                    if (d < INF && norm2(target - p) > EPS) v = unit(target - p) * SKILLS[ARCANE_LANCE].speed;
                }
                const Vec next = projectile_step(a, p, v, remaining, DT, live);
                if (t >= 0) {
                    track.pos[t + 1] = next;
                    track.until = t;
                }
                if (foe && t < 0 && !track.uncertain) {
                    const int k = now() + t;
                    const auto& s = self_history[k % self_history.size()];
                    const auto& next_s = self_history[(k + 1) % self_history.size()];
                    if (s.sample_tick == k && next_s.sample_tick == k + 1) {
                        const double touch = physics::contact(p - s.pos, (next - p - next_s.pos + s.pos) / DT,
                                                             a.radius + BODY_R - .025, DT);
                        if (std::isfinite(touch) && (s.hp > next_s.hp + .1 || s.shield_end > k)) live = false;
                    }
                }
                if (!live && a.skill == FROSTBOLT && t >= 0) {
                    track.blast = next;
                    track.blast_tick = t + 1;
                }
                p = next;
            }
            if (track.until >= 0) traces.push_back(track);
            if (track.blast_tick >= 0 && foe) {
                hazards.push_back({track.blast, {}, 2.2, 0, a.damage, a.knockback, double(track.blast_tick),
                                   a.owner, FROSTBOLT});
            }
        }
        resolve_shot_risks();
        read_cast_cues();
    }

    // Cast type and aim are hidden. These lanes are soft costs inferred from
    // the public build, the cast animation and what the caster could have seen.
    void read_cast_cues() {
        for (const auto& e : enemies) {
            if (!e.live) continue;
            const double gap = len(me().pos - e.at(0).pos);
            const double swap_ground = std::min(surf.margin(e.at(0).pos), surf.margin(e.at(4).pos, 4));
            const bool broad_footing = surf.margin(me().pos, 6) > 1.2 && (map().islands.size() != 2 || map().bridge_width <= 0.);
            const bool exchange_threat = broad_footing && e.repertoire[SWAP] && swap_ground < -.55 && gap < 15.2 &&
                                         e.estimated_fire[SWAP] <= now() - 98;
            if ((gap > 11.2 && !exchange_threat) || gap < .43) continue;
            const bool observed = e.cast_since >= 0 && now() - e.cast_since <= 8;
            const int cast = observed ? e.cast_since - 1 : now() - 1;
            const int sample = std::max(0, cast - DELAY);
            const auto& old = self_history[sample % self_history.size()];
            if (old.sample_tick != sample) continue;
            for (int skill : {FIREBALL, FROSTBOLT, LIGHTNING, MAGMA_ORB, BOOMERANG, HOOK, SWAP,
                              FIRE_BARRAGE, ARCANE_LANCE}) {
                if (!e.repertoire[skill] || (!observed && skill != MAGMA_ORB &&
                    skill != FROSTBOLT && skill != FIREBALL && skill != HOOK &&
                    !(skill == SWAP && exchange_threat))) continue;
                if (!observed && !(skill == SWAP && exchange_threat) &&
                    (gap > 8.2 || now() < 7 || e.last_attack > now() - 7)) continue;
                const auto& b = SKILLS[skill];
                const int fired = cast + b.windup;
                const int last = e.estimated_fire[skill];
                if (last > cast - b.cooldown * .50) continue;
                if (gap > b.range + 1.0) continue;
                const double speed = skill == LIGHTNING ? 0. : b.speed;
                const Vec source = e.view->pos + e.view->velocity *
                                   (DT * std::clamp(fired - e.view->sample_tick, -4, 6));
                const double risk = skill == SWAP && exchange_threat ? 1.44 + .16 * clip(-swap_ground, 0., 7.)
                    : (skill == MAGMA_ORB || skill == HOOK ? 1.28 : skill == FROSTBOLT ? 1.1 : .78);
                const double readiness = clip((cast - last - b.cooldown * .45) / (b.cooldown * .45), .2, 1.);
                const double anticipation = observed ? 1.0 : (skill == SWAP && exchange_threat ? .49 : .24) * readiness;
                const Vec travel = limit(old.velocity, 11.);
                const double danger = clip(-surf.margin(me().pos + unit(me().pos - source) * 10.5, 16) / 6.);
                for (double lead : {.50, .96, 1.30}) {
                    double at = skill == LIGHTNING ? fired + 6. : fired + gap / (speed * DT);
                    Vec target = old.pos;
                    for (int k = 0; k < 2; ++k) {
                        target = old.pos + travel * (DT * lead * std::max(0., at - sample));
                        if (speed > 0.) at = fired + len(target - source) / (speed * DT);
                    }
                    if (at < now() - 1.6 || at > now() + 13.0) continue;
                    if (skill != MAGMA_ORB && !clear_path(map(), source, target, b.radius * .85)) continue;
                    const Vec dir = unit(target - source);
                    if (norm2(dir) < EPS) continue;
                    const double distance_weight = skill == SWAP && exchange_threat
                        ? clip((18. - gap) / 7., .35, 1.) : clip((13. - gap) / 6., .18, 1.);
                    const double weight = risk * anticipation * (lead == .96 ? 1. : .64) *
                                          (1. + .57 * danger) * distance_weight;
                    cues.push_back({source, dir, weight, BODY_R + b.radius + .30,
                                    at - now(), speed, double(fired - now()), skill == LIGHTNING});
                }
            }
        }
    }

    void resolve_shot_risks() {
        for (auto& a : traces) {
            if (!a.hostile) continue;
            for (const auto& b : traces) {
                if (a.shot.id == b.shot.id || info.teams[a.shot.owner] == info.teams[b.shot.owner] ||
                    a.shot.skill == SWAP || b.shot.skill == SWAP || a.uncertain || b.uncertain) continue;
                const int until = std::min({a.until, b.until, a.clash_tick - 1, 11});
                for (int t = 0; t <= until; ++t) {
                    const Vec d1 = a.pos[t] - b.pos[t];
                    const Vec d2 = a.pos[t + 1] - b.pos[t + 1];
                    if (physics::contact(d1, d2 - d1, a.shot.radius + b.shot.radius, 1.) >= INF) continue;
                    a.clash_tick = t;
                    // An uncertain stale shot or a prior body impact can invalidate the clash.
                    const double remain = clip(1. - double(b.shot.power) / std::max(1, a.shot.power));
                    a.clash_survival = .33 + .67 * remain;
                    break;
                }
            }
            if (a.shot.skill != FROSTBOLT || alive_count <= 1) continue;
            bool sampled = false;
            for (int t = 0; t <= std::min(a.until, 12) && !sampled; ++t) {
                for (const auto& e : enemies) {
                    if (!e.live || e.view->team == info.teams[a.shot.owner]) continue;
                    const Vec offset = a.pos[t] - e.at(t).pos;
                    const Vec next = a.pos[t + 1] - e.at(t + 1).pos;
                    const double time = physics::contact(offset, next - offset, a.shot.radius + BODY_R, 1.);
                    if (time >= INF) continue;
                    const Vec where = a.pos[t] + (a.pos[t + 1] - a.pos[t]) * time;
                    if (norm2(where - me().pos) < 35.5)
                        hazards.push_back({where, {}, 2.2, 0., a.shot.damage, a.shot.knockback,
                            t + time, a.shot.owner, FROSTBOLT, .38});
                    sampled = true;
                    break;
                }
            }
        }
    }

    double exposure(Vec p, const Enemy& e, int t) const {
        const Vec source = e.at(t).pos;
        const double d = len(source - p);
        if (d > 16.) return 0;
        const Vec dir = unit(p - source);
        const double ice = surf.friction(p, info.initial_ring, t) > .90 ? 1.23 : 1.;
        const double heavy = e.repertoire[MAGMA_ORB] || e.repertoire[SHOCKWAVE] ? 10.9 : 8.1;
        const double push = heavy * ice;
        const auto stop = first_wall(map(), p, dir, BODY_R, push);
        const Vec displaced = p + dir * std::min(push, stop.t);
        const double danger = clip(-surf.margin(displaced, t + 20) / 4., 0., 2.);
        const double los = clear_path(map(), p, source, .29) ? 1. : e.repertoire[MAGMA_ORB] ? .79 : .30;
        const bool broad_footing = surf.margin(p, t) > 1.2 && (map().islands.size() != 2 || map().bridge_width <= 0.);
        const double can_swap_from_lava = broad_footing && e.repertoire[SWAP] && e.estimated_fire[SWAP] < now() - 100
            ? .58 * clip(-surf.margin(source, t) / 3.) : .0;
        return (danger + can_swap_from_lava) * los * clip((16.5 - d) / 11., .08, 1.);
    }

    int num_enemies() const {
        int count = 0;
        for (const auto& e : enemies) if (e.live) ++count;
        return count;
    }

    void choose_goal() {
        const Vec at = me().pos;
        const double m = surf.margin(at);
        const int alive = alive_count;
        const bool solo = alive <= 1;
        const double fast_shrink = std::max(.022, surf.shrink);
        const double ring = surf.future_ring(38);
        const double near_cap = std::max(1.5, ring * .55);
        const Enemy* closest = nullptr;
        double near = INF, best = -BIG;
        focus = -1;
        for (int i = 0; i < info.count; ++i) {
            const auto& e = enemies[i];
            if (!e.live) continue;
            const Vec p = e.at(1).pos;
            const double d = len(p - at);
            if (d < near) { near = d; closest = &e; }
            const double low_hp = clip((95. - e.view->hp) / 75.);
            const double reinforcement = clip((e.view->hp - me().hp) / 72., -.75, .9);
            const double exposed = clip((2.5 - surf.margin(p)) / 4.);
            const double los = learned(MAGMA_ORB) || clear_path(map(), at, p, .3) ? 1. : 0.;
            const double score = -d + 1.4 * los + (solo ? 2.4 : 1.35) * low_hp + 1.8 * exposed +
                                 (solo ? 0. : 1.1 * reinforcement) + (i == old_focus ? 1.05 : 0.);
            if (score > best) { best = score; focus = i; }
        }

        const bool is_round = map().islands.empty();
        const bool bridge_ending = map().bridge_until > 0 && now() + 32 >= map().bridge_until;
        Vec best_anchor = recovery_point(at, 32);
        double best_anchor_cost = BIG;
        auto consider_anchor = [&](Vec p) {
            if (!map().open(p, BODY_R + .065)) return;
            const double margin = surf.margin(p, 34);
            if (margin < -.18) return;
            const double d = len(p - at);
            const double path = path_cost(at, p, d, 0, m < 0);
            double value = .40 * path + 3.4 * std::max(.0, 2.8 - margin) +
                           .23 * std::max(0., len(p) - near_cap);
            if (m < -.5) value += .45 * path;
            if (closest && solo) value += .10 * std::max(0., len(p - closest->at(6).pos) - 7.0);
            if (d < 13.) {
                for (const auto& e : enemies) if (e.live) {
                    const double dist = len(e.at(6).pos - p);
                    if (!solo) value += 1.0 * std::max(0., 6.2 - dist);
                    value += (solo ? 1.25 : 2.05) * exposure(p, e, 6);
                }
            }
            if (bridge_ending && !map().islands.empty()) {
                value += .65 * std::max(0., len(p) - std::max(2.2, ring - 2.8));
            }
            if (value < best_anchor_cost) { best_anchor = p; best_anchor_cost = value; }
        };
        if (now() - anchor_tick < 3 && surf.margin(anchor, 32) > .8 && m > .55) {
            best_anchor = anchor;
            best_anchor_cost = 0.;
        } else {
            anchor_tick = now();
            consider_anchor(at);
            consider_anchor(anchor);
            consider_anchor({});
            consider_anchor(best_anchor);
            for (const auto& a : map().islands) consider_anchor(limit(a.pos, std::max(0., ring - 1.3)));
            for (int j = 0; j < 24; j += 2) {
                consider_anchor(at + dirs[j] * 2.2);
                if (m < 1.8 || !is_round) consider_anchor(at + dirs[j] * 4.8);
            }
            for (Vec p : nav) if (norm2(p - at) < 100. && (m < 1.9 || !map().walls.empty())) consider_anchor(p);
        }
        anchor = best_anchor;
        Goal selected{anchor, m < 0. ? 3.9 : 2.1, false, false};
        preferred = (learned(SHOCKWAVE) ? 2.80 : learned(FIRE_BARRAGE) ? 4.2 : 5.25);
        if (!solo) preferred += 1.85;
        if (can_brawl) {
            if (ready(SHOCKWAVE)) preferred -= solo ? .26 : .55;
            else preferred += .82 * clip((me().cd_end[SHOCKWAVE] - now() - 12.) / 40.);
        }
        if (solo && surf.ring < 6.7) preferred = std::max(2.45, preferred - .85);
        if (learned(GRAVITY) && ready(GRAVITY)) preferred += .5;
        if (learned(LIGHTNING) && !learned(SHOCKWAVE)) preferred += .28;
        if (!ready(SHIELD) && surf.ring < 7.5 && !solo) preferred += .4;

        if (focus >= 0 && (m > .4 || (is_round && m > 0))) {
            const auto& e = enemies[focus];
            const Vec target = e.at(4).pos;
            const Vec radial = unit(at - target);
            const auto& eb = info.builds[focus];
            const bool melee = std::find(eb.begin(), eb.end(), SHOCKWAVE) != eb.end();
            if (melee && !learned(SHOCKWAVE)) preferred += .95;
            if (norm2(e.view->knockback) > 8. * 8. || e.view->slow_end > now()) preferred -= .75;
            if (!melee && me().hp > e.view->hp + 35 && solo) preferred += .3;
            if (solo && e.view->hp + 40 < me().hp && surf.ring < 5.) preferred += .5;
            if (solo && e.view->hp > me().hp + 35 && surf.ring > 5.) preferred -= .48;
            double site_cost = BIG;
            Vec site = at;
            const double risk_now = exposure(at, e, 0);
            const double health = clip((me().hp - e.view->hp) / 80., -.7, .7);
            const bool dry = !solo && me().hp < 55.;
            for (int h = -9; h <= 9; ++h) {
                const Vec p = target + rotate(radial, h * .32) * preferred;
                const double margin = surf.margin(p, 23);
                const bool open = map().open(p, BODY_R + .07);
                if (margin < .40 || !open) continue;
                const double d = len(p - at);
                double value = path_cost(at, p, d, 0, false) * .65 + std::max(0., 2.75 - margin) * 2.4;
                if (!clear_path(map(), at, p, BODY_R + .025)) value += 1.2;
                const bool los = clear_path(map(), p, target, .37);
                if (!los && !learned(MAGMA_ORB)) value += 2.0;
                for (int i = 0; i < info.count; ++i) if (enemies[i].live) {
                    const double weight = (i == focus ? 2.05 : 2.75) + health * .95;
                    value += weight * exposure(p, enemies[i], 10);
                    if (!solo && i != focus && len(p - enemies[i].at(8).pos) < 9.) {
                        const Vec first = unit(target - p);
                        const Vec second = unit(enemies[i].at(8).pos - p);
                        value += 1.7 * clip((1. - dot(first, second)) * .6) *
                                 clip((9. - len(p - enemies[i].at(8).pos)) / 4.);
                    }
                    if (i != focus) value += std::max(0., 6.6 - len(p - enemies[i].at(8).pos)) * 1.05;
                    if (can_brawl && i == focus && ready(SHOCKWAVE) &&
                        clear_path(map(), at, p, BODY_R + .035) && path_cost(at, p, d, 0, false) <= d + .35) {
                        value -= std::max(0., 1.25 - d * .17);
                    }
                }
                if (value < site_cost) { site_cost = value; site = p; }
            }
            if (site_cost < (solo ? BIG : (dry ? 4. : 8.0)) &&
                (!bridge_ending || surf.margin(site, 55) > 1.0)) {
                double reward = solo ? (1.60 + .6 * cfg.aggression) : 1.05 * cfg.aggression;
                if (can_brawl && ready(SHOCKWAVE) && m > 1.45 &&
                    (solo || (near < 4.9 && risk_now < .60))) reward += solo ? .93 : .55;
                selected = {site, reward, false, true};
                if (risk_now > .66 && surf.margin(anchor, 18) > surf.margin(site, 18) + 1.7 &&
                    exposure(anchor, e, 9) + .55 < exposure(site, e, 9) && len(at - anchor) < 7.) {
                    selected = {anchor, 2.75, false, false};
                }
                if (solo && len(site - at) < 1.4 && near > 2.6) {
                    const Vec side = perp(radial) * weave;
                    const Vec p = site + side * 1.5;
                    if (surf.margin(p, 22) > 1.1 && map().open(p)) selected.pos = p;
                }
            }
        }

        double rune_best = 0;
        for (const auto& r : obs->runes) {
            const double distance = len(at - r.pos);
            const int arrival = int(distance * 4.2);
            if (surf.margin(r.pos, arrival + 12) <= .12) continue;
            const double route = path_cost(at, r.pos, distance, 0, false);
            if (route > distance + 3.0 && m > 0.) continue;
            double rival = INF;
            int n_close = 0;
            for (const auto& e : enemies) if (e.live) {
                const double ed = len(e.at(0).pos - r.pos);
                rival = std::min(rival, ed);
                if (ed < 5.5) ++n_close;
            }
            double cds = 0;
            for (int s : info.builds[info.seat]) cds += clip((me().cd_end[s] - now()) / 100.);
            const double health = std::min(30., MAX_HP - me().hp);
            const double safety = surf.margin(r.pos, arrival + 10);
            double score = (10.0 + .40 * health + cds * 4.2) * cfg.rune
                         - .89 * route - 1.25 * clip(route - rival, 0., 14.)
                         - n_close * (solo ? 1. : 3.5) - 1.8 * std::max(0., 2.1 - safety);
            if (m < -.6 && safety < m * -0.5) score -= 8.;
            if (score > rune_best) {
                rune_best = score;
                selected = {r.pos, clip(2.7 + score * .15, 2.8, 6.5), true, false};
            }
        }
        if (can_catch && !selected.rune && surf.margin(at, 12) > 1.4 && len(at - catch_pos) < 2.9) {
            selected = {catch_pos, 2.65, false, false};
        }
        if (bridge_ending && surf.margin(at, 32) < .15 && !selected.rune) selected = {anchor, 5., false, false};
        if (m < -1.1 && !selected.rune) selected = {anchor, 4.5, false, false};
        if (m < -.6 && norm2(me().knockback) < 4.0 && best_anchor_cost < BIG && !selected.rune) {
            const Vec nearest = recovery_point(at, 2);
            if (map().open(nearest) && clear_path(map(), at, nearest, BODY_R) && len(nearest - at) + .7 < len(anchor - at) &&
                surf.margin(nearest, int(len(nearest - at) * 5)) > -.33) selected = {nearest, 4.7, false, false};
        }
        if (alive == 1 && focus >= 0 && surf.ring > 3.3 && me().hp < 41. &&
            enemies[focus].view->hp > me().hp + 34. && m > .9 && near > 8.0 &&
            !selected.rune && !selected.aggressive) selected.reward *= .73;
        if (ring < 1.8 && !is_round && best_anchor_cost >= BIG) selected = {recovery_point(at, 0), 5.0, false, false};
        if (fast_shrink > .02 && m < 1.2 && len(at) > ring && !selected.rune) selected.reward += .4;
        goal = selected;
        old_focus = focus;
    }

    double hit_cost(Vec at, Vec knock, Vec direction, double damage, double push, int step) const {
        const double ice = surf.friction(at, info.initial_ring, step) > .90 ? 1.22 : 1.;
        const Vec full = (knock / 0.12 * DT + direction * (push * .35)) * ice;
        const auto wall = first_wall(map(), at, full, BODY_R, 1.0);
        const double m0 = surf.margin(at, step);
        const double m1 = surf.margin(at + full * std::min(1., wall.t), step + 18);
        const double spill = std::max(0., -m1) - std::max(0., -m0) * .45;
        return std::max(.5, damage + push * .34 + clip(spill * 5.0, -9., 64.));
    }

    double capsule(Vec p, const Hazard& h) const {
        const Vec offset = p - h.pos;
        if (h.skill != LIGHTNING) return len(offset);
        const double along = dot(offset, h.direction);
        if (h.range < SKILLS[LIGHTNING].range - EPS && along > h.range + .02) return BIG;
        return len(offset - h.direction * clip(along, 0., h.range));
    }

    double terrain_penalty(double margin) const {
        if (margin < 0.) return 1.07 + std::min(2.5, -margin) * .22;
        return clip((1.35 - margin) * .12, 0., .18) * cfg.sit;
    }

    // Score both immediate impacts and where an evasive move leaves us after recoil.
    Move forecast_move(Vec input, Vec guide, int skill = -1, Vec aim = {}) const {
        Move result;
        result.input = input;
        result.skill = skill;
        result.aim = aim;
        const auto& self = me();
        Body b{self.pos, self.knockback, {}};
        Vec clear_origin;
        const int shield_for = std::max(0, self.shield_end - now());
        int rush_for = std::max(0, self.rush_end - now());
        Vec rush_dir = unit(self.velocity - self.knockback);
        int cast_until = self.cast >= 0 && self.cast != FIRE_BARRAGE ? std::max(0, self.cast_end - now()) : 0;
        if (skill >= 0) cast_until = SKILLS[skill].windup;
        const bool can_follow = !goal.rune && goal.aggressive;
        std::array<Vec, PLAN + 1> points{}, kicks{};
        std::array<bool, PLAN> rush_active{};
        points[0] = b.pos;
        kicks[0] = b.knock;
        double land = 0, zone = 0;
        for (int t = 0; t < PLAN; ++t) {
            if (skill == SHOCKWAVE && t == SKILLS[SHOCKWAVE].windup) clear_origin = b.pos;
            if (skill == RUSH && t == SKILLS[RUSH].windup && !locked(b.pos, t)) {
                rush_for = t + 6;
                rush_dir = unit(aim - self.pos);
            }
            const bool rushing = t < rush_for;
            const double slow = self.slow_end > now() + t ? self_slow : 1.0;
            Vec command = input;
            if (t >= 6) {
                const Vec point = surf.margin(b.pos, t) < -.2 ? recovery_point(b.pos, t + 3) : guide;
                const Vec to = point - b.pos;
                const Vec toward = unit(to);
                const double reserve = (goal.rune ? .0 : .35);
                const Vec next = toward * clip((len(to) - reserve) * .85);
                const double blend = t > 11 ? .80 : .43;
                command = input * (1.-blend) + next * blend;
            }
            b.pull = active_pull(b.pos, b.pull, t);
            if (norm2(b.pull) > EPS) zone += .32;
            const double f = surf.friction(b.pos, info.initial_ring, t);
            const Vec walk = command * (RUN_V * speed_fraction(b.knock, t < cast_until, slow));
            rush_active[t] = rushing;
            if (rushing) {
                const Vec run = rush_dir * SKILLS[RUSH].speed;
                const Vec velocity = run + b.knock + b.pull;
                const auto wall = first_wall(map(), b.pos, velocity, BODY_R, DT);
                double time = std::min(DT, wall.t);
                Vec enemy_normal;
                bool body = false;
                for (const auto& enemy : enemies) if (enemy.live) {
                    const Vec ev = (enemy.at(t + 1).pos - enemy.at(t).pos) / DT;
                    const double r = (enemy.view->shield_end > now() + t ? BODY_R + SKILLS[SHIELD].radius
                                                                      : 2 * BODY_R) + SKILLS[RUSH].radius;
                    const double hit = physics::contact(b.pos - enemy.at(t).pos, velocity - ev, r, time);
                    if (hit < time) { time = hit; body = true; enemy_normal = unit(b.pos - enemy.at(t).pos); }
                }
                if (time < DT) {
                    advance_body(map(), b, run, time);
                    rush_for = t;
                    if (body && norm2(enemy_normal) > EPS) {
                        for (const auto& e : enemies) if (e.live && e.view->shield_end > now() + t &&
                                norm2(e.at(t).pos - b.pos) < 2.1) {
                            b.knock += enemy_normal * 6.;
                            break;
                        }
                    } else if (!body) {
                        b.knock = physics::along_wall(b.knock, wall.normal);
                        b.pull = physics::along_wall(b.pull, wall.normal);
                    }
                    advance_body(map(), b, walk, DT - time);
                } else advance_body(map(), b, run);
            } else advance_body(map(), b, walk);
            b.knock = b.knock * f;
            points[t + 1] = b.pos;
            kicks[t + 1] = b.knock;
            const double margin = surf.margin(b.pos, t + 1);
            const double weight = t < 7 ? 1. : .56;
            land += weight * terrain_penalty(margin);
        }
        result.early = points[4];
        result.mid = points[9];
        result.end = points[PLAN];
        const double m_end = surf.margin(result.end, PLAN);
        land += 3.9 * std::max(0., -m_end) + 1.65 * std::max(0., 1.1 - m_end);
        if (m_end < 0. && norm2(kicks[PLAN]) > .50) {
            const Vec drift = kicks[PLAN] * .32;
            const auto stopped = first_wall(map(), result.end, drift, BODY_R, 1);
            const double future = surf.margin(result.end + drift * std::min(1.0, stopped.t), PLAN + 8);
            land += 4.5 * std::max(0., m_end - future);
        }
        result.terrain = land;
        double impact = 0, urgent = 0, interrupt = 0;
        for (const auto& trace : traces) {
            if (!trace.hostile) continue;
            const auto& a = trace.shot;
            const double r = a.radius + BODY_R;
            double worst = 0, soon = 0;
            for (int t = 0; t <= std::min(PLAN - 1, trace.until); ++t) {
                const Vec a0 = trace.pos[t] - points[t];
                const Vec relative = trace.pos[t + 1] - points[t + 1] - a0;
                const double j = norm2(relative) > EPS ? clip(-dot(a0, relative) / norm2(relative)) : 0.;
                const double d = len(a0 + relative * j);
                const bool shielded = t < shield_for;
                const double uncertainty = (trace.uncertain ? .68 : .12) + .037 * t;
                if (d > r + uncertainty + .25) continue;
                double chance = clip((r + uncertainty + .12 - d) / (.20 + uncertainty));
                if (t >= trace.clash_tick) chance *= trace.clash_survival;
                if (skill == SHOCKWAVE && t >= SKILLS[SHOCKWAVE].windup) {
                    const Vec pt = trace.pos[SKILLS[SHOCKWAVE].windup];
                    if (norm2(pt - clear_origin) < std::pow(SKILLS[SHOCKWAVE].radius + a.radius, 2)) {
                        chance *= a.power <= 2 ? .08 : .52;
                    }
                }
                if (chance < .025) continue;
                const Vec dir = unit(trace.pos[t + 1] - trace.pos[t]);
                double cost = hit_cost(points[t], kicks[t], dir, a.damage, rush_active[t] ? 0. : a.knockback, t);
                if (a.skill == FROSTBOLT && self.slow_end < now() + 16) cost += 10.;
                if (a.skill == SWAP) {
                    const Vec dest = enemies[a.owner].at(t).pos;
                    cost += 14. * std::max(0., -surf.margin(dest, t));
                }
                if (a.skill == HOOK) cost += 7.;
                if (shielded) {
                    const Vec body = points[t] + (points[t + 1] - points[t]) * j;
                    const Vec normal = unit(trace.pos[t] + (trace.pos[t + 1] - trace.pos[t]) * j - body);
                    const Vec reflected = dir - normal * (2 * std::min(0., dot(dir, normal)));
                    const Vec enemy = enemies[a.owner].at(t + 3).pos - body;
                    const double back = dot(unit(enemy), reflected);
                    cost = (back > .83 && !a.reflected && len(enemy) < a.remaining + .5) ? -2.3 : 0.;
                }
                if (t < 4 && !shielded && chance > .45) soon = std::max(soon, cost * chance);
                if (t < cast_until && !shielded && a.knockback > 0.)
                    interrupt = std::max(interrupt, chance * clip(cost / 22.));
                const double delta = cost * chance * (trace.uncertain ? .74 : 1.) / (1 + .085 * t);
                if (delta < 0) {
                    worst = std::min(worst, delta);
                } else worst = std::max(worst, delta);
                if (chance > .94 && !shielded) break;
            }
            impact += worst;
            urgent += soon;
        }
        for (const auto& h : hazards) {
            if (h.time >= PLAN) continue;
            const int t = std::max(0, int(h.time));
            const double phase = clip(h.time - t);
            const Vec point = points[t] + (points[t + 1] - points[t]) * phase;
            const double d = capsule(point, h);
            const double r = h.radius + BODY_R;
            const double drift = .12 + .028 * t;
            if (d >= r + drift) continue;
            const bool shielded = t < shield_for &&
                                  (h.skill == LIGHTNING || h.skill == FIRE_MINE || h.skill == METEOR) &&
                                  h.owner != info.seat;
            const double scale = shielded ? .5 : 1.0;
            const Vec dir = h.skill == LIGHTNING ? h.direction : unit(point - h.pos);
            const double cost = hit_cost(point, kicks[t], dir, h.damage * scale, h.push * scale, t)
                              * h.probability * clip((r + drift - d) / (.17 + drift)) / (1 + .073 * t);
            impact += cost;
            if (t < 4) urgent += cost;
        }
        double phantom = 0.;
        for (const auto& cue : cues) {
            const int start = std::max(0, int(std::floor(cue.time)) - 2);
            const int end = std::min(PLAN - 1, int(cue.time) + 3);
            double score = 0.;
            for (int t = start; t <= end; ++t) {
                if (t < shield_for || t + 1 < cue.release) continue;
                const Vec offset = points[t] - cue.target * (cue.speed * DT * (t - cue.release)) - cue.origin;
                const Vec dv = points[t + 1] - points[t] - cue.target * (cue.speed * DT);
                const double proj = dot(offset, cue.target);
                const double relative = norm2(dv) > EPS ? clip(-dot(offset, dv) / norm2(dv)) : .0;
                const double longitudinal = cue.beam ? .59 * (t - cue.time) :
                                                      proj + dot(dv, cue.target) * relative;
                const double lateral = std::abs(cross(offset + dv * relative, cue.target));
                if (cue.beam && dot(points[t] - cue.origin, cue.target) <= .08) continue;
                if (std::abs(longitudinal) > 2.2 || lateral >= cue.width + .84) continue;
                const double precise = clip((cue.width + .84 - lateral) / 1.36);
                const double timing = clip((2.2 - std::abs(longitudinal)) / 1.42);
                score = std::max(score, cue.weight * 10.2 * precise * timing / (1. + .045 * t));
            }
            phantom = std::max(phantom, score);
        }
        result.impact = impact;
        result.urgent = urgent;
        result.phantom = phantom;
        result.interrupt = interrupt;
        const auto travel_cost = [&](Vec p) {
            const double d = len(p - guide);
            return goal.rune ? std::max(0., d - .86) : d;
        };
        const double progress = (travel_cost(result.early) * .35 + travel_cost(result.mid) * .41 +
                                 travel_cost(result.end) * .24) * goal.reward;
        double spacing = 0.;
        for (const auto& e : enemies) if (e.live) {
            const double distance = len(e.at(7).pos - result.mid);
            const double minimum = can_follow && e.view->seat == focus ? preferred * .76 : 4.6;
            spacing += clip(minimum - distance, 0., 4.0) * (alive_count > 1 ? .48 : .75);
            if (distance < 10.) {
                const Vec ray = unit(e.at(3).pos - self.pos);
                const double weave_drive = dot(input, perp(ray)) * weave;
                const double cast_soon = e.cast_since >= 0 && now() - e.cast_since < 8 ? 1.35 : .42;
                const bool los = clear_path(map(), self.pos, e.at(3).pos, .34);
                spacing -= weave_drive * cast_soon * (los ? 1. : .35) * clip((12. - distance) / 8.);
            }
            const double risk = exposure(result.mid, e, 9);
            const double posture = alive_count > 1 ? 1.85 : 1.42;
            spacing += (posture + (self.slow_end > now() ? .65 : 0.)) * risk * cfg.sit * cfg.brace;
        }
        const double stick = len(input - previous_input) * (goal.rune ? .19 : .28);
        double stopped_rush = 0.;
        if (skill == RUSH && rush_for <= SKILLS[RUSH].windup && !can_follow) stopped_rush += 4.;
        result.cost = land * cfg.sit + (impact + phantom) * cfg.avoid + zone + progress + stick + spacing + stopped_rush;
        return result;
    }

    Move best_move(Vec guide, int skill = -1, Vec aim = {}, bool refine = false) const {
        Move best;
        const auto try_move = [&](Vec v) {
            Move estimate = forecast_move(v, guide, skill, aim);
            if (estimate.cost < best.cost) best = estimate;
        };
        try_move({});
        try_move(previous_input);
        const Vec direct = goal.rune && len(guide - me().pos) < 1.0 ? Vec{} : unit(guide - me().pos);
        try_move(direct);
        try_move(direct * .50);
        if (refine) {
            try_move(rotate(previous_input, .26));
            try_move(rotate(previous_input, -.26));
        }
        const int stride = refine ? 3 : map().walls.size() > 32 && alive_count > 2 ? 2 : 1;
        for (int i = 0; i < 24; i += stride) try_move(dirs[i]);
        if (stride == 2) {
            const Vec best_direction = best.input;
            try_move(rotate(best_direction, PI / 12.));
            try_move(rotate(best_direction, -PI / 12.));
        }
        return best;
    }

    Vec launch_point(const Move& walking, int skill) const {
        if (skill == FIRE_BARRAGE || SKILLS[skill].windup == 0) return me().pos;
        const int delay = SKILLS[skill].windup;
        Body b{me().pos, me().knockback, {}};
        for (int t = 0; t < delay; ++t) {
            const double f = surf.friction(b.pos, info.initial_ring, t);
            const double s = me().slow_end > now() + t ? self_slow : 1.;
            const double speed = RUN_V * speed_fraction(b.knock, true, s);
            b.pull = active_pull(b.pos, b.pull, t);
            advance_body(map(), b, walking.input * speed);
            b.knock = b.knock * f;
        }
        return b.pos;
    }

    double shield_factor(int skill, const Enemy& e, int hit, double distance) const {
        if (!e.has_shield) return 1.0;
        const bool active = e.view->shield_end > now() + hit;
        if (active) {
            if (skill == SHOCKWAVE || skill == LIGHTNING || skill == METEOR || skill == FIRE_MINE) return .52;
            if (skill == GRAVITY) return 1.;
            if (skill == RUSH) return .46;
            return -.16;
        }
        if (e.shield_ready > now() + hit || skill == LIGHTNING || skill == GRAVITY ||
            skill == SHOCKWAVE || skill == FIRE_MINE || skill == METEOR) return 1.;
        if (skill == FIREBALL || skill == FROSTBOLT) return .93 - .21 * clip((distance - 3.2) / 7.);
        return .89 - .42 * clip((distance - 3.) / 8.);
    }

    double hit_value(int skill, const Enemy& enemy, int hit, Vec from, Vec direction, int branch = 0) const {
        const auto& b = SKILLS[skill];
        const auto& p = *enemy.view;
        const Body& e = enemy.at(hit, branch);
        const double m = surf.margin(e.pos, hit);
        const double d = len(e.pos - from);
        double damage = b.damage, push = b.knockback;
        if (p.armor_end > now() + hit) { damage *= .50; push *= .50; }
        if (p.rush_end > now() + hit) push = 0.;
        if (skill == HOOK) direction = unit(me().pos - e.pos);
        Vec displacement = direction * (.36 * push) + e.knock * .2;
        Vec hit_pos = e.pos;
        if (skill == SWAP) {
            const double return_margin = surf.margin(e.pos, hit);
            if (return_margin < -.75) return -25.;
            hit_pos = me().pos + (me().velocity * std::min(.38, hit * DT));
            displacement = e.knock * .25;
        }
        const auto wall = first_wall(map(), hit_pos, displacement, BODY_R, 1.);
        const Vec end = hit_pos + displacement * std::min(1., wall.t);
        const double m_end = surf.margin(end, hit + 16);
        const double out = std::max(0., -m_end) - std::max(0., -m) * .68;
        const double outbound = clip((1.8 - m) / 3.);
        const bool has_escape = enemy.repertoire[TELEPORT] || enemy.repertoire[WIND_STEP] ||
                                enemy.repertoire[RUSH];
        double value = damage + .18 * push + clip(out * (has_escape ? 4.1 : 5.1), -20., 55.);
        if (outbound > .12 && push > 20. && m_end < -.8) value += outbound * (has_escape ? 3.5 : 6.5);
        for (const auto& f : obs->fields) {
            if (f.owner != info.seat || f.end_at < now() + hit || norm2(f.pos - e.pos) > 15.6) continue;
            if (skill == FROSTBOLT) value += 10.;
            const double after = len(f.pos - end);
            if (after < 1.7 && f.end_at < now() + hit + 15.) value += damage * 1.1;
            else if (after > 4.4 && f.end_at > now() + hit + 12. && out < 1.8) value -= 6.;
        }
        if (skill == FROSTBOLT) {
            const double gain = p.slow_end > now() + hit + 19 ? 2.5 : 10.;
            value += gain + (ready(MAGMA_ORB) || ready(FIREBALL) || ready(GRAVITY) || ready(ARCANE_LANCE) ? 4. : 0.);
        }
        if (skill == HOOK) value += 9. + (p.shield_end > now() + hit - 2 ? 0. : 3.);
        if (skill == SWAP) value += clip(-surf.margin(hit_pos, hit) * 4, -16., 50.) +
                                   clip(-surf.margin(me().pos) * 9, -15., 42.);
        if (p.hp < damage + 1) value += 13.;
        else if (p.hp < damage + std::max(0., out) * 4) value += 11.;
        if (skill != MAGMA_ORB && skill != LIGHTNING && p.cast >= 0 && hit < 4 && push > 0.) value += 2.;
        return value * shield_factor(skill, enemy, hit, d);
    }

    int intercept_step(const Enemy& e, int branch, Vec origin, int windup, double speed, double range) const {
        int time = windup;
        const int end = std::min(LOOK, windup + int(std::ceil(range / (speed * DT))));
        for (; time < end; ++time) {
            const double travel = (time - windup + .45) * speed * DT;
            if (norm2(e.at(time, branch).pos - origin) <= travel * travel) break;
        }
        return time;
    }

    struct RayResult {
        double score = 0., chance = 0., clear = 0.;
    };

    RayResult ballistic(int skill, Vec origin, Vec direction, const Enemy& enemy) const {
        const auto& b = SKILLS[skill];
        const int start = b.windup;
        const double body = b.radius + BODY_R;
        const int until = std::min(LOOK - 1, start + int(std::ceil(b.range / (b.speed * DT))));
        std::array<double, BRANCHES> contact{};
        std::array<int, BRANCHES> when{};
        std::array<Vec, BRANCHES> strike{};
        when.fill(start);
        ProjectileView a;
        a.skill = skill;
        a.radius = b.radius;
        Vec p = origin, v = direction * b.speed;
        double remaining = b.range;
        bool live = true;
        double clash = 0.;
        double survival = 1.;
        std::array<double, BRANCHES> survival_at{};
        for (int t = start; t <= until && live; ++t) {
            if (skill == ARCANE_LANCE) {
                const Enemy* closest = &enemy;
                double distance = norm2(enemy.at(t).pos - p);
                for (const auto& e : enemies) if (e.live && &e != &enemy && norm2(e.at(t).pos - p) < distance) {
                    closest = &e;
                    distance = norm2(e.at(t).pos - p);
                }
                v = unit(closest->at(t).pos - p) * b.speed;
            }
            const Vec next = projectile_step(a, p, v, remaining, DT, live);
            const Vec step = next - p;
            const Vec actual = norm2(step) > EPS ? unit(step) : direction;
            const bool nonoverlap = skill == SWAP;
            double power = 0.;
            for (const auto& track : traces) {
                if (!track.hostile || track.shot.skill == SWAP || nonoverlap || t > track.until) continue;
                const Vec q0 = track.pos[t] - p;
                const Vec dv = track.pos[t + 1] - track.pos[t] - step;
                const double hit = physics::contact(q0, dv, b.radius + track.shot.radius, 1.);
                if (!std::isfinite(hit)) continue;
                const double deflection = .55 + .45 * (track.shot.skill == MAGMA_ORB);
                clash = std::max(clash, deflection * clip(1. - t / 18.));
                power = std::max(power, double(track.shot.power));
            }
            if (power > 0.) survival *= std::max(.13, 1. - power / b.power) * .75 + .25;
            for (int h = 0; h < BRANCHES; ++h) {
                if (contact[h] > .995) continue;
                const Vec off = enemy.at(t, h).pos - p;
                const Vec rel = enemy.at(t + 1, h).pos - enemy.at(t, h).pos - step;
                const double alpha = norm2(rel) > EPS ? clip(-dot(off, rel) / norm2(rel)) : 0.;
                const double d = len(off + rel * alpha);
                const double fuzz = .16 + .021 * t + .18 * enemy.predict_error;
                const double hit = clip((body + fuzz - d) / (2 * fuzz));
                if (hit > contact[h]) {
                    contact[h] = hit;
                    when[h] = t;
                    strike[h] = actual;
                    survival_at[h] = survival;
                }
                if (!live && skill == FROSTBOLT) {
                    const Vec radial = enemy.at(t + 1, h).pos - next;
                    const double aoe = clip((2.2 + BODY_R + fuzz - len(radial)) / (2 * fuzz));
                    if (aoe > contact[h]) {
                        contact[h] = aoe;
                        when[h] = t + 1;
                        strike[h] = unit(radial);
                        survival_at[h] = survival;
                    }
                }
            }
            p = next;
        }
        RayResult result;
        for (int h = 0; h < BRANCHES; ++h) if (contact[h] > .015) {
            const double prob = contact[h] * enemy.mass[h] * survival_at[h];
            result.chance += prob;
            result.score += prob * hit_value(skill, enemy, when[h], origin, strike[h], h);
        }
        result.clear = clash;
        return result;
    }

    bool better(Attack& best, Attack candidate) const {
        if (candidate.score <= best.score) return false;
        best = candidate;
        return true;
    }

    double threshold(int skill) const {
        constexpr std::array<double, SKILL_COUNT> cut{{
            3.6, 4.8, 5.5, 0., 9.2, 9.8, 6.2, 8.2, 9.5,
            8.7, 9.0, 0., 0., 7.2, 6.4, 4.4, 0., 6.2
        }};
        const double since = clip((now() - me().cd_end[skill]) / 180.);
        return cut[skill] * cfg.tempo * (1. - .31 * since);
    }

    template<class Add>
    void bank_fireball(Vec origin, Vec target, Add add) const {
        const double radius = SKILLS[FIREBALL].radius;
        std::array<std::pair<double, Vec>, 4> good{};
        for (auto& p : good) p.first = BIG;
        for (const auto& wall : map().walls) {
            const double r = wall.radius + radius;
            const Vec from = origin - wall.pos, to = target - wall.pos;
            const double ds = len(from), dt = len(to);
            if (ds <= r + .02 || dt <= r + .02 || ds + dt - 2. * r > 16.95) continue;
            const Vec home = from / ds;
            const double bisector = std::atan2(cross(home, to), dot(home, to));
            const double visible_home = std::acos(clip(r / ds, -1., 1.));
            const double visible_to = std::acos(clip(r / dt, -1., 1.));
            double left = std::max(-visible_home, bisector - visible_to);
            double right = std::min(visible_home, bisector + visible_to);
            if (right - left < .014) continue;
            for (int pass = 0; pass < 11; ++pass) {
                const double angle = (left + right) * .5;
                const Vec n = rotate(home, angle), hit = wall.pos + n * r;
                const double derivative = dot(unit(hit - origin) + unit(hit - target), perp(n));
                if (derivative > 0.) right = angle;
                else left = angle;
            }
            const Vec n = rotate(home, (left + right) * .5);
            const Vec position = wall.pos + n * r;
            const Vec direction = unit(position - origin);
            const double route = len(position - origin) + len(position - target);
            const Vec reflect = direction - n * (2 * dot(direction, n));
            if (route > 17.1 || dot(n, direction) > -.04 || dot(reflect, unit(target - position)) < .989) continue;
            const auto impact = first_wall(map(), origin, direction, radius, len(position - origin) + .02);
            if (std::abs(impact.t - len(position - origin)) > .065) continue;
            if (!clear_path(map(), position + n * .0002, target, radius)) continue;
            std::pair<double, Vec> candidate{route, direction};
            for (auto& item : good) if (candidate.first < item.first) std::swap(candidate, item);
        }
        for (const auto& p : good) if (p.first < BIG) add(p.second);
    }

    Attack aim_projectile(int skill, const Move& move, const Enemy& e) const {
        const auto& b = SKILLS[skill];
        const Vec origin = launch_point(move, skill);
        const double distance = len(e.at(0).pos - origin);
        const double allowance = skill == FROSTBOLT ? 4. : skill == ARCANE_LANCE ? -.3 : 1.8;
        if (distance > b.range + allowance) return {};
        if (skill == SWAP && surf.margin(me().pos) >= -.2 && surf.margin(e.at(1).pos) > .2) return {};
        if (skill == ARCANE_LANCE && distance > 8.0 && e.view->slow_end <= now() + 7) return {};
        Attack best;
        std::array<Vec, 57> directions{};
        int count = 0;
        const auto add = [&](Vec d) {
            d = unit(d);
            if (norm2(d) < EPS || count >= int(directions.size())) return;
            for (int i = 0; i < count; ++i) if (dot(directions[i], d) > .99996) return;
            directions[count++] = d;
        };
        for (int h = 0; h < BRANCHES; ++h) {
            const int t = intercept_step(e, h, origin, b.windup, b.speed, b.range);
            const Vec to = e.at(t, h).pos - origin;
            add(to);
            if (skill != ARCANE_LANCE && h < 4) {
                const Vec side = perp(unit(to)) * (BODY_R + b.radius) * .55;
                add(to + side);
                add(to - side);
                if (h == 0) { add(to + side * 2.1); add(to - side * 2.1); }
            }
        }
        if (skill == FROSTBOLT) {
            for (const auto& w : map().walls) {
                if (norm2(w.pos - e.at(9).pos) > std::pow(w.radius + 4., 2)) continue;
                const double distance_to_wall = len(w.pos - origin);
                if (distance_to_wall < 1.4 || distance_to_wall > b.range + w.radius) continue;
                const Vec side = perp(unit(w.pos - origin)) * (w.radius + b.radius) * .72;
                add(w.pos - origin);
                add(w.pos - origin + side);
                add(w.pos - origin - side);
            }
        }
        if (skill == FIREBALL && !clear_path(map(), origin, e.at(8).pos, b.radius)) {
            const Vec to = unit(e.at(8).pos - origin);
            for (int i = -6; i <= 6; ++i) if (i) add(rotate(to, i * .128));
            if (distance < 13.9 && map().walls.size() <= 48) {
                const int t = std::min(LOOK, 6 + int(distance / (23.0 * DT)));
                bank_fireball(origin, e.at(t).pos, add);
                bank_fireball(origin, e.at(t + 2, 7).pos, add);
            }
        }
        if (skill == MAGMA_ORB || skill == FIREBALL) {
            for (const auto& tr : traces) if (tr.hostile && tr.until > b.windup + 1) {
                const int t = std::min(tr.until, b.windup + 4);
                if (norm2(tr.pos[t] - origin) < 35. && move.impact > 4.) add(tr.pos[t] - origin);
            }
        }
        for (int i = 0; i < count; ++i) {
            const Vec g = directions[i];
            RayResult value = ballistic(skill, origin, g, e);
            value.score += value.clear * clip(move.impact * .23, 0., 12.);
            if (skill == BOOMERANG && distance < 7.0) {
                const double return_lane = std::abs(cross(move.mid - origin, g));
                value.score += value.chance * (1.75 + 3.2 * clip((1.9 - return_lane) / 1.6));
            }
            if (skill == ARCANE_LANCE) value.score += 2.5 * value.chance;
            if (skill == FIREBALL && distance < 4.0) value.score += .9 * value.chance;
            better(best, {skill, e.view->seat, me().pos + g * 15., value.score - threshold(skill), value.chance});
            if (skill == ARCANE_LANCE) break;
        }
        return best;
    }

    Attack aim_shockwave(const Move& move) const {
        const int skill = SHOCKWAVE;
        const auto& b = SKILLS[skill];
        const Vec origin = launch_point(move, skill);
        double value = 0, chance = 0;
        int target = -1;
        for (const auto& e : enemies) if (e.live) for (int h = 0; h < BRANCHES; ++h) {
            const Vec offset = e.at(b.windup, h).pos - origin;
            const double weight = e.mass[h] * clip((b.radius + BODY_R + .22 - len(offset)) / .48);
            if (weight <= 0) continue;
            target = e.view->seat;
            value += weight * hit_value(skill, e, b.windup, origin, unit(offset), h);
            chance += weight;
        }
        for (const auto& tr : traces) if (tr.hostile && tr.until >= b.windup &&
            len(origin - tr.pos[b.windup]) < b.radius + tr.shot.radius) {
            value += clip(move.impact * .60, 0., 23.) * (tr.shot.power <= 2 ? 1. : .60);
        }
        const double certainty = target >= 0 ? clip(.48 + .90 * chance, .55, 1.) : 1.;
        return {skill, target, me().pos, value * certainty - threshold(skill), clip(chance)};
    }

    Attack aim_rush(const Move& move, const Enemy& e) const {
        const int skill = RUSH;
        const auto& b = SKILLS[skill];
        const Vec pos = launch_point(move, skill);
        if (locked(me().pos, 0) || len(e.at(5).pos - pos) > 7.05) return {};
        Attack best;
        for (int i = 0; i < BRANCHES; ++i) {
            const Vec dir = unit(e.at(5, i).pos - pos);
            double chance = 0., score = 0.;
            const double range = std::min(b.range, first_wall(map(), pos, dir, BODY_R, b.range).t);
            if (range < .45) continue;
            for (int h = 0; h < BRANCHES; ++h) {
                for (int t = b.windup; t < b.windup + 6; ++t) {
                    const double travel = (t - b.windup + .5) * b.speed * DT;
                    if (travel > range + .25) break;
                    const Vec point = pos + dir * travel;
                    const double dist = len(e.at(t, h).pos - point);
                    const double probability = clip((1.44 - dist) / .63);
                    if (probability <= .20) continue;
                    const double m = surf.margin(point, t);
                    const double hazard = m < 0. ? (10. - m * 9.) : 2.5 * clip((1.6 - m) / 1.6);
                    chance += e.mass[h] * probability;
                    score += e.mass[h] * probability * (hit_value(skill, e, t, pos, dir, h) - hazard);
                    break;
                }
            }
            const double m_end = surf.margin(pos + dir * range, b.windup + 6);
            score -= (1. - chance) * (std::max(0., -m_end) * 7.2 + 3.4);
            if (m_end < 1.05 && chance < .83) score -= 4.3 * (1. - chance);
            if (alive_count > 1 && me().hp < 65. && surf.ring < 9.) score -= 2.3;
            better(best, {skill, e.view->seat, me().pos + dir * b.range, score - threshold(skill), chance});
        }
        return best;
    }

    Action issue(const Move& move, int skill = -1, Vec target = {}) {
        previous_input = move.input;
        last_tick = now();
        return {move.input, skill, target};
    }

    Action decide(const Obs& frame) {
        obs = &frame;
        if (!me().alive) return {};
        const double delta = last_tick >= 0 ? (old_ring - frame.radius) / std::max(1, frame.tick - last_tick) : 0.;
        surf = {&map(), now(), frame.radius, now() >= 155 ? clip(delta, .005, .067) : .0};
        old_ring = frame.radius;
        if (now() >= weave_until) {
            const auto roll = physics::next_random(move_rng);
            weave = (roll & 7) == 0 ? weave : -weave;
            weave_until = now() + std::max(4, int(cfg.turn * (5 + (roll >> 12) % 11)));
        }
        track_self();
        predict_enemies();
        alive_count = num_enemies();
        read_hazards();
        choose_goal();
        Vec guide = waypoint(me().pos, goal.pos, surf.margin(me().pos) < 0.);
        if (!goal.rune && surf.margin(me().pos) > .85 && norm2(last_guide - guide) < .65 * .65 &&
            map().open(last_guide, BODY_R + .035)) guide = guide * .8 + last_guide * .2;
        last_guide = guide;
        Move move = best_move(guide);
        if (goal.rune && len(guide - goal.pos) < .12 && norm2(me().pos - goal.pos) < .88 * .88 &&
                surf.margin(me().pos) > .1) {
            const auto rest = forecast_move({}, guide);
            if (rest.cost <= move.cost + .25) move = rest;
        }

        double defensive_gain = 0.;
        Move defense;
        const bool casting = can_cast();
        if (casting && !locked(me().pos, 0) &&
            (move.terrain > 7.5 || move.impact > 12. || (goal.rune && len(goal.pos - me().pos) > 2.0))) {
            if (ready(RUSH)) {
                constexpr int skill = RUSH;
                const auto& s = SKILLS[skill];
                const auto test = [&](Vec aim) {
                    for (Vec input : {move.input, unit(guide - aim), unit(guide - me().pos)}) {
                        const auto estimate = forecast_move(input, guide, skill, aim);
                        double cost = 7.2;
                        if (move.terrain > 19.) cost -= 3.7;
                        cost -= 1.6;
                        if (goal.rune && move.terrain < 7.5 && move.impact < 6.) cost += 2.6;
                        const double value = move.cost - estimate.cost - cost;
                        if (value > defensive_gain) { defense = estimate; defensive_gain = value; }
                    }
                };
                for (int i = 0; i < 24; i += 2) test(me().pos + dirs[i] * s.range);
            }
        }

        if (!casting || defensive_gain > 19.) {
            if (defensive_gain > 0.) return issue(defense, defense.skill, defense.aim);
            return issue(move);
        }

        std::array<Attack, 3> attacks;
        const auto nominate = [&](Attack a) {
            if (a.score <= 0. || a.skill < 0) return;
            for (auto& slot : attacks) if (a.score > slot.score) std::swap(a, slot);
        };
        for (int skill : info.builds[info.seat]) {
            if (!ready(skill)) continue;
            if (skill == SHOCKWAVE) {
                nominate(aim_shockwave(move));
                continue;
            }
            for (const auto& e : enemies) {
                if (!e.live) continue;
                const double d2 = norm2(e.at(0).pos - me().pos);
                if (d2 > std::pow(SKILLS[skill].range + 4.4, 2)) continue;
                Attack attack;
                switch (skill) {
                case RUSH: attack = aim_rush(move, e); break;
                default: attack = aim_projectile(skill, move, e); break;
                }
                if (skill == FROSTBOLT && (ready(MAGMA_ORB) || ready(GRAVITY) || ready(ARCANE_LANCE)) &&
                    e.view->slow_end < now() + 10 && attack.chance > .37) attack.score += 3.1;
                if (alive_count > 1 && e.view->hp < 35. && attack.chance > .28) attack.score += 1.2;
                if (can_brawl && ready(SHOCKWAVE) && skill != RUSH && e.view->seat == focus &&
                    norm2(e.at(4).pos - move.early) < 4.05 * 4.05 && attack.chance < .68) attack.score -= 2.8;
                if (goal.rune && skill != RUSH && len(goal.pos - me().pos) < 2.75 && norm2(e.at(3).pos - goal.pos) > 12.) {
                    attack.score -= 3.3;
                }
                nominate(attack);
            }
        }
        const double health_factor = me().hp < 35. ? 1.18 : .85;
        Attack selected;
        Move selected_move;
        double utility = std::max(0., defensive_gain);
        for (const auto& candidate : attacks) {
            if (candidate.score <= utility) break;
            Move while_casting = best_move(guide, candidate.skill, candidate.target, true);
            Attack action = candidate;
            if (candidate.seat >= 0 && norm2(while_casting.input - move.input) > .22 &&
                while_casting.terrain < move.terrain + 6.0 && SKILLS[candidate.skill].windup >= 2) {
                const auto& e = enemies[candidate.seat];
                Attack adjusted;
                if (candidate.skill == RUSH) adjusted = aim_rush(while_casting, e);
                else if (SKILLS[candidate.skill].power > 0 && candidate.skill != FIRE_BARRAGE)
                    adjusted = aim_projectile(candidate.skill, while_casting, e);
                if (adjusted.skill == candidate.skill) {
                    action.target = adjusted.target;
                    action.score = .22 * action.score + .78 * adjusted.score;
                    if (candidate.skill == RUSH) {
                        while_casting = forecast_move(while_casting.input, guide, RUSH, action.target);
                    }
                }
            }
            const double risk = std::max(0., while_casting.cost - move.cost);
            const double net = action.score * (1. - .55 * while_casting.interrupt) - health_factor * risk;
            if (net > utility && (while_casting.urgent < move.urgent + 14. || action.score > 25.)) {
                selected = action;
                selected_move = while_casting;
                utility = net;
            }
        }
        if (selected.skill >= 0) return issue(selected_move, selected.skill, selected.target);
        if (defensive_gain > 0.) return issue(defense, defense.skill, defense.aim);
        return issue(move);
    }
};
} // namespace arena_bot

WARLOCK_MAIN(arena_bot::Bot)

