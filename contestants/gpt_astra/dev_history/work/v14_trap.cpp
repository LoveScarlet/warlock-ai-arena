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

using namespace warlock;

namespace tactics {
constexpr int H = 40;
constexpr int MODELS = 6;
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
    struct Style {
        double center=1., spacing=1., rune=1., drive=1., surprise=1., late=1., hunt=1.;
    };
    Style style;
    GameInfo info;
    Build loadout;
    Build choose_build(const GameInfo&) { return {METEOR,ARCANE_LANCE,FIRE_MINE}; }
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
    double runeReward=1, relativeSpace=1;
    bool allLava=false, ahead=false;
    double mineCover=0;
    std::array<double,MAX_PLAYERS> priority{};
    double targetValue(int seat) const {return enemies.size()>1?priority[seat]:1.;}
    Vec screenMine{};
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
        std::array<double,MODELS> prior{.29,.16,.18,.17,.10,.10};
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
                    double confidence=.60;
                    if(enemies.size()>1) {
                        double competitor=100;
                        for(int other:enemies) if(other!=id)
                            competitor=std::min(competitor,length(expected(other,0)-src));
                        confidence*=clamp(.65+(competitor-dist)/9.,.15,1.);
                    }
                    incoming.push_back({src,aim,s,start,confidence});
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
        for(const auto& b:state->projectiles) {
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
        return -2.15*std::max(0.,2.8-d)-4.1*std::max(0.,.25-d)
               -style.center*(.45*length(p-home)+.34*length(p))
               -style.late*2.7*std::max(0.,.6-d)
               - .75*std::max(0.,std::min(8.,r*.60)-d);
    }
    double positional(Vec p,int j) const {
        if(allLava) {
            double closest=1e4;
            for(int e:enemies) closest=std::min(closest,length(foePath[e][std::min(j,PATH-1)]-p));
            return ahead?1.8*std::min(21.,closest):-1.15*std::abs(closest-5.5);
        }
        double v=terrainScore(p,j);
        const auto& me=state->self();
        for(int e:enemies) {
            auto& q=state->players[e];
            Vec ep=foePath[e][std::min(j,PATH-1)];
            double dist=length(ep-p);
            double safeRange=rangePref[e]*style.spacing;
            double close=std::max(0.,safeRange-dist);
            v-=close*(enemies.size()>1?2.45*relativeSpace:1.55);
            if(e==focus && enemies.size()==1) v-=style.drive*1.24*std::max(0.,dist-safeRange-2.6);
            Vec attackDir=normalized(p-ep);
            if(dist<18.5) {
                double push=has(e,MAGMA_ORB)?15.5:11.6;
                if(has(e,SHOCKWAVE)&&dist<4.8) push=17;
                Vec dest=p+attackDir*push;
                double impact=rayLength(p,attackDir,BODY_R,push);
                if(impact<push) dest=p+attackDir*impact;
                double landing=depth(dest,state->radius,state->tick+18);
                v-=.95*std::min(10.,std::max(0.,.5-landing))*clamp((20-dist)/10,.35,1.);
                if(enemies.size()>1) {
                    double nearby=1e6;
                    for(int other:enemies) if(other!=e) nearby=std::min(nearby,length(foePath[other][std::min(j,PATH-1)]-ep));
                    v-=style.hunt*.88*relativeSpace*std::max(0.,std::min(nearby+1.,15.)-dist);
                }
            }
            if(q.hp<25&&e==focus&&dist>11) v-=.22*std::min(dist-11,7.);
        }
        if(mineCover>0) {
            Vec enemy=foePath[focus][std::min(j,PATH-1)];
            double corridor=std::sqrt(nearSegment2(screenMine,p,enemy));
            double dist=length(p-screenMine);
            v+=mineCover*clamp(1.-corridor/3.,0.,1.)*clamp(1.4-dist/7.,0.,1.);
        }
        if(!state->runes.empty()) {
            double missing=MAX_HP-me.hp;
            double dist=length(p-state->runes[0].pos);
            v-=style.rune*runeReward*std::min(30.,dist)*(1.55+std::min(30.,missing)*.055);
        }
        return v;
    }
    struct Route {double score; double danger; Vec end;};
    Route route(Vec dir,Vec at,Vec kb,int windup=0) const {
        const auto& me=state->self();
        double score=0, incurred=0,peak=0, extras=0;
        double f=friction(at); Vec pull{};
        int tick=state->tick;
        for(int j=0;j<PATH;++j) {
            double speed=norm2(kb)>25?RUN_V*.30:RUN_V;
            if(tick+j<me.slow_end) speed*=.30;
            if((j<windup || (me.cast>=0&&me.cast!=FIRE_BARRAGE&&tick+j<me.cast_end)) && norm2(kb)<=25.) speed*=.5;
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
            if(me.shield_end<=tick+j) {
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
        int phase=(state->tick+info.seat*23)/15;
        double orbit=(phase%2?1.:-1.);
        int count=state->radius<6.0?ANGLES+1+ANGLES/2:ANGLES+1;
        for(int i=0;i<count;++i) {
            Vec d=i<ANGLES?dirs[i]:i==ANGLES?Vec{}:dirs[(i-ANGLES-1)*2]*.48;
            Route r=route(d,me.pos,me.knockback);
            double style=.36*dot(previous,d)+.8*orbit*dot(perp(toward),d);
            style+=1.0*std::abs(dot(perp(toward),d));
            int old=std::max(0,state->tick-DELAY-3);
            Vec p=myPos[old%64], v=myVel[old%64];
            Vec extrap=p+limit(v*.70,4.5);
            double surprise=length(r.end-extrap);
            style+=this->style.surprise*.55*std::min(surprise,6.);
            if(i==ANGLES) style-=.6;
            if(!info.map.safe(me.pos,state->radius,state->tick))style*=.22;
            r.score+=style;
            if(r.score>bestRoute.score){best=d;bestRoute=r;}
        }
        return best;
    }
    // Blend unobstructed paths with futures in which an already airborne allied shot connects.
    void anticipate(int target) {
        auto& f=mem[target].future;
        const auto& foe=state->players[target];
        for(int k: {0,2,3}) {
            auto& path=f.model[k];
            int earliest=H;Vec impulse{};
            for(auto& b:state->projectiles) {
                if(b.owner!=info.seat || b.knockback<1.0 || b.skill==SWAP ||
                   (b.skill==BOOMERANG&&length(b.velocity)<14.)) continue;
                Vec p=b.pos,v=b.velocity; double left=b.remaining;
                for(int j=0;j<std::min(earliest,19)&&left>EPS;++j) {
                    if(b.skill==ARCANE_LANCE && !b.reflected) {
                        Vec q=path[j];double nearest=norm2(p-q);
                        for(int e:enemies) if(e!=target) {
                            Vec other=mem[e].future.model[k][j];
                            if(norm2(other-p)<nearest){q=other;nearest=norm2(other-p);}
                        }
                        v=normalized(q-p)*8.;
                    }
                    double step=std::min(left,length(v)*DT);if(step<.001) break;
                    Vec direction=normalized(v);
                    double clear=b.skill==MAGMA_ORB?step:rayLength(p,direction,b.radius,step);
                    Vec end=p+direction*clear;
                    double miss=nearSegment2({},path[j]-p,path[j+1]-end);
                    if(miss<sq(BODY_R+b.radius-.05)&&foe.shield_end<=state->tick+j) {
                        earliest=j+1;impulse=direction*(b.knockback*(foe.armor_end>state->tick+j?.5:1.));
                        if(b.skill==HOOK) impulse=normalized(state->self().pos-path[j])*b.knockback;
                        break;
                    }
                    if(clear<step-EPS) break;
                    p=end;left-=step;
                }
            }
            if(earliest>=H) continue;
            Vec pos=path[earliest],last=pos, kb=impulse;
            for(int j=earliest+1;j<=H;++j) {
                Vec original=path[j];double drag=friction(pos);
                Vec voluntary=(original-last)*(norm2(kb)>25?.30:1.);
                pos=travel(pos,voluntary+kb*DT,kb);kb=kb*drag;
                path[j]=pos; last=original;
            }
        }
    }
    Cast meteor(int id) const {
        const auto& me=state->self();const auto& f=mem[id].future;
        const int h=23,seenAt=17;Vec center=expected(id,20);
        if(length(center-me.pos)>22) return {};
        Cast best;
        for(int c=0;c<MODELS+13;++c) {
            Vec aim=center;
            if(c<MODELS) aim=(f.model[c][h]+f.model[c][seenAt])*0.5;
            else if(c<MODELS+8) aim+=dirs[(c-MODELS)*4]*1.25;
            else if(c==MODELS+8) aim=expected(id,seenAt);
            else if(c==MODELS+9) aim=expected(id,h);
            else if(c==MODELS+10 && !state->runes.empty()) aim=state->runes.front().pos;
            else if(c==MODELS+11 && enemies.size()>1) {
                double nearest=1e9;for(int e:enemies)if(e!=id) {
                    Vec p=expected(e,20);if(norm2(p-center)<nearest){nearest=norm2(p-center);aim=(p+center)*.5;}
                }
            } else if(c==MODELS+12) aim=center-normalized(center-home)*1.8;
            aim=me.pos+limit(aim-me.pos,17.);
            double total=0;
            for(int e:enemies) {
                auto& g=mem[e].future;
                if(length(expected(e,20)-aim)>10.) continue;
                double value=0;
                for(int k=0;k<MODELS;++k) {
                    Vec actual=g.model[k][h],warn=g.model[k][seenAt];
                    Vec escape=normalized(warn-aim);
                    if(length(escape)<.1) escape=normalized(actual-aim);
                    Vec drag=state->players[e].knockback*.09;
                    Vec evade=travel(warn,escape*1.45+drag,drag);
                    for(int branch=0;branch<2;++branch) {
                        double react=state->players[e].slow_end>state->tick+seenAt?.25:.58;
                        Vec p=branch?evade:actual;
                        double dist=length(p-aim);
                        double chance=clamp((3.28-dist)/.72,0.,1.);
                        if(chance<=0) continue;
                        double fall=1.-.35*std::min(1.,dist/2.5);
                        double push=pushValue(p,normalized(p-aim),46.*fall);
                        value+=g.weight[2][k]*(branch?react:1.-react)*chance*
                               (40.*fall+push+6.);
                    }
                }
                if(state->players[e].armor_end>state->tick+h) value*=.6;
                if(e==focus&&enemies.size()>1)value*=1.06;
                total+=value*targetValue(e);
            }
            Vec future=me.pos+chosenMove*3.8+me.knockback*.24;
            if(length(future-aim)<3.6)total-=me.hp<18?42.:7.;
            if(state->tick<6)total*=.33;
            if(total>best.score)best={total,METEOR,aim};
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
                    score+=weight*value*targetValue(nearest)*(1.-.009*(j-5));
                    break;
                }
                if(step<8*DT-EPS) break;
                p=end;
            }
        }
        return {score,ARCANE_LANCE,me.pos+normalized(expected(focus,5)-me.pos)*12.};
    }
    Cast intercept(double danger) const {
        if(danger<13. || !ready(FIREBALL))return {};
        Vec from=origin(FIREBALL);
        Cast best;
        for(const auto& b:state->projectiles) {
            if(b.owner==info.seat || b.skill==SWAP || b.power<1 || length(b.velocity)<3.) continue;
            Vec pos=b.pos;double left=b.remaining;
            int age=state->tick-b.sample_tick;
            for(int j=-age;j<16 && left>0.;++j) {
                Vec dir=normalized(b.velocity);
                if(b.skill==ARCANE_LANCE&&!b.reflected) dir=normalized(state->self().pos+chosenMove*(std::max(j,0)*DT*5)-pos);
                double step=std::min(left,length(b.velocity)*DT);
                if(b.skill!=MAGMA_ORB && rayLength(pos,dir,b.radius,step)<step-EPS) break;
                Vec end=pos+dir*step;
                if(j>=3) {
                    Vec aim=normalized((end+pos)*.5-from);
                    Vec shot=from+aim*((j-3)*23*DT), next=shot+aim*(23*DT);
                    if(nearSegment2({},pos-shot,end-next)<sq(.36+b.radius-.03) &&
                       rayLength(from,aim,.36,length(next-from))+.36>=length(shot-from)) {
                        double save=std::min(1.,2./b.power)*std::min(danger,b.damage+.72*b.knockback);
                        if(save>best.score)best={save,FIREBALL,state->self().pos+aim*20};
                        break;
                    }
                }
                pos=end;left-=step;
            }
        }
        return best;
    }
    Cast mine() const {
        const auto& me=state->self();
        for(auto& m:state->mines) if(m.owner==me.seat && m.detonate_at>=0) return {};
        std::vector<Vec> candidates;
        auto place=[&](Vec p) {
            Vec point=me.pos+limit(p-me.pos,SKILLS[FIRE_MINE].range);
            if(!info.map.open(point,0)) return;
            for(Vec q:candidates) if(norm2(q-point)<.16) return;
            candidates.push_back(point);
        };
        for(int e:enemies) {
            Vec mid=expected(e,18);
            if(length(expected(e,5)-me.pos)>17.) continue;
            Vec inward=normalized(home-mid);
            for(int h:{12,19,28}) {
                Vec p=expected(e,h);
                place(p+inward*1.0);place(p);place(p+inward*2.0);
            }
            place(mid+perp(inward)*1.5);place(mid-perp(inward)*1.5);
            for(int k=0;k<MODELS;++k) place(mem[e].future.model[k][19]+inward);
        }
        if(!state->runes.empty()) place(state->runes[0].pos);
        place(me.pos);place(home);place(me.pos+chosenMove*3.1);
        Cast best;
        for(Vec p:candidates) {
            double value=0;
            for(int k=0;k<MODELS;++k) {
                int trigger=H;
                for(int e:enemies) {
                    const auto& path=mem[e].future.model[k];
                    for(int j=12;j<=std::min(31,trigger);j+=2) {
                        if(nearSegment2(p,path[j],path[j+2])<sq(1.75)) {trigger=j;break;}
                    }
                }
                if(trigger==H) continue;
                int burst=std::min(H,trigger+8);
                for(int e:enemies) {
                    const auto& f=mem[e].future;
                    Vec ep=f.model[k][burst];
                    double chance=clamp((3.16-length(ep-p))/.76,0.,1.);
                    if(chance<=0) continue;
                    Vec dir=normalized(ep-p);
                    double reward=16.+pushValue(ep,dir,32);
                    if(state->players[e].armor_end>state->tick+burst) reward*=.56;
                    value+=f.weight[bucket(burst+4)][k]*chance*reward*targetValue(e);
                }
            }
            double reserve=0.;
            if(!state->runes.empty() && length(p-state->runes[0].pos)<1.6) reserve+=5.0;
            if(depth(p,state->radius,state->tick+40)>.1) {
                reserve+=2.*clamp(1.-length(p-home)/9.,0.,1.);
                for(int e:enemies) {
                    Vec enemy=expected(e,4);
                    double shield=nearSegment2(p,me.pos,enemy);
                    reserve+=clamp((3.-std::sqrt(shield))*.50,0.,1.25);
                }
            }
            for(auto& m:state->mines) if(m.owner==me.seat&&norm2(p-m.pos)<sq(2.5)) reserve-=4.;
            value=.92*value+reserve;
            if(value>best.score) best={value,FIRE_MINE,p};
        }
        return best;
    }
    Cast attack(int skill,int id) const {
        if(skill==METEOR) return meteor(id);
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
                total+=value*targetValue(e);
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
        for(int e:enemies) anticipate(e);
        double average=0;
        for(int e:enemies) average+=obs.players[e].hp;
        average/=enemies.size();
        for(int e:enemies) {
            auto& player=obs.players[e];
            Vec next=expected(e,15);
            double margin=depth(next,obs.radius,obs.tick+15);
            double score=1.+clamp((player.hp-average)/120.,-.30,.40);
            if(player.hp<30&&margin<-.8)score*=.58;
            if(length(next-me.pos)<6.5)score+=.13;
            if(margin>2&&length(next)<obs.radius*.44)score+=.10;
            priority[e]=score;
        }
        myPos[obs.tick%64]=me.pos; myVel[obs.tick%64]=me.velocity;
        for(int e:enemies) {
            for(int j=0;j<PATH;++j) foePath[e][j]=expected(e,j);
            rangePref[e]=has(me.seat,SHOCKWAVE)||has(me.seat,RUSH)?2.0:has(me.seat,ARCANE_LANCE)?6.3:12.2;
            if(enemies.size()>1) rangePref[e]=std::max(11.5,rangePref[e])+1.;
        }
        style=enemies.size()>1 ? Style{.78,1.23,.77,.72,1.5,1.8,1.55} : Style{};
        relativeSpace=clamp((obs.radius-2.)/13.,.10,1.);
        runeReward=1.;
        if(!obs.runes.empty()) {
            const Vec r=obs.runes.front().pos;
            double od=length(r-me.pos), rival=1e5;
            for(int e:enemies) rival=std::min(rival,length(expected(e,4)-r));
            runeReward=clamp(1.15+.085*(rival-od),.44,1.4);
        }
        allLava=obs.radius<=EPS;
        if(!allLava && !info.map.islands.empty() && !obs.bridge_active) {
            allLava=true;
            for(const auto& island:info.map.islands) if(length(island.pos)<=obs.radius+island.radius) allLava=false;
        }
        ahead=true;
        for(int e:enemies) if(obs.players[e].hp+5.>=me.hp) ahead=false;
        mineCover=0;
        for(const auto& m:obs.mines) if(m.owner==me.seat && m.detonate_at<0 && m.expire_tick>obs.tick+18) {
            double score=clamp((11.-length(m.pos-expected(focus,4)))*.50,0.,3.6);
            if(score>mineCover){screenMine=m.pos;mineCover=score;}
        }
        makeHazards(); Route path; chosenMove=movement(path);
        Action act{chosenMove,-1,{},0};
        previous=chosenMove;
        if(ready(SHIELD)&&path.danger>7) {act.skill=SHIELD;act.target=me.pos;return act;}
        if(me.cast==DRAIN){act.move={};return act;}
        if(me.cast>=0||me.rush_end>obs.tick||me.gcd_end>obs.tick) return act;
        Cast best=intercept(path.danger);
        for(int s:loadout) {
            if(!ready(s)) continue;
            if(s==TELEPORT||s==WIND_STEP) {
                Vec castPos=origin(s);double range=SKILLS[s].range;
                for(int i=0;i<ANGLES+int(obs.runes.size());++i) {
                    Vec target=i<ANGLES?me.pos+dirs[i]*range:obs.runes[0].pos;
                    target=me.pos+limit(target-me.pos,range);
                    Vec land=physics::blink_landing(info.map,castPos,target,range);
                    if(length(land-me.pos)<.85) continue;
                    Vec kb=me.knockback*.36,slide=land;
                    double postDanger=0, minDepth=100;
                    for(int j=1;j<13;++j) {
                        Vec old=slide;
                        double drag=friction(slide);
                        slide=travel(slide,(kb+normalized(home-slide)*(norm2(kb)>25?1.5:3.))*DT,kb);
                        kb=kb*drag;
                        postDanger=std::max(postDanger,hazardCost(old,slide,j,me.armor_end>obs.tick+j));
                        minDepth=std::min(minDepth,depth(slide,obs.radius,obs.tick+j));
                        for(auto& w:obs.warnings) if(w.skill==METEOR&&w.fire_tick==obs.tick+j&&length(slide-w.pos)<2.9)
                            postDanger=std::max(postDanger,w.owner==me.seat?14.:50.);
                    }
                    double gain=positional(slide,12)-positional(path.end,18);
                    double badLanding=std::max(0.,-.2-minDepth);
                    double rescue=std::max(0.,-depth(path.end,obs.radius,obs.tick+20))-
                                  std::max(0.,-depth(slide,obs.radius,obs.tick+13));
                    double value=gain*2.+(path.danger-postDanger)*.92+rescue*3.8-15.-badLanding*2.;
                    if(!obs.runes.empty()&&length(land-obs.runes[0].pos)<1.31&&length(me.pos-obs.runes[0].pos)>1.65)
                        value+=15.+std::min(25.,MAX_HP-me.hp);
                    if(value>std::max(7.,best.score)) best={value,s,target};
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
            if(s==RUSH && (depth(me.pos,obs.radius,obs.tick+3)<0||depth(path.end,obs.radius,obs.tick+18)<-1.2)) {
                for(int i=0;i<ANGLES;i+=2) {
                    Vec from=origin(s),delta=dirs[i]*4.8,kb=me.knockback*.76,p=from;
                    for(int j=0;j<6;++j) {Vec next=travel(p,delta/6+kb*DT,kb);kb=kb*friction(p);p=next;}
                    double gain=depth(p,obs.radius,obs.tick+8)-depth(path.end,obs.radius,obs.tick+18);
                    double score=8.*gain-5.;
                    if(score>std::max(9.,best.score)) best={score,s,me.pos+dirs[i]*10};
                }
            }
            if(s==SHIELD) continue;
            if(s==FIRE_MINE&&enemies.size()>1){auto c=mine();if(c.score>best.score)best=c;continue;}
            if(s==ARCANE_LANCE) {auto c=lance();if(c.score>best.score) best=c;continue;}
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
                if(s!=METEOR && SKILLS[s].knockback>0) {
                    for(auto& w:obs.warnings) if(w.owner==me.seat && w.skill==METEOR) {
                        int until=w.fire_tick-obs.tick;
                        double hitTime=SKILLS[s].windup+length(expected(e,6)-me.pos)/(std::max(1.,SKILLS[s].speed)*DT);
                        if(hitTime+1<until&&length(expected(e,until)-w.pos)<2.5) c.score*=.43;
                    }
                }
                if(c.score>best.score) best=c;
            }
        }
        if(best.score>5) {
            int windup=SKILLS[best.skill].windup;
            Route castRoute=route(chosenMove,me.pos,me.knockback,windup);
            Vec castMove=chosenMove;
            if(castRoute.danger>path.danger+8) {
                for(int i=0;i<ANGLES;i+=2) {
                    if(dot(dirs[i],chosenMove)<-.1) continue;
                    auto alt=route(dirs[i],me.pos,me.knockback,windup);
                    if(alt.score>castRoute.score){castMove=dirs[i];castRoute=alt;}
                }
            }
            if(castRoute.danger-path.danger<.64*best.score+10.) {
                act.move=castMove;previous=castMove;act.skill=best.skill;act.target=best.at;
            }
        }
        return act;
    }
};
} // namespace tactics

WARLOCK_MAIN(tactics::Bot)
