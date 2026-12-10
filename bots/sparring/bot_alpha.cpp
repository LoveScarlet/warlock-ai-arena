// bot_alpha.cpp —— 激进压迫型术士 Bot（支持 -DBUILD_ID=0..5 切换不同技能流派做平衡性实测）
#include "warlock.hpp"

#ifndef BUILD_ID
#define BUILD_ID -1
#endif

struct Bot {
    warlock::GameInfo info;
    warlock::Build chosen;
    int build_id = BUILD_ID;

    warlock::Build choose_build(const warlock::GameInfo& gi) {
        using namespace warlock;
        int id = build_id;
        if (id < 0) {
            if (gi.map.name == "twin_bridge") id = 1;
            else if (gi.map.name == "glacier") id = 0;
            else if (gi.map.name == "pillars") id = 4;
            else id = (gi.seat % 6);
        }
        switch (id % 6) {
            case 0: return {SHIELD, SWAP, FROSTBOLT};       // 4+4+2=10 盾反换位
            case 1: return {TELEPORT, SHOCKWAVE, FROSTBOLT}; // 5+3+2=10 闪现推波冰箭
            case 2: return {GRAVITY, METEOR, FIRE_MINE};     // 4+4+2=10 黑洞陨石魔雷
            case 3: return {MAGMA_ORB, RUSH, SHOCKWAVE};     // 4+3+3=10 重球冲锋推波
            case 4: return {FIRE_BARRAGE, LIGHTNING, DRAIN}; // 3+3+3=9  连发闪电霸体
            default: return {TELEPORT, LIGHTNING, FROSTBOLT};// 5+3+2=10 闪现闪电冰箭
        }
    }

    void init(const warlock::GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    static bool wall_blocks(const warlock::Map& m, warlock::Vec a, warlock::Vec b) {
        warlock::Vec d = b - a;
        double len = warlock::norm(d);
        if (len < 1e-6) return false;
        int steps = std::max(2, (int)std::ceil(len / 0.35));
        for (int i = 1; i < steps; ++i) {
            warlock::Vec p = a + d * ((double)i / steps);
            if (!m.open(p, 0.25)) return true;
        }
        return false;
    }

    warlock::Vec find_safe_spot(warlock::Vec from, double ring, int tick) const {
        if (!info.map.islands.empty()) {
            warlock::Vec best = {0, 0};
            double best_score = -1e9;
            for (const auto& isl : info.map.islands) {
                double sc = -warlock::norm(isl.pos - from);
                if (warlock::norm(isl.pos) > std::max(0.5, ring - 1.0)) sc -= 50.0;
                if (sc > best_score) { best_score = sc; best = isl.pos; }
            }
            return best;
        }
        return {0, 0};
    }

    warlock::Action decide(const warlock::Observation& obs) {
        using namespace warlock;
        const auto& self = obs.self();
        if (!self.alive) return {};

        const PlayerView* enemy = nullptr;
        double best_d = 1e18;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            double d = norm(p.pos - self.pos);
            if (d < best_d) { best_d = d; enemy = &p; }
        }
        if (!enemy) return {};

        auto has = [&](int sk) {
            return std::find(chosen.begin(), chosen.end(), sk) != chosen.end();
        };
        auto ready = [&](int sk) {
            return has(sk) && self.cd_end[sk] <= obs.tick;
        };

        // 0.20s 延迟外推对手当前位置
        double lag = DT * std::max(0, obs.tick - enemy->sample_tick);
        Vec e_pos = enemy->pos + limit(enemy->velocity * lag, 2.0);
        double dist = norm(e_pos - self.pos);
        Vec to_e = unit(e_pos - self.pos);
        Vec side{-to_e.y, to_e.x};

        const bool self_safe = info.map.safe(self.pos, obs.radius, obs.tick);
        const bool enemy_safe = info.map.safe(e_pos, obs.radius, obs.tick);
        Vec safe_home = find_safe_spot(self.pos, obs.radius, obs.tick);

        // 1. 走位：安全区保底 + 躲预警 + 躲高速弹道 + 压迫角
        Vec move_vec{0, 0};
        if (!self_safe || (info.map.islands.empty() && norm(self.pos) > obs.radius * 0.80)) {
            move_vec = unit(safe_home - self.pos) * 1.4;
        } else {
            double pref = has(SHOCKWAVE) || has(RUSH) ? 4.8 : 7.5;
            double radial = std::clamp((dist - pref) * 0.35, -0.75, 0.85);
            double strafe = ((obs.tick / 18) % 2 == 0) ? 0.85 : -0.85;
            move_vec = to_e * radial + side * strafe;
            // 不往场外踩
            Vec probe = self.pos + unit(move_vec) * 1.2;
            if (!info.map.safe(probe, obs.radius, obs.tick)) {
                move_vec += unit(safe_home - self.pos) * 1.3;
            }
        }

        // 躲避来袭弹道与陨石/闪电/黑洞预警
        for (const auto& pr : obs.projectiles) {
            if (obs.players[pr.owner].team == self.team) continue;
            Vec p_est = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
            double tc = physics::contact(p_est - self.pos, pr.velocity - self.velocity, pr.radius + BODY_R + 0.35, 0.55);
            if (tc < INF) {
                Vec pv = unit(pr.velocity);
                Vec perp{-pv.y, pv.x};
                if (dot(perp, self.pos - p_est) < 0) perp = perp * -1.0;
                move_vec += perp * 1.6;
            }
        }
        for (const auto& w : obs.warnings) {
            if (obs.players[w.owner].team == self.team) continue;
            if (w.skill == METEOR || w.skill == GRAVITY) {
                if (norm(self.pos - w.pos) < w.radius + BODY_R + 0.6) {
                    move_vec += unit(self.pos - w.pos) * 2.2;
                }
            } else if (w.skill == LIGHTNING) {
                Vec d = w.direction;
                double proj = std::clamp(dot(self.pos - w.pos, d), 0.0, w.range);
                Vec closest = w.pos + d * proj;
                if (norm(self.pos - closest) < w.radius + BODY_R + 0.5) {
                    Vec perp{-d.y, d.x};
                    if (dot(perp, self.pos - closest) < 0) perp = perp * -1.0;
                    move_vec += perp * 2.4;
                }
            }
        }
        // 避开岩柱卡死
        for (const auto& wal : info.map.walls) {
            double dw = norm(self.pos - wal.pos);
            if (dw < wal.radius + BODY_R + 0.65) {
                move_vec += unit(self.pos - wal.pos) * 1.5;
            }
        }
        move_vec = limit(move_vec, 1.0);

        // 2. 0 前摇极限反射护盾（豁免 GCD）
        if (ready(SHIELD)) {
            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team || pr.reflected) continue;
                Vec p_est = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                double tc = physics::contact(p_est - self.pos, pr.velocity - self.velocity, pr.radius + 0.65, 0.35);
                if (tc < INF) {
                    return {move_vec, SHIELD, self.pos};
                }
            }
        }

        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {move_vec, -1, {}};
        }

        // 3. 岩浆紧急自救
        if (!self_safe) {
            if (ready(TELEPORT)) return {move_vec, TELEPORT, safe_home};
            if (ready(RUSH)) return {move_vec, RUSH, safe_home};
            if (ready(SWAP) && enemy_safe && !wall_blocks(info.map, self.pos, e_pos)) {
                Vec aim_sw = e_pos + limit(enemy->velocity * (dist / 18.5), 1.8);
                return {move_vec, SWAP, aim_sw};
            }
        }

        // 躲致命陨石交闪现
        for (const auto& w : obs.warnings) {
            if (w.skill == METEOR && obs.players[w.owner].team != self.team &&
                w.fire_tick - obs.tick <= 6 && norm(self.pos - w.pos) < w.radius + BODY_R) {
                if (ready(TELEPORT)) {
                    Vec escape = self.pos + unit(self.pos - w.pos) * 5.0;
                    if (!info.map.safe(escape, obs.radius, obs.tick)) escape = safe_home;
                    return {move_vec, TELEPORT, escape};
                }
            }
        }

        // 4. 进攻与对波决策
        auto lead = [&](double spd) {
            double t = std::min(1.1, dist / std::max(1.0, spd));
            return e_pos + limit(enemy->velocity * t * 0.78, 2.5);
        };

        // 近身推波：震飞敌人或清近身强弹
        if (ready(SHOCKWAVE)) {
            bool danger_proj = false;
            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team) continue;
                Vec p_est = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                if (norm(p_est - self.pos) < 2.9 && pr.power >= 2) { danger_proj = true; break; }
            }
            if (dist < 3.0 || danger_proj) return {move_vec, SHOCKWAVE, self.pos};
        }

        // 黑洞 + 陨石连招
        if (ready(GRAVITY) && dist < 14.0) {
            Vec ga = lead(14.0);
            return {move_vec, GRAVITY, ga};
        }
        if (ready(METEOR) && dist < 16.5) {
            // 若黑洞正在吸人，直接砸黑洞中心
            for (const auto& f : obs.fields) {
                if (norm(e_pos - f.pos) < f.radius + 0.5) return {move_vec, METEOR, f.pos};
            }
            return {move_vec, METEOR, lead(12.0)};
        }

        // 闪电链斩杀 / 破盾
        if (ready(LIGHTNING) && dist < 15.5 && !wall_blocks(info.map, self.pos, e_pos)) {
            if (enemy->hp <= 30 || enemy->shield_end > obs.tick || !enemy_safe || dist < 11.0) {
                return {move_vec, LIGHTNING, lead(28.0)};
            }
        }

        // 魔雷：放在对手冲锋/走位路径上
        if (ready(FIRE_MINE) && dist < 6.8 && self_safe) {
            Vec mine_p = self.pos + to_e * std::min(6.5, dist * 0.75);
            if (info.map.safe(mine_p, obs.radius, obs.tick)) return {move_vec, FIRE_MINE, mine_p};
        }

        // 重球（趁对手盾 CD 或安全对波）
        if (ready(MAGMA_ORB) && dist < 16.5 && !wall_blocks(info.map, self.pos, e_pos)) {
            if (enemy->shield_end <= obs.tick) return {move_vec, MAGMA_ORB, lead(10.5)};
        }

        // 连发火球
        if (ready(FIRE_BARRAGE) && dist < 12.0 && !wall_blocks(info.map, self.pos, e_pos)) {
            return {move_vec, FIRE_BARRAGE, lead(16.0)};
        }

        // 冲锋撞人
        if (ready(RUSH) && dist > 2.2 && dist < 6.2 && enemy_safe && !wall_blocks(info.map, self.pos, e_pos)) {
            Vec end_p = self.pos + to_e * 6.4;
            if (info.map.safe(end_p, obs.radius, obs.tick)) return {move_vec, RUSH, e_pos};
        }

        // 寒冰箭减速留人
        if (ready(FROSTBOLT) && dist < 18.0 && !wall_blocks(info.map, self.pos, e_pos)) {
            return {move_vec, FROSTBOLT, lead(20.0)};
        }

        // 圣光霸体（安全时回血抗推）
        if (ready(DRAIN) && self_safe && self.hp < 82 && dist > 6.5) {
            return {Vec{0, 0}, DRAIN, self.pos};
        }

        // 换位：自己在边缘或靠近岩浆时阴人
        if (ready(SWAP) && dist < 16.5 && !wall_blocks(info.map, self.pos, e_pos)) {
            double edge_ratio = norm(self.pos) / std::max(1.0, obs.radius);
            if (!self_safe || edge_ratio > 0.78) {
                return {move_vec, SWAP, lead(18.5)};
            }
        }

        // 免费小火球
        if (ready(FIREBALL) && dist < 16.5 && !wall_blocks(info.map, self.pos, e_pos)) {
            return {move_vec, FIREBALL, lead(16.5)};
        }

        return {move_vec, -1, {}};
    }
};

WARLOCK_MAIN(Bot)
