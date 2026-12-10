// Warlock AI Arena - doubao fixed-build generalist bot.
// Single self-contained C++17 source against warlock.hpp.
// Design: real-time self state + 4-tick delayed enemy extrapolation, intercept
// aiming, safe-set (ring/island/bridge) navigation, projectile dodge/shield,
// knockback/terrain-kill awareness, rune control and FFA target selection.
#include "warlock.hpp"
#include <cstdlib>
#include <fstream>

using namespace warlock;

namespace {

// ===== Fixed build (must be identical for 1v1 and FFA; no mode/map/seat switch) =====
// Compile-time profile for development A/B; final submission hardcodes one build.
#ifndef PROFILE
#define PROFILE 7
#endif
// 1 frost+lightning+teleport | 2 hook+shockwave+frost | 3 magma+shockwave+wind
// 4 gravity+lightning+wind | 5 shield+barrage+boomerang | 6 lance+frost+rush
// 7 magma+frost+teleport | 8 gravity+meteor+wind | 9 hook+shockwave+wind
constexpr int P1[3] = {FROSTBOLT, LIGHTNING, TELEPORT};
constexpr int P2[3] = {HOOK, SHOCKWAVE, FROSTBOLT};
constexpr int P3[3] = {MAGMA_ORB, SHOCKWAVE, WIND_STEP};
constexpr int P4[3] = {GRAVITY, LIGHTNING, WIND_STEP};
constexpr int P5[3] = {SHIELD, FIRE_BARRAGE, BOOMERANG};
constexpr int P6[3] = {ARCANE_LANCE, FROSTBOLT, RUSH};
constexpr int P7[3] = {MAGMA_ORB, FROSTBOLT, TELEPORT};
constexpr int P8[3] = {GRAVITY, METEOR, WIND_STEP};
constexpr int P9[3] = {HOOK, SHOCKWAVE, WIND_STEP};

constexpr double STEP = DT;                 // 0.05 s
constexpr int ENEMY_MAX_AGE = 10;           // ticks of extrapolation cap

inline Vec perp(Vec v) { return {-v.y, v.x}; }

} // namespace

struct Bot {
    GameInfo gi;
    Build chosen;
    int seat = -1;
    int T = 0;
    const PlayerView* me = nullptr;
    std::array<int, MAX_PLAYERS> target_seat{};
    int locked_target = -1;
    int strafe_sign = 1;
    int next_flip = 30;
    std::array<int, MAX_PLAYERS> threat_kb{}; // known max knockback skill of each enemy

    Build choose_build(const GameInfo&) {
        // Fixed for every mode/map/seat; PROFILE is a compile-time constant.
        const int* p = P1;
#if PROFILE == 2
        p = P2;
#elif PROFILE == 3
        p = P3;
#elif PROFILE == 4
        p = P4;
#elif PROFILE == 5
        p = P5;
#elif PROFILE == 6
        p = P6;
#elif PROFILE == 7
        p = P7;
#elif PROFILE == 8
        p = P8;
#elif PROFILE == 9
        p = P9;
#endif
        return {p[0], p[1], p[2]};
    }

    void init(const GameInfo& g) {
        gi = g;
        seat = g.seat;
        chosen = g.builds.at(g.seat);
        for (int s = 0; s < (int)g.count; ++s) {
            int kb = 0;
            for (int sk : g.builds[s]) {
                if (sk > FIREBALL && sk < SKILL_COUNT)
                    kb = std::max(kb, (int)std::lround(SKILLS[sk].knockback));
            }
            threat_kb[s] = kb;
        }
        strafe_sign = (seat % 2) ? 1 : -1;
        next_flip = 25 + (seat * 13) % 25;
    }

    bool has(int s) const {
        return std::find(chosen.begin(), chosen.end(), s) != chosen.end();
    }
    int cd(int s) const { return me->cd_end[s]; }
    bool ready(int s) const {
        if (!has(s) || cd(s) > T) return false;
        if (s == SHIELD) return true; // shield bypasses gcd/cast gates in engine
        if (me->gcd_end > T || me->cast >= 0 || me->rush_end > T) return false;
        return true;
    }

    // ---------- map / safe-set geometry ----------
    double ring_radius() const { return obs_radius; }
    double obs_radius = 14;

    // Signed approximate distance (m) to the boundary of the currently safe set:
    // ring disk intersect islands / active bridge. Negative = standing in lava/outside.
    double clearance(Vec p) const {
        const double R = obs_radius;
        if (R <= 0.0) return -norm(p);
        double ring_d = R - norm(p);
        if (gi.map.islands.empty()) return ring_d; // caldera: pure disk
        double ground = -INF;
        for (const auto& c : gi.map.islands)
            ground = std::max(ground, c.radius - norm(p - c.pos));
        if (T < gi.map.bridge_until && gi.map.bridge_length > 0) {
            double bx = gi.map.bridge_length, by = gi.map.bridge_width;
            if (std::abs(p.x) <= bx + EPS && std::abs(p.y) <= by + EPS)
                ground = std::max(ground, std::min(bx - std::abs(p.x), by - std::abs(p.y)));
            else {
                // distance to bridge rectangle (negative outside)
                double dx = std::max(std::abs(p.x) - bx, 0.0);
                double dy = std::max(std::abs(p.y) - by, 0.0);
                ground = std::max(ground, -std::hypot(dx, dy));
            }
        }
        return std::min(ring_d, ground);
    }

    bool grounded_open(Vec p) const {
        return gi.map.safe(p, obs_radius, T) && gi.map.open(p, BODY_R);
    }

    // Nearest geometrically safe+open point within max_dist; prefer clearance.
    Vec nearest_safe(Vec p, double max_dist, double want_clear = 0.9) const {
        Vec best = p;
        double best_d = INF;
        Vec best_clear = p;
        double best_cd = INF;
        for (double r = 0.4; r <= max_dist + EPS; r += 0.4) {
            for (int a = 0; a < 28; ++a) {
                double ang = 2 * PI * a / 28.0 + r * 0.35;
                Vec q = p + rotate({r, 0}, ang);
                if (!grounded_open(q)) continue;
                double cl = clearance(q);
                if (cl >= want_clear && r < best_cd) { best_cd = r; best_clear = q; }
                if (r < best_d) { best_d = r; best = q; }
            }
            if (best_cd < INF && r > best_cd + 0.8) break;
        }
        if (best_cd < INF) return best_clear;
        return best_d < INF ? best : Vec{0, 0};
    }

    // Safe+open point within max_dist that maximizes clearance (deep interior).
    Vec deepest_safe(Vec p, double max_dist) const {
        Vec best = p;
        double best_cl = clearance(p);
        bool found = grounded_open(p);
        for (double r = 0.5; r <= max_dist + EPS; r += 0.5) {
            for (int a = 0; a < 32; ++a) {
                double ang = 2 * PI * a / 32.0 + r * 0.21;
                Vec q = p + rotate({r, 0}, ang);
                if (!grounded_open(q)) continue;
                double cl = clearance(q);
                if (!found || cl > best_cl + 0.05) { found = true; best_cl = cl; best = q; }
            }
        }
        return found ? best : Vec{0, 0};
    }

    // Stable central anchor of the current safe set (origin for open disk maps).
    Vec central_anchor() const {
        if (gi.map.islands.empty()) return {0, 0};
        Vec best{0, 0};
        double best_cl = -INF;
        auto consider = [&](Vec q) {
            if (!gi.map.open(q, BODY_R)) return;
            double cl = clearance(q);
            if (cl > best_cl) { best_cl = cl; best = q; }
        };
        consider({0, 0});
        for (const auto& c : gi.map.islands) {
            consider(c.pos);
            // inner edge toward origin (survives ring cutting the island)
            Vec inward = norm(c.pos) > EPS ? unit(c.pos) * -1.0 : Vec{1, 0};
            for (double f = 0.25; f <= 1.0; f += 0.25)
                consider(c.pos + inward * (c.radius * f));
        }
        if (gi.map.bridge_length > 0 && T < gi.map.bridge_until) consider({0, 0});
        if (best_cl <= -INF / 2) return {0, 0};
        return best;
    }

    // ---------- delayed enemy state extrapolation ----------
    struct Est { Vec pos; Vec vel; };

    Est estimate_enemy(const PlayerView& e) const {
        int age = std::clamp(T - e.sample_tick, 0, ENEMY_MAX_AGE);
        Vec p = e.pos;
        Vec kb = e.knockback;
        Vec base = e.velocity - kb; // voluntary (+pull) at sample
        for (int k = 0; k < age; ++k) {
            double f = gi.map.friction(p, obs_radius, gi.initial_ring, T);
            kb = kb * f;
            Vec v = base + kb;
            p += v * STEP;
            // simple wall / bound push-out to approximate collision slide
            double lim = gi.map.bound - BODY_R;
            p.x = std::clamp(p.x, -lim, lim);
            p.y = std::clamp(p.y, -lim, lim);
            for (const auto& w : gi.map.walls) {
                Vec d = p - w.pos;
                double dd = norm(d), rr = w.radius + BODY_R;
                if (dd < rr && dd > EPS) p = w.pos + unit(d) * rr;
                else if (dd <= EPS) p = w.pos + Vec{rr, 0};
            }
        }
        return {p, base + kb};
    }

    // Predict target position at total time horizon (seconds), constant velocity.
    static Vec predict(Vec now, Vec vel, double horizon) { return now + vel * horizon; }

    // Intercept point for a projectile spawned at origin after delay_sec windup.
    Vec intercept(Vec origin, Vec tp, Vec tv, double speed, double delay_sec,
                  double* horizon_sec = nullptr) const {
        double h = std::max(delay_sec, norm(tp - origin) / std::max(speed, 1.0));
        for (int i = 0; i < 8; ++i) {
            Vec at = predict(tp, tv, h);
            double travel = norm(at - origin) / std::max(speed, 1.0);
            double nh = delay_sec + travel;
            if (std::abs(nh - h) < 1e-4) { h = nh; break; }
            h = nh;
        }
        if (horizon_sec) *horizon_sec = h;
        return predict(tp, tv, h);
    }

    // Earliest wall/bound distance along a ray (m), or max_dist if clear.
    double ray_block(Vec origin, Vec dir, double proj_r, double max_dist) const {
        if (norm2(dir) < EPS) return max_dist;
        auto hits = physics::walls(gi.map, origin, dir, proj_r, max_dist);
        double best = max_dist;
        for (const auto& h : hits) best = std::min(best, h.time);
        return best;
    }

    // Our position after windup ticks of moving with `move` input at cast fraction.
    Vec future_self(Vec move, int windup, bool barrage_origin = false) const {
        if (barrage_origin || windup <= 0) return me->pos;
        double frac = 0.5; // casting slows movement (FIRE_BARRAGE handled separately)
        return me->pos + move * (RUN_V * frac) * (windup * STEP);
    }

    // ---------- target selection ----------
    int choose_target(const Observation& obs) {
        int best = -1;
        double best_score = INF;
        for (const auto& e : obs.players) {
            if (e.seat == seat || !e.alive || e.team == me->team) continue;
            Est es = estimate_enemy(e);
            double d = norm(es.pos - me->pos);
            double score = d;
            score -= std::min(10.0, (MAX_HP - e.hp) * 0.04); // prefer wounded
            if (!gi.map.safe(es.pos, obs_radius, T)) score -= 12.0; // finishing in lava
            if (locked_target == e.seat) score -= 2.5;             // hysteresis
            if (score < best_score) { best_score = score; best = e.seat; }
        }
        return best;
    }

    // ---------- movement: safety / spacing / dodge ----------
    struct MoveOut { Vec move; };

    Vec safety_dir(double clearance_v) const {
        Vec p = me->pos;
        if (gi.map.islands.empty()) {
            // caldera: push radially inward
            if (norm2(p) < EPS) return {1, 0};
            return unit(p) * -1.0;
        }
        Vec q = nearest_safe(p, clearance_v < 0 ? 16.0 : 7.0, 1.0);
        Vec d = q - p;
        if (norm2(d) < EPS) return gi.map.islands.empty() ? Vec{p.x * -1, p.y * -1} : unit(p * -1.0);
        return unit(d);
    }

    // Immediate projectile / hazard dodge. Returns urgency 0..1 and direction.
    double dodge_vector(const Observation& obs, Vec& dir) const {
        double urg = 0.0;
        Vec acc{};
        auto add = [&](Vec d, double u) {
            if (norm2(d) < EPS) return;
            acc += unit(d) * u;
            urg = std::max(urg, u);
        };
        const Vec pv = me->velocity;

        for (const auto& s : obs.projectiles) {
            if (s.owner == seat) continue;
            if (s.owner >= 0 && s.owner < (int)obs.players.size() &&
                obs.players[s.owner].team == me->team) continue;
            int age = std::clamp(T - s.sample_tick, 0, ENEMY_MAX_AGE);
            Vec sp = s.pos + s.velocity * (age * STEP);
            Vec sv = s.velocity;
            double t = physics::contact(sp - me->pos, sv - pv, s.radius + BODY_R, 0.8);
            if (!std::isfinite(t)) continue;
            double u = std::clamp(1.0 - t / 0.45, 0.0, 1.0);
            if (u <= 0) continue;
            Vec lat = perp(unit(sv));
            Vec rel = me->pos - sp;
            double side = dot(rel, lat);
            Vec dodge = lat * (side >= 0 ? 1.0 : -1.0);
            // blend a little directly away from incoming direction
            dodge = dodge + unit(sv) * -0.35;
            add(dodge, u);
        }
        // lit enemy mines (detonate_at is networked once fuse starts)
        for (const auto& m : obs.mines) {
            if (m.owner == seat) continue;
            if (m.detonate_at < 0) continue;
            double d = norm(me->pos - m.pos);
            if (d < SKILLS[FIRE_MINE].radius + BODY_R + 0.6)
                add(me->pos - m.pos, std::clamp(1.2 - d / 3.0, 0.4, 1.0));
        }
        // meteor warnings (only the final 6 ticks are visible to enemies)
        for (const auto& w : obs.warnings) {
            if (w.skill != METEOR || w.owner == seat) continue;
            double d = norm(me->pos - w.pos);
            if (d < w.radius + BODY_R + 0.8 && T <= w.fire_tick + 2)
                add(me->pos - w.pos, std::clamp(1.3 - d / (w.radius + 1.0), 0.5, 1.0));
        }
        // enemy gravity fields: walk out
        for (const auto& f : obs.fields) {
            if (f.owner == seat) continue;
            if (T > f.end_tick) continue;
            double d = norm(me->pos - f.pos);
            if (d < f.radius + BODY_R)
                add(me->pos - f.pos, 0.55);
        }
        if (norm2(acc) > EPS) dir = limit(acc, 1.0);
        return std::clamp(urg, 0.0, 1.0);
    }

    double preferred_range() const {
        if (has(SHOCKWAVE) || has(RUSH) || has(FIRE_MINE)) return 4.2;
        double mx = 0;
        for (int s : chosen) {
            if (s == FROSTBOLT || s == FIREBALL) mx = std::max(mx, (double)SKILLS[s].range);
            else if (s == LIGHTNING || s == MAGMA_ORB || s == HOOK) mx = std::max(mx, 15.0);
            else if (s == ARCANE_LANCE || s == BOOMERANG) mx = std::max(mx, 11.0);
            else if (s == FIRE_BARRAGE) mx = std::max(mx, 8.5);
            else if (s == METEOR || s == GRAVITY) mx = std::max(mx, 14.0);
        }
        if (mx <= 0) mx = 12;
        return std::clamp(mx * 0.52, 3.8, 9.0);
    }

    // Direction toward the local interior of the safe set (ring centre / island core).
    Vec interior_dir() const {
        Vec p = me->pos;
        if (gi.map.islands.empty())
            return norm2(p) > EPS ? unit(p) * -1.0 : Vec{1, 0};
        double best = -INF;
        Vec target{};
        for (const auto& c : gi.map.islands) {
            double depth = c.radius - norm(p - c.pos);
            if (depth > best) { best = depth; target = c.pos; }
        }
        if (T < gi.map.bridge_until && gi.map.bridge_length > 0 &&
            std::abs(p.x) <= gi.map.bridge_length && std::abs(p.y) <= gi.map.bridge_width) {
            double depth = std::min(gi.map.bridge_length - std::abs(p.x),
                                    gi.map.bridge_width - std::abs(p.y));
            if (depth > best) { best = depth; target = {0, 0}; }
        }
        if (best > 0.0 && norm2(target - p) > EPS) return unit(target - p);
        Vec q = deepest_safe(p, 10.0);
        return norm2(q - p) > EPS ? unit(q - p) : (norm2(p) > EPS ? unit(p) * -1.0 : Vec{1, 0});
    }

    Vec combat_move(const Observation& obs, int /*tgt*/, const Est& es, double dist) {
        Vec to = es.pos - me->pos;
        if (dist < EPS) to = {1, 0};
        Vec radial = unit(to);
        Vec tangent = perp(radial) * strafe_sign;
        double pref = preferred_range();
        double approach = std::clamp((dist - pref) / 3.0, -1.0, 1.0);
        double strafe_w = (dist > pref + 1.5) ? 0.35 : 0.8;
        Vec move = radial * approach + tangent * strafe_w;

        // rune attraction when close and not threatened
        for (const auto& r : obs.runes) {
            double rd = norm(r.pos - me->pos);
            if (rd < 5.5 && clearance(me->pos) > 1.2) {
                double enemy_near = INF;
                for (const auto& e : obs.players)
                    if (e.alive && e.team != me->team)
                        enemy_near = std::min(enemy_near, norm(e.pos - me->pos));
                if (enemy_near > 4.5 || me->hp < 90)
                    move += unit(r.pos - me->pos) * (0.55 * (1 - rd / 7.0));
            }
        }

        // Inner-position bias: when the enemy is more central (or we are near an
        // edge), never voluntarily drift outward -- incoming knockback would then
        // send us into lava. Strip the outward component, keep tangential strafe.
        double my_cl = clearance(me->pos);
        double en_cl = clearance(es.pos);
        bool outer_than_enemy = en_cl > my_cl + 0.5;
        if (outer_than_enemy || my_cl < 8.0) {
            Vec idir = interior_dir();
            double inward_amt = dot(move, idir);
            if (inward_amt < 0.30) {
                Vec tang = perp(idir);
                double t_amt = dot(move, tang);
                move = idir * 0.35 + tang * t_amt;
            }
        }
        return limit(move, 1.0);
    }

    // ---------- shield reaction ----------
    bool need_shield(const Observation& obs) const {
        if (!has(SHIELD) || cd(SHIELD) > T || me->shield_end > T + 2) return false;
        for (const auto& s : obs.projectiles) {
            if (s.owner == seat) continue;
            if (s.owner >= 0 && s.owner < (int)obs.players.size() &&
                obs.players[s.owner].team == me->team) continue;
            if (s.reflected) continue;
            int age = std::clamp(T - s.sample_tick, 0, ENEMY_MAX_AGE);
            Vec sp = s.pos + s.velocity * (age * STEP);
            double t = physics::contact(sp - me->pos, s.velocity - me->velocity,
                                       s.radius + SKILLS[SHIELD].radius, 0.30);
            if (std::isfinite(t) && t <= 0.22) return true;
        }
        for (const auto& w : obs.warnings) {
            if (w.owner == seat || w.skill != METEOR) continue;
            if (T <= w.fire_tick + 1 && norm(me->pos - w.pos) < w.radius + BODY_R)
                return true;
        }
        return false;
    }

    // ---------- main decision ----------
    Action decide_impl(const Observation& obs) {
        T = obs.tick;
        obs_radius = obs.radius;
        me = &obs.self();
        Action act;

        if (!me->alive) return act;

        // strafe jitter timer (deterministic, not seat-brained)
        if (T >= next_flip) {
            strafe_sign *= -1;
            next_flip = T + 18 + ((T * 7 + seat * 31) % 22);
        }

        // target bookkeeping
        int tgt = choose_target(obs);
        locked_target = tgt;
        const PlayerView* ep = nullptr;
        Est es{};
        double dist = INF;
        if (tgt >= 0) {
            ep = &obs.players[tgt];
            es = estimate_enemy(*ep);
            dist = norm(es.pos - me->pos);
        }

        // ----- movement blend -----
        Vec move{};
        if (me->cast == DRAIN) {
            move = {}; // stand still to finish drain; any danger movement cancels it
        } else if (ep) {
            move = combat_move(obs, tgt, es, dist);
        }

        double cl = clearance(me->pos);
        int worst_kb = ep ? threat_kb[ep->seat] : 0;
        // Knockback slide is ~kb*0.42 m; keep a kb-aware buffer, but on island
        // maps the walkable ground itself is small so cap by edge depth.
        double buf_cap = gi.map.islands.empty() ? obs_radius * 0.55 : 3.4;
        double buf = std::clamp(2.2 + worst_kb * 0.15, 2.4, buf_cap);

        // Predict ~0.7s of current motion (decay knockback) to catch knockback slides.
        Vec pred = me->pos;
        {
            Vec kb = me->knockback;
            Vec base = me->velocity - kb;
            for (int k = 0; k < 14; ++k) {
                kb = kb * 0.88;
                pred += (base + kb) * STEP;
            }
        }
        double cl_pred = clearance(pred);
        double outward_speed = ep && norm2(me->pos) > EPS
                                   ? dot(me->velocity, unit(me->pos)) : 0.0;

        bool hard_danger = (cl < buf) || (cl_pred < buf - 1.2);
        bool lethal = (cl < -0.4) || (cl_pred < -2.0) ||
                      (cl < 1.0 && outward_speed > 7.0);

        Vec dodge_d{};
        double dodge_u = dodge_vector(obs, dodge_d);

        if (lethal) {
            Vec q = deepest_safe(me->pos, 9.0);
            Vec d = q - me->pos;
            Vec sd = norm2(d) > EPS ? unit(d) : safety_dir(cl);
            move = sd;
            if (dodge_u > 0.5) move = limit(sd * 0.7 + dodge_d * 0.5, 1.0);
        } else if (hard_danger) {
            Vec q = deepest_safe(me->pos, 8.0);
            Vec inward = norm2(q - me->pos) > EPS ? unit(q - me->pos) : safety_dir(cl);
            Vec tang = perp(inward) * strafe_sign;
            Vec safe_move = limit(inward * 0.85 + tang * 0.35, 1.0);
            double w = std::clamp((buf - std::min(cl, cl_pred)) / buf, 0.45, 0.95);
            move = move * (1 - w) + safe_move * w;
            if (dodge_u > 0.05) {
                double dw = std::clamp(dodge_u, 0.0, 0.9);
                move = move * (1 - dw) + dodge_d * dw;
            }
        } else if (dodge_u > 0.05) {
            double w = std::clamp(dodge_u, 0.0, 0.9);
            move = move * (1 - w) + dodge_d * w;
        }
        act.move = limit(move, 1.0);

        // ----- instant shield (works during gcd/windup) -----
        if (need_shield(obs)) {
            act.skill = SHIELD;
            act.target = me->pos;
            return act;
        }

        bool in_gravity = false;
        for (const auto& f : obs.fields)
            if (f.owner != seat && T <= f.end_tick &&
                norm(me->pos - f.pos) < f.radius + BODY_R) { in_gravity = true; break; }

        bool can_start = me->gcd_end <= T && me->cast < 0 && me->rush_end <= T;

        // ----- emergency mobility / displacement (only real lethal danger) -----
        if (lethal && !in_gravity && can_start) {
            if (ready(TELEPORT)) {
                Vec q = deepest_safe(me->pos, SKILLS[TELEPORT].range - 0.4);
                if (clearance(q) > cl + 1.2 || norm(q - me->pos) > 3.0) {
                    act.move = unit(q - me->pos);
                    act.skill = TELEPORT;
                    act.target = q;
                    return act;
                }
            }
            if (ready(WIND_STEP)) {
                Vec q = deepest_safe(me->pos, SKILLS[WIND_STEP].range - 0.3);
                if (clearance(q) > cl + 0.8 || norm(q - me->pos) > 2.0) {
                    act.move = unit(q - me->pos);
                    act.skill = WIND_STEP;
                    act.target = q;
                    return act;
                }
            }
            if (ready(RUSH)) {
                Vec rd = safety_dir(cl);
                act.move = rd;
                act.skill = RUSH;
                act.target = me->pos + rd * SKILLS[RUSH].range;
                return act;
            }
            if (ready(SWAP) && ep && dist < SKILLS[SWAP].range - 1.0) {
                Vec aim = intercept(me->pos, es.pos, es.vel, SKILLS[SWAP].speed,
                                    SKILLS[SWAP].windup * STEP);
                if (gi.map.safe(es.pos, obs_radius, T) &&
                    clearance(es.pos) > cl + 1.0) {
                    act.skill = SWAP;
                    act.target = aim;
                    return act;
                }
            }
        }

        if (!can_start) return act;
        // Fully stop committing to casts only when close to/over the lava or
        // a predicted slide crosses the edge; moderate risk still allows
        // short casts while the movement blend keeps repositioning.
        if (lethal || cl < 1.4f || cl_pred < -1.0f) return act;
        if (!ep) return act;

        // ----- offensive decisions -----
        auto speed_of = [&](int s) { return (double)SKILLS[s].speed; };
        auto wind_of = [&](int s) { return SKILLS[s].windup; };

        bool tgt_shield = ep->shield_end > T + 1;
        bool tgt_slowed = ep->slow_end > T;
        bool tgt_rushing = ep->rush_end > T;
        Vec origin;
        double horizon = 0;
        Vec P;

        auto aim_dir_skill = [&](int s, double delay_extra = 0.0) -> Vec {
            origin = future_self(act.move, wind_of(s), s == FIRE_BARRAGE);
            double delay = wind_of(s) * STEP + delay_extra;
            P = intercept(origin, es.pos, es.vel, speed_of(s), delay, &horizon);
            return P;
        };
        double d_fire = 0; // predicted distance from current pos at intercept

        // Cluster count for AoE value (FFA).
        auto cluster = [&](Vec c, double rad) {
            int n = 0;
            for (const auto& o : obs.players) {
                if (o.seat == seat || !o.alive || o.team == me->team) continue;
                Est oe = estimate_enemy(o);
                if (norm(oe.pos - c) <= rad) ++n;
            }
            return n;
        };

        // 1) Frost first to set up, unless already slowed (then burst now).
        if (ready(FROSTBOLT) && !tgt_shield) {
            aim_dir_skill(FROSTBOLT);
            d_fire = norm(P - me->pos);
            double wall = ray_block(origin, unit(P - origin), SKILLS[FROSTBOLT].radius, d_fire);
            if (d_fire <= SKILLS[FROSTBOLT].range - 0.4 &&
                (wall >= d_fire - 0.4 || d_fire < 3.0)) {
                act.skill = FROSTBOLT;
                act.target = me->pos + unit(P - origin) * SKILLS[FROSTBOLT].range;
                return act;
            }
        }

        // 2) Lightning: hidden delayed line, high burst; best into slow / controlled target.
        if (ready(LIGHTNING) && !tgt_shield) {
            // windup 3 ticks + 6 tick warning before the line resolves
            origin = future_self(act.move, SKILLS[LIGHTNING].windup);
            double delay = (SKILLS[LIGHTNING].windup + 6) * STEP;
            P = intercept(origin, es.pos, es.vel, 1e9, delay, &horizon); // velocity lead only
            d_fire = norm(P - origin);
            Vec dir = unit(P - origin);
            double wall = ray_block(origin, dir, SKILLS[LIGHTNING].radius,
                                    SKILLS[LIGHTNING].range);
            double reach = std::min((double)SKILLS[LIGHTNING].range, wall);
            if (d_fire <= reach - 0.3 && (tgt_slowed || dist < 12.5 || tgt_rushing)) {
                act.skill = LIGHTNING;
                act.target = me->pos + dir * SKILLS[LIGHTNING].range;
                return act;
            }
        }

        // 3) Gravity zone: lead the field; strong vs slow / clustered / edge.
        if (ready(GRAVITY)) {
            double delay = SKILLS[GRAVITY].windup * STEP;
            P = predict(es.pos, es.vel, delay);
            d_fire = norm(P - me->pos);
            int clu = cluster(P, SKILLS[GRAVITY].radius);
            bool edge_cut = !gi.map.safe(P, obs_radius, T + 30) ||
                            clearance(P) < 2.2;
            if (d_fire <= SKILLS[GRAVITY].range - 0.5 &&
                (clu >= 2 || tgt_slowed || edge_cut || dist < 9.0)) {
                act.skill = GRAVITY;
                act.target = P;
                return act;
            }
        }

        // 4) Magma orb: heavy pierce knockback, great near edges / clusters.
        if (ready(MAGMA_ORB) && !tgt_shield) {
            aim_dir_skill(MAGMA_ORB);
            d_fire = norm(P - me->pos);
            bool edge = clearance(P) < 3.2 || !gi.map.safe(P, obs_radius, T + 10);
            int clu = cluster(P, 2.0);
            if (d_fire <= SKILLS[MAGMA_ORB].range - 0.5 &&
                (edge || clu >= 2 || dist < 13.0)) {
                act.skill = MAGMA_ORB;
                act.target = me->pos + unit(P - origin) * SKILLS[MAGMA_ORB].range;
                return act;
            }
        }

        // 5) Arcane lance: homing heavy shot (LOS gated).
        if (ready(ARCANE_LANCE) && !tgt_shield) {
            aim_dir_skill(ARCANE_LANCE);
            d_fire = norm(P - me->pos);
            double wall = ray_block(origin, unit(P - origin), SKILLS[ARCANE_LANCE].radius, d_fire);
            if (d_fire <= SKILLS[ARCANE_LANCE].range - 0.5 && wall >= d_fire - 0.5) {
                act.skill = ARCANE_LANCE;
                act.target = P;
                return act;
            }
        }

        // 6) Hook: pull + silence; clear LOS only (pillar hit pulls us).
        if (ready(HOOK) && !tgt_shield && dist > 2.5) {
            aim_dir_skill(HOOK);
            d_fire = norm(P - me->pos);
            double wall = ray_block(origin, unit(P - origin), SKILLS[HOOK].radius, d_fire);
            if (d_fire <= SKILLS[HOOK].range - 0.5 && wall >= d_fire - 0.4) {
                act.skill = HOOK;
                act.target = me->pos + unit(P - origin) * SKILLS[HOOK].range;
                return act;
            }
        }

        // 7) Fire barrage: close spray, best slowed / point blank.
        if (ready(FIRE_BARRAGE) && !tgt_shield) {
            aim_dir_skill(FIRE_BARRAGE);
            d_fire = norm(P - me->pos);
            if (d_fire <= SKILLS[FIRE_BARRAGE].range - 0.3 &&
                (tgt_slowed || d_fire < 6.5)) {
                act.skill = FIRE_BARRAGE;
                act.target = me->pos + unit(P - origin) * SKILLS[FIRE_BARRAGE].range;
                return act;
            }
        }

        // 8) Boomerang mid range.
        if (ready(BOOMERANG) && !tgt_shield) {
            aim_dir_skill(BOOMERANG);
            d_fire = norm(P - me->pos);
            if (d_fire <= SKILLS[BOOMERANG].range - 0.3) {
                act.skill = BOOMERANG;
                act.target = me->pos + unit(P - origin) * SKILLS[BOOMERANG].range;
                return act;
            }
        }

        // 9) Shockwave point-blank defense / knockback.
        if (ready(SHOCKWAVE)) {
            double future_d = dist - norm(es.vel - me->velocity) * 0.1;
            bool close_proj = false;
            for (const auto& s : obs.projectiles) {
                if (s.owner == seat) continue;
                if (norm(s.pos - me->pos) < 3.4) { close_proj = true; break; }
            }
            if (future_d < SKILLS[SHOCKWAVE].radius - 0.3 || close_proj) {
                act.skill = SHOCKWAVE;
                act.target = me->pos;
                return act;
            }
        }

        // 10) Rush engage / ring-out.
        if (ready(RUSH) && dist < 5.0 && !in_gravity) {
            P = intercept(me->pos, es.pos, es.vel, 16.0, SKILLS[RUSH].windup * STEP);
            Vec dir = unit(P - me->pos);
            act.skill = RUSH;
            act.target = me->pos + dir * SKILLS[RUSH].range;
            return act;
        }

        // 11) Meteor: only slowed / trapped / clustered (enemy gets final warning).
        if (ready(METEOR)) {
            double delay = (SKILLS[METEOR].windup + 20) * STEP;
            P = predict(es.pos, es.vel, delay * 0.35); // lead initial motion; warning does rest
            d_fire = norm(P - me->pos);
            int clu = cluster(P, SKILLS[METEOR].radius);
            bool trapped = tgt_slowed || in_gravity || dist < 5.0;
            if (d_fire <= SKILLS[METEOR].range - 0.5 &&
                norm(me->pos - P) > SKILLS[METEOR].radius + 1.2 &&
                (clu >= 2 || trapped)) {
                act.skill = METEOR;
                act.target = P;
                return act;
            }
        }

        // 12) Fire mine between us and a close chaser.
        if (ready(FIRE_MINE) && dist < 6.5) {
            P = es.pos + es.vel * 0.3;
            if (norm(P - me->pos) <= SKILLS[FIRE_MINE].range && gi.map.open(P, 0)) {
                act.skill = FIRE_MINE;
                act.target = P;
                return act;
            }
        }

        // 13) Drain when safe and wounded.
        if (ready(DRAIN) && me->hp < 95 && dist > 9.0 && clearance(me->pos) > 2.0) {
            act.move = {};
            act.skill = DRAIN;
            act.target = me->pos;
            return act;
        }

        // 14) Free fireball fallback (lead). Avoid feeding an active shield.
        if (ready(FIREBALL) && !tgt_shield) {
            aim_dir_skill(FIREBALL);
            d_fire = norm(P - me->pos);
            double wall = ray_block(origin, unit(P - origin), SKILLS[FIREBALL].radius, d_fire);
            if (d_fire <= SKILLS[FIREBALL].range - 0.5 && wall >= d_fire - 0.3) {
                act.skill = FIREBALL;
                act.target = me->pos + unit(P - origin) * SKILLS[FIREBALL].range;
                return act;
            }
        }

        return act;
    }

    Action decide(const Observation& obs) {
        Action a = decide_impl(obs);
        if (std::getenv("WB_LOG")) {
            static std::ofstream log(std::getenv("WB_LOG"), std::ios::app);
            const auto& s = obs.self();
            log << obs.tick << " hp=" << (int)s.hp << " p=(" << s.pos.x << "," << s.pos.y
                << ") R=" << obs.radius << " cl=" << clearance(s.pos)
                << " v=(" << s.velocity.x << "," << s.velocity.y << ")"
                << " kb=" << norm(s.knockback) << " mv=(" << a.move.x << "," << a.move.y << ")"
                << " sk=" << a.skill << " gcd=" << s.gcd_end << " cast=" << s.cast
                << " tele=" << s.cd_end[TELEPORT] << " wind=" << s.cd_end[WIND_STEP]
                << " rush=" << s.cd_end[RUSH] << "\n";
        }
        return a;
    }
};

WARLOCK_MAIN(Bot)
