// bot_beta.cpp —— 稳健控场型术士 Bot（支持 -DBUILD_ID=0..5，侧重安全控距、主动对波拦截与边缘诱杀）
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
        if (id < 0) id = gi.seat % 6;
        switch (id % 6) {
            case 0: return {SHIELD, SWAP, FROSTBOLT};
            case 1: return {TELEPORT, SHOCKWAVE, FROSTBOLT};
            case 2: return {GRAVITY, METEOR, FIRE_MINE};
            case 3: return {MAGMA_ORB, RUSH, SHOCKWAVE};
            case 4: return {FIRE_BARRAGE, LIGHTNING, DRAIN};
            default: return {TELEPORT, LIGHTNING, FROSTBOLT};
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
            if (!m.open(a + d * ((double)i / steps), 0.25)) return true;
        }
        return false;
    }

    warlock::Vec center_target(warlock::Vec from, double ring) const {
        if (!info.map.islands.empty()) {
            warlock::Vec best = {0, 0};
            double best_sc = -1e9;
            for (const auto& isl : info.map.islands) {
                double sc = -warlock::norm(isl.pos - from);
                if (warlock::norm(isl.pos) > std::max(0.5, ring - 1.0)) sc -= 50.0;
                if (sc > best_sc) { best_sc = sc; best = isl.pos; }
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

        double lag = DT * std::max(0, obs.tick - enemy->sample_tick);
        Vec e_pos = enemy->pos + limit(enemy->velocity * lag, 2.0);
        double dist = norm(e_pos - self.pos);
        Vec to_e = unit(e_pos - self.pos);
        Vec side{-to_e.y, to_e.x};

        const bool self_safe = info.map.safe(self.pos, obs.radius, obs.tick);
        const bool enemy_safe = info.map.safe(e_pos, obs.radius, obs.tick);
        Vec home = center_target(self.pos, obs.radius);

        // 稳健控中心走位 + 蛇皮横移
        Vec mv{0, 0};
        if (!self_safe) {
            mv = unit(home - self.pos) * 1.5;
        } else {
            mv += unit(home - self.pos) * 0.45;
            double ideal = has(LIGHTNING) || has(MAGMA_ORB) ? 9.5 : 7.0;
            mv += to_e * std::clamp((dist - ideal) * 0.25, -0.6, 0.6);
            mv += side * (((obs.tick / 14) % 2 == 0) ? 0.9 : -0.9);
        }

        // 主动躲弹道与预警
        for (const auto& pr : obs.projectiles) {
            if (obs.players[pr.owner].team == self.team) continue;
            Vec p_est = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
            if (physics::contact(p_est - self.pos, pr.velocity - self.velocity, pr.radius + BODY_R + 0.4, 0.60) < INF) {
                Vec pv = unit(pr.velocity);
                Vec perp{-pv.y, pv.x};
                if (dot(perp, self.pos - p_est) < 0) perp = perp * -1.0;
                mv += perp * 1.8;
            }
        }
        for (const auto& w : obs.warnings) {
            if (obs.players[w.owner].team == self.team) continue;
            if ((w.skill == METEOR || w.skill == GRAVITY) && norm(self.pos - w.pos) < w.radius + BODY_R + 0.7) {
                mv += unit(self.pos - w.pos) * 2.4;
            } else if (w.skill == LIGHTNING) {
                Vec d = w.direction;
                double proj = std::clamp(dot(self.pos - w.pos, d), 0.0, w.range);
                Vec closest = w.pos + d * proj;
                if (norm(self.pos - closest) < w.radius + BODY_R + 0.6) {
                    Vec perp{-d.y, d.x};
                    if (dot(perp, self.pos - closest) < 0) perp = perp * -1.0;
                    mv += perp * 2.5;
                }
            }
        }
        mv = limit(mv, 1.0);

        // 0 前摇护盾只拦真能打中自己的高威胁弹道
        if (ready(SHIELD)) {
            for (const auto& pr : obs.projectiles) {
                if (obs.players[pr.owner].team == self.team || pr.reflected) continue;
                Vec p_est = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                if (physics::contact(p_est - self.pos, pr.velocity - self.velocity, pr.radius + 0.65, 0.30) < INF) {
                    return {mv, SHIELD, self.pos};
                }
            }
        }

        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) {
            return {mv, -1, {}};
        }

        if (!self_safe) {
            if (ready(TELEPORT)) return {mv, TELEPORT, home};
            if (ready(RUSH)) return {mv, RUSH, home};
            if (ready(SWAP) && enemy_safe && !wall_blocks(info.map, self.pos, e_pos)) {
                return {mv, SWAP, e_pos};
            }
        }

        auto lead = [&](double spd) {
            double t = std::min(1.05, dist / std::max(1.0, spd));
            return e_pos + limit(enemy->velocity * t * 0.72, 2.4);
        };

        // 主动用小火球/连发火球拦截迎面重球或换位球
        for (const auto& pr : obs.projectiles) {
            if (obs.players[pr.owner].team == self.team) continue;
            if (pr.skill == SWAP || pr.skill == MAGMA_ORB) {
                Vec p_est = pr.pos + pr.velocity * (DT * std::max(0, obs.tick - pr.sample_tick));
                if (norm(p_est - self.pos) < 10.0 && dot(pr.velocity, self.pos - p_est) > 0) {
                    if (ready(FIRE_BARRAGE)) return {mv, FIRE_BARRAGE, p_est};
                    if (ready(FIREBALL)) return {mv, FIREBALL, p_est};
                }
            }
        }

        if (ready(SHOCKWAVE) && dist < 3.0) return {mv, SHOCKWAVE, self.pos};
        if (ready(DRAIN) && self_safe && self.hp < 78 && dist > 7.0) return {Vec{0, 0}, DRAIN, self.pos};
        if (ready(GRAVITY) && dist < 14.0) return {mv, GRAVITY, lead(14.0)};
        if (ready(METEOR) && dist < 16.5) return {mv, METEOR, lead(12.0)};
        if (ready(LIGHTNING) && dist < 15.5 && !wall_blocks(info.map, self.pos, e_pos)) return {mv, LIGHTNING, lead(28.0)};
        if (ready(FROSTBOLT) && dist < 18.0 && !wall_blocks(info.map, self.pos, e_pos)) return {mv, FROSTBOLT, lead(20.0)};
        if (ready(MAGMA_ORB) && dist < 16.5 && !wall_blocks(info.map, self.pos, e_pos)) return {mv, MAGMA_ORB, lead(10.5)};
        if (ready(FIRE_BARRAGE) && dist < 12.0 && !wall_blocks(info.map, self.pos, e_pos)) return {mv, FIRE_BARRAGE, lead(16.0)};
        if (ready(FIRE_MINE) && dist < 6.8 && self_safe) return {mv, FIRE_MINE, self.pos + to_e * std::min(6.0, dist * 0.7)};
        if (ready(RUSH) && dist < 6.0 && enemy_safe && info.map.safe(self.pos + to_e * 6.4, obs.radius, obs.tick)) return {mv, RUSH, e_pos};
        if (ready(SWAP) && dist < 15.5 && (!self_safe || norm(self.pos) > obs.radius * 0.75) && !wall_blocks(info.map, self.pos, e_pos)) {
            return {mv, SWAP, lead(18.5)};
        }
        if (ready(FIREBALL) && dist < 16.5 && !wall_blocks(info.map, self.pos, e_pos)) return {mv, FIREBALL, lead(16.5)};

        return {mv, -1, {}};
    }
};

WARLOCK_MAIN(Bot)
