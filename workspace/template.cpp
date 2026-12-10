#include "warlock.hpp"

struct Bot {
    warlock::GameInfo info;
    warlock::Build chosen;

    warlock::Build choose_build(const warlock::GameInfo& gi) {
        using namespace warlock;
        switch (gi.seat % 4) {
            case 0: return {FROSTBOLT, LIGHTNING, TELEPORT};
            case 1: return {SHIELD, SWAP, FIRE_MINE};
            case 2: return {GRAVITY, METEOR, FROSTBOLT};
            default: return {FIRE_BARRAGE, LIGHTNING, RUSH};
        }
    }

    void init(const warlock::GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    warlock::Action decide(const warlock::Observation& obs) {
        using namespace warlock;
        const auto& self = obs.self();
        const PlayerView* enemy = nullptr;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == self.team) continue;
            if (!enemy || norm2(p.pos - self.pos) < norm2(enemy->pos - self.pos)) enemy = &p;
        }
        if (!enemy) return {};
        const bool safe = info.map.safe(self.pos, obs.radius, obs.tick);
        Vec retreat;
        if (!info.map.islands.empty())
            retreat = {std::copysign(std::max(.1, obs.radius * .55), self.pos.x), 0};
        const Vec toward = unit(enemy->pos - self.pos);
        const Vec sidestep{-toward.y, toward.x};
        const double distance = norm(enemy->pos - self.pos);
        Action action;
        if (!safe || norm(self.pos) > obs.radius * .76) action.move = unit(retreat - self.pos);
        else action.move = limit(toward * std::clamp((distance - 5.0) / 2.0, -.8, .8) +
                                 sidestep * ((obs.tick / 23) % 2 ? .6 : -.6), 1);
        const auto ready = [&](int skill) {
            return self.cd_end[skill] <= obs.tick && std::find(chosen.begin(), chosen.end(), skill) != chosen.end();
        };
        if (ready(SHIELD)) for (const auto& bullet : obs.projectiles) {
            if (obs.players[bullet.owner].team == self.team) continue;
            const Vec estimate = bullet.pos + bullet.velocity * (DT * (obs.tick - bullet.sample_tick));
            if (physics::contact(estimate - self.pos, bullet.velocity - self.velocity,
                                 bullet.radius + .65, .25) < INF)
                return {action.move, SHIELD, self.pos};
        }
        if (self.gcd_end > obs.tick || self.cast >= 0 || self.rush_end > obs.tick) return action;
        if (!safe && ready(TELEPORT)) return {action.move, TELEPORT, retreat};
        if (!safe && ready(RUSH)) return {action.move, RUSH, retreat};
        const Vec aim = enemy->pos + limit(enemy->velocity * (.20 + distance / 23.0), 3);
        if (distance < 3.2 && ready(SHOCKWAVE)) return {action.move, SHOCKWAVE, self.pos};
        if (ready(METEOR)) return {action.move, METEOR, aim};
        if (ready(GRAVITY)) return {action.move, GRAVITY, aim};
        if (ready(LIGHTNING)) return {action.move, LIGHTNING, aim};
        if (ready(SWAP) && (!safe || distance < 5)) return {action.move, SWAP, aim};
        if (ready(FIRE_MINE) && distance < 7) return {action.move, FIRE_MINE, aim};
        if (ready(FIRE_BARRAGE) && distance < 13) return {action.move, FIRE_BARRAGE, aim};
        if (ready(FROSTBOLT)) return {action.move, FROSTBOLT, aim};
        if (ready(FIREBALL)) return {action.move, FIREBALL, aim};
        return action;
    }
};

WARLOCK_MAIN(Bot)