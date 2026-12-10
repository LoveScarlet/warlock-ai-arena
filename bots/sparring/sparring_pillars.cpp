// sparring_pillars.cpp —— 熔岩柱阵（pillars）专精陪练 Bot
// 构筑：免费小火球 + 闪现(5) + 闪电链(3) + 寒冰箭(2) = 10 金币（游击穿透收割流）
// 特性：石柱视线/弹道遮挡检测 + 0.20s 延迟外推 + 闪现绕柱偷袭与躲大招 + 缩圈抢心
#include "warlock.hpp"

struct Bot {
    warlock::GameInfo info;
    warlock::Build chosen;

    warlock::Build choose_build(const warlock::GameInfo&) {
        return {warlock::TELEPORT, warlock::LIGHTNING, warlock::FROSTBOLT};
    }

    void init(const warlock::GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    static bool wall_blocks(const warlock::Map& m, warlock::Vec a, warlock::Vec b) {
        warlock::Vec d = b - a;
        double len = warlock::norm(d);
        if (len < 1e-6) return false;
        int steps = std::max(2, (int)std::ceil(len / 0.30));
        for (int i = 1; i < steps; ++i) {
            if (!m.open(a + d * ((double)i / steps), 0.22)) return true;
        }
        return false;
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
        return e_pos + e_vel * std::clamp(t, 0.0, 1.10);
    }

    warlock::Vec best_move(const warlock::Observation& obs, warlock::Vec e_pos) const {
        using namespace warlock;
        const auto& self = obs.self();
        const double shrink_margin = std::max(1.5, obs.radius - 1.5);
        const double look_t = 0.30;

        Vec best_dir{0, 0};
        double best_score = -1e18;
        for (int k = 0; k < 17; ++k) {
            Vec dir = (k == 0) ? Vec{} : rotate({1.0, 0.0}, 2.0 * PI * (k - 1) / 16.0);
            Vec np = self.pos + dir * (RUN_V * look_t) + self.knockback * (look_t * 0.65);
            double sc = 0.0;

            if (!info.map.open(np, BODY_R + 0.05)) sc -= 120.0;
            double r_np = norm(np);
            if (!info.map.safe(np, obs.radius, obs.tick + 6)) sc -= 190.0 + (r_np - obs.radius) * 35.0;
            else if (r_np > shrink_margin) sc -= (r_np - shrink_margin) * 18.0;

            // 柱阵图偏好中远距离拉扯 (~9m) + FFA 避集火防夹击
            double d_e = norm(np - e_pos);
            sc -= std::abs(d_e - 8.8) * 1.9;
            if (!wall_blocks(info.map, np, e_pos)) sc += 3.5;
            int nearby_enemies = 0;
            for (const auto& op : obs.players) {
                if (!op.alive || op.team == self.team) continue;
                Vec op_p = op.pos + limit(op.velocity * (DT * std::max(0, obs.tick - op.sample_tick)), 2.0);
                if (norm(np - op_p) < 6.0) ++nearby_enemies;
            }
            if (nearby_enemies >= 2) sc -= (nearby_enemies - 1) * 14.0;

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
                if (!info.map.safe(r.pos, obs.radius, obs.tick + 10)) continue;
                double d_rune = norm(np - r.pos);
                sc += std::max(0.0, 22.0 - d_rune * 2.2);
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
            double prio = -d + (MAX_HP - p.hp) * 0.14 + (wall_blocks(info.map, self.pos, p.pos) ? -6.0 : 3.0);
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

        // 1. 岩浆紧急闪现自救（直接闪回安全中心附近）
        if (!info.map.safe(self.pos, obs.radius, obs.tick) && ready(TELEPORT)) {
            Vec land = self.pos + limit(Vec{0, 0} - self.pos, SKILLS[TELEPORT].range);
            return {mv, TELEPORT, land};
        }
        // 躲致命陨石交闪现
        for (const auto& w : obs.warnings) {
            if (w.skill == METEOR && obs.players[w.owner].team != self.team &&
                w.fire_tick - obs.tick <= 6 && norm(self.pos - w.pos) < w.radius + BODY_R && ready(TELEPORT)) {
                Vec esc = self.pos + unit(self.pos - w.pos) * 5.0;
                if (!info.map.safe(esc, obs.radius, obs.tick)) esc = Vec{0, 0};
                return {mv, TELEPORT, esc};
            }
        }

        // 2. 寒冰箭 + 闪电链 + 小火球 远距离无视石柱/绕柱消耗（不对反射盾交弹道）
        const bool e_shielded = enemy->shield_end > obs.tick;
        if (ready(LIGHTNING) && dist < 15.5 && !wall_blocks(info.map, self.pos, e_pos)) {
            return {mv, LIGHTNING, solve_lead(self.pos, e_pos, e_vel, 32.0)};
        }
        if (ready(FROSTBOLT) && dist < 18.5 && !e_shielded && !wall_blocks(info.map, self.pos, e_pos)) {
            return {mv, FROSTBOLT, solve_lead(self.pos, e_pos, e_vel, SKILLS[FROSTBOLT].speed)};
        }
        if (ready(FIREBALL) && dist < 16.5 && !e_shielded && !wall_blocks(info.map, self.pos, e_pos)) {
            return {mv, FIREBALL, solve_lead(self.pos, e_pos, e_vel, SKILLS[FIREBALL].speed)};
        }

        return {mv, -1, {}};
    }
};

WARLOCK_MAIN(Bot)
