// Warlock AI Arena bot (claude_sonnet). Single file, C++17, includes only warlock.hpp.
#include "warlock.hpp"

using namespace warlock;

#ifndef BV
#define BV 2
#endif
#ifndef FFA_D10
#define FFA_D10 90   // preferred distance (x10, metres) to the target when more than one enemy is alive
#endif
#ifndef CROWD10
#define CROWD10 6    // penalty weight (x10) for ending close to a non-target enemy
#endif
#ifndef WC10
#define WC10 5       // edge-avoidance base weight (x10) on open-disc maps
#endif
#ifndef WCI10
#define WCI10 15     // edge-avoidance base weight (x10) on maps with islands
#endif
constexpr double FFA_D = FFA_D10 / 10.0, CROWD = CROWD10 / 10.0;

namespace {
constexpr int K = 14;      // look-ahead ticks for the movement planner
constexpr int NDIR = 16;

struct Proj { Vec pos, vel; double r, remaining, dmg, kb; int k0; };
struct Beam { Vec org, dir; double range, r, dmg, kb; int k; };
struct Blast { Vec pos; double r, dmg, kb; int k; };
struct Zone { Vec pos; double r; int k0, k1; double cost; };

struct MoveEval { Vec dir; double score = 1e18, haz = 0; };

double seg_dist(Vec a, Vec b, Vec p) {
    const Vec ab = b - a;
    const double l2 = norm2(ab);
    const double s = l2 > EPS ? std::clamp(dot(p - a, ab) / l2, 0.0, 1.0) : 0.0;
    return norm(p - (a + ab * s));
}
}

struct Bot {
    GameInfo info;
    Build chosen;
    Vec prev_move{};

    // per-tick context
    int t = 0;
    double R = 14;
    PlayerView me;
    std::vector<const PlayerView*> foes;
    const PlayerView* tgt = nullptr;
    Vec tgt_now{};
    bool go_rune = false;
    Vec rune_pos{};
    std::vector<Proj> shots;
    std::vector<Beam> beams;
    std::vector<Blast> blasts;
    std::vector<Zone> zones;

    Build choose_build(const GameInfo&) {
#if BV == 0
        return {RUSH, SHOCKWAVE, MAGMA_ORB};
#elif BV == 1
        return {RUSH, SHOCKWAVE, SHIELD};
#elif BV == 2
        return {FROSTBOLT, RUSH, SHOCKWAVE};
#elif BV == 3
        return {SHIELD, SHOCKWAVE, FROSTBOLT};
#elif BV == 4
        return {RUSH, SHOCKWAVE, LIGHTNING};
#else
        return {FROSTBOLT, SHOCKWAVE, MAGMA_ORB};
#endif
    }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
    }

    // ---------- helpers ----------
    bool has(int s) const { return std::find(chosen.begin(), chosen.end(), s) != chosen.end(); }
    bool ready(int s) const { return has(s) && me.cd_end[s] <= t; }
    bool foe_has(const PlayerView& e, int s) const {
        const auto& b = info.builds[e.seat];
        return std::find(b.begin(), b.end(), s) != b.end();
    }
    bool foe_ready(const PlayerView& e, int s) const { return foe_has(e, s) && e.cd_end[s] <= t + 2; }

    double margin(Vec p, double ring, int tick) const {
        double m = ring - norm(p);
        if (!info.map.islands.empty()) {
            double b = -1e9;
            for (const auto& c : info.map.islands) b = std::max(b, c.radius - norm(p - c.pos));
            if (tick < info.map.bridge_until)
                b = std::max(b, std::min(info.map.bridge_length - std::abs(p.x),
                                         info.map.bridge_width - std::abs(p.y)));
            m = std::min(m, b);
        }
        return m;
    }

    Vec knock_landing(Vec p, Vec dir, double kb, int k) const {
        const Vec d = unit(dir);
        double v = kb;
        for (int i = 0; i < 80 && v > 0.05; ++i) {
            const Vec np = p + d * (v * DT);
            if (!info.map.open(np)) break;
            p = np;
            v *= info.map.friction(p, R, info.initial_ring, t + k + i);
        }
        return p;
    }

    Vec predict(const PlayerView& e, double ahead, double lead = 0.85) const {
        const double n = (t - e.sample_tick) + ahead;
        Vec vol = e.velocity - e.knockback;
        if (norm(vol) > 5.5) vol = unit(vol) * 5.0;
        vol = vol * lead;
        Vec p = e.pos, kb = e.knockback;
        const int whole = int(std::floor(n));
        for (int i = 0; i < whole; ++i) {
            p += (vol + kb) * DT;
            kb = kb * info.map.friction(p, R, info.initial_ring, t);
        }
        p += (vol + kb) * (DT * (n - whole));
        const double lim = info.map.bound - BODY_R;
        p.x = std::clamp(p.x, -lim, lim);
        p.y = std::clamp(p.y, -lim, lim);
        return p;
    }

    bool blocked(Vec a, Vec b, double r) const {
        for (const auto& w : info.map.walls)
            if (seg_dist(a, b, w.pos) < w.radius + r) return true;
        return false;
    }

    bool ally(int seat) const { return seat == me.seat || (seat >= 0 && seat < info.count && info.teams[seat] == me.team); }

    // ---------- threat model ----------
    void gather(const Observation& obs) {
        shots.clear(); beams.clear(); blasts.clear(); zones.clear();
        for (const auto& s : obs.projectiles) {
            if (ally(s.owner)) continue;
            const int dt = t - s.sample_tick;
            Proj p;
            p.pos = s.pos + s.velocity * (DT * dt);
            p.vel = s.velocity;
            p.r = s.radius;
            p.remaining = s.remaining - norm(s.velocity) * DT * dt;
            p.dmg = s.damage; p.kb = s.knockback; p.k0 = 0;
            if (p.remaining > 0) shots.push_back(p);
        }
        for (const PlayerView* ep : foes) {
            const PlayerView& e = *ep;
            if (e.cast < 0 || e.cast >= SKILL_COUNT) continue;
            const int s = e.cast;
            const auto& sk = SKILLS[s];
            const int f = e.cast_end;
            if (sk.power > 0 || s == FIRE_BARRAGE) {
                const int fire = s == FIRE_BARRAGE ? f - 5 : f;
                const Vec origin = predict(e, fire - e.sample_tick - (t - e.sample_tick));
                Proj p;
                p.vel = e.aim * sk.speed;
                p.r = sk.radius + (s == FIRE_BARRAGE ? 0.3 : 0);
                p.remaining = sk.range;
                p.dmg = s == FIRE_BARRAGE ? 12 : sk.damage;
                p.kb = s == FIRE_BARRAGE ? 12 : sk.knockback;
                int k0 = fire - t;
                p.pos = origin;
                if (k0 < 0) { p.pos = origin + p.vel * (DT * -k0); p.remaining -= sk.speed * DT * -k0; k0 = 0; }
                p.k0 = k0;
                if (p.remaining > 0) shots.push_back(p);
            } else if (s == LIGHTNING) {
                const int k = f + 6 - t;
                if (k >= 0) {
                    Beam b{predict(e, f - t), e.aim, sk.range, sk.radius, sk.damage, sk.knockback, k};
                    beams.push_back(b);
                }
            } else if (s == METEOR) {
                const int k = f + 21 - t;
                if (k >= 0) blasts.push_back({e.target, sk.radius, sk.damage, sk.knockback, k});
            } else if (s == GRAVITY) {
                const int k0 = std::max(0, f - t);
                zones.push_back({e.target, sk.radius + BODY_R + 0.4, k0, k0 + 36, 1.5});
            }
        }
        for (const auto& w : obs.warnings) {
            if (ally(w.owner)) continue;
            const int k = w.fire_tick - t;
            if (k < 0) continue;
            const auto& sk = SKILLS[w.skill];
            if (w.skill == LIGHTNING) beams.push_back({w.pos, w.direction, w.range, sk.radius, sk.damage, sk.knockback, k});
            else if (w.skill == METEOR) blasts.push_back({w.pos, sk.radius, sk.damage, sk.knockback, k});
        }
        for (const auto& m : obs.mines) {
            if (ally(m.owner)) continue;
            if (m.detonate_at >= 0) {
                const int k = int(std::ceil(m.detonate_at - t));
                if (k >= 0) blasts.push_back({m.pos, SKILLS[FIRE_MINE].radius, 12, 18.5, k});
            } else {
                zones.push_back({m.pos, 1.95, std::max(0, m.arm_tick - t - 1), std::max(0, m.expire_tick - t), 6.0});
            }
        }
        for (const auto& f : obs.fields) {
            if (ally(f.owner)) continue;
            zones.push_back({f.pos, f.radius + BODY_R + 0.4, 0, std::max(0, f.end_tick - t), 1.5});
        }
    }

    double hit_cost(double dmg, double kb, Vec at, Vec dir, int k) const {
        double c = 3.0 * dmg;
        if (kb > 1) {
            const Vec land = knock_landing(at, dir, kb, k);
            const double m = margin(land, R - 0.2, t + k);
            if (m < 0.3) c += 18 + 5 * std::min(4.0, 0.3 - m);
        }
        return c;
    }

    // hazard of a path; also returns earliest hit tick of any projectile (for shield decisions)
    double hazard(const Vec* path, int* first_shot_hit = nullptr, double shield_r = 0) const {
        double h = 0;
        int first = 99;
        for (const auto& s : shots) {
            const double spd = norm(s.vel);
            for (int k = s.k0; k < K; ++k) {
                if (spd * DT * (k - s.k0) > s.remaining) break;
                const Vec ps = s.pos + s.vel * (DT * (k - s.k0));
                const Vec mv = (path[k + 1] - path[k]) / DT;
                const double rr = shield_r > 0 ? s.r + shield_r : s.r + BODY_R;
                const double c = physics::contact(ps - path[k], s.vel - mv, rr, DT);
                if (c < INF) {
                    if (shield_r <= 0) h += hit_cost(s.dmg, s.kb, path[k] + mv * c, s.vel, k);
                    first = std::min(first, k);
                    break;
                }
            }
        }
        if (first_shot_hit) *first_shot_hit = first;
        if (shield_r > 0) return h;
        for (const auto& b : beams) {
            if (b.k > K) continue;
            const Vec p = path[std::min(b.k, K)];
            const Vec end = b.org + b.dir * b.range;
            if (seg_dist(b.org, end, p) <= b.r + BODY_R + 0.12)
                h += hit_cost(b.dmg, b.kb, p, b.dir, b.k);
        }
        for (const auto& b : blasts) {
            if (b.k > K) continue;
            const Vec p = path[std::min(b.k, K)];
            const double d = norm(p - b.pos);
            if (d <= b.r + BODY_R + 0.12)
                h += hit_cost(b.dmg * (1 - 0.3 * std::min(1.0, d / b.r)), b.kb, p, p - b.pos, b.k);
        }
        for (const auto& z : zones)
            for (int k = z.k0; k <= std::min(K, z.k1); ++k)
                if (norm(path[k] - z.pos) < z.r) h += z.cost;
        return h;
    }

    void sim(Vec move, double frac, Vec* path) const {
        Vec p = me.pos, kb = me.knockback;
        path[0] = p;
        for (int k = 0; k < K; ++k) {
            double f = frac;
            if (norm2(kb) > RUN_V * RUN_V) f = std::min(f, 0.30);
            const Vec v = move * (RUN_V * f) + kb;
            Vec np = p + v * DT;
            if (!info.map.open(np)) {
                np = p + kb * DT;
                if (!info.map.open(np)) np = p;
            }
            p = np;
            path[k + 1] = p;
            kb = kb * info.map.friction(p, R, info.initial_ring, t + k);
            if (norm2(kb) < .0025) kb = {};
        }
    }

    bool shield_up = false;

    MoveEval choose_move(double frac) {
        MoveEval best;
        Vec path[K + 1];
        const double cap = std::max(6.0, 0.5 * R);
        const double wbase = info.map.islands.empty() ? WC10 / 10.0 : WCI10 / 10.0;
        const double wc = wbase + 1.5 * (1 - R / info.initial_ring);
        Vec u{};
        if (tgt) u = unit(tgt_now - me.pos);
        const Vec tang{-u.y, u.x};
        const unsigned h = unsigned(t / 17) * 2654435761u;
        const double sgn = ((h >> 13) & 1) ? 1.0 : -1.0;
        for (int i = -1; i < NDIR; ++i) {
            const Vec dir = i < 0 ? Vec{} : Vec{std::cos(2 * PI * i / NDIR), std::sin(2 * PI * i / NDIR)};
            sim(dir, frac, path);
            const double hz = hazard(path);
            double s = hz;
            // lava / edge
            for (int k = 1; k <= K; ++k) {
                const double m = margin(path[k], R - 0.1, t + k);
                if (m < 0.25) s += 4 + 4 * std::min(3.0, 0.25 - m);
            }
            const double mend = margin(path[K], R - 0.1, t + K);
            s += wc * (cap - std::min(mend, cap));
            // enemy relations
            for (const PlayerView* ep : foes) {
                const PlayerView& e = *ep;
                const Vec pe = predict(e, 0);
                const double d = norm(path[K] - pe);
                if (d > 16) continue;
                const double dn = norm(me.pos - pe);
                const bool nearest = (ep == tgt);
                if (!nearest && d < 7.0) s += CROWD * (7.0 - d);
                if (nearest) {
                    double dstar = 7.0;
                    if (ready(RUSH) || ready(SHOCKWAVE)) dstar = 5.5;
                    if (foes.size() > 1) dstar = FFA_D;
                    s += 0.5 * std::min(8.0, std::abs(d - dstar));
                    if (foe_ready(e, RUSH) && d < 7.4 && d > 1.5) s += 5;
                }
                // stay out of a shockwave that is (nearly) ready; the 4-tick delay plus 2-tick windup
                // lets an enemy close about 1.5 m before it fires
                if (foe_has(e, SHOCKWAVE) && e.cd_end[SHOCKWAVE] <= t + 8 && !shield_up && d < 4.7)
                    s += 3.0 * (4.7 - d) + (ready(SHOCKWAVE) ? 0.0 : 3.0);
                double kbv = 14;
                if (foe_ready(e, RUSH)) kbv = 18;
                if (foe_ready(e, SHOCKWAVE)) kbv = 20;
                if (foe_ready(e, MAGMA_ORB)) kbv = 22;
                if (dn < 15) {
                    const Vec land = knock_landing(path[K], path[K] - pe, kbv, K);
                    const double m = margin(land, R - 0.2, t + K);
                    if (m < 0.3) s += 12 + 5 * std::min(4.0, 0.3 - m);
                }
            }
            if (go_rune) s += 1.3 * norm(path[K] - rune_pos);
            if (tgt && norm(tgt_now - me.pos) < 16) s -= 0.6 * dot(dir, tang * sgn);
            s -= 0.8 * dot(dir, prev_move);
            if (s < best.score) { best.score = s; best.dir = dir; best.haz = hz; }
        }
        return best;
    }

    // ---------- offense ----------
    bool intercept(const PlayerView& e, Vec from, double speed, int windup, Vec& tp) const {
        tp = predict(e, windup);
        for (int it = 0; it < 4; ++it) {
            const double T = norm(tp - from) / speed;
            tp = predict(e, windup + T / DT);
        }
        return true;
    }

    bool shoot(int s, const MoveEval& mv, Vec& target, double max_d) const {
        const auto& sk = SKILLS[s];
        const Vec from = me.pos + (mv.dir * (RUN_V * 0.5) + me.knockback) * (sk.windup * DT);
        Vec tp;
        intercept(*tgt, from, sk.speed, sk.windup, tp);
        const double d = norm(tp - from);
        if (d > max_d || d < 0.8) return false;
        if (s != FIREBALL && blocked(from, tp, sk.radius)) return false;
        target = me.pos + unit(tp - from) * 20.0;
        return true;
    }

    bool choose_attack(const MoveEval& mv, int& skill, Vec& target) {
        if (!tgt) return false;
        // A ready shield reflects projectiles back at 1.25x speed and bounces rushes. The enemy sees my shot
        // 4 ticks late, so only a point-blank shot lands before it can react.
        // Tested and rejected: holding fire while the target's shield is ready. It stopped my offence against
        // shield builds (twin_bridge 4-player 11/14 -> 2/14), so the flags stay but never block.
        const bool foe_shield = false;
        const bool may_shoot = true;
        const Vec my2 = me.pos + (mv.dir * (RUN_V * 0.5) + me.knockback) * (2 * DT);
        if (ready(SHOCKWAVE)) {
            for (const PlayerView* ep : foes)
                if (norm(predict(*ep, 2) - my2) <= 2.95) {
                    skill = SHOCKWAVE; target = me.pos + Vec{1, 0};
                    return true;
                }
        }
        if (ready(RUSH) && !foe_shield) {
            Vec tp = predict(*tgt, 2);
            for (int it = 0; it < 3; ++it)
                tp = predict(*tgt, 2 + std::max(0.0, norm(tp - my2) - 0.9) / 16.5 / DT);
            const double dc = norm(tp - my2) - 0.9;
            if (dc > 0.8 && dc < 6.0) {
                const Vec dir = unit(tp - my2);
                const Vec land = knock_landing(tp, dir, 18.0, 0);
                const double me_end = margin(my2 + dir * dc, R - 0.2, t + 8);
                const double me_miss = margin(my2 + dir * 6.6, R - 0.2, t + 8);
                if (margin(land, R - 0.2, t + 20) < 2.0 && me_end > 1.0 && me_miss > -0.5 &&
                    !blocked(my2, tp, 0.45)) {
                    skill = RUSH; target = me.pos + dir * 10.0;
                    return true;
                }
            }
        }
        if (!may_shoot) return false;
        if (ready(MAGMA_ORB) && shoot(MAGMA_ORB, mv, target, 8.5)) { skill = MAGMA_ORB; return true; }
        if (ready(LIGHTNING)) {
            const Vec from = me.pos + (mv.dir * (RUN_V * 0.5)) * (3 * DT);
            const Vec tp = predict(*tgt, 9);
            const double d = norm(tp - from);
            if (d > 2 && d < 14 && !blocked(from, tp, 0.375)) {
                skill = LIGHTNING; target = me.pos + unit(tp - from) * 20.0;
                return true;
            }
        }
        if (ready(FROSTBOLT) && shoot(FROSTBOLT, mv, target, 16.0)) { skill = FROSTBOLT; return true; }
        if (ready(FIREBALL) && shoot(FIREBALL, mv, target, 15.0)) { skill = FIREBALL; return true; }
        return false;
    }

    // ---------- main ----------
    Action decide(const Observation& obs) {
        t = obs.tick;
        R = obs.radius;
        me = obs.self();
        foes.clear();
        for (const auto& p : obs.players)
            if (p.alive && p.seat != me.seat && !ally(p.seat)) foes.push_back(&p);
        Action a;
        if (foes.empty()) return a;

        tgt = nullptr;
        double bd = INF;
        for (const PlayerView* ep : foes) {
            const Vec pe = predict(*ep, 0);
            const double d = norm(pe - me.pos) + 0.04 * ep->hp;
            if (d < bd) { bd = d; tgt = ep; tgt_now = pe; }
        }
        gather(obs);

        go_rune = false;
        if (!obs.runes.empty()) {
            const auto& r = obs.runes[0];
            const double mine = std::max(0.0, norm(r.pos - me.pos) - 1.2) / RUN_V;
            double theirs = INF;
            for (const PlayerView* ep : foes)
                theirs = std::min(theirs, std::max(0.0, norm(predict(*ep, 0) - r.pos) - 1.2) / RUN_V);
            const double slack = me.hp < 80 ? 0.8 : 0.3;
            if (margin(r.pos, R, t + 40) > 1.0 && mine <= theirs + slack) { go_rune = true; rune_pos = r.pos; }
        }

        shield_up = me.shield_end > t;
        MoveEval best = choose_move(1.0);
        a.move = best.dir;
        prev_move = best.dir;

        // shield: raise when a projectile is about to hit despite the planned move,
        // or when an enemy melee skill (shockwave / rush) is about to come off cooldown at close range
        if (has(SHIELD) && me.cd_end[SHIELD] <= t && !shield_up) {
            Vec path[K + 1];
            sim(best.dir, 1.0, path);
            int first = 99;
            hazard(path, &first, 0.65);
            bool melee = false;
            for (const PlayerView* ep : foes) {
                const PlayerView& e = *ep;
                const double d = norm(predict(e, 0) - me.pos);
                if (foe_has(e, SHOCKWAVE) && e.cd_end[SHOCKWAVE] <= t + 6 && d < 4.2) melee = true;
                if (foe_has(e, RUSH) && e.cd_end[RUSH] <= t + 4 && d < 7.0 && d > 1.2 && R < 9.0) melee = true;
            }
            if ((first >= 1 && first <= 6) || melee) {
                a.skill = SHIELD; a.target = me.pos + Vec{1, 0};
                return a;
            }
        }

        if (!(me.gcd_end <= t && me.cast < 0 && me.rush_end <= t)) return a;
        int skill = -1;
        Vec target;
        if (choose_attack(best, skill, target)) {
            if (skill != SHOCKWAVE && skill != RUSH && best.haz > 25) return a;
            const MoveEval b5 = choose_move(0.5);
            if (b5.haz > best.haz + 10 && skill != SHOCKWAVE && skill != RUSH) return a;
            a.move = b5.dir;
            prev_move = b5.dir;
            a.skill = skill;
            a.target = target;
        }
        return a;
    }
};

WARLOCK_MAIN(Bot)
