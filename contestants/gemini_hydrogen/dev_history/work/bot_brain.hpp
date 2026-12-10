#ifndef BOT_BRAIN_HPP
#define BOT_BRAIN_HPP

#include "warlock.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace brain {

using namespace warlock;

struct Config {
    Build build = {FROSTBOLT, LIGHTNING, TELEPORT};
    double aggro = 1.0;
    double safe_weight = 1.0;
    double preferred_dist = 10.0;
    double drain_hp_thresh = 146.0;
    bool use_wall_hook = true;
};

struct EnemyMem {
    bool init = false;
    int last_sample_tick = -1;
    Vec last_pos{};
    Vec last_vel{};
    int prev_shield_end = 0;
    int prev_rush_end = 0;
    int prev_armor_end = 0;
    int prev_cast = -1;
    int cast_start_est = -100;
    double prev_hp = MAX_HP;

    // Circular buffer of last 12 sample positions for oscillation/efficiency analysis
    static constexpr int HIST_N = 12;
    std::array<Vec, HIST_N> hist_pos{};
    std::array<int, HIST_N> hist_tick{};
    int hist_cnt = 0;

    std::array<int, SKILL_COUNT> est_cd_end{};
    std::array<bool, SKILL_COUNT> has_skill{};

    // Reconstructed state at current obs.tick
    Vec pos{};
    Vec vel{};
    Vec kb{};
    Vec mean_vol_vel{};
    double efficiency = 1.0; // 1 = straight line, ~0 = rapid zig-zag
    int shield_left = 0;
    int rush_left = 0;
    int armor_left = 0;
    int slow_left = 0;
    bool casting = false;
};

struct Threat {
    enum Type { PROJ, FROST_BLAST, METEOR_WARN, MINE_BLAST, GRAVITY_CORE, RUSH_THREAT };
    Type type;
    int owner;
    int skill;
    double radius;
    double damage;
    double knockback;
    int start_tick;
    int end_tick;
    std::array<Vec, 18> pts{};
    int n_pts = 0;
};

class GenericBot {
public:
    Config cfg;
    GameInfo info;
    Build chosen;
    std::array<bool, SKILL_COUNT> own_skill{};
    std::array<EnemyMem, MAX_PLAYERS> enemies{};
    std::vector<int> seen_proj_ids;
    std::vector<int> seen_field_ids;
    std::vector<int> seen_warn_ids;
    std::vector<RuneView> prev_runes;
    double last_any_damage_tick = 0.0;
    std::array<double, MAX_PLAYERS> prev_all_hp{};

    explicit GenericBot(Config c = {}) : cfg(std::move(c)) {}

    Build choose_build(const GameInfo&) {
        return cfg.build;
    }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
        own_skill.fill(false);
        for (int s : chosen) {
            if (s >= 0 && s < SKILL_COUNT) own_skill[s] = true;
        }
        enemies = {};
        for (int i = 0; i < gi.count; ++i) {
            prev_all_hp[i] = MAX_HP;
            if (i != gi.seat && gi.teams[i] != gi.teams[gi.seat]) {
                enemies[i].has_skill.fill(false);
                if (i < int(gi.builds.size())) {
                    for (int s : gi.builds[i]) {
                        if (s >= 0 && s < SKILL_COUNT) enemies[i].has_skill[s] = true;
                    }
                }
            }
        }
        seen_proj_ids.clear();
        seen_field_ids.clear();
        seen_warn_ids.clear();
        prev_runes.clear();
        last_any_damage_tick = 0.0;
    }

    // Zero-allocation earliest wall collision
    bool first_wall_hit(Vec p, Vec v, double radius, double horizon, double& out_t, Vec& out_n) const {
        bool hit = false;
        double best_t = horizon + EPS;
        const double bound = info.map.bound - radius;
        auto plane = [&](double coord, double spd, Vec normal) {
            if (spd <= EPS) return;
            double t = (bound - coord) / spd;
            if (t <= best_t) {
                best_t = std::clamp(t, 0.0, horizon);
                out_n = normal;
                hit = true;
            }
        };
        plane(p.x, v.x, {-1, 0});
        plane(-p.x, -v.x, {1, 0});
        plane(p.y, v.y, {0, -1});
        plane(-p.y, -v.y, {0, 1});
        for (const auto& c : info.map.walls) {
            Vec offset = p - c.pos;
            double r = radius + c.radius;
            if (norm2(offset) <= r * r + EPS && dot(offset, v) >= -EPS) continue;
            double t = physics::contact(offset, v, r, horizon);
            if (std::isfinite(t) && t <= best_t) {
                best_t = t;
                out_n = unit(offset + v * t);
                hit = true;
            }
        }
        out_t = best_t;
        return hit;
    }

    double ray_wall_dist(Vec origin, Vec dir, double max_dist, double radius) const {
        double t = max_dist;
        Vec n{};
        if (first_wall_hit(origin, dir, radius, max_dist, t, n)) return t;
        return max_dist;
    }

    double safe_margin(Vec p, double ring, int tick) const {
        if (ring <= 0.0) return -norm(p) - 10.0;
        double ring_m = ring - norm(p);
        if (info.map.islands.empty()) return ring_m;

        double isle_m = -1e9;
        for (const auto& a : info.map.islands) {
            isle_m = std::max(isle_m, a.radius - norm(p - a.pos));
        }
        if (tick < info.map.bridge_until && info.map.bridge_length > 0 && info.map.bridge_width > 0) {
            double dx = std::abs(p.x) - info.map.bridge_length;
            double dy = std::abs(p.y) - info.map.bridge_width;
            double rect_sd = (dx <= 0 && dy <= 0) ? -std::max(dx, dy)
                                                 : -std::hypot(std::max(0.0, dx), std::max(0.0, dy));
            isle_m = std::max(isle_m, rect_sd);
        }
        return std::min(ring_m, isle_m);
    }

    double wall_margin(Vec p, double r = BODY_R) const {
        double m = std::min(info.map.bound - r - std::abs(p.x),
                            info.map.bound - r - std::abs(p.y));
        for (const auto& w : info.map.walls) {
            m = std::min(m, norm(p - w.pos) - (w.radius + r));
        }
        return m;
    }

    bool is_safe(Vec p, double ring, int tick) const { return info.map.safe(p, ring, tick); }
    bool is_open(Vec p, double r = BODY_R) const { return info.map.open(p, r); }

    double future_ring(const Observation& obs, int future_tick) const {
        if (future_tick >= 1400) return 0.0;
        int dt = std::max(0, future_tick - obs.tick);
        if (obs.tick + dt <= 160) return obs.radius;
        int active_dt = std::min(dt, std::max(0, obs.tick + dt - 160));
        double rate = (obs.tick - last_any_damage_tick >= 150) ? 2.0 : 1.0;
        double dr_per_tick = (obs.radius > 3.0) ? ((info.initial_ring - 3.0) / 1000.0) : (3.0 / 240.0);
        return std::max(0.0, obs.radius - active_dt * rate * dr_per_tick);
    }

    Vec find_safe_anchor(const Observation& obs, Vec from, int look_ticks) const {
        double r_fut = future_ring(obs, obs.tick + look_ticks);
        int t_fut = obs.tick + look_ticks;
        Vec best = {0, 0};
        double best_score = -1e9;

        auto eval_cand = [&](Vec p) {
            if (!is_open(p, BODY_R + 0.05)) return;
            double m = safe_margin(p, r_fut, t_fut);
            double wm = std::min(1.5, wall_margin(p));
            double bridge_pen = 0.0;
            if (!info.map.islands.empty() && obs.tick >= info.map.bridge_until - 45) {
                bool on_island = false;
                for (const auto& a : info.map.islands) {
                    if (norm(p - a.pos) <= a.radius - 0.5) { on_island = true; break; }
                }
                if (!on_island) bridge_pen = 14.0;
            }
            double dist_cost = 0.03 * norm(p - from);
            // Strongly prefer non-icy ground!
            double ice_pen = (info.map.friction(p, r_fut, info.initial_ring, t_fut) > 0.90) ? 1.8 : 0.0;
            double sc = m + 0.20 * wm - dist_cost - bridge_pen - ice_pen;
            if (sc > best_score) { best_score = sc; best = p; }
        };

        eval_cand({0, 0});
        for (const auto& a : info.map.islands) {
            eval_cand(a.pos);
            double d = norm(a.pos);
            if (d > EPS) {
                Vec u = a.pos / d;
                double x_lo = std::max(-r_fut, d - a.radius);
                double x_hi = std::min(r_fut, d + a.radius);
                if (x_hi > x_lo) {
                    for (double f : {0.15, 0.35, 0.5, 0.65, 0.85}) eval_cand(u * (x_lo + f * (x_hi - x_lo)));
                }
            }
        }
        for (int k = 0; k < 12; ++k) {
            Vec dir = rotate({1, 0}, 2 * PI * k / 12.0);
            for (double rad : {0.20 * r_fut, 0.45 * r_fut, 0.70 * r_fut}) eval_cand(dir * rad);
            for (double rad : {2.0, 4.5, 7.0}) eval_cand(from + dir * rad);
        }
        if (best_score < -1e8 && !info.map.islands.empty()) {
            double bd = INF;
            for (const auto& a : info.map.islands) {
                double d = norm(a.pos - from);
                if (d < bd) { bd = d; best = a.pos; }
            }
        }
        return best;
    }

    void sim_self_step(Vec& p, Vec& kb, Vec& pull, Vec input, double slow_mult,
                       double ring, int tick, const Observation& obs) const {
        double frac = 1.0;
        if (norm2(kb) > RUN_V * RUN_V) frac = std::min(frac, 0.30);
        frac *= slow_mult;
        // Apply enemy Gravity field pull accurately!
        Vec grav_f{};
        bool in_g = false;
        for (const auto& f : obs.fields) {
            if (f.owner >= 0 && obs.players[f.owner].team == obs.self().team) continue;
            if (f.end_at <= tick + EPS) continue;
            Vec off = f.pos - p;
            double reach = f.radius + BODY_R;
            if (norm2(off) <= reach * reach) {
                grav_f = unit(off) * 11.5;
                in_g = true;
                break;
            }
        }
        if (in_g) pull = limit(pull + grav_f * DT, 5.5);
        else pull = {};

        Vec vel = input * (RUN_V * frac) + kb + pull;
        double hit_t = DT;
        Vec n{};
        if (first_wall_hit(p, vel, BODY_R, DT, hit_t, n)) {
            p += vel * hit_t;
            Vec v2 = physics::along_wall(vel, n);
            p += v2 * std::max(0.0, DT - hit_t);
        } else {
            p += vel * DT;
        }
        double fr = info.map.friction(p, ring, info.initial_ring, tick);
        kb = kb * fr;
        if (norm2(kb) < 0.0025) kb = {};
    }

    void sim_self_step(Vec& p, Vec& kb, Vec input, double slow_mult, double ring, int tick) const {
        double frac = 1.0;
        if (norm2(kb) > RUN_V * RUN_V) frac = std::min(frac, 0.30);
        frac *= slow_mult;
        Vec vel = input * (RUN_V * frac) + kb;
        double hit_t = DT;
        Vec n{};
        if (first_wall_hit(p, vel, BODY_R, DT, hit_t, n)) {
            p += vel * hit_t;
            Vec v2 = physics::along_wall(vel, n);
            p += v2 * std::max(0.0, DT - hit_t);
        } else {
            p += vel * DT;
        }
        double fr = info.map.friction(p, ring, info.initial_ring, tick);
        kb = kb * fr;
        if (norm2(kb) < 0.0025) kb = {};
    }

    bool seen_id(std::vector<int>& bag, int id) const {
        for (int x : bag) if (x == id) return true;
        bag.push_back(id);
        if (bag.size() > 256) bag.erase(bag.begin(), bag.begin() + 128);
        return false;
    }

    void update_tracking(const Observation& obs) {
        const auto& self = obs.self();
        for (int i = 0; i < int(obs.players.size()); ++i) {
            const auto& p = obs.players[i];
            if (p.hp < prev_all_hp[i] - EPS) last_any_damage_tick = obs.tick;
            prev_all_hp[i] = p.hp;
        }

        for (const auto& pr : prev_runes) {
            bool still = false;
            for (const auto& r : obs.runes) if (r.id == pr.id) { still = true; break; }
            if (!still) {
                for (const auto& p : obs.players) {
                    if (p.team == self.team || !p.alive) continue;
                    if (norm(p.pos - pr.pos) < 2.2) {
                        for (int s = 0; s < SKILL_COUNT; ++s) {
                            if (enemies[p.seat].est_cd_end[s] > obs.tick)
                                enemies[p.seat].est_cd_end[s] = obs.tick + (enemies[p.seat].est_cd_end[s] - obs.tick) / 2;
                        }
                    }
                }
            }
        }
        prev_runes = obs.runes;

        for (const auto& s : obs.projectiles) {
            if (s.owner >= 0 && s.owner < int(obs.players.size()) && obs.players[s.owner].team != self.team && !s.reflected) {
                if (!seen_id(seen_proj_ids, s.id)) {
                    int fire_t = s.sample_tick - 1;
                    int start_t = fire_t - SKILLS[s.skill].windup;
                    int cd = start_t + SKILLS[s.skill].cooldown;
                    if (s.skill != FIRE_BARRAGE || cd > enemies[s.owner].est_cd_end[s.skill]) {
                        enemies[s.owner].est_cd_end[s.skill] = std::max(enemies[s.owner].est_cd_end[s.skill], cd);
                    }
                }
            }
        }
        for (const auto& f : obs.fields) {
            if (f.owner >= 0 && f.owner < int(obs.players.size()) && obs.players[f.owner].team != self.team) {
                if (!seen_id(seen_field_ids, f.id)) {
                    int start_t = f.end_tick - 42 - SKILLS[GRAVITY].windup;
                    enemies[f.owner].est_cd_end[GRAVITY] = std::max(enemies[f.owner].est_cd_end[GRAVITY], start_t + SKILLS[GRAVITY].cooldown);
                }
            }
        }
        for (const auto& w : obs.warnings) {
            if (w.owner >= 0 && w.owner < int(obs.players.size()) && obs.players[w.owner].team != self.team && w.skill == METEOR) {
                if (!seen_id(seen_warn_ids, w.id)) {
                    int start_t = w.fire_tick - 20 - SKILLS[METEOR].windup;
                    enemies[w.owner].est_cd_end[METEOR] = std::max(enemies[w.owner].est_cd_end[METEOR], start_t + SKILLS[METEOR].cooldown);
                }
            }
        }

        for (const auto& p : obs.players) {
            if (p.team == self.team || !p.alive) continue;
            auto& em = enemies[p.seat];
            if (p.shield_end > em.prev_shield_end)
                em.est_cd_end[SHIELD] = std::max(em.est_cd_end[SHIELD], p.shield_end - 10 + SKILLS[SHIELD].cooldown);
            if (p.rush_end > em.prev_rush_end)
                em.est_cd_end[RUSH] = std::max(em.est_cd_end[RUSH], p.rush_end - 6 - SKILLS[RUSH].windup + SKILLS[RUSH].cooldown);
            if (p.armor_end > em.prev_armor_end)
                em.est_cd_end[DRAIN] = std::max(em.est_cd_end[DRAIN], p.armor_end - 40 - SKILLS[DRAIN].windup + SKILLS[DRAIN].cooldown);

            if (em.init && p.sample_tick > em.last_sample_tick) {
                double dt = (p.sample_tick - em.last_sample_tick) * DT;
                if (norm(p.pos - em.last_pos) > std::max(1.8, norm(p.velocity) * dt + 1.2) && p.rush_end <= p.sample_tick) {
                    if (em.has_skill[TELEPORT] && em.est_cd_end[TELEPORT] <= p.sample_tick)
                        em.est_cd_end[TELEPORT] = p.sample_tick - 1 + SKILLS[TELEPORT].cooldown;
                    else if (em.has_skill[WIND_STEP] && em.est_cd_end[WIND_STEP] <= p.sample_tick)
                        em.est_cd_end[WIND_STEP] = p.sample_tick - 1 + SKILLS[WIND_STEP].cooldown;
                }
            }
            if (p.cast >= 0 && em.prev_cast < 0) em.cast_start_est = p.sample_tick;

            // Update position history buffer for oscillation/straight-line detection
            if (!em.init || p.sample_tick > em.last_sample_tick) {
                int idx = em.hist_cnt % EnemyMem::HIST_N;
                em.hist_pos[idx] = p.pos;
                em.hist_tick[idx] = p.sample_tick;
                ++em.hist_cnt;
            }

            em.prev_shield_end = p.shield_end;
            em.prev_rush_end = p.rush_end;
            em.prev_armor_end = p.armor_end;
            em.prev_cast = p.cast;
            em.last_sample_tick = p.sample_tick;
            em.last_pos = p.pos;
            em.last_vel = p.velocity;
            em.prev_hp = p.hp;
            em.init = true;

            // Compute straightness efficiency over last ~8 ticks
            int look = std::min(em.hist_cnt - 1, 8);
            Vec net_vel{};
            double eff = 1.0;
            if (look >= 3) {
                int i_now = (em.hist_cnt - 1) % EnemyMem::HIST_N;
                int i_old = (em.hist_cnt - 1 - look) % EnemyMem::HIST_N;
                double span = std::max(DT, (em.hist_tick[i_now] - em.hist_tick[i_old]) * DT);
                Vec net = em.hist_pos[i_now] - em.hist_pos[i_old];
                double path_len = 0.0;
                for (int k = 0; k < look; ++k) {
                    int ia = (em.hist_cnt - 1 - k) % EnemyMem::HIST_N;
                    int ib = (em.hist_cnt - 2 - k) % EnemyMem::HIST_N;
                    path_len += norm(em.hist_pos[ia] - em.hist_pos[ib]);
                }
                eff = (path_len > 0.4) ? std::clamp(norm(net) / path_len, 0.0, 1.0) : 1.0;
                net_vel = net / span;
            }

            // Reconstruct current position at obs.tick using knockback + damped oscillation-aware voluntary velocity
            Vec pos = p.pos;
            Vec kb = p.knockback;
            Vec inst_vol = limit(p.velocity - kb, RUN_V);
            Vec blended_vol = (eff < 0.65 && norm(kb) < 3.0) ? (net_vel - kb * 0.5) : inst_vol;
            blended_vol = limit(blended_vol, RUN_V);

            int delay = std::max(0, obs.tick - p.sample_tick);
            bool was_rushing = p.rush_end > p.sample_tick;
            Vec rush_v = was_rushing ? unit(p.velocity - kb) * SKILLS[RUSH].speed : Vec{};
            double slow_f = (p.slow_end > obs.tick) ? 0.35 : 1.0;

            for (int k = 0; k < delay; ++k) {
                int t = p.sample_tick + k;
                Vec v_step;
                if (p.rush_end > t) v_step = rush_v;
                else {
                    double f = (p.cast >= 0 && k < 2) ? 0.5 : 1.0;
                    if (norm2(kb) > RUN_V * RUN_V) f = std::min(f, 0.30);
                    if (p.slow_end > t) f *= 0.35;
                    Vec vol_step = blended_vol * (f * (0.4 + 0.6 * eff));
                    if (norm(vol_step) > RUN_V * f) vol_step = limit(vol_step, RUN_V * f);
                    v_step = vol_step + kb;
                }
                double ht = DT; Vec wn{};
                if (first_wall_hit(pos, v_step, BODY_R, DT, ht, wn)) {
                    pos += v_step * ht + physics::along_wall(v_step, wn) * std::max(0.0, DT - ht);
                } else {
                    pos += v_step * DT;
                }
                double fr = info.map.friction(pos, obs.radius, info.initial_ring, t);
                kb = kb * fr;
                if (norm2(kb) < 0.0025) kb = {};
            }

            em.pos = pos;
            em.kb = kb;
            em.efficiency = eff;
            em.mean_vol_vel = (p.rush_end > obs.tick) ? rush_v : limit(blended_vol * slow_f, RUN_V * slow_f);
            em.vel = em.mean_vol_vel + kb;
            em.shield_left = std::max(0, p.shield_end - obs.tick);
            em.rush_left = std::max(0, p.rush_end - obs.tick);
            em.armor_left = std::max(0, p.armor_end - obs.tick);
            em.slow_left = std::max(0, p.slow_end - obs.tick);
            em.casting = (p.cast >= 0);
        }
    }

    void collect_threats(const Observation& obs, std::vector<Threat>& threats) const {
        threats.clear();
        const auto& self = obs.self();

        for (const auto& s : obs.projectiles) {
            if (s.owner >= 0 && s.owner < int(obs.players.size()) && obs.players[s.owner].team == self.team) continue;
            if (s.skill == BOOMERANG && norm(s.velocity) < 15.0) continue;

            Vec p = s.pos;
            Vec v = s.velocity;
            double rem = s.remaining;
            bool dead = false;
            int advance = std::max(0, obs.tick - s.sample_tick);

            auto step_proj = [&](double dt) {
                if (dead) return;
                if (s.skill == ARCANE_LANCE && !s.reflected) {
                    double bd2 = INF; Vec target_p = self.pos;
                    for (const auto& pl : obs.players) {
                        if (!pl.alive) continue;
                        if (s.owner >= 0 && obs.players[s.owner].team == pl.team) continue;
                        Vec qp = (pl.seat == self.seat) ? self.pos : enemies[pl.seat].pos;
                        double d2 = norm2(qp - p);
                        if (d2 < bd2) { bd2 = d2; target_p = qp; }
                    }
                    Vec d = unit(target_p - p);
                    if (norm2(d) > EPS) v = d * SKILLS[ARCANE_LANCE].speed;
                }
                double spd = norm(v);
                if (spd <= EPS) { dead = true; return; }
                double travel_t = std::min(dt, rem / spd);
                if (s.skill != MAGMA_ORB) {
                    double mt = travel_t; Vec n{};
                    if (first_wall_hit(p, v, s.radius, travel_t, mt, n)) {
                        p += v * mt;
                        rem = std::max(0.0, rem - spd * mt);
                        if (s.skill == FIREBALL) {
                            double inward = dot(v, n);
                            if (inward < -EPS) v = v - n * (2.0 * inward);
                            p += n * 1e-4;
                            double dt_rem = travel_t - mt;
                            p += v * dt_rem;
                            rem = std::max(0.0, rem - spd * dt_rem);
                            if (rem <= EPS) dead = true;
                            return;
                        } else {
                            dead = true;
                            return;
                        }
                    }
                }
                p += v * travel_t;
                rem = std::max(0.0, rem - spd * travel_t);
                if (rem <= EPS || travel_t < dt - EPS) dead = true;
            };

            for (int k = 0; k < advance && !dead; ++k) step_proj(DT);
            if (dead) continue;

            Threat th;
            th.type = Threat::PROJ;
            th.owner = s.owner;
            th.skill = s.skill;
            th.radius = s.radius;
            th.damage = s.damage;
            th.knockback = s.knockback;
            th.start_tick = obs.tick;
            th.end_tick = obs.tick + 16;
            th.pts[0] = p;
            th.n_pts = 1;
            for (int k = 1; k <= 16 && !dead; ++k) {
                step_proj(DT);
                th.pts[k] = p;
                th.n_pts = k + 1;
                if (dead) {
                    th.end_tick = obs.tick + k;
                    if (s.skill == FROSTBOLT && !s.reflected) {
                        Threat fb;
                        fb.type = Threat::FROST_BLAST;
                        fb.owner = s.owner;
                        fb.skill = FROSTBOLT;
                        fb.radius = 2.2;
                        fb.damage = s.damage;
                        fb.knockback = s.knockback;
                        fb.start_tick = obs.tick + k;
                        fb.end_tick = obs.tick + k;
                        fb.pts[0] = p;
                        fb.n_pts = 1;
                        threats.push_back(fb);
                    }
                }
            }
            threats.push_back(th);
        }

        for (const auto& w : obs.warnings) {
            if (w.owner >= 0 && obs.players[w.owner].team == self.team) continue;
            if (w.skill != METEOR) continue;
            Threat th;
            th.type = Threat::METEOR_WARN;
            th.owner = w.owner; th.skill = METEOR;
            th.radius = w.radius; th.damage = SKILLS[METEOR].damage; th.knockback = SKILLS[METEOR].knockback;
            th.start_tick = w.fire_tick; th.end_tick = w.fire_tick;
            th.pts[0] = w.pos; th.n_pts = 1;
            threats.push_back(th);
        }
        for (const auto& m : obs.mines) {
            if (m.owner >= 0 && obs.players[m.owner].team == self.team) continue;
            if (m.detonate_at < 0) continue;
            Threat th;
            th.type = Threat::MINE_BLAST;
            th.owner = m.owner; th.skill = FIRE_MINE;
            th.radius = SKILLS[FIRE_MINE].radius; th.damage = SKILLS[FIRE_MINE].damage; th.knockback = SKILLS[FIRE_MINE].knockback;
            int fire = int(std::ceil(m.detonate_at));
            th.start_tick = fire; th.end_tick = fire;
            th.pts[0] = m.pos; th.n_pts = 1;
            threats.push_back(th);
        }
        for (const auto& f : obs.fields) {
            if (f.owner >= 0 && obs.players[f.owner].team == self.team) continue;
            Threat th;
            th.type = Threat::GRAVITY_CORE;
            th.owner = f.owner; th.skill = GRAVITY;
            th.radius = f.radius; th.damage = f.damage; th.knockback = f.knockback;
            th.start_tick = obs.tick; th.end_tick = f.end_tick;
            th.pts[0] = f.pos; th.n_pts = 1;
            threats.push_back(th);
        }
        for (const auto& p : obs.players) {
            if (p.team == self.team || !p.alive) continue;
            const auto& em = enemies[p.seat];
            if (em.rush_left > 0) {
                Threat th;
                th.type = Threat::RUSH_THREAT;
                th.owner = p.seat; th.skill = RUSH;
                th.radius = BODY_R + SKILLS[RUSH].radius;
                th.damage = SKILLS[RUSH].damage; th.knockback = SKILLS[RUSH].knockback;
                th.start_tick = obs.tick; th.end_tick = obs.tick + em.rush_left;
                Vec rp = em.pos;
                th.pts[0] = rp; th.n_pts = 1;
                for (int k = 1; k <= em.rush_left && k < 16; ++k) {
                    rp += em.vel * DT;
                    th.pts[k] = rp; th.n_pts = k + 1;
                }
                threats.push_back(th);
            }
        }
    }

    bool in_enemy_gravity(const Observation& obs, Vec p) const {
        const auto& self = obs.self();
        for (const auto& f : obs.fields) {
            if (f.owner >= 0 && obs.players[f.owner].team == self.team) continue;
            if (f.end_at <= obs.tick + 1) continue;
            double reach = f.radius + BODY_R + 0.15;
            if (norm2(f.pos - p) <= reach * reach) return true;
        }
        return false;
    }

    double lava_behind_risk(const Observation& obs, Vec pos, int future_t) const {
        const auto& self = obs.self();
        double r_fut = future_ring(obs, obs.tick + future_t);
        double risk = 0.0;
        for (const auto& p : obs.players) {
            if (p.team == self.team || !p.alive) continue;
            const auto& em = enemies[p.seat];
            double d = norm(pos - em.pos);
            if (d > 16.0 || d < EPS) continue;
            bool has_kb = (em.has_skill[MAGMA_ORB] && em.est_cd_end[MAGMA_ORB] <= obs.tick + 10) ||
                          (em.has_skill[METEOR] && em.est_cd_end[METEOR] <= obs.tick + 10) ||
                          (em.has_skill[SHOCKWAVE] && d < 6.0 && em.est_cd_end[SHOCKWAVE] <= obs.tick + 10) ||
                          (em.est_cd_end[FIREBALL] <= obs.tick + 10);
            if (!has_kb) continue;
            Vec push_dir = unit(pos - em.pos);
            if (ray_wall_dist(pos, push_dir, 9.0, BODY_R) >= 8.0) {
                double m6 = safe_margin(pos + push_dir * 6.0, r_fut, obs.tick + future_t);
                double m10 = safe_margin(pos + push_dir * 10.0, r_fut, obs.tick + future_t);
                if (m6 < 0) risk += 3.0 * (-m6);
                if (m10 < 0) risk += 1.5 * (-m10);
            }
        }
        return risk;
    }

    double eval_trajectory(const Observation& obs, const std::vector<Threat>& threats,
                           Vec move_dir, const Vec& anchor, const Vec* boom_catch,
                           const Vec* rune_target, const EnemyMem* focus) const {
        const auto& self = obs.self();
        Vec p = self.pos;
        Vec kb = self.knockback;
        Vec pull{};
        double slow_mult = (self.slow_end > obs.tick) ? 0.30 : 1.0;
        if (self.cast >= 0 && self.cast != FIRE_BARRAGE) slow_mult *= 0.5;
        double score = 0.0;
        const int H = 10;
        bool currently_lava = !is_safe(self.pos, obs.radius, obs.tick);

        for (int k = 1; k <= H; ++k) {
            int t = obs.tick + k;
            double r_t = future_ring(obs, t);
            Vec step_dir = move_dir;
            if (k > 5) {
                double m_cur = safe_margin(p, r_t, t);
                if (m_cur < 2.2) {
                    Vec to_a = unit(anchor - p);
                    if (norm2(to_a) > EPS) step_dir = unit(move_dir * 0.25 + to_a * 0.75);
                }
            }
            sim_self_step(p, kb, pull, step_dir, slow_mult, r_t, t, obs);

            double m = safe_margin(p, r_t, t);
            double sw = cfg.safe_weight * ((own_skill[WIND_STEP] && !own_skill[TELEPORT]) ? 1.30 : 1.0);
            if (m < 0.0) {
                double scale = currently_lava ? 0.55 : 1.0;
                score -= (22.0 + 11.0 * (-m)) * scale * (1.20 - 0.04 * k);
            } else if (m < 1.8) {
                score -= (1.8 - m) * (1.8 - m) * 4.0 * sw;
            }
            if (info.map.friction(p, r_t, info.initial_ring, t) > 0.90) score -= 0.45;

            double wm = wall_margin(p);
            if (wm < 0.15) score -= (0.15 - wm) * 3.0;

            for (const auto& th : threats) {
                if (th.type == Threat::PROJ) {
                    if (k >= th.n_pts) continue;
                    Vec q0 = th.pts[k - 1], q1 = th.pts[k];
                    Vec dq = q1 - q0;
                    double l2 = norm2(dq);
                    double proj = l2 > EPS ? std::clamp(dot(p - q0, dq) / l2, 0.0, 1.0) : 0.0;
                    double dist = norm(p - (q0 + dq * proj));
                    double danger_r = th.radius + BODY_R + 0.50;
                    if (th.skill == FIRE_BARRAGE) danger_r += 0.45;
                    if (dist < danger_r) {
                        double pen = (danger_r - dist) / danger_r;
                        double kb_danger = (m < 5.0 || currently_lava) ? 2.8 : 1.5;
                        double weight = 50.0 + 1.9 * th.damage + kb_danger * th.knockback;
                        score -= weight * pen * (1.40 - 0.05 * k);
                    }
                } else if (th.type == Threat::FROST_BLAST) {
                    if (k >= th.start_tick - obs.tick - 1 && k <= th.start_tick - obs.tick + 1) {
                        double dist = norm(p - th.pts[0]);
                        double danger_r = th.radius + BODY_R + 0.35;
                        if (dist < danger_r) score -= 75.0 * (danger_r - dist) / danger_r;
                    }
                } else if (th.type == Threat::METEOR_WARN || th.type == Threat::MINE_BLAST) {
                    int rem_t = th.start_tick - obs.tick;
                    if (rem_t >= 0 && k >= std::max(1, rem_t - 1) && k <= rem_t + 2) {
                        double dist = norm(p - th.pts[0]);
                        double danger_r = th.radius + BODY_R + 0.40;
                        if (dist < danger_r) {
                            double pen = (danger_r - dist) / danger_r;
                            score -= (2.5 * th.damage + 2.2 * th.knockback) * pen * 1.8;
                        }
                    }
                } else if (th.type == Threat::GRAVITY_CORE) {
                    double dist = norm(p - th.pts[0]);
                    if (dist < th.radius + BODY_R + 0.35) {
                        score -= 16.0 * (th.radius + BODY_R + 0.35 - dist);
                    }
                    if (th.end_tick - t <= 14 && dist < 2.25) {
                        score -= 120.0 * (2.25 - dist);
                    }
                } else if (th.type == Threat::RUSH_THREAT && k < th.n_pts) {
                    double dist = norm(p - th.pts[k]);
                    double danger_r = th.radius + 0.40;
                    if (dist < danger_r) score -= 70.0 * (danger_r - dist);
                }
            }
        }

        double r_end = future_ring(obs, obs.tick + H);
        double m_end = safe_margin(p, r_end, obs.tick + H);
        score += 1.6 * std::min(m_end, 4.5);

        if (!info.map.islands.empty() && obs.tick >= info.map.bridge_until - 45) {
            bool on_isle = false;
            for (const auto& a : info.map.islands) if (norm(p - a.pos) <= a.radius - 0.3) { on_isle = true; break; }
            if (!on_isle) score -= 28.0;
        }

        score -= 0.55 * lava_behind_risk(obs, p, H);
        score -= (m_end < 1.8 ? 2.4 : 0.12) * norm(p - anchor);
        if (rune_target) score -= 3.2 * norm(p - *rune_target);
        if (boom_catch) score -= 3.5 * norm(p - *boom_catch);

        int alive_enemies = 0;
        Vec enemy_centroid{};
        std::array<Vec, MAX_PLAYERS> e_dirs{};
        int e_dir_cnt = 0;
        for (const auto& pl : obs.players) {
            if (pl.team == self.team || !pl.alive) continue;
            ++alive_enemies;
            enemy_centroid += enemies[pl.seat].pos;
            double ed = norm(p - enemies[pl.seat].pos);
            if (ed > EPS && ed < 14.0 && e_dir_cnt < MAX_PLAYERS) {
                e_dirs[e_dir_cnt++] = (enemies[pl.seat].pos - p) / ed;
            }
            if (ed < 6.0 && !own_skill[SHOCKWAVE] && !own_skill[RUSH]) {
                score -= (6.0 - ed) * 1.1;
            }
        }
        if (alive_enemies >= 2) {
            enemy_centroid = enemy_centroid / double(alive_enemies);
            double dc = norm(p - enemy_centroid);
            if (dc < 5.2 && m_end > 2.0) score -= (5.2 - dc) * 1.15;
            // Anti-sandwich: strongly avoid standing between two opponents
            for (int a = 0; a < e_dir_cnt; ++a) {
                for (int b = a + 1; b < e_dir_cnt; ++b) {
                    double opp_dot = dot(e_dirs[a], e_dirs[b]);
                    if (opp_dot < -0.35) score -= (-opp_dot - 0.35) * 3.8;
                }
            }
        }

        if (focus) {
            double dist_f = norm(p - focus->pos);
            double pref = std::min(cfg.preferred_dist, std::max(5.5, r_end * 1.15));
            if (own_skill[SHOCKWAVE] && focus->slow_left > 6 && self.cd_end[SHOCKWAVE] <= obs.tick + 6) {
                pref = 2.9; // hunt slowed enemy for 40 KB Shockwave!
            } else if (own_skill[RUSH] && focus->slow_left > 5 && self.cd_end[RUSH] <= obs.tick + 5) {
                pref = 4.2;
            } else if (own_skill[SHOCKWAVE] || own_skill[RUSH] || own_skill[FIRE_BARRAGE]) {
                pref = std::min(pref, 7.5);
            }
            if (focus->prev_hp < 55.0 || self.armor_end > obs.tick + 5) pref = std::max(4.5, pref - 1.5);
            score -= 0.45 * std::abs(dist_f - pref);

            Vec to_e = unit(focus->pos - self.pos);
            Vec perp = {-to_e.y, to_e.x};
            double strafe_sign = ((obs.tick / 7) % 2 == 0) ? 1.0 : -1.0;
            if (focus->casting) strafe_sign = -strafe_sign;
            score += (focus->casting ? 1.65 : 1.05) * dot(move_dir, perp * strafe_sign);

            if (norm2(move_dir) < EPS) score -= 1.5;

            if (!focus->has_skill[MAGMA_ORB] && (focus->casting || self.hp < 75.0)) {
                double los = ray_wall_dist(p, unit(focus->pos - p), norm(focus->pos - p), 0.2);
                if (los < norm(focus->pos - p) - 0.5) score += 1.6;
            }
        }
        return score;
    }

    bool solve_aim(const Observation& obs, int s, const EnemyMem& em, Vec& out_aim, double& out_hit_t) const {
        const auto& self = obs.self();
        const auto& sk = SKILLS[s];
        Vec ep = em.pos;
        Vec ekb = em.kb;
        Vec evol = em.mean_vol_vel;
        if (em.casting) evol = evol * 0.5;

        double dist0 = norm(ep - self.pos);
        if (s == SHOCKWAVE) {
            if (dist0 <= sk.radius + BODY_R - 0.1) { out_aim = self.pos; out_hit_t = sk.windup; return true; }
            return false;
        }
        if (dist0 > sk.range + 4.0) return false;

        int max_k = (s == METEOR) ? 24 : (s == LIGHTNING) ? 10 : (s == GRAVITY) ? 16 : 26;
        Vec best_p = ep;
        int best_k = -1;
        double best_err = 1e9;

        for (int k = 1; k <= max_k; ++k) {
            int t = obs.tick + k;
            double r_t = future_ring(obs, t);
            double damp = (em.slow_left >= k || norm(ekb) > 4.0) ? 1.0 : (0.35 + 0.65 * em.efficiency) * std::exp(-0.08 * k);
            Vec v_step = evol * damp + ekb;
            if (norm2(ekb) > RUN_V * RUN_V) v_step = limit(evol * damp, RUN_V * 0.3) + ekb;
            double ht = DT; Vec wn{};
            if (first_wall_hit(ep, v_step, BODY_R, DT, ht, wn)) {
                ep += v_step * ht + physics::along_wall(v_step, wn) * std::max(0.0, DT - ht);
            } else {
                ep += v_step * DT;
            }
            double fr = info.map.friction(ep, r_t, info.initial_ring, t);
            ekb = ekb * fr;
            if (norm2(ekb) < 0.0025) ekb = {};

            if (s == LIGHTNING) {
                if (k == sk.windup + 6) { best_p = ep; best_k = k; break; }
            } else if (s == METEOR) {
                if (k == sk.windup + 20) { best_p = ep; best_k = k; break; }
            } else if (s == GRAVITY || s == FIRE_MINE) {
                if (k == sk.windup + 4) { best_p = ep; best_k = k; break; }
            } else if (sk.speed > EPS) {
                double d = norm(ep - self.pos);
                double need_t = sk.windup + d / (sk.speed * DT);
                double err = std::abs(need_t - k);
                if (err < best_err && d <= sk.range - 0.15) {
                    best_err = err;
                    best_p = ep;
                    best_k = k;
                }
            }
        }

        if (best_k < 0) best_p = ep;
        Vec delta = best_p - self.pos;
        double d = norm(delta);
        if (d < 1e-3 || d > sk.range + (s == FROSTBOLT ? 2.0 : (s == METEOR || s == GRAVITY ? sk.radius * 0.7 : 0.2)))
            return false;

        Vec dir = delta / d;
        if (s == LIGHTNING) {
            double wd = ray_wall_dist(self.pos, dir, sk.range, 0.0);
            if (wd + sk.radius + BODY_R < d) return false;
            // Don't waste Lightning on fast zig-zagging un-slowed enemy unless close or casting!
            if (em.efficiency < 0.35 && em.slow_left <= 4 && !em.casting && norm(em.kb) < 3.0 && d > 8.0) return false;
            out_aim = self.pos + dir * std::min(sk.range, d);
            out_hit_t = sk.windup + 6;
            return true;
        }
        if (s == METEOR || s == GRAVITY || s == FIRE_MINE) {
            out_aim = self.pos + limit(delta, sk.range);
            if (s == FIRE_MINE && !is_open(out_aim, 0.0)) return false;
            out_hit_t = best_k;
            return true;
        }
        if (s == MAGMA_ORB) {
            out_aim = best_p;
            out_hit_t = best_k;
            return true;
        }
        double wd = ray_wall_dist(self.pos, dir, std::min(sk.range, d), sk.radius);
        if (wd < d - 0.1) {
            if (s == FROSTBOLT) {
                if ((d - wd) < 2.2 + BODY_R - 0.25) {
                    out_aim = best_p;
                    out_hit_t = sk.windup + wd / (sk.speed * DT);
                    return true;
                }
                // Try slight angle bypass around pillar corner to explode 2.2m AoE behind cover!
                for (double ang : {0.26, -0.26, 0.46, -0.46}) {
                    Vec cdir = rotate(dir, ang);
                    double cw = ray_wall_dist(self.pos, cdir, sk.range, sk.radius);
                    if (cw > d + 0.3) {
                        Vec pt = self.pos + cdir * d;
                        if (norm(pt - best_p) < 2.2 + BODY_R - 0.35) {
                            out_aim = pt;
                            out_hit_t = sk.windup + d / (sk.speed * DT);
                            return true;
                        }
                    }
                }
            } else if (s == FIREBALL) {
                // 1-bounce Fireball bank shot off wall/bound
                for (int i = -6; i <= 6; ++i) {
                    if (i == 0) continue;
                    Vec cdir = rotate(dir, i * 0.22);
                    double t_hit = 0; Vec wn{};
                    if (first_wall_hit(self.pos, cdir, sk.radius, sk.range * 0.7, t_hit, wn)) {
                        Vec bounce_pos = self.pos + cdir * t_hit + wn * 1e-4;
                        double inward = dot(cdir, wn);
                        Vec bdir = cdir - wn * (2.0 * inward);
                        double rem_r = sk.range - t_hit;
                        Vec to_ep = best_p - bounce_pos;
                        double proj = dot(to_ep, bdir);
                        if (proj > 0.5 && proj < rem_r) {
                            double perp_err = norm(to_ep - bdir * proj);
                            if (perp_err < sk.radius + BODY_R - 0.05 && ray_wall_dist(bounce_pos, bdir, proj, sk.radius) >= proj - 0.1) {
                                out_aim = self.pos + cdir * 5.0;
                                out_hit_t = sk.windup + (t_hit + proj) / (sk.speed * DT);
                                return true;
                            }
                        }
                    }
                }
            }
            return false;
        }
        out_aim = best_p;
        out_hit_t = best_k;
        return true;
    }

    Action decide(const Observation& obs) {
        update_tracking(obs);
        const auto& self = obs.self();
        if (!self.alive) return {};

        auto ready = [&](int s) -> bool {
            if (!own_skill[s] || self.cd_end[s] > obs.tick) return false;
            if (s != SHIELD && (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick)) return false;
            if (s == DRAIN && !is_safe(self.pos, obs.radius, obs.tick)) return false;
            if ((s == TELEPORT || s == WIND_STEP || s == RUSH) && in_enemy_gravity(obs, self.pos)) return false;
            if (s == FIRE_MINE) {
                for (const auto& m : obs.mines) if (m.owner == self.seat && m.detonate_at >= 0) return false;
            }
            return true;
        };

        std::vector<Threat> threats;
        threats.reserve(24);
        collect_threats(obs, threats);

        const EnemyMem* focus = nullptr;
        int focus_seat = -1;
        double best_fscore = -1e9;
        for (const auto& p : obs.players) {
            if (p.team == self.team || !p.alive) continue;
            const auto& em = enemies[p.seat];
            double d = norm(em.pos - self.pos);
            double sc = -d + (160.0 - p.hp) * 0.08;
            if (em.slow_left > 0) sc += 3.0;
            if (em.casting) sc += 2.0;
            if (safe_margin(em.pos, obs.radius, obs.tick) < 1.5) sc += 4.0;
            if (em.shield_left > 3) sc -= 2.5;
            if (sc > best_fscore) { best_fscore = sc; focus = &em; focus_seat = p.seat; }
        }
        if (!focus) return {};

        Vec anchor = find_safe_anchor(obs, self.pos, 18);
        Vec rune_pt{};
        bool has_rune = false;
        if (!obs.runes.empty()) {
            const auto& r = obs.runes[0];
            double my_d = norm(self.pos - r.pos);
            double enemy_min_d = 1e9;
            for (const auto& p : obs.players) {
                if (p.team == self.team || !p.alive) continue;
                enemy_min_d = std::min(enemy_min_d, norm(enemies[p.seat].pos - r.pos));
            }
            if (my_d < enemy_min_d + 4.5 || my_d < 7.0) { rune_pt = r.pos; has_rune = true; }
        }

        Vec boom_pt{};
        bool has_boom = false;
        for (const auto& s : obs.projectiles) {
            if (s.owner == self.seat && s.skill == BOOMERANG && norm(s.velocity) < 15.0 && norm(s.velocity) > 1.0) {
                Vec cand_b = s.pos + s.velocity * 0.20;
                if (norm(cand_b - self.pos) < 5.5 && is_safe(cand_b, future_ring(obs, obs.tick + 6), obs.tick + 6)) {
                    boom_pt = cand_b;
                    has_boom = true;
                    break;
                }
            }
        }

        Vec best_move = {0, 0};
        double best_move_sc = eval_trajectory(obs, threats, {0, 0}, anchor,
                                              has_boom ? &boom_pt : nullptr,
                                              has_rune ? &rune_pt : nullptr, focus);

        for (int i = 0; i < 24; ++i) {
            Vec d = rotate({1, 0}, 2.0 * PI * i / 24.0);
            double sc = eval_trajectory(obs, threats, d, anchor,
                                        has_boom ? &boom_pt : nullptr,
                                        has_rune ? &rune_pt : nullptr, focus);
            if (sc > best_move_sc) { best_move_sc = sc; best_move = d; }
        }
        for (int i = 0; i < 8; ++i) {
            Vec d = rotate({0.5, 0}, 2.0 * PI * i / 8.0);
            double sc = eval_trajectory(obs, threats, d, anchor,
                                        has_boom ? &boom_pt : nullptr,
                                        has_rune ? &rune_pt : nullptr, focus);
            if (sc > best_move_sc) { best_move_sc = sc; best_move = d; }
        }
        for (Vec extra_pt : {anchor, rune_pt, boom_pt}) {
            if (norm(extra_pt - self.pos) > 0.2) {
                Vec d = unit(extra_pt - self.pos);
                double sc = eval_trajectory(obs, threats, d, anchor,
                                            has_boom ? &boom_pt : nullptr,
                                            has_rune ? &rune_pt : nullptr, focus);
                if (sc > best_move_sc) { best_move_sc = sc; best_move = d; }
            }
        }

        if (self.cast == DRAIN) {
            bool danger_now = !is_safe(self.pos, obs.radius, obs.tick) || norm2(self.knockback) > EPS;
            for (const auto& th : threats) {
                if (th.type == Threat::PROJ && th.n_pts > 4) {
                    for (int k = 0; k <= 3 && k < th.n_pts; ++k)
                        if (norm(th.pts[k] - self.pos) < th.radius + BODY_R + 0.2) danger_now = true;
                } else if ((th.type == Threat::METEOR_WARN || th.type == Threat::MINE_BLAST) &&
                           th.start_tick - obs.tick <= 4 && norm(th.pts[0] - self.pos) < th.radius + BODY_R + 0.2) {
                    danger_now = true;
                }
            }
            if (!danger_now) best_move = {0, 0};
        }

        // PRIORITY 1: SHIELD (0 windup, ignores GCD/cast/rush!)
        if (ready(SHIELD)) {
            bool need_shield = false;
            for (const auto& th : threats) {
                if (th.type == Threat::PROJ) {
                    Vec p = self.pos, kb = self.knockback;
                    double sm = (self.slow_end > obs.tick) ? 0.30 : 1.0;
                    for (int k = 1; k <= 4 && k < th.n_pts; ++k) {
                        sim_self_step(p, kb, best_move, sm, obs.radius, obs.tick + k);
                        if (norm(p - th.pts[k]) <= th.radius + SKILLS[SHIELD].radius + 0.08) {
                            if (th.damage + th.knockback >= 18.0 || self.hp <= th.damage + 15.0 ||
                                th.skill == SWAP || th.skill == HOOK || th.skill == FROSTBOLT) {
                                need_shield = true; break;
                            }
                        }
                    }
                } else if (th.type == Threat::METEOR_WARN || th.type == Threat::MINE_BLAST) {
                    int rem = th.start_tick - obs.tick;
                    if (rem >= 0 && rem <= 2) {
                        Vec p = self.pos, kb = self.knockback;
                        double sm = (self.slow_end > obs.tick) ? 0.30 : 1.0;
                        for (int k = 1; k <= rem; ++k) sim_self_step(p, kb, best_move, sm, obs.radius, obs.tick + k);
                        if (norm(p - th.pts[0]) <= th.radius + BODY_R + 0.15) need_shield = true;
                    }
                } else if (th.type == Threat::RUSH_THREAT && th.n_pts > 2) {
                    if (norm(self.pos - th.pts[1]) <= th.radius + 0.3) need_shield = true;
                }
                if (need_shield) break;
            }
            if (need_shield) return {best_move, SHIELD, self.pos};
        }

        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {best_move, -1, {}};
        }

        int pred_lava_ticks = 0;
        double no_blink_end_m = 0.0;
        {
            Vec p = self.pos, kb = self.knockback;
            double sm = (self.slow_end > obs.tick) ? 0.30 : 1.0;
            for (int k = 1; k <= 12; ++k) {
                double rt = future_ring(obs, obs.tick + k);
                sim_self_step(p, kb, best_move, sm, rt, obs.tick + k);
                if (!is_safe(p, rt, obs.tick + k)) ++pred_lava_ticks;
                if (k == 12) no_blink_end_m = safe_margin(p, rt, obs.tick + 12);
            }
        }
        bool currently_unsafe = !is_safe(self.pos, obs.radius, obs.tick);
        double cur_m = safe_margin(self.pos, obs.radius, obs.tick);

        // PRIORITY 2: ESCAPE
        bool lethal_trap = false;
        for (const auto& th : threats) {
            if ((th.type == Threat::METEOR_WARN || th.type == Threat::MINE_BLAST) &&
                th.start_tick - obs.tick <= 4 &&
                norm(self.pos - th.pts[0]) <= th.radius + BODY_R - 0.5) lethal_trap = true;
        }
        if (currently_unsafe || pred_lava_ticks >= 4 || lethal_trap) {
            for (int blink_skill : {TELEPORT, WIND_STEP}) {
                if (ready(blink_skill)) {
                    double rng = SKILLS[blink_skill].range;
                    Vec best_dest = self.pos;
                    double bd_sc = -1e9;
                    for (int i = 0; i < 24; ++i) {
                        Vec dir = rotate({1, 0}, 2 * PI * i / 24.0);
                        for (double frac : {0.55, 0.80, 1.0}) {
                            Vec cand = physics::blink_landing(info.map, self.pos, self.pos + dir * (rng * frac), rng);
                            double m = safe_margin(cand, future_ring(obs, obs.tick + 12), obs.tick + 12);
                            Vec kb_after = self.knockback * 0.4;
                            Vec p2 = cand;
                            for (int k = 1; k <= 8; ++k) sim_self_step(p2, kb_after, unit(anchor - p2), 1.0, future_ring(obs, obs.tick + k), obs.tick + k);
                            double m_after = safe_margin(p2, future_ring(obs, obs.tick + 8), obs.tick + 8);
                            double sc = m_after + 0.5 * m - 0.1 * norm(cand - anchor);
                            if ((m_after > 0.2 || m_after > no_blink_end_m + 1.8 || m > cur_m + 2.0) && sc > bd_sc) {
                                bd_sc = sc; best_dest = cand;
                            }
                        }
                    }
                    if (bd_sc > -1e8 && norm(best_dest - self.pos) > 0.5) return {best_move, blink_skill, best_dest};
                }
            }
            if (ready(RUSH)) {
                Vec rdir = unit(anchor - self.pos);
                if (ray_wall_dist(self.pos, rdir, 4.0, BODY_R) > 3.0) return {best_move, RUSH, anchor};
            }
            if (cfg.use_wall_hook && currently_unsafe && ready(HOOK) && !info.map.walls.empty()) {
                for (const auto& w : info.map.walls) {
                    double wd = norm(w.pos - self.pos) - w.radius;
                    if (wd > 1.0 && wd < 14.0 && safe_margin(w.pos, obs.radius, obs.tick) > -0.5)
                        return {best_move, HOOK, w.pos};
                }
            }
        }

        // PRIORITY 3: SHOCKWAVE PARRY / KNOCKBACK
        if (ready(SHOCKWAVE)) {
            bool cast_sw = false;
            for (const auto& p : obs.players) {
                if (p.team == self.team || !p.alive) continue;
                if (norm(enemies[p.seat].pos - self.pos) <= SKILLS[SHOCKWAVE].radius + BODY_R - 0.15) { cast_sw = true; break; }
            }
            if (!cast_sw) {
                for (const auto& th : threats) {
                    if (th.type == Threat::PROJ && th.n_pts > 3) {
                        for (int k = 1; k <= 3 && k < th.n_pts; ++k) {
                            if (norm(th.pts[k] - self.pos) <= SKILLS[SHOCKWAVE].radius + th.radius - 0.2 &&
                                th.damage + th.knockback >= 25.0) { cast_sw = true; break; }
                        }
                    }
                    if (cast_sw) break;
                }
            }
            if (cast_sw) return {best_move, SHOCKWAVE, self.pos};
        }

        // PRIORITY 4: RUNE BLINK (conservative in FFA when healthy!)
        int alive_cnt = 0;
        for (const auto& p : obs.players) if (p.team != self.team && p.alive) ++alive_cnt;
        bool want_rune_blink = (self.hp < (alive_cnt >= 2 ? 115.0 : 140.0));
        if (has_rune && norm(rune_pt - self.pos) > 3.5 && want_rune_blink) {
            for (int blink_skill : {TELEPORT, WIND_STEP}) {
                if (ready(blink_skill) && norm(rune_pt - self.pos) <= SKILLS[blink_skill].range + 0.5 &&
                    safe_margin(rune_pt, obs.radius, obs.tick + 14) > 1.5 && is_open(rune_pt))
                    return {best_move, blink_skill, rune_pt};
            }
        }

        bool imminent_proj = false;
        int enemy_barrage_nearby = 0;
        for (const auto& th : threats) {
            if (th.type == Threat::PROJ && th.n_pts > 4) {
                if (th.skill == FIRE_BARRAGE) ++enemy_barrage_nearby;
                for (int k = 1; k <= 4 && k < th.n_pts; ++k) {
                    double margin_r = (th.skill == FIRE_BARRAGE) ? 1.6 : 1.1;
                    if (norm(th.pts[k] - self.pos) < th.radius + BODY_R + margin_r) imminent_proj = true;
                }
            }
        }
        bool in_grav_core = false;
        for (const auto& f : obs.fields) {
            if (f.owner >= 0 && obs.players[f.owner].team == self.team) continue;
            if (f.end_tick - obs.tick <= 14 && norm(self.pos - f.pos) < 2.5) in_grav_core = true;
        }
        bool hold_cast_to_run = (currently_unsafe && cur_m < -0.5) || (pred_lava_ticks >= 5) || imminent_proj || in_grav_core;

        // PRIORITY 5: DRAIN HEAL / ARMOR
        if (!hold_cast_to_run && ready(DRAIN)) {
            bool want_drain = (self.hp <= cfg.drain_hp_thresh) ||
                              (self.armor_end <= obs.tick && norm(focus->pos - self.pos) > 8.5 && self.hp < 155.0);
            if (want_drain && norm2(self.knockback) <= EPS && safe_margin(self.pos, obs.radius, obs.tick + 8) > 0.8 &&
                !in_enemy_gravity(obs, self.pos)) {
                bool safe_channel = (norm(focus->pos - self.pos) > 6.5);
                for (const auto& th : threats) {
                    if (th.type == Threat::PROJ) {
                        for (int k = 0; k < std::min(8, th.n_pts); ++k)
                            if (norm(th.pts[k] - self.pos) < th.radius + BODY_R + 1.0) safe_channel = false;
                    } else if ((th.type == Threat::METEOR_WARN || th.type == Threat::MINE_BLAST) &&
                               th.start_tick - obs.tick <= 7 && norm(th.pts[0] - self.pos) < th.radius + BODY_R + 0.6)
                        safe_channel = false;
                }
                if (safe_channel) return {{0, 0}, DRAIN, self.pos};
            }
        }

        // PRIORITY 6: OFFENSE
        Vec aim{};
        double hit_t = 0;
        bool enemy_shielded = (focus->shield_left > 5);

        if (ready(SWAP) && !enemy_shielded && solve_aim(obs, SWAP, *focus, aim, hit_t)) {
            double my_m = safe_margin(self.pos, obs.radius, obs.tick);
            double en_m = safe_margin(focus->pos, obs.radius, obs.tick);
            if ((currently_unsafe && en_m > 0.5) || (my_m < 1.8 && en_m > my_m + 1.5) ||
                (!hold_cast_to_run && norm(focus->pos - self.pos) < 8.5 && en_m > my_m + 0.8 && focus->armor_left <= 0)) {
                if (focus->shield_left < hit_t) return {best_move, SWAP, aim};
            }
        }
        if (ready(FIRE_BARRAGE) && !enemy_shielded && solve_aim(obs, FIRE_BARRAGE, *focus, aim, hit_t)) {
            if (focus->shield_left < hit_t) return {best_move, FIRE_BARRAGE, aim};
        }

        if (hold_cast_to_run) return {best_move, -1, {}};

        if (ready(HOOK) && !enemy_shielded && solve_aim(obs, HOOK, *focus, aim, hit_t)) {
            // Don't rescue an enemy standing in lava by pulling them onto our safe ground!
            double en_m = safe_margin(focus->pos, obs.radius, obs.tick);
            double my_m = safe_margin(self.pos, obs.radius, obs.tick);
            bool pulls_to_safety = (en_m < -0.2 && my_m > 1.2 && norm(focus->pos - self.pos) < 10.0);
            if (!pulls_to_safety && focus->shield_left < hit_t) return {best_move, HOOK, aim};
        }
        if (ready(GRAVITY) && solve_aim(obs, GRAVITY, *focus, aim, hit_t)) {
            if (norm(focus->pos - self.pos) <= SKILLS[GRAVITY].range + 1.5) return {best_move, GRAVITY, aim};
        }
        if (ready(METEOR) && solve_aim(obs, METEOR, *focus, aim, hit_t)) {
            if (norm(aim - self.pos) > SKILLS[METEOR].radius + BODY_R + 0.3) return {best_move, METEOR, aim};
        }
        if (ready(LIGHTNING) && solve_aim(obs, LIGHTNING, *focus, aim, hit_t)) {
            return {best_move, LIGHTNING, aim};
        }
        if (ready(FROSTBOLT) && !enemy_shielded && solve_aim(obs, FROSTBOLT, *focus, aim, hit_t)) {
            if (focus->shield_left < hit_t) return {best_move, FROSTBOLT, aim};
        }
        if (ready(MAGMA_ORB) && !enemy_shielded && enemy_barrage_nearby == 0 && solve_aim(obs, MAGMA_ORB, *focus, aim, hit_t)) {
            // Note: enemy CAN press 0-windup SHIELD mid-cast! So only throw Magma Orb at a Shield user
            // if their Shield is on CD, or they're frost-slowed / point-blank!
            bool shield_danger = focus->has_skill[SHIELD] &&
                                 enemies[focus_seat].est_cd_end[SHIELD] <= obs.tick + int(hit_t) + 2 &&
                                 focus->slow_left <= 6 && norm(focus->pos - self.pos) > 4.2;
            if (focus->shield_left < hit_t && !shield_danger)
                return {best_move, MAGMA_ORB, aim};
        }
        if (ready(RUSH)) {
            double d = norm(focus->pos - self.pos);
            Vec rdir = unit(focus->pos - self.pos);
            Vec land = self.pos + rdir * 4.8;
            bool ok_rush = (d < 5.5 && (focus->slow_left > 5 || safe_margin(focus->pos, obs.radius, obs.tick) < 4.5 || focus->casting) &&
                            safe_margin(land, obs.radius, obs.tick + 8) > 0.8 &&
                            ray_wall_dist(self.pos, rdir, std::min(d, 4.8), BODY_R) >= std::min(d, 4.8) - 0.3);
            if (ok_rush) return {best_move, RUSH, focus->pos};
        }
        // Lethal finish priority (don't drop slow defensive mines when a fast shot ends the duel!)
        if (focus->prev_hp <= 5.0 && ready(FROSTBOLT) && !enemy_shielded && solve_aim(obs, FROSTBOLT, *focus, aim, hit_t)) {
            if (focus->shield_left < hit_t) return {best_move, FROSTBOLT, aim};
        }
        if (focus->prev_hp <= 12.0 && ready(FIREBALL) && !enemy_shielded && solve_aim(obs, FIREBALL, *focus, aim, hit_t)) {
            if (focus->shield_left < hit_t) return {best_move, FIREBALL, aim};
        }
        if (ready(FIRE_MINE)) {
            int my_mines = 0;
            for (const auto& m : obs.mines) if (m.owner == self.seat) ++my_mines;
            Vec mine_pos{};
            bool place_mine = false;
            double d_focus = norm(focus->pos - self.pos);
            if (has_rune && norm(rune_pt - self.pos) <= SKILLS[FIRE_MINE].range) {
                mine_pos = rune_pt; place_mine = true;
            } else if (d_focus <= SKILLS[FIRE_MINE].range && (focus->slow_left > 6 || focus->casting || norm(focus->kb) > 3.0)) {
                mine_pos = self.pos + limit(focus->pos + focus->mean_vol_vel * 0.25 - self.pos, SKILLS[FIRE_MINE].range);
                place_mine = true;
            } else if (my_mines < 2 && d_focus < 10.5) {
                mine_pos = self.pos + unit(focus->pos - self.pos) * std::min(3.0, d_focus * 0.55);
                place_mine = true;
            }
            if (place_mine && is_open(mine_pos, 0.0) && safe_margin(mine_pos, obs.radius, obs.tick + 20) > 0.4)
                return {best_move, FIRE_MINE, mine_pos};
        }
        if (ready(BOOMERANG) && !enemy_shielded && solve_aim(obs, BOOMERANG, *focus, aim, hit_t)) {
            if (focus->shield_left < hit_t) return {best_move, BOOMERANG, aim};
        }
        if (ready(ARCANE_LANCE) && !enemy_shielded && solve_aim(obs, ARCANE_LANCE, *focus, aim, hit_t)) {
            if (focus->shield_left < hit_t && (norm(focus->pos - self.pos) < 9.0 || focus->slow_left > 5))
                return {best_move, ARCANE_LANCE, aim};
        }
        if (ready(FIREBALL) && !enemy_shielded && solve_aim(obs, FIREBALL, *focus, aim, hit_t)) {
            if (focus->shield_left < hit_t) return {best_move, FIREBALL, aim};
        }

        return {best_move, -1, {}};
    }
};

} // namespace brain

#endif // BOT_BRAIN_HPP
