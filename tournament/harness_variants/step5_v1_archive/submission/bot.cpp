#include "warlock.hpp"

struct Bot {
    warlock::GameInfo info;
    warlock::Build chosen;
    double lead_factor = .68;

    warlock::Build choose_build(const warlock::GameInfo&) {
        using namespace warlock;
        // Fixed for every mode, map and seat. Fireball is granted separately.
        return {BOOMERANG, MAGMA_ORB, TELEPORT};
    }

    void init(const warlock::GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    bool has(int s) const {
        return std::find(chosen.begin(), chosen.end(), s) != chosen.end();
    }

    warlock::Vec predicted(const warlock::PlayerView& p, int tick) const {
        const double dt = std::max(0, tick - p.sample_tick) * warlock::DT;
        return p.pos + p.velocity * dt;
    }

    bool line_clear(warlock::Vec from, warlock::Vec to, double radius) const {
        using namespace warlock;
        const Vec d = to - from;
        const double length = norm(d);
        if (length < EPS) return true;
        const auto hits = physics::walls(info.map, from, unit(d), radius, length);
        return hits.empty();
    }

    warlock::Vec refuge(double radius, warlock::Vec near) const {
        using namespace warlock;
        if (info.map.islands.empty()) return {};
        Vec best = near;
        double best_score = INF;
        const Circle* current = nullptr;
        for (const auto& a : info.map.islands)
            if (norm2(near - a.pos) <= (a.radius + .1) * (a.radius + .1)) current = &a;
        for (const auto& a : info.map.islands) {
            const double clearance = a.radius - BODY_R - .25;
            const double dist = norm(a.pos - near);
            const double edge = norm(a.pos);
            const double future = std::max(0.0, edge + clearance - radius);
            double score = dist + future * 8.0 - clearance * .08;
            if (current && current != &a && future < .1) score += 5.0;
            if (score < best_score) { best_score = score; best = a.pos; }
        }
        const Vec offset = best - near;
        if (norm(offset) > std::max(0.0, radius - .5))
            best = near + unit(offset) * std::max(0.0, radius - .6);
        return best;
    }

    warlock::Vec intercept(warlock::Vec from, const warlock::PlayerView& e, int now,
                           double speed, double delay, double radius) {
        using namespace warlock;
        Vec aim = predicted(e, now);
        for (int k = 0; k < 3; ++k) {
            const double age = (now - e.sample_tick) * DT;
            const double travel = norm(aim - from) / speed;
            // Opponent inputs can reverse between delayed samples; a short robust lead
            // beats extrapolating the full projectile flight time.
            const double t = age * .55 + delay + travel * lead_factor;
            aim = e.pos + limit(e.velocity * t, 2.1);
        }
        // Projectile radius and frost's contact explosion allow a slightly softer lead.
        if (radius > .3) aim = aim - limit(e.velocity * delay, .35);
        return aim;
    }

    warlock::Vec navigate(warlock::Vec desired, const warlock::Observation& obs,
                          warlock::Vec goal) const {
        using namespace warlock;
        const auto& self = obs.self();
        if (norm2(desired) < EPS) desired = unit(goal - self.pos);
        if (norm2(desired) < EPS) return {};
        desired = unit(desired);
        const Circle* island = nullptr;
        for (const auto& a : info.map.islands) {
            if (norm2(self.pos - a.pos) <= (a.radius + .05) * (a.radius + .05)) {
                island = &a;
                break;
            }
        }
        const bool threatened = island && norm(island->pos) + island->radius > obs.radius + 1.0;
        const bool transfer = threatened && info.map.islands.size() > 2;
        Vec best = unit(island ? island->pos - self.pos : goal - self.pos);
        double best_score = -INF;
        for (int k = 0; k < 32; ++k) {
            const double angle = 2.0 * PI * k / 32.0;
            const Vec d{std::cos(angle), std::sin(angle)};
            const Vec p1 = self.pos + d * 2.2;
            const Vec p2 = self.pos + d * 4.2;
            if (!info.map.open(p1) || !info.map.open(self.pos + d * .8)) continue;
            double score = dot(d, desired) * 4.0 + dot(d, unit(goal - self.pos)) * .7;
            if (!info.map.safe(p1, obs.radius + .15, obs.tick + 5)) score -= 45;
            if (!info.map.safe(p2, obs.radius + .3, obs.tick + 9)) score -= 16;
            if (island && !transfer) {
                if (norm2(p1 - island->pos) > (island->radius - .15) * (island->radius - .15)) score -= 80;
                if (norm2(p2 - island->pos) > (island->radius - .15) * (island->radius - .15)) score -= 25;
            }
            if (transfer && norm2(p2) > (obs.radius - .4) * (obs.radius - .4)) score -= 35;
            if (score > best_score) { best_score = score; best = d; }
        }
        return best;
    }

    warlock::Action decide(const warlock::Observation& obs) {
        using namespace warlock;
        const auto& self = obs.self();
        Action out;
        if (!self.alive) return out;
        const int now = obs.tick;
        const PlayerView* enemy = nullptr;
        double best_score = INF;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            const Vec q = predicted(p, now);
            const double d = norm(q - self.pos);
            const double finish_weight = .025;
            const double score = d - (MAX_HP - p.hp) * finish_weight +
                                 (p.shield_end > p.sample_tick + 4 ? 3.0 : 0.0);
            if (score < best_score) { best_score = score; enemy = &p; }
        }
        bool enemy_mobile = false;
        if (enemy) {
            for (int s : info.builds.at(enemy->seat)) {
                if (s == TELEPORT || s == RUSH || s == WIND_STEP || s == SWAP) enemy_mobile = true;
            }
        }
        const bool open_map = info.map.walls.empty() && info.map.islands.empty();
        lead_factor = (enemy_mobile && open_map) ? .95 : .68;
        const double kite_dist = info.mode == 1 ? 7.4 : 6.2;
        const bool safe_now = info.map.safe(self.pos, obs.radius, now);
        const Vec future_pos = self.pos + limit(self.velocity * .45 + self.knockback * .35, 5.0);
        const bool safe_soon = info.map.safe(future_pos, obs.radius + .15, now + 9);
        Vec goal = refuge(obs.radius, self.pos);
        // Runes are deliberately secondary to ring safety and projectile dodging.

        // Anticipate the shrinking ring and plan a legal route before actually entering lava.
        if (!safe_now || !safe_soon || norm(self.pos) > obs.radius * .82) {
            if (norm(goal - self.pos) > .25) out.move = unit(goal - self.pos);
        }

        if (enemy) {
            Vec epos = predicted(*enemy, now);
            Vec to_e = unit(epos - self.pos);
            const double dist = norm(epos - self.pos);
            Vec side{-to_e.y, to_e.x};
            const double phase = std::sin(now * .071 + self.seat * 1.73);
            const double weave = phase * .78;
            Vec combat;
            if (dist > kite_dist) combat = to_e * .95 + side * weave * .45;
            else if (dist < 4.6) combat = to_e * -.92 + side * weave * .72;
            else combat = side * (.72 + .22 * phase);
            if (!line_clear(self.pos, epos, BODY_R)) {
                // Magma ignores terrain; circle toward a firing lane rather than feeding a wall.
                combat = side * (phase > 0 ? 1.0 : -1.0) + to_e * .22;
            }
            const double edge = norm(self.pos);
            if (edge > obs.radius * .70) {
                // Never trade an outer-ring position for a few points of pressure.
                out.move = unit(goal - self.pos);
                if (norm2(out.move) < EPS) out.move = unit(self.pos) * -1.0;
            } else {
                out.move = limit(combat, 1.0);
            }

            // Dodge visible hostile projectiles using their stale position corrected to now.
            Vec avoid{};
            for (const auto& s : obs.projectiles) {
                if (s.owner == self.seat || obs.players[s.owner].team == self.team) continue;
                const Vec p = s.pos + s.velocity * ((now - s.sample_tick) * DT);
                const Vec rel = p - self.pos;
                const Vec rv = s.velocity - self.velocity;
                const double vv = norm2(rv);
                if (vv < EPS) continue;
                const double t = std::clamp(-dot(rel, rv) / vv, 0.0, .70);
                const Vec closest = rel + rv * t;
                const double threat = s.radius + BODY_R + .16;
                if (norm(closest) < threat && t < .67) {
                    const Vec lateral = unit(Vec{-rv.y, rv.x});
                    const double sign = dot(closest, lateral) >= 0 ? -1.0 : 1.0;
                    avoid += lateral * sign * (1.25 - t) * 1.8;
                    avoid = avoid - unit(rv) * .35;
                }
            }
            // Meteor warnings appear late; commit to a lateral escape immediately.
            for (const auto& w : obs.warnings) {
                if (w.owner == self.seat || obs.players[w.owner].team == self.team) continue;
                const Vec d = self.pos - w.pos;
                if (norm(d) < w.radius + BODY_R + .35 && w.fire_tick - now < 14)
                    avoid += unit(d) * 2.2;
            }
            // Stay out of hostile gravity fields and unarmed hostile mines.
            for (const auto& f : obs.fields) {
                if (f.owner == self.seat || obs.players[f.owner].team == self.team) continue;
                const Vec d = self.pos - f.pos;
                if (norm(d) < f.radius + BODY_R + .5) avoid += unit(d) * 1.4;
            }
            for (const auto& m : obs.mines) {
                if (m.owner == self.seat || obs.players[m.owner].team == self.team) continue;
                const double fuse = m.detonate_at >= 0 ? m.detonate_at - now : 99;
                if (norm(self.pos - m.pos) < 4.0 && fuse < 18) avoid += unit(self.pos - m.pos) * 1.7;
            }
            if (norm2(avoid) > EPS) out.move = limit(out.move + avoid, 1.0);
            if (has(BOOMERANG)) {
                for (const auto& s : obs.projectiles) {
                    if (s.owner != self.seat || s.skill != BOOMERANG) continue;
                    const Vec p = s.pos + s.velocity * ((now - s.sample_tick) * DT);
                    if (dot(s.velocity, self.pos - p) > 0 && norm(p - self.pos) < 12.0)
                        out.move = limit(out.move + unit(p - self.pos) * 1.25, 1.0);
                }
            }
            out.move = navigate(out.move, obs, goal);

            const bool can_cast = self.gcd_end <= now && self.cast < 0 && self.rush_end <= now;
            const auto ready = [&](int s) { return has(s) && self.cd_end[s] <= now; };
            // Emergency blink uses the same safe route as normal movement.
            if ((!safe_now || norm(self.pos) > obs.radius - (info.mode == 1 ? 3.2 : 2.2) ||
                 (self.hp < 45 && !safe_soon)) && ready(TELEPORT)) {
                Vec dest = goal;
                if (norm(dest - self.pos) < .5) dest = self.pos + unit(goal - self.pos) * SKILLS[TELEPORT].range;
                const Vec landing = physics::blink_landing(info.map, self.pos, dest, SKILLS[TELEPORT].range);
                if (info.map.safe(landing, obs.radius - .25, now + 8) && norm(landing - self.pos) > .8)
                    return {out.move, TELEPORT, dest};
            }
            if (safe_now && self.hp > 45 && enemy->hp < 65 && dist > 7.5 && ready(TELEPORT)) {
                Vec dest = epos - to_e * 4.2;
                const Vec landing = physics::blink_landing(info.map, self.pos, dest, SKILLS[TELEPORT].range);
                if (norm(landing - epos) < 6.0 && info.map.safe(landing, obs.radius - .5, now + 10))
                    return {out.move, TELEPORT, dest};
            }
            if (ready(SHIELD)) {
                bool danger = false;
                for (const auto& s : obs.projectiles) {
                    if (s.owner == self.seat || obs.players[s.owner].team == self.team) continue;
                    const Vec p = s.pos + s.velocity * ((now - s.sample_tick) * DT);
                    if (physics::contact(p - self.pos, s.velocity - self.velocity,
                                         s.radius + SKILLS[SHIELD].radius, .32) < INF) danger = true;
                }
                if (danger || (dist < 3.2 && self.hp < 110))
                    return {out.move, SHIELD, self.pos};
            }
            if (ready(SWAP) && dist < 18.0 &&
                ((!safe_now || norm(self.pos) > obs.radius - 2.4) &&
                 info.map.safe(epos, obs.radius - .5, now + 5)))
                return {out.move, SWAP, intercept(self.pos, *enemy, now, SKILLS[SWAP].speed,
                                                 SKILLS[SWAP].windup * DT, .32)};
            if ((!safe_now || norm(self.pos) > obs.radius - 1.8) && ready(WIND_STEP))
                return {out.move, WIND_STEP, goal};
            if ((!safe_now || norm(self.pos) > obs.radius - 1.8) && ready(RUSH))
                return {out.move, RUSH, goal};
            if (!can_cast) return out;

            const auto fire_origin = [&](int s) {
                const double delay = SKILLS[s].windup * DT;
                return self.pos + (self.velocity - self.knockback) * (.5 * delay) +
                       self.knockback * delay;
            };
            const bool slowed = enemy->slow_end > enemy->sample_tick;
            const auto projectile_aim = [&](int s) {
                const Vec origin = fire_origin(s);
                if (SKILLS[s].speed <= EPS) return epos + limit(enemy->velocity * .25, 1.4);
                return intercept(origin, *enemy, now, SKILLS[s].speed,
                                 SKILLS[s].windup * DT, SKILLS[s].radius);
            };
            const auto shoot = [&](int s, double range, bool ignore_walls = false) {
                if (!ready(s) || dist > range) return false;
                Vec aim = projectile_aim(s);
                if (!ignore_walls && !line_clear(self.pos, aim, SKILLS[s].radius)) return false;
                out.skill = s;
                out.target = aim;
                return true;
            };
            if (ready(DRAIN) && self.hp < 105 && safe_now && dist > 7 &&
                self.cd_end[DRAIN] <= now)
                return {Vec{}, DRAIN, self.pos};
            if (ready(FROSTBOLT) && dist < 19.0 && (!slowed || dist < 5.0) && shoot(FROSTBOLT, 19.0)) return out;
            if (ready(METEOR) && dist < 17.0) {
                const Vec aim = epos + limit(enemy->velocity * .48, 2.5);
                return {out.move, METEOR, aim};
            }
            if (ready(GRAVITY) && dist < 15.0) {
                const Vec aim = epos + limit(enemy->velocity * .22, 1.4);
                return {out.move, GRAVITY, aim};
            }
            if (ready(LIGHTNING) && dist < 16.0) {
                Vec aim = epos + limit(enemy->velocity * .38, 2.2);
                if (line_clear(self.pos, aim, SKILLS[LIGHTNING].radius))
                    return {out.move, LIGHTNING, aim};
            }
            if (ready(HOOK) && dist < 16.0 && shoot(HOOK, 16.0)) return out;
            if (ready(SHOCKWAVE) && dist < 3.0) return {out.move, SHOCKWAVE, self.pos};
            if (ready(FIRE_BARRAGE) && dist < 9.2 && shoot(FIRE_BARRAGE, 9.2)) return out;
            if (ready(FIRE_MINE) && dist < 7.0) {
                const Vec aim = epos + limit(enemy->velocity * .25, 1.2);
                if (info.map.open(aim, 0)) return {out.move, FIRE_MINE, aim};
            }
            if (ready(MAGMA_ORB) && dist < 18.0 && shoot(MAGMA_ORB, 18.0, true)) return out;
            if (ready(BOOMERANG) && dist < 11.5 && shoot(BOOMERANG, 11.5)) return out;
            if (ready(ARCANE_LANCE) && dist < 12.0 && shoot(ARCANE_LANCE, 12.0)) return out;
            if (ready(SWAP) && dist < 5.0) return {out.move, SWAP, epos};
            if (ready(FIREBALL) && dist < 17.0 && shoot(FIREBALL, 17.0)) return out;
        }
        return out;
    }
};

WARLOCK_MAIN(Bot)
