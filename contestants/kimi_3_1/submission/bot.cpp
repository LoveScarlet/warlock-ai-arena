#include "warlock.hpp"

using namespace warlock;

// A single fixed build and a single policy for every mode, map and seat.
// The policy only uses information exposed in INIT/BUILDS/OBS.
struct Bot {
    GameInfo info;
    Build chosen;
    std::uint64_t movement_rng = 0;
    int orbit_sign = 1;
    int next_orbit_change = 0;
    std::array<bool, MAX_PLAYERS> enemy_was_casting{};

    Build choose_build(const GameInfo&) {
        return {FIRE_MINE, LIGHTNING, TELEPORT};
    }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
        movement_rng = 0x6a09e667f3bcc909ULL;
        for (int s : chosen) physics::next_random(movement_rng), movement_rng ^= std::uint64_t(s + 1) * 0x9e3779b97f4a7c15ULL;
        orbit_sign = (physics::next_random(movement_rng) & 1) ? 1 : -1;
    }

    static Vec perpendicular(Vec v) { return {-v.y, v.x}; }

    Vec safe_point(Vec p, double ring, int tick) const {
        if (info.map.safe(p, ring, tick) && info.map.open(p)) return p;
        Vec best = p;
        double best_score = INF;
        auto consider = [&](Vec q) {
            if (!info.map.open(q) || !info.map.safe(q, ring, tick)) return;
            double score = norm2(q - p);
            if (score < best_score) { best_score = score; best = q; }
        };
        consider({});
        for (const auto& island : info.map.islands) {
            consider(island.pos);
            for (int k = 0; k < 24; ++k) {
                double a = 2 * PI * k / 24;
                consider(island.pos + Vec{std::cos(a), std::sin(a)} * island.radius * .65);
            }
        }
        for (int k = 0; k < 32; ++k) {
            double a = 2 * PI * k / 32;
            consider(unit(Vec{std::cos(a), std::sin(a)}) * std::max(0.0, ring - 1.0));
        }
        return best;
    }

    bool line_clear(Vec a, Vec b, double radius = 0) const {
        Vec d = b - a;
        double length = norm(d);
        if (length < EPS) return true;
        return physics::walls(info.map, a, d / length, radius, length).empty();
    }

    bool walkable(Vec a, Vec b, double ring, int tick) const {
        double length = norm(b - a);
        int travel_ticks = int(std::ceil(length / RUN_V / DT)) + 4;
        int steps = std::max(1, int(std::ceil(length / .4)));
        for (int i = 0; i <= steps; ++i) {
            Vec q = a + (b - a) * (double(i) / steps);
            if (!info.map.open(q) || !info.map.safe(q, std::max(0.0, ring - .12), tick + travel_ticks)) return false;
        }
        return true;
    }

    Action decide(const Observation& obs) {
        const auto& self = obs.self();
        const PlayerView* target = nullptr;
        double target_score = INF;
        int enemy_count = 0;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            ++enemy_count;
            double d = norm(p.pos - self.pos);
            double score = d + p.hp * (obs.players.size() > 2 ? .10 : .0);
            if (d < 3.0) score -= 4.0;
            if (score < target_score) { target_score = score; target = &p; }
        }
        Action action;
        if (!target) return action;

        int age = std::max(0, obs.tick - target->sample_tick);
        double extrapolate_time = age * DT;
        Vec voluntary = target->velocity - target->knockback;
        Vec ep = target->pos + target->velocity * extrapolate_time;
        Vec predicted_knockback = target->knockback * std::pow(.88, age);
        Vec self_pos = self.pos;
        Vec toward = unit(ep - self_pos);
        double distance = norm(ep - self_pos);
        Vec side = perpendicular(toward);
        bool cast_reaction = false;
        for (const auto& p : obs.players) {
            if (p.team == self.team || !p.alive || p.seat >= MAX_PLAYERS) continue;
            bool casting = p.cast == SKILL_COUNT;
            if (casting && !enemy_was_casting[p.seat] && obs.players.size() == 2 && norm(p.pos - self.pos) < 18.0) {
                orbit_sign *= -1;
                next_orbit_change = obs.tick + 12;
                cast_reaction = true;
            }
            enemy_was_casting[p.seat] = casting;
        }

        auto ready = [&](int skill) {
            return self.cd_end[skill] <= obs.tick &&
                   std::find(chosen.begin(), chosen.end(), skill) != chosen.end();
        };
        if (self.cast == DRAIN && info.map.safe(self.pos, obs.radius, obs.tick) &&
            norm2(self.knockback) < EPS) return {};

        // Destination safety: account for islands, the current ring and short-term shrink.
        Vec center;
        if (info.map.islands.size() == 2) {
            double best = INF;
            for (const auto& island : info.map.islands) {
                double score = norm2(island.pos - self_pos);
                if (score < best) { best = score; center = island.pos; }
            }
        } else if (!info.map.islands.empty()) {
            double best = INF;
            for (const auto& island : info.map.islands) {
                double score = norm2(island.pos) + .08 * norm2(island.pos - self_pos);
                if (score < best) { best = score; center = island.pos; }
            }
        }
        if (!info.map.safe(center, obs.radius, obs.tick))
            center = safe_point(center, obs.radius, obs.tick);

        bool unsafe = !info.map.safe(self_pos, obs.radius, obs.tick);
        Vec home = center;
        if (info.map.islands.size() == 2 && norm2(center) > EPS) {
            // Prefer the portion of our island already inside the ring, rather
            // than its center when that center has just become lava.
            Vec clipped = unit(center) * std::min(norm(center), std::max(0.0, obs.radius - 2.0));
            if (info.map.safe(clipped, obs.radius, obs.tick) && info.map.open(clipped)) home = clipped;
        }
        bool edge = !info.map.safe(self_pos + unit(self_pos - home) * 1.3, obs.radius, obs.tick);
        Vec move;
        if (unsafe || edge) {
            move = unit(safe_point(home, obs.radius, obs.tick) - self_pos);
        } else {
            // Orbit at medium range, but bias inward whenever the ring becomes relevant.
            double radial = norm(self_pos);
            double desired = enemy_count > 1 ? 8.5 : 6.3;
            move = toward * std::clamp((distance - desired) * .22, -.75, .75);
            if (obs.tick >= next_orbit_change) {
                orbit_sign = (physics::next_random(movement_rng) & 1) ? 1 : -1;
                next_orbit_change = obs.tick + 9 + int(physics::next_random(movement_rng) % 15);
            }
            move += side * (.82 * orbit_sign);
            if (cast_reaction) move += side * (.65 * orbit_sign);
            if (!info.map.islands.empty() && !info.map.safe(home + unit(ep - home) * std::min(3.0, distance * .3), obs.radius, obs.tick))
                move += unit(home - self_pos) * 1.2;
            if (radial > 4.5) move += unit(home - self_pos) * std::min(1.8, (radial - 4.5) * .24);
            for (const auto& p : obs.players) {
                if (!p.alive || p.seat == self.seat) continue;
                Vec away = self_pos - p.pos;
                double d = norm(away);
                if (d < 2.2 && d > EPS) move += away / d * (2.2 - d) * .7;
            }
        }

        // Dodge perpendicular to the shot line. Moving directly away from a
        // head-on projectile merely runs along its trajectory and still gets hit.
        Vec dodge, urgent_dodge;
        double danger = 0, urgent = INF;
        Vec urgent_velocity;
        int urgent_skill = -1;
        for (const auto& shot : obs.projectiles) {
            if (shot.owner >= 0 && shot.owner < int(obs.players.size()) &&
                obs.players[shot.owner].team == self.team) continue;
            double dt = std::max(0, obs.tick - shot.sample_tick) * DT;
            if (shot.remaining - norm(shot.velocity) * dt < -EPS) continue;
            Vec pos = shot.pos + shot.velocity * dt;
            Vec rel = self_pos - pos;
            Vec rv = self.velocity - shot.velocity;
            double hit = physics::contact(rel, rv, shot.radius + BODY_R + .16, .65);
            if (!std::isfinite(hit)) continue;
            Vec side_step = perpendicular(unit(shot.velocity));
            double side_sign = dot(rel, side_step);
            if (std::abs(side_sign) < .15) side_sign = dot(move, side_step);
            if (std::abs(side_sign) < .15) side_sign = (shot.id & 1) ? 1 : -1;
            side_step = side_step * (side_sign > 0 ? 1.0 : -1.0);
            double weight = (shot.skill == MAGMA_ORB ? 1.7 : 1.0) * (1.15 - hit / .8);
            dodge += side_step * weight;
            danger = std::max(danger, weight);
            if (hit < urgent) {
                urgent = hit; urgent_velocity = shot.velocity; urgent_skill = shot.skill;
                urgent_dodge = side_step;
            }
        }
        if (norm2(dodge) < .01 && norm2(urgent_dodge) > EPS) dodge = urgent_dodge;
        if (danger > 0) move += unit(dodge) * std::min(2.2, danger * 1.8);

        // Enemy gravity fields remain visible with delay. Leave their enlarged reach.
        for (const auto& f : obs.fields) {
            if (f.owner >= 0 && f.owner < int(obs.players.size()) &&
                obs.players[f.owner].team == self.team) continue;
            Vec away = self_pos - f.pos;
            double d = norm(away);
            if (d < f.radius + 1.5) move += unit(away) * (f.radius + 1.5 - d);
        }

        // Late meteor warnings are public even for enemies; leave the impact disk.
        for (const auto& w : obs.warnings) {
            if (w.skill != METEOR) continue;
            Vec away = self_pos - w.pos;
            double d = norm(away);
            if (d < w.radius + 1.0) move += unit(away) * 2.0;
        }

        // Runes are worth a deliberate detour: 30 HP plus half remaining cooldowns.
        // Never cross lava or a pillar merely because the straight-line target is close.
        const RuneView* rune_goal = nullptr;
        double rune_score = INF;
        for (const auto& r : obs.runes) {
            double d = norm(r.pos - self_pos);
            if (d > 13.0 || (self.hp > 145 && self.cd_end[MAGMA_ORB] <= obs.tick + 20) ||
                !walkable(self_pos, r.pos, obs.radius, obs.tick)) continue;
            int nearby_enemies = 0;
            for (const auto& p : obs.players)
                if (p.alive && p.team != self.team && norm(p.pos - r.pos) < 3.0) ++nearby_enemies;
            double score = d + (obs.players.size() > 2 ? nearby_enemies * 4.0 : 0.0);
            if (score < rune_score) { rune_score = score; rune_goal = &r; }
        }
        if (rune_goal && !unsafe) {
            Vec seek = unit(rune_goal->pos - self_pos);
            move = seek * (urgent < .30 ? .6 : 1.25);
            if (danger > 0) move += unit(dodge) * .65;
        }

        // Never voluntarily walk onto a pillar or across an outer wall.
        Vec intended = self_pos + limit(move, 1) * .8;
        if (!info.map.open(intended)) {
            Vec a = perpendicular(unit(move));
            Vec b = a * -1;
            Vec pa = self_pos + a * .8, pb = self_pos + b * .8;
            if (info.map.open(pa) && info.map.open(pb))
                move = dot(pa - ep, pa - ep) < dot(pb - ep, pb - ep) ? a : b;
            else if (info.map.open(pa)) move = a;
            else if (info.map.open(pb)) move = b;
            else move = unit(home - self_pos);
        }
        // Ring safety dominates every dodge. In particular, never let an outward
        // projectile avoidance vector cancel the only route out of lava.
        if (unsafe) move = unit(safe_point(home, obs.radius, obs.tick) - self_pos);
        else if (edge) move += unit(safe_point(home, obs.radius, obs.tick) - self_pos) * 1.6;
        action.move = limit(move, 1);

        bool meteor_guard = false;
        bool enemy_has_orb = false;
        for (int seat = 0; seat < info.count; ++seat) if (seat != info.seat) {
            if (std::find(info.builds[seat].begin(), info.builds[seat].end(), MAGMA_ORB) != info.builds[seat].end())
                enemy_has_orb = true;
        }
        if (ready(SHIELD)) {
            for (const auto& w : obs.warnings) {
                if (w.owner == self.seat || w.skill != METEOR) continue;
                if (norm(self_pos - w.pos) < w.radius + BODY_R &&
                    w.fire_tick >= obs.tick && w.fire_tick - obs.tick <= 9) meteor_guard = true;
            }
            bool valuable = urgent_skill == MAGMA_ORB || urgent_skill == FIRE_BARRAGE ||
                            urgent_skill == BOOMERANG || (urgent_skill == FIREBALL && self.hp <= 20);
            if ((!enemy_has_orb && urgent_skill == FROSTBOLT) || self.hp <= 14 || edge || unsafe) valuable = true;
            if ((urgent < .48 && valuable) || meteor_guard) return {action.move, SHIELD, self_pos};
        }

        if (ready(RUSH) && (unsafe || (edge && (norm2(self.knockback) > 64 || urgent < .5)))) {
            Vec destination = safe_point(home, obs.radius, obs.tick);
            if (norm(destination - self_pos) > .5) return {action.move, RUSH, destination};
        }

        // A close contested rune can justify a blink: it heals immediately and
        // halves all remaining cooldowns. Never do this with an orb about to land.
        if (ready(TELEPORT) && urgent > .6 && (self.hp < 130 || self.cd_end[LIGHTNING] > obs.tick + 30)) {
            for (const auto& r : obs.runes) {
                double d = norm(r.pos - self_pos);
                if (d < 1.0 || d > 7.0 || !info.map.open(r.pos) ||
                    !info.map.safe(r.pos, obs.radius, obs.tick + 2)) continue;
                bool contested = false;
                for (const auto& p : obs.players) if (p.alive && p.team != self.team && norm(p.pos - r.pos) < d + 1.0)
                    contested = true;
                if (contested || self.hp < 85) return {action.move, TELEPORT, r.pos};
            }
        }

        // Emergency blink goes to a safe open landing. It is also a dodge when
        // a heavy projectile is imminent or a hit near the rim would be lethal.
        bool blink_threat = urgent_skill == MAGMA_ORB && urgent < .32;
        if ((unsafe || (edge && (norm2(self.knockback) > 100 || urgent < .55 || cast_reaction)) || blink_threat) &&
            ready(TELEPORT)) {
            Vec destination = safe_point(home, obs.radius, obs.tick);
            if (norm(destination - self_pos) < 3.0 && norm2(urgent_velocity) > EPS) {
                Vec candidate = self_pos + perpendicular(unit(urgent_velocity)) * 5.5;
                if (info.map.open(candidate) && info.map.safe(candidate, obs.radius, obs.tick)) destination = candidate;
            }
            if (norm(destination - self_pos) > 1.0)
                return {action.move, TELEPORT, destination};
        }

        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) return action;
        if ((unsafe || edge) && norm2(self.knockback) > 9.0) return action;

        // Predict at the actual cast fire time plus projectile flight. The delayed
        // velocity is preferable to aiming at the delayed reported position.
        auto aim_projectile = [&](int skill) {
            const auto& s = SKILLS[skill];
            double flight = distance / std::max(1.0, s.speed);
            double time = s.windup * DT + flight;
            // Knockback decays geometrically; integrating it avoids enormous
            // over-leading immediately after a frost or orb hit.
            int steps = std::max(0, int(std::lround(time / DT)));
            Vec displacement = voluntary * time + predicted_knockback *
                (1.0 - std::pow(.88, steps)) / (12.0 * DT);
            return ep + limit(displacement, 5.0);
        };

        auto predict_at = [&](double time) {
            int steps = std::max(0, int(std::lround(time / DT)));
            Vec displacement = voluntary * time + predicted_knockback *
                (1.0 - std::pow(.88, steps)) / (12.0 * DT);
            return ep + limit(displacement, 5.0);
        };
        Vec lightning_aim = predict_at((SKILLS[LIGHTNING].windup + 6) * DT);
        Vec gravity_aim = predict_at(SKILLS[GRAVITY].windup * DT);
        Vec meteor_aim = predict_at((SKILLS[METEOR].windup + 20) * DT);
        const FieldView* combo_field = nullptr;
        for (const auto& f : obs.fields) if (f.owner == self.seat && f.end_tick - obs.tick > 18) {
            combo_field = &f; meteor_aim = f.pos; break;
        }
        Vec frost_aim = aim_projectile(FROSTBOLT);
        Vec magma_aim = aim_projectile(MAGMA_ORB);
        Vec fire_aim = aim_projectile(FIREBALL);
        Vec barrage_aim = aim_projectile(FIRE_BARRAGE);
        Vec boomerang_aim = aim_projectile(BOOMERANG);
        bool frost_line = line_clear(self_pos, frost_aim, SKILLS[FROSTBOLT].radius);
        bool fire_line = line_clear(self_pos, fire_aim, SKILLS[FIREBALL].radius);
        bool barrage_line = line_clear(self_pos, barrage_aim, SKILLS[FIRE_BARRAGE].radius);
        bool boomerang_line = line_clear(self_pos, boomerang_aim, SKILLS[BOOMERANG].radius);

        if (ready(FIRE_BARRAGE) && distance < 10.0 && barrage_line)
            return {action.move, FIRE_BARRAGE, barrage_aim};
        if (ready(BOOMERANG) && distance < 11.3 && boomerang_line)
            return {action.move, BOOMERANG, boomerang_aim};

        if (ready(DRAIN) && self.hp < 141 && !edge && !unsafe && danger < .05 &&
            norm2(self.knockback) < 1.0 && distance > 5.0)
            return {Vec{}, DRAIN, self_pos};

        if (ready(FIRE_MINE) && distance < 11.5) {
            Vec mine_aim = predict_at((SKILLS[FIRE_MINE].windup + 9) * DT);
            if (info.map.open(mine_aim, 0)) return {action.move, FIRE_MINE, mine_aim};
        }
        if (ready(ARCANE_LANCE) && distance < 10.8 && line_clear(self_pos, ep, SKILLS[ARCANE_LANCE].radius))
            return {action.move, ARCANE_LANCE, ep};

        if (ready(METEOR) && combo_field && distance < 17.0 && norm(combo_field->pos - self_pos) > 3.2)
            return {action.move, METEOR, combo_field->pos};
        if (ready(GRAVITY) && distance < 14.2)
            return {action.move, GRAVITY, gravity_aim};
        if (ready(METEOR) && target->slow_end > obs.tick + 18 && distance < 16.0)
            return {action.move, METEOR, meteor_aim};

        if (ready(LIGHTNING) && distance < 15.5 && line_clear(self_pos, lightning_aim, 0) &&
            (target->slow_end > target->sample_tick + 4 || distance < 7.0))
            return {action.move, LIGHTNING, lightning_aim};

        // Frost's slow enables the much heavier orb. Orb ignores pillars and is
        // therefore also the reliable punish when ordinary shots have no line.
        if (ready(RUSH) && target->slow_end > obs.tick + 5 && distance < 6.2 && distance > 1.1)
            return {action.move, RUSH, predict_at(2 * DT)};
        if (ready(MAGMA_ORB) && distance < 16.5 && target->slow_end > target->sample_tick + 2)
            return {action.move, MAGMA_ORB, magma_aim};
        if (ready(FROSTBOLT) && distance < 18.0 && frost_line)
            return {action.move, FROSTBOLT, frost_aim};
        if (ready(LIGHTNING) && distance < 15.5 && line_clear(self_pos, lightning_aim, 0))
            return {action.move, LIGHTNING, lightning_aim};
        if (ready(MAGMA_ORB) && distance < 16.5)
            return {action.move, MAGMA_ORB, magma_aim};
        if (ready(FIREBALL) && distance < 16.0 && fire_line)
            return {action.move, FIREBALL, fire_aim};
        if (ready(BOOMERANG) && distance < 12.0)
            return {action.move, BOOMERANG, boomerang_aim};
        if (ready(MAGMA_ORB) && distance < 18.0)
            return {action.move, MAGMA_ORB, magma_aim};
        return action;
    }
};

WARLOCK_MAIN(Bot)
