#include "warlock.hpp"

using namespace warlock;

#ifndef BOT_DUEL_RANGE
#define BOT_DUEL_RANGE 5.5
#endif
#ifndef BOT_FFA_RANGE
#define BOT_FFA_RANGE 10.5
#endif
#ifndef BOT_ORBIT
#define BOT_ORBIT .65
#endif
#ifndef BOT_FFA_ORBIT
#define BOT_FFA_ORBIT .65
#endif
#ifndef BOT_THREAT_DUEL
#define BOT_THREAT_DUEL 34.0
#endif
#ifndef BOT_THREAT_FFA
#define BOT_THREAT_FFA 28.0
#endif
#ifndef BOT_SHIELD_SOON
#define BOT_SHIELD_SOON .30
#endif
#ifndef BOT_RUSH_THREAT
#define BOT_RUSH_THREAT 52.0
#endif
#ifndef BOT_FFA_RUSH_THREAT
#define BOT_FFA_RUSH_THREAT 30.0
#endif
#ifndef BOT_SEPARATE
#define BOT_SEPARATE 7.0
#endif
#ifndef BOT_SEPARATE_W
#define BOT_SEPARATE_W 4.0
#endif
#ifndef BOT_CROSSFIRE_W
#define BOT_CROSSFIRE_W 3.0
#endif

struct Bot {
    GameInfo info;
    Build chosen;
    std::array<Vec, MAX_PLAYERS> last_pos{};
    std::array<int, MAX_PLAYERS> last_seen{};
    std::array<Vec, MAX_PLAYERS> track_vel{};

    bool has(int s) const {
        return std::find(chosen.begin(), chosen.end(), s) != chosen.end();
    }

    bool strict_safe(Vec p, double ring, int tick, double margin = .55) const {
        if (!info.map.open(p)) return false;
        if (norm2(p) > std::max(0.0, ring - margin) * std::max(0.0, ring - margin) + EPS)
            return false;
        if (info.map.islands.empty()) return true;
        if (tick < info.map.bridge_until &&
            std::abs(p.x) <= info.map.bridge_length - margin &&
            std::abs(p.y) <= info.map.bridge_width - margin) return true;
        for (const auto& c : info.map.islands)
            if (norm2(p - c.pos) <= std::max(0.0, c.radius - margin) *
                                    std::max(0.0, c.radius - margin) + EPS) return true;
        return false;
    }

    Vec nearest_safe(Vec p, double ring, int tick, double margin = 1.6) const {
        const double r = std::max(0.0, ring - margin - .15);
        if (info.map.islands.empty()) return Vec{};
        Vec best = Vec{};
        double best_score = INF;
        auto consider = [&](Vec q) {
            if (!strict_safe(q, ring, tick, margin)) return;
            const double score = norm2(q - p) + .025 * norm2(q);
            if (score < best_score) { best_score = score; best = q; }
        };
        if (strict_safe(p, ring, tick, margin)) consider(p);
        consider(Vec{});
        for (const auto& c : info.map.islands) {
            consider(c.pos);
            if (norm2(c.pos) > EPS) consider(unit(c.pos) * r);
            const Vec d = p - c.pos;
            if (norm2(d) > EPS) consider(c.pos + unit(d) * std::max(0.0, c.radius - margin - .05));
            const double dc = norm(c.pos), cr = c.radius - margin - .05;
            if (dc > EPS && r > EPS) {
                const double x = (dc * dc + r * r - cr * cr) / (2 * dc);
                const double h2 = r * r - x * x;
                if (h2 >= -EPS) {
                    const Vec u = unit(c.pos), n{-u.y, u.x};
                    const double h = std::sqrt(std::max(0.0, h2));
                    consider(u * x + n * h);
                    consider(u * x - n * h);
                }
            }
            for (int i = 0; i < 48; ++i) {
                const double a = 2 * PI * i / 48;
                consider(c.pos + Vec{std::cos(a), std::sin(a)} * cr);
            }
        }
        for (int i = 0; i < 96; ++i) {
            const double a = 2 * PI * i / 96;
            consider(Vec{std::cos(a), std::sin(a)} * r);
        }
        if (tick < info.map.bridge_until) {
            const double l = info.map.bridge_length - .7, w = info.map.bridge_width - .7;
            for (int i = -4; i <= 4; ++i) for (int j = -1; j <= 1; ++j)
                consider({l * i / 4.0, w * j});
        }
        return best_score < INF ? best : unit(p) * std::max(0.0, r - 1.0);
    }

    Vec enemy_now(const PlayerView& p, int tick) const {
        const int age = std::clamp(tick - p.sample_tick, 0, 12);
        const Vec measured = last_seen[p.seat] > -1000000 ? track_vel[p.seat] : p.velocity;
        const Vec base = measured - p.knockback;
        const double sum = DT * (1.0 - std::pow(.88, age)) / .12;
        return p.pos + base * (age * DT) + p.knockback * sum;
    }

    Vec enemy_future(const PlayerView& p, int tick, double seconds) const {
        const int age = std::clamp(tick - p.sample_tick, 0, 12);
        const Vec measured = last_seen[p.seat] > -1000000 ? track_vel[p.seat] : p.velocity;
        const Vec base = measured - p.knockback;
        const double past = DT * (1.0 - std::pow(.88, age)) / .12;
        const int n = std::max(0, int(std::ceil(seconds / DT)));
        const double future = DT * (1.0 - std::pow(.88, n)) / .12;
        return p.pos + base * (age * DT + seconds) + p.knockback * (past + future);
    }

    bool line_clear(Vec origin, Vec target, double radius) const {
        const Vec d = target - origin;
        const double distance = norm(d);
        if (distance <= EPS) return true;
        const auto hits = physics::walls(info.map, origin, unit(d), radius, distance);
        for (const auto& h : hits) if (h.time < distance - .15) return false;
        return true;
    }

    Vec intercept(const PlayerView& p, const PlayerView& self, int tick, int skill) const {
        const auto& b = SKILLS[skill];
        const double delay = b.windup * DT;
        const Vec origin = self.pos + self.velocity * (delay * .5);
        Vec aim = enemy_future(p, tick, delay);
        if (b.speed > EPS) {
            double t = delay;
            const Vec now = enemy_now(p, tick);
            aim = now;
            for (int i = 0; i < 4; ++i) {
                aim = enemy_future(p, tick, t);
                t = delay + norm(aim - origin) / b.speed;
            }
            Vec lead = aim - now;
            double fraction = .62;
            double cap = 1.8;
            if (skill == FROSTBOLT) { fraction = .25; cap = .8; }
            else if (skill == MAGMA_ORB) { fraction = .55; cap = 1.6; }
            else if (skill == LIGHTNING) { fraction = .68; cap = 1.4; }
            else if (skill == FIRE_BARRAGE) { fraction = .40; cap = 1.0; }
            else if (skill == BOOMERANG) { fraction = .55; cap = 1.5; }
            else if (skill == ARCANE_LANCE) { fraction = .50; cap = 1.5; }
            lead = lead * fraction;
            if (norm2(lead) > cap * cap) lead = unit(lead) * cap;
            aim = now + lead;
        }
        const Vec direction = unit(aim - origin);
        return self.pos + direction * b.range;
    }

    double danger(Vec p, Vec vel, const Observation& obs) const {
        double score = 0;
        const double horizon = .85;
        for (const auto& s : obs.projectiles) {
            if (s.owner == obs.seat || obs.players[s.owner].team == obs.self().team) continue;
            const int age = std::clamp(obs.tick - s.sample_tick, 0, 12);
            if (s.remaining <= norm(s.velocity) * age * DT) continue;
            const Vec q = s.pos + s.velocity * (age * DT);
            const Vec rel = p - q, rv = vel - s.velocity;
            const double vv = norm2(rv);
            const double t = vv > EPS ? std::clamp(-dot(rel, rv) / vv, 0.0, horizon) : 0;
            const double d = norm(rel + rv * t);
            const double reach = s.radius + BODY_R + .35;
            if (d < reach) {
                double weight = 1.0;
                if (s.skill == MAGMA_ORB) weight = 2.4;
                else if (s.skill == FIREBALL) weight = 1.8;
                else if (s.skill == FROSTBOLT) weight = .55;
                else if (s.skill == FIRE_BARRAGE) weight = .8;
                score += (reach - d) * (1.25 - .45 * t / horizon) * 45 * weight;
            }
        }
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == obs.self().team) continue;
            if (norm2(p - f.pos) < (f.radius + BODY_R + .45) *
                                  (f.radius + BODY_R + .45)) score += 55;
        }
        for (const auto& m : obs.mines) {
            if (obs.players[m.owner].team == obs.self().team || m.detonate_at < 0) continue;
            if (m.detonate_at - obs.tick > 24) continue;
            if (norm2(p - m.pos) < std::pow(SKILLS[FIRE_MINE].radius + BODY_R + .35, 2))
                score += 65;
        }
        for (const auto& w : obs.warnings) {
            if (w.skill != METEOR || obs.players[w.owner].team == obs.self().team) continue;
            if (norm2(p - w.pos) < std::pow(w.radius + BODY_R + .35, 2)) score += 90;
        }
        for (const auto& e : obs.players) {
            if (!e.alive || e.team == obs.self().team) continue;
            const Vec q = enemy_now(e, obs.tick);
            if (e.rush_end > e.sample_tick && norm2(p - q) < 16) score += 35;
            if (norm2(p - q) < 6.25) score += (2.5 - norm(p - q)) * 8;
        }
        return score;
    }

    Vec choose_move(const Observation& obs, Vec goal) const {
        const auto& self = obs.self();
        Vec desired = norm2(goal - self.pos) > EPS ? unit(goal - self.pos) : Vec{};
        if (norm2(desired) <= EPS && norm2(self.velocity) > EPS) desired = unit(self.velocity);
        Vec best = desired;
        double best_score = -INF;
        const int dirs = 32;
        for (int i = 0; i < dirs; ++i) {
            const double a = 2 * PI * i / dirs;
            for (double mag : {1.0, .45}) {
                const Vec move{std::cos(a) * mag, std::sin(a) * mag};
                const double speed = (self.cast >= 0 && self.cast != FIRE_BARRAGE) ? 2.5 : 5.0;
                const Vec p = self.pos + move * speed * .78;
                double score = dot(move, desired) * 7.0 - danger(p, move * speed, obs);
                if (info.count > 2) {
                    int nearby = 0;
                    for (const auto& e : obs.players) {
                        if (!e.alive || e.team == self.team) continue;
                        const double d = norm(p - enemy_now(e, obs.tick));
                        if (d < 7.0) score -= (7.0 - d) * (7.0 - d) * BOT_SEPARATE_W;
                        if (d < 10.0) ++nearby;
                    }
                    score -= std::max(0, nearby - 1) * BOT_CROSSFIRE_W;
                }
                if (!strict_safe(p, obs.radius, obs.tick, 1.25)) score -= 220;
                if (!info.map.open(p)) score -= 220;
                if (!info.map.open(self.pos + move * .9)) score -= 45;
                if (norm2(goal - self.pos) > 1.0)
                    score += std::max(0.0, dot(move, desired)) * 2.0;
                if (score > best_score) { best_score = score; best = move; }
            }
        }
        return limit(best, 1);
    }

    Build choose_build(const GameInfo& gi) {
        (void)gi;
        return {RUSH, SHIELD, FROSTBOLT};
    }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    Action decide(const Observation& obs) {
        const auto& self = obs.self();
        if (!self.alive) return {};
        for (const auto& p : obs.players) {
            if (p.seat == self.seat) continue;
            const int dt = p.sample_tick - last_seen[p.seat];
            if (last_seen[p.seat] > -1000000 && dt > 0 && dt <= 2) {
                const Vec v = (p.pos - last_pos[p.seat]) / (dt * DT);
                track_vel[p.seat] = norm2(v) < 225 ? v : p.velocity;
            } else {
                track_vel[p.seat] = p.velocity;
            }
            last_seen[p.seat] = p.sample_tick;
            last_pos[p.seat] = p.pos;
        }

        const bool in_ffa = info.count > 2;
        const PlayerView* target = nullptr;
        double target_score = INF;
        int alive_enemies = 0;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            ++alive_enemies;
            const Vec q = enemy_now(p, obs.tick);
            const double d = norm(q - self.pos);
            const bool exposed = !info.map.safe(q, obs.radius, obs.tick);
            double score = d * (in_ffa ? .90 : 1.0) + p.hp * (in_ffa ? .080 : .045);
            if (exposed) score -= in_ffa ? 15 : 9;
            if (p.hp < 35) score -= in_ffa ? 10 : 5;
            if (p.shield_end > p.sample_tick && in_ffa) score += 6;
            if (score < target_score) { target_score = score; target = &p; }
        }
        const bool crowded = in_ffa && alive_enemies > 1;

        const bool safe_now = strict_safe(self.pos, obs.radius, obs.tick, 1.55);
        Vec safe_goal = nearest_safe(self.pos, obs.radius, obs.tick);
        Vec goal = self.pos;
        bool escaping = !safe_now;
        if (info.map.islands.empty()) {
            if (norm(self.pos) > obs.radius - 4.5) escaping = true;
        } else if (!safe_now) escaping = true;
        if (escaping) goal = safe_goal;

        if (!target) return {choose_move(obs, goal), -1, {}};

        Vec enemy = enemy_now(*target, obs.tick);
        const double distance = norm(enemy - self.pos);
        Vec toward = norm2(enemy - self.pos) > EPS ? unit(enemy - self.pos) : Vec{};
        Vec side{-toward.y, toward.x};

        if (!escaping) {
            const RuneView* rune = nullptr;
            double rune_d = INF;
            for (const auto& r : obs.runes) {
                const double d = norm(r.pos - self.pos);
                if (d < rune_d && strict_safe(r.pos, obs.radius, obs.tick, .2)) {
                    rune_d = d; rune = &r;
                }
            }
            const bool want_rune = rune && rune_d < (crowded ? 14 : 11) &&
                                   (crowded || self.hp < 125) && distance > (crowded ? 7 : 5.5);
            if (want_rune) goal = rune->pos;
            else {
                double preferred = has(MAGMA_ORB) || has(METEOR) ? 9.5 : BOT_DUEL_RANGE;
                if (has(LIGHTNING) && has(FROSTBOLT)) preferred = 13.0;
                if (has(FIRE_BARRAGE) || has(BOOMERANG)) preferred = 10.5;
                if (crowded) preferred = std::max(preferred, BOT_FFA_RANGE);
                if (self.hp < 55) preferred = crowded ? BOT_FFA_RANGE : 14.5;
                Vec fight;
                if (info.map.islands.empty()) {
                    Vec outward = norm2(enemy) > EPS ? unit(enemy) : toward;
                    fight = enemy - outward * preferred;
                    const double cap = std::max(2.0, obs.radius * .62);
                    if (norm2(fight) > cap * cap) fight = unit(fight) * cap;
                } else {
                    const Circle* home = nullptr;
                    double home_score = INF;
                    for (const auto& c : info.map.islands) {
                        const double d = norm(self.pos - c.pos);
                        if (d < c.radius && c.radius - d < home_score) {
                            home_score = c.radius - d; home = &c;
                        }
                    }
                    if (home) {
                        Vec outward = norm2(enemy - home->pos) > EPS ? unit(enemy - home->pos) : toward;
                        const bool same_island = norm(enemy - home->pos) < home->radius + 1.0;
                        fight = same_island ? enemy - outward * preferred : home->pos;
                    } else {
                        fight = safe_goal;
                    }
                }
                const double orbit = ((obs.tick / 29) % 2) ? (crowded ? BOT_FFA_ORBIT : BOT_ORBIT)
                                                            : (crowded ? -BOT_FFA_ORBIT : -BOT_ORBIT);
                goal = fight + side * orbit * (crowded ? 3.0 : 2.0);
                for (const auto& p : obs.players) {
                    if (!p.alive || p.seat == self.seat || p.team == self.team) continue;
                    const Vec q = enemy_now(p, obs.tick);
                    const double d = norm(q - self.pos);
                    const double separate = crowded ? BOT_SEPARATE : 4.0;
                    if (d < separate && d > EPS)
                        goal += unit(self.pos - q) * (separate - d) * (crowded ? BOT_SEPARATE_W : 1.8);
                }
            }
        }

        Action action;
        if (!info.map.islands.empty() && !escaping && !strict_safe(goal, obs.radius, obs.tick, 1.5)) {
            Vec local = self.pos + (norm2(goal - self.pos) > EPS ? unit(goal - self.pos) : Vec{}) * 1.2;
            goal = strict_safe(local, obs.radius, obs.tick, 1.5) ? local : self.pos;
        }
        action.move = escaping && norm2(safe_goal - self.pos) < .01 ? Vec{} : choose_move(obs, goal);
        const auto ready = [&](int s) { return has(s) && self.cd_end[s] <= obs.tick; };

        if (ready(SHIELD)) {
            const double incoming = danger(self.pos, self.velocity, obs);
            double soon = INF;
            for (const auto& s : obs.projectiles) {
                if (s.owner == obs.seat || obs.players[s.owner].team == self.team) continue;
                const int age = std::clamp(obs.tick - s.sample_tick, 0, 12);
                if (s.remaining <= norm(s.velocity) * age * DT) continue;
                const Vec q = s.pos + s.velocity * (age * DT);
                const Vec rel = self.pos - q, rv = self.velocity - s.velocity;
                const double vv = norm2(rv);
                const double t = vv > EPS ? std::clamp(-dot(rel, rv) / vv, 0.0, .7) : 0;
                const double d = norm(rel + rv * t);
                if (d < s.radius + BODY_R + .45 &&
                    (s.skill == MAGMA_ORB || s.skill == FIREBALL || s.skill == FIRE_BARRAGE ||
                     s.skill == BOOMERANG || s.skill == HOOK || s.skill == ARCANE_LANCE))
                    soon = std::min(soon, t);
            }
            if (soon < BOT_SHIELD_SOON || incoming > 45 || (!crowded && !escaping && distance < 2.6))
                return {action.move, SHIELD, self.pos};
        }
        const double threat = danger(self.pos, self.velocity, obs);
        const bool knockback_out = norm2(self.knockback) > 100 && dot(self.knockback, self.pos) > 0;
        if (ready(TELEPORT) && (escaping || threat > 55 || knockback_out)) {
            return {action.move, TELEPORT, safe_goal};
        }
        if (ready(WIND_STEP) && (escaping || threat > 70 || knockback_out)) {
            Vec dir = unit(safe_goal - self.pos);
            return {action.move, WIND_STEP, self.pos + dir * SKILLS[WIND_STEP].range};
        }
        if (ready(RUSH) && (escaping || threat > BOT_RUSH_THREAT ||
                            (crowded && threat > BOT_FFA_RUSH_THREAT))) {
            return {action.move, RUSH, self.pos + unit(safe_goal - self.pos) * SKILLS[RUSH].range};
        }
        if (ready(SWAP) && escaping) {
            return {action.move, SWAP, enemy};
        }
        if (ready(DRAIN) && !escaping && self.hp < 105 && danger(self.pos, {}, obs) < 18)
            return {Vec{}, DRAIN, self.pos};

        if (escaping || threat > (crowded ? BOT_THREAT_FFA : BOT_THREAT_DUEL) ||
            norm2(self.knockback) > 144) return action;
        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick)
            return action;

        const double actual_dist = distance;
        if (ready(HOOK) && actual_dist < SKILLS[HOOK].range && actual_dist > 2.0) {
            Vec aim = intercept(*target, self, obs.tick, HOOK);
            if (line_clear(self.pos, aim, SKILLS[HOOK].radius))
                return {action.move, HOOK, aim};
        }
        if (ready(LIGHTNING) && actual_dist < SKILLS[LIGHTNING].range) {
            Vec aim = intercept(*target, self, obs.tick, LIGHTNING);
            if (line_clear(self.pos, aim, SKILLS[LIGHTNING].radius))
                return {action.move, LIGHTNING, aim};
        }
        if (ready(FROSTBOLT) && actual_dist < SKILLS[FROSTBOLT].range &&
            target->slow_end <= target->sample_tick) {
            Vec aim = intercept(*target, self, obs.tick, FROSTBOLT);
            if (line_clear(self.pos, aim, SKILLS[FROSTBOLT].radius))
                return {action.move, FROSTBOLT, aim};
        }
        if (ready(GRAVITY) && actual_dist < SKILLS[GRAVITY].range) {
            Vec aim = enemy_future(*target, obs.tick, SKILLS[GRAVITY].windup * DT + .12);
            return {action.move, GRAVITY, aim};
        }
        if (ready(FIRE_MINE) && actual_dist < 7.0) {
            Vec aim = enemy_future(*target, obs.tick, .55);
            return {action.move, FIRE_MINE, aim};
        }
        if (ready(METEOR) && actual_dist < SKILLS[METEOR].range) {
            Vec aim = enemy_future(*target, obs.tick, 1.18);
            if (norm(self.pos - aim) > SKILLS[METEOR].radius + BODY_R + .2 &&
                (target->slow_end > target->sample_tick || actual_dist < 10 || target->hp < 75))
                return {action.move, METEOR, aim};
        }
        if (ready(MAGMA_ORB) && actual_dist < SKILLS[MAGMA_ORB].range) {
            Vec aim = intercept(*target, self, obs.tick, MAGMA_ORB);
            return {action.move, MAGMA_ORB, aim};
        }
        if (ready(ARCANE_LANCE) && actual_dist < SKILLS[ARCANE_LANCE].range)
            return {action.move, ARCANE_LANCE, intercept(*target, self, obs.tick, ARCANE_LANCE)};
        if (ready(RUSH) && actual_dist < 4.8 && actual_dist > 1.2 &&
            (!crowded || target->hp < 45 || !info.map.safe(enemy, obs.radius, obs.tick)))
            return {action.move, RUSH, enemy};
        if (ready(SHOCKWAVE) && actual_dist < 3.0)
            return {action.move, SHOCKWAVE, self.pos};
        if (ready(SWAP) && actual_dist < 5.0 && target->hp < 55)
            return {action.move, SWAP, enemy};
        if (ready(FIRE_BARRAGE) && actual_dist < SKILLS[FIRE_BARRAGE].range)
            return {action.move, FIRE_BARRAGE, intercept(*target, self, obs.tick, FIRE_BARRAGE)};
        if (ready(BOOMERANG) && actual_dist < SKILLS[BOOMERANG].range)
            return {action.move, BOOMERANG, intercept(*target, self, obs.tick, BOOMERANG)};
        if (ready(FIREBALL) && actual_dist < SKILLS[FIREBALL].range) {
            Vec aim = intercept(*target, self, obs.tick, FIREBALL);
            if (line_clear(self.pos, aim, SKILLS[FIREBALL].radius))
                return {action.move, FIREBALL, aim};
        }
        return action;
    }
};

WARLOCK_MAIN(Bot)
