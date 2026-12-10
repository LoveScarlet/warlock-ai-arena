#include "warlock.hpp"
#include <cstdlib>

using namespace warlock;

namespace {

constexpr int HORIZON = 14;
inline double envd(const char* k, double d) {
    const char* v = std::getenv(k);
    return v ? std::atof(v) : d;
}
inline int patience_ticks() {
    static const int v = std::getenv("PATIENCE") ? std::atoi(std::getenv("PATIENCE")) : 55;
    return v;
}

inline double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

} // namespace

struct Bot {
    GameInfo info;
    Build chosen;
    int team = 0;
    int nplayers = 2;

    struct Track {
        Vec pos{}, vel{};
        int seen = -100;
        double hp = MAX_HP;
        bool alive = false;
        int shield_end = 0, slow_end = 0, armor_end = 0, rush_end = 0;
        int casting_tick = -1000; // last tick we saw them mid-cast
        std::array<int, SKILL_COUNT> used{};
        std::array<bool, SKILL_COUNT> owns{}; // skills we have seen them use
    };
    std::vector<Track> tr;
    int tick = 0;
    int strafe = 1, flip_at = 0;
    int target = -1;
    bool aimed_at = false;
    std::uint64_t rng = 0x243F6A8885A308D3ULL;

    double frand() {
        rng += UINT64_C(0x9e3779b97f4a7c15);
        std::uint64_t z = rng;
        z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
        z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
        return double((z ^ (z >> 31)) >> 11) / 9007199254740992.0;
    }

    bool has(int s) const {
        return std::find(chosen.begin(), chosen.end(), s) != chosen.end();
    }

    Build choose_build(const GameInfo&) {
        if (const char* env = std::getenv("WARLOCK_BUILD")) {   // TEST-ONLY
            Build b; std::string t(env); size_t i = 0;
            while (i < t.size()) {
                size_t j = t.find(',', i); if (j == std::string::npos) j = t.size();
                b.push_back(std::atoi(t.substr(i, j - i).c_str())); i = j + 1;
            }
            if (valid_build(b)) return b;
        }
        // One fixed loadout for every map, mode and seat: blink to survive the ring,
        // lightning for near-undodgeable damage, drain for heal + 2s of armour.
        return {TELEPORT, LIGHTNING, DRAIN};
    }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
        team = gi.teams.at(gi.seat);
        nplayers = gi.count;
        tr.assign(gi.count, Track{});
    }

    // ---------------------------------------------------------------- helpers
    Vec tpos(int seat) const {
        const Track& t = tr[seat];
        return t.pos + t.vel * ((tick - t.seen) * DT);
    }
    double tdist(int seat, Vec from) const { return norm(tpos(seat) - from); }

    bool heavy_hitter(int seat) const {
        const auto& o = tr[seat].owns;
        return o[MAGMA_ORB] || o[METEOR] || o[SHOCKWAVE] || o[RUSH] || o[FIRE_MINE] || o[HOOK] || o[FIREBALL];
    }

    bool enemy_shield(int seat, int at_tick) const {
        const Track& t = tr[seat];
        if (t.shield_end > at_tick) return true;
        return t.used[SHIELD] > 0 && tick - t.used[SHIELD] < 80;
    }

    void update(const Observation& obs) {
        for (const auto& p : obs.players) {
            if (p.seat >= (int)tr.size()) continue;
            Track& t = tr[p.seat];
            t.pos = p.pos; t.vel = p.velocity; t.seen = p.sample_tick;
            t.hp = p.hp; t.alive = p.alive;
            t.shield_end = p.shield_end; t.slow_end = p.slow_end;
            t.armor_end = p.armor_end; t.rush_end = p.rush_end;
            if (p.cast == SKILL_COUNT) t.casting_tick = tick;
        }
        auto note = [&](int owner, int skill) {
            if (owner < 0 || owner >= (int)tr.size() || obs.players[owner].team == team) return;
            tr[owner].used[skill] = tick;
            tr[owner].owns[skill] = true;
        };
        for (const auto& s : obs.projectiles) note(s.owner, s.skill);
        for (const auto& f : obs.fields) note(f.owner, GRAVITY);
        for (const auto& m : obs.mines) note(m.owner, FIRE_MINE);
        for (const auto& w : obs.warnings) note(w.owner, w.skill);
        // a shield we can see directly
        for (const auto& p : obs.players)
            if (p.seat < (int)tr.size() && p.team != team && p.shield_end > p.sample_tick) tr[p.seat].owns[SHIELD] = true;
    }

    double lead_time(int skill, double dist) const {
        const auto& s = SKILLS[skill];
        double t = s.windup * DT;
        switch (skill) {
        case LIGHTNING: t += 6 * DT; break;
        case METEOR: t += 20 * DT; break;
        case GRAVITY: t += 6 * DT; break;
        case SHOCKWAVE: t = 2 * DT; break;
        case RUSH: t += 0.2; break;
        default: break;
        }
        if (s.speed > 0) t += dist / s.speed;
        return t;
    }

    // Area skills want a half lead (covers "keeps going" and "stops"); narrow skills need a full lead.
    double lead_factor(int skill) const {
        static const double narrow = std::getenv("LF_NARROW") ? std::atof(std::getenv("LF_NARROW")) : 1.0;
        static const double area = std::getenv("LF_AREA") ? std::atof(std::getenv("LF_AREA")) : 0.55;
        static const double beam = std::getenv("LF_BEAM") ? std::atof(std::getenv("LF_BEAM")) : 1.0;
        switch (skill) {
        case METEOR: case GRAVITY: case FIRE_MINE: return area;
        case LIGHTNING: return beam;
        default: return narrow;
        }
    }

    double perp_speed(int seat, Vec from) const {
        const Vec p = tpos(seat);
        const Vec to = unit(p - from);
        const Vec v = tr[seat].vel;
        return std::abs(v.x * to.y - v.y * to.x);
    }

    Vec aim_at(const Observation& obs, const PlayerView& me, int seat, int skill, double maxlead) {
        const Vec p = tpos(seat);
        const double d = norm(p - me.pos);
        Vec lead = tr[seat].vel * (lead_time(skill, d) * lead_factor(skill));
        if (norm(lead) > maxlead) lead = unit(lead) * maxlead;
        Vec q = p + lead;
        // a target near the rim is forced inward: aim where it must go
        const double R = obs.radius * 0.90;
        const double r = norm(q);
        if (r > R && r > EPS) q = q * (R / r);
        return q;
    }

    // ---------------------------------------------------------------- threats
    struct Threat {
        Vec pos, vel;
        double radius = 0;
        double weight = 0;
        double knockback = 0;
        bool moving = true;
        int end_tick = 0;
    };
    std::vector<Threat> threats;

    void gather_threats(const Observation& obs, const PlayerView& me) {
        threats.clear();
        for (const auto& s : obs.projectiles) {
            if (s.owner < (int)obs.players.size() && obs.players[s.owner].team == team) continue;
            if (s.skill == SWAP && s.reflected == false && false) continue;
            Threat t;
            const double stale = (tick - s.sample_tick) * DT;
            t.pos = s.pos + s.velocity * stale;
            t.vel = s.velocity;
            t.radius = s.radius + BODY_R + 0.12;
            static const double kw = envd("TW", 1.0);
            t.weight = (25 + s.damage * 2.0 + s.knockback * 0.6) * kw;
            t.knockback = s.knockback;
            t.moving = true;
            threats.push_back(t);
        }
        for (const auto& w : obs.warnings) {
            if (w.skill != METEOR) continue;
            Threat t;
            t.pos = w.pos; t.radius = w.radius + BODY_R + 0.25;
            t.weight = (w.owner == me.seat) ? 45.0 : 90.0;
            t.knockback = SKILLS[METEOR].knockback * 0.8;
            t.moving = false; t.end_tick = w.fire_tick;
            threats.push_back(t);
        }
        for (const auto& f : obs.fields) {
            if (obs.players[f.owner].team == team) continue;
            Threat t;
            t.pos = f.pos; t.radius = f.radius + BODY_R + 0.3;
            t.weight = 30.0;
            t.moving = false; t.end_tick = f.end_tick;
            threats.push_back(t);
        }
        for (const auto& m : obs.mines) {
            if (obs.players[m.owner].team == team) continue;
            if (m.detonate_at < 0) continue;
            Threat t;
            t.pos = m.pos; t.radius = SKILLS[FIRE_MINE].radius + BODY_R + 0.2;
            t.weight = 80.0;
            t.knockback = SKILLS[FIRE_MINE].knockback;
            t.moving = false; t.end_tick = (int)m.detonate_at + 1;
            threats.push_back(t);
        }
    }

    // metres of safe ground between p and the nearest lava; negative means p is in lava
    double safety(Vec p, double R, int t) const {
        double m = (R - 0.7) - norm(p);
        if (!info.map.islands.empty()) {
            double best = -INF;
            if (t < info.map.bridge_until && std::abs(p.x) <= info.map.bridge_length &&
                std::abs(p.y) <= info.map.bridge_width)
                best = std::min(info.map.bridge_length - std::abs(p.x), info.map.bridge_width - std::abs(p.y));
            for (const auto& a : info.map.islands)
                best = std::max(best, a.radius - norm(p - a.pos));
            m = std::min(m, best - 0.3);
        }
        return std::max(m, -50.0);  // keep the cost finite so a fully-lava frame still picks a heading
    }

    double ring_cost(double r, double R) const {
        static const double k = envd("SOFT", 0.56);
        const double soft = R * k;
        if (r > R - 0.7) return 150.0 + (r - (R - 0.7)) * 80.0;
        if (r > soft) return 1.5 + (r - soft) * 6.0;
        return 0.9 * (r / std::max(soft, 0.5)) * (r / std::max(soft, 0.5));
    }

    double safe_cost(Vec p, double R, int t) const {
        const double m = safety(p, R, t);
        double c = ring_cost(norm(p), R);
        if (m < 0) c += 170.0 - m * 90.0;
        else if (m < 2.2) c += (2.2 - m) * 7.0;
        return c;
    }

    struct Plan { Vec move; double cost; };

    double sim_cost(const Observation& obs, const PlayerView& me, Vec dir, int tgt,
                    double frac, double dmin, double dmax, bool has_rune, Vec rune) const {
        Vec p = me.pos, kb = me.knockback;
        const double fr = info.map.friction(me.pos, obs.radius, info.initial_ring, tick);
        double c = 0;
        for (int i = 0; i < HORIZON; ++i) {
            double f = frac;
            if (norm2(kb) > RUN_V * RUN_V) f = std::min(f, 0.30);
            if (me.slow_end > tick + i) f *= 0.40;
            const Vec v = dir * (RUN_V * f) + kb;
            p += v * DT;
            kb = kb * fr;
            const double R = std::max(0.0, obs.radius - 0.03 * (i + 1));
            c += safe_cost(p, R, tick + i);
            if (!info.map.open(p)) c += 12.0;
            for (const auto& t : threats) {
                if (t.moving) {
                    const Vec tp = t.pos + t.vel * ((i + 1) * DT);
                    if (norm(tp - p) < t.radius) {
                        c += t.weight;
                        if (t.knockback > 0) kb += unit(t.vel) * t.knockback;  // I get thrown
                    }
                } else if (tick + i <= t.end_tick && norm(t.pos - p) < t.radius) {
                    c += t.weight;
                    if (t.knockback > 0) kb += unit(p - t.pos) * t.knockback;
                }
            }
        }
        if (tgt >= 0) {
            const Vec tp = tr[tgt].pos + tr[tgt].vel * ((tick - tr[tgt].seen + HORIZON) * DT);
            const double d = norm(p - tp);
            const double w = safety(p, obs.radius, tick + HORIZON) > 1.5 ? 1.0 : 0.2;
            if (d < dmin) c += (dmin - d) * 3.5 * w;
            else if (d > dmax) c += (d - dmax) * 3.0 * w;
        }
        if (has_rune) c += 2.2 * norm(p - rune);
        const double crowd = obs.players.size() > 2 ? 12.0 : 7.0;
        const double cw = obs.players.size() > 2 ? 2.6 : 2.0;
        for (const auto& q : obs.players) {
            if (q.seat == me.seat || !q.alive || q.team == team) continue;
            if (q.seat == tgt) continue;
            const double d = norm(tpos(q.seat) - p);
            if (d < crowd) c += (crowd - d) * cw;
        }
        return c;
    }

    Plan plan_move(const Observation& obs, const PlayerView& me, int tgt, double frac,
                   double dmin, double dmax, bool has_rune, Vec rune) {
        if (tick >= flip_at) {
            strafe = -strafe;
            flip_at = tick + 9 + (int)(frand() * 14);
        }
        Vec toward{1, 0};
        if (tgt >= 0) toward = unit(tpos(tgt) - me.pos);
        const Vec perp{-toward.y, toward.x};
        const double w_tow = aimed_at ? 3.0 : 0.6;
        const double w_perp = aimed_at ? 3.0 : 0.5;
        Plan best{{0, 0}, INF};
        for (int a = 0; a < 16; ++a) {
            const Vec dir = rotate({1, 0}, 2 * PI * a / 16);
            double c = sim_cost(obs, me, dir, tgt, frac, dmin, dmax, has_rune, rune);
            c += w_tow * std::abs(dot(dir, toward)) - w_perp * dot(dir, perp) * strafe;
            // Long-range intent: even when knockback owns the next half second, prefer the
            // heading that walks back into the ring once it settles.
            const double m_far = safety(me.pos + dir * 3.5, obs.radius, tick);
            if (m_far < 0) c += 30.0 - m_far * 50.0;
            else if (m_far < 2.2) c += (2.2 - m_far) * 4.0;
            if (c < best.cost) best = {dir, c};
        }
        double c = sim_cost(obs, me, Vec{}, tgt, frac, dmin, dmax, has_rune, rune) + 1.5;
        {
            const double m_far = safety(me.pos, obs.radius, tick);
            if (m_far < 0) c += 30.0 - m_far * 50.0;
            else if (m_far < 2.2) c += (2.2 - m_far) * 4.0;
        }
        if (c < best.cost) best = {Vec{}, c};
        return best;
    }

    bool threatened(const Observation& obs, const PlayerView& me, Vec move, double frac, int horizon) const {
        Vec p = me.pos, kb = me.knockback;
        const double fr = info.map.friction(me.pos, obs.radius, info.initial_ring, tick);
        for (int i = 0; i < horizon; ++i) {
            double f = frac;
            if (norm2(kb) > RUN_V * RUN_V) f = std::min(f, 0.30);
            if (me.slow_end > tick + i) f *= 0.40;
            p += (move * (RUN_V * f) + kb) * DT;
            kb = kb * fr;
            for (const auto& t : threats) {
                if (t.moving) {
                    const Vec tp = t.pos + t.vel * ((i + 1) * DT);
                    if (norm(tp - p) < t.radius - 0.05) return true;
                } else if (tick + i <= t.end_tick && norm(t.pos - p) < t.radius - 0.05) return true;
            }
        }
        return false;
    }

    double incoming_hit(const Observation& obs, const PlayerView& me, double horizon) const {
        // soonest hostile projectile contact time (seconds), or -1
        double best = -1;
        for (const auto& s : obs.projectiles) {
            if (obs.players[s.owner].team == team) continue;
            const double stale = (tick - s.sample_tick) * DT;
            const Vec tp = s.pos + s.velocity * stale;
            const double t = physics::contact(tp - me.pos, s.velocity - me.velocity,
                                              s.radius + BODY_R + 0.05, horizon);
            if (t < INF && (best < 0 || t < best)) best = t;
        }
        return best;
    }

    // ---------------------------------------------------------------- blink
    Vec best_blink(const Observation& obs, const PlayerView& me, int skill, bool rune_only, bool has_rune, Vec rune) {
        const double range = SKILLS[skill].range;
        Vec best_p = me.pos;
        double best_c = INF;
        for (int a = 0; a < 24; ++a) {
            const Vec dir = rotate({1, 0}, 2 * PI * a / 24);
            for (double f : {1.0, 0.8, 0.6, 0.4, 0.2}) {
                const Vec want = me.pos + dir * (range * f);
                const Vec p = physics::blink_landing(info.map, me.pos, want, range);
                if (norm(p - me.pos) < 0.5) continue;
                if (!info.map.open(p)) continue;
                const double r = norm(p);
                const double m = safety(p, obs.radius, tick);
                double c = 2.5 * r / std::max(obs.radius, 1.0);
                // Landing in lava is bad, but landing 7 m closer to the ring is still far
                // better than walking the whole way: never refuse a blink for lack of a clean spot.
                if (m < 0) c += 30.0 - m * 9.0;
                for (const auto& q : obs.players) {
                    if (q.seat == me.seat || !q.alive || q.team == team) continue;
                    const double d = norm(tpos(q.seat) - p);
                    c += 9.0 / (2.0 + d);
                    if (d < 4.0) c += (4.0 - d) * 4.0;
                }
                if (has_rune) {
                    const double d = norm(p - rune);
                    c += rune_only ? d * 2.0 : 4.0 / (1.0 + d);
                }
                if (c < best_c) { best_c = c; best_p = p; }
            }
        }
        return best_p;
    }

    // Is this blink worth spending the cooldown right now?
    bool blink_helps(const Observation& obs, const PlayerView& me, Vec land) const {
        if (norm(land - me.pos) < 1.0) return false;
        const double now = safety(me.pos, obs.radius, tick);
        const double then = safety(land, obs.radius, tick);
        if (then > 0.3) return true;
        return then > now + 1.5;  // still in lava, but meaningfully closer to the ring
    }

    // ---------------------------------------------------------------- casting
    bool try_skill(int s, const Observation& obs, const PlayerView& me, int tgt, Action& out) {
        if (!has(s) || me.cd_end[s] > tick) return false;
        const auto& sk = SKILLS[s];
        const Vec tp = tpos(tgt);
        const double d = norm(tp - me.pos);
        const bool sh = enemy_shield(tgt, tick + sk.windup + 4);
        const Vec aim = aim_at(obs, me, tgt, s, s == METEOR ? 3.4 : 4.0);
        const Vec delta = aim - me.pos;
        switch (s) {
        case LIGHTNING: {
            if (d > 14.5 || sh) return false;
            const Vec dir = unit(delta);
            double range = sk.range;
            for (const auto& w : physics::walls(info.map, me.pos, dir, 0, range))
                range = std::min(range, w.time);
            if (dot(tp - me.pos, dir) > range - 0.5) return false;
            // only worth the cooldown when the target is committed or slow across the line
            const Track& e = tr[tgt];
            const bool committed = e.slow_end > tick + 8 || tick - e.casting_tick <= 8 ||
                                   norm2(e.vel) > 9.0 || norm2(e.vel) < 2.0;
            const bool patience = me.cd_end[LIGHTNING] + patience_ticks() < tick;
            if (!committed && perp_speed(tgt, me.pos) > 3.4 && !patience) return false;
            out = {out.move, s, aim};
            return true;
        }
        case METEOR: {
            if (d > 15.2 || d < 3.6 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case GRAVITY: {
            if (d > 13.0 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case MAGMA_ORB: {
            if (d > 16.0 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case ARCANE_LANCE: {
            if (d > 11.0 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case HOOK: {
            if (d > 14.5 || d < 2.5 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case SHOCKWAVE: {
            bool any = false;
            for (const auto& q : obs.players) {
                if (q.seat == me.seat || !q.alive || q.team == team) continue;
                const Vec qp = tpos(q.seat);
                if (norm(qp - me.pos) < sk.radius + BODY_R - 0.35) any = true;
            }
            if (!any) {
                // defensive: clear incoming fire
                for (const auto& pj : obs.projectiles) {
                    if (obs.players[pj.owner].team == team) continue;
                    const Vec pp = pj.pos + pj.velocity * ((tick - pj.sample_tick) * DT);
                    if (norm(pp - me.pos) < sk.radius - 0.3 && norm(pp - me.pos) < 2.6) { any = true; break; }
                }
            }
            if (!any) return false;
            out = {out.move, s, me.pos + (tp - me.pos)};
            if (norm2(out.target - me.pos) <= EPS) out.target = me.pos + Vec{1, 0};
            return true;
        }
        case RUSH: {
            if (d > 5.6 || d < 1.4 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case FIRE_MINE: {
            if (d > 7.5) return false;
            // The enemy cannot see an unfused mine, and a fused one only 4 ticks before it
            // blows: put it where they are about to stand, a little on my side of them.
            static const double pull_in = envd("MINE_IN", 0.0);
            Vec p = tp + tr[tgt].vel * 0.42 - unit(tp - me.pos) * pull_in;
            const Vec rel = p - me.pos;
            if (norm(rel) > 6.6) p = me.pos + unit(rel) * 6.6;
            if (norm(p - me.pos) < 1.4) p = me.pos + unit(tp - me.pos) * 1.4;
            if (!info.map.open(p, 0)) return false;
            if (norm(p) > obs.radius - 0.3) return false;
            if (info.map.safe(me.pos, obs.radius, tick) == false) return false;
            out = {out.move, s, p};
            return true;
        }
        case FIRE_BARRAGE: {
            if (d > 8.6 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case BOOMERANG: {
            if (d > 10.5 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case FROSTBOLT: {
            if (d > 16.5 || sh) return false;
            if (tr[tgt].slow_end > tick + 12) return false;
            out = {out.move, s, aim};
            return true;
        }
        case SWAP: {
            const bool me_safe = info.map.safe(me.pos, obs.radius, tick);
            const bool en_safe = info.map.safe(tp, obs.radius, tick);
            if (!(me_safe && !en_safe) && !(norm(me.pos) > obs.radius - 2.0 && en_safe)) return false;
            if (d > 15.0 || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        case FIREBALL: {
            // The enemy only sees my shot 0.2 s after it leaves; inside ~8 m that leaves
            // them less than the 0.81 m they need to sidestep, so accuracy collapses beyond it.
            static const double fr = envd("FIRE_RANGE", 15.0);
            if (d > (obs.players.size() > 2 ? std::min(fr, 11.5) : fr) || sh) return false;
            out = {out.move, s, aim};
            return true;
        }
        default: return false;
        }
    }

    Action decide(const Observation& obs) {
        tick = obs.tick;
        const PlayerView& me = obs.self();
        if (!me.alive) return Action{};
        if (tr.size() != obs.players.size()) { tr.assign(obs.players.size(), Track{}); target = -1; }
        team = me.team;
        update(obs);
        gather_threats(obs, me);

        const bool safe_now = info.map.safe(me.pos, obs.radius, obs.tick);

        // ---- target ----
        int best = -1;
        double best_score = INF;
        for (const auto& p : obs.players) {
            if (p.seat == me.seat || !p.alive || p.team == team) continue;
            const double d = tdist(p.seat, me.pos);
            double score = d + (obs.players.size() > 2 ? 0.08 : 0.05) * tr[p.seat].hp;
            if (tr[p.seat].hp < 45.0) score -= 4.0;          // finish them: rank is what scores
            if (enemy_shield(p.seat, tick + 6)) score += 2.5; // shots into a shield are wasted
            if (p.seat == target) score -= 3.0;
            if (score < best_score) { best_score = score; best = p.seat; }
        }
        if (best >= 0) target = best;
        if (target < 0) {
            Action a;
            a.move = norm(me.pos) > 1.0 ? unit(me.pos) * -1.0 : Vec{};
            return a;
        }

        // ---- rune ----
        bool has_rune = false;
        Vec rune{};
        {
            double bd = INF;
            for (const auto& r : obs.runes) {
                const double d = norm(r.pos - me.pos);
                if (d < bd) { bd = d; rune = r.pos; has_rune = true; }
            }
            if (has_rune) {
                double ed = INF;
                for (const auto& p : obs.players) {
                    if (p.seat == me.seat || !p.alive || p.team == team) continue;
                    ed = std::min(ed, norm(tpos(p.seat) - rune));
                }
                if (bd > ed + 2.5) has_rune = false;
                else if (me.hp > 150.0 && bd > 9.0) has_rune = false;
            }
        }

        // ---- preferred range ----
        // In a brawl every enemy is a shooter: distance is the only dodge time I get.
        const bool ffa = obs.players.size() > 2;
        double dmin = ffa ? 10.5 : 8.0, dmax = ffa ? 15.0 : 12.5;
        if (has(SHOCKWAVE)) { dmin = 1.8; dmax = 3.3; }
        else if (has(RUSH)) { dmin = 3.0; dmax = 5.0; }
        else if (has(FIRE_BARRAGE)) { dmin = 4.5; dmax = 8.0; }
        else if (has(FIRE_MINE)) { dmin = 4.0; dmax = 6.5; }
        if (has(FIRE_MINE) && me.cd_end[FIRE_MINE] <= tick + 25) {
            dmin = std::min(dmin, ffa ? 6.4 : 4.8);
            dmax = std::min(dmax, ffa ? 7.3 : 6.4);
        }
        dmax = std::min(dmax, obs.radius * 1.25);
        dmin = std::min(dmin, dmax - 1.5);
        if (obs.radius < 6.0) { dmin = std::min(dmin, 3.0); dmax = std::min(dmax, 5.0); }

        const bool casting = me.cast >= 0;
        // an enemy that just started a windup is about to fire at me: keep full speed, strafe
        aimed_at = false;
        for (const auto& q : obs.players) {
            if (q.seat == me.seat || !q.alive || q.team == team) continue;
            if (tick - tr[q.seat].casting_tick <= 5 && norm(tpos(q.seat) - me.pos) < 13.0) aimed_at = true;
        }
        Action act;
        Plan plan = plan_move(obs, me, target, casting ? 0.5 : 1.0, dmin, dmax, has_rune, rune);
        act.move = plan.move;

        const bool gcd_free = me.gcd_end <= tick && me.cast < 0 && me.rush_end <= tick;

        // ---- shield (usable any time) ----
        if (has(SHIELD) && me.cd_end[SHIELD] <= tick && (me.gcd_end - tick) <= 5) {
            const double hit = incoming_hit(obs, me, 0.28);
            bool want = hit >= 0;
            for (const auto& w : obs.warnings)
                if (w.skill == METEOR && w.owner != me.seat && norm(w.pos - me.pos) < w.radius + BODY_R + 0.4
                    && w.fire_tick - tick <= 7) want = true;
            if (!want) {
                // Their windup is visible (4 ticks late). If they carry something that throws me
                // out of the ring, the shield is worth more than the cooldown.
                for (const auto& q : obs.players) {
                    if (q.seat == me.seat || !q.alive || q.team == team) continue;
                    if (tick - tr[q.seat].casting_tick <= 2 && heavy_hitter(q.seat) &&
                        norm(tpos(q.seat) - me.pos) < 12.5) want = true;
                }
            }
            if (want) { act.skill = SHIELD; act.target = me.pos; return act; }
        }

        if (!gcd_free) return act;

        // ---- panic blink: a heavy hit is about to land and it would throw me out of the ring ----
        {
            const double hit = incoming_hit(obs, me, 0.16);
            if (hit >= 0) {
                double worst = 0;
                Vec throw_dir{};
                for (const auto& pj : obs.projectiles) {
                    if (obs.players[pj.owner].team == team) continue;
                    const Vec pp = pj.pos + pj.velocity * ((tick - pj.sample_tick) * DT);
                    if (norm(pp - me.pos) < pj.radius + BODY_R + 1.2 && pj.knockback > worst) {
                        worst = pj.knockback;
                        throw_dir = unit(pj.velocity);
                    }
                }
                const double slide = worst * DT / (1.0 - 0.88);
                const bool ejected = norm(me.pos + throw_dir * slide) > obs.radius - 0.6;
                if (worst >= 20.0 && ejected) {
                    for (int s : {TELEPORT, WIND_STEP}) {
                        if (!has(s) || me.cd_end[s] > tick) continue;
                        const Vec land = best_blink(obs, me, s, false, has_rune, rune);
                        if (blink_helps(obs, me, land)) {
                            act.skill = s; act.target = land;
                            return act;
                        }
                    }
                }
            }
        }

        // ---- escape ----
        if (!safe_now || safety(me.pos, obs.radius, tick) < 0.9) {
            for (int s : {TELEPORT, WIND_STEP}) {
                if (!has(s) || me.cd_end[s] > tick) continue;
                const Vec land = best_blink(obs, me, s, false, has_rune, rune);
                if (blink_helps(obs, me, land)) {
                    act.skill = s; act.target = land;
                    return act;
                }
            }
            if (has(RUSH) && me.cd_end[RUSH] <= tick) {
                act.skill = RUSH;
                act.target = me.pos + (norm(me.pos) > EPS ? unit(me.pos) * -1.0 : Vec{1, 0});
                return act;
            }
        }
        if (has_rune && norm(rune - me.pos) < 9.0 && (me.hp < 115.0 || norm(rune - me.pos) < 4.5)) {
            for (int s : {TELEPORT, WIND_STEP}) {
                if (!has(s) || me.cd_end[s] > tick) continue;
                if (norm(rune - me.pos) > SKILLS[s].range) continue;
                const Vec land = physics::blink_landing(info.map, me.pos, rune, SKILLS[s].range);
                if (norm(land - rune) < 0.6 && safety(land, obs.radius, tick) > 0.0) {
                    act.skill = s; act.target = rune;
                    return act;
                }
            }
        }

        // ---- drain ----
        if (has(DRAIN) && me.cd_end[DRAIN] <= tick && me.hp < 112.0 &&
            safety(me.pos, obs.radius, tick) > 2.0 && norm2(me.knockback) < 0.5) {
            bool ok = !threatened(obs, me, Vec{}, 1.0, 14);
            for (const auto& p : obs.players) {
                if (p.seat == me.seat || !p.alive || p.team == team) continue;
                if (tdist(p.seat, me.pos) < 10.5) ok = false;
                if (tick - tr[p.seat].casting_tick <= 8) ok = false;
            }
            for (const auto& pj : obs.projectiles) {
                if (obs.players[pj.owner].team == team) continue;
                if (norm(pj.pos - me.pos) < 12.0) ok = false;
            }
            if (ok) { act.skill = DRAIN; act.target = me.pos; act.move = Vec{}; return act; }
        }

        // ---- offensive rotation ----
        static const int order[] = {METEOR, LIGHTNING, GRAVITY, MAGMA_ORB, ARCANE_LANCE, HOOK,
                                    SHOCKWAVE, RUSH, SWAP, FIRE_MINE, FIRE_BARRAGE, BOOMERANG,
                                    FROSTBOLT, FIREBALL};
        const double hit_t = incoming_hit(obs, me, 0.20);
        for (int s : order) {
            static const bool hb = envd("HIT_BLOCK", 1.0) > 0.5;
            if (hb && s != SHOCKWAVE && hit_t >= 0) break;  // dodge first
            static const bool block = envd("AIM_BLOCK", 1.0) > 0.5;
            if (block && aimed_at && SKILLS[s].windup >= 3 && s != FIRE_BARRAGE) continue;  // keep my speed
            Action cand = act;
            if (!try_skill(s, obs, me, target, cand)) continue;
            const double frac = (s == FIRE_BARRAGE || s == SHIELD) ? 1.0 : 0.5;
            // re-plan movement at casting speed; drop the cast if that walk gets me hit
            if (frac < 1.0) {
                const Plan slow = plan_move(obs, me, target, frac, dmin, dmax, has_rune, rune);
                cand.move = slow.move;
            }
            if (s != SHOCKWAVE && threatened(obs, me, cand.move, frac, 8)) continue;
            return cand;
        }
        return act;
    }
};

WARLOCK_MAIN(Bot)
