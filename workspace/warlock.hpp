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
    {"rush",         3, 140, 2, 16.0,  4.8, 0.3, 10, 36.0, 0},
    {"lightning",    3, 108, 3,  0.0, 16.0,.375, 28,  8.0, 0},
    {"magma_orb",    3, 120, 5, 17.5, 18.0, .62, 14, 44.0, 4},
    {"meteor",       4, 152, 3,  0.0, 17.0, 2.65, 40, 46.0, 0},
    {"gravity",      4, 110, 7,  0.0, 15.0, 3.8,  8, 28.0, 0},
    {"swap",         3, 144, 3, 35.0, 18.0, .32,  4,  0.0, 2},
    {"shield",       5,  90, 0,  0.0,  0.0, .65,  0,  0.0, 0},
    {"teleport",     5, 130, 1,  0.0,  7.2, 0.0,  0,  0.0, 0},
    {"fire_barrage", 3, 108, 1, 22.0,  9.5, .24,  6, 13.0, 1},
    {"hook",         3, 110, 3, 28.0, 16.0, .34, 12, 26.0, 2},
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
// The authority never consults Bot time, iteration order of a hash table, or renderer state.
struct Event {
    const char* type;
    int tick;
    double phase;
    int actor, target, skill, id, other;
    Vec pos, direction;
    double value;
    std::string detail;
};
struct Result {
    int rank = 0, spell_kills = 0, lava_kills = 0, death_tick = -1;
    double death_phase = 0, healed = 0, dealt = 0, lava_damage = 0;
};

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

class Arena {
    struct Player : PlayerView {
        Vec input, pull, rush_dir, cast_origin;
        int next_fire = 0, cast_id = 0, barrage_left = 0;
        int pull_ticks = 0, immune_end = 0, lava_ticks = 0;
        int last_displacer = -1, lava_owner = -1;
        double last_displacement = -INF, slow_until = 0, frost_slow_until = 0, hook_slow_until = 0, silence_until = 0;
        double rush_speed = 0, rush_target_speed = 0;
        bool in_lava = false;
        double friction = .88;
        unsigned serial = 0;
        std::uint64_t rng = 0;
    };
    struct Shot : ProjectileView {
        bool live = true;
        bool returning = false;
        int barrage = 0;
        int hold_ticks = 0;
        bool fixed_return = false;
        Vec return_vel{};
    };
    struct Mine : MineView { bool live = true; };
    struct Field : FieldView {
        bool live = true;
        std::array<double, MAX_PLAYERS> absorbed{};
    };
    static constexpr double GRAVITY_DOT_PER_TICK = 0.4; // 8 HP/s at 20 Hz
    static constexpr double GRAVITY_CORE_RADIUS = 1.2;  // contracted phase-2 core sphere burst
    struct Rune : RuneView { bool live = true; };
    struct Hit {
        int actor, target, skill, id;
        double damage;
        Vec impulse;
        bool self_meteor = false;
    };
    struct SwapHit { int actor, target, id; double damage; };
    struct Burst {
        int actor, skill, id;
        Vec pos, direction;
        double radius, range, damage, push;
    };
    enum Kind { PLAYER_WALL, SHOT_WALL, RANGE, SHOT_SHIELD, SHOT_PAIR, SHOT_BODY, SHOT_OWNER, RUSH_BODY, MINE_TOUCH, MINE_BLAST, FIELD_BLAST, SLOW_END };
    struct Contact { Kind kind; int a, b; Vec normal{}; };
    struct Sweep {
        double when = INF;
        std::vector<Contact> pairs;
        void add(double time, Contact c) {
            if (!std::isfinite(time)) return;
            if (time < when - EPS) { when = time; pairs.clear(); }
            if (std::abs(time - when) <= EPS) {
                when = std::min(time, when);
                pairs.push_back(c);
            }
        }
    };

public:
    Arena(Map map, int mode, int count, std::uint64_t seed, std::vector<int> teams = {}) {
        if (count < 2 || count > MAX_PLAYERS || mode < 0 || mode > 2 || (mode == 0 && count != 2))
            throw std::runtime_error("invalid mode or player count");
        if (mode == 2 && (teams.size() != std::size_t(count) ||
                          std::set<int>(teams.begin(), teams.end()).size() < 2))
            throw std::runtime_error("team mode requires at least two teams");
        info_.mode = mode; info_.count = count;
        info_.initial_ring = 17.5 + 1.75 * (count - 2);
        radius_ = info_.initial_ring;
        map.scale = radius_ / 14.0;
        map.bound = std::max(map.bound, radius_ + 4);
        for (auto* group : {&map.walls, &map.islands, &map.ices}) for (auto& c : *group) {
            c.pos = c.pos * map.scale;
            c.radius *= map.scale;
        }
        map.bridge_length *= map.scale;
        map.bridge_width *= map.scale;
        info_.map = std::move(map);
        info_.builds.resize(count, {FIREBALL});
        players_.resize(count);
        rng_ = seed ^ 0x9e3779b97f4a7c15ULL;
        results_.resize(count);
        for (int seat = 0; seat < count; ++seat) {
            auto& p = players_[seat];
            p.seat = seat;
            p.team = mode == 2 ? teams[seat] : seat;
            p.rng = physics::next_random(seed);
            p.pos = spawn(seat);
            info_.spawns.push_back(p.pos);
            info_.teams.push_back(p.team);
        }
    }

    const GameInfo& info() const { return info_; }
    const std::vector<Result>& results() const { return results_; }
    const std::vector<Event>& events() const { return events_; }
    bool finished() const { return finished_; }
    int tick() const { return tick_; }
    int shrink_rate() const { return shrink_rate_; }

    void set_builds(const std::vector<Build>& builds) {
        if (started_ || builds.size() != players_.size()) throw std::runtime_error("invalid build phase");
        for (const auto& b : builds) if (!valid_build(b)) throw std::runtime_error("invalid build");
        for (int i = 0; i < info_.count; ++i) {
            info_.builds[i] = {FIREBALL};
            info_.builds[i].insert(info_.builds[i].end(), builds[i].begin(), builds[i].end());
        }
    }

    // Call once before serving all OBS for a Tick.
    void begin_tick() {
        if (finished_ || ready_) throw std::runtime_error("invalid tick boundary");
        started_ = ready_ = true;
        events_.clear();
        elapsed_ = 0;
        shrink_rate_ = tick_ - last_damage_at_ >= 160 - EPS ? 2 : 1;
        if (tick_ > 160) shrink_ticks_ += shrink_rate_;
        if (shrink_ticks_ < 1000)
            radius_ = info_.initial_ring + (3.0 - info_.initial_ring) * (shrink_ticks_ / 1000.0);
        else radius_ = std::max(0.0, 3.0 * (1240 - shrink_ticks_) / 240.0);
        if (tick_ >= 1400) radius_ = 0;
        prune();
        rune_spawn();
        for (auto& p : players_) {
            p.friction = info_.map.friction(p.pos, radius_, info_.initial_ring, tick_);
            if (p.rush_end <= tick_) {
                p.rush_end = 0;
                p.rush_speed = 0;
                p.rush_target_speed = 0;
            }
        }
        history_[tick_ % history_.size()] = frame();
    }

    Observation observe(int seat) const {
        if (!ready_ || seat < 0 || seat >= info_.count) throw std::runtime_error("invalid OBS request");
        const int old_tick = std::max(0, tick_ - DELAY);
        const auto& current = history_[tick_ % history_.size()];
        const auto& old = history_[old_tick % history_.size()];
        Observation result;
        result.tick = tick_; result.seat = seat; result.delayed_tick = old_tick;
        result.radius = current.radius; result.bridge_active = current.bridge_active;
        for (int i = 0; i < info_.count; ++i) {
            const bool allied = friendly(seat, i);
            result.players.push_back(allied ? current.players[i] : old.players[i]);
            if (!allied || info_.mode != 2) result.players.back().msg = 0;
            if (!allied) {
                result.players.back().cd_end.fill(0);
                result.players.back().gcd_end = 0;
                if (result.players.back().cast >= 0) {
                    result.players.back().cast = SKILL_COUNT;
                    result.players.back().cast_end = 0;
                    result.players.back().target = {};
                    result.players.back().aim = {};
                }
            }
        }
        auto mix = [&](auto& dest, const auto& fresh, const auto& stale) {
            for (const auto& item : fresh) if (friendly(seat, item.owner)) dest.push_back(item);
            for (const auto& item : stale) if (!friendly(seat, item.owner)) dest.push_back(item);
        };
        mix(result.projectiles, current.projectiles, old.projectiles);
        for (const auto& item : current.mines) if (friendly(seat, item.owner)) result.mines.push_back(item);
        for (const auto& item : old.mines) if (!friendly(seat, item.owner) && item.detonate_at >= 0) result.mines.push_back(item);
        mix(result.fields, current.fields, old.fields);
        for (const auto& item : current.warnings) {
            if (friendly(seat, item.owner) || (item.skill == METEOR && item.fire_tick - tick_ <= 6))
                result.warnings.push_back(item);
        }
        result.runes = current.runes;
        return result;
    }

    Observation frame() const {
        Observation frame;
        frame.tick = frame.delayed_tick = tick_;
        frame.radius = radius_;
        frame.bridge_active = tick_ < info_.map.bridge_until;
        for (const auto& p : players_) {
            frame.players.push_back(p);
            frame.players.back().sample_tick = tick_;
        }
        auto sample = [&](auto& dest, const auto& src) {
            for (const auto& item : src) {
                dest.push_back(item);
                dest.back().sample_tick = tick_;
            }
        };
        for (const auto& s : shots_) if (s.live) {
            frame.projectiles.push_back(s);
            frame.projectiles.back().sample_tick = tick_;
        }
        for (const auto& m : mines_) if (m.live) {
            frame.mines.push_back(m);
            frame.mines.back().sample_tick = tick_;
        }
        for (const auto& f : fields_) if (f.live) {
            frame.fields.push_back(f);
            frame.fields.back().sample_tick = tick_;
        }
        sample(frame.warnings, warnings_);
        for (const auto& r : runes_) if (r.live) frame.runes.push_back(r);
        return frame;
    }

    void step(const std::vector<Action>& actions) {
        if (!ready_ || actions.size() != players_.size()) throw std::runtime_error("invalid ACT phase");
        for (int i = 0; i < info_.count; ++i) accept(players_[i], actions[i]);
        std::vector<Burst> bursts;
        fire_due(bursts);
        apply_gravity();
        for (auto& s : shots_) {
            if (!s.live) continue;
            if (s.skill == ARCANE_LANCE && !s.reflected) {
                double best_d2 = INF;
                Vec aim_dir{};
                for (const auto& q : players_) {
                    if (!q.alive || friendly(s.owner, q.seat)) continue;
                    const double d2 = norm2(q.pos - s.pos);
                    if (d2 < best_d2) { best_d2 = d2; aim_dir = unit(q.pos - s.pos); }
                }
                if (norm2(aim_dir) > EPS) s.velocity = aim_dir * SKILLS[ARCANE_LANCE].speed;
            } else if (s.skill == BOOMERANG && s.returning) {
                if (s.hold_ticks > 0) {
                    if (--s.hold_ticks == 0) s.velocity = s.return_vel;
                } else if (!s.fixed_return && players_[s.owner].alive) {
                    const Vec back = unit(players_[s.owner].pos - s.pos);
                    if (norm2(back) > EPS) s.velocity = back * (SKILLS[BOOMERANG].speed * 0.5);
                }
            }
        }
        for (auto& p : players_) refresh_motion(p);
        sweep_step(bursts);
        if (!finished_) {
            for (auto& p : players_) {
                const Vec previous = p.knockback;
                p.knockback = p.knockback * p.friction;
                if (norm2(p.knockback) < .0025) p.knockback = {};
                if (p.alive) p.velocity += p.knockback - previous;
                if (p.alive && p.rush_end > tick_) {
                    const double gap = p.rush_target_speed - p.rush_speed;
                    const double step = std::min(std::abs(gap), std::max(std::abs(gap) * 0.55, 2.2));
                    p.rush_speed += gap >= 0 ? step : -step;
                    if (p.rush_end <= tick_ + 1 || (p.rush_speed <= 0.15 && p.rush_target_speed <= EPS)) {
                        p.rush_end = 0; p.rush_speed = 0; p.rush_target_speed = 0;
                    }
                    refresh_motion(p);
                }
            }
            rune_step();
            gravity_step();
            lava_step();
        }
        prune();
        ready_ = false;
        ++tick_;
        if (!finished_ && tick_ >= MAX_TICKS) finish(true);
    }

private:
    GameInfo info_;
    std::vector<Player> players_;
    std::vector<Result> results_;
    std::vector<Shot> shots_;
    std::vector<Mine> mines_;
    std::vector<Field> fields_;
    std::vector<WarningView> warnings_;
    std::vector<Rune> runes_;
    std::array<Observation, DELAY + 1> history_{};
    std::map<int, std::bitset<MAX_PLAYERS>> barrage_hits_;
    std::vector<Event> events_;
    int tick_ = 0, shrink_ticks_ = 0, shrink_rate_ = 1, next_rune_tick_ = 200, next_rune_id_ = 1;
    std::uint64_t rng_ = 0;
    double radius_ = 14, elapsed_ = 0, last_damage_at_ = 0;
    bool started_ = false, ready_ = false, finished_ = false;

    bool friendly(int a, int b) const { return players_[a].team == players_[b].team; }
    bool safe(Vec p) const { return info_.map.safe(p, radius_, tick_); }
    double stamp() const { return tick_ + elapsed_ / DT; }
    bool shielding(const Player& p) const { return stamp() < p.shield_end - EPS; }
    bool rushing(const Player& p) const { return stamp() < p.rush_end - EPS; }
    int id(Player& p) { return (p.seat + 1) * (1 << 24) + ++p.serial; }

    Vec spawn(int seat) const {
        const auto& map = info_.map;
        Vec desired;
        if (map.islands.size() == 2) {
            const int slots = (info_.count + 1 - seat % 2) / 2;
            desired = map.islands[seat % 2].pos + Vec{0, (seat / 2 - (slots - 1) / 2.0) * 2.4 * map.scale};
        } else desired = rotate({radius_ * .47, 0}, 2 * PI * seat / info_.count);
        auto available = [&](Vec p) {
            if (!safe(p) || !map.open(p)) return false;
            return std::none_of(info_.spawns.begin(), info_.spawns.end(),
                                [&](Vec q) { return norm(p - q) < BODY_R * 2; });
        };
        if (available(desired)) return desired;
        for (int j = 1; j <= 64; ++j) for (int a = 0; a < 24; ++a) {
            const Vec p = desired + rotate({.25 * j, 0}, 2 * PI * a / 24);
            if (available(p)) return p;
        }
        throw std::runtime_error("map has no legal spawn for all seats");
    }
    void emit(const char* type, int actor = -1, int target = -1, int skill = -1, int entity = 0,
              int other = 0, Vec pos = {}, Vec direction = {}, double value = 0, const char* detail = "") {
        events_.push_back({type, tick_, elapsed_ / DT, actor, target, skill, entity, other,
                           pos, direction, value, detail});
    }
    bool in_gravity_field(const Player& p) const {
        for (const auto& f : fields_) {
            const double reach = f.radius + BODY_R;
            if (f.live && f.end_at > stamp() + EPS && !friendly(p.seat, f.owner) &&
                norm2(f.pos - p.pos) <= reach * reach)
                return true;
        }
        return false;
    }
    void cancel_drain(Player& p) {
        if (p.cast != DRAIN) return;
        emit("DRAIN", p.seat, p.seat, DRAIN, p.cast_id, 0, p.pos, {}, 0, "interrupted");
        p.cd_end[DRAIN] = tick_;
        p.cast = -1;
        p.cast_end = 0;
    }
    void accept(Player& p, Action a) {
        if (!p.alive) return;
        p.msg = info_.mode == 2 ? a.msg : 0;
        p.input = finite(a.move) ? limit(a.move, 1) : Vec{};
        if (norm2(p.input) > EPS || !safe(p.pos)) cancel_drain(p);
        const int s = a.skill;
        if (s < 0 || s >= SKILL_COUNT || !finite(a.target) ||
            std::abs(a.target.x) > 1e6 || std::abs(a.target.y) > 1e6) return;
        const auto& build = info_.builds[p.seat];
        if (std::find(build.begin(), build.end(), s) == build.end() || p.cd_end[s] > tick_) return;
        if (stamp() < p.silence_until - EPS) return;
        if (s != SHIELD && (p.gcd_end > tick_ || p.cast != -1 || rushing(p))) return;
        if (s == DRAIN && !safe(p.pos)) return;
        if ((s == TELEPORT || s == WIND_STEP || s == RUSH) && in_gravity_field(p)) return;
        if (s == FIRE_MINE && std::any_of(mines_.begin(), mines_.end(), [&](const Mine& m) {
            return m.live && m.owner == p.seat && m.detonate_at >= 0;
        })) return;
        const auto& data = SKILLS[s];
        const Vec delta = a.target - p.pos;
        if (norm2(delta) <= EPS && (data.speed > 0 || s == LIGHTNING)) return;
        p.cd_end[s] = tick_ + data.cooldown;
        p.gcd_end = std::max(p.gcd_end, tick_ + (s == SHIELD ? 4 : GCD));
        const int serial = id(p);
        if (s == SHIELD) {
            p.shield_end = tick_ + 10;
            emit("CAST_START", p.seat, -1, s, serial, 0, p.pos);
            emit("CAST_FIRE", p.seat, -1, s, serial, 0, p.pos);
            return;
        }
        p.cast = s; p.cast_id = serial;
        p.next_fire = tick_ + data.windup;
        p.cast_end = p.next_fire + (s == FIRE_BARRAGE ? 5 : 0);
        p.barrage_left = s == FIRE_BARRAGE ? 6 : 0;
        p.cast_origin = p.pos;
        p.target = p.pos + limit(delta, data.range);
        p.aim = unit(delta);
        emit("CAST_START", p.seat, -1, s, serial, 0, p.pos, p.aim);
        if (s == DRAIN && norm2(p.input) > EPS) cancel_drain(p);
    }

    void refresh_motion(Player& p) {
        if (!p.alive) { p.velocity = {}; return; }
        Vec voluntary;
        if (rushing(p)) voluntary = p.rush_dir * p.rush_speed;
        else {
            double fraction = (p.cast != -1 && p.cast != FIRE_BARRAGE) ? .5 : 1.0;
            if (norm2(p.knockback) > RUN_V * RUN_V) fraction = std::min(fraction, .30);
            if (p.frost_slow_until > stamp() + EPS) fraction *= .30;
            else if (p.hook_slow_until > stamp() + EPS) fraction *= .75;
            voluntary = p.input * (RUN_V * fraction);
        }
        p.velocity = voluntary + p.knockback + p.pull;
        if (norm2(p.velocity) > EPS) cancel_drain(p);
    }
    void launch(Player& p, int skill, Vec origin, Vec direction, double range, int barrage = 0) {
        const auto& b = SKILLS[skill];
        Shot s;
        s.id = id(p); s.owner = p.seat; s.skill = skill; s.power = b.power;
        s.pos = origin; s.velocity = direction * b.speed; s.remaining = range;
        s.radius = b.radius; s.damage = b.damage; s.knockback = b.knockback; s.barrage = barrage;
        shots_.push_back(s);
        emit("CAST_FIRE", p.seat, -1, skill, s.id, p.cast_id, s.pos, direction);
    }
    void fire_due(std::vector<Burst>& bursts) {
        for (auto& p : players_) {
            if (!p.alive || p.cast < 0 || p.next_fire != tick_) continue;
            const int s = p.cast;
            const auto& b = SKILLS[s];
            if (s == DRAIN && (norm2(p.input) > EPS || norm2(p.knockback) > EPS ||
                               norm2(p.pull) > EPS || !safe(p.pos))) {
                cancel_drain(p);
                continue;
            }
            if (s == FIRE_BARRAGE) {
                const double random = double(physics::next_random(p.rng) >> 11) / 9007199254740992.0;
                launch(p, s, p.cast_origin, rotate(p.aim, (random * 2 - 1) * PI / 12.0), b.range, p.cast_id);
                if (--p.barrage_left > 0) { ++p.next_fire; continue; }
            } else if (b.power > 0) {
                launch(p, s, p.pos, p.aim, b.range);
            } else {
                emit("CAST_FIRE", p.seat, -1, s, p.cast_id, 0, p.pos, p.aim);
                switch (s) {
                case FIRE_MINE:
                    if (info_.map.open(p.target, 0)) {
                        int own_mines = 0;
                        for (const auto& m : mines_) if (m.live && m.owner == p.seat) ++own_mines;
                        if (own_mines >= 2) {
                            for (auto& m : mines_) if (m.live && m.owner == p.seat) { m.live = false; break; }
                        }
                        Mine m;
                        m.id = p.cast_id; m.owner = p.seat; m.pos = p.target;
                        m.arm_tick = tick_ + 9; m.expire_tick = tick_ + 240;
                        mines_.push_back(m);
                    }
                    break;
                case SHOCKWAVE:
                    bursts.push_back({p.seat, s, p.cast_id, p.pos, {}, b.radius, 0, b.damage, b.knockback});
                    break;
                case RUSH:
                    if (!in_gravity_field(p)) {
                        p.rush_end = tick_ + 6;
                        p.rush_dir = p.aim;
                        p.rush_speed = b.speed;
                        p.rush_target_speed = b.speed;
                    }
                    break;
                case GRAVITY: {
                    Field f;
                    f.id = p.cast_id; f.owner = p.seat; f.pos = p.target; f.radius = b.radius;
                    f.end_tick = tick_ + 42; f.end_at = f.end_tick;
                    f.damage = b.damage; f.knockback = b.knockback;
                    fields_.push_back(f);
                    emit("BLAST", f.owner, -1, GRAVITY, f.id, 0, f.pos, {}, f.radius, "deploy");
                    break;
                }
                case LIGHTNING:
                case METEOR: {
                    const Vec origin = s == LIGHTNING ? p.pos : p.target;
                    double range = b.range;
                    if (s == LIGHTNING) for (const auto& w : physics::walls(info_.map, origin, p.aim, 0, range))
                        range = std::min(range, w.time);
                    warnings_.push_back({p.cast_id, p.seat, tick_, s, tick_ + (s == LIGHTNING ? 6 : 20),
                                         origin, p.aim, b.radius, range});
                    break;
                }
                case TELEPORT:
                case WIND_STEP: {
                    if (in_gravity_field(p)) break;
                    const Vec from = p.pos;
                    p.pos = physics::blink_landing(info_.map, from, p.target, b.range);
                    p.knockback = p.knockback * .4;
                    emit("TELEPORT", p.seat, p.seat, s, p.cast_id, 0, p.pos, p.pos - from);
                    break;
                }
                default: break; // completed drains resolve after simultaneous incoming hits
                }
            }
            if (s != DRAIN) {
                p.cast = -1;
                p.cast_end = 0;
            }
        }
        for (const auto& w : warnings_) if (w.fire_tick == tick_) {
            const auto& b = SKILLS[w.skill];
            bursts.push_back({w.owner, w.skill, w.id, w.pos, w.direction, w.radius, w.range,
                              b.damage, b.knockback});
        }
        warnings_.erase(std::remove_if(warnings_.begin(), warnings_.end(),
                                      [&](const WarningView& w) { return w.fire_tick <= tick_; }), warnings_.end());
    }
    void apply_gravity() {
        for (auto& p : players_) {
            if (!p.alive || p.immune_end > tick_) { p.pull = {}; continue; }
            // Every field has the same strength. Use the nearer center to break equal-strength ties.
            double nearest = INF;
            Vec forces;
            int ties = 0;
            for (const auto& f : fields_) {
                const Vec offset = f.pos - p.pos;
                const double distance = norm2(offset), reach = f.radius + BODY_R;
                if (!f.live || f.end_at <= stamp() + EPS || friendly(p.seat, f.owner) || distance > reach * reach)
                    continue;
                if (distance < nearest - EPS) { nearest = distance; forces = {}; ties = 0; }
                if (std::abs(distance - nearest) <= EPS) { forces += unit(offset) * 11.5; ++ties; }
            }
            if (ties == 0) { p.pull_ticks = 0; p.pull = {}; continue; }
            p.pull = limit(p.pull + forces * (DT / ties), 5.5);
            if (++p.pull_ticks >= 26) {
                p.immune_end = tick_ + 28;
                p.pull_ticks = 0; // the 26th pull is used in the current tick
            }
        }
    }
    Sweep next_contacts(double horizon) const {
        Sweep sweep;
        for (const auto& p : players_) if (p.alive) {
            for (double until : {p.frost_slow_until, p.hook_slow_until}) {
                const double slow_end = (until - stamp()) * DT;
                if (slow_end > EPS && slow_end <= horizon + EPS)
                    sweep.add(std::min(slow_end, horizon), {SLOW_END, p.seat, 0});
            }
            for (const auto& w : physics::walls(info_.map, p.pos, p.velocity, BODY_R, horizon))
                sweep.add(w.time, {PLAYER_WALL, p.seat, 0, w.normal});
            if (rushing(p)) for (const auto& q : players_) {
                if (!q.alive || friendly(p.seat, q.seat)) continue;
                const Vec offset = p.pos - q.pos, rel = p.velocity - q.velocity;
                const double body = physics::contact(offset, rel, 2 * BODY_R + SKILLS[RUSH].radius, horizon);
                sweep.add(body, {RUSH_BODY, p.seat, q.seat});
                if (shielding(q)) {
                    const double shield = physics::contact(offset, rel, BODY_R + SKILLS[SHIELD].radius + SKILLS[RUSH].radius, horizon);
                    if (stamp() + shield / DT < q.shield_end - EPS)
                        sweep.add(shield, {RUSH_BODY, p.seat, q.seat});
                }
            }
        }
        for (int i = 0; i < int(shots_.size()); ++i) {
            const auto& a = shots_[i];
            if (!a.live) continue;
            if (norm2(a.velocity) > EPS) {
                const double range_time = a.remaining / norm(a.velocity);
                if (range_time <= horizon + EPS) sweep.add(std::min(range_time, horizon), {RANGE, i, 0});
            }
            if (a.skill == BOOMERANG && a.returning) {
                const auto& owner = players_[a.owner];
                if (owner.alive) {
                    sweep.add(physics::contact(a.pos - owner.pos, a.velocity - owner.velocity, a.radius + BODY_R, horizon),
                              {SHOT_OWNER, i, a.owner});
                }
                continue;
            }
            if (a.skill != MAGMA_ORB) {
                for (const auto& w : physics::walls(info_.map, a.pos, a.velocity, a.radius, horizon))
                    sweep.add(w.time, {SHOT_WALL, i, 0, w.normal});
            }
            for (const auto& p : players_) {
                if (!p.alive || friendly(a.owner, p.seat)) continue;
                const Vec offset = a.pos - p.pos, rel = a.velocity - p.velocity;
                sweep.add(physics::contact(offset, rel, a.radius + BODY_R, horizon), {SHOT_BODY, i, p.seat});
                if (shielding(p)) {
                    const double shield = physics::contact(offset, rel, a.radius + SKILLS[SHIELD].radius, horizon);
                    if (stamp() + shield / DT < p.shield_end - EPS)
                        sweep.add(shield, {SHOT_SHIELD, i, p.seat});
                }
            }
            if (a.skill != SWAP) for (int j = i + 1; j < int(shots_.size()); ++j) {
                const auto& b = shots_[j];
                if (!b.live || b.skill == SWAP || friendly(a.owner, b.owner) || (b.skill == BOOMERANG && b.returning)) continue;
                sweep.add(physics::contact(a.pos - b.pos, a.velocity - b.velocity, a.radius + b.radius, horizon),
                          {SHOT_PAIR, i, j});
            }
        }
        for (int i = 0; i < int(mines_.size()); ++i) {
            const auto& m = mines_[i];
            if (!m.live) continue;
            if (m.detonate_at >= 0) {
                const double time = std::max(0.0, (m.detonate_at - stamp()) * DT);
                if (time <= horizon + EPS) sweep.add(std::min(time, horizon), {MINE_BLAST, i, 0});
            } else if (stamp() + EPS >= m.arm_tick) {
                for (const auto& p : players_) {
                    if (!p.alive || friendly(m.owner, p.seat)) continue;
                    sweep.add(physics::contact(p.pos - m.pos, p.velocity, 1.3 + BODY_R, horizon),
                              {MINE_TOUCH, i, p.seat});
                }
            }
        }
        for (int i = 0; i < int(fields_.size()); ++i) if (fields_[i].live) {
            const double time = std::max(0.0, (fields_[i].end_at - stamp()) * DT);
            if (time <= horizon + EPS) sweep.add(std::min(time, horizon), {FIELD_BLAST, i, 0});
        }
        return sweep;
    }
    void move(double seconds) {
        elapsed_ += seconds;
        for (auto& p : players_) if (p.alive) p.pos += p.velocity * seconds;
        for (auto& s : shots_) if (s.live) {
            s.pos += s.velocity * seconds;
            s.remaining = std::max(0.0, s.remaining - norm(s.velocity) * seconds);
        }
    }
    void sweep_step(std::vector<Burst>& bursts) {
        bool boundary = true;
        int batches = 0;
        while (!finished_) {
            if (++batches > 4096) throw std::runtime_error("CCD failed to make progress");
            const auto next = next_contacts(DT - elapsed_);
            if (boundary && next.when > EPS) {
                resolve({}, bursts);
            } else if (!std::isfinite(next.when)) {
                move(DT - elapsed_);
                break;
            } else {
                move(next.when);
                resolve(next.pairs, bursts);
            }
            boundary = false;
            bursts.clear();
            if (elapsed_ >= DT - EPS) break;
        }
    }

    void weaken(Shot& a, int loss) {
        const int new_power = std::max(0, a.power - loss);
        if (!new_power) { a.live = false; a.power = 0; return; }
        const double scale = double(new_power) / a.power;
        a.power = new_power; a.damage *= scale; a.knockback *= scale;
    }
    void burst_hits(const Burst& b, std::vector<Hit>& hits, std::bitset<MAX_PLAYERS>& interrupt) {
        emit("BLAST", b.actor, -1, b.skill, b.id, 0, b.pos, b.direction, b.radius, "impact");
        for (const auto& p : players_) {
            const bool self = b.skill == METEOR && p.seat == b.actor;
            if (!p.alive || (!self && friendly(p.seat, b.actor))) continue;
            const Vec offset = p.pos - b.pos;
            const double reach = b.radius + BODY_R;
            if (b.skill == LIGHTNING) {
                const double along = dot(offset, b.direction);
                const double used = std::clamp(along, 0.0, b.range);
                if (norm2(offset - b.direction * used) > reach * reach + EPS ||
                    (b.range < SKILLS[LIGHTNING].range - EPS && along > b.range + EPS)) continue;
                hits.push_back({b.actor, p.seat, b.skill, b.id, b.damage, b.direction * b.push});
                continue;
            }
            const double distance = norm(offset);
            if (distance > reach + EPS) continue;
            const double falloff = b.skill == METEOR ? 1 - .35 * std::min(1.0, distance / b.radius) : 1;
            hits.push_back({b.actor, p.seat, b.skill, b.id, self ? 9 : b.damage * falloff,
                            unit(offset) * (self ? 9 : b.push * falloff), self});
            if (b.skill == FIRE_MINE || b.skill == SHOCKWAVE) interrupt.set(p.seat);
        }
    }

    void resolve(const std::vector<Contact>& contacts, const std::vector<Burst>& bursts) {
        std::array<std::vector<Vec>, MAX_PLAYERS> wall_normals;
        std::bitset<MAX_PLAYERS> stopped, refresh;
        std::vector<Hit> hits;
        std::vector<SwapHit> swaps;
        std::vector<bool> wall_hit(shots_.size(), false);

        auto start_return = [&](Shot& a, bool collided) {
            a.returning = true;
            a.remaining = 14.0;
            if (collided) {
                a.fixed_return = true;
                a.hold_ticks = 4;
                const Vec back = unit(a.velocity) * -1;
                a.return_vel = (norm2(back) > EPS ? back : Vec{1, 0}) * (SKILLS[BOOMERANG].speed * 0.5);
                a.velocity = {};
                emit("BOOMERANG_RETURN", a.owner, -1, BOOMERANG, a.id, 0, a.pos, unit(a.return_vel));
            } else {
                a.fixed_return = false;
                a.hold_ticks = 0;
                const auto& owner = players_[a.owner];
                const Vec back = owner.alive ? unit(owner.pos - a.pos) : unit(a.velocity) * -1;
                a.velocity = (norm2(back) > EPS ? back : Vec{1, 0}) * (SKILLS[BOOMERANG].speed * 0.5);
                emit("BOOMERANG_RETURN", a.owner, -1, BOOMERANG, a.id, 0, a.pos, unit(a.velocity));
            }
        };

        for (const auto& c : contacts) {
            if (c.kind == SLOW_END) refresh.set(c.a);
            if (c.kind == PLAYER_WALL) {
                auto& p = players_[c.a];
                wall_normals[c.a].push_back(c.normal);
                if (rushing(p)) { p.rush_end = 0; p.rush_speed = 0; p.rush_target_speed = 0; stopped.set(c.a); refresh.set(c.a); }
            }
            if (c.kind == SHOT_OWNER) {
                auto& a = shots_[c.a];
                if (a.live && a.skill == BOOMERANG && a.returning) {
                    a.live = false;
                    auto& owner = players_[a.owner];
                    owner.cd_end[BOOMERANG] = std::max(tick_, owner.cd_end[BOOMERANG] - (SKILLS[BOOMERANG].cooldown * 70) / 100);
                    emit("BOOMERANG_CATCH", a.owner, -1, BOOMERANG, a.id, 0, a.pos);
                }
            }
            if (c.kind == SHOT_WALL) {
                auto& s = shots_[c.a];
                if (s.skill == FIREBALL && s.live) {
                    const double inward = dot(s.velocity, c.normal);
                    if (inward < -EPS) {
                        s.velocity = s.velocity - c.normal * (2.0 * inward);
                        s.pos += c.normal * 1e-4;
                        emit("REFLECT", s.owner, -1, s.skill, s.id, 0, s.pos, unit(s.velocity), 1.0, "wall");
                    }
                } else if (s.skill == BOOMERANG && !s.returning && s.live) {
                    start_return(s, false);
                } else if (s.skill == HOOK && s.live) {
                    bool hit_pillar = false;
                    for (const auto& w : info_.map.walls) {
                        if (norm(s.pos - w.pos) <= w.radius + s.radius + 0.05) { hit_pillar = true; break; }
                    }
                    auto& caster = players_[s.owner];
                    if (hit_pillar && caster.alive && !rushing(caster) && !in_gravity_field(caster)) {
                        const Vec pull_dir = unit(s.pos - caster.pos);
                        caster.knockback += pull_dir * 18.0;
                        refresh.set(s.owner);
                        emit("HOOK_WALL", s.owner, -1, HOOK, s.id, 0, s.pos, pull_dir, 18.0);
                    }
                    s.live = false;
                } else {
                    if (s.skill == FROSTBOLT && s.live) wall_hit[c.a] = true;
                    s.live = false;
                }
            }
        }
        for (const auto& b : bursts) if (b.skill == SHOCKWAVE) {
            for (auto& a : shots_) {
                if (!a.live || friendly(a.owner, b.actor) || norm(a.pos - b.pos) > b.radius + a.radius + EPS) continue;
                weaken(a, 2);
                emit("CLASH", b.actor, a.owner, SHOCKWAVE, a.id, b.id, a.pos, {}, a.power, "clear");
            }
            for (auto& m : mines_) if (m.live && !friendly(m.owner, b.actor) && norm(m.pos - b.pos) <= b.radius + EPS) {
                m.live = false;
                emit("CLASH", b.actor, m.owner, SHOCKWAVE, m.id, b.id, m.pos, {}, 0, "mine_clear");
            }
        }

        const int shot_count = int(shots_.size());
        std::vector<std::vector<int>> shields(shot_count);
        std::vector<bool> reflected(shot_count), expired(shot_count);
        for (const auto& c : contacts) if (c.kind == SHOT_SHIELD && shielding(players_[c.b]))
            shields[c.a].push_back(c.b);
        for (int i = 0; i < shot_count; ++i) {
            auto& a = shots_[i];
            const auto& owners = shields[i];
            if (!a.live || owners.empty()) continue;
            if (a.reflected || owners.size() != 1) {
                a.live = false;
                emit("REFLECT", owners.size() == 1 ? owners.front() : -1, a.owner, a.skill,
                     a.id, 0, a.pos, {}, 0, "absorbed");
                continue;
            }
            const int former = a.owner;
            a.owner = owners.front();
            Vec normal = unit(a.pos - players_[a.owner].pos);
            if (norm2(normal) <= EPS) normal = unit(a.velocity) * -1;
            const double inward = dot(a.velocity, normal);
            a.velocity = (inward < -EPS ? a.velocity - normal * (2 * inward) : a.velocity * -1) * 1.25;
            a.reflected = reflected[i] = true;
            emit("REFLECT", a.owner, former, a.skill, a.id, 0, a.pos, unit(a.velocity), 1.25, "bounced");
        }
        std::vector<int> costs(shot_count), opponents(shot_count);
        for (const auto& c : contacts) if (c.kind == SHOT_PAIR) {
            const auto& a = shots_[c.a];
            const auto& b = shots_[c.b];
            if (!a.live || !b.live || reflected[c.a] || reflected[c.b]) continue;
            costs[c.a] += b.power; costs[c.b] += a.power;
            opponents[c.a] = b.id; opponents[c.b] = a.id;
        }
        for (int i = 0; i < shot_count; ++i) if (costs[i] > 0) {
            auto& a = shots_[i];
            weaken(a, costs[i]);
            emit("CLASH", a.owner, -1, a.skill, a.id, opponents[i], a.pos, {}, a.power, "contact");
            if (a.skill == BOOMERANG && !a.returning && !a.live) { a.live = true; start_return(a, true); }
        }

        for (const auto& b : bursts) burst_hits(b, hits, stopped);
        for (const auto& c : contacts) if (c.kind == FIELD_BLAST && fields_[c.a].live) {
            auto& f = fields_[c.a];
            emit("BLAST", f.owner, -1, GRAVITY, f.id, 0, f.pos, {}, GRAVITY_CORE_RADIUS, "impact");
            for (const auto& p : players_) {
                if (!p.alive || friendly(p.seat, f.owner)) continue;
                const Vec offset = p.pos - f.pos;
                const double reach = GRAVITY_CORE_RADIUS + BODY_R;
                if (norm(offset) > reach + EPS) continue;
                const double burst_dmg = f.damage + 1.20 * f.absorbed[p.seat];
                hits.push_back({f.owner, p.seat, GRAVITY, f.id, burst_dmg, unit(offset) * f.knockback});
            }
            f.live = false;
        }
        for (const auto& c : contacts) if (c.kind == MINE_BLAST && mines_[c.a].live) {
            auto& m = mines_[c.a];
            const auto& b = SKILLS[FIRE_MINE];
            burst_hits({m.owner, FIRE_MINE, m.id, m.pos, {}, b.radius, 0, b.damage, b.knockback}, hits, stopped);
            m.live = false;
        }
        for (const auto& c : contacts) if (c.kind == MINE_TOUCH) {
            auto& m = mines_[c.a];
            if (m.live && m.detonate_at < 0) {
                m.detonate_at = stamp() + 7;
                emit("BLAST", m.owner, -1, FIRE_MINE, m.id, 0, m.pos, {}, 7, "fuse");
            }
        }

        std::vector<int> bodies(shot_count, -1);
        std::vector<double> body_distance(shot_count, INF);
        for (const auto& c : contacts) {
            if (c.kind == RANGE) expired[c.a] = true;
            if (c.kind != SHOT_BODY || !shots_[c.a].live || reflected[c.a]) continue;
            const auto& a = shots_[c.a];
            int& choice = bodies[c.a];
            const double distance = norm2(a.pos - players_[c.b].pos);
            if (distance + EPS < body_distance[c.a]) {
                body_distance[c.a] = distance;
                choice = c.b;
            } else if (std::abs(distance - body_distance[c.a]) <= EPS) {
                choice = -2; // exact symmetric collision; do not break ties by seat
            }
        }
        for (int i = 0; i < shot_count; ++i) {
            auto& a = shots_[i];
            if (!a.live) {
                if (a.skill == FROSTBOLT && wall_hit[i] && !reflected[i]) {
                    burst_hits({a.owner, FROSTBOLT, a.id, a.pos, {}, 2.2, 0, a.damage, a.knockback}, hits, stopped);
                }
                continue;
            }
            const int target = bodies[i];
            if (target >= 0) {
                if (a.skill == SWAP) swaps.push_back({a.owner, target, a.id, a.damage});
                else if (a.skill != FROSTBOLT) {
                    double scale = 1;
                    if (a.barrage) {
                        auto& seen = barrage_hits_[a.barrage];
                        scale = seen.test(target) ? .5 : 1;
                        seen.set(target);
                    }
                    const Vec dir = a.skill == HOOK
                        ? unit(players_[a.owner].pos - players_[target].pos)
                        : unit(a.velocity);
                    hits.push_back({a.owner, target, a.skill, a.id, a.damage * scale,
                                    dir * (a.knockback * scale)});
                }
                if (a.skill == BOOMERANG && !a.returning) start_return(a, true);
                else a.live = false;
            } else if (target == -2) {
                if (a.skill == BOOMERANG && !a.returning) start_return(a, true);
                else a.live = false;
            } else if (expired[i]) {
                if (a.skill == BOOMERANG && !a.returning) {
                    start_return(a, false);
                } else {
                    a.live = false;
                }
            }
            if (a.skill == FROSTBOLT && !a.live && !reflected[i]) {
                burst_hits({a.owner, FROSTBOLT, a.id, a.pos, {}, 2.2, 0, a.damage, a.knockback}, hits, stopped);
            }
        }

        std::array<std::set<int>, MAX_PLAYERS> rush_targets;
        for (const auto& c : contacts) if (c.kind == RUSH_BODY && players_[c.a].rush_end > tick_ && !stopped.test(c.a))
            rush_targets[c.a].insert(c.b);
        for (auto& p : players_) {
            const auto& targets = rush_targets[p.seat];
            if (targets.empty()) continue;
            stopped.set(p.seat);
            if (targets.size() != 1) continue;
            const int other = *targets.begin();
            const auto& b = SKILLS[RUSH];
            hits.push_back({p.seat, other, RUSH, p.cast_id, b.damage, p.rush_dir * b.knockback});
            if (shielding(players_[other])) {
                Vec back = unit(p.pos - players_[other].pos);
                if (norm2(back) <= EPS) back = p.rush_dir * -1;
                hits.push_back({other, p.seat, SHIELD, 0, 0, back * 6.0});
                emit("REFLECT", other, p.seat, RUSH, p.cast_id, 0, p.pos, back, 6, "rush");
            }
        }
        for (auto& p : players_) if (stopped.test(p.seat) && p.rush_end) {
            p.rush_end = 0;
            p.rush_speed = 0;
            p.rush_target_speed = 0;
            refresh.set(p.seat);
        }
        do_swaps(swaps, hits, refresh);
        damage(hits, refresh);
        for (auto& p : players_) {
            if (!p.alive) continue;
            if (refresh.test(p.seat)) refresh_motion(p);
            for (Vec n : wall_normals[p.seat]) {
                p.velocity = physics::along_wall(p.velocity, n);
                p.knockback = physics::along_wall(p.knockback, n);
                p.pull = physics::along_wall(p.pull, n);
            }
            if (p.cast == DRAIN && p.next_fire == tick_ && elapsed_ <= EPS && p.hp > EPS) {
                const double heal = std::min(20.0, MAX_HP - p.hp);
                p.hp += heal; results_[p.seat].healed += heal;
                p.armor_end = tick_ + 40;
                p.cast = -1; p.cast_end = 0;
                emit("DRAIN", p.seat, p.seat, DRAIN, p.cast_id, 0, p.pos, {}, heal, "completed");
                refresh_motion(p);
            }
        }
        if (elapsed_ < DT - EPS) eliminate();
    }

    void displacement(int target, int actor) {
        auto& p = players_[target];
        p.last_displacer = actor;
        p.last_displacement = stamp();
        if (p.in_lava && !safe(p.pos)) p.lava_owner = actor;
    }
    void do_swaps(const std::vector<SwapHit>& swaps, std::vector<Hit>& hits,
                  std::bitset<MAX_PLAYERS>& refresh) {
        if (swaps.empty()) return;
        std::map<std::pair<int, int>, std::vector<SwapHit>> pairs;
        for (const auto& s : swaps) if (players_[s.actor].alive && players_[s.target].alive)
            pairs[std::minmax(s.actor, s.target)].push_back(s);
        std::array<int, MAX_PLAYERS> degree{};
        for (const auto& group : pairs) { ++degree[group.first.first]; ++degree[group.first.second]; }
        const auto before = players_;
        for (const auto& group : pairs) {
            const auto [a, b] = group.first;
            if (degree[a] != 1 || degree[b] != 1) continue;
            const Vec dest_a = before[b].pos, dest_b = before[a].pos;
            if (!info_.map.open(dest_a) || !info_.map.open(dest_b)) continue;
            bool occupied = false;
            for (const auto& other : before) if (other.alive && other.seat != a && other.seat != b) {
                if (norm(other.pos - dest_a) < 2 * BODY_R - EPS ||
                    norm(other.pos - dest_b) < 2 * BODY_R - EPS) occupied = true;
            }
            if (occupied) continue;
            players_[a].pos = dest_a; players_[b].pos = dest_b;
            if (norm2(dest_a - dest_b) > EPS) {
                cancel_drain(players_[a]); cancel_drain(players_[b]);
            }
            for (int seat : {a, b}) {
                if (!in_gravity_field(players_[seat])) {
                    players_[seat].pull = {};
                    players_[seat].pull_ticks = 0;
                }
            }
            refresh.set(a); refresh.set(b);
            std::set<int> directions;
            for (const auto& s : group.second) if (directions.insert(s.actor).second) {
                hits.push_back({s.actor, s.target, SWAP, s.id, s.damage, {}});
                displacement(s.target, s.actor);
            }
            const auto& first = group.second.front();
            emit("SWAP", first.actor, first.target, SWAP, first.id, 0, players_[first.target].pos,
                 players_[first.target].pos - before[first.target].pos, 0,
                 directions.size() == 2 ? "reciprocal" : "one_way");
        }
    }

    void damage(std::vector<Hit>& hits, std::bitset<MAX_PLAYERS>& refresh) {
        for (auto& p : players_) if (p.alive && p.hp > EPS) {
            double total = 0, top_impulse = 0;
            int last = -1;
            Vec impulse;
            std::array<double, MAX_PLAYERS> by_actor{};
            for (auto& h : hits) if (h.target == p.seat) {
                if (!h.self_meteor) {
                    if (p.armor_end > stamp() + EPS) { h.damage *= .5; h.impulse = h.impulse * .5; }
                    if (shielding(p)) {
                        if (h.skill == RUSH || h.skill == SHOCKWAVE) h.impulse = h.impulse * .45;
                        else if (h.skill == LIGHTNING || h.skill == METEOR || h.skill == FIRE_MINE) {
                            h.damage *= .5;
                            h.impulse = h.impulse * .5;
                        }
                    }
                }
                if (h.skill == FROSTBOLT) {
                    p.frost_slow_until = std::max(p.frost_slow_until, stamp() + 27.0);
                } else if (h.skill == HOOK) {
                    p.hook_slow_until = std::max(p.hook_slow_until, stamp() + 16.0);
                    p.silence_until = std::max(p.silence_until, stamp() + 16);
                    p.gcd_end = std::max(p.gcd_end, int(std::ceil(p.silence_until - EPS)));
                }
                if (h.skill == FROSTBOLT || h.skill == HOOK) {
                    p.slow_until = std::max(p.frost_slow_until, p.hook_slow_until);
                    p.slow_end = int(std::ceil(p.slow_until - EPS));
                }
                if (h.damage > EPS || norm2(h.impulse) > EPS) cancel_drain(p);
                total += h.damage; impulse += h.impulse;
                if (h.actor != p.seat) {
                    by_actor[h.actor] += h.damage;
                    const double strength = norm(h.impulse);
                    if (strength > top_impulse + EPS) { top_impulse = strength; last = h.actor; }
                    else if (strength > EPS && std::abs(strength - top_impulse) <= EPS && h.actor != last)
                        last = -1;
                }
                emit("HIT", h.actor, h.target, h.skill, h.id, 0, p.pos, h.impulse, h.damage);
                refresh.set(p.seat);
            }
            if (rushing(p)) {
                double delta_v = 0.0;
                for (const auto& h : hits) if (h.target == p.seat && SKILLS[h.skill].power > 0) {
                    delta_v += 0.2 * dot(h.impulse, p.rush_dir);
                }
                if (std::abs(delta_v) > EPS) {
                    p.rush_target_speed = std::max(0.0, p.rush_target_speed + delta_v);
                    p.rush_speed = std::max(0.0, p.rush_speed + 0.55 * (p.rush_target_speed - p.rush_speed));
                    if (p.rush_speed <= 0.15 && p.rush_target_speed <= EPS) {
                        p.rush_end = 0; p.rush_speed = 0; p.rush_target_speed = 0;
                    }
                    refresh.set(p.seat);
                }
            } else {
                if (norm2(impulse) > EPS && top_impulse > EPS) displacement(p.seat, last);
                p.knockback += limit(impulse, 64.0);
                if (norm2(impulse) > EPS && p.cast >= 0 && p.armor_end <= stamp() + EPS) {
                    emit("INTERRUPT", last, p.seat, p.cast, p.cast_id, 0, p.pos);
                    if (p.cast != FIRE_BARRAGE || p.barrage_left == 6) p.cd_end[p.cast] = tick_;
                    p.cast = -1; p.cast_end = 0; p.barrage_left = 0;
                }
            }
            if (total <= EPS) continue;
            const double actual = std::min(total, p.hp);
            p.hp = std::max(0.0, p.hp - total);
            last_damage_at_ = stamp();
            for (int i = 0; i < info_.count; ++i) results_[i].dealt += by_actor[i] * (actual / total);
            absorb_field_damage(p.seat, actual);
            if (p.hp <= EPS) {
                double top = 0;
                int killer = -1;
                for (int i = 0; i < info_.count; ++i) {
                    if (by_actor[i] > top + EPS) { top = by_actor[i]; killer = i; }
                    else if (top > EPS && std::abs(by_actor[i] - top) <= EPS) killer = -1;
                }
                const Hit* cause = nullptr;
                if (killer >= 0) ++results_[killer].spell_kills;
                for (const auto& h : hits) if (h.target == p.seat && h.actor == killer &&
                                                (!cause || h.damage > cause->damage)) cause = &h;
                emit("KILL_SPELL", killer, p.seat, cause ? cause->skill : -1,
                     cause ? cause->id : 0, 0, p.pos);
            }
        }
    }

    double rand_unit() {
        rng_ += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = rng_;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return ((z ^ (z >> 31)) >> 11) * 0x1.0p-53;
    }
    void rune_spawn() {
        if (!runes_.empty() || tick_ < next_rune_tick_ || radius_ < 3.5) return;
        for (int attempt = 0; attempt < 32; ++attempt) {
            const double ang = 2.0 * PI * rand_unit();
            const double dist = radius_ * (0.20 + 0.50 * rand_unit());
            const Vec cand = rotate({dist, 0.0}, ang);
            if (!info_.map.open(cand, 0.9) || !info_.map.safe(cand, radius_, tick_ + 60)) continue;
            Rune r;
            r.id = next_rune_id_++;
            r.kind = 0;
            r.pos = cand;
            r.radius = 0.9;
            r.live = true;
            runes_.push_back(r);
            next_rune_tick_ = tick_ + 240;
            emit("RUNE_SPAWN", -1, -1, 0, r.id, 0, r.pos, {}, r.radius, "spawn");
            return;
        }
        next_rune_tick_ = tick_ + 40;
    }
    void rune_step() {
        for (auto& r : runes_) {
            if (!r.live) continue;
            if (!safe(r.pos)) { r.live = false; continue; }
            int picker = -1;
            double best_d2 = INF;
            for (const auto& p : players_) {
                if (!p.alive || p.hp <= EPS) continue;
                const double d2 = norm2(p.pos - r.pos);
                const double reach = BODY_R + r.radius;
                if (d2 <= reach * reach + EPS) {
                    if (d2 + EPS < best_d2) { best_d2 = d2; picker = p.seat; }
                    else if (std::abs(d2 - best_d2) <= EPS) picker = -2;
                }
            }
            if (picker >= 0) {
                auto& p = players_[picker];
                const double heal = std::min(MAX_HP - p.hp, 30.0);
                p.hp += heal;
                results_[picker].healed += heal;
                for (int s = 0; s < SKILL_COUNT; ++s) {
                    if (p.cd_end[s] > tick_) p.cd_end[s] = tick_ + (p.cd_end[s] - tick_) / 2;
                }
                r.live = false;
                next_rune_tick_ = tick_ + 240;
                emit("PICKUP", picker, -1, 0, r.id, 0, r.pos, {}, heal, "rune");
            }
        }
    }

    void absorb_field_damage(int seat, double amount) {
        if (amount <= EPS) return;
        const Vec pos = players_[seat].pos;
        for (auto& f : fields_) {
            if (!f.live || f.end_at <= stamp() + EPS || friendly(seat, f.owner)) continue;
            const double reach = f.radius + BODY_R;
            if (norm2(pos - f.pos) <= reach * reach + EPS) f.absorbed[seat] += amount;
        }
    }

    void gravity_step() {
        for (auto& f : fields_) {
            if (!f.live || f.end_at <= stamp() + EPS) continue;
            const double reach = f.radius + BODY_R;
            for (auto& p : players_) {
                if (!p.alive || p.hp <= EPS || friendly(p.seat, f.owner)) continue;
                if (norm2(p.pos - f.pos) > reach * reach + EPS) continue;
                cancel_drain(p);
                const double dot_dmg = p.armor_end > stamp() + EPS ? GRAVITY_DOT_PER_TICK * .5 : GRAVITY_DOT_PER_TICK;
                const double actual = std::min(p.hp, dot_dmg);
                p.hp = std::max(0.0, p.hp - dot_dmg);
                last_damage_at_ = stamp();
                results_[f.owner].dealt += actual;
                f.absorbed[p.seat] += actual;
                if (p.hp <= EPS) {
                    ++results_[f.owner].spell_kills;
                    emit("KILL_SPELL", f.owner, p.seat, GRAVITY, f.id, 0, p.pos, {}, 0, "gravity_dot");
                }
            }
        }
        eliminate();
    }

    void lava_step() {
        for (auto& p : players_) if (p.alive && p.hp > EPS) {
            if (safe(p.pos)) {
                if (p.in_lava) {
                    p.lava_owner = p.last_displacer = -1;
                    p.last_displacement = -INF;
                }
                p.in_lava = false;
                p.lava_ticks = 0;
                continue;
            }
            if (!p.in_lava) {
                p.lava_owner = stamp() - p.last_displacement <= 120 + EPS ? p.last_displacer : -1;
                p.in_lava = true;
                p.lava_ticks = 0;
            }
            cancel_drain(p);
            const double lava_dmg = 1.2;
            const double actual_lava = std::min(p.hp, lava_dmg);
            results_[p.seat].lava_damage += actual_lava;
            p.hp = std::max(0.0, p.hp - lava_dmg);
            last_damage_at_ = stamp();
            absorb_field_damage(p.seat, actual_lava);
            if (p.hp <= EPS) {
                if (p.lava_owner >= 0) ++results_[p.lava_owner].lava_kills;
                emit("KILL_LAVA", p.lava_owner, p.seat, -1, 0, 0, p.pos);
            }
        }
        eliminate();
    }
    void eliminate() {
        int alive = 0;
        for (auto& p : players_) if (p.alive) {
            if (p.hp > EPS) { ++alive; continue; }
            p.hp = 0; p.alive = false; p.velocity = {};
            p.cast = -1; p.cast_end = 0; p.rush_end = 0;
            p.rush_speed = 0; p.rush_target_speed = 0;
            auto& r = results_[p.seat];
            r.death_tick = tick_; r.death_phase = elapsed_ / DT;
        }
        for (auto& r : results_) if (!r.rank && r.death_tick >= 0) r.rank = alive + 1;
        if (alive <= 1) finish(false);
    }
    void finish(bool timeout) {
        finished_ = true;
        if (timeout) elapsed_ = 0;
        int winner = -1, winners = 0;
        for (const auto& p : players_) if (p.alive) {
            int rank = 1;
            for (const auto& q : players_) if (q.alive && q.hp > p.hp + EPS) ++rank;
            results_[p.seat].rank = rank;
        }
        for (const auto& p : players_) if (results_[p.seat].rank == 1) { winner = p.seat; ++winners; }
        emit("END", winners == 1 ? winner : -1, -1, -1, 0, 0, {}, {}, winners,
             timeout ? "timeout" : winners == 1 ? "last_alive" : "simultaneous");
    }
    void prune() {
        shots_.erase(std::remove_if(shots_.begin(), shots_.end(), [](const Shot& s) { return !s.live; }),
                     shots_.end());
        fields_.erase(std::remove_if(fields_.begin(), fields_.end(), [](const Field& f) { return !f.live; }),
                      fields_.end());
        mines_.erase(std::remove_if(mines_.begin(), mines_.end(), [&](const Mine& m) {
            return !m.live || (m.detonate_at < 0 && m.expire_tick <= tick_);
        }), mines_.end());
        runes_.erase(std::remove_if(runes_.begin(), runes_.end(), [&](const Rune& r) {
            return !r.live || !safe(r.pos);
        }), runes_.end());
    }
};

} // namespace warlock
#endif // WARLOCK_HPP