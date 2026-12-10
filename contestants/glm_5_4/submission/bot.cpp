#include "warlock.hpp"
#include <random>

// Frost/Meteor/Wind-step control bot: per-tick sampled movement evaluation with
// full projectile extrapolation, lead prediction with persistence estimate,
// frost -> meteor chain, emergency blink.
using namespace warlock;

struct Bot {
    GameInfo info;
    bool has[SKILL_COUNT] = {};
    std::mt19937_64 rng;
    Vec last_move{};
    struct Hist { int tick; Vec pos; };
    std::array<std::vector<Hist>, MAX_PLAYERS> hist{};

    struct Foe { int seat; Vec pos, vol, kb; double hp; int slow_end, shield_end, cast; double lead, marg, dist; };
    struct Threat { Vec pos, vel, target; double radius, dmg; int skill, owner; double remaining; bool live, returning; };

    std::vector<Foe> foes;
    std::vector<Threat> threats;
    const Observation* obs = nullptr;
    bool rune_wanted = false;
    Vec rune_pos{};
    Vec desired_dir{};
    int juke_until = -1;
    double juke_sign = 1;

    Build choose_build(const GameInfo&) { return {FROSTBOLT, LIGHTNING, SHIELD}; }

    void init(const GameInfo& gi) {
        info = gi;
        for (int s : gi.builds.at(gi.seat)) has[s] = true;
        Vec sp = gi.spawns.at(gi.seat);
        rng.seed(0x1234567ULL + (std::uint64_t)(gi.seat + 1) * 7919ULL +
                 (std::uint64_t)(std::abs(sp.x) * 1000) + (std::uint64_t)(std::abs(sp.y) * 137));
    }
    double rnd(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }
    bool ready(int skill) const { return has[skill] && obs->self().cd_end[skill] <= obs->tick; }
    double ring_at(int dt) const { return obs->radius - (info.initial_ring - 3.0) / 500.0 * dt; }
    static double sq(double x) { return x * x; }

    // Distance from p to the nearest lava (negative when inside lava).
    double margin(Vec p, double ring, int tick) const {
        const Map& m = info.map;
        double best = ring - norm(p);
        if (!m.islands.empty()) {
            double island = -INF;
            if (tick < m.bridge_until && std::abs(p.x) <= m.bridge_length && std::abs(p.y) <= m.bridge_width)
                island = std::min(m.bridge_length - std::abs(p.x), m.bridge_width - std::abs(p.y));
            for (const auto& a : m.islands) island = std::max(island, a.radius - norm(p - a.pos));
            best = std::min(best, island);
        }
        return best;
    }

    Vec slide(Vec q) const {
        const Map& m = info.map;
        const double b = m.bound - BODY_R;
        for (int it = 0; it < 3; ++it) {
            bool changed = false;
            if (std::abs(q.x) > b) { q.x = std::copysign(b, q.x); changed = true; }
            if (std::abs(q.y) > b) { q.y = std::copysign(b, q.y); changed = true; }
            for (const auto& w : m.walls) {
                const Vec d = q - w.pos;
                const double r = w.radius + BODY_R, n = norm(d);
                if (n < r) { q = w.pos + (n > EPS ? d / n : Vec{1, 0}) * r; changed = true; }
            }
            if (!changed) break;
        }
        return q;
    }

    Vec step_body(Vec p, Vec& kb, Vec vol, double ring, int tick) const {
        p = slide(p + (vol + kb) * DT);
        kb = kb * info.map.friction(p, ring, info.initial_ring, tick);
        if (norm2(kb) < .0025) kb = {};
        return p;
    }

    Vec extrapolate(Vec p, Vec& kb, Vec vol, double seconds, double ring, int tick) const {
        const int steps = (int)std::ceil(seconds / DT - EPS);
        for (int i = 0; i < steps; ++i) p = step_body(p, kb, vol, ring, tick + i);
        return p;
    }

    void step_shot(Threat& s) const {
        if (!s.live) return;
        if (s.skill == ARCANE_LANCE) s.vel = unit(s.target - s.pos) * SKILLS[ARCANE_LANCE].speed;
        else if (s.skill == BOOMERANG && s.returning)
            s.vel = unit(s.target - s.pos) * (SKILLS[BOOMERANG].speed * .5);
        double left = DT;
        for (int guard = 0; left > EPS && s.live && guard < 4; ++guard) {
            double tmin = INF;
            Vec n{};
            if (s.skill != MAGMA_ORB && norm2(s.vel) > EPS)
                for (const auto& h : physics::walls(info.map, s.pos, s.vel, s.radius, left))
                    if (h.time < tmin) { tmin = h.time; n = h.normal; }
            if (tmin < INF) {
                s.pos += s.vel * tmin;
                left -= tmin;
                s.remaining -= norm(s.vel) * tmin;
                if (s.skill == FIREBALL) {
                    const double inward = dot(s.vel, n);
                    if (inward < -EPS) { s.vel = s.vel - n * (2 * inward); s.pos += n * 1e-4; }
                    else s.vel = s.vel * -1;
                } else { s.live = false; break; }
            } else {
                s.pos += s.vel * left;
                s.remaining -= norm(s.vel) * left;
                left = 0;
            }
        }
        if (s.remaining <= EPS) s.live = false;
    }

    double persistence(int seat) const {
        const auto& h = hist[seat];
        if (h.size() < 6) return 0.6;
        const double net = norm(h.back().pos - h.front().pos);
        double path = 0;
        for (size_t i = 1; i < h.size(); ++i) path += norm(h[i].pos - h[i - 1].pos);
        if (path < 1e-3) return 0.4;
        return std::clamp(0.15 + 0.5 * net / path, 0.2, 0.6);
    }

    // Predict foe position `ticks` ahead; extra slow window [slow_from, slow_to) in ticks
    // relative to now models my own frostbolt still in flight.
    Vec predict(const Foe& f, double ticks, double slow_from = 1e9, double slow_to = -1e9) const {
        Vec p = f.pos, kb = f.kb;
        const bool slowed_now = f.slow_end > obs->delayed_tick;
        Vec base = f.vol * f.lead * (slowed_now ? 1 / .3 : 1.0);
        const int steps = (int)std::ceil(ticks - EPS);
        for (int i = 0; i < steps; ++i) {
            const int tick = obs->tick + i;
            double scale = 1.0;
            if (tick < f.slow_end || (i >= slow_from && i < slow_to)) scale = .3;
            p = step_body(p, kb, base * scale, ring_at(i + 1), tick);
        }
        return p;
    }
    // Ticks until my frostbolt in flight reaches the foe (-1 if none).
    double frost_eta(const Foe& f) const {
        double best = -1;
        for (const auto& s : obs->projectiles) {
            if (s.owner != obs->seat || s.skill != FROSTBOLT) continue;
            const double d = norm(f.pos - (s.pos + s.velocity * (DT * (obs->tick - s.sample_tick))));
            const double eta = d / SKILLS[FROSTBOLT].speed / DT;
            if (best < 0 || eta < best) best = eta;
        }
        return best;
    }

    const Foe* nearest_foe(Vec p) const {
        const Foe* best = nullptr;
        for (const auto& f : foes) if (!best || norm2(f.pos - p) < norm2(best->pos - p)) best = &f;
        return best;
    }

    const Foe* pick_foe() const {
        const Foe* best = nullptr;
        if (foes.size() > 1)
            for (const auto& f : foes)
                if (f.hp < 50 && f.dist < 16 && (!best || f.dist < best->dist)) best = &f;
        if (best) return best;
        for (const auto& f : foes) if (!best || f.dist < best->dist) best = &f;
        return best;
    }

    bool clear_line(Vec from, Vec to, double radius) const {
        const Vec d = to - from;
        const double len = norm(d);
        if (len < EPS) return true;
        return physics::walls(info.map, from, d / len * 23.0, radius, len / 23.0 + EPS).empty();
    }

    bool in_enemy_field(const PlayerView& self) const {
        for (const auto& f : obs->fields)
            if (obs->players[f.owner].team != self.team && f.end_tick > obs->tick &&
                norm2(self.pos - f.pos) < sq(f.radius + BODY_R)) return true;
        return false;
    }

    double evaluate(const Vec& move, const PlayerView& self, int horizon, int& hit_tick) {
        Vec p = self.pos, kb = self.knockback;
        std::vector<Threat> shots = threats;
        double cost = 0;
        hit_tick = -1;
        const bool casting = self.cast >= 0;
        for (int t = 1; t <= horizon; ++t) {
            const int tick = obs->tick + t;
            const double ring = ring_at(t);
            double frac = 1.0;
            if (casting && self.cast_end >= tick) frac = 0.5;
            if (norm2(kb) > RUN_V * RUN_V) frac = 0.30;
            if (self.slow_end >= tick) frac *= 0.3;
            const Vec vel = move * (RUN_V * frac) + kb;
            for (auto& s : shots) {
                if (!s.live) continue;
                const double tc = physics::contact(s.pos - p, s.vel - vel, s.radius + BODY_R, DT);
                if (std::isfinite(tc)) {
                    cost += 45.0 * (s.dmg + 6) / 18.0 * (1.0 - 0.5 * (t - 1) / horizon);
                    if (hit_tick < 0) hit_tick = t;
                    s.live = false;
                } else {
                    const double tn = physics::contact(s.pos - p, s.vel - vel, s.radius + BODY_R + 0.6, DT);
                    if (std::isfinite(tn)) cost += 5.0;
                }
                step_shot(s);
            }
            p = step_body(p, kb, move * (RUN_V * frac), ring, tick);
            const double m = margin(p, ring, tick);
            if (m < 0) cost += 60 + 8 * (-m);
            else if (m < 2.5) cost += (2.5 - m) * 2.5;
            for (const auto& f : foes) {
                const double d = norm(p - f.pos);
                if (d < 7.0) cost += (7.0 - d) * 2.0;
                if (f.cast == SKILL_COUNT && d < 9.0) cost += 6.0;
            }
            for (const auto& f : obs->fields)
                if (obs->players[f.owner].team != self.team && f.end_tick > tick &&
                    norm2(p - f.pos) < sq(f.radius + BODY_R + 0.4)) cost += 8.0;
            for (const auto& mn : obs->mines)
                if (obs->players[mn.owner].team != self.team && norm2(p - mn.pos) < sq(2.4 + BODY_R + 0.5)) cost += 20.0;
            for (const auto& w : obs->warnings)
                if (obs->players[w.owner].team != self.team && w.fire_tick > tick &&
                    norm2(p - w.pos) < sq(w.radius + BODY_R + 0.6)) cost += 25.0;
            if (t == horizon / 2 || t == horizon)
                for (const auto& f : foes) {
                    const Vec dir = unit(p - f.pos);
                    if (norm2(dir) < EPS) continue;
                    const double m2 = margin(p + dir * 11.0, ring, tick);
                    if (m2 < 0) cost += 20.0;
                    else if (m2 < 2.0) cost += 6.0;
                    const double m3 = margin(p + dir * 16.0, ring, tick);
                    if (m3 < 0) cost += 6.0;
                }
            cost += 2.5 * sq(norm(p) / std::max(ring, 1.0));
        }
        const Foe* near = nearest_foe(self.pos);
        if (near) {
            cost += 0.6 * std::abs(norm(p - near->pos) - (foes.size() > 1 ? 12.5 : 10.0));
            if (near->dist < 18.0) cost += 1.2 * std::abs(dot(move, unit(near->pos - self.pos)));
            cost -= 3.0 * dot(move, desired_dir);
        }
        cost -= 0.15 * dot(move, last_move);
        if (rune_wanted) cost -= 7.0 * dot(move, unit(rune_pos - self.pos));
        cost += rnd(0, 2.0);
        return cost;
    }

    bool try_blink(Action& act, const PlayerView& self) {
        const int tick = obs->tick;
        const int skill = has[WIND_STEP] ? WIND_STEP : (has[TELEPORT] ? TELEPORT : -1);
        if (skill < 0 || !ready(skill) || in_enemy_field(self)) return false;
        const double range = SKILLS[skill].range;
        const double fr = info.map.friction(self.pos, obs->radius, info.initial_ring, tick);
        const Vec rest = self.knockback * (0.4 * DT / (1 - fr));  // residual knockback after blink
        auto score_of = [&](Vec land) {
            Vec final = land + rest;
            double score = margin(final, ring_at(3), tick + 3) * 4.0;
            for (const auto& s : threats) {
                const double dd = norm(s.pos + s.vel * (3 * DT) - final);
                if (dd < 3.0) score -= (3.0 - dd) * 8;
            }
            for (const auto& f : foes) {
                const double dd = norm(f.pos - final);
                if (dd < 7) score -= (7 - dd) * 3;
            }
            for (const auto& w : obs->warnings) {
                if (obs->players[w.owner].team == self.team) continue;
                const double dd = norm(w.pos - final);
                if (dd < 3.5) score -= (3.5 - dd) * 15;
            }
            for (const auto& f : obs->fields) {
                if (obs->players[f.owner].team == self.team) continue;
                const double dd = norm(f.pos - final);
                if (dd < f.radius + BODY_R + 0.5) score -= 20;
            }
            return score;
        };
        const double current = score_of(self.pos);
        Vec best = self.pos;
        double best_score = current;
        for (int k = 0; k < 24; ++k)
            for (double dist : {range, range * 0.6}) {
                const Vec dir = rotate({1, 0}, 2 * PI * k / 24);
                const Vec land = physics::blink_landing(info.map, self.pos, self.pos + dir * dist, range);
                if (norm2(land - self.pos) < 0.25) continue;
                const double score = score_of(land);
                if (score > best_score + 1e-9) { best_score = score; best = land; }
            }
        if (norm2(best - self.pos) < 0.25) return false;
        act.skill = skill;
        act.target = best;
        return true;
    }

    // Would a new projectile from `from` toward `aim` clash with an enemy shot mid-flight?
    bool would_clash(Vec from, Vec aim, int skill) const {
        const Vec delta = aim - from;
        const double len = norm(delta);
        if (len < EPS) return false;
        const Vec dir = delta / len;
        const double flight = std::min(len, SKILLS[skill].range) / SKILLS[skill].speed + SKILLS[skill].windup * DT;
        for (const auto& t : threats) {
            const Vec rel = from - t.pos, relv = dir * SKILLS[skill].speed - t.vel;
            const double tc = physics::contact(rel, relv, SKILLS[skill].radius + t.radius + .05, flight + DT);
            if (!std::isfinite(tc)) continue;
            const Vec at = from + dir * (SKILLS[skill].speed * std::max(0.0, tc - SKILLS[skill].windup * DT));
            if (norm(at - aim) > 2.0) return true;  // clash far from the target wastes the shot
        }
        return false;
    }

    bool imminent_hit(const PlayerView& self, double horizon_ticks) const {
        for (const auto& t : threats)
            if (std::isfinite(physics::contact(t.pos - self.pos, t.vel - self.velocity, t.radius + BODY_R + 0.1,
                                                horizon_ticks * DT))) return true;
        return false;
    }

    void choose_cast(Action& act, const PlayerView& self) {
        const int tick = obs->tick;
        if (self.gcd_end > tick || self.cast >= 0 || self.rush_end > tick) return;
        if (imminent_hit(self, 8)) return;
        const Foe* tgt = pick_foe();
        if (!tgt) return;
        const double d = tgt->dist;
        const double delay = tick - obs->delayed_tick;
        const bool shielded = tgt->shield_end > tick + 1; (void)shielded;
        const bool slowed = tgt->slow_end >= tick + 26;
        const bool tumbling = norm2(tgt->kb) > 49;
        const bool meteor_up = ready(METEOR);
        const int frost_cd = self.cd_end[FROSTBOLT] - tick;
        const double eta = frost_eta(*tgt);
        const bool frost_incoming = eta >= 0 && eta < 16;
        const int free_at = tgt->shield_end > 0 ? tgt->shield_end + 80 : 0;
        const bool shield_on_cd = free_at > tick;
        if (meteor_up && d < 17 &&
            (slowed || tumbling || tgt->marg < 3.0 || tgt->hp <= 42 || frost_incoming || shield_on_cd ||
             (!has[FROSTBOLT] || frost_cd > 45))) {
            act.skill = METEOR;
            act.target = frost_incoming ? predict(*tgt, 23 + delay, eta, eta + 27) : predict(*tgt, 23 + delay);
            return;
        }
        if (!shield_on_cd && ready(FIREBALL) && d < 16) {
            // their reactive shield may be available: bait it with the free fireball first
            const double ft = SKILLS[FIREBALL].windup + d / SKILLS[FIREBALL].speed / DT;
            const Vec aim = predict(*tgt, ft + delay);
            if (clear_line(self.pos, aim, SKILLS[FIREBALL].radius) && !would_clash(self.pos, aim, FIREBALL)) {
                act.skill = FIREBALL;
                act.target = aim;
                return;
            }
        }
        if (has[FROSTBOLT] && ready(FROSTBOLT) && d < 17) {
            const double ft = SKILLS[FROSTBOLT].windup + d / SKILLS[FROSTBOLT].speed / DT;
            const Vec aim = frost_incoming ? predict(*tgt, ft + delay, eta, eta + 27) : predict(*tgt, ft + delay);
            if (!would_clash(self.pos, aim, FROSTBOLT)) {
                act.skill = FROSTBOLT;
                act.target = aim;
                return;
            }
        }
        if (has[MAGMA_ORB] && ready(MAGMA_ORB) && d < 16) {
            const double ft = SKILLS[MAGMA_ORB].windup + d / SKILLS[MAGMA_ORB].speed / DT;
            act.skill = MAGMA_ORB;
            act.target = predict(*tgt, ft + delay);
            return;
        }
        if (has[LIGHTNING] && ready(LIGHTNING) && d < 15) {
            act.skill = LIGHTNING;
            act.target = frost_incoming ? predict(*tgt, 9 + delay, eta, eta + 27) : predict(*tgt, 9 + delay);
            return;
        }
        if (ready(FIREBALL) && d < 16) {
            const double ft = SKILLS[FIREBALL].windup + d / SKILLS[FIREBALL].speed / DT;
            const Vec aim = predict(*tgt, ft + delay);
            if (clear_line(self.pos, aim, SKILLS[FIREBALL].radius)) {
                act.skill = FIREBALL;
                act.target = aim;
                return;
            }
        }
        if (has[GRAVITY] && ready(GRAVITY) && d < 14 && !shielded && (slowed || d < 9 || tumbling)) {
            act.skill = GRAVITY;
            act.target = predict(*tgt, 11 + delay);
            return;
        }
        if (meteor_up && d < 17 && !shielded) {
            act.skill = METEOR;
            act.target = predict(*tgt, 23 + delay);
        }
    }

    Action decide(const Observation& o) {
        obs = &o;
        const auto& self = o.self();
        const int tick = o.tick;
        Action act;
        foes.clear();
        threats.clear();
        for (const auto& p : o.players) {
            if (!p.alive || p.team == self.team || p.seat == self.seat) continue;
            auto& h = hist[p.seat];
            if (h.empty() || h.back().tick != p.sample_tick) {
                h.push_back({p.sample_tick, p.pos});
                if (h.size() > 24) h.erase(h.begin());
            }
            Foe f;
            f.seat = p.seat;
            f.hp = p.hp;
            f.slow_end = p.slow_end;
            f.shield_end = p.shield_end;
            f.cast = p.cast;
            f.vol = p.velocity - p.knockback;
            f.kb = p.knockback;
            f.pos = extrapolate(p.pos, f.kb, f.vol, (tick - p.sample_tick) * DT, o.radius, tick);
            f.lead = persistence(p.seat);
            f.marg = margin(f.pos, o.radius, tick);
            f.dist = norm(f.pos - self.pos);
            foes.push_back(f);
        }
        for (const auto& s : o.projectiles) {
            if (o.players[s.owner].team == self.team) continue;
            Threat t;
            t.pos = s.pos;
            t.vel = s.velocity;
            t.radius = s.radius;
            t.dmg = s.damage;
            t.skill = s.skill;
            t.owner = s.owner;
            t.remaining = s.remaining;
            t.live = true;
            t.returning = s.skill == BOOMERANG && norm2(s.velocity) < sq(SKILLS[BOOMERANG].speed * 0.75);
            t.target = t.skill == ARCANE_LANCE || t.returning ? self.pos : Vec{};
            if (t.returning && !foes.empty()) t.target = foes.front().pos;
            const int age = tick - s.sample_tick;
            for (int i = 0; i < age && t.live; ++i) step_shot(t);
            if (t.live) threats.push_back(t);
        }
        rune_wanted = false;
        if (!o.runes.empty()) {
            const auto& r = o.runes.front();
            const double mine = norm(r.pos - self.pos);
            bool ok = true;
            const double slack = foes.size() > 1 ? 1.0 : 8.0;
            for (const auto& f : foes)
                if (norm(r.pos - f.pos) < mine - slack && !(self.hp < 70 && f.hp > self.hp)) ok = false;
            if (ok || mine < 6.0) {
                rune_wanted = true;
                rune_pos = r.pos;
            }
        }
        // emergency blink
        bool emergency = false;
        const bool in_lava = !info.map.safe(self.pos, o.radius, tick);
        if (in_lava) emergency = true;
        if (norm(self.knockback) > 12) {
            const double fr = info.map.friction(self.pos, o.radius, info.initial_ring, tick);
            const Vec landing = self.pos + self.knockback * (DT / (1 - fr));
            if (margin(landing, ring_at(20), tick + 20) < 0.5) emergency = true;
        }
        for (const auto& w : o.warnings)
            if (o.players[w.owner].team != self.team && w.fire_tick - tick <= 6 &&
                norm(self.pos - w.pos) < sq(w.radius - 0.3)) emergency = true;
        if (emergency) try_blink(act, self);
        if (act.skill < 0 && !in_lava) choose_cast(act, self);
        if (has[SHIELD] && ready(SHIELD) && self.shield_end <= tick) {
            bool danger = false;
            const Vec my_vel = self.velocity;
            for (const auto& t : threats) {
                // save the shield for heavy knockback shots (fireball/magma/hook/lance/boomerang)
                const double horizon = self.slow_end > tick ? 10.0 : 7.0;  // cannot dodge while slowed
                const double tc = physics::contact(t.pos - self.pos, t.vel - my_vel, t.radius + BODY_R + 0.05, horizon * DT);
                if (std::isfinite(tc) && (t.dmg >= 10 || t.skill == MAGMA_ORB || t.skill == HOOK ||
                    t.skill == BOOMERANG || t.skill == FROSTBOLT || t.skill == ARCANE_LANCE)) { danger = true; break; }
            }
            for (const auto& w : o.warnings)
                if (o.players[w.owner].team != self.team && w.fire_tick > tick && w.fire_tick - tick <= 8 &&
                    norm2(self.pos - w.pos) < sq(w.radius + BODY_R + 0.5)) danger = true;
            for (const auto& f : foes) {
                if (f.dist < 4.2 && (f.cast == SKILL_COUNT || norm2(f.kb) > 100)) danger = true;
                // pre-emptive shield: enemy info is 4 ticks stale, so a windup-3 shot fired from
                // inside ~11 m is already airborne when its cast becomes visible.
            }
            if (danger) { act.skill = SHIELD; act.target = self.pos + Vec{1, 0}; }
        }
        // movement: strafe around the nearest foe with random jukes
        if (tick >= juke_until) {
            juke_sign = rnd(0, 1) < 0.5 ? 1 : -1;
            juke_until = tick + (int)rnd(3, 8);
        }
        desired_dir = last_move;
        if (const Foe* near = nearest_foe(self.pos)) {
            const Vec u = unit(near->pos - self.pos);
            const Vec perp{-u.y * juke_sign, u.x * juke_sign};
            const double radial = std::clamp((near->dist - (foes.size() > 1 ? 12.5 : 10.0)) / 4.0, -1.0, 1.0);
            desired_dir = unit(perp + u * radial);
        }
        // movement
        Vec best_move = last_move;
        double best_cost = INF;
        int best_hit = -1;
        const int horizon = 14;
        for (int k = 0; k < 16; ++k) {
            const Vec move = rotate({1, 0}, 2 * PI * k / 16);
            int hit_tick = -1;
            const double cost = evaluate(move, self, horizon, hit_tick);
            if (cost < best_cost) { best_cost = cost; best_move = move; best_hit = hit_tick; }
        }
        if (best_hit > 0 && best_hit <= 2 && act.skill < 0 && !emergency) {
            // cannot dodge an imminent hit by running: blink if possible
            Action blink;
            if (try_blink(blink, self)) act = blink;
        }
        last_move = best_move;
        act.move = best_move;
        return act;
    }
};

WARLOCK_MAIN(Bot)
