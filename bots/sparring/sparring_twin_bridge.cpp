// sparring_twin_bridge.cpp —— 双岛断桥（twin_bridge）专精陪练 Bot
// 构筑：免费小火球 + 反射护盾(4) + 移形换位(4) + 寒冰箭(2) = 10 金币（断桥盾反阴人流）
// 特性：感知 bridge_until 断桥倒计时提前占岛 + 0.20s 延迟外推 + 0 前摇极限盾反 + 跨峡换位
#include "warlock.hpp"

struct Bot {
    warlock::GameInfo info;
    warlock::Build chosen;

    warlock::Build choose_build(const warlock::GameInfo&) {
        return {warlock::SHIELD, warlock::SWAP, warlock::FROSTBOLT};
    }

    void init(const warlock::GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    static warlock::Vec solve_lead(warlock::Vec self_pos, warlock::Vec e_pos, warlock::Vec e_vel, double proj_spd) {
        using namespace warlock;
        Vec r = e_pos - self_pos;
        double a = dot(e_vel, e_vel) - proj_spd * proj_spd;
        double b = 2.0 * dot(r, e_vel), c = dot(r, r);
        double t = norm(r) / std::max(1.0, proj_spd);
        if (std::abs(a) < 1e-6) { if (std::abs(b) > 1e-6 && -c / b > 0) t = -c / b; }
        else {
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

    warlock::Vec nearest_island_anchor(warlock::Vec p, double ring) const {
        if (info.map.islands.empty()) return {0, 0};
        warlock::Vec best = info.map.islands[0].pos;
        double best_sc = -1e9;
        for (const auto& isl : info.map.islands) {
            // 优先选距离自己近且尚未被缩圈吞没的岛屿靠内侧点
            warlock::Vec inner = isl.pos * std::min(1.0, std::max(0.1, (ring - 1.5) / std::max(1.0, warlock::norm(isl.pos))));
            double sc = -warlock::norm(inner - p);
            if (sc > best_sc) { best_sc = sc; best = inner; }
        }
        return best;
    }

    warlock::Vec best_move(const warlock::Observation& obs, warlock::Vec e_pos) const {
        using namespace warlock;
        const auto& self = obs.self();
        Vec anchor = nearest_island_anchor(self.pos, obs.radius);
        // 断桥前 4 秒避免站在桥面中央
        bool bridge_closing = obs.bridge_active && info.map.bridge_until > 0 && (info.map.bridge_until - obs.tick <= 80);
        const double look_t = 0.30;

        Vec best_dir{0, 0};
        double best_score = -1e18;
        for (int k = 0; k < 17; ++k) {
            Vec dir = (k == 0) ? Vec{} : rotate({1.0, 0.0}, 2.0 * PI * (k - 1) / 16.0);
            Vec np = self.pos + dir * (RUN_V * look_t) + self.knockback * (look_t * 0.65);
            double sc = 0.0;

            int check_tick = bridge_closing ? std::max(obs.tick + 6, info.map.bridge_until) : obs.tick + 6;
            if (!info.map.safe(np, obs.radius, check_tick)) sc -= 190.0 + norm(np - anchor) * 20.0;
            else sc -= norm(np - anchor) * 2.5;

            // 略微靠向对方同侧岛边对射 + FFA 避集火防夹击
            int nearby_enemies = 0;
            for (const auto& op : obs.players) {
                if (!op.alive || op.team == self.team) continue;
                Vec op_p = op.pos + limit(op.velocity * (DT * std::max(0, obs.tick - op.sample_tick)), 2.0);
                if (norm(np - op_p) < 5.5) ++nearby_enemies;
            }
            if (nearby_enemies >= 2) sc -= (nearby_enemies - 1) * 14.0;
            if (k > 0) {
                Vec to_e = unit(e_pos - self.pos);
                sc += std::abs(dir.x * (-to_e.y) + dir.y * to_e.x) * 2.5;
            }

            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team) continue;
                Vec p_now = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                double tc = physics::contact(p_now - np, pr.velocity, pr.radius + BODY_R + 0.35, 0.55);
                if (tc < INF) sc -= 85.0 / (0.15 + tc);
            }
            for (const auto& w : obs.warnings) {
                if (obs.players[w.owner].team == self.team) continue;
                if ((w.skill == METEOR || w.skill == GRAVITY) && norm(np - w.pos) < w.radius + BODY_R + 0.5) sc -= 110.0;
                else if (w.skill == LIGHTNING) {
                    double proj = std::clamp(dot(np - w.pos, w.direction), 0.0, w.range);
                    if (norm(np - (w.pos + w.direction * proj)) < w.radius + BODY_R + 0.45) sc -= 110.0;
                }
            }
            for (const auto& m : obs.mines) {
                if (obs.players[m.owner].team == self.team) continue;
                if (norm(np - m.pos) < 2.6) sc -= 80.0;
            }
            for (const auto& r : obs.runes) {
                if (!info.map.safe(r.pos, obs.radius, obs.tick + 12)) continue;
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
            double prio = -d + (MAX_HP - p.hp) * 0.12 + (info.map.safe(p.pos, obs.radius, obs.tick) ? 0.0 : -4.0);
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

        // 0 前摇极限反射护盾（豁免 GCD）：覆盖 0.2s 视觉延迟下的高速弹道与换位
        if (ready(SHIELD)) {
            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team || pr.reflected) continue;
                Vec p_now = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                if (physics::contact(p_now - self.pos, pr.velocity - self.velocity, pr.radius + 0.85, 0.48) < INF) {
                    return {mv, SHIELD, self.pos};
                }
            }
        }

        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {mv, -1, {}};
        }

        const bool self_safe = info.map.safe(self.pos, obs.radius, obs.tick);
        const bool enemy_safe = info.map.safe(e_pos, obs.radius, obs.tick);
        const bool e_shielded = enemy->shield_end > obs.tick;

        // 自己落水、断桥后抢岛、或自己站在外缘/对方站在岛心时，主动换位抢位或拉人！
        bool self_near_edge = norm(self.pos - nearest_island_anchor(self.pos, obs.radius)) > 3.2;
        if (ready(SWAP) && dist < 17.5 && !e_shielded && (!self_safe || !obs.bridge_active || self_near_edge)) {
            if (enemy_safe) {
                return {mv, SWAP, solve_lead(self.pos, e_pos, e_vel, SKILLS[SWAP].speed)};
            }
        }
        if (ready(FROSTBOLT) && dist < 18.5 && !e_shielded) {
            return {mv, FROSTBOLT, solve_lead(self.pos, e_pos, e_vel, SKILLS[FROSTBOLT].speed)};
        }
        if (ready(FIREBALL) && dist < 16.5 && !e_shielded) {
            return {mv, FIREBALL, solve_lead(self.pos, e_pos, e_vel, SKILLS[FIREBALL].speed)};
        }

        return {mv, -1, {}};
    }
};

WARLOCK_MAIN(Bot)
