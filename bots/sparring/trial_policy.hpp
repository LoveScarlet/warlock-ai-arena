#ifndef WARLOCK_TRIAL_POLICY_HPP
#define WARLOCK_TRIAL_POLICY_HPP

#include "warlock.hpp"

#ifdef TRIAL_BUILD_FROM_EXE
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace warlock_trial {
using namespace warlock;

inline const std::array<Build, 8> LOADOUTS{{
    {TELEPORT, LIGHTNING, FROSTBOLT},
    {TELEPORT, LIGHTNING, FIRE_MINE},
    {TELEPORT, SHOCKWAVE, FROSTBOLT},
    {SHIELD, SWAP, FROSTBOLT},
    {GRAVITY, METEOR, FROSTBOLT},
    {MAGMA_ORB, RUSH, SHOCKWAVE},
    {FIRE_BARRAGE, LIGHTNING, DRAIN},
    {GRAVITY, METEOR, FIRE_MINE},
}};

struct Policy {
    double preferred_range, center_weight, attack_range_weight, threat_weight;
    bool intercept;
    unsigned default_build;
};

inline unsigned build_number(unsigned fallback) {
#ifdef TRIAL_BUILD_ID
    return TRIAL_BUILD_ID;
#elif defined(TRIAL_BUILD_FROM_EXE)
    // Only for the local trial runner. A normal SDK build uses its policy default.
    wchar_t path[32768]{};
    const auto size = GetModuleFileNameW(nullptr, path, 32768);
    if (size >= 6 && size < 32768 && std::wstring(path + size - 4) == L".exe") {
        const auto c = path[size - 5];
        if (path[size - 6] == L'-' && c >= L'0' && c < L'0' + LOADOUTS.size()) return c - L'0';
    }
#endif
    return fallback;
}

class TrialBot {
public:
    explicit TrialBot(Policy policy) : policy_(policy) {}
    Build choose_build(const GameInfo&) const { return LOADOUTS.at(build_number(policy_.default_build)); }
    void init(const GameInfo& gi) { info_ = gi; build_ = gi.builds.at(gi.seat); }

    Action decide(const Observation& obs) {
        const auto& self = obs.self();
        const PlayerView* target = nullptr;
        for (const auto& actor : obs.players) {
            if (!actor.alive || actor.team == self.team) continue;
            if (!target || norm2(actor.pos - self.pos) < norm2(target->pos - self.pos)) target = &actor;
        }
        if (!target) return {};

        const double lag = DT * (obs.tick - target->sample_tick);
        const Vec their_position = target->pos + limit(target->velocity * lag, 2.0);
        const Vec heading = unit(their_position - self.pos);
        const double distance = norm(their_position - self.pos);
        const Vec home = safe_point(obs, self.pos);
        const auto threats = incoming(obs);
        const Vec move = self.cast == DRAIN ? Vec{} : choose_move(obs, their_position, heading, home, threats);
        auto ready = [&](int skill) {
            return self.cd_end[skill] <= obs.tick && owns(skill);
        };
        if (ready(SHIELD)) {
            for (const auto& t : threats) {
                const Vec rel = t.velocity - simulated_velocity(self, move, obs.tick);
                if (physics::contact(t.position - self.pos, rel, t.radius + .65, .25) < INF)
                    return {move, SHIELD, self.pos};
            }
        }
        if (self.cast >= 0 || self.gcd_end > obs.tick || self.rush_end > obs.tick)
            return {move, -1, {}};

        const bool stranded = !info_.map.safe(self.pos, obs.radius, obs.tick);
        const Vec future = self.pos + self.knockback * .22;
        const bool near_exit = !info_.map.safe(future, obs.radius, obs.tick);
        if (stranded || (near_exit && norm(self.knockback) >= 8)) {
            if (ready(TELEPORT) && norm(home - self.pos) > 1)
                return {move, TELEPORT, physics::blink_landing(info_.map, self.pos, home, SKILLS[TELEPORT].range)};
            if (ready(RUSH) && norm(home - self.pos) > 1 && !blocked(self.pos, home, BODY_R))
                return {move, RUSH, home};
        }

        Action best{move, -1, {}};
        double best_score = 0;
        auto candidate = [&](double score, int skill, Vec aim, Vec movement) {
            if (score > best_score) {
                best_score = score;
                best = {movement, skill, aim};
            }
        };
        const Vec enemy_velocity = limit(target->velocity, 12);
        auto aim = [&](double flight) { return their_position + limit(enemy_velocity * flight, 4.5); };
        const bool enemy_exposed = !info_.map.safe(their_position + heading * 2.0, obs.radius, obs.tick);
        const bool enemy_slow = target->slow_end > obs.tick + 8;

        for (const int skill : build_) {
            if (!ready(skill)) continue;
            const auto& data = SKILLS[skill];
            if (data.power > 0) {
                Vec point = aim(std::min(.85, data.windup * DT + distance / data.speed));
                if (distance > data.range + (skill == FROSTBOLT ? 1.5 : 0)) continue;
                const bool blocked_aim = blocked(self.pos, point, data.radius);
                if (blocked_aim && (skill != FROSTBOLT || !near_wall_impact(self.pos, point))) continue;
                double score = 0;
                switch (skill) {
                    case FIREBALL: score = 12 + 7 * enemy_exposed; break;
                    case FROSTBOLT: score = 15 + 5 * (ready(LIGHTNING) || ready(METEOR) || ready(MAGMA_ORB))
                                               + 3 * enemy_exposed - 6 * enemy_slow; break;
                    case FIRE_BARRAGE: score = 20 + 3 * policy_.intercept; break;
                    case MAGMA_ORB: score = 23 + 8 * enemy_exposed; break;
                    case SWAP: score = stranded && info_.map.safe(their_position, obs.radius, obs.tick)
                                        ? 60 : enemy_exposed ? 0 : 4; break;
                    default: break;
                }
                if (target->shield_end > obs.tick && (skill == MAGMA_ORB || skill == FIRE_BARRAGE))
                    score -= 16;
                if (policy_.intercept && (skill == FIREBALL || skill == FIRE_BARRAGE)) {
                    for (const auto& t : threats) {
                        if (t.skill != SWAP && t.skill != MAGMA_ORB) continue;
                        const Vec intercept = t.position + t.velocity * (data.windup * DT + .1);
                        if (norm(intercept - self.pos) < 8 && dot(t.velocity, self.pos - t.position) > 0 &&
                            !blocked(self.pos, intercept, data.radius)) {
                            candidate(38, skill, intercept, move);
                        }
                    }
                }
                candidate(score, skill, point, move);
            } else switch (skill) {
                case SHOCKWAVE: {
                    const Vec point = aim(.10);
                    if (norm(point - self.pos) < 3.15) candidate(33 + 13 * enemy_exposed, skill, self.pos, move);
                    for (const auto& t : threats)
                        if (t.power >= 2 && norm(t.position + t.velocity * .10 - self.pos) < 2.9)
                            candidate(39, skill, self.pos, move);
                    break;
                }
                case RUSH: {
                    const Vec end = self.pos + heading * data.range;
                    if (distance > 1.6 && distance < data.range + .9 && !blocked(self.pos, end, BODY_R) &&
                        info_.map.safe(end, obs.radius, obs.tick))
                        candidate(22 + 7 * enemy_exposed, skill, aim(.23), move);
                    break;
                }
                case LIGHTNING: {
                    const Vec point = aim(.45);
                    if (norm(point - self.pos) < data.range && !blocked(self.pos, point, 0))
                        candidate(22 + 8 * enemy_slow + 14 * (target->hp <= 27), skill, point, move);
                    break;
                }
                case GRAVITY:
                    if (distance < data.range) candidate(21, skill, aim(data.windup * DT), move);
                    break;
                case METEOR:
                    if (distance <= data.range) {
                        for (const auto& f : obs.fields)
                            if (norm(their_position - f.pos) < f.radius && f.end_tick >= obs.tick + 15)
                                candidate(42, skill, f.pos, move);
                        candidate(16 + 13 * enemy_slow + 8 * enemy_exposed, skill, aim(.8), move);
                    }
                    break;
                case FIRE_MINE: {
                    const Vec point = aim(.45);
                    if (norm(point - self.pos) < 7 && info_.map.open(point, 0) &&
                        info_.map.safe(point, obs.radius, obs.tick))
                        candidate(16 + 7 * enemy_exposed, skill, point, move);
                    break;
                }
                case DRAIN:
                    if (self.hp < MAX_HP - 20 && distance > 6 && threats.empty() && norm(self.knockback) < .06 &&
                        info_.map.safe(self.pos, obs.radius, obs.tick))
                        candidate(34, skill, self.pos, {});
                    break;
                default: break;
            }
        }
        return best;
    }

private:
    struct Threat { Vec position, velocity; double radius; int skill, power; };
    Policy policy_;
    GameInfo info_;
    Build build_;

    bool owns(int s) const { return std::find(build_.begin(), build_.end(), s) != build_.end(); }

    bool blocked(Vec self, Vec target, double radius) const {
        const Vec delta = target - self;
        return !physics::walls(info_.map, self, unit(delta), radius, norm(delta)).empty();
    }
    bool near_wall_impact(Vec self, Vec target) const {
        const Vec dir = unit(target - self);
        double travel = norm(target - self), impact = travel;
        for (const auto& contact : physics::walls(info_.map, self, dir, SKILLS[FROSTBOLT].radius, travel))
            impact = std::min(impact, contact.time);
        return travel - impact < 2.2;
    }
    Vec safe_point(const Observation& obs, Vec origin) const {
        Vec best{};
        double score = INF;
        auto consider = [&](Vec point) {
            if (!info_.map.safe(point, obs.radius, obs.tick) || !info_.map.open(point)) return;
            const double cost = norm(origin - point) + .32 * norm(point);
            if (cost < score) { score = cost; best = point; }
        };
        consider({});
        for (const auto& island : info_.map.islands) {
            consider(island.pos);
            const Vec radial = unit(island.pos);
            for (int i = 1; i <= 8; ++i) {
                const double fraction = double(i) / 8;
                consider(island.pos - radial * (island.radius * .92 * fraction));
            }
        }
        for (double fraction : {.35, .65, .85})
            for (int i = 0; i < 12; ++i) consider(rotate({obs.radius * fraction, 0}, i * PI / 6));
        return best;
    }
    std::vector<Threat> incoming(const Observation& obs) const {
        std::vector<Threat> out;
        const auto& self = obs.self();
        for (const auto& shot : obs.projectiles) {
            if (obs.players[shot.owner].team == self.team) continue;
            const double lag = DT * (obs.tick - shot.sample_tick);
            if (lag * norm(shot.velocity) >= shot.remaining) continue;
            const Vec estimated = shot.pos + shot.velocity * lag;
            if (norm(estimated - self.pos) < 11)
                out.push_back({estimated, shot.velocity, shot.radius, shot.skill, shot.power});
        }
        return out;
    }
    static Vec simulated_velocity(const PlayerView& self, Vec move, int tick) {
        double speed = norm(self.knockback) > 5 ? 1.5 : self.cast >= 0 ? 2.5 : 5;
        if (self.slow_end > tick) speed *= .75;
        return self.knockback * .67 + move * speed;
    }
    Vec choose_move(const Observation& obs, Vec enemy, Vec heading, Vec home,
                    const std::vector<Threat>& threats) const {
        const auto& self = obs.self();
        const bool shore = info_.map.safe(self.pos, obs.radius, obs.tick);
        double best_cost = INF;
        Vec best{};
        const Vec tangent{-heading.y, heading.x};
        double range = policy_.preferred_range;
        if (owns(SHOCKWAVE) || owns(RUSH)) range -= 1.6;
        if (owns(LIGHTNING)) range += 1;
        const double direction = (obs.tick / 29) % 2 ? -1 : 1;
        for (int i = -1; i < 12; ++i) {
            const Vec move = i < 0 ? Vec{} : rotate(heading, i * PI / 6);
            const Vec velocity = simulated_velocity(self, move, obs.tick);
            const Vec next = self.pos + velocity * .28;
            double cost = policy_.center_weight * norm(next) + policy_.attack_range_weight *
                          std::abs(norm(next - enemy) - range) - .28 * direction * dot(move, tangent);
            if (!info_.map.safe(next, obs.radius, obs.tick)) cost += 10 + 4 * norm(next - home);
            if (!shore) cost += 3 * norm(next - home);
            if (blocked(self.pos, next, BODY_R)) cost += 9;
            for (const auto& t : threats) {
                const double danger = physics::contact(t.position - self.pos, t.velocity - velocity,
                                                       t.radius + BODY_R + .12, .38);
                if (danger < INF) cost += policy_.threat_weight * (1.3 - danger);
            }
            for (const auto& w : obs.warnings) {
                if (w.owner == self.seat || obs.players[w.owner].team == self.team || w.fire_tick < obs.tick)
                    continue;
                const Vec future = self.pos + velocity * std::min(.42, DT * (w.fire_tick - obs.tick));
                Vec closest = w.pos;
                if (w.skill == LIGHTNING)
                    closest += w.direction * std::clamp(dot(future - w.pos, w.direction), 0.0, w.range);
                if (norm(future - closest) < w.radius + BODY_R + .16) cost += 9;
            }
            if (cost < best_cost) { best_cost = cost; best = move; }
        }
        return best;
    }
};
} // namespace warlock_trial
#endif