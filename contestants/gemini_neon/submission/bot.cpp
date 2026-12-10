#include "warlock.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

using namespace warlock;

namespace {

inline double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

inline double point_seg_dist2(Vec p, Vec a, Vec b) {
    Vec ab = b - a;
    double l2 = norm2(ab);
    if (l2 <= EPS) return norm2(p - a);
    double t = std::clamp(dot(p - a, ab) / l2, 0.0, 1.0);
    return norm2(p - (a + ab * t));
}

struct ExtProj {
    int id = 0, owner = 0, skill = 0, power = 0;
    Vec pos, vel;
    double radius = 0, remaining = 0, damage = 0, knockback = 0;
    bool reflected = false;
    bool live = true;
    double wall_time = INF;
    bool has_bounce = false;
    Vec bounce_pos{}, bounce_vel{};
    double bounce_time = INF, bounce_rem = 0;
    bool will_frost_burst = false;
    Vec frost_burst_pos{};
    double frost_burst_time = INF;
    double exact_hit_cost = 30.0;
};

struct SelfSnap {
    int tick = -1;
    Vec pos{}, vel{};
};

struct EnemyTrack {
    bool initialized = false;
    Vec last_obs_pos{};
    Vec last_obs_vel{};
    Vec prev_obs_vol{};
    int last_sample_tick = -1;
    Vec smooth_vol{};
    double dir_stability = 0.75;
    int prev_shield_end = 0;
    int prev_rush_end = 0;
    int cast_streak = 0;
    int cast_start_obs_tick = -100;
    int last_cast_tick = -100;
    Vec cast_start_enemy_pos{};
    Vec cast_start_self_pos{};     // exact self.pos at real cast start (t0 = obs.tick - 4)
    Vec cast_start_self_lead{};    // exact linear-lead aim point enemy Lightning likely targeted!
    // Exact gravity pull & 26-tick immunity tracking
    Vec est_pull{};
    int est_pull_ticks = 0;
    int est_grav_immune_end = -1;
    std::array<int, SKILL_COUNT> est_cd_end{};
    // Predicted current-tick state
    Vec pred_pos{};
    Vec pred_vel{};
    Vec pred_kb{};
    Vec pred_vol{};
    double pred_hp = MAX_HP;
    bool pred_shielding = false;
    bool pred_rushing = false;
    bool pred_frost_slowed = false;
    bool pred_in_gravity = false;
    bool pred_in_own_gravity = false;
    Vec own_grav_center{};
    double own_grav_rem = 0;
};

struct Bot {
    GameInfo info;
    std::array<std::array<bool, SKILL_COUNT>, MAX_PLAYERS> player_has{};
    std::array<EnemyTrack, MAX_PLAYERS> tracks{};
    std::array<SelfSnap, 16> self_hist{};
    std::unordered_map<int, int> seen_proj_tick;
    std::unordered_map<int, int> seen_field_tick;
    std::vector<RuneView> prev_runes;
    double last_damage_tick_est = 0;
    double prev_total_hp = 0;
    double est_shrink_ticks = 0;
    double prev_radius = 0;

    // Fixed, deterministic 10-gold build (invariant to mode/map/seat)
    Build choose_build(const GameInfo&) {
        return {GRAVITY, ARCANE_LANCE, WIND_STEP};
    }

    void init(const GameInfo& gi) {
        info = gi;
        for (int i = 0; i < gi.count; ++i) {
            player_has[i].fill(false);
            for (int s : gi.builds[i]) if (s >= 0 && s < SKILL_COUNT) player_has[i][s] = true;
        }
        prev_radius = gi.initial_ring;
        prev_total_hp = gi.count * MAX_HP;
    }

    // ==================== Ultra-Fast Map Geometry Helpers ====================
    double ring_after(double cur_ring, int cur_tick, int dt_ticks) const {
        if (cur_tick + dt_ticks >= 1400) return 0.0;
        if (cur_tick + dt_ticks <= 160) return info.initial_ring;
        double rate = (cur_tick - last_damage_tick_est >= 150) ? 2.0 : 1.0;
        double st = est_shrink_ticks;
        int start = std::max(cur_tick, 160);
        int eff = std::max(0, cur_tick + dt_ticks - start);
        st += eff * rate;
        if (st < 1000.0)
            return std::min(cur_ring, info.initial_ring + (3.0 - info.initial_ring) * (st / 1000.0));
        return std::max(0.0, std::min(cur_ring, 3.0 * (1240.0 - st) / 240.0));
    }

    double signed_safe_margin(Vec p, double ring, int tick) const {
        double rm = ring - norm(p);
        if (info.map.islands.empty()) return rm;
        double best_land = -1e9;
        for (const auto& isl : info.map.islands) {
            double m = isl.radius - norm(p - isl.pos);
            if (m > best_land) best_land = m;
        }
        if (tick < info.map.bridge_until && info.map.bridge_length > EPS && info.map.bridge_width > EPS) {
            double dx = std::abs(p.x) - info.map.bridge_length;
            double dy = std::abs(p.y) - info.map.bridge_width;
            double bm = (dx > 0 || dy > 0) ? -std::hypot(std::max(0.0, dx), std::max(0.0, dy))
                                           : std::min(-dx, -dy);
            if (bm > best_land) best_land = bm;
        }
        return std::min(rm, best_land);
    }

    bool straight_safe(Vec a, Vec b, double ring, int tick) const {
        if (info.map.islands.empty()) return info.map.safe(b, ring, tick);
        constexpr int SAMPLES = 5;
        for (int k = 1; k <= SAMPLES; ++k) {
            double f = double(k) / SAMPLES;
            if (!info.map.safe(a + (b - a) * f, ring, tick)) return false;
        }
        return true;
    }

    // Fast connectivity check: direct segment, active bridge, or 1 shared overlapping island
    bool walk_reachable(Vec a, Vec b, double ring, int tick) const {
        if (straight_safe(a, b, ring, tick)) return true;
        if (info.map.islands.empty()) return true;
        if (tick + 45 < info.map.bridge_until && info.map.bridge_length > EPS) {
            Vec mid{0, 0};
            if (straight_safe(a, mid, ring, tick) && straight_safe(mid, b, ring, tick)) return true;
        }
        // Check if both points connect through the largest central/nearest island
        for (const auto& isl : info.map.islands) {
            if (norm2(a - isl.pos) <= (isl.radius + 4.0) * (isl.radius + 4.0) &&
                norm2(b - isl.pos) <= (isl.radius + 4.0) * (isl.radius + 4.0)) {
                if (straight_safe(a, isl.pos, ring, tick) && straight_safe(isl.pos, b, ring, tick)) return true;
            }
        }
        return false;
    }

    bool is_ice(Vec p, double ring, int tick) const {
        return info.map.friction(p, ring, info.initial_ring, tick) > 0.90;
    }

    double nearest_wall_clearance(Vec p) const {
        double best = info.map.bound - std::max(std::abs(p.x), std::abs(p.y));
        for (const auto& w : info.map.walls) {
            double d = norm(p - w.pos) - w.radius;
            if (d < best) best = d;
        }
        return best;
    }

    Vec fast_safe_target(Vec p, double ring, int tick, double pad = 0.5) const {
        if (ring <= 0.1) return {0, 0};
        if (info.map.islands.empty()) {
            double r = std::max(0.0, ring - pad);
            return norm2(p) <= r * r ? p : unit(p) * r;
        }
        Vec best = {0, 0};
        double best_d2 = INF;
        double r_cap = std::max(0.0, ring - pad);
        for (const auto& isl : info.map.islands) {
            Vec d = p - isl.pos;
            double dist = norm(d);
            double tr = std::max(0.0, isl.radius - pad);
            Vec c = dist > tr ? isl.pos + (d / dist) * tr : p;
            double cn = norm(c);
            if (cn > r_cap && cn > EPS) c = c * (r_cap / cn);
            if (signed_safe_margin(c, ring, tick) >= -0.05) {
                double d2 = norm2(c - p);
                if (d2 < best_d2) { best_d2 = d2; best = c; }
            }
        }
        if (tick + 30 < info.map.bridge_until && info.map.bridge_length > EPS) {
            Vec c{
                std::clamp(p.x, -info.map.bridge_length + 0.2, info.map.bridge_length - 0.2),
                std::clamp(p.y, -std::max(0.0, info.map.bridge_width - 0.2), std::max(0.0, info.map.bridge_width - 0.2))
            };
            double d2 = norm2(c - p);
            if (d2 < best_d2 && signed_safe_margin(c, ring, tick) >= -0.05) { best_d2 = d2; best = c; }
        }
        if (best_d2 < INF) return best;
        double best_m = -1e9;
        for (const auto& isl : info.map.islands) {
            Vec c = isl.pos;
            if (norm(c) > r_cap && norm(c) > EPS) c = unit(c) * r_cap;
            double m = signed_safe_margin(c, ring, tick);
            if (m > best_m) { best_m = m; best = c; }
        }
        return best;
    }

    Vec find_open_near(Vec p, double ring, int tick) const {
        if (info.map.open(p) && info.map.safe(p, ring, tick)) return p;
        Vec best = p;
        double best_sc = -1e9;
        for (int r = 1; r <= 10; ++r) {
            double rad = r * 0.65;
            for (int a = 0; a < 12; ++a) {
                Vec c = p + rotate({rad, 0}, 2 * PI * a / 12.0);
                if (!info.map.open(c)) continue;
                double m = signed_safe_margin(c, ring, tick);
                double sc = (m >= 0 ? 100.0 + std::min(m, 3.0) : m * 20.0) - norm(c - p);
                if (sc > best_sc) { best_sc = sc; best = c; }
            }
            if (best_sc > 50.0) break;
        }
        return best;
    }

    Vec nearest_safe_point(Vec p, double ring, int tick, double pad = 0.40) const {
        Vec c = fast_safe_target(p, ring, tick, pad);
        if (info.map.open(c)) return c;
        return find_open_near(c, ring, tick);
    }

    Vec lava_outward_dir(Vec p, double ring, int tick) const {
        if (info.map.islands.empty()) return norm2(p) > EPS ? unit(p) : Vec{1, 0};
        double m0 = signed_safe_margin(p, ring, tick);
        Vec grad{};
        const double h = 0.45;
        static constexpr double CX[8] = {1, 0.70710678, 0, -0.70710678, -1, -0.70710678, 0, 0.70710678};
        static constexpr double CY[8] = {0, 0.70710678, 1, 0.70710678, 0, -0.70710678, -1, -0.70710678};
        for (int a = 0; a < 8; ++a) {
            Vec d{CX[a], CY[a]};
            double dm = signed_safe_margin(p + d * h, ring, tick) - m0;
            grad += d * (-dm);
        }
        return norm2(grad) > EPS ? unit(grad) : (norm2(p) > EPS ? unit(p) : Vec{1, 0});
    }

    Vec safest_anchor(Vec from, double ring, int tick) const {
        int ftick = tick + 80;
        double fring = ring_after(ring, tick, 80);
        if (info.map.islands.empty()) {
            Vec base = find_open_near({0, 0}, fring, ftick);
            if (!is_ice(base, ring, tick)) return base;
            for (int r = 1; r <= 5; ++r) {
                for (int a = 0; a < 8; ++a) {
                    Vec c = rotate({r * 0.8, 0}, 2 * PI * a / 8.0);
                    if (info.map.open(c) && signed_safe_margin(c, fring, ftick) > 1.5 && !is_ice(c, ring, tick))
                        return c;
                }
            }
            return base;
        }
        Vec best = from;
        double best_sc = -1e9;
        for (const auto& isl : info.map.islands) {
            Vec pts[4];
            int npts = 0;
            pts[npts++] = isl.pos;
            if (norm(isl.pos) > EPS) {
                Vec u = unit(isl.pos);
                pts[npts++] = isl.pos - u * (isl.radius * 0.40);
                pts[npts++] = isl.pos - u * (isl.radius * 0.68);
            }
            bool isl_reach = walk_reachable(from, isl.pos, ring, tick);
            for (int k = 0; k < npts; ++k) {
                Vec c = pts[k];
                if (!info.map.open(c)) continue;
                double m_now = signed_safe_margin(c, ring, tick);
                double m_fut = signed_safe_margin(c, fring, ftick);
                bool reach = isl_reach || straight_safe(from, c, ring, tick);
                double sc = m_fut * 3.4 + m_now * 1.8 - norm(c - from) * 0.16;
                if (reach) sc += 14.0;
                if (is_ice(c, ring, tick)) sc -= 2.5;
                if (sc > best_sc) { best_sc = sc; best = c; }
            }
        }
        return best;
    }

    double ray_wall_dist(Vec p, Vec dir, double rad, double max_d) const {
        double best = max_d;
        const double b = info.map.bound - rad;
        if (dir.x > EPS) best = std::min(best, std::max(0.0, (b - p.x) / dir.x));
        else if (dir.x < -EPS) best = std::min(best, std::max(0.0, (b + p.x) / (-dir.x)));
        if (dir.y > EPS) best = std::min(best, std::max(0.0, (b - p.y) / dir.y));
        else if (dir.y < -EPS) best = std::min(best, std::max(0.0, (b + p.y) / (-dir.y)));
        for (const auto& c : info.map.walls) {
            const Vec off = p - c.pos;
            const double r = rad + c.radius;
            if (norm2(off) <= r * r + EPS && dot(off, dir) >= -EPS) continue;
            double t = physics::contact(off, dir, r, best);
            if (t < best) best = t;
        }
        return best;
    }

    bool first_wall_hit(Vec p, Vec vel, double rad, double horizon, double& out_t, Vec& out_n) const {
        out_t = INF;
        const double b = info.map.bound - rad;
        auto plane = [&](double coord, double spd, Vec n) {
            if (spd <= EPS) return;
            double t = (b - coord) / spd;
            if (t <= horizon + EPS) {
                t = std::clamp(t, 0.0, horizon);
                if (t < out_t) { out_t = t; out_n = n; }
            }
        };
        plane(p.x, vel.x, {-1, 0}); plane(-p.x, -vel.x, {1, 0});
        plane(p.y, vel.y, {0, -1}); plane(-p.y, -vel.y, {0, 1});
        for (const auto& c : info.map.walls) {
            const Vec off = p - c.pos;
            const double r = rad + c.radius;
            if (norm2(off) <= r * r + EPS && dot(off, vel) >= -EPS) continue;
            double t = physics::contact(off, vel, r, std::min(horizon, out_t));
            if (t < out_t) { out_t = t; out_n = unit(off + vel * t); }
        }
        return std::isfinite(out_t);
    }

    bool has_los(Vec a, Vec b, double rad) const {
        Vec d = b - a;
        double dist = norm(d);
        if (dist <= EPS) return true;
        return ray_wall_dist(a, d / dist, rad, dist) >= dist - 0.05;
    }

    Vec slide_move(Vec pos, Vec desired_dir, double speed) const {
        if (norm2(desired_dir) <= EPS) return {};
        Vec u = unit(desired_dir);
        double mt; Vec wn;
        if (!first_wall_hit(pos, u * speed, BODY_R, DT * 2.5, mt, wn)) return u;
        Vec slid = physics::along_wall(u * speed, wn);
        if (norm2(slid) > EPS) return unit(slid);
        Vec t1{-wn.y, wn.x};
        return dot(t1, desired_dir) >= 0 ? t1 : t1 * -1.0;
    }

    Vec self_vel_for(const PlayerView& self, Vec move_in, int tick) const {
        if (self.rush_end > tick) return self.velocity;
        double frac = (self.cast >= 0 && self.cast != FIRE_BARRAGE) ? 0.5 : 1.0;
        if (norm2(self.knockback) > RUN_V * RUN_V) frac = std::min(frac, 0.30);
        if (self.slow_end > tick) frac *= 0.30;
        return move_in * (RUN_V * frac) + self.knockback;
    }

    Vec sim_self_cast_pos(const PlayerView& self, Vec move_in, int ticks, double ring, int tick) const {
        Vec pos = self.pos;
        Vec kb = self.knockback;
        for (int t = 0; t < ticks; ++t) {
            double frac = 0.5;
            if (norm2(kb) > RUN_V * RUN_V) frac = 0.30;
            if (self.slow_end > tick + t) frac *= 0.30;
            Vec v = move_in * (RUN_V * frac) + kb;
            double mt; Vec wn;
            if (first_wall_hit(pos, v, BODY_R, DT, mt, wn)) {
                pos += v * mt;
                v = physics::along_wall(v, wn);
                kb = physics::along_wall(kb, wn);
                pos += v * (DT - mt);
            } else {
                pos += v * DT;
            }
            kb = kb * info.map.friction(pos, ring, info.initial_ring, tick + t);
            if (norm2(kb) < 0.0025) kb = {};
        }
        return pos;
    }

    double sim_lava_damage(Vec pos, Vec kb, double ring, int tick, bool frost_slowed, int steps = 20) const {
        double dmg = 0.0;
        double cur_ring = ring;
        for (int t = 0; t < steps; ++t) {
            int tk = tick + t;
            if ((t & 3) == 0) cur_ring = ring_after(ring, tick, t);
            bool safe = info.map.safe(pos, cur_ring, tk);
            Vec inp{};
            if (!safe) {
                Vec target = fast_safe_target(pos, cur_ring, tk, 0.25);
                inp = unit(target - pos);
            } else if (signed_safe_margin(pos, cur_ring, tk) < 2.6) {
                Vec target = fast_safe_target(pos, cur_ring, tk, 2.2);
                if (norm2(target - pos) > 0.02) inp = unit(target - pos);
                else if (norm2(kb) > 1.0) inp = unit(kb) * -1.0;
            } else if (norm2(kb) > 1.0) {
                inp = unit(kb) * -1.0;
            }
            double frac = 1.0;
            if (norm2(kb) > RUN_V * RUN_V) frac = 0.30;
            if (frost_slowed && t < 18) frac *= 0.30;
            Vec vel = inp * (RUN_V * frac) + kb;
            double mt; Vec wn;
            if (first_wall_hit(pos, vel, BODY_R, DT, mt, wn)) {
                pos += vel * mt;
                vel = physics::along_wall(vel, wn);
                kb = physics::along_wall(kb, wn);
                pos += vel * (DT - mt);
            } else {
                pos += vel * DT;
            }
            kb = kb * info.map.friction(pos, cur_ring, info.initial_ring, tk);
            if (norm2(kb) < 0.0025) kb = {};
            if (!info.map.safe(pos, cur_ring, tk)) dmg += 1.2;
        }
        return dmg;
    }

    // ==================== Tracking & Exact Gravity/Lightning Physics ====================
    void update_tracking(const Observation& obs) {
        const auto& self = obs.self();
        self_hist[obs.tick & 15] = {obs.tick, self.pos, self.velocity};

        if (obs.tick > 160 && obs.radius < prev_radius - EPS) {
            double delta_r = prev_radius - obs.radius;
            double step1 = (info.initial_ring - 3.0) / 1000.0;
            if (obs.radius > 3.01 && step1 > EPS) est_shrink_ticks += delta_r / step1;
            else est_shrink_ticks += delta_r / (3.0 / 240.0);
        }
        prev_radius = obs.radius;

        double total_hp = 0;
        for (const auto& p : obs.players) if (p.alive) total_hp += p.hp;
        if (total_hp < prev_total_hp - 0.1) last_damage_tick_est = obs.tick;
        prev_total_hp = total_hp;

        for (const auto& pr : prev_runes) {
            bool still = false;
            for (const auto& r : obs.runes) if (r.id == pr.id) { still = true; break; }
            if (!still && info.map.safe(pr.pos, obs.radius, obs.tick)) {
                int best_p = -1; double best_d = 3.6;
                for (const auto& p : obs.players) {
                    if (!p.alive || p.team == self.team) continue;
                    double d = norm(tracks[p.seat].pred_pos - pr.pos);
                    if (d < best_d) { best_d = d; best_p = p.seat; }
                }
                if (best_p >= 0) {
                    for (int s = 0; s < SKILL_COUNT; ++s) {
                        if (tracks[best_p].est_cd_end[s] > obs.tick)
                            tracks[best_p].est_cd_end[s] = obs.tick + (tracks[best_p].est_cd_end[s] - obs.tick) / 2;
                    }
                }
            }
        }
        prev_runes = obs.runes;

        for (const auto& pr : obs.projectiles) {
            if (obs.players[pr.owner].team == self.team) continue;
            if (seen_proj_tick.find(pr.id) == seen_proj_tick.end()) {
                seen_proj_tick[pr.id] = pr.sample_tick;
                if (!pr.reflected && pr.skill >= 0 && pr.skill < SKILL_COUNT) {
                    int start_t = std::max(0, pr.sample_tick - SKILLS[pr.skill].windup);
                    tracks[pr.owner].est_cd_end[pr.skill] = std::max(tracks[pr.owner].est_cd_end[pr.skill], start_t + SKILLS[pr.skill].cooldown);
                }
            }
        }
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == self.team) continue;
            if (seen_field_tick.find(f.id) == seen_field_tick.end()) {
                seen_field_tick[f.id] = f.sample_tick;
                tracks[f.owner].est_cd_end[GRAVITY] = std::max(tracks[f.owner].est_cd_end[GRAVITY], f.end_tick - 49 + SKILLS[GRAVITY].cooldown);
            }
        }
        for (const auto& w : obs.warnings) {
            if (obs.players[w.owner].team == self.team) continue;
            if (w.skill == METEOR) {
                tracks[w.owner].est_cd_end[METEOR] = std::max(tracks[w.owner].est_cd_end[METEOR], w.fire_tick - 23 + SKILLS[METEOR].cooldown);
            }
        }

        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            auto& tr = tracks[p.seat];

            if (p.shield_end > tr.prev_shield_end)
                tr.est_cd_end[SHIELD] = p.shield_end - 10 + SKILLS[SHIELD].cooldown;
            tr.prev_shield_end = p.shield_end;

            if (p.rush_end > tr.prev_rush_end)
                tr.est_cd_end[RUSH] = p.rush_end - 6 + SKILLS[RUSH].cooldown;
            tr.prev_rush_end = p.rush_end;

            if (tr.initialized && p.sample_tick > tr.last_sample_tick) {
                double jump = norm(p.pos - tr.last_obs_pos);
                int dt = p.sample_tick - tr.last_sample_tick;
                if (dt == 1 && jump > 2.2 && p.rush_end <= p.sample_tick) {
                    if (player_has[p.seat][TELEPORT] && jump > 4.4)
                        tr.est_cd_end[TELEPORT] = p.sample_tick - 1 + SKILLS[TELEPORT].cooldown;
                    else if (player_has[p.seat][WIND_STEP])
                        tr.est_cd_end[WIND_STEP] = p.sample_tick - 1 + SKILLS[WIND_STEP].cooldown;
                    else if (player_has[p.seat][TELEPORT])
                        tr.est_cd_end[TELEPORT] = p.sample_tick - 1 + SKILLS[TELEPORT].cooldown;
                }
            }

            if (p.cast >= 0) {
                if (tr.cast_streak == 0) {
                    tr.cast_start_obs_tick = obs.tick;
                    tr.cast_start_enemy_pos = p.pos;
                    // Look up OUR exact state at real cast start t0 = p.sample_tick!
                    const auto& snap = self_hist[p.sample_tick & 15];
                    if (snap.tick == p.sample_tick) {
                        tr.cast_start_self_pos = snap.pos;
                        // Enemy Lightning aims at our ~9-tick linear lead from t0 (0.36..0.45s)!
                        tr.cast_start_self_lead = snap.pos + snap.vel * 0.40;
                    } else {
                        tr.cast_start_self_pos = self.pos;
                        tr.cast_start_self_lead = self.pos + self.velocity * 0.25;
                    }
                }
                tr.cast_streak++;
                tr.last_cast_tick = obs.tick;
            } else {
                // If enemy just finished a 2-tick cast near us with Shockwave ready, infer Shockwave CD!
                if (tr.cast_streak >= 1 && tr.cast_streak <= 2 && player_has[p.seat][SHOCKWAVE] &&
                    norm(p.pos - self.pos) < 4.5 && tr.est_cd_end[SHOCKWAVE] <= p.sample_tick) {
                    // Check if any projectile spawned from them recently; if not, likely Shockwave!
                    tr.est_cd_end[SHOCKWAVE] = std::max(tr.est_cd_end[SHOCKWAVE], p.sample_tick - 2 + SKILLS[SHOCKWAVE].cooldown);
                }
                tr.cast_streak = 0;
            }

            if (tr.initialized) {
                if (obs.tick < tr.est_grav_immune_end) {
                    tr.est_pull = {};
                } else {
                    const FieldView* nearest_f = nullptr;
                    double best_d2 = INF;
                    for (const auto& f : obs.fields) {
                        if (obs.players[f.owner].team == p.team || f.end_at <= obs.tick) continue;
                        double d2 = norm2(f.pos - tr.pred_pos);
                        double reach = f.radius + BODY_R;
                        if (d2 <= reach * reach && d2 < best_d2) { best_d2 = d2; nearest_f = &f; }
                    }
                    if (nearest_f) {
                        Vec u = unit(nearest_f->pos - tr.pred_pos);
                        tr.est_pull = limit(tr.est_pull + u * (11.5 * DT), 5.5);
                        if (++tr.est_pull_ticks >= 26) {
                            tr.est_grav_immune_end = obs.tick + 28;
                            tr.est_pull_ticks = 0;
                        }
                    } else {
                        tr.est_pull = {};
                        tr.est_pull_ticks = 0;
                    }
                }
            }

            Vec obs_vol = p.velocity - p.knockback;
            if (norm2(tr.est_pull) > 0.2) obs_vol = limit(obs_vol - tr.est_pull * 0.7, RUN_V);

            if (!tr.initialized) {
                tr.smooth_vol = obs_vol;
                tr.prev_obs_vol = obs_vol;
                tr.dir_stability = 0.75;
                tr.initialized = true;
            } else {
                if (norm(obs_vol) > 1.0 && norm(tr.prev_obs_vol) > 1.0) {
                    double align = dot(unit(obs_vol), unit(tr.prev_obs_vol));
                    double inst_stab = std::clamp((align + 0.25) / 1.25, 0.15, 1.0);
                    tr.dir_stability = tr.dir_stability * 0.50 + inst_stab * 0.50;
                }
                tr.smooth_vol = tr.smooth_vol * 0.22 + obs_vol * 0.78;
                tr.prev_obs_vol = obs_vol;
            }
            tr.last_obs_pos = p.pos;
            tr.last_obs_vel = p.velocity;
            tr.last_sample_tick = p.sample_tick;

            const FieldView* active_f = nullptr;
            bool in_own_g = false;
            Vec own_g_c{};
            double own_g_rem = 0;
            for (const auto& f : obs.fields) {
                if (obs.players[f.owner].team == p.team || f.end_at <= obs.tick) continue;
                if (norm(p.pos - f.pos) <= f.radius + BODY_R + 0.5) {
                    active_f = &f;
                    if (f.owner == self.seat) {
                        in_own_g = true;
                        own_g_c = f.pos;
                        own_g_rem = f.end_at - obs.tick;
                    }
                }
            }

            int lag = std::max(0, obs.tick - p.sample_tick);
            Vec pos = p.pos;
            Vec kb = p.knockback;
            Vec vol = obs_vol;
            Vec pull_sim = tr.est_pull;
            int p_ticks_sim = std::max(0, tr.est_pull_ticks - lag);
            int imm_end_sim = tr.est_grav_immune_end;
            if (active_f && norm2(pull_sim) < 0.01 && p.sample_tick >= imm_end_sim) pull_sim = {};

            for (int t = 0; t < lag; ++t) {
                int tk = p.sample_tick + t;
                Vec cur_pull{};
                if (active_f && tk < active_f->end_at && tk >= imm_end_sim &&
                    norm(pos - active_f->pos) <= active_f->radius + BODY_R) {
                    pull_sim = limit(pull_sim + unit(active_f->pos - pos) * (11.5 * DT), 5.5);
                    cur_pull = pull_sim;
                    if (++p_ticks_sim >= 26) { imm_end_sim = tk + 28; p_ticks_sim = 0; }
                } else {
                    pull_sim = {};
                    p_ticks_sim = 0;
                }
                Vec v = vol + kb + cur_pull;
                if (norm2(kb) < 1.0 && norm2(cur_pull) < 0.1 && info.map.safe(pos, obs.radius, tk) &&
                    !info.map.safe(pos + v * DT, obs.radius, tk)) {
                    Vec safe_dir = unit(fast_safe_target(pos, obs.radius, tk, 0.8) - pos);
                    vol = safe_dir * norm(vol);
                    v = vol + kb;
                }
                double mt; Vec wn;
                if (first_wall_hit(pos, v, BODY_R, DT, mt, wn)) {
                    pos += v * mt;
                    v = physics::along_wall(v, wn);
                    kb = physics::along_wall(kb, wn);
                    pos += v * (DT - mt);
                } else {
                    pos += v * DT;
                }
                kb = kb * info.map.friction(pos, obs.radius, info.initial_ring, tk);
                if (norm2(kb) < 0.0025) kb = {};
            }
            tr.pred_pos = pos;
            tr.pred_kb = kb;
            tr.pred_vol = tr.smooth_vol;
            tr.pred_vel = vol + kb + pull_sim;
            tr.pred_hp = p.hp;
            tr.pred_shielding = (p.shield_end > obs.tick);
            tr.pred_rushing = (p.rush_end > obs.tick);
            tr.pred_frost_slowed = (p.slow_end > obs.tick);
            tr.pred_in_gravity = (active_f != nullptr && norm(pos - active_f->pos) <= active_f->radius + BODY_R);
            tr.pred_in_own_gravity = (in_own_g && norm(pos - own_g_c) <= SKILLS[GRAVITY].radius + BODY_R + 0.3);
            tr.own_grav_center = own_g_c;
            tr.own_grav_rem = own_g_rem;
        }
    }

    Vec predict_enemy_at(int seat, double dt_sec, const Observation& obs) const {
        const auto& tr = tracks[seat];
        const auto& p = obs.players[seat];
        Vec pos = tr.pred_pos;
        Vec kb = tr.pred_kb;

        double trust = (0.68 + 0.28 * tr.dir_stability) * std::exp(-dt_sec * 0.52);
        Vec vol = tr.pred_vol * trust;
        if (tr.pred_frost_slowed) vol = limit(vol, RUN_V * 0.30);
        else vol = limit(vol, RUN_V);

        bool deterministic_walk = false;
        if (!obs.runes.empty() && norm2(kb) < 4.0) {
            const auto& r = obs.runes[0];
            if (norm(r.pos - pos) < 9.0) {
                Vec to_r = unit(r.pos - pos);
                if (dot(unit(tr.pred_vol), to_r) > 0.30 || norm(r.pos - pos) < 4.5) {
                    double spd = tr.pred_frost_slowed ? RUN_V * 0.30 : RUN_V;
                    vol = to_r * spd;
                    deterministic_walk = true;
                }
            }
        }
        if (!info.map.safe(pos, obs.radius, obs.tick)) {
            Vec ns = fast_safe_target(pos, obs.radius, obs.tick, 0.4);
            double spd = tr.pred_frost_slowed ? RUN_V * 0.30 : RUN_V;
            vol = unit(ns - pos) * spd;
            deterministic_walk = true;
        }

        const FieldView* active_f = nullptr;
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == p.team || f.end_at <= obs.tick) continue;
            if (norm(pos - f.pos) <= f.radius + BODY_R + 0.4) { active_f = &f; break; }
        }
        Vec pull_sim = tr.est_pull;
        int p_ticks_sim = tr.est_pull_ticks;
        int imm_end_sim = tr.est_grav_immune_end;

        int steps = std::max(0, int(std::round(dt_sec / DT)));
        for (int t = 0; t < steps; ++t) {
            int tk = obs.tick + t;
            Vec v_vol = vol;
            if (norm2(kb) > RUN_V * RUN_V) v_vol = limit(v_vol, RUN_V * 0.30);
            Vec cur_pull{};
            if (active_f && tk < active_f->end_at && norm(pos - active_f->pos) <= active_f->radius + BODY_R) {
                if (tk >= imm_end_sim) {
                    pull_sim = limit(pull_sim + unit(active_f->pos - pos) * (11.5 * DT), 5.5);
                    cur_pull = pull_sim;
                    if (++p_ticks_sim >= 26) { imm_end_sim = tk + 28; p_ticks_sim = 0; }
                } else {
                    Vec out_core = norm(pos - active_f->pos) > 0.15 ? unit(pos - active_f->pos) : unit(fast_safe_target(pos, obs.radius, tk, 2.0) - pos);
                    double spd = tr.pred_frost_slowed ? RUN_V * 0.30 : RUN_V;
                    v_vol = out_core * spd;
                }
            } else {
                pull_sim = {};
                p_ticks_sim = 0;
            }
            Vec v = v_vol + kb + cur_pull;
            if (!deterministic_walk && norm2(kb) < 2.0 && norm2(cur_pull) < 0.1 &&
                info.map.safe(pos, obs.radius, tk) && !info.map.safe(pos + v * DT, obs.radius, tk)) {
                Vec ns = fast_safe_target(pos, obs.radius, tk, 0.8);
                v_vol = unit(ns - pos) * norm(v_vol);
                v = v_vol + kb;
            }
            double mt; Vec wn;
            if (first_wall_hit(pos, v, BODY_R, DT, mt, wn)) {
                pos += v * mt;
                v = physics::along_wall(v, wn);
                kb = physics::along_wall(kb, wn);
                pos += v * (DT - mt);
            } else {
                pos += v * DT;
            }
            kb = kb * info.map.friction(pos, obs.radius, info.initial_ring, tk);
            if (norm2(kb) < 0.0025) kb = {};
        }
        return pos;
    }

    // ==================== Projectile Extrapolation ====================
    std::vector<ExtProj> extrapolate_projectiles(const Observation& obs, double base_lava_risk) const {
        const auto& self = obs.self();
        std::vector<ExtProj> out;
        out.reserve(obs.projectiles.size());
        for (const auto& pr : obs.projectiles) {
            if (obs.players[pr.owner].team == self.team) continue;
            ExtProj e;
            e.id = pr.id; e.owner = pr.owner; e.skill = pr.skill; e.power = pr.power;
            e.pos = pr.pos; e.vel = pr.velocity; e.radius = pr.radius;
            e.remaining = pr.remaining; e.damage = pr.damage; e.knockback = pr.knockback;
            e.reflected = pr.reflected;
            if (e.skill == BOOMERANG && norm(e.vel) < SKILLS[BOOMERANG].speed * 0.75) continue;

            int lag = std::max(0, obs.tick - pr.sample_tick);
            for (int t = 0; t < lag && e.live; ++t) {
                if (e.skill == ARCANE_LANCE && !e.reflected) {
                    Vec target = self.pos;
                    double best_d2 = norm2(self.pos - e.pos);
                    for (const auto& q : obs.players) {
                        if (!q.alive || q.team == obs.players[e.owner].team || q.seat == self.seat) continue;
                        double d2 = norm2(tracks[q.seat].pred_pos - e.pos);
                        if (d2 < best_d2) { best_d2 = d2; target = tracks[q.seat].pred_pos; }
                    }
                    if (norm2(target - e.pos) > EPS) e.vel = unit(target - e.pos) * SKILLS[ARCANE_LANCE].speed;
                }
                double spd = norm(e.vel);
                if (spd <= EPS) break;
                double step_t = std::min(DT, e.remaining / spd);
                if (e.skill != MAGMA_ORB) {
                    double mt; Vec wn;
                    if (first_wall_hit(e.pos, e.vel, e.radius, step_t, mt, wn)) {
                        e.pos += e.vel * mt;
                        e.remaining = std::max(0.0, e.remaining - spd * mt);
                        if (e.skill == FIREBALL) {
                            double inw = dot(e.vel, wn);
                            if (inw < -EPS) e.vel = e.vel - wn * (2.0 * inw);
                            e.pos += wn * 1e-4;
                            double rem_t = step_t - mt;
                            e.pos += e.vel * rem_t;
                            e.remaining = std::max(0.0, e.remaining - spd * rem_t);
                        } else {
                            e.live = false;
                            break;
                        }
                        continue;
                    }
                }
                e.pos += e.vel * step_t;
                e.remaining = std::max(0.0, e.remaining - spd * step_t);
                if (e.remaining <= EPS) { e.live = false; break; }
            }
            if (!e.live) continue;

            double d_me = norm(e.pos - self.pos);
            if (d_me > 19.0) continue;

            double spd = norm(e.vel);
            if (spd > EPS && e.skill != MAGMA_ORB) {
                double mt; Vec wn;
                if (first_wall_hit(e.pos, e.vel, e.radius, e.remaining / spd, mt, wn)) {
                    e.wall_time = mt;
                    if (e.skill == FIREBALL && mt < 0.55) {
                        e.has_bounce = true;
                        e.bounce_time = mt;
                        e.bounce_pos = e.pos + e.vel * mt + wn * 1e-4;
                        double inw = dot(e.vel, wn);
                        e.bounce_vel = (inw < -EPS) ? (e.vel - wn * (2.0 * inw)) : e.vel;
                        e.bounce_rem = std::max(0.0, e.remaining - spd * mt);
                    }
                }
            }
            if (e.skill == FROSTBOLT && !e.reflected && spd > EPS) {
                double tb = std::min(e.remaining / spd, e.wall_time);
                if (tb <= 0.78) {
                    e.will_frost_burst = true;
                    e.frost_burst_time = tb;
                    e.frost_burst_pos = e.pos + e.vel * tb;
                }
            }

            bool threatening = false;
            if (spd > EPS && d_me < 15.0) {
                Vec to_me = self.pos - e.pos;
                double along = dot(to_me, e.vel / spd);
                if (along > -1.0 && along < e.remaining + 2.0) {
                    double perp = norm(to_me - (e.vel / spd) * std::max(0.0, along));
                    if (perp < 3.8 || e.skill == ARCANE_LANCE) threatening = true;
                }
            }
            if (threatening) {
                Vec imp = (e.skill == HOOK) ? (unit(tracks[e.owner].pred_pos - self.pos) * e.knockback)
                                            : (unit(e.vel) * e.knockback);
                bool will_slow = (self.slow_end > obs.tick) || (e.skill == FROSTBOLT);
                double post_lava = sim_lava_damage(self.pos, self.knockback + imp, obs.radius, obs.tick, will_slow, 16);
                double extra_lava = std::max(0.0, post_lava - base_lava_risk);
                e.exact_hit_cost = e.damage + extra_lava * 1.50 + e.knockback * 0.65;
                if (e.skill == FROSTBOLT) e.exact_hit_cost += 46.0;
                if (e.skill == HOOK) e.exact_hit_cost += 58.0;
                if (e.skill == SWAP) e.exact_hit_cost += (signed_safe_margin(self.pos, obs.radius, obs.tick) > 1.0 ? 50.0 : -15.0);
            } else {
                e.exact_hit_cost = e.damage + e.knockback * 1.3;
                if (e.skill == FROSTBOLT) e.exact_hit_cost += 42.0;
                if (e.skill == HOOK) e.exact_hit_cost += 52.0;
            }
            // LETHAL SPELL KILL AWARENESS: any shot that kills us outright is MAXIMUM threat!
            if (e.damage >= self.hp - 1.5) e.exact_hit_cost += 140.0;
            else if (self.hp < 45.0) e.exact_hit_cost *= 1.35;
            out.push_back(e);
        }
        return out;
    }

    // ==================== Fast Wall-Aware Arcane Lance Simulator ====================
    struct LanceSim {
        bool hits = false;
        int hit_seat = -1;
        Vec hit_dir{};
        bool hits_wall = false;
    };

    LanceSim simulate_arcane_lance(Vec launch_pos, Vec init_dir, const Observation& obs) const {
        const auto& self = obs.self();
        LanceSim res;
        Vec pos = launch_pos;
        Vec vel = unit(init_dir) * SKILLS[ARCANE_LANCE].speed;
        double rem = SKILLS[ARCANE_LANCE].range;
        double rad = SKILLS[ARCANE_LANCE].radius;

        std::array<Vec, MAX_PLAYERS> epos{};
        std::array<Vec, MAX_PLAYERS> evel{};
        std::array<bool, MAX_PLAYERS> alive{};
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            alive[p.seat] = true;
            epos[p.seat] = predict_enemy_at(p.seat, 5 * DT, obs);
            const auto& tr = tracks[p.seat];
            if (tr.pred_in_own_gravity && tr.own_grav_rem > 14) {
                evel[p.seat] = {};
            } else if (tr.pred_frost_slowed) {
                evel[p.seat] = unit(epos[p.seat] - launch_pos) * 1.2;
            } else {
                Vec flee = unit(epos[p.seat] - launch_pos);
                if (signed_safe_margin(epos[p.seat] + flee * 2.5, obs.radius, obs.tick + 15) < 0.0) {
                    flee = unit(fast_safe_target(epos[p.seat], obs.radius, obs.tick + 15, 1.5) - epos[p.seat]);
                }
                evel[p.seat] = flee * 2.0;
            }
        }

        const double step_dt = 2.0 * DT;
        for (int t = 0; t < 15 && rem > EPS; ++t) {
            int target = -1; double best_d2 = INF;
            for (int s = 0; s < info.count; ++s) {
                if (!alive[s]) continue;
                double d2 = norm2(epos[s] - pos);
                if (d2 < best_d2) { best_d2 = d2; target = s; }
            }
            if (target < 0) break;
            if (t > 0 && norm2(epos[target] - pos) > EPS) {
                vel = unit(epos[target] - pos) * SKILLS[ARCANE_LANCE].speed;
            }
            double dt_use = std::min(step_dt, rem / SKILLS[ARCANE_LANCE].speed);
            double move_d = SKILLS[ARCANE_LANCE].speed * dt_use;
            if (!info.map.walls.empty() && ray_wall_dist(pos, unit(vel), rad, move_d) < move_d - 1e-4) {
                res.hits_wall = true;
                return res;
            }
            for (int s = 0; s < info.count; ++s) {
                if (!alive[s]) continue;
                double tc = physics::contact(pos - epos[s], vel - evel[s], rad + BODY_R + 0.08, dt_use);
                if (tc < INF) {
                    res.hits = true;
                    res.hit_seat = s;
                    res.hit_dir = unit(vel);
                    return res;
                }
            }
            pos += vel * dt_use;
            rem -= move_d;
            for (int s = 0; s < info.count; ++s) {
                if (!alive[s]) continue;
                Vec np = epos[s] + evel[s] * dt_use;
                if (info.map.open(np)) epos[s] = np;
            }
        }
        return res;
    }

    bool find_fireball_bounce(Vec from, Vec target, Vec& out_aim) const {
        if (info.map.walls.empty()) return false;
        double best_err = 0.50;
        bool found = false;
        for (const auto& w : info.map.walls) {
            if (norm2(w.pos - from) > 150.0 || norm2(w.pos - target) > 150.0) continue;
            Vec mid = (from + target) * 0.5;
            Vec base = unit(mid - w.pos);
            if (norm2(base) <= EPS) base = {1, 0};
            double base_ang = std::atan2(base.y, base.x);
            double r_eff = w.radius + SKILLS[FIREBALL].radius + 0.01;
            for (int k = -8; k <= 8; ++k) {
                double ang = base_ang + k * (PI / 16.0);
                Vec n{std::cos(ang), std::sin(ang)};
                Vec hit_pt = w.pos + n * r_eff;
                Vec d1 = hit_pt - from;
                double dist1 = norm(d1);
                if (dist1 < 0.5 || dist1 > 14.0) continue;
                Vec u1 = d1 / dist1;
                if (dot(u1, n) >= -0.08) continue;
                if (ray_wall_dist(from, u1, SKILLS[FIREBALL].radius, dist1 - 0.05) < dist1 - 0.12) continue;
                Vec u2 = u1 - n * (2.0 * dot(u1, n));
                double rem = SKILLS[FIREBALL].range - dist1;
                Vec to_t = target - hit_pt;
                double along = dot(to_t, u2);
                if (along < 0.2 || along > rem) continue;
                double perp = norm(to_t - u2 * along);
                if (perp < best_err) {
                    if (ray_wall_dist(hit_pt + n * 0.02, u2, SKILLS[FIREBALL].radius, along) >= along - 0.12) {
                        best_err = perp;
                        out_aim = hit_pt;
                        found = true;
                    }
                }
            }
        }
        return found;
    }

    // ==================== Move Evaluation (8-Tick Exact Rollout) ====================
    double evaluate_move(Vec dir_input, const Observation& obs, const std::vector<ExtProj>& projs,
                         int primary_enemy, Vec desired_anchor, bool anchor_reachable, Vec cached_ns,
                         bool want_rune, Vec rune_pos, bool enemy_has_frost_ready) const {
        const auto& self = obs.self();
        bool casting = (self.cast >= 0 && self.cast != FIRE_BARRAGE);

        Vec p = self.pos;
        Vec kb = self.knockback;
        Vec vel0 = self_vel_for(self, dir_input, obs.tick);
        double score = 0.0;

        if (norm2(dir_input) < 0.01) score -= 12.0;

        Vec pos_hist[9];
        pos_hist[0] = p;
        for (int t = 1; t <= 8; ++t) {
            double f = (casting && t <= (self.cast_end - obs.tick)) ? 0.5 : 1.0;
            if (norm2(kb) > RUN_V * RUN_V) f = std::min(f, 0.30);
            if (self.slow_end > obs.tick + t) f *= 0.30;
            Vec v = dir_input * (RUN_V * f) + kb;
            double mt; Vec wn;
            if (first_wall_hit(p, v, BODY_R, DT, mt, wn)) {
                p += v * mt;
                v = physics::along_wall(v, wn);
                kb = physics::along_wall(kb, wn);
                p += v * (DT - mt);
            } else {
                p += v * DT;
            }
            kb = kb * info.map.friction(p, obs.radius, info.initial_ring, obs.tick + t);
            if (norm2(kb) < 0.0025) kb = {};
            pos_hist[t] = p;
        }

        // 1. Lava, Interior Control, Ice Avoidance, Bridge Evacuation
        double cur_m = signed_safe_margin(self.pos, obs.radius, obs.tick);
        double end_ring = ring_after(obs.radius, obs.tick, 8);
        int end_tick = obs.tick + 8;
        double end_m = signed_safe_margin(pos_hist[8], end_ring, end_tick);
        double mid_m = signed_safe_margin(pos_hist[4], ring_after(obs.radius, obs.tick, 4), obs.tick + 4);

        for (int t = 1; t <= 8; ++t) {
            if (!info.map.safe(pos_hist[t], end_ring, obs.tick + t)) score -= 32.0;
        }
        if (cur_m < 0.0) {
            score += (norm(self.pos - cached_ns) - norm(pos_hist[6] - cached_ns)) * 26.0;
        } else {
            double m_cap = std::min(6.5, obs.radius * 0.62);
            score += std::min(end_m, m_cap) * 5.0 + std::min(mid_m, m_cap) * 2.2;
            if (end_m < 2.0) score -= (2.0 - end_m) * 18.0;
            if (end_m < 0.9) score -= (0.9 - end_m) * 28.0;
        }

        if (info.map.bridge_until > 0 && obs.tick + 80 >= info.map.bridge_until && obs.tick < info.map.bridge_until) {
            bool on_bridge = (std::abs(pos_hist[6].x) <= info.map.bridge_length + 0.3 &&
                              std::abs(pos_hist[6].y) <= info.map.bridge_width + 0.3);
            if (on_bridge) {
                bool on_isl = false;
                for (const auto& isl : info.map.islands)
                    if (norm(pos_hist[6] - isl.pos) <= isl.radius - 0.5) { on_isl = true; break; }
                if (!on_isl) score -= 45.0;
            }
        }
        if (is_ice(pos_hist[6], obs.radius, obs.tick + 6)) score -= 4.5;
        if (enemy_has_frost_ready && !info.map.walls.empty()) {
            double wc = nearest_wall_clearance(pos_hist[6]);
            if (wc < 2.35) score -= (2.35 - wc) * 4.5;
        }

        // 2. Incoming Projectile Dodge
        double dodge_mult = (cur_m < 0.0) ? 1.45 : (self.hp < 50.0 ? 1.25 : 1.0);
        for (const auto& pr : projs) {
            double spd = norm(pr.vel);
            if (spd <= EPS) continue;
            double max_t = std::min({0.64, pr.remaining / spd, pr.wall_time});
            double hit_r = pr.radius + BODY_R + 0.24;
            double severity = pr.exact_hit_cost * dodge_mult;
            if (max_t > EPS) {
                double t_hit = physics::contact(pr.pos - self.pos, pr.vel - vel0, hit_r, max_t);
                double min_dist = INF, best_t = INF;
                Vec p_pr = pr.pos, v_pr = pr.vel;
                for (int t = 0; t <= 8; ++t) {
                    if (t * DT > max_t + EPS) break;
                    double d = norm(p_pr - pos_hist[t]);
                    if (d < min_dist) { min_dist = d; best_t = t * DT; }
                    if (pr.skill == ARCANE_LANCE && !pr.reflected) {
                        Vec u = unit(pos_hist[t] - p_pr);
                        if (norm2(u) > EPS) v_pr = u * SKILLS[ARCANE_LANCE].speed;
                    }
                    p_pr += v_pr * DT;
                }
                if (t_hit < INF || min_dist < hit_r) {
                    double urgency = 1.0 / (0.13 + std::min(t_hit, best_t));
                    score -= severity * 1.95 * urgency;
                } else if (min_dist < hit_r + 1.25) {
                    double prox = (hit_r + 1.25 - min_dist) / 1.25;
                    score -= severity * 0.58 * prox;
                }
            }
            if (pr.has_bounce && pr.bounce_rem > EPS) {
                double bt_end = std::min(0.45, pr.bounce_time + pr.bounce_rem / spd);
                for (int t = 0; t <= 8; ++t) {
                    double ts = t * DT;
                    if (ts < pr.bounce_time || ts > bt_end) continue;
                    Vec bp = pr.bounce_pos + pr.bounce_vel * (ts - pr.bounce_time);
                    double d = norm(bp - pos_hist[t]);
                    if (d < hit_r) score -= severity * 1.65 / (0.15 + ts);
                }
            }
            if (pr.will_frost_burst) {
                int bt = std::clamp(int(std::round(pr.frost_burst_time / DT)), 0, 8);
                double bd = norm(pos_hist[bt] - pr.frost_burst_pos);
                double br = 2.2 + BODY_R + 0.22;
                if (bd < br) score -= 120.0 * (1.0 + (br - bd) / br);
                else if (bd < br + 0.85) score -= 24.0 * (br + 0.85 - bd);
            }
        }

        // 3. Warnings (Meteor)
        for (const auto& w : obs.warnings) {
            if (w.skill == METEOR) {
                int idx = std::min(8, std::max(0, w.fire_tick - obs.tick));
                double d = norm(pos_hist[idx] - w.pos);
                double reach = w.radius + BODY_R + 0.20;
                double mult = (w.owner == self.seat) ? 0.25 : 1.0;
                if (d < reach) score -= 180.0 * mult * (1.0 + (reach - d) / reach);
                else if (d < reach + 1.0) score -= 26.0 * mult * (reach + 1.0 - d);
            }
        }

        // 4. Triggered Enemy Mines
        for (const auto& m : obs.mines) {
            if (obs.players[m.owner].team == self.team) continue;
            int idx = std::min(8, std::max(0, int(std::round(m.detonate_at - obs.tick))));
            double d = norm(pos_hist[idx] - m.pos);
            double reach = SKILLS[FIRE_MINE].radius + BODY_R + 0.20;
            if (d < reach) score -= 130.0 * (1.0 + (reach - d) / reach);
        }

        // 5. Enemy Gravity Fields
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == self.team || f.end_at <= obs.tick) continue;
            double d = norm(pos_hist[6] - f.pos);
            double reach = f.radius + BODY_R + 0.30;
            if (d < reach) {
                score -= 78.0 + (reach - d) * 22.0;
                if (f.end_at - obs.tick <= 18 && d < 1.9) score -= 155.0;
            }
        }

        // 6. Enemy Proximity, Exact Anti-Lightning Beam Dodge, Back-to-Lava, FFA Anti-Sandwich
        int alive_enemies = 0;
        for (const auto& e : obs.players) {
            if (!e.alive || e.team == self.team) continue;
            ++alive_enemies;
            const auto& tr = tracks[e.seat];
            Vec ep = tr.pred_pos;
            double d_end = norm(pos_hist[6] - ep);

            bool has_sw = player_has[e.seat][SHOCKWAVE] && tr.est_cd_end[SHOCKWAVE] <= obs.tick + 12;
            bool has_ru = player_has[e.seat][RUSH] && tr.est_cd_end[RUSH] <= obs.tick + 10;
            if (has_sw && d_end < 4.6) score -= (4.6 - d_end) * 22.0;
            if (has_ru && d_end < 6.0) score -= (6.0 - d_end) * (has_sw ? 13.0 : 8.5);
            if (player_has[e.seat][FIRE_BARRAGE] && tr.est_cd_end[FIRE_BARRAGE] <= obs.tick + 10 && d_end < 5.5)
                score -= (5.5 - d_end) * 5.0;

            int since_start = obs.tick - tr.cast_start_obs_tick;
            if (since_start >= 0 && since_start <= 6 && d_end < 16.0) {
                Vec to_me = unit(self.pos - ep);
                Vec delta = pos_hist[5] - self.pos;
                double lateral = std::abs(delta.x * (-to_me.y) + delta.y * to_me.x);
                double juke_w = (d_end < 8.5) ? 13.5 : 8.2;
                if (player_has[e.seat][LIGHTNING] && tr.est_cd_end[LIGHTNING] <= obs.tick + 6) {
                    juke_w += 9.0;
                    // Dodge BOTH direct line AND linear-lead Lightning line at fire tick (cast_start_obs_tick + 5)!
                    int t_fire_idx = std::clamp(5 - since_start, 1, 6);
                    Vec p_chk = pos_hist[t_fire_idx];
                    for (Vec aim_pt : {tr.cast_start_self_pos, tr.cast_start_self_lead}) {
                        Vec bdir = unit(aim_pt - tr.cast_start_enemy_pos);
                        if (norm2(bdir) > EPS) {
                            Vec rel = p_chk - tr.cast_start_enemy_pos;
                            double along = dot(rel, bdir);
                            if (along > 0.0 && along < SKILLS[LIGHTNING].range + 0.5) {
                                double perp = std::abs(rel.x * (-bdir.y) + rel.y * bdir.x);
                                if (perp < 1.35) score -= (1.35 - perp) * 44.0;
                            }
                        }
                    }
                }
                score += lateral * juke_w;
            }

            if (d_end < 14.0) {
                Vec push_dir = unit(pos_hist[6] - ep);
                double kb_probe = player_has[e.seat][MAGMA_ORB] ? 8.2 : 6.0;
                double m_behind = signed_safe_margin(pos_hist[6] + push_dir * kb_probe, end_ring, end_tick);
                if (m_behind < 0.0) score -= std::min(5.5, -m_behind) * 4.4;
            }
        }
        if (alive_enemies >= 2) {
            for (const auto& a : obs.players) {
                if (!a.alive || a.team == self.team) continue;
                for (const auto& b : obs.players) {
                    if (!b.alive || b.team == self.team || b.seat <= a.seat) continue;
                    Vec pa = tracks[a.seat].pred_pos, pb = tracks[b.seat].pred_pos;
                    if (norm2(pa - pb) < 280.0) {
                        double sd = std::sqrt(point_seg_dist2(pos_hist[6], pa, pb));
                        if (sd < 3.8) score -= (3.8 - sd) * 6.8;
                    }
                }
            }
        }

        // 7. Aggressive Rune Acquisition
        if (want_rune) {
            double min_rd = INF;
            for (int t = 1; t <= 6; ++t) min_rd = std::min(min_rd, norm(pos_hist[t] - rune_pos));
            double cur_rd = norm(self.pos - rune_pos);
            double rune_w = (self.hp < MAX_HP - 20.0) ? 44.0 : 32.0;
            score += (cur_rd - min_rd) * rune_w;
        }

        // 8. Build-Adaptive Combat Spacing + Fluid Strafe + Saturated Anchor Pull!
        if (primary_enemy >= 0) {
            const auto& tr = tracks[primary_enemy];
            Vec ep = tr.pred_pos;
            double d = norm(pos_hist[6] - ep);

            bool enemy_no_mob = !player_has[primary_enemy][TELEPORT] &&
                                !player_has[primary_enemy][RUSH] &&
                                !player_has[primary_enemy][WIND_STEP];
            bool enemy_short_range = enemy_no_mob &&
                                     (player_has[primary_enemy][FIRE_BARRAGE] ||
                                      player_has[primary_enemy][SHOCKWAVE] ||
                                      player_has[primary_enemy][BOOMERANG]) &&
                                     !player_has[primary_enemy][MAGMA_ORB] &&
                                     !player_has[primary_enemy][FROSTBOLT] &&
                                     !player_has[primary_enemy][LIGHTNING];
            bool enemy_brawler = player_has[primary_enemy][SHOCKWAVE] ||
                                 player_has[primary_enemy][FIRE_BARRAGE] ||
                                 player_has[primary_enemy][RUSH];
            double ideal_d = enemy_short_range ? 10.4 : (enemy_brawler ? 9.4 : 7.0);
            int eta_al = 5 + int(std::ceil((norm(ep - self.pos) / SKILLS[ARCANE_LANCE].speed) / DT));
            bool sh_will_block = player_has[primary_enemy][SHIELD] && (obs.tick + eta_al >= tr.est_cd_end[SHIELD] - 2);
            bool sw_will_block = player_has[primary_enemy][SHOCKWAVE] && (obs.tick + eta_al >= tr.est_cd_end[SHOCKWAVE] - 2);
            if (self.cd_end[ARCANE_LANCE] <= obs.tick + 12 && !tr.pred_shielding && !sh_will_block && !sw_will_block) {
                ideal_d = std::min(ideal_d, enemy_short_range ? 8.8 : (enemy_brawler ? 8.2 : 6.2));
            }
            if (alive_enemies >= 2) ideal_d += (self.hp < 70.0 ? 2.0 : 1.3);
            // Never let ideal combat distance push us onto the lava edge as the ring shrinks!
            double ring_cap = (alive_enemies >= 2) ? (obs.radius * 0.64) : (obs.radius * 0.82);
            ideal_d = std::min(ideal_d, std::max(3.5, ring_cap));
            score -= std::abs(d - ideal_d) * 1.25;

            Vec to_e = unit(ep - self.pos);
            Vec perp{-to_e.y, to_e.x};
            double sign = ((obs.tick / 14 + info.seat) % 2) ? 1.0 : -1.0;
            score += dot(dir_input, perp * sign) * 2.4;
        }

        if (anchor_reachable) {
            double anchor_w = (obs.radius < 8.5) ? 5.0 : (!info.map.islands.empty() ? 3.5 : (alive_enemies >= 2 ? 3.2 : 1.7));
            double d0 = std::max(1.8, norm(self.pos - desired_anchor));
            double d6 = std::max(1.8, norm(pos_hist[6] - desired_anchor));
            score += (d0 - d6) * anchor_w;
        }

        return score;
    }

    int pick_primary_enemy(const Observation& obs) const {
        const auto& self = obs.self();
        int best = -1;
        double best_sc = -1e9;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            const auto& tr = tracks[p.seat];
            double d = norm(tr.pred_pos - self.pos);
            double em = signed_safe_margin(tr.pred_pos, obs.radius, obs.tick);
            double sc = -d * 1.4;
            if (em < 0.0) sc += 36.0;
            else if (em < 2.6) sc += (2.6 - em) * 7.5;
            sc += (MAX_HP - p.hp) * 0.28;
            if (tr.pred_frost_slowed) sc += 16.0;
            if (tr.pred_in_own_gravity) sc += 38.0;
            else if (tr.pred_in_gravity) sc += 22.0;
            if (has_los(self.pos, tr.pred_pos, 0.32)) sc += 7.0;
            if (!obs.runes.empty() && norm(tr.pred_pos - obs.runes[0].pos) < 5.5) sc += 18.0;
            if (sc > best_sc) { best_sc = sc; best = p.seat; }
        }
        return best;
    }

    Vec lead_fireball_target(int seat, Vec my_launch, const Observation& obs, Vec& out_pred_hit) const {
        const auto& self = obs.self();
        Vec est = tracks[seat].pred_pos;
        for (int iter = 0; iter < 3; ++iter) {
            double dist = norm(est - my_launch);
            double t = SKILLS[FIREBALL].windup * DT + dist / SKILLS[FIREBALL].speed;
            t = std::min(t, 1.15);
            est = predict_enemy_at(seat, t, obs);
        }
        double em = signed_safe_margin(est, obs.radius, obs.tick + 3);
        if (em >= 0.0 && em < 2.0) {
            Vec out = lava_outward_dir(est, obs.radius, obs.tick + 3);
            est += out * -0.18;
        }
        out_pred_hit = est;
        return self.pos + (est - my_launch);
    }

    double knockback_lava_value(int seat, Vec push_dir, double kb_mag, const Observation& obs) const {
        const auto& tr = tracks[seat];
        double base = sim_lava_damage(tr.pred_pos, tr.pred_kb, obs.radius, obs.tick, tr.pred_frost_slowed, 16);
        double after = sim_lava_damage(tr.pred_pos, tr.pred_kb + unit(push_dir) * kb_mag, obs.radius, obs.tick, tr.pred_frost_slowed, 16);
        return std::max(0.0, after - base);
    }

    // ==================== Main Decision Function ====================
    Action decide(const Observation& obs) {
        update_tracking(obs);
        const auto& self = obs.self();
        if (!self.alive) return {};

        double cur_lava_risk = sim_lava_damage(self.pos, self.knockback, obs.radius, obs.tick, self.slow_end > obs.tick, 22);
        auto projs = extrapolate_projectiles(obs, cur_lava_risk);
        int primary = pick_primary_enemy(obs);
        if (primary < 0) return {};

        Vec anchor = safest_anchor(self.pos, obs.radius, obs.tick);
        bool anchor_reach = walk_reachable(self.pos, anchor, obs.radius, obs.tick);
        Vec ns = nearest_safe_point(self.pos, obs.radius, obs.tick, 0.50);
        double my_margin = signed_safe_margin(self.pos, obs.radius, obs.tick);

        bool enemy_has_frost_ready = false;
        for (const auto& e : obs.players) {
            if (!e.alive || e.team == self.team) continue;
            if (player_has[e.seat][FROSTBOLT] && tracks[e.seat].est_cd_end[FROSTBOLT] <= obs.tick + 12 &&
                norm(tracks[e.seat].pred_pos - self.pos) < 16.0) {
                enemy_has_frost_ready = true; break;
            }
        }

        bool want_rune = false;
        bool rune_blink_only = false;
        Vec rune_pos{};
        double my_rune_d = INF, min_enemy_rune_d = INF;
        if (!obs.runes.empty()) {
            rune_pos = obs.runes[0].pos;
            my_rune_d = norm(rune_pos - self.pos);
            for (const auto& p : obs.players) {
                if (!p.alive || p.team == self.team) continue;
                min_enemy_rune_d = std::min(min_enemy_rune_d, norm(rune_pos - tracks[p.seat].pred_pos));
            }
            if (signed_safe_margin(rune_pos, obs.radius, obs.tick + 10) > 0.2) {
                if (walk_reachable(self.pos, rune_pos, obs.radius, obs.tick)) {
                    if (my_rune_d < min_enemy_rune_d + 4.5) want_rune = true;
                } else if (my_rune_d <= SKILLS[WIND_STEP].range + 1.2) {
                    rune_blink_only = true;
                }
            }
        }

        // ---------- 1. Choose Optimal Move Direction ----------
        Vec move_cands[22];
        int nc = 0;
        move_cands[nc++] = {0, 0};
        for (int i = 0; i < 16; ++i) {
            double ang = 2.0 * PI * i / 16.0;
            move_cands[nc++] = {std::cos(ang), std::sin(ang)};
        }
        if (norm(ns - self.pos) > EPS) move_cands[nc++] = unit(ns - self.pos);
        if (anchor_reach && norm(anchor - self.pos) > EPS) move_cands[nc++] = unit(anchor - self.pos);
        if (want_rune && norm(rune_pos - self.pos) > EPS) move_cands[nc++] = unit(rune_pos - self.pos);
        if (obs.bridge_active && obs.tick + 55 < info.map.bridge_until && info.map.bridge_length > EPS) {
            Vec dest = want_rune ? rune_pos : anchor;
            if ((self.pos.x * dest.x) < -2.0 && norm(self.pos) > EPS) move_cands[nc++] = unit(self.pos * -1.0);
        }

        Vec best_move{};
        double best_move_sc = -1e18;
        for (int i = 0; i < nc; ++i) {
            Vec slid = norm2(move_cands[i]) > EPS ? slide_move(self.pos, move_cands[i], RUN_V) : Vec{};
            double sc = evaluate_move(slid, obs, projs, primary, anchor, anchor_reach, ns, want_rune, rune_pos, enemy_has_frost_ready);
            if (sc > best_move_sc) { best_move_sc = sc; best_move = slid; }
        }

        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {best_move, -1, self.pos, 0};
        }

        auto ready = [&](int s) { return self.cd_end[s] <= obs.tick; };

        bool in_enemy_grav = false;
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == self.team) continue;
            if (f.end_at > obs.tick && norm(self.pos - f.pos) <= f.radius + BODY_R) {
                in_enemy_grav = true; break;
            }
        }
        Vec actual_v = self_vel_for(self, best_move, obs.tick);

        // ---------- 2. WIND_STEP (Survival + Lethal-HP Dodge + Island-Hop + Clutch Rune Snatch!) ----------
        if (ready(WIND_STEP) && !in_enemy_grav) {
            const double range = SKILLS[WIND_STEP].range;
            if ((want_rune || rune_blink_only) && my_rune_d > 1.7 && my_rune_d <= range + 1.25 &&
                (rune_blink_only || min_enemy_rune_d < my_rune_d + 2.5)) {
                Vec land = physics::blink_landing(info.map, self.pos, rune_pos, range);
                if (norm(land - rune_pos) <= BODY_R + 0.88 && info.map.safe(land, obs.radius, obs.tick + 1)) {
                    double post_lava = sim_lava_damage(land, self.knockback * 0.4, obs.radius, obs.tick + 1, self.slow_end > obs.tick + 1, 18);
                    if (post_lava < 6.0) return {best_move, WIND_STEP, rune_pos, 0};
                }
            }

            double fut_here = signed_safe_margin(self.pos, ring_after(obs.radius, obs.tick, 50), obs.tick + 50);
            if (!anchor_reach && fut_here < 0.8 && signed_safe_margin(anchor, ring_after(obs.radius, obs.tick, 50), obs.tick + 50) > 2.0) {
                Vec dir_a = unit(anchor - self.pos);
                Vec land = physics::blink_landing(info.map, self.pos, self.pos + dir_a * range, range);
                if (info.map.safe(land, obs.radius, obs.tick + 1) && walk_reachable(land, anchor, obs.radius, obs.tick + 1)) {
                    return {best_move, WIND_STEP, self.pos + dir_a * range, 0};
                }
            }

            bool meteor_imminent = false;
            Vec meteor_pos{};
            for (const auto& w : obs.warnings) {
                if (w.skill == METEOR && w.owner != self.seat && w.fire_tick - obs.tick <= 4) {
                    Vec my_at = self.pos + actual_v * ((w.fire_tick - obs.tick) * DT);
                    if (norm(my_at - w.pos) <= w.radius + BODY_R + 0.15) { meteor_imminent = true; meteor_pos = w.pos; }
                }
            }
            bool lethal_shot = false;
            Vec lethal_vel{};
            for (const auto& pr : projs) {
                double spd = norm(pr.vel);
                if (spd <= EPS) continue;
                double max_t = std::min({0.20, pr.remaining / spd, pr.wall_time});
                double th = physics::contact(pr.pos - self.pos, pr.vel - actual_v, pr.radius + BODY_R + 0.06, max_t);
                if (th < 0.18 && (pr.exact_hit_cost >= 44.0 || pr.damage >= self.hp - 1.5)) {
                    lethal_shot = true; lethal_vel = pr.vel; break;
                }
            }

            if (cur_lava_risk >= 16.0 || meteor_imminent || lethal_shot) {
                Vec best_blink{};
                double best_gain = 0.0;
                Vec dests[20];
                int nd = 0;
                dests[nd++] = anchor;
                dests[nd++] = ns;
                if (norm(ns - self.pos) > EPS) dests[nd++] = self.pos + unit(ns - self.pos) * range;
                if (norm(anchor - self.pos) > EPS) dests[nd++] = self.pos + unit(anchor - self.pos) * range;
                for (int i = 0; i < 16; ++i) {
                    double ang = 2.0 * PI * i / 16.0;
                    dests[nd++] = self.pos + Vec{std::cos(ang), std::sin(ang)} * range;
                }
                for (int i = 0; i < nd; ++i) {
                    Vec land = physics::blink_landing(info.map, self.pos, dests[i], range);
                    bool land_safe = info.map.safe(land, obs.radius, obs.tick + 1);
                    if (my_margin >= 0.0 && !land_safe) continue;
                    double post_lava = sim_lava_damage(land, self.knockback * 0.4, obs.radius, obs.tick + 1, self.slow_end > obs.tick + 1, 22);
                    double gain = (cur_lava_risk - post_lava);
                    if (meteor_imminent && land_safe && norm(land - meteor_pos) > SKILLS[METEOR].radius + BODY_R + 0.4) gain += 55.0;
                    if (lethal_shot && land_safe) {
                        double perp = std::abs(dot(land - self.pos, unit(Vec{-lethal_vel.y, lethal_vel.x})));
                        if (perp > 1.4) gain += 52.0;
                    }
                    for (const auto& f : obs.fields)
                        if (obs.players[f.owner].team != self.team && norm(land - f.pos) <= f.radius + BODY_R) gain -= 60.0;
                    gain += std::min(signed_safe_margin(land, obs.radius, obs.tick + 1), 4.5) * 2.4;
                    if (gain > best_gain) { best_gain = gain; best_blink = dests[i]; }
                }
                if (best_gain >= 14.0) return {best_move, WIND_STEP, best_blink, 0};
            }
        }

        // ---------- 3. LAVA RECOVERY GATE ----------
        if (my_margin < 0.05 || cur_lava_risk >= 7.5) {
            return {best_move, -1, self.pos, 0};
        }

        auto direct_hit_within = [&](double horizon_s, double min_cost) {
            Vec slow_v = best_move * (RUN_V * 0.5) + self.knockback;
            for (const auto& pr : projs) {
                if (pr.exact_hit_cost < min_cost) continue;
                double spd = norm(pr.vel);
                if (spd <= EPS) continue;
                double max_t = std::min({horizon_s, pr.remaining / spd, pr.wall_time});
                if (physics::contact(pr.pos - self.pos, pr.vel - slow_v, pr.radius + BODY_R + 0.14, max_t) < horizon_s)
                    return true;
            }
            for (const auto& w : obs.warnings) {
                if (w.skill == METEOR && (w.fire_tick - obs.tick) * DT <= horizon_s + 0.08 &&
                    norm(self.pos - w.pos) <= w.radius + BODY_R + 0.2) return true;
            }
            return false;
        };

        bool pointblank_interrupt_risk = false;
        for (const auto& e : obs.players) {
            if (!e.alive || e.team == self.team) continue;
            double ed = norm(tracks[e.seat].pred_pos - self.pos);
            if (ed < 4.7 && has_los(self.pos, tracks[e.seat].pred_pos, 0.30)) {
                pointblank_interrupt_risk = true; break;
            }
        }

        bool frost_cliff = (self.slow_end > obs.tick) && (my_margin < 2.2);
        bool crit_hp_threat = (self.hp <= 26.0) && direct_hit_within(0.38, 12.0);
        bool can_grav  = !direct_hit_within(0.32, 24.0) && !frost_cliff && !pointblank_interrupt_risk && !crit_hp_threat && my_margin >= 0.7;
        bool can_lance = !direct_hit_within(0.24, 28.0) && !frost_cliff && !crit_hp_threat && my_margin >= 0.4;

        // ---------- 4. Offensive & Clash-Defense Skill Selection ----------
        int best_skill = -1;
        Vec best_target = self.pos;
        double best_ev = 13.0;

        Vec my_fb_launch = sim_self_cast_pos(self, best_move, SKILLS[FIREBALL].windup, obs.radius, obs.tick);
        Vec my_al_launch = sim_self_cast_pos(self, best_move, SKILLS[ARCANE_LANCE].windup, obs.radius, obs.tick);

        // 4A. PROJECTILE CLASH DEFENSE (Fireball vs Frost/Lance/Hook/Fireball; Arcane Lance vs un-dodgeable Magma!)
        if (ready(FIREBALL) && my_margin >= 1.0) {
            for (const auto& pr : projs) {
                if (pr.skill == SWAP || pr.skill == MAGMA_ORB) continue;
                double d_me = norm(pr.pos - self.pos);
                bool is_lance = (pr.skill == ARCANE_LANCE && !pr.reflected);
                bool is_frost = (pr.skill == FROSTBOLT && !pr.reflected);
                bool is_danger = (pr.exact_hit_cost >= 48.0 && pr.power <= 2);
                if (!is_lance && !is_frost && !is_danger) continue;
                double min_d = is_lance ? 2.2 : 4.6;
                if (d_me < min_d || d_me > 11.5) continue;
                double th = physics::contact(pr.pos - self.pos, pr.vel - actual_v, pr.radius + BODY_R + 0.35, is_lance ? 0.85 : 0.44);
                if (th < (is_lance ? 0.80 : 0.42) && th > 0.16) {
                    Vec p_at = pr.pos + pr.vel * (3 * DT);
                    if (has_los(my_fb_launch, p_at, SKILLS[FIREBALL].radius)) {
                        double ev = is_lance ? 64.0 : (is_frost ? 54.0 : 50.0);
                        if (ev > best_ev) { best_ev = ev; best_skill = FIREBALL; best_target = self.pos + (p_at - my_fb_launch); }
                    }
                }
            }
        }
        // Neuter incoming un-dodgeable MAGMA_ORB (44 KB -> 11 KB!) with Power-3 ARCANE_LANCE when WindStep is on CD!
        if (ready(ARCANE_LANCE) && !ready(WIND_STEP) && my_margin >= 1.0) {
            for (const auto& pr : projs) {
                if (pr.skill != MAGMA_ORB || pr.power < 3) continue;
                double d_me = norm(pr.pos - self.pos);
                if (d_me < 5.5 || d_me > 13.0) continue;
                double th = physics::contact(pr.pos - self.pos, pr.vel - actual_v, pr.radius + BODY_R + 0.25, 0.55);
                if (th < 0.50 && th > 0.27 && pr.exact_hit_cost >= 42.0) {
                    Vec p_at = pr.pos + pr.vel * (5 * DT);
                    if (has_los(my_al_launch, p_at, SKILLS[ARCANE_LANCE].radius)) {
                        double ev = 66.0;
                        if (ev > best_ev) { best_ev = ev; best_skill = ARCANE_LANCE; best_target = self.pos + (p_at - my_al_launch); }
                    }
                }
            }
        }

        // 4B. Rune-Deny Gravity & FFA Multi-Enemy Cluster Gravity
        if (ready(GRAVITY) && can_grav) {
            if (!obs.runes.empty() && my_rune_d > min_enemy_rune_d + 1.0 && min_enemy_rune_d < 4.5 &&
                norm(rune_pos - self.pos) <= SKILLS[GRAVITY].range - 0.2) {
                double ev = 68.0;
                if (ev > best_ev) { best_ev = ev; best_skill = GRAVITY; best_target = rune_pos; }
            }
            for (const auto& a : obs.players) {
                if (!a.alive || a.team == self.team) continue;
                for (const auto& b : obs.players) {
                    if (!b.alive || b.team == self.team || b.seat <= a.seat) continue;
                    Vec pa = predict_enemy_at(a.seat, 7 * DT, obs);
                    Vec pb = predict_enemy_at(b.seat, 7 * DT, obs);
                    if (norm(pa - pb) <= 5.8) {
                        Vec mid = (pa + pb) * 0.5;
                        if (norm(mid - self.pos) <= SKILLS[GRAVITY].range - 0.2) {
                            double ev = 86.0;
                            if (ev > best_ev) { best_ev = ev; best_skill = GRAVITY; best_target = mid; }
                        }
                    }
                }
            }
        }

        // 4C. Per-Enemy Evaluation
        for (const auto& ep_view : obs.players) {
            if (!ep_view.alive || ep_view.team == self.team) continue;
            int es = ep_view.seat;
            const auto& tr = tracks[es];
            double dist_now = norm(tr.pred_pos - self.pos);
            bool enemy_shield_up = tr.pred_shielding;
            int sh_rem = std::max(0, ep_view.shield_end - obs.tick);
            bool enemy_shield_ready = player_has[es][SHIELD] && tr.est_cd_end[SHIELD] <= obs.tick + 8;
            bool enemy_sw_ready = player_has[es][SHOCKWAVE] && tr.est_cd_end[SHOCKWAVE] <= obs.tick + 10;
            double enemy_vuln = 1.0 + (tr.pred_frost_slowed ? 0.50 : 0.0)
                                    + (tr.pred_in_own_gravity ? 1.25 : (tr.pred_in_gravity ? 0.70 : 0.0));
            if (tr.cast_streak > 0) enemy_vuln += 0.30;
            if (norm2(tr.pred_kb) > RUN_V * RUN_V) enemy_vuln += 0.40;
            if (es == primary) enemy_vuln *= 1.15;

            // --- GRAVITY ("The Lava Blender" + "The Lava Executioner"!) ---
            if (ready(GRAVITY) && can_grav && !tr.pred_in_own_gravity) {
                Vec aim = predict_enemy_at(es, SKILLS[GRAVITY].windup * DT, obs);
                double d = norm(aim - self.pos);
                if (d <= SKILLS[GRAVITY].range - 0.2) {
                    double em = signed_safe_margin(aim, obs.radius, obs.tick + 7);
                    Vec grav_pt = aim;
                    if (em < 4.5) {
                        Vec out = lava_outward_dir(aim, obs.radius, obs.tick + 7);
                        double shift = (em < 0.0) ? 2.25 : ((em < 2.6) ? 2.10 : 1.30);
                        grav_pt = aim + out * shift;
                    }
                    if (norm(grav_pt - self.pos) > SKILLS[GRAVITY].range)
                        grav_pt = self.pos + unit(grav_pt - self.pos) * (SKILLS[GRAVITY].range - 0.1);
                    if (norm(grav_pt - aim) <= SKILLS[GRAVITY].radius - 0.65) {
                        double ev = 42.0 * enemy_vuln;
                        if (em < -0.3) ev += 85.0;
                        else if (em < 2.8) ev += 38.0;
                        if (player_has[es][TELEPORT] || player_has[es][WIND_STEP] || player_has[es][RUSH]) ev += 16.0;
                        if (self.cd_end[ARCANE_LANCE] <= obs.tick + 16) ev += 24.0;
                        if (self.cd_end[FIREBALL] <= obs.tick + 16) ev += 14.0;
                        if (!has_los(self.pos, aim, 0.35)) ev += 18.0;
                        if (enemy_shield_up || enemy_shield_ready) ev += 14.0;
                        if (ev > best_ev) { best_ev = ev; best_skill = GRAVITY; best_target = grav_pt; }
                    }
                }
            }

            // --- ARCANE_LANCE (Exact Arrival-Time Shield & Shockwave Counterplay!) ---
            if (ready(ARCANE_LANCE) && can_lance && sh_rem <= 4) {
                int lance_eta = 5 + int(std::ceil((dist_now / SKILLS[ARCANE_LANCE].speed) / DT));
                bool shield_at_arrival = player_has[es][SHIELD] && (obs.tick + lance_eta >= tr.est_cd_end[SHIELD] - 2);
                bool sw_at_arrival = player_has[es][SHOCKWAVE] && (obs.tick + lance_eta >= tr.est_cd_end[SHOCKWAVE] - 2);
                // Strictly hold Lance if enemy Shield will be ready upon arrival, unless they are trapped & Fireball/Gravity both on long CD
                bool strict_sh_hold = shield_at_arrival && !enemy_shield_up &&
                                      (dist_now > 3.5) && (obs.tick - tr.est_cd_end[SHIELD] < 130);
                bool sw_hold = sw_at_arrival && dist_now > 4.2 &&
                               (self.cd_end[FIREBALL] <= obs.tick + 12 || self.cd_end[GRAVITY] <= obs.tick + 12);
                double max_d = (tr.pred_in_gravity || tr.pred_frost_slowed || ep_view.hp <= 35.0) ? 11.4 : 10.2;
                if (!strict_sh_hold && !sw_hold && dist_now <= max_d) {
                    Vec aim_pt = predict_enemy_at(es, 5 * DT, obs);
                    Vec init_dir = unit(aim_pt - my_al_launch);
                    auto sim = simulate_arcane_lance(my_al_launch, init_dir, obs);
                    if (!sim.hits && !info.map.walls.empty() && dist_now <= 9.5) {
                        for (double ang : {0.55, -0.55}) {
                            Vec curved = rotate(init_dir, ang);
                            auto s2 = simulate_arcane_lance(my_al_launch, curved, obs);
                            if (s2.hits) { sim = s2; init_dir = curved; break; }
                        }
                    }
                    if (sim.hits) {
                        int hs = sim.hit_seat;
                        const auto& htr = tracks[hs];
                        double lava_v = knockback_lava_value(hs, sim.hit_dir, SKILLS[ARCANE_LANCE].knockback, obs);
                        double ev = (38.0 + lava_v * 1.25) * enemy_vuln;
                        if (dist_now < 5.8) ev += 18.0;
                        // HUGE punish window when enemy Shield is genuinely on CD until after Lance hits!
                        if (player_has[hs][SHIELD] && !shield_at_arrival) ev += 26.0;
                        if (htr.pred_in_own_gravity) {
                            ev += 54.0;
                            if (htr.own_grav_rem >= 6 && htr.own_grav_rem <= 15) ev += 22.0;
                        }
                        if (obs.players[hs].hp <= 22.0) ev += 38.0;
                        if ((shield_at_arrival || sw_at_arrival) && !enemy_shield_up && dist_now > 4.2) ev *= 0.55;
                        if (ev > best_ev) {
                            best_ev = ev;
                            best_skill = ARCANE_LANCE;
                            best_target = self.pos + init_dir * 6.0;
                        }
                    }
                }
            }

            // --- FIREBALL ---
            if (ready(FIREBALL) && sh_rem <= 2 && !crit_hp_threat) {
                Vec pred_hit{};
                Vec fb_target = lead_fireball_target(es, my_fb_launch, obs, pred_hit);
                double d = norm(pred_hit - my_fb_launch);
                bool direct_los = has_los(my_fb_launch, pred_hit, SKILLS[FIREBALL].radius);
                double em = signed_safe_margin(pred_hit, obs.radius, obs.tick + 3);
                double flight_ticks = 3.0 + (d / SKILLS[FIREBALL].speed) / DT;
                double rem_at_hit = tr.own_grav_rem - flight_ticks;
                bool core_lock = tr.pred_in_own_gravity && em >= 4.0 && rem_at_hit >= 1.5 && rem_at_hit <= 6.5;

                bool worth_shot = (d <= 11.8) || tr.pred_frost_slowed || tr.pred_in_gravity ||
                                  (em < 2.8) || enemy_shield_ready || enemy_sw_ready ||
                                  (tr.cast_streak > 0) || (norm2(tr.pred_kb) > 12.0);

                if (direct_los && worth_shot && d <= SKILLS[FIREBALL].range - 0.3) {
                    Vec shot_dir = unit(pred_hit - my_fb_launch);
                    double lava_v = knockback_lava_value(es, shot_dir, SKILLS[FIREBALL].knockback, obs);
                    double acc = clamp01(1.25 - d / 19.5);
                    double ev = (24.0 + lava_v * 1.40) * acc * enemy_vuln;
                    if ((enemy_shield_ready || enemy_sw_ready) && ready(ARCANE_LANCE) && d <= 11.0) ev += 26.0;
                    if (tr.pred_in_own_gravity) ev += 30.0;
                    if (core_lock && dot(shot_dir, unit(tr.own_grav_center - pred_hit)) > 0.30) ev += 42.0;
                    if (ep_view.hp <= 13.0) ev += 32.0;
                    if (ev > best_ev) { best_ev = ev; best_skill = FIREBALL; best_target = fb_target; }
                } else if (!direct_los && d <= SKILLS[FIREBALL].range - 1.5 && !info.map.walls.empty()) {
                    Vec bounce_pt{};
                    if (find_fireball_bounce(my_fb_launch, pred_hit, bounce_pt)) {
                        double ev = 28.0 * enemy_vuln;
                        if (tr.pred_in_own_gravity) ev += 28.0;
                        if (ev > best_ev) {
                            best_ev = ev;
                            best_skill = FIREBALL;
                            best_target = self.pos + (bounce_pt - my_fb_launch);
                        }
                    }
                }
            }
        }

        auto sanitize = [&](Vec mv, int sk, Vec tgt) -> Action {
            if (!finite(mv)) mv = {};
            else mv = limit(mv, 1.0);
            if (!finite(tgt) || std::abs(tgt.x) > 1e5 || std::abs(tgt.y) > 1e5) {
                tgt = self.pos + Vec{1.0, 0.0};
                if (sk == GRAVITY || sk == WIND_STEP) sk = -1;
            }
            return {mv, sk, tgt, 0};
        };

        if (best_skill >= 0) return sanitize(best_move, best_skill, best_target);
        return sanitize(best_move, -1, self.pos);
    }
};

} // namespace

WARLOCK_MAIN(Bot)
