// sparring_caldera.cpp —— 火山口（caldera）专精陪练 Bot
// 构筑：免费小火球 + 熔岩重球(4) + 疾风冲锋(3) + 烈风推波(3) = 10 金币（强力推土机压迫流）
// 特性：0.20s 延迟外推 + 精确提前量瞄准 + 17方向候选走位打分 + 缩圈抢心 + 主动对波拦截
#include "warlock.hpp"

struct Bot {
    warlock::GameInfo info;
    warlock::Build chosen;

    warlock::Build choose_build(const warlock::GameInfo&) {
        return {warlock::MAGMA_ORB, warlock::SHOCKWAVE, warlock::FROSTBOLT};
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
                double t1 = (-b - sd) / (2.0 * a);
                double t2 = (-b + sd) / (2.0 * a);
                if (t1 > 0 && t2 > 0) t = std::min(t1, t2);
                else if (t1 > 0) t = t1;
                else if (t2 > 0) t = t2;
            }
        }
        t = std::clamp(t, 0.0, 1.15);
        return e_pos + e_vel * t;
    }

    warlock::Vec best_move(const warlock::Observation& obs, warlock::Vec e_pos, double ideal_dist) const {
        using namespace warlock;
        const auto& self = obs.self();
        const double shrink_margin = std::max(1.5, obs.radius - 1.4);
        const double look_t = 0.30;

        Vec best_dir{0, 0};
        double best_score = -1e18;

        for (int k = 0; k < 17; ++k) {
            Vec dir = (k == 0) ? Vec{} : rotate({1.0, 0.0}, 2.0 * PI * (k - 1) / 16.0);
            Vec np = self.pos + dir * (RUN_V * look_t) + self.knockback * (look_t * 0.65);
            double sc = 0.0;

            // 1. 严守缩圈安全区（越接近缩圈边界惩罚越重，促使主动抢中心）
            double r_np = norm(np);
            if (!info.map.safe(np, obs.radius, obs.tick + 6)) sc -= 180.0 + (r_np - obs.radius) * 35.0;
            else if (r_np > shrink_margin) sc -= (r_np - shrink_margin) * 18.0;

            // 2. 保持理想压迫距离 + FFA 避集火防夹击
            double d_e = norm(np - e_pos);
            sc -= std::abs(d_e - ideal_dist) * 2.2;
            int nearby_enemies = 0;
            for (const auto& op : obs.players) {
                if (!op.alive || op.team == self.team) continue;
                Vec op_p = op.pos + limit(op.velocity * (DT * std::max(0, obs.tick - op.sample_tick)), 2.0);
                double dop = norm(np - op_p);
                if (dop < 5.5) ++nearby_enemies;
                if (dop < 3.6) sc -= (3.6 - dop) * 3.5;
            }
            if (nearby_enemies >= 2) sc -= (nearby_enemies - 1) * 14.0;
            if (k > 0) {
                Vec to_e = unit(e_pos - self.pos);
                double side_comp = std::abs(dir.x * (-to_e.y) + dir.y * to_e.x);
                sc += side_comp * 2.4;
            }

            // 3. 躲避已延迟观测到的飞来弹道
            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team) continue;
                Vec p_now = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                double tc = physics::contact(p_now - np, pr.velocity, pr.radius + BODY_R + 0.35, 0.55);
                if (tc < INF) sc -= 85.0 / (0.15 + tc);
            }

            // 4. 躲避陨石 / 闪电 / 黑洞预警与场地陷阱
            for (const auto& w : obs.warnings) {
                if (obs.players[w.owner].team == self.team) continue;
                if (w.skill == METEOR || w.skill == GRAVITY) {
                    double dw = norm(np - w.pos);
                    if (dw < w.radius + BODY_R + 0.5) sc -= 110.0;
                } else if (w.skill == LIGHTNING) {
                    double proj = std::clamp(dot(np - w.pos, w.direction), 0.0, w.range);
                    double dl = norm(np - (w.pos + w.direction * proj));
                    if (dl < w.radius + BODY_R + 0.45) sc -= 110.0;
                }
            }
            for (const auto& f : obs.fields) {
                if (obs.players[f.owner].team == self.team) continue;
                if (norm(np - f.pos) < f.radius + 0.6) sc -= 45.0;
            }
            for (const auto& m : obs.mines) {
                if (obs.players[m.owner].team == self.team) continue;
                if (norm(np - m.pos) < 2.5) sc -= 75.0;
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
            double prio = -d + (MAX_HP - p.hp) * 0.12 + (info.map.safe(p.pos, obs.radius, obs.tick) ? 0.0 : 4.0) - (p.shield_end > obs.tick ? 5.0 : 0.0);
            if (prio > best_prio) { best_prio = prio; enemy = &p; }
        }
        if (!enemy) return {};

        // 0.20s 延迟外推对手当前位置与速度
        double lag = DT * std::max(0, obs.tick - enemy->sample_tick);
        Vec e_vel = enemy->velocity;
        Vec e_pos = enemy->pos + limit(e_vel * lag, 2.2);
        double dist = norm(e_pos - self.pos);

        auto ready = [&](int sk) {
            return self.cd_end[sk] <= obs.tick &&
                   std::find(chosen.begin(), chosen.end(), sk) != chosen.end();
        };

        Vec mv = best_move(obs, e_pos, 6.0);
        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {mv, -1, {}};
        }

        // 1. 掉进岩浆立刻朝安全区中心冲锋自救
        if (!info.map.safe(self.pos, obs.radius, obs.tick) && ready(RUSH)) {
            return {mv, RUSH, Vec{0, 0}};
        }

        // 2. 近身强推 + 清弹幕
        if (ready(SHOCKWAVE)) {
            bool incoming = false;
            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team) continue;
                Vec p_now = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                if (norm(p_now - self.pos) < 3.0 && dot(pr.velocity, self.pos - p_now) > 0) {
                    incoming = true; break;
                }
            }
            if (dist < 3.1 || incoming) return {mv, SHOCKWAVE, self.pos};
        }

        // 3. 主动对波拦截敌方高速威胁弹道（重球/换位）
        if (ready(FIREBALL)) {
            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team) continue;
                if (pr.skill == SWAP || pr.skill == MAGMA_ORB) {
                    Vec p_now = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                    if (norm(p_now - self.pos) < 9.0 && dot(pr.velocity, self.pos - p_now) > 0) {
                        return {mv, FIREBALL, p_now + pr.velocity * 0.15};
                    }
                }
            }
        }

        // 4. 火山口重炮压迫 + 冲锋抓破绽（绝不对开着反射盾的对手交弹道！）
        const bool e_shielded = enemy->shield_end > obs.tick;
        if (ready(MAGMA_ORB) && dist < 16.5 && !e_shielded) {
            Vec aim = solve_lead(self.pos, e_pos, e_vel, SKILLS[MAGMA_ORB].speed);
            return {mv, MAGMA_ORB, aim};
        }
        if (ready(RUSH) && dist > 2.4 && dist < 5.6 && info.map.safe(e_pos, obs.radius, obs.tick)) {
            Vec end_p = self.pos + unit(e_pos - self.pos) * 5.0;
            if (info.map.safe(end_p, obs.radius * 0.95, obs.tick)) {
                return {mv, RUSH, solve_lead(self.pos, e_pos, e_vel, SKILLS[RUSH].speed)};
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
