// sparring_glacier.cpp —— 寒冰浮台（glacier）专精陪练 Bot
// 构筑：免费小火球 + 引力黑洞(4) + 天降陨石(4) + 寒冰箭(2) = 10 金币（极寒控杀流）
// 特性：严守 0.62R 内圈避开外环滑冰区 + 0.20s 延迟外推 + 冰爆减速接黑洞陨石封走位
#include "warlock.hpp"

struct Bot {
    warlock::GameInfo info;
    warlock::Build chosen;

    warlock::Build choose_build(const warlock::GameInfo&) {
        return {warlock::GRAVITY, warlock::METEOR, warlock::FROSTBOLT};
    }

    void init(const warlock::GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    static warlock::Vec solve_lead(warlock::Vec self_pos, warlock::Vec e_pos, warlock::Vec e_vel, double proj_spd) {
        using namespace warlock;
        Vec r = e_pos - self_pos;
        double a = dot(e_vel, e_vel) - proj_spd * proj_spd;
        double b = 2.0 * dot(r, e_vel);
        double c = dot(r, r);
        double t = norm(r) / std::max(1.0, proj_spd);
        if (std::abs(a) < 1e-6) {
            if (std::abs(b) > 1e-6 && -c / b > 0) t = -c / b;
        } else {
            double disc = b * b - 4.0 * a * c;
            if (disc >= 0) {
                double sd = std::sqrt(disc);
                double t1 = (-b - sd) / (2.0 * a), t2 = (-b + sd) / (2.0 * a);
                if (t1 > 0 && t2 > 0) t = std::min(t1, t2);
                else if (t1 > 0) t = t1;
                else if (t2 > 0) t = t2;
            }
        }
        return e_pos + e_vel * std::clamp(t, 0.0, 1.15);
    }

    warlock::Vec best_move(const warlock::Observation& obs, warlock::Vec e_pos) const {
        using namespace warlock;
        const auto& self = obs.self();
        const double ice_line = info.initial_ring * (info.map.ice_from > 0 ? info.map.ice_from : 0.62);
        const double safe_cap = obs.radius - 1.5;
        const double look_t = 0.30;

        Vec best_dir{0, 0};
        double best_score = -1e18;
        for (int k = 0; k < 17; ++k) {
            Vec dir = (k == 0) ? Vec{} : rotate({1.0, 0.0}, 2.0 * PI * (k - 1) / 16.0);
            Vec np = self.pos + dir * (RUN_V * look_t) + self.knockback * (look_t * 0.75);
            double sc = 0.0;

            double r_np = norm(np);
            if (!info.map.safe(np, obs.radius, obs.tick + 6)) {
                sc -= 220.0 + r_np * 12.0;
            } else {
                if (r_np > safe_cap) sc -= (r_np - safe_cap) * 24.0;
                // 尽量留在碎岛内部并避开冰面边缘滑行风险
                if (!info.map.islands.empty()) {
                    double best_margin = -1e9;
                    for (const auto& isl : info.map.islands) {
                        best_margin = std::max(best_margin, isl.radius - norm(np - isl.pos));
                    }
                    if (best_margin < 1.2) sc -= (1.2 - best_margin) * 28.0;
                }
                for (const auto& ice : info.map.ices) {
                    if (norm(np - ice.pos) < ice.radius) sc -= 4.5;
                }
            }

            // 保持中远距控场距离 (~8.5m) + FFA 避集火防夹击
            double d_e = norm(np - e_pos);
            sc -= std::abs(d_e - 8.5) * 1.8;
            int nearby_enemies = 0;
            for (const auto& op : obs.players) {
                if (!op.alive || op.team == self.team) continue;
                Vec op_p = op.pos + limit(op.velocity * (DT * std::max(0, obs.tick - op.sample_tick)), 2.0);
                double dop = norm(np - op_p);
                if (dop < 6.0) ++nearby_enemies;
                if (dop < 4.0) sc -= (4.0 - dop) * 3.5;
            }
            if (nearby_enemies >= 2) sc -= (nearby_enemies - 1) * 15.0;
            if (k > 0) {
                Vec to_e = unit(e_pos - self.pos);
                sc += std::abs(dir.x * (-to_e.y) + dir.y * to_e.x) * 2.2;
            }

            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team) continue;
                Vec p_now = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                double tc = physics::contact(p_now - np, pr.velocity, pr.radius + BODY_R + 0.4, 0.60);
                if (tc < INF) sc -= 90.0 / (0.15 + tc);
            }
            for (const auto& w : obs.warnings) {
                if (obs.players[w.owner].team == self.team) continue;
                if ((w.skill == METEOR || w.skill == GRAVITY) && norm(np - w.pos) < w.radius + BODY_R + 0.5) sc -= 115.0;
                else if (w.skill == LIGHTNING) {
                    double proj = std::clamp(dot(np - w.pos, w.direction), 0.0, w.range);
                    if (norm(np - (w.pos + w.direction * proj)) < w.radius + BODY_R + 0.45) sc -= 115.0;
                }
            }
            for (const auto& m : obs.mines) {
                if (obs.players[m.owner].team == self.team) continue;
                if (norm(np - m.pos) < 2.6) sc -= 80.0;
            }
            for (const auto& r : obs.runes) {
                if (!info.map.safe(r.pos, obs.radius, obs.tick + 10)) continue;
                double d_rune = norm(np - r.pos);
                sc += std::max(0.0, 20.0 - d_rune * 2.0);
            }
            if (sc > best_score) { best_score = sc; best_dir = dir; }
        }
        return best_dir;
    }

    warlock::Action decide(const warlock::Observation& obs) {
        using namespace warlock;
        const auto& self = obs.self();
        if (!self.alive) return {};

        const PlayerView* enemy = nullptr;
        double best_prio = -1e18;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            double d = norm(p.pos - self.pos);
            double prio = -d + (MAX_HP - p.hp) * 0.12 + (norm(p.pos) > info.initial_ring * 0.58 ? 3.5 : 0.0) - (p.shield_end > obs.tick ? 4.5 : 0.0);
            if (prio > best_prio) { best_prio = prio; enemy = &p; }
        }
        if (!enemy) return {};

        double lag = DT * std::max(0, obs.tick - enemy->sample_tick);
        Vec e_vel = enemy->velocity;
        Vec e_pos = enemy->pos + limit(e_vel * lag, 2.2);
        double dist = norm(e_pos - self.pos);

        auto ready = [&](int sk) {
            return self.cd_end[sk] <= obs.tick &&
                   std::find(chosen.begin(), chosen.end(), sk) != chosen.end();
        };

        Vec mv = best_move(obs, e_pos);
        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {mv, -1, {}};
        }

        // 先手寒冰箭减速，或在黑洞展开后立刻砸陨石
        if (ready(METEOR) && dist < 16.8) {
            for (const auto& f : obs.fields) {
                if (f.owner == self.seat && norm(e_pos - f.pos) < f.radius + 0.6) {
                    return {mv, METEOR, f.pos};
                }
            }
            if (enemy->slow_end > obs.tick || norm(e_pos) > info.initial_ring * 0.58) {
                return {mv, METEOR, e_pos + limit(e_vel * 0.75, 2.6)};
            }
        }
        const bool e_shielded = enemy->shield_end > obs.tick;
        if (ready(FROSTBOLT) && dist < 18.5 && !e_shielded) {
            return {mv, FROSTBOLT, solve_lead(self.pos, e_pos, e_vel, SKILLS[FROSTBOLT].speed)};
        }
        if (ready(GRAVITY) && dist < 14.5) {
            // 尽量往外推一点拉向浮冰外缘
            Vec pull_spot = e_pos + limit(e_vel * 0.45, 1.8) + unit(e_pos) * 0.9;
            return {mv, GRAVITY, pull_spot};
        }
        if (ready(METEOR) && dist < 16.5) {
            return {mv, METEOR, e_pos + limit(e_vel * 0.75, 2.4)};
        }
        if (ready(FIREBALL) && dist < 16.5 && !e_shielded) {
            return {mv, FIREBALL, solve_lead(self.pos, e_pos, e_vel, SKILLS[FIREBALL].speed)};
        }

        return {mv, -1, {}};
    }
};

WARLOCK_MAIN(Bot)
