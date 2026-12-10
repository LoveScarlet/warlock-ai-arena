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
}
} // namespace warlock
#endif

#include <queue>
using namespace warlock;

namespace tactics {
constexpr int H = 40;
constexpr int MODELS = 8;
constexpr int PATH = 20;
constexpr int ANGLES = 32;
inline double length(Vec v) { return std::sqrt(norm2(v)); }
inline Vec normalized(Vec v) { double l=length(v); return l>1e-9 ? v/l : Vec{}; }
inline Vec perp(Vec v) { return {-v.y,v.x}; }
inline double clamp(double v,double a,double b) { return std::clamp(v,a,b); }
inline double sq(double x) { return x*x; }
inline double nearSegment2(Vec p, Vec a, Vec b) {
    Vec ab=b-a;
    return norm2(p-(a+ab*clamp(dot(p-a,ab)/std::max(1e-10,norm2(ab)),0,1)));
}
struct Forecast {
    std::array<std::array<Vec,H+1>,MODELS> model{};
    std::array<std::array<double,MODELS>,3> weight{};
};
struct Memory {
    std::array<Vec,64> inputs{};
    std::array<Vec,64> positions{};
    struct Example {Vec v,old,axis; double range=0,margin=0; bool rune=false;};
    std::array<Example,256> examples{};
    std::array<std::array<std::array<Vec,MODELS>,3>,64> past{};
    std::array<std::array<double,MODELS>,3> loss{};
    std::array<int,SKILL_COUNT> next{};
    int last=-1;
    Forecast future;
};
struct Hazard {
    Vec a,b;
    double radius,severity;
    int id;
};
struct Cast { double score=0; int skill=-1; Vec at; };

class Bot {
public:
    GameInfo info;
    Build loadout;
    Build choose_build(const GameInfo&) { return {ARCANE_LANCE,SHOCKWAVE,BOOMERANG}; }
    void init(const GameInfo& gi) {
        info=gi;
        loadout=gi.builds[gi.seat];
        for(int i=0;i<ANGLES;++i) dirs[i]=rotate({1,0},2*PI*i/ANGLES);
    }
private:
    std::array<Vec,ANGLES> dirs;
    std::array<Memory,MAX_PLAYERS> mem;
    std::array<std::vector<Hazard>,PATH> hazards;
    std::vector<int> enemies;
    const Obs* state=nullptr;
    Vec previous{}, home{}, chosenMove{};
    std::array<Vec,64> myPos{},myVel{};
    std::array<int,MAX_PLAYERS> castSince{}, lastCastSample{};
    std::array<double,MAX_PLAYERS> rangePref{};
    std::array<std::array<Vec,PATH>,MAX_PLAYERS> foePath{};
    std::array<std::array<double,4>,MAX_PLAYERS> leadError{};
    std::map<int,int> seen;
    struct Incoming {Vec start,aim; int skill,age; double confidence;};
    std::vector<Incoming> incoming;
    struct Navigation {
        int n=0,tick=-100,id=-1;
        double origin=0,step=.75;
        Vec target{};
        std::vector<float> cost;
        std::vector<unsigned char> open;
        Vec point(int index) const {return {origin+step*(index%n),origin+step*(index/n)};}
        int cell(Vec p) const {
            int x=std::clamp(int(std::lround((p.x-origin)/step)),0,n-1);
            int y=std::clamp(int(std::lround((p.y-origin)/step)),0,n-1);
            return y*n+x;
        }
        double distance(Vec p) const {
            if(cost.empty()) return length(p-target);
            int anchor=cell(p); double v=1e4;
            for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
                int i=anchor+y*n+x;
                if(i<0||i>=n*n||!open[i]) continue;
                v=std::min(v,cost[i]+length(p-point(i)));
            }
            return v>200?length(p-target)+2:std::max(length(p-target),v);
        }
    } runeNav, foeNav, homeNav, strategicNav;
    Vec strategicPoint{};
    int strategicTick=-100, strategicCount=-1;
    double strategicWeight=0, runeWeight=1;
    void strategy() {
        const auto& me=state->self();
        bool multi=enemies.size()>1;
        int tick=state->tick;
        if(!multi) {strategicWeight=0;return;}
        strategicWeight=1.60;
        if(tick-strategicTick<16&&strategicCount==int(enemies.size())) return;
        strategicCount=int(enemies.size());strategicTick=tick;
        double r=std::max(.01,state->radius-shrink*34);
        Vec best=me.pos;double high=-1e30;
        auto consider=[&](Vec p) {
            if(!info.map.open(p,BODY_R+.05)) return;
            double depthHere=depth(p,r,tick+30);
            double value=-.34*length(p-home)-.58*length(p-me.pos)-1.6*std::max(0.,4.0-depthHere)
                         -8.*std::max(0.,.65-depthHere)-.12*length(p-strategicPoint);
            double worst=0,total=0,offence=0;
            for(int e:enemies) {
                Vec rival=expected(e,9),away=p-rival;
                double dist=length(away);
                double nearest=1e5;
                for(int other:enemies) if(other!=e) nearest=std::min(nearest,length(rival-expected(other,8)));
                double attention=clamp(.52+(nearest-dist)/8.,.10,1.);
                Vec dir=normalized(away);
                double line=rayLength(rival,dir,.20,dist);
                double expos=line+.4>=dist?1.:has(e,MAGMA_ORB)?.62:.28;
                double reach=has(e,MAGMA_ORB)?16.:12.;
                double wall=rayLength(p,dir,BODY_R,reach);
                double landing=depth(p+dir*wall,r,tick+33);
                double lava=clamp(1.2-landing,0.,15.);
                double local=attention*expos*(clamp((17.-dist)/8.,0.,1.)*(5.+lava*1.32)
                                               +1.1*std::max(0.,7.-dist));
                worst=std::max(worst,local);total+=local;
                double hurt=clamp((85.-state->players[e].hp)/75.,0.,1.);
                offence=std::max(offence,(.20+.8*hurt)*std::max(0.,8.-std::abs(dist-6.5)));
            }
            value-=.84*worst+.34*total;
            value+=offence;
            if(!state->runes.empty()) value-=.57*runeWeight*std::min(23.,length(p-state->runes[0].pos));
            if(value>high){high=value;best=p;}
        };
        consider(home);consider(me.pos);consider(strategicPoint);
        for(int i=0;i<ANGLES;i+=2) {
            for(double scale:{.15,.32,.51,.70,.86}) consider(dirs[i]*(r*scale));
            for(double len:{2.,5.5,9.}) consider(me.pos+dirs[i]*len);
        }
        strategicPoint=best;
        nav(strategicNav,strategicPoint,0,16);
    }
    double meleeConfidence=0, availableDepth=0;
    double crowdScale=1, returnUrgency=0;
    struct ReturnBlade {int id=-1,stamp=-100; Vec line{},source{}; bool fixed=false;};
    ReturnBlade blade;
    std::array<double,MAX_PLAYERS> attention{};
    std::array<int,MAX_PLAYERS> attentionTick{};
    double bladeNeed=0;
    Vec lastSafe{};
    int huntTarget=-1;
    void nav(Navigation& g,Vec goal,int key,int interval) {
        if(g.tick+interval>state->tick&&g.id==key&&length(g.target-goal)<2.3) return;
        g.id=key;g.tick=state->tick;g.target=goal;
        if(!g.n) {
            int size=int(std::ceil((info.initial_ring+3)/g.step));
            g.n=2*size+1;g.origin=-size*g.step;g.open.resize(g.n*g.n);
            for(int i=0;i<g.n*g.n;++i) g.open[i]=info.map.open(g.point(i),BODY_R+.04);
        }
        g.cost.assign(g.n*g.n,1e4f);
        int at=g.cell(goal);
        if(!g.open[at]) {
            double best=1e6;
            for(int i=0;i<g.n*g.n;++i) if(g.open[i]&&norm2(g.point(i)-goal)<best){best=norm2(g.point(i)-goal);at=i;}
        }
        using Node=std::pair<float,int>;
        std::priority_queue<Node,std::vector<Node>,std::greater<Node>> q;
        g.cost[at]=float(length(g.point(at)-goal));q.emplace(g.cost[at],at);
        std::vector<float> penalty(g.n*g.n);
        for(int i=0;i<g.n*g.n;++i) if(g.open[i]) {
            double margin=depth(g.point(i),state->radius,state->tick+18);
            penalty[i]=float(1.0+clamp((.22-margin)*3.3,0.,7.5));
        }
        while(!q.empty()) {
            auto node=q.top();q.pop();int idx=node.second;
            if(node.first!=g.cost[idx]) continue;
            int x=idx%g.n,y=idx/g.n;
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                if(!dx&&!dy) continue;
                if(x+dx<0||x+dx>=g.n||y+dy<0||y+dy>=g.n) continue;
                int next=idx+dx+dy*g.n;
                if(!g.open[next]||(dx&&dy&&(!g.open[idx+dx]||!g.open[idx+dy*g.n]))) continue;
                float alt=float(node.first+(dx&&dy?1.4142:1.)*g.step*.5*(penalty[idx]+penalty[next]));
                if(alt<g.cost[next]){g.cost[next]=alt;q.emplace(alt,next);}
            }
        }
    }
    int focus=-1;
    double shrink=.02, lastRing=-1;
    bool has(int id,int s) const {
        const auto& b=info.builds[id];
        return std::find(b.begin(),b.end(),s)!=b.end();
    }
    // Approximate the signed depth in the intersection of the ring with the island union.
    double depth(Vec p, double radius, int tick) const {
        double d=radius-length(p);
        if(info.map.islands.empty()) return d;
        double land=-1e6;
        for(const auto& c:info.map.islands) land=std::max(land,c.radius-length(p-c.pos));
        if(tick<info.map.bridge_until) {
            const double x=std::abs(p.x)-info.map.bridge_length, y=std::abs(p.y)-info.map.bridge_width;
            double edge=-length({std::max(x,0.),std::max(y,0.)})-std::min(std::max(x,y),0.);
            land=std::max(land,edge);
        }
        return std::min(d,land);
    }
    // Slide a short displacement along circles, projecting residual velocity onto the tangent.
    Vec travel(Vec p,Vec delta,Vec& impulse) const {
        Vec q=p+delta;
        double b=info.map.bound-BODY_R;
        q.x=clamp(q.x,-b,b); q.y=clamp(q.y,-b,b);
        for(const auto& w:info.map.walls) {
            Vec off=q-w.pos;
            double r=w.radius+BODY_R+.00001;
            if(norm2(off)>=r*r) continue;
            Vec normal=normalized(off);
            if(norm2(normal)<.1) normal=normalized(p-w.pos);
            q=w.pos+normal*r;
            impulse=physics::along_wall(impulse,normal);
        }
        return q;
    }
    double friction(Vec p) const {
        return info.map.friction(p,state->radius,info.initial_ring,state->tick);
    }
    int bucket(int ticks) const { return ticks<=10?0:(ticks<=20?1:2); }
    void forecast(const PlayerView& e) {
        auto& m=mem[e.seat];
        int t=e.sample_tick, gap=state->tick-t;
        Vec input=limit(e.velocity-e.knockback,RUN_V);
        m.inputs[t%64]=input; m.positions[t%64]=e.pos;
        const std::array<int,3> check={8,16,27};
        if(t!=m.last) {
            for(int h=0;h<3;++h) if(t>=check[h]) {
                auto& pred=m.past[(t-check[h])%64][h];
                for(int k=0;k<MODELS;++k) {
                    double err=std::min(10.,length(pred[k]-e.pos));
                    m.loss[h][k]=.962*m.loss[h][k]+.038*err;
                }
            }
        }
        m.last=t;
        Vec mean{}; int samples=std::min(t+1,9);
        for(int j=0;j<samples;++j) mean+=m.inputs[(t-j)%64];
        mean=mean/samples;
        Vec older=m.inputs[(t-std::min(t,5))%64];
        double turn=clamp(std::atan2(dot(input,perp(older)),dot(input,older))*.2,-.105,.105);
        if(length(input)<1||length(older)<1) turn=0;
        Vec axis=normalized(state->self().pos-e.pos);
        auto into=[&](Vec v,Vec a){return Vec{dot(v,a),dot(v,perp(a))};};
        Memory::Example x{input,older,axis,length(state->self().pos-e.pos),depth(e.pos,state->radius,state->tick),!state->runes.empty()};
        m.examples[t%256]=x;
        int similar=-1; double nearest=1e20;
        Vec local=into(input,axis),oldLocal=into(older,axis);
        for(int past=std::max(0,t-247);past+H+DELAY<t;past+=2) {
            auto& ex=m.examples[past%256];
            double diff=.62*norm2(local-into(ex.v,ex.axis))+.16*norm2(oldLocal-into(ex.old,ex.axis))
                          +.11*sq(x.range-ex.range)+.11*sq(x.margin-ex.margin)
                          +(x.rune!=ex.rune?4.:0.)+.002*(t-past);
            if(diff<nearest){nearest=diff;similar=past;}
        }
        std::array<double,MODELS> prior{.25,.12,.16,.09,.07,.08,.13,.10};
        for(int h=0;h<3;++h) {
            double sum=0;
            for(int k=0;k<MODELS;++k) {
                double w=prior[k]*std::exp(-m.loss[h][k]*(h==0?2.8:h==1?1.8:1.35));
                m.future.weight[h][k]=w; sum+=w;
            }
            for(auto& w:m.future.weight[h]) w/=sum;
        }
        for(int k=0;k<MODELS;++k) {
            Vec pos=e.pos, kb=e.knockback, steer=input, pull{};
            if(norm2(kb)>25||e.cast>=0||e.slow_end>t) steer=normalized(input)*RUN_V;
            double damp=1;
            Vec rotated=steer;
            for(int j=0;j<=H+gap;++j) {
                for(int h=0;h<3;++h) if(j==check[h]) m.past[t%64][h][k]=pos;
                if(j>=gap) m.future.model[k][j-gap]=pos;
                if(j==H+gap) break;
                Vec v=steer;
                if(k==1) {v=mean*damp;damp*=.935;}
                if(k==2) {v=rotated;rotated=rotate(rotated,turn);}
                if(k==3) {
                    Vec go=normalized(home-pos);
                    if(!state->runes.empty()) go=normalized(state->runes.front().pos-pos);
                    double u=clamp(j/18.,0,.8); v=steer*(1-u)+go*(RUN_V*u);
                }
                if(k==4) v=steer*(j<6?1.:j<13?0.:-.75);
                if(k==5) v=Vec{};
                if(k==6 && similar>=0 && nearest<15) {
                    auto& ex=m.examples[similar%256];
                    Vec next=into(m.examples[(similar+j)%256].v,ex.axis);
                    v=axis*next.x+perp(axis)*next.y;
                }
                if(k==7) {
                    Vec a=normalized(state->self().pos-pos);
                    v=a*local.x+perp(a)*local.y;
                    if(depth(pos,state->radius,state->tick+j)<.7) v=normalized(home-pos)*RUN_V;
                }
                double rate=norm2(kb)>25?.30:1.;
                if(e.slow_end>t+j) rate*=.30;
                if(e.cast>=0&&j<2) rate=std::min(rate,.50);
                Vec force{};
                for(const auto& f:state->fields) if(f.owner!=e.seat&&f.end_tick>t+j&&norm2(f.pos-pos)<sq(f.radius+BODY_R)) {force=normalized(f.pos-pos)*11.5;break;}
                if(norm2(force)>.1) pull=limit(pull+force*DT,5.5); else pull={};
                double drag=friction(pos);
                pos=travel(pos,(v*rate+kb+pull)*DT,kb); kb=kb*drag;
            }
        }
    }
    Vec expected(int id,int t) const {
        t=std::clamp(t,0,H);
        const auto& f=mem[id].future; Vec p;
        for(int k=0;k<MODELS;++k) p+=f.model[k][t]*f.weight[bucket(t+DELAY)][k];
        return p;
    }
    bool ready(int s) const {
        return has(info.seat,s)&&state->self().cd_end[s]<=state->tick;
    }
    double rayLength(Vec p,Vec unitDir,double radius,double range) const {
        for(const auto& w:info.map.walls) {
            Vec off=p-w.pos;
            const double r=w.radius+radius;
            if(norm2(off)<=r*r && dot(off,unitDir)>=0) continue;
            range=std::min(range,physics::contact(off,unitDir,r,range));
        }
        return range;
    }
    void makeHazards() {
        for(auto& layer:hazards) layer.clear();
        int tick=state->tick;
        const auto& me=state->self();
        for(int id:enemies) {
            const auto& e=state->players[id];
            if(e.cast<0) lastCastSample[id]=-1;
            else if(lastCastSample[id]<0||e.sample_tick==0) {
                castSince[id]=e.sample_tick;lastCastSample[id]=e.sample_tick;
                int start=e.sample_tick;
                Vec src=e.pos;
                int modelTick=std::max(0,start-DELAY);
                Vec p=myPos[modelTick%64],v=myVel[modelTick%64];
                double dist=length(src-p);
                // A new hostile windup is visible before its projectile. Consider likely locked angles.
                for(int s:info.builds[id]) {
                    if((!SKILLS[s].power&&s!=LIGHTNING&&s!=RUSH)||mem[id].next[s]>start+2||s==ARCANE_LANCE) continue;
                    double lead=.05*(DELAY+SKILLS[s].windup)+(s==LIGHTNING?.30:dist/std::max(1.,SKILLS[s].speed));
                    int model=0;
                    for(int k=1;k<4;++k) if(leadError[id][k]<leadError[id][model]) model=k;
                    double factor=(model==0?.75:model==1?0.:model==2?1.15:.38);
                    Vec aim=normalized(p+limit(v*lead*factor,7.)-src);
                    incoming.push_back({src,aim,s,start,.60});
                }
            }
        }
        incoming.erase(std::remove_if(incoming.begin(),incoming.end(),[&](const Incoming& a){return tick-a.age>20;}),incoming.end());
        for(const auto& a:incoming) {
            const auto& s=SKILLS[a.skill];
            int age=tick-a.age-s.windup;
            if(age>=DELAY+1&&a.skill!=LIGHTNING&&a.skill!=RUSH) continue;
            double ray=s.range;
            if(a.skill!=MAGMA_ORB) ray=rayLength(a.start,a.aim,s.radius,s.range);
            for(int j=0;j<PATH;++j) {
                int time=age+j;
                if(a.skill==LIGHTNING) {
                    if(time==6) hazards[j].push_back({a.start,a.start+a.aim*ray,.92,19,-1});
                    continue;
                }
                double d=time*DT*s.speed;
                if(time<0||d>ray) continue;
                double end=std::min(ray,d+s.speed*DT);
                hazards[j].push_back({a.start+a.aim*d,a.start+a.aim*end,s.radius+.57,(s.damage+.65*s.knockback)*a.confidence,-1});
            }
        }
        bladeNeed=0;
        for(const auto& b:state->projectiles) {
            if(b.owner==me.seat && b.skill==BOOMERANG) {
                if(b.id!=blade.id){blade={};blade.id=b.id;}
                double speed=length(b.velocity);
                if(speed>14) blade.line=normalized(b.velocity)*-1.;
                if(speed<.2){blade.fixed=true;blade.source=b.pos;blade.stamp=tick;}
                if(blade.fixed&&speed<14) {
                    if(speed>1.){blade.source=b.pos;blade.line=normalized(b.velocity);blade.stamp=tick;}
                    if(me.cd_end[BOOMERANG]>tick+12) bladeNeed=clamp((me.cd_end[BOOMERANG]-tick-10)/48.,0.,1.);
                }
            }
            if(info.teams[b.owner]==me.team) continue;
            if(b.skill==BOOMERANG&&length(b.velocity)<15) continue;
            auto& cd=mem[b.owner].next[b.skill];
            if(!b.reflected) {
                int age=std::max(0,int((SKILLS[b.skill].range-b.remaining)/std::max(1.,SKILLS[b.skill].speed)/DT+.5));
                int start=b.sample_tick-1-age-SKILLS[b.skill].windup;
                cd=std::max(cd,start+SKILLS[b.skill].cooldown);
                if(!seen.count(b.id)&&age<=2&&start>=0&&b.skill!=ARCANE_LANCE) {
                    seen.emplace(b.id,start);
                    Vec dir=normalized(b.velocity),src=b.pos-dir*SKILLS[b.skill].speed*DT*(age+1);
                    int old=std::max(0,start-DELAY);
                    Vec p=myPos[old%64],v=myVel[old%64];
                    double d=length(p-src);
                    double lead=(DELAY+SKILLS[b.skill].windup)*DT+d/SKILLS[b.skill].speed;
                    double meError=length((p-src)-dir*clamp(dot(p-src,dir),0.,b.remaining+3));
                    double otherError=30.;
                    for(int oid:enemies) if(oid!=b.owner) {
                        Vec op=expected(oid,0)-src;
                        otherError=std::min(otherError,length(op-dir*clamp(dot(op,dir),0.,b.remaining+3)));
                    }
                    double targetMe=clamp(.5+(otherError-meError)*.18,0.,1.);
                    attention[b.owner]=.40*attention[b.owner]+.60*targetMe;
                    attentionTick[b.owner]=tick;
                    const double factors[]={.75,0.,1.15,.38};
                    for(int k=0;k<4;++k) {
                        Vec offset=p+limit(v*(lead*factors[k]),7.)-src;
                        double miss=length(offset-dir*dot(offset,dir));
                        leadError[b.owner][k]=.84*leadError[b.owner][k]+.16*std::min(5.,miss);
                    }
                }
            }
            Vec p=b.pos,v=b.velocity;
            double left=b.remaining;
            for(int j=b.sample_tick-tick;j<PATH && left>.001;++j) {
                if(b.skill==ARCANE_LANCE&&!b.reflected) {
                    Vec dest=me.pos+previous*(RUN_V*DT*std::max(0,j));
                    double closest=norm2(dest-p);
                    for(int e:enemies) if(e!=b.owner) {
                        Vec ep=expected(e,std::max(j,0));
                        if(norm2(ep-p)<closest){closest=norm2(ep-p);dest=ep;}
                    }
                    v=normalized(dest-p)*SKILLS[b.skill].speed;
                }
                double speed=length(v); if(speed<.01) break;
                Vec dir=v/speed; double step=std::min(left,speed*DT);
                Vec end=p+dir*step; Vec normal{}; double stop=step+.01;
                if(b.skill!=MAGMA_ORB) for(auto& w:info.map.walls) {
                    const Vec off=p-w.pos; double r=w.radius+b.radius;
                    if(norm2(off)<=r*r+EPS&&dot(off,dir)>=0) continue;
                    double c=physics::contact(off,dir,r,step);
                    if(c<stop){stop=c;normal=normalized(off+dir*c);}
                }
                bool wall=stop<=step;
                if(wall) end=p+dir*stop;
                double severity=.9*b.damage+.62*b.knockback;
                if(b.skill==HOOK||b.skill==FROSTBOLT) severity+=15;
                if(b.skill==SWAP) severity+=10;
                if(j>=0&&norm2(p-me.pos)<sq(18.0+j*.3))
                    hazards[j].push_back({p,end,b.radius+BODY_R+.06,severity,b.id});
                if((wall||left<=step+EPS)&&b.skill==FROSTBOLT&&j>=0)
                    hazards[j].push_back({end,end,2.2+BODY_R,severity,b.id});
                left-=step;
                if(wall) {
                    if(b.skill!=FIREBALL) break;
                    v=(v-normal*(2*dot(v,normal)));
                    p=end+normal*.0001+normalized(v)*(step-stop);
                } else p=end;
            }
        }
    }
    Vec findHome() const {
        const auto& me=state->self();
        Vec best{}; double value=-1e20;
        auto consider=[&](Vec p) {
            if(!info.map.open(p)) return;
            double d=depth(p,std::max(0.,state->radius-.45),state->tick+20);
            double v=1.05*std::min(d,4.5)+.25*d-.14*length(p)-.075*length(p-me.pos);
            if(v>value){value=v;best=p;}
        };
        consider({});
        for(auto& c:info.map.islands) {
            consider(c.pos);
            for(int j=1;j<=8;++j) consider(c.pos*(1-j/8.));
        }
        if(value<-1) for(int i=0;i<ANGLES;i+=2) for(double r:{1.,2.5,5.,8.}) consider(dirs[i]*r);
        return best;
    }
    double hazardCost(Vec a,Vec b,int j,bool armor) const {
        double cost=0;
        for(const auto& h:hazards[j]) {
            Vec start=h.a-a, delta=(h.b-b)-start;
            double u=clamp(-dot(start,delta)/std::max(1e-12,norm2(delta)),0,1);
            double dist=length(start+delta*u);
            double close=h.radius-dist;
            if(close<-.70) continue;
            double risk=close>=0 ? 1+.25*std::min(.5,close):
                                  .55*sq(1+close/.70);
            cost=std::max(cost,h.severity*risk*(armor?.52:1.));
        }
        return cost;
    }
    double terrainScore(Vec p,int j) const {
        double r=std::max(.0,state->radius-shrink*j);
        double d=depth(p,r,state->tick+j);
        return -3.25*std::max(0.,std::min(3.4,availableDepth)-d)-8.1*std::max(0.,std::min(.75,availableDepth)-d)
               -.52*length(p-home) - .43*length(p) - returnUrgency*homeNav.distance(p)
               - .75*std::max(0.,std::min(8.,r*.60)-d);
    }
    double positional(Vec p,int j) const {
        double v=terrainScore(p,j);
        const auto& me=state->self();
        for(int e:enemies) {
            auto& q=state->players[e];
            Vec ep=foePath[e][std::min(j,PATH-1)];
            double dist=length(ep-p);
            double safeRange=rangePref[e];
            double close=std::max(0.,safeRange-dist);
            double gaze=clamp(1.-(state->tick-attentionTick[e])/75.,0.,1.);
            double pressure=1.+(attention[e]-.50)*gaze*.8;
            v-=close*(enemies.size()>1?1.55*crowdScale*pressure:1.35);
            if(e==focus && enemies.size()==1) v-=1.24*std::max(0.,dist-safeRange-2.6);
            Vec attackDir=normalized(p-ep);
            if(dist<18.5) {
                double push=has(e,MAGMA_ORB)?15.5:11.6;
                if(has(e,SHOCKWAVE)&&dist<4.8) push=17;
                Vec dest=p+attackDir*push;
                double impact=rayLength(p,attackDir,BODY_R,push);
                if(impact<push) dest=p+attackDir*impact;
                double landing=depth(dest,state->radius,state->tick+18);
                v-=(enemies.size()>1?.55:.9)*std::min(10.,std::max(0.,.5-landing))*clamp((20-dist)/10,.35,1.);
                if(enemies.size()>1) {
                    double nearby=1e6;
                    for(int other:enemies) if(other!=e) nearby=std::min(nearby,length(foePath[other][std::min(j,PATH-1)]-ep));
                    v-=.52*crowdScale*std::max(0.,std::min(nearby+1.,15.)-dist);
                }
            }
            if(q.hp<25&&e==focus&&dist>11) v-=.22*std::min(dist-11,7.);
        }
        if(!state->runes.empty()) {
            double missing=MAX_HP-me.hp;
            double dist=runeNav.distance(p);
            double bonus=clamp((depth(state->runes[0].pos,state->radius,state->tick+25)+.4)/2.,.35,1.);
            v-=runeWeight*std::min(30.,dist)*(.85+std::min(30.,missing)*.064)*bonus;
        }
        if(strategicWeight>0) v-=strategicWeight*strategicNav.distance(p);
        if(bladeNeed>.01) {
            double along=dot(p-blade.source,blade.line);
            if(along>=-.4&&along<14.2) {
                double time=std::max(0.,j-(state->tick==blade.stamp?2.:0.))*DT;
                double dist=length(p-(blade.source+blade.line*(10.5*time)));
                v+=bladeNeed*2.5*clamp(1.4-dist*.28,0.,1.4);
            }
        }
        if(huntTarget>=0 && meleeConfidence>0) {
            Vec enemy=foePath[huntTarget][std::min(PATH-1,j)];
            double dist=length(p-enemy);
            double navDist=foeNav.distance(p);
            v-=meleeConfidence*(1.40*std::max(0.,std::min(navDist,25.)-2.3)+.52*dist);
            Vec attackDir=normalized(enemy-p);
            v+=meleeConfidence*clamp(dot(attackDir,normalized(enemy-home))*2.0,-2.,2.);
        }
        return v;
    }
    struct Route {double score; double danger; Vec end;};
    Route route(Vec dir,Vec at,Vec kb,int start=0) const {
        const auto& me=state->self();
        double score=0, incurred=0,peak=0, extras=0;
        double f=friction(at); Vec pull{};
        int tick=state->tick;
        for(int j=0;j<PATH;++j) {
            double speed=norm2(kb)>25?RUN_V*.30:RUN_V;
            if(tick+j<me.slow_end) speed*=.30;
            if(me.cast>=0&&me.cast!=FIRE_BARRAGE&&tick+j<me.cast_end) speed=std::min(speed,2.5);
            Vec vel=dir*speed+kb, from=at;
            for(const auto& field:state->fields) if(field.owner!=me.seat&&tick+j<field.end_tick) {
                if(norm2(at-field.pos)<sq(field.radius+BODY_R)) {
                    pull=limit(pull+normalized(field.pos-at)*.575,5.5);
                    vel+=pull; extras+=.30;
                    if(tick+j+1==field.end_tick&&norm2(at-field.pos)<sq(1.75)) extras+=25;
                }else pull={};
            }
            at=travel(at,vel*DT,kb); kb=kb*f;
            double hazard=hazardCost(from,at,j,me.armor_end>tick+j);
            for(const auto& w:state->warnings) if(w.skill==METEOR && w.fire_tick==tick+j) {
                double d=length(from-w.pos);
                if(d<3.45) hazard+= (w.owner==me.seat?17:70)*clamp((3.45-d)*2,0,1);
            }
            for(const auto& m:state->mines) if(m.owner!=me.seat&&m.detonate_at>=tick+j&&m.detonate_at<tick+j+1.001&&norm2(at-m.pos)<sq(2.9)) hazard+=44;
            if(j>=start&&me.shield_end<=tick+j) {
                hazard*=1.-.023*j; peak=std::max(peak,hazard); incurred+=hazard*.14;
            }
            if(j==5||j==12||j==PATH-1) {
                double weight=j==5?.22:(j==12?.33:.45);
                score+=weight*positional(at,j+1); f=friction(at);
            }
        }
        return {score-peak-incurred-extras,peak+incurred+extras,at};
    }
    Vec movement(Route& bestRoute) {
        const auto& me=state->self();
        Vec best{}; bestRoute.score=-1e20;
        Vec toward=normalized(expected(focus,0)-me.pos);
        int phase=(state->tick+info.seat*23)/13;
        double orbit=(phase%2?1.:-1.);
        for(int i=0;i<=ANGLES;++i) {
            Vec d=i==ANGLES?Vec{}:dirs[i];
            Route r=route(d,me.pos,me.knockback);
            double style=.36*dot(previous,d)+.8*orbit*dot(perp(toward),d);
            style+=1.0*std::abs(dot(perp(toward),d));
            int old=std::max(0,state->tick-DELAY-3);
            Vec p=myPos[old%64], v=myVel[old%64];
            Vec extrap=p+limit(v*.70,4.5);
            double surprise=length(r.end-extrap);
            style+=.55*std::min(surprise,6.);
            if(i==ANGLES) style-=.6;
            if(depth(me.pos,state->radius,state->tick+10)<.2) style*=.15;
            r.score+=style;
            if(r.score>bestRoute.score){best=d;bestRoute=r;}
        }
        return best;
    }
    Cast lance() const {
        const auto& me=state->self();
        const auto& f=mem[focus].future;
        Vec launch=origin(ARCANE_LANCE);
        double score=0.;
        for(int k=0;k<MODELS;++k) {
            Vec p=launch;
            double weight=f.weight[1][k];
            for(int j=5;j<35;++j) {
                int nearest=-1;double near=1e10;
                for(int id:enemies) {
                    double dist=norm2(mem[id].future.model[k][j]-p);
                    if(dist<near){near=dist;nearest=id;}
                }
                if(nearest<0) break;
                Vec q=mem[nearest].future.model[k][j],next=mem[nearest].future.model[k][j+1];
                Vec dir=normalized(q-p);
                double step=rayLength(p,dir,SKILLS[ARCANE_LANCE].radius,8*DT);
                Vec end=p+dir*step;
                if(nearSegment2({},q-p,next-end)<sq(.74)) {
                    double value=22.+pushValue(next,dir,28)+4.3;
                    if(state->players[nearest].shield_end>state->tick+j) value*=.08;
                    else if(has(nearest,SHIELD)&&j>9) value*=.81;
                    score+=weight*value*(1.-.009*(j-5));
                    break;
                }
                if(step<8*DT-EPS) break;
                p=end;
            }
        }
        return {score,ARCANE_LANCE,me.pos+normalized(expected(focus,5)-me.pos)*12.};
    }
    Cast rushCast(const Route& path) const {
        const auto& me=state->self();
        Vec from=origin(RUSH);
        double before=positional(path.end,PATH-1);
        Cast best;
        for(int i=0;i<ANGLES+int(enemies.size());++i) {
            Vec dir=i<ANGLES?dirs[i]:normalized(expected(enemies[i-ANGLES],6)-from);
            Vec pos=from,kb=me.knockback*.78;
            double hit=0, approach=0, crossed=0;
            for(int j=0;j<6;++j) {
                Vec want=(dir*16.+kb)*DT;
                Vec next=travel(pos,want,kb);
                for(int e:enemies) {
                    const auto& f=mem[e].future;
                    double prob=0;
                    for(int k=0;k<MODELS;++k) {
                        Vec a=f.model[k][j+2]-pos, b=f.model[k][j+3]-next;
                        double d=std::sqrt(nearSegment2({},a,b));
                        prob+=f.weight[0][k]*clamp((1.50-d)/.64,0.,1.);
                    }
                    if(prob>.10) {
                        Vec target=expected(e,j+3);
                        double power=state->players[e].shield_end>state->tick+j+2?16.:36.;
                        double value=prob*(16.+pushValue(target,dir,power));
                        hit=std::max(hit,value);
                    }
                }
                if(depth(next,state->radius,state->tick+j)<0) crossed+=.95;
                if(norm2(next-pos-want)>.015){pos=next;break;}
                pos=next;kb=kb*friction(pos);
                if(hit>19) break;
            }
            double safety=terrainScore(pos,10)-terrainScore(path.end,19);
            if(!state->runes.empty()) {
                double pickup=length(state->runes[0].pos-pos);
                if(pickup<1.32&&length(state->runes[0].pos-me.pos)>2.1) approach+=8+std::min(24.,MAX_HP-me.hp);
            }
            double progress=positional(pos,10)-before;
            double escape=std::max(0.,safety)*1.85+std::min(14.,path.danger*.43);
            double value=hit+escape+approach+clamp(progress*.63,-7.,9.)-8.-crossed
                         -2.5*std::max(0.,-depth(pos,state->radius,state->tick+8));
            if(hit<9 && approach<6 && depth(me.pos,state->radius,state->tick+7)>0) value-=17.;
            if(hit<6 && safety<2.4 && approach<6) value-=13.;
            if(value>std::max(6.,best.score)) best={value,RUSH,me.pos+dir*10.};
        }
        return best;
    }
    double launchOriginTime(int skill) const {return SKILLS[skill].windup*DT;}
    Vec origin(int s) const {
        const auto& me=state->self(); Vec kb=me.knockback;
        return travel(me.pos,(chosenMove*(norm2(kb)>25?1.5:2.5)+kb*.86)*launchOriginTime(s),kb);
    }
    double pushValue(Vec p,Vec dir,double impulse) const {
        double a=depth(p,state->radius,state->tick+10);
        Vec kb=dir*impulse, end=p;
        for(int j=0;j<9;++j){end=travel(end,kb*(2*DT),kb);kb=kb*.78;}
        double b=depth(end,state->radius,state->tick+25);
        return clamp((std::max(0.,1.6-b)-std::max(0.,.8-a))*4.4,-22.,66.);
    }
    Cast attack(int skill,int id) const {
        const auto& f=mem[id].future;
        const auto& me=state->self(); auto& sk=SKILLS[skill];
        int tick=state->tick;
        Vec launch=origin(skill), central=expected(id,10);
        bool area=skill==METEOR||skill==GRAVITY||skill==FIRE_MINE;
        double flight=skill==LIGHTNING?9:skill==METEOR?23:skill==GRAVITY?11:
                      skill==FIRE_MINE?15:sk.windup+length(central-launch)/std::max(1.,sk.speed)/DT;
        int h=std::clamp(int(flight+.5),0,H); central=expected(id,h);
        if(!area&&sk.speed>0) {
            h=std::clamp(int(sk.windup+length(central-launch)/sk.speed/DT+.5),1,H);
            central=expected(id,h);
        }
        if(length(central-launch)>sk.range+(area?sk.radius+3.:2.7)) return {};
        Cast best;
        for(int candidate=-1;candidate<MODELS+4;++candidate) {
            Vec aim=central;
            if(candidate>=0&&candidate<MODELS) aim=f.model[candidate][h];
            if(candidate>=MODELS) {
                Vec radial=normalized(central);
                const Vec shift=candidate==MODELS?radial*-1.:candidate==MODELS+1?radial:
                                candidate==MODELS+2?perp(radial):perp(radial)*-1.;
                aim+=shift*(area?1.35:.58);
            }
            Vec dir=normalized(aim-launch);
            if(norm2(dir)<.1) dir=normalized(central-me.pos);
            Vec center=me.pos+limit(aim-me.pos,sk.range);
            if(skill==FIRE_MINE&&!info.map.open(center,0)) continue;
            double ray=sk.range;
            if(!area&&skill!=MAGMA_ORB) ray=rayLength(launch,dir,skill==LIGHTNING?0:sk.radius,ray);
            double total=0;
            for(int e:enemies) {
                if(e!=id&&!area&&skill!=LIGHTNING) continue;
                auto& foe=state->players[e]; auto& g=mem[e].future;
                Vec mean=expected(e,h);
                if(e!=id&&area&&length(mean-center)>9) continue;
                double prob=0, weightedDamage=0;
                for(int k=0;k<MODELS;++k) {
                    Vec loc=g.model[k][h];
                    double d;
                    if(area) d=length(loc-center);
                    else {
                        const double along=dot(loc-launch,dir);
                        if(along<-.5||along>ray+.55) continue;
                        if(sk.speed>0) {
                            int step=std::clamp(int(sk.windup+along/sk.speed/DT+.5),1,H);
                            loc=g.model[k][step];
                        }
                        d=std::sqrt(nearSegment2(loc,launch,launch+dir*ray));
                    }
                    double r=sk.radius+BODY_R;
                    if(skill==FIRE_MINE) r=1.7;
                    if(skill==FIRE_BARRAGE) r+=.085*length(loc-launch);
                    double blur=area?.85:.30+.019*h;
                    double p=clamp(.5+(r-d)/(2*blur),0.,1.);
                    double w=g.weight[bucket(h+DELAY)][k];
                    prob+=p*w;
                    weightedDamage+=p*w*(skill==METEOR?1.-.35*std::min(1.,d/2.5):1.);
                }
                if(prob<.001) continue;
                Vec push=area?normalized(mean-center):dir;
                if(skill==HOOK) push=dir*-1;
                double impulse=sk.knockback;
                if(skill==GRAVITY) impulse=0;
                double value=weightedDamage*sk.damage+prob*(pushValue(mean,push,impulse)+.17*impulse);
                if(skill==GRAVITY) {
                    value=prob*(25+(ready(METEOR)||me.cd_end[METEOR]<tick+35?14:0)
                                +std::max(0.,3.5-depth(center,state->radius,tick))*1.25);
                    for(const auto& q:state->fields) if(q.owner==me.seat&&norm2(q.pos-center)<16) value*=.70;
                }
                if(skill==FROSTBOLT) value+=prob*15;
                if(skill==HOOK) value+=prob*10;
                if(skill==FIRE_BARRAGE) value*=1.55;
                if(skill==FIRE_MINE) value*=.83;
                if(foe.armor_end>tick+h) value*=.58;
                if(foe.shield_end>tick+h) value*=sk.power?.05:.69;
                if(sk.power&&has(e,SHIELD)&&h>DELAY+4&&foe.shield_end<=tick) value*=.82;
                if(foe.hp<=sk.damage+1) value*=1.2;
                if(enemies.size()>1&&e==focus) value*=1.10;
                total+=value;
            }
            if(skill==METEOR) {
                Vec own=me.pos+chosenMove*(DT*RUN_V*15)+me.knockback*.23;
                if(length(own-center)<3.8) total-=8;
            }
            if(total>best.score) best={total,skill,area?center:me.pos+dir*25};
        }
        return best;
    }
public:
    Action decide(const Obs& obs) {
        state=&obs; const auto& me=obs.self();
        if(!me.alive) return {};
        if(lastRing>=0) shrink=clamp(lastRing-obs.radius,0,.05);
        lastRing=obs.radius;
        home=findHome(); enemies.clear();focus=-1;
        double top=-1e20;
        for(const auto& p:obs.players) if(p.alive&&p.team!=me.team) {
            enemies.push_back(p.seat); forecast(p);
            double threat=-length(expected(p.seat,0)-me.pos)-.015*p.hp;
            if(threat>top){top=threat;focus=p.seat;}
        }
        if(focus<0) return {};
        myPos[obs.tick%64]=me.pos; myVel[obs.tick%64]=me.velocity;
        for(int e:enemies) {
            for(int j=0;j<PATH;++j) foePath[e][j]=expected(e,j);
            rangePref[e]=has(me.seat,SHOCKWAVE)||has(me.seat,RUSH)?2.0:has(me.seat,ARCANE_LANCE)?6.3:12.2;
            if(enemies.size()>1) rangePref[e]=std::max(11.5,rangePref[e])+1.;
        }
        bool melee=has(me.seat,SHOCKWAVE)||has(me.seat,RUSH);
        huntTarget=-1;meleeConfidence=0;
        if(!obs.runes.empty()) nav(runeNav,obs.runes.front().pos,obs.runes.front().id,65);
        availableDepth=std::max(0.,depth(home,obs.radius,obs.tick+16));
        double currentDepth=depth(me.pos,obs.radius,obs.tick+15);
        crowdScale=clamp((obs.radius-3.)/12.,.06,1.);
        returnUrgency=clamp((4.7-currentDepth)*.68,0.,3.4);
        if(returnUrgency>.01) nav(homeNav,home,0,42);
        if(melee) {
            double best=-1e9;
            for(int e:enemies) {
                Vec ep=expected(e,4);
                double near=length(ep-me.pos);
                double merit=-near+.035*(MAX_HP-obs.players[e].hp)+.6*std::max(0.,5.-depth(ep,obs.radius,obs.tick));
                if(merit>best){best=merit;huntTarget=e;}
            }
            int next=std::min(has(me.seat,RUSH)?me.cd_end[RUSH]:99999,has(me.seat,SHOCKWAVE)?me.cd_end[SHOCKWAVE]:99999);
            double duel=clamp(1.0-(next-obs.tick-7)/80.,.20,1.);
            if(enemies.size()==1) {
                meleeConfidence=.12*duel;
                rangePref[huntTarget]=2.+1.7*(1.-duel);
            } else {
                double near=length(expected(huntTarget,0)-me.pos);
                double risk=0;for(int e:enemies) if(e!=huntTarget) risk+=clamp((13.-length(expected(e,0)-me.pos))/8.,0.,1.);
                double finish=clamp((82.-obs.players[huntTarget].hp)/55.,0.,1.);
                meleeConfidence=duel*clamp(.37+finish*.65-risk*.43-(near-8.)*.05+(1.-crowdScale)*.95,0.,1.);
                for(int e:enemies) rangePref[e]=(e==huntTarget?12.-10.*meleeConfidence:12.);
            }
            if(meleeConfidence>.02) nav(foeNav,expected(huntTarget,7),huntTarget,21);
            else meleeConfidence=0;
        }
        if(info.map.bridge_until>obs.tick && std::abs(me.pos.y)<info.map.bridge_width+.4
            && std::abs(me.pos.x)<info.map.bridge_length+2.) returnUrgency*=.25;
        runeWeight=1.;
        if(!obs.runes.empty()) {
            Vec r=obs.runes.front().pos;
            double own=runeNav.distance(me.pos);
            double contest=1e3;
            for(int e:enemies) {
                double gap=length(expected(e,4)-r);
                Vec motion=expected(e,10)-expected(e,0);
                if(dot(normalized(motion),normalized(r-expected(e,0)))<.25) gap+=3.5;
                contest=std::min(contest,gap);
            }
            runeWeight=clamp(1.10+(contest-own)*.085,.25,1.35);
        }
        strategy();
        makeHazards(); Route path; chosenMove=movement(path);
        Action act{chosenMove,-1,{},0};
        previous=chosenMove;
        if(ready(SHIELD)&&path.danger>7) {act.skill=SHIELD;act.target=me.pos;return act;}
        if(me.cast==DRAIN){act.move={};return act;}
        if(me.cast>=0||me.rush_end>obs.tick||me.gcd_end>obs.tick) return act;
        Cast best;
        if(ready(RUSH)) {
            best=rushCast(path);
            for(int e:enemies) {
                Vec target=expected(e,6), dir=normalized(target-me.pos);
                double distance=length(target-me.pos);
                if(distance>5.5||distance<.2) continue;
                double clear=rayLength(me.pos,dir,BODY_R,std::max(.01,distance-.90));
                if(clear+.94<distance) continue;
                double v=17.+pushValue(target,dir,36.);
                if(obs.players[e].shield_end>obs.tick+5) v*=.63;
                if(v>best.score) best={v,RUSH,me.pos+dir*10.};
            }
        }
        for(int s:loadout) {
            if(!ready(s)||s==RUSH) continue;
            if(s==TELEPORT||s==WIND_STEP) {
                for(int i=0;i<ANGLES;i+=2) {
                    Vec target=me.pos+dirs[i]*SKILLS[s].range;
                    Vec land=physics::blink_landing(info.map,me.pos,target,SKILLS[s].range);
                    if(length(land-me.pos)<1) continue;
                    Vec kb=me.knockback*.40, slide=land;
                    for(int j=0;j<7;++j) {slide=travel(slide,kb*DT,kb); kb=kb*.88;}
                    double gain=positional(slide,10)-positional(path.end,18);
                    double value=gain*3.4 + path.danger*.7 - 12.;
                    if(depth(slide,obs.radius,obs.tick+6)<0) value-=10;
                    if(!obs.runes.empty()&&norm2(land-obs.runes.front().pos)<sq(1.34)&&length(me.pos-obs.runes.front().pos)>2)
                        value+=std::min(25.,MAX_HP-me.hp)+7;
                    if(value>std::max(8.,best.score)) best={value,s,target};
                }
                continue;
            }
            if(s==DRAIN) {
                if(norm2(me.knockback)<.002&&depth(me.pos,obs.radius,obs.tick+4)>0&&path.danger<12) {
                    double value=std::min(20.,MAX_HP-me.hp)+7;
                    if(value>best.score) best={value,s,me.pos};
                }
                continue;
            }
            if(s==SHOCKWAVE) {
                double value=0; Vec from=origin(s);
                for(int e:enemies) {
                    Vec ep=expected(e,2);double chance=0;
                    auto& f=mem[e].future;
                    for(int k=0;k<MODELS;++k)
                        chance+=f.weight[0][k]*clamp((3.82-length(f.model[k][2]-from))/.54,0.,1.);
                    value+=chance*(12.+pushValue(ep,normalized(ep-from),40)+8.);
                }
                for(const auto& b:obs.projectiles) if(b.owner!=me.seat && b.power>0 && b.skill!=SWAP) {
                    const int dt=obs.tick+2-b.sample_tick;
                    Vec loc=b.pos+b.velocity*(DT*dt);
                    if(norm2(loc-from)>sq(3.05+b.radius)||b.remaining<length(b.velocity)*DT*dt) continue;
                    double danger=physics::contact(loc-from,b.velocity-me.velocity,b.radius+.5,.23);
                    if(danger<INF && path.danger>5)
                        value+=std::min(2.,double(b.power))/b.power*(b.damage+.8*b.knockback)*.84;
                }
                if(value>best.score) best={value,s,from};
                continue;
            }
            if(s==SHIELD) continue;
            if(s==ARCANE_LANCE){auto a=lance();if(a.score>best.score)best=a;continue;}
            for(int e:enemies) {
                if(s==SHOCKWAVE||s==RUSH) {
                    Vec p=expected(e,s==RUSH?6:2), dir=normalized(p-me.pos);
                    double d=length(p-me.pos);
                    if(d>(s==RUSH?5.6:3.48)) continue;
                    double v=SKILLS[s].damage+pushValue(p,dir,SKILLS[s].knockback)+7;
                    if(v>best.score) best={v,s,me.pos+dir*5};
                    continue;
                }
                auto c=attack(s,e);
                if(c.score>best.score) best=c;
            }
        }
        if(best.score>5) {act.skill=best.skill;act.target=best.at;if(best.skill==DRAIN) act.move={};}
        return act;
    }
};
} // namespace tactics

WARLOCK_MAIN(tactics::Bot)
