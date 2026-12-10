#define WARLOCK_LAB
#include "v2.cpp"

#ifndef STYLE
#define STYLE 0
#endif

using namespace warlock;
using arena_bot::len;
using arena_bot::perp;
using arena_bot::clip;

struct Foil {
    GameInfo gi;
    arena_bot::Surface surface;
    Vec last;
    int turn = 1, change = 0, last_rune = -1;
    std::uint64_t rng = 202721;

    Build choose_build(const GameInfo&) {
        if (STYLE == 1) return {SHOCKWAVE, RUSH, HOOK};
        if (STYLE == 2) return {FROSTBOLT, SHIELD, LIGHTNING};
        if (STYLE == 3) return {ARCANE_LANCE, MAGMA_ORB, RUSH};
        if (STYLE == 4) return {SWAP, BOOMERANG, TELEPORT};
        return {METEOR, GRAVITY, WIND_STEP};
    }

    void init(const GameInfo& i) { gi = i; rng += i.seat * 419; }

    Vec lead(const PlayerView& p, int frame, double future) const {
        arena_bot::Body b{p.pos, p.knockback, {}};
        const double slow = p.slow_end > frame ? .35 : 1.;
        const Vec v = limit(p.velocity - p.knockback, p.rush_end > frame ? 12. : 5.);
        const int ticks = frame - p.sample_tick + int(std::ceil(future / DT));
        for (int k = 0; k < ticks; ++k) {
            const auto friction = surface.friction(b.pos, gi.initial_ring, k);
            arena_bot::advance_body(gi.map, b, v * slow);
            b.knock = b.knock * friction;
        }
        return b.pos;
    }

    Vec estimate(const ProjectileView& p, const Obs& o) {
        const double elapsed = (o.tick - p.sample_tick) * DT;
        return p.pos + p.velocity * elapsed;
    }

    Action decide(const Obs& o) {
        const auto& s = o.self();
        if (!s.alive) return {};
        surface = {&gi.map, o.tick, o.radius, o.tick > 160 ? .023 : 0.};
        if (o.tick >= change) {
            turn = -turn;
            change = o.tick + 8 + int(physics::next_random(rng) % 21);
        }
        const PlayerView* e = nullptr;
        Vec opponent{};
        double best = INF;
        int hostile = 0;
        for (const auto& p : o.players) if (p.alive && p.team != s.team) {
            ++hostile;
            const Vec q = lead(p, o.tick, .05);
            const double weight = len(q - s.pos) + .013 * p.hp;
            if (weight < best) { best = weight; opponent = q; e = &p; }
        }
        if (!e) return {};
        const double range = len(opponent - s.pos);
        const Vec ray = unit(opponent - s.pos);
        const Vec tangent = perp(ray) * turn;
        const Vec toward_home = unit(Vec{} - s.pos);
        Vec refuge = s.pos;
        double refuge_score = -INF;
        double preferred = STYLE == 1 ? 2.85 : STYLE == 2 ? 6.5 : STYLE == 0 ? 7.0 : 4.9;
        if (hostile > 1) preferred += 1.1;
        const double m = surface.margin(s.pos);
        auto test_refuge = [&](Vec p) {
            if (!gi.map.open(p, BODY_R + .08)) return;
            const double dist = len(p - s.pos);
            const double margin = surface.margin(p, 24);
            const double value = 1.5 * std::min(margin, 4.2) -
                .55 * dist - .13 * std::max(0., len(p) - o.radius * .55) +
                ((margin < 1.3 && !arena_bot::clear_path(gi.map, s.pos, p, BODY_R)) ? -1.5 : 0);
            if (value > refuge_score) { refuge_score = value; refuge = p; }
        };
        test_refuge(s.pos);
        test_refuge({});
        for (const auto& a : gi.map.islands) test_refuge(limit(a.pos, std::max(.0, o.radius - 1.4)));
        for (int i = 0; i < 16; ++i) {
            const Vec direction = rotate({1, 0}, i * PI / 8.0);
            for (double d : {1.95, 4.1, 6.9}) test_refuge(s.pos + direction * d);
        }
        Vec desired = ray * clip((range - preferred) / 2., -.95, .95) + tangent * .93;
        if (STYLE == 0) desired = desired * .8 + toward_home * .35;
        if (STYLE == 1 && range < 2.5) desired = desired * .6 + tangent * .5;
        if (m < 1.8) desired = desired * clip((m + .5) / 2.8) + unit(refuge - s.pos) * 1.5;
        if (range > 8.0 && m > 3.3 && STYLE == 1) desired = ray + tangent * .33;
        Vec goal = s.pos + limit(desired, 1.) * 3.3;
        bool rune = false;
        for (const auto& r : o.runes) {
            const double d = len(r.pos - s.pos);
            double contest = len(r.pos - opponent);
            if (surface.margin(r.pos, int(d * 5 + 6)) < .8 || d > contest + 2.6) continue;
            if ((m > -.3 || d < 3.4) && (MAX_HP - s.hp > 9. || d < 4.3)) {
                goal = r.pos;
                rune = true;
            }
        }

        auto ready = [&](int skill) {
            const auto& b = gi.builds.at(gi.seat);
            return s.cd_end[skill] <= o.tick && std::find(b.begin(), b.end(), skill) != b.end();
        };

        auto danger = [&](Vec input) {
            arena_bot::Body b{s.pos, s.knockback, {}};
            double risk = 0;
            std::vector<bool> struck(o.projectiles.size());
            for (int j = 0; j < 13; ++j) {
                const double slow = s.slow_end > o.tick + j ? .32 : 1.0;
                const double motion = arena_bot::speed_fraction(b.knock, s.cast >= 0 &&
                    s.cast != FIRE_BARRAGE && s.cast_end > o.tick + j, slow);
                const Vec old = b.pos;
                arena_bot::advance_body(gi.map, b, input * (RUN_V * motion));
                b.knock = b.knock * surface.friction(old, gi.initial_ring, j);
                const double depth = surface.margin(b.pos, j);
                risk += .6 * (depth < 0) + clip(1.1 - depth, 0., 4.) * .21;
                for (int k = 0; k < int(o.projectiles.size()); ++k) {
                    const auto& shot = o.projectiles[k];
                    if (o.players[shot.owner].team == s.team || struck[k] || (shot.skill == BOOMERANG &&
                        len(shot.velocity) < 16.)) continue;
                    const int elapsed = o.tick - shot.sample_tick + j;
                    if (elapsed * DT * len(shot.velocity) > shot.remaining) continue;
                    const Vec from = estimate(shot, o);
                    const Vec at = from + shot.velocity * (DT * j);
                    if (shot.skill != MAGMA_ORB && !arena_bot::clear_path(gi.map, shot.pos, at, shot.radius)) continue;
                    if (physics::contact(at - old, shot.velocity - (b.pos - old) / DT,
                        shot.radius + BODY_R + .15, DT) < INF && o.tick + j >= s.shield_end) {
                        risk += (4 + .32 * shot.damage + .21 * shot.knockback) / (1. + .08 * j);
                        struck[k] = true;
                    }
                }
                for (const auto& w : o.warnings) if (w.fire_tick == o.tick + j &&
                    (w.skill == METEOR || o.players[w.owner].team != s.team) &&
                    norm2(w.pos - b.pos) < std::pow(w.radius + BODY_R, 2)) risk += 20.0;
                for (const auto& f : o.fields) if (o.players[f.owner].team != s.team &&
                    f.end_at > o.tick + j && norm2(f.pos - b.pos) < std::pow(f.radius + BODY_R, 2)) risk += .45;
            }
            const double left = len(goal - b.pos);
            return risk + left * (rune ? 6.0 : 2.5) + .37 * len(input - last);
        };
        Vec move{};
        double movement_cost = INF;
        const auto try_move = [&](Vec d) {
            const double n = danger(d);
            if (n < movement_cost) { move = d; movement_cost = n; }
        };
        try_move({});
        try_move(unit(goal - s.pos));
        for (int k = 0; k < 16; ++k) try_move(rotate({1., 0.}, k * (PI / 8.0)));
        last = move;
        if (ready(SHIELD)) {
            for (const auto& p : o.projectiles) {
                if (o.players[p.owner].team == s.team) continue;
                const Vec q = estimate(p, o);
                if (p.skill != MAGMA_ORB && !arena_bot::clear_path(gi.map, p.pos, q, p.radius)) continue;
                if (physics::contact(q - s.pos, p.velocity - s.knockback - move * 5.,
                    p.radius + BODY_R + .16, .20) < INF) return {move, SHIELD, s.pos};
            }
        }
        if (s.cast >= 0 || s.gcd_end > o.tick || s.rush_end > o.tick) return {move};
        if (m < .7 && (ready(WIND_STEP) || ready(TELEPORT))) {
            const int spell = ready(TELEPORT) ? TELEPORT : WIND_STEP;
            const Vec land = physics::blink_landing(gi.map, s.pos, refuge, SKILLS[spell].range);
            if (surface.margin(land + s.knockback * .11) > m + .65) return {move, spell, refuge};
        }
        if (ready(RUSH) && (m < -.6 || (STYLE == 1 && range > 2.25 && range < 5.15))) {
            const Vec aim = m < -.6 ? refuge : lead(*e, o.tick, .26);
            const Vec land = s.pos + limit(aim - s.pos, 4.8);
            if (surface.margin(land, 8) > std::max(m + 1., -.15) ||
                (m > 1.8 && arena_bot::clear_path(gi.map, s.pos, land, BODY_R))) return {move, RUSH, aim};
        }
        const Vec near = lead(*e, o.tick, .12);
        if (ready(SHOCKWAVE) && norm2(near - s.pos) < 3.25 * 3.25) return {move, SHOCKWAVE, s.pos};
        if (ready(LIGHTNING) && range < 11.8) {
            const Vec at = lead(*e, o.tick, .45);
            if (arena_bot::clear_path(gi.map, s.pos, at, .0)) return {move, LIGHTNING, at};
        }
        if (ready(GRAVITY) && range < 16.8 &&
            (range < 7. || len(e->velocity) < 2.8 || s.hp < 85.)) return {move, GRAVITY, lead(*e, o.tick, .49)};
        if (ready(METEOR) && range < 18.1 && range > 3.4) {
            return {move, METEOR, lead(*e, o.tick, .76)};
        }
        if (ready(SWAP) && range < 17.5 && m < -1.0 && surface.margin(opponent) > 1.1) {
            return {move, SWAP, lead(*e, o.tick, .15 + range / 35.)};
        }
        for (int skill : {FROSTBOLT, HOOK, ARCANE_LANCE, MAGMA_ORB, BOOMERANG, FIREBALL}) {
            if (!ready(skill)) continue;
            const auto& b = SKILLS[skill];
            const Vec aim = lead(*e, o.tick, b.windup * DT + range / b.speed * .89);
            if (len(aim - s.pos) > b.range || (skill == ARCANE_LANCE && range > 6.7)) continue;
            if (skill != MAGMA_ORB && !arena_bot::clear_path(gi.map, s.pos, aim, b.radius) &&
                (skill != FROSTBOLT || range > 7.3)) continue;
            if (e->shield_end >= o.tick + int(b.windup + range / b.speed / DT) &&
                range < 7.0 && skill != FROSTBOLT) continue;
            return {move, skill, aim};
        }
        return {move};
    }
};
WARLOCK_MAIN(Foil)

