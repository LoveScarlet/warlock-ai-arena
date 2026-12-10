#include "warlock.hpp"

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
    Vec drive, previous_drive, turn, sample_pos, average_drive;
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
    Vec input, aim, next;
    bool follow = false;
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
    Build build{FROSTBOLT, MAGMA_ORB, SHIELD};
    double tempo = 1, rune = 1, avoid = 1, sit = 1, aggression = 1, follow = 1, brace = 1, turn = 1;
};

struct Bot {
    GameInfo info;
    Config cfg;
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
    std::array<int, SKILL_COUNT> attempt_tick{};
    Vec previous_input, anchor, last_guide, catch_pos;
    bool can_catch = false, can_brawl = false;
    int returning_id = -1, returning_since = -100;
    Vec previous_boom;
    double ffa_hold = 0.;
    Goal goal;
    int focus = -1, old_focus = -1, alive_count = 0, anchor_tick = -100;
    int weave = 1, weave_until = 0;
    int last_tick = -1;
    double old_ring = 0, self_slow = 1.0, preferred = 5.0;
    int self_slow_end = 0;
    std::uint64_t move_rng = 0x133974e91e667a95ULL;

    Build choose_build(const GameInfo&) { return cfg.build; }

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
        attempt_tick.fill(-1000);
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
        if (now() + step < map().bridge_until - 2 && map().bridge_width > .1) {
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
                e.sample_pos = p.pos;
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
            if (a.skill == BOOMERANG) {
                const double speed = len(a.velocity);
                if (a.owner == info.seat && speed > 18.) {
                    returning_id = a.id;
                    returning_since = -100;
                    previous_boom = unit(a.velocity);
                }
                if (speed < 16.0) {
                    if (a.owner != info.seat || me().cd_end[BOOMERANG] <= now() + 15 ||
                        len(a.pos - me().pos) > 9.6) continue;
                    Vec direction = unit(a.velocity);
                    int delay = 0;
                    if (speed < 1.0) {
                        if (returning_id != a.id) continue;
                        if (returning_since < 0) returning_since = now();
                        delay = std::max(0, returning_since + 4 - now());
                        direction = previous_boom * -1.;
                    }
                    const double ahead = dot(me().pos - a.pos, direction);
                    const double reach = std::min(a.remaining - .12, 8.65);
                    for (double offset : {.15, .92, 1.65}) {
                        const double distance = clip(ahead + offset, .0, std::max(.0, reach));
                        const Vec target = a.pos + direction * distance;
                        const double self_distance = len(target - me().pos);
                        const double value = self_distance * .83 + .17 * distance;
                        const double inside = surf.margin(target, delay + int(distance / (DT * 10.5)) + 3);
                        const double run = (me().slow_end > now() ? self_slow : 1.);
                        if (self_distance > 3.05 || inside < .72 ||
                            (self_distance - .69) * 2.1 > (distance + delay * DT * 10.5) * run ||
                            !map().open(target) || !clear_path(map(), me().pos, target, BODY_R) || value > catch_cost) continue;
                        can_catch = true;
                        catch_cost = value;
                        catch_pos = target;
                    }
                    continue;
                }
            }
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

    void read_cast_cues() {
        for (const auto& e : enemies) {
            if (!e.live) continue;
            const double gap = len(me().pos - e.at(0).pos);
            if (gap > 11.2 || gap < .43) continue;
            const bool observed = e.cast_since >= 0 && now() - e.cast_since <= 8;
            const int cast = observed ? e.cast_since - 1 : now() - 1;
            const int sample = std::max(0, cast - DELAY);
            const auto& old = self_history[sample % self_history.size()];
            if (old.sample_tick != sample) continue;
            for (int skill : {FIREBALL, FROSTBOLT, LIGHTNING, MAGMA_ORB, BOOMERANG, HOOK, SWAP,
                              FIRE_BARRAGE, ARCANE_LANCE}) {
                if (!e.repertoire[skill] || (!observed && skill != MAGMA_ORB &&
                    skill != FROSTBOLT && skill != FIREBALL && skill != HOOK)) continue;
                if (!observed && (gap > 8.2 || now() < 7 || e.last_attack > now() - 7)) continue;
                const auto& b = SKILLS[skill];
                const int fired = cast + b.windup;
                const int last = e.estimated_fire[skill];
                if (last > cast - b.cooldown * .50) continue;
                if (gap > b.range + 1.0) continue;
                const double speed = skill == LIGHTNING ? 0. : b.speed;
                const Vec source = e.view->pos + e.view->velocity *
                                   (DT * std::clamp(fired - e.view->sample_tick, -4, 6));
                const double risk = (skill == MAGMA_ORB || skill == HOOK ? 1.28 : skill == FROSTBOLT ? 1.1 : .78);
                const double readiness = clip((cast - last - b.cooldown * .45) / (b.cooldown * .45), .2, 1.);
                const double anticipation = observed ? 1.0 : .24 * readiness;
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
                    const double weight = risk * anticipation * (lead == .96 ? 1. : .64) *
                                          (1. + .57 * danger) * clip((13. - gap) / 6., .18, 1.0);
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
        return danger * los * clip((16.5 - d) / 11., .08, 1.);
    }

    int num_enemies() const {
        int count = 0;
        for (const auto& e : enemies) if (e.live) ++count;
        return count;
    }

    double crossed_fire(Vec position, int step) const {
        if (alive_count < 2) return 0.;
        double closest_foe = INF;
        double pressure = 0., flank = 0.;
        Vec strongest{};
        for (const auto& e : enemies) {
            if (!e.live) continue;
            const Vec origin = e.at(step).pos;
            const Vec ray = origin - position;
            const double distance = len(ray);
            if (distance > 12.0 || distance < .2) continue;
            double rival = 20.;
            for (const auto& f : enemies) {
                if (!f.live || f.view->team == e.view->team) continue;
                const Vec offset = f.at(step).pos - origin;
                if (norm2(offset) < rival * rival) rival = len(offset);
            }
            const bool see = clear_path(map(), origin, position, .33);
            const double focus = clip((rival + 2.7 - distance) / 5.25, .17, 1.);
            const double range = clip((12. - distance) / 7.5);
            const double weight = focus * range * (see ? 1. : e.repertoire[MAGMA_ORB] ? .77 : .27);
            pressure += weight;
            if (distance < closest_foe) { closest_foe = distance; strongest = ray / distance; }
            else flank += weight * clip((1 - dot(strongest, ray / distance)) * .64);
        }
        return (2.35 + 1.9 * ffa_hold) * std::max(0., pressure - .52) + (1.25 + ffa_hold) * flank;
    }

    void choose_goal() {
        const Vec at = me().pos;
        const double m = surf.margin(at);
        const int alive = alive_count;
        const bool solo = alive <= 1;
        double healthy = 0.;
        for (const auto& e : enemies) if (e.live) healthy += e.view->hp;
        healthy /= std::max(1, alive);
        ffa_hold = solo ? .0 : clip((me().hp - healthy + 17.) / 61., .0, 1.);
        if (me().hp < 46.) ffa_hold = std::max(.65, ffa_hold);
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
            if (!solo && d < 12.0) value += crossed_fire(p, 6);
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
                if (!solo) value += crossed_fire(p, 10) * .73;
                if (value < site_cost) { site_cost = value; site = p; }
            }
            if (site_cost < (solo ? BIG : (dry ? 4. : 8.0)) &&
                (!bridge_ending || surf.margin(site, 55) > 1.0)) {
                double reward = solo ? (1.60 + .6 * cfg.aggression) : (1.09 - .21 * ffa_hold) * cfg.aggression;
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
        if (can_catch && !selected.rune && surf.margin(at, 12) > 1.4 && len(at - catch_pos) < 2.9 &&
            (solo || crossed_fire(catch_pos, 6) < crossed_fire(at, 6) + 1.3)) {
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

    Move forecast_move(Vec input, Vec guide, int skill = -1, Vec aim = {}, const Vec* next = nullptr) const {
        Move result;
        result.input = input;
        if (next) { result.next = *next; result.follow = true; }
        result.skill = skill;
        result.aim = aim;
        const auto& self = me();
        Body b{self.pos, self.knockback, {}};
        Vec clear_origin;
        const int blink = skill == TELEPORT || skill == WIND_STEP ? skill : -1;
        const bool new_shield = skill == SHIELD;
        const int shield_for = new_shield ? 10 : std::max(0, self.shield_end - now());
        int rush_for = std::max(0, self.rush_end - now());
        Vec rush_dir = unit(self.velocity - self.knockback);
        int cast_until = self.cast >= 0 && self.cast != FIRE_BARRAGE ? std::max(0, self.cast_end - now()) : 0;
        if (skill >= 0 && !new_shield && skill != FIRE_BARRAGE) cast_until = SKILLS[skill].windup;
        const bool can_follow = !goal.rune && goal.aggressive;
        int mobility_done = 0;
        std::array<Vec, PLAN + 1> points{}, kicks{};
        std::array<bool, PLAN> rush_active{};
        int grapple_tick = -1;
        Vec grapple_where;
        points[0] = b.pos;
        kicks[0] = b.knock;
        double land = 0, zone = 0;
        for (int t = 0; t < PLAN; ++t) {
            if (blink >= 0 && t == SKILLS[blink].windup && !locked(b.pos, t)) {
                b.pos = physics::blink_landing(map(), b.pos, aim, SKILLS[blink].range);
                b.knock = b.knock * .4;
                mobility_done = t;
                points[t] = b.pos;
                kicks[t] = b.knock;
            }
            if (skill == SHOCKWAVE && t == SKILLS[SHOCKWAVE].windup) clear_origin = b.pos;
            if (skill == HOOK && t == SKILLS[HOOK].windup && !locked(b.pos, t) && std::any_of(map().walls.begin(), map().walls.end(), [&](const Circle& p) { return norm2(aim - p.pos) <= EPS; })) {
                const auto& hook = SKILLS[HOOK];
                const Vec heading = unit(aim - self.pos);
                const auto wall = first_wall(map(), b.pos, heading, hook.radius, hook.range);
                if (wall.t < hook.range) {
                    const Vec where = b.pos + heading * wall.t;
                    for (const auto& pillar : map().walls) {
                        if (norm2(where - pillar.pos) <= std::pow(pillar.radius + hook.radius + .04, 2)) {
                            grapple_tick = t + int(wall.t / hook.speed / DT);
                            grapple_where = where;
                            break;
                        }
                    }
                }
            }
            if (t == grapple_tick && !locked(b.pos, t)) b.knock += unit(grapple_where - b.pos) * 18.0;
            if (skill == RUSH && t == SKILLS[RUSH].windup && !locked(b.pos, t)) {
                rush_for = t + 6;
                rush_dir = unit(aim - self.pos);
            }
            const bool rushing = t < rush_for;
            const double slow = self.slow_end > now() + t ? self_slow : 1.0;
            Vec command = input;
            if (next && t >= 5 && t < 12) command = *next;
            if (t >= 6 && (!next || t >= 12)) {
                const Vec point = surf.margin(b.pos, t) < -.2 ? recovery_point(b.pos, t + 3) : guide;
                const Vec to = point - b.pos;
                const Vec toward = unit(to);
                const double reserve = (goal.rune ? .0 : .35);
                const Vec next = toward * clip((len(to) - reserve) * .85);
                const double blend = t > 11 ? .80 : .43;
                command = (result.follow ? result.next : input) * (1.-blend) + next * blend;
                if (mobility_done) command = input * .30 + next * .70;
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
                if (blink >= 0 && t == mobility_done - 1) continue;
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
        const double stick = len(input - previous_input) * (goal.rune ? .19 : .28) +
                             (result.follow ? .20 * len(input - result.next) + .13 : 0.);
        double blink_fail = blink >= 0 && !mobility_done ? 100. : 0.;
        if (skill == RUSH && rush_for <= SKILLS[RUSH].windup && !can_follow) blink_fail += 4.;
        result.cost = land * cfg.sit + (impact + phantom) * cfg.avoid + zone + progress + stick + spacing + blink_fail;
        return result;
    }

    Move best_move(Vec guide, int skill = -1, Vec aim = {}, bool refine = false) const {
        Move best;
        std::array<Move, 5> leads;
        const auto try_move = [&](Vec v) {
            Move estimate = forecast_move(v, guide, skill, aim);
            if (estimate.cost < best.cost) best = estimate;
            for (auto& lead : leads) if (estimate.cost < lead.cost && (lead.cost >= BIG || norm2(estimate.input - lead.input) > .025))
                std::swap(estimate, lead);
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
        const bool tactical = best.impact > 1.2 || best.phantom > .85 || best.terrain > 1.3 ||
                              (!map().walls.empty() && norm2(guide - me().pos) > 1.4);
        if (cfg.follow > 0. && !refine && tactical && (map().walls.size() <= 32 || best.impact > 4.0)) {
            const double original_cost = best.cost;
            const int count = best.impact > 10. || best.terrain > 10. ? 5 : 3;
            for (int j = 0; j < count; ++j) {
                const auto& lead = leads[j];
                if (lead.cost > original_cost + 8.0 || lead.cost >= BIG) continue;
                const Vec next_to_goal = unit(guide - lead.early);
                for (Vec next : {next_to_goal, rotate(lead.input, .95), rotate(lead.input, -.95),
                                 unit(recovery_point(lead.early, 8) - lead.early)}) {
                    if (norm2(lead.input - next) < .10) continue;
                    const Move estimate = forecast_move(lead.input, guide, skill, aim, &next);
                    if (estimate.cost < best.cost) best = estimate;
                }
            }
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

    Attack aim_barrage(const Move& move, const Enemy& e) const {
        const auto& b = SKILLS[FIRE_BARRAGE];
        const Vec origin = launch_point(move, FIRE_BARRAGE);
        const double d = len(e.at(4).pos - origin);
        if (d > b.range + 1.8) return {};
        Attack best;
        for (int h = 0; h < 4; ++h) {
            const auto t = intercept_step(e, h, origin, 3, b.speed, b.range);
            const Vec base = unit(e.at(t, h).pos - origin);
            for (double offset : {-.14, 0., .14}) {
                const Vec aim = rotate(base, offset);
                double score = 0., chance = 0.;
                for (double spread : {-.22, -.11, 0., .11, .22}) {
                    const auto single = ballistic(FIRE_BARRAGE, origin, rotate(aim, spread), e);
                    score += single.score;
                    chance += single.chance;
                }
                score = score * .67 + chance * (d < 5.0 ? 1.1 : .6);
                better(best, {FIRE_BARRAGE, e.view->seat, me().pos + aim * 9., score - threshold(FIRE_BARRAGE),
                              clip(chance * .65)});
            }
        }
        return best;
    }

    Attack aim_lightning(const Move& move, const Enemy& e) const {
        const int skill = LIGHTNING;
        const auto& b = SKILLS[skill];
        constexpr int fire = 9;
        const Vec origin = launch_point(move, skill);
        if (len(e.at(fire).pos - origin) > b.range + 3.) return {};
        Attack best;
        for (int h = 0; h < BRANCHES; ++h) for (double off : {-.46, 0., .46}) {
            const Vec to = e.at(fire, h).pos - origin;
            const Vec dir = unit(to + perp(unit(to)) * off);
            const double range = std::min(b.range, first_wall(map(), origin, dir, 0, b.range).t);
            double rate = 0, value = 0;
            for (int k = 0; k < BRANCHES; ++k) {
                const Vec delta = e.at(fire, k).pos - origin;
                const double along = dot(delta, dir);
                if (range < b.range - EPS && along > range) continue;
                const double d = len(delta - dir * clip(along, 0., range));
                const double chance = e.mass[k] * clip((b.radius + BODY_R + .25 - d) / .52);
                rate += chance;
                value += chance * hit_value(skill, e, fire, origin, dir, k);
            }
            better(best, {skill, e.view->seat, me().pos + dir * 15., value - threshold(skill), rate});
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

    double gravity_value(Vec center, const Enemy& e, int h, int start) const {
        const Body& origin = e.at(start, h);
        const double initial = len(origin.pos - center);
        if (initial > 4.55) return 0.;
        const double radius = SKILLS[GRAVITY].radius + BODY_R;
        const Vec sampled = (e.at(start + 4, h).pos - origin.pos) / (4 * DT);
        const Vec natural = limit(sampled - origin.knock * .82, RUN_V);
        Body sim = origin;
        sim.pull = {};
        int pull_ticks = 0, inside = 0;
        double loss = 0.;
        for (int t = 0; t < 42; t += 3) {
            const Vec offset = sim.pos - center;
            const double d = len(offset);
            const bool bound = d < radius;
            if (bound) inside += 3;
            if (bound && pull_ticks < 26) {
                sim.pull = limit(sim.pull - unit(offset) * (11.5 * DT * 3), 5.5);
                pull_ticks += 3;
            } else {
                sim.pull = {};
                if (!bound && pull_ticks < 26) pull_ticks = 0;
            }
            const double m = surf.margin(sim.pos, start + t);
            if (m < 0. && bound) loss += 1.2;
            if (t > 18 && !bound && d > radius + 1.1) break;
            Vec flee = unit(offset);
            if (m < 1.1 && dot(flee, unit(recovery_point(sim.pos, start + t) - sim.pos)) < .05) {
                flee = unit(recovery_point(sim.pos, start + t + 4) - sim.pos);
            }
            // Allow the target to change course after the field becomes visible.
            const double blend = clip((t - 2.) / 11., 0., .88);
            Vec drive = natural * (1. - blend) + flee * (RUN_V * blend);
            const double slow = e.view->slow_end > now() + start + t ? e.slow : 1.;
            if (ready(FROSTBOLT) && initial < 1.9 && t > 8 && t < 28) drive = drive * .88;
            drive = drive * (norm2(sim.knock) > 25. ? .30 : slow);
            const double f = surf.friction(sim.pos, info.initial_ring, start + t);
            advance_body(map(), sim, drive, DT * 3);
            sim.knock = sim.knock * (f * f * f);
        }
        double value = inside * .46 + loss;
        const double core = len(sim.pos - center);
        value += clip((2.5 - core) * .72) * (12. + inside * .45);
        if (initial < 1.4) value += 4.2;
        if (inside > 14 && e.view->hp < 29.) value += 5.;
        return value * clip((radius + .6 - initial) / 1.15);
    }

    Attack aim_area(int skill, const Move& move, const Enemy& target) const {
        const auto& b = SKILLS[skill];
        const int fire = skill == METEOR ? 23 : skill == FIRE_MINE ? 17 : b.windup;
        const Vec self = me().pos;
        if (len(target.at(fire).pos - self) > b.range + b.radius + 2.) return {};
        Attack best;
        std::array<Vec, BRANCHES + 12> aims{};
        for (int h = 0; h < BRANCHES; ++h) aims[h] = target.at(fire, h).pos;
        for (int i = 0; i < 12; ++i) aims[i + BRANCHES] = aims[0] + dirs[i * 2] * (i % 2 ? 1.4 : .75);
        for (Vec aim : aims) {
            aim = self + limit(aim - self, b.range - .001);
            if (skill == FIRE_MINE && !map().open(aim, .0)) continue;
            double score = 0, chance = 0;
            for (const auto& e : enemies) {
                if (!e.live || norm2(e.at(fire).pos - aim) > 72.) continue;
                for (int h = 0; h < BRANCHES; ++h) {
                    const Vec offset = e.at(fire, h).pos - aim;
                    const double d = len(offset);
                    if (skill == GRAVITY) {
                        const double value = gravity_value(aim, e, h, fire);
                        const double rate = e.mass[h] * clip((b.radius + BODY_R + .15 - d) / 1.1);
                        chance += rate;
                        score += e.mass[h] * value;
                    } else {
                        const double fuzz = skill == METEOR ? .68 : .42;
                        const double radius = skill == FIRE_MINE ? 2.22 : b.radius + BODY_R - .35;
                        const double rate = e.mass[h] * clip((radius + fuzz - d) / (2 * fuzz));
                        const double warns = skill == METEOR ? .71 : .85;
                        chance += rate * warns;
                        score += rate * warns * hit_value(skill, e, fire, aim, unit(offset), h);
                    }
                }
            }
            if (skill == GRAVITY) {
                if (ready(FROSTBOLT) && chance > .55) score += 3.5;
                for (const auto& f : obs->fields)
                    if (f.owner == info.seat && f.end_at > now() + 17 && norm2(aim - f.pos) < 9.) score -= 4.5;
            }
            if (skill == METEOR && norm2(move.end - aim) < 3.5 * 3.5) score -= 18.;
            if (skill == FIRE_MINE) {
                for (const auto& m : obs->mines) {
                    if (!hostile(m.owner) && m.owner == info.seat && m.detonate_at >= 0) score -= 100.;
                    else if (m.owner == info.seat && norm2(aim - m.pos) < 5.) score -= 4.;
                }
            }
            better(best, {skill, target.view->seat, aim, score - threshold(skill), clip(chance)});
        }
        return best;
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
        if (skill >= 0) attempt_tick[skill] = now();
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
        if (me().cast == DRAIN && me().cast_end >= now() &&
            surf.margin(me().pos, 5) > .6 && norm2(me().knockback) < .0025) {
            return issue(Move{});
        }
        predict_enemies();
        alive_count = num_enemies();
        read_hazards();
        choose_goal();
        Vec guide = waypoint(me().pos, goal.pos, surf.margin(me().pos) < 0.);
        if (goal.aggressive && focus >= 0 && len(guide - goal.pos) < .2 && surf.margin(me().pos) > 1.0 &&
            !(can_brawl && ready(SHOCKWAVE))) {
            const Vec opponent = enemies[focus].at(3).pos, path = guide - me().pos;
            const Vec offset = opponent - me().pos, dir = unit(path);
            const double along = dot(offset, dir);
            if (along > .45 && along < len(path) - 1.1 && std::abs(cross(offset, dir)) < 2.25) {
                const Vec side = perp(dir) * (cross(offset, dir) > 0 ? 1. : -1.);
                const Vec option = opponent + side * 2.8 - dir * 1.1;
                if (surf.margin(option, 16) > .65 && map().open(option) && clear_path(map(), me().pos, option, BODY_R))
                    guide = option;
            }
        }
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
        const bool casting = can_cast() && me().cast != DRAIN;
        if (ready(SHIELD) && (me().slow_end <= now() || self_slow < .7 || me().gcd_end <= now() + 1)) {
            bool incoming = move.impact > 2.15 || (move.phantom > 3.0 && (move.terrain > 4. || me().hp < 45.));
            for (const auto& a : traces) if (a.hostile && norm2(a.pos[0] - me().pos) < 4.4 * 4.4) incoming = true;
            if (incoming) {
                const Move estimate = best_move(guide, SHIELD, me().pos, true);
                const double saved = move.cost - estimate.cost;
                const double reduction = move.impact - estimate.impact + .55 * (move.phantom - estimate.phantom);
                if (saved > (move.urgent > 3. ? 2.7 : 5.7) && reduction > 1.85) {
                    defense = estimate;
                    defensive_gain = saved - (move.urgent > 3. ? 1.8 : 4.5);
                }
            }
            if (defensive_gain < 1. && focus >= 0) {
                const auto& e = enemies[focus];
                const double d = len(e.at(1).pos - me().pos);
                const double edge = exposure(me().pos, e, 0);
                if (e.cast_since >= 0 && now() - e.cast_since >= DELAY && now() - e.cast_since <= DELAY + 1 &&
                    e.last_attack < e.cast_since && d < 3.5 && (edge > .79 || me().hp < 29) &&
                    clear_path(map(), me().pos, e.at(0).pos, .3)) {
                    defense = forecast_move(move.input, guide, SHIELD, me().pos);
                    defensive_gain = 3.6 + edge;
                }
            }
        }

        if (casting && !locked(me().pos, 0) &&
            (move.terrain > 7.5 || move.impact > 12. || (goal.rune && len(goal.pos - me().pos) > 2.0))) {
            for (int skill : {TELEPORT, WIND_STEP, RUSH}) if (ready(skill)) {
                const auto& s = SKILLS[skill];
                const auto test = [&](Vec aim) {
                    for (Vec input : {move.input, unit(guide - aim), unit(guide - me().pos)}) {
                        const auto estimate = forecast_move(input, guide, skill, aim);
                        double cost = 7.2;
                        if (move.terrain > 19.) cost -= 3.7;
                        if (skill == WIND_STEP) cost += 1.6;
                        if (skill == RUSH) cost -= 1.6;
                        if (goal.rune && move.terrain < 7.5 && move.impact < 6.) cost += 2.6;
                        const double value = move.cost - estimate.cost - cost;
                        if (value > defensive_gain) { defense = estimate; defensive_gain = value; }
                    }
                };
                if (skill != RUSH) { test(goal.pos); test(guide); test(anchor); }
                for (int i = 0; i < 24; i += 2) test(me().pos + dirs[i] * s.range);
            }
        }

        if (casting && ready(HOOK) && move.terrain > 13. && !locked(me().pos, 0)) {
            double saved = defensive_gain;
            for (const auto& pillar : map().walls) {
                const double d = len(pillar.pos - me().pos);
                if (d < 1.2 || d > 11. || surf.margin(pillar.pos, 10) < .1) continue;
                if (dot(unit(pillar.pos - me().pos), unit(anchor - me().pos)) < .30) continue;
                const auto estimate = forecast_move(move.input, guide, HOOK, pillar.pos);
                const double value = move.cost - estimate.cost - 9. - estimate.interrupt * 15.;
                if (value > saved) { defense = estimate; saved = value; }
            }
            if (saved > defensive_gain) defensive_gain = saved;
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
            if (!ready(skill) || skill == TELEPORT || skill == WIND_STEP || skill == SHIELD || skill == DRAIN) continue;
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
                case LIGHTNING: attack = aim_lightning(move, e); break;
                case GRAVITY: case FIRE_MINE: case METEOR: attack = aim_area(skill, move, e); break;
                case RUSH: attack = aim_rush(move, e); break;
                case FIRE_BARRAGE: attack = aim_barrage(move, e); break;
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
        if (ready(DRAIN) && MAX_HP - me().hp >= 14. && surf.margin(me().pos, 7) > 1.2 &&
            norm2(me().knockback) < .0025 && !locked(me().pos, 0) && move.impact < 1.4 && !goal.rune) {
            double near = INF;
            for (const auto& e : enemies) if (e.live) near = std::min(near, len(e.at(3).pos - me().pos));
            if (near > 4.8 || me().hp < 31.) nominate({DRAIN, -1, me().pos, 8. + std::min(9., near), 1.});
        }

        const double health_factor = me().hp < 35. ? 1.18 : .85;
        Attack selected;
        Move selected_move;
        double utility = std::max(0., defensive_gain);
        for (const auto& candidate : attacks) {
            if (candidate.score <= utility) break;
            Move while_casting = candidate.skill == DRAIN ? forecast_move({}, guide, DRAIN, candidate.target)
                                                          : best_move(guide, candidate.skill, candidate.target, true);
            Attack action = candidate;
            if (candidate.seat >= 0 && norm2(while_casting.input - move.input) > .22 &&
                while_casting.terrain < move.terrain + 6.0 && SKILLS[candidate.skill].windup >= 2) {
                const auto& e = enemies[candidate.seat];
                Attack adjusted;
                if (candidate.skill == LIGHTNING) adjusted = aim_lightning(while_casting, e);
                else if (candidate.skill == RUSH) adjusted = aim_rush(while_casting, e);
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

#ifndef WARLOCK_LAB
struct ContestBot : arena_bot::Bot {
    ContestBot() {
#ifdef TRIAL_CONFIG
        cfg = {cfg.build, TRIAL_CONFIG};
#endif
    }
    warlock::Build choose_build(const warlock::GameInfo&) {
#ifdef TRIAL_BUILD
        return {TRIAL_BUILD};
#else
        return {warlock::FROSTBOLT, warlock::MAGMA_ORB, warlock::SHIELD};
#endif
    }
};
WARLOCK_MAIN(ContestBot)
#endif


