#include "warlock.hpp"
#include <array>
#include <cmath>
#include <algorithm>
#include <limits>
#include <unordered_map>
#include <vector>

#ifndef BUILD_S1
#define BUILD_S1 GRAVITY
#endif
#ifndef BUILD_S2
#define BUILD_S2 LIGHTNING
#endif
#ifndef BUILD_S3
#define BUILD_S3 RUSH
#endif

using namespace warlock;

namespace {

inline double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

inline double point_seg_dist2(Vec p, Vec a, Vec b) {
    Vec ab = b - a;
    double l2 = norm2(ab);
    if (l2 <= EPS) return norm2(p - a);
    double t = std::clamp(dot(p - a, ab) / l2, 0.0, 1.0);
    Vec proj = a + ab * t;
    return norm2(p - proj);
}

struct ExtProj {
    int id = 0, owner = 0, skill = 0, power = 0;
    Vec pos, vel;
    double radius = 0, remaining = 0, damage = 0, knockback = 0;
    bool reflected = false;
    bool live = true;
    double wall_time = INF;
    bool will_frost_burst = false;
    Vec frost_burst_pos{};
    double frost_burst_time = INF;
};

struct OwnShotTrack {
    int id = 0, skill = 0;
    Vec pos, vel;
    double remaining = 0;
};

struct EnemyTrack {
    bool initialized = false;
    Vec last_obs_pos{};
    Vec last_obs_vel{};
    int last_sample_tick = -1;
    Vec smooth_vol{};
    int prev_shield_end = 0;
    int prev_rush_end = 0;
    int cast_streak = 0;
    int cast_start_obs_tick = -100;
    int last_cast_tick = -100;
    double est_silence_end = -1;
    double est_frost_end = -1;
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
    Build chosen;
    std::array<bool, SKILL_COUNT> has_skill{};
    std::array<std::array<bool, SKILL_COUNT>, MAX_PLAYERS> player_has{};
    std::array<EnemyTrack, MAX_PLAYERS> tracks{};
    std::unordered_map<int, int> seen_proj_tick;
    std::unordered_map<int, int> seen_field_tick;
    std::vector<OwnShotTrack> prev_own_shots;
    std::vector<RuneView> prev_runes;
    double last_damage_tick_est = 0;
    double prev_total_hp = 0;
    double est_shrink_ticks = 0;
    double prev_radius = 0;

    Build choose_build(const GameInfo&) {
        Build b;
        int raw[3] = {BUILD_S1, BUILD_S2, BUILD_S3};
        for (int s : raw) {
            if (s > FIREBALL && s < SKILL_COUNT) b.push_back(s);
        }
        return b;
    }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
        has_skill.fill(false);
        for (int s : chosen) if (s >= 0 && s < SKILL_COUNT) has_skill[s] = true;
        for (int i = 0; i < gi.count; ++i) {
            player_has[i].fill(false);
            for (int s : gi.builds[i]) if (s >= 0 && s < SKILL_COUNT) player_has[i][s] = true;
        }
        prev_radius = gi.initial_ring;
        prev_total_hp = gi.count * MAX_HP;
    }

    // ---------- Map Geometry Helpers ----------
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
            best_land = std::max(best_land, isl.radius - norm(p - isl.pos));
        }
        if (tick < info.map.bridge_until && info.map.bridge_length > EPS && info.map.bridge_width > EPS) {
            double dx = std::abs(p.x) - info.map.bridge_length;
            double dy = std::abs(p.y) - info.map.bridge_width;
            double bm = (dx > 0 || dy > 0) ? -std::hypot(std::max(0.0, dx), std::max(0.0, dy))
                                           : std::min(-dx, -dy);
            best_land = std::max(best_land, bm);
        }
        return std::min(rm, best_land);
    }

    bool is_ice(Vec p, double ring, int tick) const {
        return info.map.friction(p, ring, info.initial_ring, tick) > 0.90;
    }

    Vec find_open_near(Vec p, double ring, int tick) const {
        if (info.map.open(p) && info.map.safe(p, ring, tick)) return p;
        Vec best = p;
        double best_sc = -1e9;
        for (int r = 1; r <= 12; ++r) {
            double rad = r * 0.6;
            for (int a = 0; a < 16; ++a) {
                Vec c = p + rotate({rad, 0}, 2 * PI * a / 16.0);
                if (!info.map.open(c)) continue;
                double m = signed_safe_margin(c, ring, tick);
                double sc = (m >= 0 ? 100.0 : m * 20.0) - norm(c - p);
                if (sc > best_sc) { best_sc = sc; best = c; }
            }
            if (best_sc > 50.0) break;
        }
        return best;
    }

    Vec nearest_safe_point(Vec p, double ring, int tick, double pad = 0.35) const {
        if (ring <= 0.1) return {0, 0};
        if (info.map.islands.empty()) {
            double r = std::max(0.0, ring - pad);
            Vec q = norm(p) <= r ? p : unit(p) * r;
            if (info.map.open(q)) return q;
            return find_open_near(q, ring, tick);
        }
        Vec best = {0, 0};
        double best_score = -1e9;
        auto consider = [&](Vec cand) {
            double m = signed_safe_margin(cand, ring, tick);
            if (m < -0.05 || !info.map.open(cand)) return;
            double sc = -norm(cand - p) + std::min(m, 1.5) * 0.35;
            if (sc > best_score) { best_score = sc; best = cand; }
        };
        for (const auto& isl : info.map.islands) {
            Vec d = p - isl.pos;
            double dist = norm(d);
            double target_r = std::max(0.0, isl.radius - pad);
            Vec cand = dist > target_r ? isl.pos + unit(d) * target_r : p;
            if (norm(cand) > std::max(0.0, ring - pad)) cand = unit(cand) * std::max(0.0, ring - pad);
            consider(cand);
            Vec ic = isl.pos;
            if (norm(ic) > std::max(0.0, ring - pad)) ic = unit(ic) * std::max(0.0, ring - pad);
            consider(ic);
            if (norm(isl.pos) > EPS) {
                Vec inner = isl.pos - unit(isl.pos) * std::max(0.0, isl.radius - pad);
                if (norm(inner) > std::max(0.0, ring - pad)) inner = unit(inner) * std::max(0.0, ring - pad);
                consider(inner);
                consider((isl.pos + inner) * 0.5);
            }
        }
        if (tick + 30 < info.map.bridge_until && info.map.bridge_length > EPS) {
            Vec cand{
                std::clamp(p.x, -info.map.bridge_length + 0.2, info.map.bridge_length - 0.2),
                std::clamp(p.y, -std::max(0.0, info.map.bridge_width - 0.2), std::max(0.0, info.map.bridge_width - 0.2))
            };
            consider(cand);
        }
        if (best_score > -1e8) return best;
        return find_open_near({0, 0}, ring, tick);
    }

    // Approximate outward normal pointing toward nearest lava edge (for Gravity lava-edge placement & edge-pinch aiming!)
    Vec lava_outward_dir(Vec p, double ring, int tick) const {
        double m0 = signed_safe_margin(p, ring, tick);
        Vec grad{};
        const double h = 0.35;
        for (int a = 0; a < 8; ++a) {
            double ang = 2.0 * PI * a / 8.0;
            Vec d{std::cos(ang), std::sin(ang)};
            double dm = signed_safe_margin(p + d * h, ring, tick) - m0;
            grad += d * (-dm); // points toward LOWER margin (lava!)
        }
        return norm2(grad) > EPS ? unit(grad) : unit(p);
    }

    Vec safest_anchor(Vec from, double ring, int tick) const {
        int ftick = tick + 60;
        double fring = ring_after(ring, tick, 60);
        if (info.map.islands.empty()) {
            return find_open_near({0, 0}, fring, ftick);
        }
        Vec best = from;
        double best_sc = -1e9;
        for (const auto& isl : info.map.islands) {
            std::vector<Vec> pts{isl.pos};
            if (norm(isl.pos) > EPS) {
                Vec u = unit(isl.pos);
                pts.push_back(isl.pos - u * (isl.radius * 0.45));
                pts.push_back(isl.pos - u * (isl.radius * 0.72));
            }
            for (int a = 0; a < 6; ++a)
                pts.push_back(isl.pos + rotate({isl.radius * 0.35, 0}, 2 * PI * a / 6.0));
            for (Vec c : pts) {
                if (!info.map.open(c)) continue;
                double m_now = signed_safe_margin(c, ring, tick);
                double m_fut = signed_safe_margin(c, fring, ftick);
                double sc = m_fut * 3.0 + m_now * 1.5 - norm(c - from) * 0.12;
                if (is_ice(c, ring, tick)) sc -= 0.8;
                if (sc > best_sc) { best_sc = sc; best = c; }
            }
        }
        return best;
    }

    double ray_wall_dist(Vec p, Vec dir, double rad, double max_d) const {
        double best = max_d;
        for (const auto& h : physics::walls(info.map, p, dir, rad, max_d)) {
            if (h.time < best) best = h.time;
        }
        return best;
    }

    bool has_los(Vec a, Vec b, double rad) const {
        Vec d = b - a;
        double dist = norm(d);
        if (dist <= EPS) return true;
        return ray_wall_dist(a, d / dist, rad, dist) >= dist - 0.05;
    }

    Vec slide_move(Vec pos, Vec desired_dir, double speed) const {
        if (norm2(desired_dir) <= EPS) return {};
        Vec v = unit(desired_dir) * speed;
        auto hits = physics::walls(info.map, pos, v, BODY_R, DT * 2.5);
        if (hits.empty()) return unit(desired_dir);
        double min_t = INF;
        Vec norm_hit{};
        for (const auto& h : hits) {
            if (h.time < min_t) { min_t = h.time; norm_hit = h.normal; }
        }
        Vec slid = physics::along_wall(v, norm_hit);
        if (norm2(slid) > EPS) return unit(slid);
        Vec t1{-norm_hit.y, norm_hit.x};
        return dot(t1, desired_dir) >= 0 ? t1 : t1 * -1.0;
    }

    // Exact current-tick self velocity for a given move input
    Vec self_vel_for(const PlayerView& self, Vec move_in, int tick) const {
        if (self.rush_end > tick) return self.velocity;
        double frac = (self.cast >= 0 && self.cast != FIRE_BARRAGE) ? 0.5 : 1.0;
        if (norm2(self.knockback) > RUN_V * RUN_V) frac = std::min(frac, 0.30);
        if (self.slow_end > tick) frac *= 0.30;
        return move_in * (RUN_V * frac) + self.knockback;
    }

    // ---------- Knockback + Lava Survival Simulator ----------
    double sim_lava_damage(Vec pos, Vec kb, double ring, int tick, bool frost_slowed, int steps = 28) const {
        double dmg = 0.0;
        double cur_ring = ring;
        for (int t = 0; t < steps; ++t) {
            int tk = tick + t;
            if (t % 4 == 0) cur_ring = ring_after(ring, tick, t);
            bool safe = info.map.safe(pos, cur_ring, tk);
            Vec inp{};
            if (!safe) {
                Vec target = nearest_safe_point(pos, cur_ring, tk, 0.25);
                inp = unit(target - pos);
            } else if (signed_safe_margin(pos, cur_ring, tk) < 2.5) {
                Vec anchor = nearest_safe_point(pos, cur_ring, tk, 2.2);
                if (norm(anchor - pos) > 0.1) inp = unit(anchor - pos);
                else if (norm2(kb) > 1.0) inp = unit(kb) * -1.0;
            } else if (norm2(kb) > 1.0) {
                inp = unit(kb) * -1.0;
            }
            double frac = 1.0;
            if (norm2(kb) > RUN_V * RUN_V) frac = 0.30;
            if (frost_slowed && t < 16) frac *= 0.30;
            Vec vel = inp * (RUN_V * frac) + kb;
            auto wh = physics::walls(info.map, pos, vel, BODY_R, DT);
            if (!wh.empty()) {
                double mt = INF; Vec wn{};
                for (const auto& h : wh) if (h.time < mt) { mt = h.time; wn = h.normal; }
                pos += vel * mt;
                vel = physics::along_wall(vel, wn);
                kb = physics::along_wall(kb, wn);
                pos += vel * (DT - mt);
            } else {
                pos += vel * DT;
            }
            double fric = info.map.friction(pos, cur_ring, info.initial_ring, tk);
            kb = kb * fric;
            if (norm2(kb) < 0.0025) kb = {};
            if (!info.map.safe(pos, cur_ring, tk)) dmg += 1.2;
        }
        return dmg;
    }

    // ---------- Enemy & Projectile Tracking / Extrapolation ----------
    void update_tracking(const Observation& obs) {
        const auto& self = obs.self();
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

        // 0-delay detection of our own projectiles hitting enemies (especially HOOK silence & FROSTBOLT slow!)
        for (const auto& old_s : prev_own_shots) {
            bool still = false;
            for (const auto& pr : obs.projectiles) if (pr.id == old_s.id && pr.owner == self.seat) { still = true; break; }
            if (!still) {
                Vec est_hit = old_s.pos + old_s.vel * (DT * 0.6);
                bool hit_wall = (old_s.skill != MAGMA_ORB && ray_wall_dist(old_s.pos, unit(old_s.vel), SKILLS[old_s.skill].radius, norm(old_s.vel) * DT * 1.2) < norm(old_s.vel) * DT * 1.1);
                bool expired = (old_s.remaining <= norm(old_s.vel) * DT * 1.2);
                if (!hit_wall && !expired) {
                    int best_e = -1; double best_d = 2.4;
                    for (const auto& p : obs.players) {
                        if (!p.alive || p.team == self.team) continue;
                        double d = norm(tracks[p.seat].pred_pos - est_hit);
                        if (d < best_d) { best_d = d; best_e = p.seat; }
                    }
                    if (best_e >= 0) {
                        if (old_s.skill == HOOK) {
                            tracks[best_e].est_silence_end = obs.tick + 15.0;
                            tracks[best_e].pred_kb += unit(self.pos - tracks[best_e].pred_pos) * SKILLS[HOOK].knockback;
                        } else if (old_s.skill == FROSTBOLT) {
                            tracks[best_e].est_frost_end = obs.tick + 26.0;
                        }
                    }
                }
            }
        }
        prev_own_shots.clear();
        for (const auto& pr : obs.projectiles) {
            if (pr.owner == self.seat && !pr.reflected) {
                prev_own_shots.push_back({pr.id, pr.skill, pr.pos, pr.velocity, pr.remaining});
            }
        }

        // Detect rune pickup -> halve remaining CDs of nearest enemy to vanished rune
        for (const auto& pr : prev_runes) {
            bool still = false;
            for (const auto& r : obs.runes) if (r.id == pr.id) { still = true; break; }
            if (!still && info.map.safe(pr.pos, obs.radius, obs.tick)) {
                int best_p = -1; double best_d = 3.5;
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

        // Track new enemy projectiles/fields/warnings -> infer cooldowns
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

        // Update each enemy track and forward-predict to obs.tick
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
                if (tr.cast_streak == 0) tr.cast_start_obs_tick = obs.tick;
                tr.cast_streak++;
                tr.last_cast_tick = obs.tick;
            } else {
                tr.cast_streak = 0;
            }

            Vec obs_vol = p.velocity - p.knockback;
            if (!tr.initialized) { tr.smooth_vol = obs_vol; tr.initialized = true; }
            else tr.smooth_vol = tr.smooth_vol * 0.40 + obs_vol * 0.60;
            tr.last_obs_pos = p.pos;
            tr.last_obs_vel = p.velocity;
            tr.last_sample_tick = p.sample_tick;

            // Check gravity fields affecting enemy
            Vec grav_center{};
            bool in_grav = false, in_own_grav = false;
            double own_g_rem = 0;
            Vec own_g_center{};
            for (const auto& f : obs.fields) {
                if (obs.players[f.owner].team == p.team) continue;
                if (f.end_at > obs.tick && norm(p.pos - f.pos) <= f.radius + BODY_R + 0.4) {
                    in_grav = true;
                    grav_center = f.pos;
                    if (f.owner == self.seat) {
                        in_own_grav = true;
                        own_g_center = f.pos;
                        own_g_rem = f.end_at - obs.tick;
                    }
                }
            }

            int lag = std::max(0, obs.tick - p.sample_tick);
            Vec pos = p.pos;
            Vec kb = p.knockback;
            Vec vol = obs_vol;
            for (int t = 0; t < lag; ++t) {
                int tk = p.sample_tick + t;
                Vec pull{};
                if (in_grav && norm(grav_center - pos) > 0.15) pull = unit(grav_center - pos) * 4.8;
                Vec v = vol + kb + pull;
                if (norm2(kb) < 1.0 && !in_grav && info.map.safe(pos, obs.radius, tk) &&
                    !info.map.safe(pos + v * DT, obs.radius, tk)) {
                    Vec safe_dir = unit(nearest_safe_point(pos, obs.radius, tk, 0.8) - pos);
                    vol = safe_dir * norm(vol);
                    v = vol + kb;
                }
                auto wh = physics::walls(info.map, pos, v, BODY_R, DT);
                if (!wh.empty()) {
                    double mt = INF; Vec wn{};
                    for (const auto& h : wh) if (h.time < mt) { mt = h.time; wn = h.normal; }
                    pos += v * mt;
                    v = physics::along_wall(v, wn);
                    kb = physics::along_wall(kb, wn);
                    pos += v * (DT - mt);
                } else {
                    pos += v * DT;
                }
                double fric = info.map.friction(pos, obs.radius, info.initial_ring, tk);
                kb = kb * fric;
                if (norm2(kb) < 0.0025) kb = {};
            }
            tr.pred_pos = pos;
            tr.pred_kb = kb;
            tr.pred_vol = tr.smooth_vol;
            tr.pred_vel = vol + kb;
            tr.pred_hp = p.hp;
            tr.pred_shielding = (p.shield_end > obs.tick);
            tr.pred_rushing = (p.rush_end > obs.tick);
            tr.pred_frost_slowed = (p.slow_end > obs.tick) || (obs.tick < tr.est_frost_end);
            tr.pred_in_gravity = in_grav;
            tr.pred_in_own_gravity = in_own_grav;
            tr.own_grav_center = own_g_center;
            tr.own_grav_rem = own_g_rem;
        }
    }

    // Predict enemy position `dt_sec` from NOW (obs.tick) with time-decayed voluntary trust!
    Vec predict_enemy_at(int seat, double dt_sec, const Observation& obs, double base_vol_trust = 0.82) const {
        const auto& tr = tracks[seat];
        const auto& p = obs.players[seat];
        Vec pos = tr.pred_pos;
        Vec kb = tr.pred_kb;
        // Exponential decay on voluntary velocity to avoid over-leading oscillating strafers!
        double decay = std::exp(-dt_sec * 1.45);
        Vec vol = tr.pred_vol * (base_vol_trust * decay);
        if (tr.pred_frost_slowed) vol = limit(vol, RUN_V * 0.30);
        else vol = limit(vol, RUN_V);

        bool deterministic_walk = false;
        if (!obs.runes.empty() && norm2(kb) < 4.0) {
            const auto& r = obs.runes[0];
            if (norm(r.pos - pos) < 8.5) {
                Vec to_r = unit(r.pos - pos);
                if (dot(unit(tr.pred_vol), to_r) > 0.35 || norm(r.pos - pos) < 4.2) {
                    double spd = tr.pred_frost_slowed ? RUN_V * 0.30 : RUN_V;
                    vol = to_r * spd;
                    deterministic_walk = true;
                }
            }
        }
        if (!info.map.safe(pos, obs.radius, obs.tick)) {
            Vec ns = nearest_safe_point(pos, obs.radius, obs.tick, 0.4);
            double spd = tr.pred_frost_slowed ? RUN_V * 0.30 : RUN_V;
            vol = unit(ns - pos) * spd;
            deterministic_walk = true;
        }

        Vec grav_center{};
        bool in_grav = false;
        double grav_end = 0;
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == p.team) continue;
            if (f.end_at > obs.tick && norm(pos - f.pos) <= f.radius + BODY_R) {
                in_grav = true; grav_center = f.pos; grav_end = f.end_at; break;
            }
        }

        int steps = std::max(0, int(std::round(dt_sec / DT)));
        for (int t = 0; t < steps; ++t) {
            int tk = obs.tick + t;
            Vec v_vol = vol;
            if (norm2(kb) > RUN_V * RUN_V) v_vol = limit(v_vol, RUN_V * 0.30);
            Vec pull{};
            if (in_grav && tk < grav_end && norm(grav_center - pos) > 0.18) {
                pull = unit(grav_center - pos) * 5.2;
            }
            Vec v = v_vol + kb + pull;
            if (!deterministic_walk && norm2(kb) < 2.0 && !in_grav && info.map.safe(pos, obs.radius, tk) &&
                !info.map.safe(pos + v * DT, obs.radius, tk)) {
                Vec ns = nearest_safe_point(pos, obs.radius, tk, 0.8);
                v_vol = unit(ns - pos) * norm(v_vol);
                v = v_vol + kb;
            }
            auto wh = physics::walls(info.map, pos, v, BODY_R, DT);
            if (!wh.empty()) {
                double mt = INF; Vec wn{};
                for (const auto& h : wh) if (h.time < mt) { mt = h.time; wn = h.normal; }
                pos += v * mt;
                v = physics::along_wall(v, wn);
                kb = physics::along_wall(kb, wn);
                pos += v * (DT - mt);
            } else {
                pos += v * DT;
            }
            double fric = info.map.friction(pos, obs.radius, info.initial_ring, tk);
            kb = kb * fric;
            if (norm2(kb) < 0.0025) kb = {};
        }
        return pos;
    }

    // Extrapolate all enemy projectiles from sample_tick to obs.tick
    std::vector<ExtProj> extrapolate_projectiles(const Observation& obs) const {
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
                    auto wh = physics::walls(info.map, e.pos, e.vel, e.radius, step_t);
                    if (!wh.empty()) {
                        double mt = INF; Vec wn{};
                        for (const auto& h : wh) if (h.time < mt) { mt = h.time; wn = h.normal; }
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
            double spd = norm(e.vel);
            if (spd > EPS && e.skill != MAGMA_ORB && e.skill != FIREBALL) {
                double wd = ray_wall_dist(e.pos, e.vel / spd, e.radius, e.remaining);
                e.wall_time = wd / spd;
            }
            if (e.skill == FROSTBOLT && !e.reflected && spd > EPS) {
                double t_exp = e.remaining / spd;
                double tb = std::min(t_exp, e.wall_time);
                if (tb <= 0.75) {
                    e.will_frost_burst = true;
                    e.frost_burst_time = tb;
                    e.frost_burst_pos = e.pos + e.vel * tb;
                }
            }
            out.push_back(e);
        }
        return out;
    }

    // ---------- Fireball Wall Bounce Solver ----------
    bool find_fireball_bounce(Vec from, Vec target, Vec& out_aim) const {
        if (info.map.walls.empty()) return false;
        double best_err = 0.55;
        bool found = false;
        for (const auto& w : info.map.walls) {
            if (norm(w.pos - from) > 12.0 || norm(w.pos - target) > 12.0) continue;
            Vec mid = (from + target) * 0.5;
            Vec base = unit(mid - w.pos);
            if (norm2(base) <= EPS) base = {1, 0};
            double base_ang = std::atan2(base.y, base.x);
            double r_eff = w.radius + SKILLS[FIREBALL].radius + 0.01;
            for (int k = -10; k <= 10; ++k) {
                double ang = base_ang + k * (PI / 20.0);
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

    // ---------- Threat Evaluation for a Candidate Move Direction ----------
    double evaluate_move(Vec dir_input, const Observation& obs, const std::vector<ExtProj>& projs,
                         int primary_enemy, Vec desired_anchor, bool want_rune, Vec rune_pos,
                         bool catch_boomerang, Vec boom_target) const {
        const auto& self = obs.self();
        bool casting = (self.cast >= 0 && self.cast != FIRE_BARRAGE);
        bool is_rush = (self.rush_end > obs.tick);

        Vec p = self.pos;
        Vec kb = self.knockback;
        Vec vel0 = self_vel_for(self, dir_input, obs.tick);
        double score = 0.0;

        Vec pos_hist[11];
        pos_hist[0] = p;
        for (int t = 1; t <= 10; ++t) {
            double f = (casting && t <= (self.cast_end - obs.tick)) ? 0.5 : 1.0;
            if (norm2(kb) > RUN_V * RUN_V) f = std::min(f, 0.30);
            if (self.slow_end > obs.tick + t) f *= 0.30;
            Vec v = (is_rush && t <= (self.rush_end - obs.tick)) ? self.velocity : (dir_input * (RUN_V * f) + kb);
            auto wh = physics::walls(info.map, p, v, BODY_R, DT);
            if (!wh.empty()) {
                double mt = INF; Vec wn{};
                for (const auto& h : wh) if (h.time < mt) { mt = h.time; wn = h.normal; }
                p += v * mt;
                v = physics::along_wall(v, wn);
                kb = physics::along_wall(kb, wn);
                p += v * (DT - mt);
            } else {
                p += v * DT;
            }
            double fric = info.map.friction(p, obs.radius, info.initial_ring, obs.tick + t);
            kb = kb * fric;
            if (norm2(kb) < 0.0025) kb = {};
            pos_hist[t] = p;
        }

        // 1. Lava & Safe Margin Score
        double cur_m = signed_safe_margin(self.pos, obs.radius, obs.tick);
        double end_ring = ring_after(obs.radius, obs.tick, 10);
        int end_tick = obs.tick + 10;
        double end_m = signed_safe_margin(pos_hist[10], end_ring, end_tick);
        double mid_m = signed_safe_margin(pos_hist[4], ring_after(obs.radius, obs.tick, 4), obs.tick + 4);

        for (int t = 1; t <= 10; ++t) {
            if (!info.map.safe(pos_hist[t], ring_after(obs.radius, obs.tick, t), obs.tick + t)) {
                score -= 26.0;
            }
        }
        if (cur_m < 0.0) {
            Vec ns = nearest_safe_point(self.pos, obs.radius, obs.tick, 0.45);
            score += (norm(self.pos - ns) - norm(pos_hist[6] - ns)) * 45.0;
        } else {
            score += std::min(end_m, 4.2) * 5.0 + std::min(mid_m, 3.0) * 2.5;
            if (end_m < 1.5) score -= (1.5 - end_m) * 20.0;
        }
        if (info.map.bridge_until > 0 && obs.tick + 75 >= info.map.bridge_until && obs.tick < info.map.bridge_until) {
            bool on_bridge = (std::abs(pos_hist[6].x) <= info.map.bridge_length + 0.3 &&
                              std::abs(pos_hist[6].y) <= info.map.bridge_width + 0.3);
            if (on_bridge) {
                bool on_isl = false;
                for (const auto& isl : info.map.islands)
                    if (norm(pos_hist[6] - isl.pos) <= isl.radius - 0.5) on_isl = true;
                if (!on_isl) score -= 40.0;
            }
        }
        if (is_ice(pos_hist[6], obs.radius, obs.tick + 6)) score -= 2.4;

        // 2. Incoming Projectile Dodge (Wall-Clipped!)
        bool shielding = (self.shield_end > obs.tick + 2);
        for (const auto& pr : projs) {
            double spd = norm(pr.vel);
            if (spd <= EPS) continue;
            double max_t = std::min({0.65, pr.remaining / spd, pr.wall_time});
            if (max_t <= EPS) continue;
            Vec rel_v = pr.vel - vel0;
            double hit_r = pr.radius + BODY_R + 0.20;
            double t_hit = physics::contact(pr.pos - self.pos, rel_v, hit_r, max_t);
            double min_dist = INF;
            double best_t = INF;
            Vec p_pr = pr.pos;
            Vec v_pr = pr.vel;
            for (int t = 0; t <= 10; ++t) {
                if (t * DT > max_t + EPS) break;
                double d = norm(p_pr - pos_hist[t]);
                if (d < min_dist) { min_dist = d; best_t = t * DT; }
                if (pr.skill == ARCANE_LANCE && !pr.reflected) {
                    Vec u = unit(pos_hist[t] - p_pr);
                    if (norm2(u) > EPS) v_pr = u * SKILLS[ARCANE_LANCE].speed;
                }
                p_pr += v_pr * DT;
            }
            double severity = pr.damage + pr.knockback * 1.75;
            if (pr.skill == FROSTBOLT) severity += 46.0;
            if (pr.skill == HOOK) severity += 60.0;
            if (pr.skill == SWAP) severity += (cur_m > 1.0 ? 48.0 : -15.0);
            if (pr.skill == MAGMA_ORB) severity += 35.0;
            if (pr.skill == ARCANE_LANCE) severity += 28.0;
            if (end_m < 3.5) severity *= 1.50;
            if (shielding) severity *= 0.12;

            if (t_hit < INF || min_dist < hit_r) {
                double urgency = 1.0 / (0.14 + std::min(t_hit, best_t));
                score -= severity * 1.75 * urgency;
            } else if (min_dist < hit_r + 1.15) {
                double prox = (hit_r + 1.15 - min_dist) / 1.15;
                score -= severity * 0.48 * prox;
            }
            if (pr.will_frost_burst) {
                int bt = std::clamp(int(std::round(pr.frost_burst_time / DT)), 0, 10);
                double bd = norm(pos_hist[bt] - pr.frost_burst_pos);
                double br = 2.2 + BODY_R + 0.18;
                if (bd < br) score -= 85.0 * (1.0 + (br - bd) / br);
                else if (bd < br + 0.8) score -= 20.0 * (br + 0.8 - bd);
            }
        }

        // 3. Warnings (Meteor)
        for (const auto& w : obs.warnings) {
            if (w.skill == METEOR) {
                int rem = std::max(0, w.fire_tick - obs.tick);
                int idx = std::min(10, rem);
                double d = norm(pos_hist[idx] - w.pos);
                double reach = w.radius + BODY_R + 0.18;
                double mult = (w.owner == self.seat) ? 0.25 : 1.0;
                if (d < reach) score -= 155.0 * mult * (1.0 + (reach - d) / reach);
                else if (d < reach + 1.0) score -= 22.0 * mult * (reach + 1.0 - d);
            }
        }

        // 4. Enemy Mines (triggered)
        for (const auto& m : obs.mines) {
            if (obs.players[m.owner].team == self.team) continue;
            int rem = std::max(0, int(std::round(m.detonate_at - obs.tick)));
            int idx = std::min(10, rem);
            double d = norm(pos_hist[idx] - m.pos);
            double reach = SKILLS[FIRE_MINE].radius + BODY_R + 0.18;
            if (d < reach) score -= 120.0 * (1.0 + (reach - d) / reach);
        }

        // 5. Enemy Gravity Fields
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == self.team) continue;
            if (f.end_at <= obs.tick) continue;
            double d = norm(pos_hist[6] - f.pos);
            double reach = f.radius + BODY_R + 0.25;
            if (d < reach) {
                score -= 68.0 + (reach - d) * 20.0;
                if (f.end_at - obs.tick <= 18 && d < 1.85) score -= 140.0;
            }
        }

        // 6. Enemy Proximity, Cast-Preempt Juke & Anti-Sandwich
        int alive_enemies = 0;
        for (const auto& e : obs.players) {
            if (!e.alive || e.team == self.team) continue;
            ++alive_enemies;
            Vec ep = tracks[e.seat].pred_pos;
            double d_end = norm(pos_hist[6] - ep);
            if (player_has[e.seat][SHOCKWAVE] && tracks[e.seat].est_cd_end[SHOCKWAVE] <= obs.tick + 12) {
                if (d_end < 4.0 && end_m < 5.0) score -= (4.0 - d_end) * 15.0;
            }
            if (player_has[e.seat][RUSH] && tracks[e.seat].est_cd_end[RUSH] <= obs.tick + 10) {
                if (d_end < 5.4 && end_m < 5.0) score -= (5.4 - d_end) * 6.5;
            }
            // Strong perpendicular juke when enemy just cast (preempts 4-tick delayed projectiles AND invisible Lightning!)
            int since_cast = obs.tick - tracks[e.seat].last_cast_tick;
            if (since_cast >= 0 && since_cast <= 6 && d_end < 15.5) {
                Vec to_me = unit(self.pos - ep);
                Vec move_delta = pos_hist[5] - self.pos;
                double lateral = std::abs(move_delta.x * (-to_me.y) + move_delta.y * to_me.x);
                double juke_w = (d_end < 8.5) ? 9.5 : 6.0;
                score += lateral * juke_w;
            }
            if (d_end < 13.5) {
                Vec push_dir = unit(pos_hist[6] - ep);
                double m_behind = signed_safe_margin(pos_hist[6] + push_dir * 4.8, end_ring, end_tick);
                if (m_behind < 0.0) score -= std::min(4.0, -m_behind) * 3.8;
            }
        }
        if (alive_enemies >= 2) {
            for (const auto& a : obs.players) {
                if (!a.alive || a.team == self.team) continue;
                for (const auto& b : obs.players) {
                    if (!b.alive || b.team == self.team || b.seat <= a.seat) continue;
                    Vec pa = tracks[a.seat].pred_pos, pb = tracks[b.seat].pred_pos;
                    if (norm(pa - pb) < 16.5) {
                        double sd = std::sqrt(point_seg_dist2(pos_hist[6], pa, pb));
                        if (sd < 3.4) score -= (3.4 - sd) * 5.2;
                    }
                }
            }
        }

        // 7. Catch own returning Boomerang
        if (catch_boomerang) {
            score += (norm(self.pos - boom_target) - norm(pos_hist[5] - boom_target)) * 13.0;
        }

        // 8. Rune Acquisition
        if (want_rune) {
            score += (norm(self.pos - rune_pos) - norm(pos_hist[6] - rune_pos)) * 18.0;
        }

        // 9. Optimal Engagement Range & Anchor Control
        if (primary_enemy >= 0) {
            Vec ep = tracks[primary_enemy].pred_pos;
            double d = norm(pos_hist[6] - ep);
            double ideal_d = 7.2;
            if (has_skill[SHOCKWAVE] && self.cd_end[SHOCKWAVE] <= obs.tick + 15) ideal_d = 5.0;
            else if (has_skill[FIRE_BARRAGE] || has_skill[RUSH]) ideal_d = 6.2;
            else if (has_skill[ARCANE_LANCE] && self.cd_end[ARCANE_LANCE] <= obs.tick + 15) ideal_d = 6.2;
            else if (has_skill[GRAVITY] && self.cd_end[GRAVITY] <= obs.tick + 15) ideal_d = 7.6;
            else if (has_skill[LIGHTNING] || has_skill[MAGMA_ORB] || has_skill[FROSTBOLT]) ideal_d = 8.2;
            if (alive_enemies >= 2) ideal_d += 1.6;
            score -= std::abs(d - ideal_d) * 1.25;

            Vec to_e = unit(ep - self.pos);
            Vec perp{-to_e.y, to_e.x};
            double sign = ((obs.tick / 17 + info.seat) % 2) ? 1.0 : -1.0;
            score += dot(dir_input, perp * sign) * 1.6;
        }
        double anchor_w = (obs.radius < 8.5 || !info.map.islands.empty()) ? 2.6 : 0.9;
        score += (norm(self.pos - desired_anchor) - norm(pos_hist[6] - desired_anchor)) * anchor_w;

        if (self.cast == LIGHTNING && norm2(self.aim) > EPS) {
            Vec perp{-self.aim.y, self.aim.x};
            score -= std::abs(dot(dir_input, perp)) * 14.0;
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
            double sc = -d * 1.5;
            if (em < 0.0) sc += 32.0;
            else if (em < 2.5) sc += (2.5 - em) * 6.5;
            sc += (MAX_HP - p.hp) * 0.25;
            if (tr.pred_frost_slowed) sc += 15.0;
            if (tr.pred_in_own_gravity) sc += 34.0;
            else if (tr.pred_in_gravity) sc += 20.0;
            if (obs.tick < tr.est_silence_end) sc += 28.0;
            if (has_los(self.pos, tr.pred_pos, 0.32)) sc += 8.0;
            if (!obs.runes.empty() && norm(tr.pred_pos - obs.runes[0].pos) < 5.0) sc += 15.0;
            if (sc > best_sc) { best_sc = sc; best = p.seat; }
        }
        return best;
    }

    Vec lead_target(int seat, int windup, double speed, const Observation& obs, bool edge_pinch = true) const {
        const auto& self = obs.self();
        Vec my_launch = self.pos + self.velocity * (windup * DT * 0.5);
        Vec est = tracks[seat].pred_pos;
        for (int iter = 0; iter < 4; ++iter) {
            double dist = norm(est - my_launch);
            double t = windup * DT + (speed > EPS ? dist / speed : 0.0);
            t = std::min(t, 1.35);
            est = predict_enemy_at(seat, t, obs, 0.82);
        }
        // Edge-pinch aiming: if enemy is near lava edge, they can only dodge inward!
        if (edge_pinch) {
            double em = signed_safe_margin(est, obs.radius, obs.tick + windup);
            if (em >= 0.0 && em < 2.2) {
                Vec out = lava_outward_dir(est, obs.radius, obs.tick + windup);
                est += out * -0.22;
            }
        }
        return est;
    }

    double knockback_lava_value(int seat, Vec push_dir, double kb_mag, const Observation& obs) const {
        const auto& tr = tracks[seat];
        double base = sim_lava_damage(tr.pred_pos, tr.pred_kb, obs.radius, obs.tick, tr.pred_frost_slowed, 24);
        double after = sim_lava_damage(tr.pred_pos, tr.pred_kb + unit(push_dir) * kb_mag, obs.radius, obs.tick, tr.pred_frost_slowed, 24);
        return std::max(0.0, after - base);
    }

    Action decide(const Observation& obs) {
        update_tracking(obs);
        const auto& self = obs.self();
        if (!self.alive) return {};

        auto projs = extrapolate_projectiles(obs);
        int primary = pick_primary_enemy(obs);
        if (primary < 0) return {};

        Vec anchor = safest_anchor(self.pos, obs.radius, obs.tick);

        bool catch_boom = false;
        Vec boom_target = self.pos;
        if (has_skill[BOOMERANG]) {
            for (const auto& pr : obs.projectiles) {
                if (pr.owner == self.seat && pr.skill == BOOMERANG && norm(pr.velocity) < SKILLS[BOOMERANG].speed * 0.75) {
                    catch_boom = true;
                    boom_target = pr.pos + pr.velocity * 0.15;
                    break;
                }
            }
        }

        bool want_rune = false;
        Vec rune_pos{};
        if (!obs.runes.empty()) {
            rune_pos = obs.runes[0].pos;
            double my_d = norm(rune_pos - self.pos);
            double min_ed = INF;
            for (const auto& p : obs.players) {
                if (!p.alive || p.team == self.team) continue;
                min_ed = std::min(min_ed, norm(rune_pos - tracks[p.seat].pred_pos));
            }
            if (my_d < min_ed + 3.2 && signed_safe_margin(rune_pos, obs.radius, obs.tick) > 0.35) {
                want_rune = true;
            }
        }

        // ---------- 1. Choose Optimal Move Direction ----------
        std::vector<Vec> move_cands;
        move_cands.reserve(24);
        move_cands.push_back({0, 0});
        for (int i = 0; i < 16; ++i) {
            double ang = 2.0 * PI * i / 16.0;
            move_cands.push_back({std::cos(ang), std::sin(ang)});
        }
        Vec ns = nearest_safe_point(self.pos, obs.radius, obs.tick, 0.5);
        if (norm(ns - self.pos) > EPS) move_cands.push_back(unit(ns - self.pos));
        if (norm(anchor - self.pos) > EPS) move_cands.push_back(unit(anchor - self.pos));
        if (want_rune && norm(rune_pos - self.pos) > EPS) move_cands.push_back(unit(rune_pos - self.pos));
        if (catch_boom && norm(boom_target - self.pos) > EPS) move_cands.push_back(unit(boom_target - self.pos));

        Vec best_move{};
        double best_move_sc = -1e18;
        for (Vec cand : move_cands) {
            Vec slid = norm2(cand) > EPS ? slide_move(self.pos, cand, RUN_V) : Vec{};
            double sc = evaluate_move(slid, obs, projs, primary, anchor, want_rune, rune_pos, catch_boom, boom_target);
            if (sc > best_move_sc) {
                best_move_sc = sc;
                best_move = slid;
            }
        }

        auto ready = [&](int s) {
            return has_skill[s] && self.cd_end[s] <= obs.tick;
        };

        bool in_enemy_grav = false;
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == self.team) continue;
            if (f.end_at > obs.tick && norm(self.pos - f.pos) <= f.radius + BODY_R) {
                in_enemy_grav = true; break;
            }
        }

        Vec actual_v = self_vel_for(self, best_move, obs.tick);
        double my_margin = signed_safe_margin(self.pos, obs.radius, obs.tick);

        // ---------- 2. PRIORITY 0: SHIELD (0 windup, bypasses GCD/cast/rush!) ----------
        if (ready(SHIELD)) {
            bool trigger_shield = false;
            for (const auto& pr : projs) {
                double spd = norm(pr.vel);
                if (spd <= EPS) continue;
                double max_t = std::min({0.28, pr.remaining / spd, pr.wall_time});
                if (max_t <= EPS) continue;
                double t_body = physics::contact(pr.pos - self.pos, pr.vel - actual_v, pr.radius + BODY_R + 0.12, max_t);
                double t_sh = physics::contact(pr.pos - self.pos, pr.vel - actual_v, pr.radius + SKILLS[SHIELD].radius, std::min(0.18, max_t));
                double val = pr.damage + pr.knockback * (my_margin < 3.5 ? 2.2 : 1.15);
                if (pr.skill == HOOK) val += 60.0;
                if (pr.skill == FROSTBOLT) val += 42.0;
                if (pr.skill == MAGMA_ORB) val += 50.0;
                if (pr.skill == SWAP && my_margin > 1.0) val += 42.0;
                if (t_body < 0.25 && val >= 26.0) trigger_shield = true;
                if (t_sh < 0.16 && (pr.skill == MAGMA_ORB || pr.skill == HOOK || pr.skill == FIREBALL || pr.skill == FROSTBOLT || pr.skill == ARCANE_LANCE) && val >= 40.0)
                    trigger_shield = true;
            }
            for (const auto& w : obs.warnings) {
                if (w.skill == METEOR && w.owner != self.seat && w.fire_tick - obs.tick <= 4 &&
                    norm(self.pos - w.pos) <= w.radius + BODY_R + 0.35) trigger_shield = true;
            }
            for (const auto& m : obs.mines) {
                if (obs.players[m.owner].team != self.team && m.detonate_at - obs.tick <= 3.5 &&
                    norm(self.pos - m.pos) <= SKILLS[FIRE_MINE].radius + BODY_R + 0.35) trigger_shield = true;
            }
            for (const auto& e : obs.players) {
                if (!e.alive || e.team == self.team) continue;
                if (tracks[e.seat].pred_rushing && norm(tracks[e.seat].pred_pos - self.pos) <= 3.4) trigger_shield = true;
            }
            if (trigger_shield) return {best_move, SHIELD, self.pos, 0};
        }

        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {best_move, -1, self.pos, 0};
        }

        // ---------- 3. Emergency Survival & Utility Mobility ----------
        double cur_lava_risk = sim_lava_damage(self.pos, self.knockback, obs.radius, obs.tick, self.slow_end > obs.tick, 28);
        bool meteor_imminent = false;
        Vec meteor_pos{};
        for (const auto& w : obs.warnings) {
            if (w.skill == METEOR && w.owner != self.seat && w.fire_tick - obs.tick <= 5 &&
                norm(self.pos - w.pos) <= w.radius + BODY_R + 0.25) {
                meteor_imminent = true; meteor_pos = w.pos;
            }
        }
        bool lethal_shot_imminent = false;
        Vec lethal_shot_vel{};
        double lethal_shot_t = INF;
        for (const auto& pr : projs) {
            double spd = norm(pr.vel);
            if (spd <= EPS) continue;
            double max_t = std::min({0.25, pr.remaining / spd, pr.wall_time});
            double th = physics::contact(pr.pos - self.pos, pr.vel - actual_v, pr.radius + BODY_R + 0.08, max_t);
            if (th < 0.22) {
                double post_lava = sim_lava_damage(self.pos, self.knockback + unit(pr.vel) * pr.knockback, obs.radius, obs.tick, self.slow_end > obs.tick || pr.skill == FROSTBOLT, 24);
                if (post_lava - cur_lava_risk > 22.0 || pr.skill == MAGMA_ORB || pr.skill == HOOK || (pr.skill == ARCANE_LANCE && my_margin < 4.5)) {
                    lethal_shot_imminent = true;
                    lethal_shot_vel = pr.vel;
                    lethal_shot_t = std::min(lethal_shot_t, th);
                }
            }
        }

        // 3A. Blink (TELEPORT or WIND_STEP) - FIXED to allow deep-lava partial rescue!
        int blink_skill = ready(TELEPORT) ? TELEPORT : (ready(WIND_STEP) ? WIND_STEP : -1);
        if (blink_skill >= 0 && !in_enemy_grav) {
            double range = SKILLS[blink_skill].range;
            bool need_blink = (cur_lava_risk >= 16.0) || meteor_imminent || lethal_shot_imminent;
            if (!need_blink && want_rune && norm(rune_pos - self.pos) <= range + 1.15 && norm(rune_pos - self.pos) > 2.0) {
                double min_ed = INF;
                for (const auto& p : obs.players) if (p.alive && p.team != self.team) min_ed = std::min(min_ed, norm(rune_pos - tracks[p.seat].pred_pos));
                if (min_ed < norm(rune_pos - self.pos) + 1.8 && (self.hp < MAX_HP - 12.0 || blink_skill == TELEPORT)) {
                    Vec land = physics::blink_landing(info.map, self.pos, rune_pos, range);
                    if (norm(land - rune_pos) <= BODY_R + 0.9 && info.map.safe(land, obs.radius, obs.tick)) {
                        return {best_move, blink_skill, rune_pos, 0};
                    }
                }
            }
            if (need_blink) {
                Vec best_blink{};
                double best_gain = 0.0;
                std::vector<Vec> dests{anchor, ns};
                if (norm(ns - self.pos) > EPS) dests.push_back(self.pos + unit(ns - self.pos) * range);
                for (int i = 0; i < 16; ++i) {
                    double ang = 2.0 * PI * i / 16.0;
                    dests.push_back(self.pos + Vec{std::cos(ang), std::sin(ang)} * range);
                    dests.push_back(self.pos + Vec{std::cos(ang), std::sin(ang)} * (range * 0.65));
                }
                for (Vec d : dests) {
                    Vec land = physics::blink_landing(info.map, self.pos, d, range);
                    bool land_safe = info.map.safe(land, obs.radius, obs.tick + 1);
                    // Only reject unsafe land if we are ALREADY safe (don't blink INTO lava!)
                    if (my_margin >= 0.0 && !land_safe) continue;
                    double post_lava = sim_lava_damage(land, self.knockback * 0.4, obs.radius, obs.tick + 1, self.slow_end > obs.tick + 1, 28);
                    double gain = (cur_lava_risk - post_lava);
                    if (meteor_imminent && land_safe && norm(land - meteor_pos) > SKILLS[METEOR].radius + BODY_R + 0.5) gain += 50.0;
                    if (lethal_shot_imminent && land_safe) {
                        double perp = std::abs(dot(land - self.pos, unit(Vec{-lethal_shot_vel.y, lethal_shot_vel.x})));
                        if (perp > 1.4) gain += 32.0;
                    }
                    for (const auto& f : obs.fields)
                        if (obs.players[f.owner].team != self.team && norm(land - f.pos) <= f.radius + BODY_R) gain -= 55.0;
                    gain += std::min(signed_safe_margin(land, obs.radius, obs.tick + 1), 4.0) * 2.5;
                    if (gain > best_gain) { best_gain = gain; best_blink = d; }
                }
                if (best_gain >= 14.0) return {best_move, blink_skill, best_blink, 0};
            }
        }

        // 3B. Emergency SWAP
        if (ready(SWAP) && cur_lava_risk >= 18.0) {
            int best_swap_e = -1; double best_sv = 0.0; Vec best_aim{};
            for (const auto& p : obs.players) {
                if (!p.alive || p.team == self.team) continue;
                Vec aim = lead_target(p.seat, SKILLS[SWAP].windup, SKILLS[SWAP].speed, obs, false);
                double d = norm(aim - self.pos);
                if (d > SKILLS[SWAP].range - 0.5 || !has_los(self.pos, aim, SKILLS[SWAP].radius)) continue;
                if (tracks[p.seat].pred_shielding) continue;
                double em = signed_safe_margin(aim, obs.radius, obs.tick + 4);
                if (em > 0.6) {
                    double sv = em * 10.0 + cur_lava_risk - d * 0.5;
                    if (sv > best_sv) { best_sv = sv; best_swap_e = p.seat; best_aim = aim; }
                }
            }
            if (best_swap_e >= 0) return {best_move, SWAP, best_aim, 0};
        }

        // 3C. Emergency HOOK Pillar-Grapple Rescue
        if (ready(HOOK) && cur_lava_risk >= 18.0 && !in_enemy_grav && !info.map.walls.empty()) {
            Vec best_wall{}; double best_gain = 14.0;
            for (const auto& w : info.map.walls) {
                Vec to_w = w.pos - self.pos;
                double dist = norm(to_w);
                if (dist < w.radius + BODY_R + 0.4 || dist > SKILLS[HOOK].range - 0.5) continue;
                Vec u = to_w / dist;
                if (ray_wall_dist(self.pos, u, SKILLS[HOOK].radius, dist) > dist) continue;
                double after_lava = sim_lava_damage(self.pos, self.knockback + u * 18.0, obs.radius, obs.tick + 4, self.slow_end > obs.tick + 4, 28);
                double gain = cur_lava_risk - after_lava;
                if (gain > best_gain) { best_gain = gain; best_wall = w.pos; }
            }
            if (norm2(best_wall) > EPS) return {best_move, HOOK, best_wall, 0};
        }

        // 3D. Emergency RUSH (Lava rescue, Meteor escape, OR KB-immunity tanking vs lethal shot, OR Rune snatch!)
        if (ready(RUSH) && !in_enemy_grav) {
            if (cur_lava_risk >= 16.0 || meteor_imminent || (lethal_shot_imminent && lethal_shot_t >= 0.08 && my_margin < 4.5)) {
                Vec rdir = unit(ns - self.pos);
                if (cur_lava_risk < 16.0 && meteor_imminent) rdir = unit(self.pos - meteor_pos);
                else if (cur_lava_risk < 16.0 && lethal_shot_imminent) rdir = unit(anchor - self.pos);
                if (norm2(rdir) > EPS && ray_wall_dist(self.pos, rdir, BODY_R, 3.0) >= 2.0) {
                    Vec land = self.pos + rdir * SKILLS[RUSH].range;
                    if (my_margin < 0.0 || signed_safe_margin(land, obs.radius, obs.tick + 8) > 0.2) {
                        return {best_move, RUSH, self.pos + rdir * 5.0, 0};
                    }
                }
            }
            if (want_rune && norm(rune_pos - self.pos) <= SKILLS[RUSH].range + 1.1 && norm(rune_pos - self.pos) > 2.2) {
                Vec rdir = unit(rune_pos - self.pos);
                double rd = norm(rune_pos - self.pos);
                double min_ed = INF;
                for (const auto& p : obs.players) if (p.alive && p.team != self.team) min_ed = std::min(min_ed, norm(rune_pos - tracks[p.seat].pred_pos));
                if (min_ed < rd + 1.8 && ray_wall_dist(self.pos, rdir, BODY_R, rd) >= rd - 0.2 &&
                    signed_safe_margin(self.pos + rdir * SKILLS[RUSH].range, obs.radius, obs.tick + 8) > 0.0) {
                    return {best_move, RUSH, rune_pos, 0};
                }
            }
        }

        // 3E. Defensive SHOCKWAVE
        if (ready(SHOCKWAVE)) {
            double clear_val = 0.0;
            for (const auto& pr : projs) {
                double spd = norm(pr.vel);
                if (spd <= EPS) continue;
                Vec p2 = pr.pos + pr.vel * (2 * DT);
                Vec my2 = self.pos + actual_v * (2 * DT);
                if (norm(p2 - my2) <= SKILLS[SHOCKWAVE].radius + pr.radius) {
                    double t_hit = physics::contact(pr.pos - self.pos, pr.vel - actual_v, pr.radius + BODY_R + 0.14, 0.35);
                    if (t_hit < 0.32) clear_val += pr.damage + pr.knockback * 1.45;
                }
            }
            for (const auto& m : obs.mines) {
                if (obs.players[m.owner].team != self.team && norm(m.pos - self.pos) <= SKILLS[SHOCKWAVE].radius)
                    clear_val += 58.0;
            }
            if (clear_val >= 46.0) return {best_move, SHOCKWAVE, self.pos, 0};
        }

        // ---------- CRITICAL LAVA-CAST DISCIPLINE ----------
        // If we are in lava or actively sliding into lava, DO NOT cast walk-slowing spells! Focus 100% on walking back to safety!
        bool forbid_slow_cast = (my_margin < 0.0 || cur_lava_risk >= 7.5);

        // ---------- 4. Offensive Skill Selection ----------
        int best_skill = -1;
        Vec best_target = self.pos;
        double best_ev = 14.0;

        bool unsafe_slow_cast = false;
        for (const auto& pr : projs) {
            double spd = norm(pr.vel);
            if (spd <= EPS) continue;
            double max_t = std::min({0.42, pr.remaining / spd, pr.wall_time});
            if (physics::contact(pr.pos - self.pos, pr.vel - actual_v * 0.5, pr.radius + BODY_R + 0.35, max_t) < 0.38) {
                unsafe_slow_cast = true; break;
            }
        }
        // Also avoid starting 7-tick Gravity if an enemy right next to us just started casting
        bool enemy_pointblank_cast = false;
        for (const auto& e : obs.players) {
            if (!e.alive || e.team == self.team) continue;
            if (obs.tick - tracks[e.seat].last_cast_tick <= 4 && norm(tracks[e.seat].pred_pos - self.pos) < 8.5 &&
                has_los(self.pos, tracks[e.seat].pred_pos, 0.3)) {
                enemy_pointblank_cast = true; break;
            }
        }

        for (const auto& ep_view : obs.players) {
            if (!ep_view.alive || ep_view.team == self.team) continue;
            int es = ep_view.seat;
            const auto& tr = tracks[es];
            double dist_now = norm(tr.pred_pos - self.pos);
            bool enemy_silenced = (obs.tick < tr.est_silence_end);
            bool enemy_shield_up = tr.pred_shielding;
            bool enemy_shield_ready = player_has[es][SHIELD] && tr.est_cd_end[SHIELD] <= obs.tick + 5 && !enemy_silenced;
            double enemy_vuln = 1.0 + (tr.pred_frost_slowed ? 0.50 : 0.0) + (tr.pred_in_own_gravity ? 1.15 : (tr.pred_in_gravity ? 0.65 : 0.0)) + (enemy_silenced ? 0.70 : 0.0);
            if (tr.cast_streak > 0) enemy_vuln += 0.28; // enemy moving at 50% speed while casting!
            if (norm2(tr.pred_kb) > RUN_V * RUN_V) enemy_vuln += 0.38; // enemy at 30% walk control!
            if (es == primary) enemy_vuln *= 1.15;

            // --- SHOCKWAVE ---
            if (ready(SHOCKWAVE) && (!forbid_slow_cast || dist_now <= 3.3)) {
                Vec ep2 = predict_enemy_at(es, 2 * DT, obs, 0.85);
                Vec my2 = self.pos + actual_v * (2 * DT);
                double d2 = norm(ep2 - my2);
                if (d2 <= SKILLS[SHOCKWAVE].radius + BODY_R - 0.10) {
                    Vec push_d = unit(ep2 - my2);
                    double lava_v = knockback_lava_value(es, push_d, SKILLS[SHOCKWAVE].knockback, obs);
                    double ev = (26.0 + lava_v * 1.5) * enemy_vuln;
                    if (tr.cast_streak > 0 || tr.pred_rushing) ev += 24.0;
                    if (enemy_shield_up) ev *= 0.45;
                    if (ev > best_ev) { best_ev = ev; best_skill = SHOCKWAVE; best_target = self.pos; }
                }
            }

            if (forbid_slow_cast) {
                // Only allow FIRE_BARRAGE (0 walk penalty!) or lethal finishing shot while in lava!
                if (ready(FIRE_BARRAGE) && !enemy_shield_up && dist_now <= 9.2) {
                    Vec aim = lead_target(es, 2, SKILLS[FIRE_BARRAGE].speed, obs);
                    double d = norm(aim - self.pos);
                    if (d <= SKILLS[FIRE_BARRAGE].range - 0.3 && has_los(self.pos, aim, SKILLS[FIRE_BARRAGE].radius)) {
                        double ev = (24.0 + knockback_lava_value(es, unit(aim - self.pos), 22.0, obs)) * enemy_vuln;
                        if (ev > best_ev) { best_ev = ev; best_skill = FIRE_BARRAGE; best_target = aim; }
                    }
                }
                continue;
            }

            // --- GRAVITY (4g: anti-blink + pull + DoT + 1.2x echo!) ---
            if (ready(GRAVITY) && !unsafe_slow_cast && !enemy_pointblank_cast) {
                Vec aim = predict_enemy_at(es, SKILLS[GRAVITY].windup * DT, obs, 0.72);
                double d = norm(aim - self.pos);
                if (d <= SKILLS[GRAVITY].range - 0.3) {
                    // Place Gravity biased toward nearest lava edge!
                    double em = signed_safe_margin(aim, obs.radius, obs.tick + 7);
                    Vec grav_pt = aim;
                    if (em < 5.0) {
                        Vec out = lava_outward_dir(aim, obs.radius, obs.tick + 7);
                        double shift = (em < 2.2) ? 1.55 : 1.05;
                        grav_pt = aim + out * shift;
                    }
                    if (norm(grav_pt - self.pos) > SKILLS[GRAVITY].range)
                        grav_pt = self.pos + unit(grav_pt - self.pos) * (SKILLS[GRAVITY].range - 0.1);
                    if (norm(grav_pt - aim) <= SKILLS[GRAVITY].radius - 0.7) {
                        double ev = 38.0 * enemy_vuln;
                        if (player_has[es][TELEPORT] || player_has[es][WIND_STEP] || player_has[es][RUSH]) ev += 16.0;
                        if (em < 2.5) ev += 32.0; // lava-edge gravity trap!
                        if (has_skill[METEOR] && self.cd_end[METEOR] <= obs.tick + 15) ev += 28.0;
                        if (has_skill[LIGHTNING] && self.cd_end[LIGHTNING] <= obs.tick + 20) ev += 22.0;
                        if (has_skill[ARCANE_LANCE] && self.cd_end[ARCANE_LANCE] <= obs.tick + 15) ev += 20.0;
                        if (has_skill[FIRE_BARRAGE] && self.cd_end[FIRE_BARRAGE] <= obs.tick + 15) ev += 18.0;
                        if (has_skill[FROSTBOLT] && self.cd_end[FROSTBOLT] <= obs.tick + 25) ev += 18.0;
                        if (!has_los(self.pos, aim, 0.35)) ev += 16.0; // safe cast from behind pillar!
                        for (const auto& o : obs.players) {
                            if (o.alive && o.team != self.team && o.seat != es &&
                                norm(tracks[o.seat].pred_pos - grav_pt) <= SKILLS[GRAVITY].radius) ev += 28.0;
                        }
                        if (ev > best_ev) { best_ev = ev; best_skill = GRAVITY; best_target = grav_pt; }
                    }
                }
            }

            // --- HOOK (28 m/s, 26 pull KB + 16t SILENCE!) ---
            if (ready(HOOK) && !enemy_shield_up) {
                // Respect Shield baiting!
                bool bait_hold = enemy_shield_ready && dist_now > 6.5 && self.cd_end[FIREBALL] <= obs.tick + 6;
                Vec aim = lead_target(es, SKILLS[HOOK].windup, SKILLS[HOOK].speed, obs);
                double d = norm(aim - self.pos);
                if (!bait_hold && d >= 1.5 && d <= std::min(13.5, SKILLS[HOOK].range - 0.5) && has_los(self.pos, aim, SKILLS[HOOK].radius)) {
                    Vec pull_d = unit(self.pos - aim);
                    double lava_v = knockback_lava_value(es, pull_d, SKILLS[HOOK].knockback, obs);
                    double combo_bonus = 24.0;
                    if (has_skill[SHOCKWAVE] && self.cd_end[SHOCKWAVE] <= obs.tick + 18) combo_bonus += 28.0;
                    if (has_skill[MAGMA_ORB] && self.cd_end[MAGMA_ORB] <= obs.tick + 18) combo_bonus += 22.0;
                    if (has_skill[ARCANE_LANCE] && self.cd_end[ARCANE_LANCE] <= obs.tick + 18) combo_bonus += 24.0;
                    if (has_skill[LIGHTNING] && self.cd_end[LIGHTNING] <= obs.tick + 18) combo_bonus += 20.0;
                    if (has_skill[GRAVITY] && self.cd_end[GRAVITY] <= obs.tick + 18) combo_bonus += 22.0;
                    if (self.cd_end[FIREBALL] <= obs.tick + 16) combo_bonus += 12.0;
                    double acc = clamp01(1.18 - d / 19.0);
                    double ev = (15.0 + combo_bonus + lava_v * 1.35) * acc * enemy_vuln;
                    if (enemy_shield_ready && d > 5.5) ev *= 0.45;
                    if (ev > best_ev) { best_ev = ev; best_skill = HOOK; best_target = aim; }
                }
            }

            // --- FROSTBOLT (29 m/s, 2.2m AoE -70% slow!) ---
            if (ready(FROSTBOLT)) {
                Vec aim = lead_target(es, SKILLS[FROSTBOLT].windup, SKILLS[FROSTBOLT].speed, obs);
                double d = norm(aim - self.pos);
                if (d <= SKILLS[FROSTBOLT].range + 1.5) {
                    bool clear = has_los(self.pos, aim, SKILLS[FROSTBOLT].radius);
                    bool wall_splash = false;
                    if (!clear && d <= SKILLS[FROSTBOLT].range) {
                        double wd = ray_wall_dist(self.pos, unit(aim - self.pos), SKILLS[FROSTBOLT].radius, d);
                        if (norm(self.pos + unit(aim - self.pos) * wd - aim) <= 2.35) wall_splash = true;
                    }
                    if ((clear && !enemy_shield_up) || wall_splash) {
                        double acc = clamp01(1.22 - d / 23.0);
                        double ev = 31.0 * acc * enemy_vuln;
                        if (tr.pred_frost_slowed) ev *= 0.55;
                        if (tr.pred_in_own_gravity && tr.own_grav_rem <= 24) ev += 45.0; // LOCKS THEM IN CORE BURST!
                        else if (tr.pred_in_own_gravity) ev += 22.0;
                        if (has_skill[MAGMA_ORB] && self.cd_end[MAGMA_ORB] <= obs.tick + 12) ev += 16.0;
                        if (has_skill[METEOR] && self.cd_end[METEOR] <= obs.tick + 12) ev += 20.0;
                        if (has_skill[ARCANE_LANCE] && self.cd_end[ARCANE_LANCE] <= obs.tick + 12) ev += 18.0;
                        if (ev > best_ev) { best_ev = ev; best_skill = FROSTBOLT; best_target = aim; }
                    }
                }
            }

            // --- ARCANE_LANCE (8 m/s perfect homing, Power 3, 20 dmg, 28 KB!) ---
            if (ready(ARCANE_LANCE) && !unsafe_slow_cast && !enemy_shield_up) {
                // CRITICAL SHIELD COUNTERPLAY: do NOT feed Arcane Lance into ready Shield!
                bool shield_block = enemy_shield_ready && dist_now > 3.2;
                double max_eff = (tr.pred_frost_slowed || tr.pred_in_gravity || enemy_silenced || signed_safe_margin(tr.pred_pos, obs.radius, obs.tick) < 1.8) ? 11.4 : 8.4;
                Vec aim = predict_enemy_at(es, 5 * DT, obs, 0.65);
                double d = norm(aim - self.pos);
                if (!shield_block && d <= max_eff && has_los(self.pos, aim, SKILLS[ARCANE_LANCE].radius + 0.15)) {
                    double lava_v = knockback_lava_value(es, unit(aim - self.pos), SKILLS[ARCANE_LANCE].knockback, obs);
                    double ev = (36.0 + lava_v * 1.2) * enemy_vuln;
                    if (d < 5.5) ev += 18.0;
                    if (tr.pred_in_own_gravity) ev += 46.0; // 20 * 2.2 = 44 dmg + 28 KB!
                    if (ev > best_ev) { best_ev = ev; best_skill = ARCANE_LANCE; best_target = aim; }
                }
            }

            // --- MAGMA_ORB (17.5 m/s, pierces walls, Power 4, 44 KB!) ---
            if (ready(MAGMA_ORB) && !unsafe_slow_cast && !enemy_shield_up) {
                bool shield_block = enemy_shield_ready && dist_now > 5.0 && !tr.pred_frost_slowed;
                Vec aim = lead_target(es, SKILLS[MAGMA_ORB].windup, SKILLS[MAGMA_ORB].speed, obs);
                double d = norm(aim - self.pos);
                if (!shield_block && d <= std::min(14.5, SKILLS[MAGMA_ORB].range - 0.5)) {
                    double lava_v = knockback_lava_value(es, unit(aim - self.pos), SKILLS[MAGMA_ORB].knockback, obs);
                    double acc = clamp01(1.18 - d / 18.0);
                    double ev = (26.0 + lava_v * 1.4) * acc * enemy_vuln;
                    if (tr.pred_in_own_gravity) ev += 36.0;
                    if (!has_los(self.pos, aim, 0.35)) ev += 16.0;
                    if (ev > best_ev) { best_ev = ev; best_skill = MAGMA_ORB; best_target = aim; }
                }
            }

            // --- METEOR (40 dmg, 46 KB, 23-tick total delay!) ---
            if (ready(METEOR)) {
                Vec aim = predict_enemy_at(es, 23 * DT, obs, 0.45);
                bool grav_combo = false;
                if (tr.pred_in_own_gravity && tr.own_grav_rem >= 18) {
                    aim = tr.own_grav_center;
                    grav_combo = true;
                }
                double d = norm(aim - self.pos);
                if (d <= SKILLS[METEOR].range - 0.2 && d > 2.8) {
                    double ev = grav_combo ? 120.0 : (tr.pred_frost_slowed ? 58.0 : (enemy_silenced ? 50.0 : 20.0));
                    if (obs.radius < 5.8) ev += 32.0;
                    if (!obs.runes.empty() && norm(tr.pred_pos - obs.runes[0].pos) < 5.5) {
                        aim = obs.runes[0].pos;
                        ev = std::max(ev, 48.0);
                    }
                    if (ev > best_ev) { best_ev = ev; best_skill = METEOR; best_target = aim; }
                }
            }

            // --- LIGHTNING (28 dmg, invisible 9-tick beam!) ---
            if (ready(LIGHTNING)) {
                Vec aim = predict_enemy_at(es, 9 * DT, obs, 0.72);
                if (tr.pred_in_own_gravity && tr.own_grav_rem >= 10) {
                    aim = (aim + tr.own_grav_center) * 0.5;
                }
                double d = norm(aim - self.pos);
                if (d >= 0.7 && d <= SKILLS[LIGHTNING].range - 0.3 && has_los(self.pos, aim, 0.06)) {
                    double acc = clamp01(1.22 - d / 21.0);
                    double ev = 35.0 * acc * enemy_vuln;
                    if (tr.pred_in_own_gravity) ev += 48.0; // 28 * 2.2 = 61.6 dmg!
                    if (enemy_shield_up) ev *= 0.5;
                    if (ep_view.hp <= 28.5) ev += 32.0;
                    if (ev > best_ev) { best_ev = ev; best_skill = LIGHTNING; best_target = aim; }
                }
            }

            // --- RUSH (offensive 36 KB ram into lava or back into Gravity!) ---
            if (ready(RUSH) && !in_enemy_grav && dist_now <= 5.5 && dist_now >= 1.0) {
                Vec aim = lead_target(es, SKILLS[RUSH].windup, SKILLS[RUSH].speed, obs, false);
                Vec rdir = unit(aim - self.pos);
                double d = norm(aim - self.pos);
                if (d <= SKILLS[RUSH].range + 0.7 && ray_wall_dist(self.pos, rdir, BODY_R, d) >= d - 0.2) {
                    Vec end_self = self.pos + rdir * std::min(d, SKILLS[RUSH].range);
                    if (signed_safe_margin(end_self, obs.radius, obs.tick + 8) > 0.5) {
                        double lava_v = knockback_lava_value(es, rdir, SKILLS[RUSH].knockback, obs);
                        double ev = (20.0 + lava_v * 1.45) * enemy_vuln;
                        if (tr.pred_in_own_gravity && tr.own_grav_rem <= 20) {
                            // Ram them back toward gravity core!
                            if (dot(rdir, unit(tr.own_grav_center - tr.pred_pos)) > 0.3) ev += 35.0;
                        }
                        if (enemy_shield_up) ev *= 0.50;
                        if (ev > best_ev) { best_ev = ev; best_skill = RUSH; best_target = aim; }
                    }
                }
            }

            // --- FIRE_BARRAGE (6 bolts, 9.5m range, 0 walk penalty!) ---
            if (ready(FIRE_BARRAGE) && !enemy_shield_up && dist_now <= 9.2) {
                Vec aim = lead_target(es, 2, SKILLS[FIRE_BARRAGE].speed, obs);
                double d = norm(aim - self.pos);
                if (d <= SKILLS[FIRE_BARRAGE].range - 0.3 && has_los(self.pos, aim, SKILLS[FIRE_BARRAGE].radius)) {
                    double lava_v = knockback_lava_value(es, unit(aim - self.pos), 24.0, obs);
                    double ev = (25.0 + lava_v * 1.15) * clamp01(1.22 - d / 11.5) * enemy_vuln;
                    if (tr.pred_in_own_gravity) ev += 36.0;
                    if (ev > best_ev) { best_ev = ev; best_skill = FIRE_BARRAGE; best_target = aim; }
                }
            }

            // --- BOOMERANG ---
            if (ready(BOOMERANG) && !enemy_shield_up) {
                Vec aim = lead_target(es, SKILLS[BOOMERANG].windup, SKILLS[BOOMERANG].speed, obs);
                double d = norm(aim - self.pos);
                if (d <= SKILLS[BOOMERANG].range - 0.3 && has_los(self.pos, aim, SKILLS[BOOMERANG].radius)) {
                    double lava_v = knockback_lava_value(es, unit(aim - self.pos), SKILLS[BOOMERANG].knockback, obs);
                    double ev = (22.0 + lava_v * 1.2) * clamp01(1.2 - d / 15.0) * enemy_vuln;
                    if (ev > best_ev) { best_ev = ev; best_skill = BOOMERANG; best_target = aim; }
                }
            }

            // --- FIRE_MINE ---
            if (ready(FIRE_MINE)) {
                bool own_fusing = false;
                for (const auto& m : obs.mines) if (m.owner == self.seat && m.detonate_at >= 0) own_fusing = true;
                if (!own_fusing) {
                    Vec spot = tr.pred_in_own_gravity ? tr.own_grav_center : predict_enemy_at(es, 10 * DT, obs, 0.78);
                    if (!tr.pred_in_own_gravity && !obs.runes.empty() && norm(obs.runes[0].pos - self.pos) <= SKILLS[FIRE_MINE].range)
                        spot = obs.runes[0].pos;
                    double d = norm(spot - self.pos);
                    if (d <= SKILLS[FIRE_MINE].range && info.map.open(spot, 0.05) &&
                        signed_safe_margin(spot, obs.radius, obs.tick + 20) > 0.25) {
                        bool dup = false;
                        for (const auto& m : obs.mines) if (m.owner == self.seat && norm(m.pos - spot) < 2.2) dup = true;
                        if (!dup) {
                            double ev = (tr.pred_in_own_gravity ? 60.0 : (norm(spot - tr.pred_pos) < 3.5 ? 28.0 : 18.0)) * enemy_vuln;
                            if (ev > best_ev) { best_ev = ev; best_skill = FIRE_MINE; best_target = spot; }
                        }
                    }
                }
            }

            // --- FIREBALL (free! 23 m/s, 27 KB, wall-bounce, Shield bait!) ---
            if (ready(FIREBALL) && !enemy_shield_up) {
                Vec aim = lead_target(es, SKILLS[FIREBALL].windup, SKILLS[FIREBALL].speed, obs);
                double d = norm(aim - self.pos);
                // Hold extreme-range low-% shots unless enemy is vulnerable or we want to bait Shield!
                bool worth_shot = (d <= 11.2) || tr.pred_frost_slowed || tr.pred_in_gravity || enemy_silenced ||
                                  (signed_safe_margin(aim, obs.radius, obs.tick) < 2.2) || enemy_shield_ready;
                if (worth_shot && d <= SKILLS[FIREBALL].range - 0.3 && has_los(self.pos, aim, SKILLS[FIREBALL].radius)) {
                    double lava_v = knockback_lava_value(es, unit(aim - self.pos), SKILLS[FIREBALL].knockback, obs);
                    double acc = clamp01(1.22 - d / 19.5);
                    double ev = (22.0 + lava_v * 1.3) * acc * enemy_vuln;
                    // Bonus for baiting enemy Shield when we hold Arcane Lance / Magma / Hook!
                    if (enemy_shield_ready && (ready(ARCANE_LANCE) || ready(MAGMA_ORB) || ready(HOOK))) ev += 18.0;
                    if (tr.pred_in_own_gravity) ev += 26.0;
                    if (ev > best_ev) { best_ev = ev; best_skill = FIREBALL; best_target = aim; }
                } else if (d <= SKILLS[FIREBALL].range - 1.5 && !info.map.walls.empty()) {
                    Vec bounce_aim{};
                    if (find_fireball_bounce(self.pos, aim, bounce_aim)) {
                        double ev = 25.0 * enemy_vuln;
                        if (ev > best_ev) { best_ev = ev; best_skill = FIREBALL; best_target = bounce_aim; }
                    }
                }
            }
        }

        if (best_skill >= 0) return {best_move, best_skill, best_target, 0};
        return {best_move, -1, self.pos, 0};
    }
};

} // namespace

WARLOCK_MAIN(Bot)
