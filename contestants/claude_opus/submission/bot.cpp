// Warlock AI Arena bot - claude_opus
// Build: fireball (free) + fire_mine + lightning + teleport (fixed for every mode/map/seat).
#include "warlock.hpp"

using namespace warlock;

#ifndef SK_A
#define SK_A FIRE_MINE
#endif
#ifndef SK_B
#define SK_B LIGHTNING
#endif
#ifndef SK_C
#define SK_C TELEPORT
#endif
#ifndef PREF_MIN
#define PREF_MIN 6.0
#endif
#ifndef PREF_MAX
#define PREF_MAX 10.5
#endif
#ifndef STRAFE_W
#define STRAFE_W 5.0
#endif
#ifndef DEV_W
#define DEV_W 3.0
#endif
#ifndef CENTER_W
#define CENTER_W 1.2
#endif
#ifndef DODGE_TP
#define DODGE_TP 90.0
#endif
#ifndef DODGE_HIT
#define DODGE_HIT 3
#endif
#ifndef CLOSE_SCALE
#define CLOSE_SCALE 0
#endif
#ifndef RUNE_SLACK
#define RUNE_SLACK 3.0
#endif
#ifndef VW_LIN
#define VW_LIN 0.45
#endif
#ifndef VW_STAT
#define VW_STAT 0.2
#endif
#ifndef FFA_FOCUS
#define FFA_FOCUS 0.45
#endif
#ifndef RUNE_TP
#define RUNE_TP 0
#endif
#ifndef PRECOMP
#define PRECOMP 0
#endif
#ifndef FFA_PMIN_ADD
#define FFA_PMIN_ADD 3.0
#endif
#ifndef COVER_ESC
#define COVER_ESC 0
#endif
#ifndef COVER_W
#define COVER_W 0.0
#endif
#ifndef FFA_CENTER
#define FFA_CENTER 1.0
#endif
#ifndef FFA_OTHER_W
#define FFA_OTHER_W 8.0
#endif
#ifndef RUNE_W
#define RUNE_W 28.0
#endif

namespace {
constexpr int HZ = 14; // movement planning horizon (ticks)

struct Threat {
    int kind = 0; // 0 projectile/rusher, 1 timed zone burst, 2 field, 3 timed line burst
    Vec pos, vel;
    double rad = 0, dmg = 0, kb = 0, remaining = 1e9, speed = 0;
    int skill = 0, owner = -1;
    bool homing = false;
    double when = 0, until = 0, weight = 1.0, len = 0;
    int delay = 0; // projectile: ticks before it starts moving
    Vec ownerPos;
    // precomputed straight/bouncing trajectory (non-homing projectiles)
    bool pre = false;
    int endK = 0;           // number of valid tick segments
    bool burst = false;     // frost burst at end
    Vec q[HZ + 2];
};
struct Virt { int owner, tdec; Vec epos; };
} // namespace

struct Bot {
    GameInfo info;
    Build chosen;
    bool have[SKILL_COUNT] = {};
    std::uint64_t rng = 0x5eed1234abcdULL;
    int strafeSign = 1, strafeFlipAt = 0;
    double shrinkPer = 0.0145;
    double selfSlow = 0.3;
    int shieldStart[MAX_PLAYERS];
    int readySince[SKILL_COUNT];
    Vec histPos[MAX_TICKS + 16], histVel[MAX_TICKS + 16];
    int prevCast[MAX_PLAYERS];
    std::vector<Virt> virts;

    double rnd() { return double(physics::next_random(rng) >> 11) * (1.0 / 9007199254740992.0); }

    Build choose_build(const GameInfo&) { return {SK_A, SK_B, SK_C}; }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
        for (int s : chosen) if (s >= 0 && s < SKILL_COUNT) have[s] = true;
        std::uint64_t mix = 0;
        for (const auto& p : gi.spawns) mix = mix * 1315423911ULL + std::uint64_t(std::llround(p.x * 1000 + 7)) * 2654435761ULL + std::uint64_t(std::llround(p.y * 1000 + 13));
        rng ^= mix ^ (std::uint64_t(gi.seat + 1) * 0x9E3779B97F4A7C15ULL);
        shrinkPer = (gi.initial_ring - 3.0) / 1000.0;
        bool frost = false, hook = false;
        for (int i = 0; i < gi.count; ++i) {
            if (i == gi.seat || gi.teams[i] == gi.teams[gi.seat]) continue;
            for (int s : gi.builds[i]) { if (s == FROSTBOLT) frost = true; if (s == HOOK) hook = true; }
        }
        selfSlow = frost ? 0.3 : (hook ? 0.75 : 0.3);
        for (auto& s : shieldStart) s = -1000;
        for (auto& r : readySince) r = 0;
        for (auto& c : prevCast) c = -1;
        for (int i = 0; i < gi.count && i < MAX_PLAYERS; ++i)
            if (i == gi.seat) { for (auto& h : histPos) h = gi.spawns[i]; }
    }

    bool enemyHas(int seat, int s) const {
        const auto& b = info.builds.at(seat);
        return std::find(b.begin(), b.end(), s) != b.end();
    }

    // ---------- geometry helpers ----------
    double margin(Vec p, double R, int tick) const {
        double m = R - norm(p);
        const Map& mp = info.map;
        if (!mp.islands.empty()) {
            double best = -1e9;
            for (const auto& is : mp.islands) best = std::max(best, is.radius - norm(p - is.pos));
            if (tick < mp.bridge_until)
                best = std::max(best, std::min(mp.bridge_length - std::abs(p.x), mp.bridge_width - std::abs(p.y)));
            m = std::min(m, best);
        }
        return m;
    }
    double fric(Vec p, double R, int tick) const { return info.map.friction(p, R, info.initial_ring, tick); }
    double ringAt(double R, int k) const { return std::max(0.0, R - shrinkPer * k); }
    Vec safeDir(Vec p, double R, int tick) const {
        double best = -1e18;
        Vec bd{};
        for (int i = 0; i < 16; ++i) {
            const Vec d = rotate(Vec{1, 0}, 2 * PI * i / 16);
            const double m = margin(p + d * 1.5, R, tick);
            if (m > best) { best = m; bd = d; }
        }
        return bd;
    }
    double escapeDist(Vec p, Vec dir, double R, int tick, double maxD) const {
        const bool walls = COVER_ESC && !info.map.walls.empty();
        for (double s = 0.75; s <= maxD + 1e-9; s += 0.75) {
            if (walls && !info.map.open(p + dir * s)) return maxD; // a pillar would stop the push
            if (margin(p + dir * s, R, tick) < 0) return s;
        }
        return maxD;
    }
    bool segmentBlocked(Vec a, Vec b, double rad) const {
        const Vec d = b - a;
        const double L2 = norm2(d);
        for (const auto& w : info.map.walls) {
            double t = L2 > EPS ? std::clamp(dot(w.pos - a, d) / L2, 0.0, 1.0) : 0.0;
            if (norm(a + d * t - w.pos) < w.radius + rad) return true;
        }
        return false;
    }

    // ---------- prediction ----------
    Vec predictEnemy(const PlayerView& e, int n, double R, int tick0, double damp = 0.94) const {
        Vec p = e.pos, kb = e.knockback;
        Vec vol = e.velocity - e.knockback;
        if (norm(vol) > 16.5) vol = unit(vol) * 16.5;
        double w = 1.0;
        for (int k = 0; k < n; ++k) {
            const int t = tick0 + k;
            const double f = fric(p, R, t);
            const bool heavy = norm2(kb) > 25.0;
            Vec v = vol * w;
            if (!heavy && margin(p, R, t) < 0.2) v = safeDir(p, R, t) * RUN_V;
            Vec np = p + (v + kb) * DT;
            if (!info.map.open(np)) np = p;
            p = np;
            kb = kb * f;
            if (norm2(kb) < .0025) kb = {};
            w *= damp;
        }
        return p;
    }
    // enemy max voluntary displacement over n ticks after its sample (uncertainty proxy)
    double enemyFreedom(const PlayerView& e, int n) const {
        Vec kb = e.knockback;
        double F = 0;
        for (int k = 0; k < n; ++k) {
            const int t = e.sample_tick + k;
            double frac = 1.0;
            if (norm2(kb) > 25.0) frac = 0.3;
            if (t < e.slow_end) frac *= 0.3;
            if (e.cast >= 0 && k < 3) frac *= 0.5;
            F += RUN_V * frac * DT;
            kb = kb * 0.88;
        }
        return F;
    }

    void simSelf(const PlayerView& me, Vec input, int castTicks, int n, double R, int tick, Vec* out) const {
        Vec p = me.pos, kb = me.knockback;
        out[0] = p;
        for (int k = 0; k < n; ++k) {
            const int t = tick + k;
            double frac = k < castTicks ? .5 : 1.0;
            if (norm2(kb) > 25.0) frac = std::min(frac, .30);
            if (t < me.slow_end) frac *= selfSlow;
            Vec np = p + (input * (RUN_V * frac) + kb) * DT;
            if (!info.map.open(np)) {
                Vec nx{np.x, p.y}, ny{p.x, np.y};
                if (info.map.open(nx)) np = nx;
                else if (info.map.open(ny)) np = ny;
                else np = p;
            }
            kb = kb * fric(p, R, t);
            if (norm2(kb) < .0025) kb = {};
            p = np;
            out[k + 1] = p;
        }
    }

    // ---------- threats ----------
    std::vector<Threat> collectThreats(const Observation& obs, const std::vector<Vec>& eNow) const {
        std::vector<Threat> out;
        const auto& me = obs.self();
        const int N = int(obs.players.size());
        for (const auto& pr : obs.projectiles) {
            if (pr.owner < 0 || pr.owner >= N || obs.players[pr.owner].team == me.team) continue;
            const double sp = norm(pr.velocity);
            if (pr.skill == BOOMERANG && sp < 15.0) continue; // returning boomerangs do not hit
            if (pr.skill == SWAP && false) continue;
            Threat t;
            t.kind = 0;
            const int age = std::max(0, obs.tick - pr.sample_tick);
            t.pos = pr.pos + pr.velocity * (DT * age);
            t.vel = pr.velocity;
            t.speed = sp;
            t.remaining = pr.remaining - sp * DT * age;
            if (t.remaining <= 0) continue;
            t.rad = pr.radius + BODY_R + 0.12;
            t.dmg = pr.damage;
            t.kb = pr.knockback;
            t.skill = pr.skill;
            t.owner = pr.owner;
            t.homing = pr.skill == ARCANE_LANCE && !pr.reflected;
            t.ownerPos = eNow[pr.owner];
            if (pr.skill == FROSTBOLT) { t.dmg = 5 + 18; t.kb = 9; }
            if (pr.skill == HOOK) { t.dmg += 18; }
            if (pr.skill == SWAP) { t.dmg = 25; t.kb = 0; }
            out.push_back(t);
        }
        for (const auto& m : obs.mines) {
            if (m.owner < 0 || m.owner >= N || obs.players[m.owner].team == me.team || m.detonate_at < 0) continue;
            Threat t;
            t.kind = 1; t.pos = m.pos; t.when = m.detonate_at - obs.tick;
            t.rad = SKILLS[FIRE_MINE].radius + BODY_R + 0.25; t.dmg = 12; t.kb = 32; t.skill = FIRE_MINE;
            if (t.when < -0.5) continue;
            out.push_back(t);
        }
        for (const auto& w : obs.warnings) {
            if (w.skill != METEOR || w.owner < 0 || w.owner >= N) continue;
            const bool own = w.owner == me.seat;
            if (!own && obs.players[w.owner].team == me.team) continue;
            Threat t;
            t.kind = 1; t.pos = w.pos; t.when = w.fire_tick - obs.tick;
            t.rad = w.radius + BODY_R + 0.25; t.dmg = own ? 9 : 40; t.kb = own ? 9 : 46; t.skill = METEOR;
            out.push_back(t);
        }
        for (const auto& f : obs.fields) {
            if (f.owner < 0 || f.owner >= N || obs.players[f.owner].team == me.team) continue;
            Threat t;
            t.kind = 2; t.pos = f.pos; t.rad = f.radius + BODY_R + 0.2; t.until = f.end_at - obs.tick; t.skill = GRAVITY;
            out.push_back(t);
        }
        for (const auto& e : obs.players) {
            if (!e.alive || e.team == me.team) continue;
            if (e.rush_end > obs.tick) {
                Threat t;
                t.kind = 0; t.pos = eNow[e.seat]; t.vel = e.velocity; t.speed = norm(e.velocity);
                t.remaining = t.speed * DT * (e.rush_end - obs.tick + 0.5);
                t.rad = 2 * BODY_R + SKILLS[RUSH].radius + 0.1; t.dmg = 10; t.kb = 36; t.skill = RUSH; t.owner = e.seat;
                out.push_back(t);
            }
        }
        // virtual threats: shots an enemy probably aimed at our (linearly extrapolated) past state
        const int now = obs.tick;
        for (const auto& v : virts) {
            if (v.owner < 0 || v.owner >= N || !obs.players[v.owner].alive) continue;
            const int seenT = std::clamp(v.tdec - 4, 0, MAX_TICKS);
            const Vec p0 = histPos[seenT], v0 = histVel[seenT];
            // in FFA the caster may be aiming at someone else: scale by how likely we are its target
            double focus = 1.0;
            {
                const double dMe = norm(p0 - v.epos);
                int closer = 0;
                for (const auto& o : obs.players)
                    if (o.alive && o.seat != me.seat && o.seat != v.owner && o.team != obs.players[v.owner].team &&
                        norm(eNow[o.seat] - v.epos) < dMe - 0.5) ++closer;
                if (closer > 0) focus = FFA_FOCUS;
            }
            for (int s : info.builds.at(v.owner)) {
                const Skill& sk = SKILLS[s];
                if (s == METEOR) {
                    const int fire = v.tdec + 23;
                    if (now > fire || fire - now <= 6) continue; // last 6 ticks: the real warning is visible
                    Threat t;
                    t.kind = 1; t.pos = p0 + v0 * (27 * DT); t.when = fire - now;
                    t.rad = sk.radius + BODY_R + 0.25; t.dmg = 40; t.kb = 46; t.skill = METEOR;
                    t.weight = VW_LIN * focus; t.owner = v.owner;
                    out.push_back(t);
                    continue;
                }
                if (s == LIGHTNING) {
                    const int fire = v.tdec + 9;
                    if (now > fire) continue;
                    const Vec P = p0 + v0 * (13 * DT);
                    const Vec dir = unit(P - v.epos);
                    if (norm2(dir) < EPS) continue;
                    Threat t;
                    t.kind = 3; t.pos = v.epos; t.vel = dir; t.len = sk.range; t.when = fire - now;
                    t.rad = sk.radius + BODY_R + 0.15; t.dmg = 28; t.kb = 8; t.skill = LIGHTNING; t.weight = VW_LIN * focus; t.owner = v.owner;
                    out.push_back(t);
                } else if (sk.speed > 0 && s != ARCANE_LANCE && s != RUSH) {
                    const int launch = v.tdec + sk.windup;
                    if (now >= launch + 5) continue; // the real projectile is visible by now
                    for (int variant = 0; variant < (s == FIREBALL ? 2 : 1); ++variant) {
                        double D = norm(p0 - v.epos);
                        Vec P = p0;
                        if (variant == 0) for (int it = 0; it < 3; ++it) {
                            const double lead = 4 + sk.windup + D / (sk.speed * DT);
                            P = p0 + v0 * (lead * DT);
                            D = norm(P - v.epos);
                        }
                        const Vec dir = unit(P - v.epos);
                        if (norm2(dir) < EPS) continue;
                        Threat t;
                        t.kind = 0; t.vel = dir * sk.speed; t.speed = sk.speed;
                        if (now >= launch) {
                            t.pos = v.epos + t.vel * (DT * (now - launch));
                            t.remaining = sk.range - sk.speed * DT * (now - launch);
                        } else {
                            t.pos = v.epos; t.remaining = sk.range; t.delay = launch - now;
                        }
                        if (t.remaining <= 0) continue;
                        t.rad = sk.radius + BODY_R + 0.12; t.dmg = sk.damage; t.kb = sk.knockback; t.skill = s;
                        t.owner = v.owner; t.ownerPos = v.epos; t.weight = (variant == 0 ? VW_LIN : VW_STAT) * focus;
                        if (s == FROSTBOLT) t.dmg += 18;
                        out.push_back(t);
                    }
                }
            }
        }
        if (PRECOMP) for (auto& t : out) precompute(t);
        return out;
    }

    void precompute(Threat& t) const {
        if (t.kind != 0 || t.homing) return;
        t.pre = true;
        Vec q = t.pos, v = t.vel;
        double rem = t.remaining;
        const double prad = std::max(0.05, t.rad - BODY_R - 0.12);
        t.q[0] = q;
        t.endK = HZ;
        for (int k = 0; k < HZ; ++k) {
            if (k < t.delay) { t.q[k + 1] = q; continue; }
            const double sp = norm(v);
            double dtLeft = DT;
            if (sp * DT > rem) dtLeft = rem / std::max(sp, 1e-9);
            const bool ended = dtLeft < DT - 1e-12;
            if (t.skill != MAGMA_ORB && t.skill != RUSH && sp > EPS) {
                double best = INF;
                Vec nrm{};
                for (const auto& h : physics::walls(info.map, q, v, prad, dtLeft))
                    if (h.time < best) { best = h.time; nrm = h.normal; }
                if (best <= dtLeft) {
                    q = q + v * best;
                    if (t.skill == FIREBALL) {
                        const double inward = dot(v, nrm);
                        if (inward < 0) v = v - nrm * (2 * inward);
                        q = q + nrm * 1e-4 + v * (dtLeft - best);
                        rem -= sp * dtLeft;
                        t.q[k + 1] = q;
                        if (ended || rem <= 1e-9) { t.endK = k + 1; return; }
                        continue;
                    }
                    t.q[k + 1] = q;
                    t.endK = k + 1;
                    t.burst = t.skill == FROSTBOLT;
                    return;
                }
            }
            q = q + v * dtLeft;
            rem -= sp * dtLeft;
            t.q[k + 1] = q;
            if (ended || rem <= 1e-9) { t.endK = k + 1; t.burst = t.skill == FROSTBOLT; return; }
        }
    }

    double hitCost(double dmg, double kb, int k, Vec hp, Vec dir, double R, int tick) const {
        const Vec land = hp + dir * (kb * 0.42);
        const Vec mid = hp + dir * (kb * 0.21);
        const double m = std::min(margin(land, ringAt(R, k + 12), tick + k + 12), margin(mid, ringAt(R, k + 4), tick + k + 4) + 1.0);
        const double lava = m < 1.0 ? 45 + 30 * std::min(6.0, 1.0 - m) : 0;
        const double w = k <= 6 ? 1.0 : std::max(0.35, 1.0 - 0.06 * (k - 6));
        return (20 + dmg + 0.7 * kb + lava) * w;
    }

    double threatCost(const Vec* path, int n, const std::vector<Threat>& th, double R, int tick, int& firstHit) const {
        double cost = 0;
        firstHit = 1000;
        for (const auto& t : th) {
            const bool real = t.weight > 0.99;
            if (t.kind == 3) {
                if (t.when > n || t.when < 0) continue;
                const int k = std::clamp(int(std::lround(t.when)), 0, n);
                const Vec p = path[k];
                const double al = std::clamp(dot(p - t.pos, t.vel), 0.0, t.len);
                const double d = norm(p - (t.pos + t.vel * al));
                if (d < t.rad) cost += t.weight * hitCost(t.dmg, t.kb, k, p, t.vel, R, tick);
                else if (d < t.rad + 0.5) cost += t.weight * 8;
                continue;
            }
            if (t.kind == 0 && t.pre) {
                bool hit = false;
                for (int k = std::max(0, t.delay); k < std::min(n, t.endK); ++k) {
                    const Vec qv = (t.q[k + 1] - t.q[k]) / DT;
                    const Vec pv = (path[k + 1] - path[k]) / DT;
                    const double tc = physics::contact(t.q[k] - path[k], qv - pv, t.rad, DT);
                    if (std::isfinite(tc)) {
                        const Vec hp = path[k] + pv * tc;
                        Vec dir = t.skill == HOOK ? unit(t.ownerPos - hp) : unit(qv);
                        if (t.skill == FROSTBOLT) dir = unit(hp - (t.q[k] + qv * tc));
                        cost += t.weight * hitCost(t.dmg, t.kb, k, hp, dir, R, tick);
                        if (real) firstHit = std::min(firstHit, k);
                        hit = true;
                        break;
                    }
                }
                if (!hit && t.burst && t.endK <= n) {
                    const int k = t.endK;
                    if (norm(path[k] - t.q[k]) < 2.2 + BODY_R + 0.15) {
                        cost += t.weight * hitCost(t.dmg, t.kb, k, path[k], unit(path[k] - t.q[k]), R, tick);
                        if (real) firstHit = std::min(firstHit, k);
                    }
                }
                continue;
            }
            if (t.kind == 0) {
                Vec q = t.pos;
                double rem = t.remaining;
                for (int k = 0; k < n; ++k) {
                    if (k < t.delay) continue;
                    Vec qv = t.vel;
                    if (t.homing) {
                        const Vec d = unit(path[k] - q);
                        if (norm2(d) > EPS) qv = d * t.speed;
                    }
                    const double stepLen = t.speed * DT;
                    double frac = 1.0;
                    if (stepLen > rem) frac = std::max(0.0, rem / std::max(stepLen, 1e-9));
                    const Vec pv = (path[k + 1] - path[k]) / DT;
                    const double tc = physics::contact(q - path[k], qv - pv, t.rad, DT * frac);
                    if (std::isfinite(tc)) {
                        const Vec hp = path[k] + pv * tc;
                        Vec dir = t.skill == HOOK ? unit(t.ownerPos - hp) : unit(qv);
                        if (t.skill == FROSTBOLT) dir = unit(hp - (q + qv * tc));
                        cost += t.weight * hitCost(t.dmg, t.kb, k, hp, dir, R, tick);
                        if (real) firstHit = std::min(firstHit, k);
                        break;
                    }
                    q = q + qv * (DT * frac);
                    rem -= stepLen * frac;
                    if (rem <= 1e-9) {
                        if (t.skill == FROSTBOLT && norm(path[k + 1] - q) < 2.2 + BODY_R + 0.15) {
                            cost += t.weight * hitCost(t.dmg, t.kb, k + 1, path[k + 1], unit(path[k + 1] - q), R, tick);
                            if (real) firstHit = std::min(firstHit, k + 1);
                        }
                        break;
                    }
                }
            } else if (t.kind == 1) {
                if (t.when > n) continue;
                const double w = std::max(0.0, t.when);
                const int k = std::min(n - 1, int(std::floor(w)));
                const double fr = std::clamp(w - k, 0.0, 1.0);
                const Vec p = path[k] + (path[k + 1] - path[k]) * fr;
                const double d = norm(p - t.pos);
                if (d < t.rad) {
                    double fall = t.skill == METEOR ? 1 - .35 * std::min(1.0, d / 2.5) : 1.0;
                    cost += t.weight * hitCost(t.dmg * fall, t.kb * fall, k, p, unit(p - t.pos), R, tick) * 1.2;
                    if (real) firstHit = std::min(firstHit, k);
                } else if (d < t.rad + 0.6) cost += 6 * t.weight;
            } else {
                for (int k = 0; k <= n; ++k)
                    if (k <= t.until && norm(path[k] - t.pos) < t.rad) cost += 3.0;
            }
        }
        return cost;
    }

    // ---------- positional evaluation ----------
    double posCost(Vec p, int k, double R, int tick, const Observation& obs, const std::vector<int>& enemies,
                   const std::vector<Vec>& eNow, int tgt) const {
        const double Rk = ringAt(R, k);
        const double m = margin(p, Rk, tick + k);
        double c = 0;
        if (m < 0) c += 250 + 60 * (-m);
        else if (m < 4.0) c += (4.0 - m) * (4.0 - m) * 7;

        const bool ffa = enemies.size() > 1;
        const double pmin = ffa ? PREF_MIN + FFA_PMIN_ADD : PREF_MIN;
        const double pmax = ffa ? PREF_MAX + 2.0 : PREF_MAX;
        const double centerW = ffa ? CENTER_W * FFA_CENTER : CENTER_W;
        for (int s : enemies) {
            const Vec ep = eNow[s];
            const double d = norm(p - ep);
            const double w = (s == tgt) ? 1.0 : 0.6;
            if (d < 16) {
                const Vec dir = unit(p - ep);
                const double esc = escapeDist(p, dir, Rk, tick + k, 13.5);
                c += w * std::max(0.0, 12.5 - esc) * 4.5;
            }
            if (COVER_W > 0 && !info.map.walls.empty() && segmentBlocked(ep, p, 0.3)) c -= COVER_W * w;
            const double closeW = CLOSE_SCALE ? std::clamp(Rk / 12.0, 0.35, 1.0) : 1.0;
            if (s == tgt) {
                if (d < pmin) c += (pmin - d) * 8 * closeW;
                else if (d > pmax) c += (d - pmax) * 2.5;
            } else if (d < pmin) c += (pmin - d) * FFA_OTHER_W * closeW;
        }
        c += centerW * std::max(0.0, 11.0 - m);
        if (!obs.runes.empty()) {
            const auto& r = obs.runes.front();
            if (margin(r.pos, Rk, tick + k) > 1.2) {
                const double dMe = norm(p - r.pos);
                double dE = 1e9;
                for (int s : enemies) dE = std::min(dE, norm(eNow[s] - r.pos));
                const double myNow = norm(obs.self().pos - r.pos);
                if (myNow < dE + RUNE_SLACK) c -= RUNE_W * std::max(0.0, 1 - dMe / 18.0) + (dMe < 1.3 ? 10 : 0);
            }
        }
        return c;
    }

    // ---------- aiming ----------
    Vec selfAfter(const PlayerView& me, Vec input, int w, double R, int tick) const {
        Vec path[40];
        simSelf(me, input, w, w, R, tick, path);
        return path[w];
    }
    // returns hit quality in [0,1] (0 = cannot), fills aim target
    double aimShot(int s, const PlayerView& me, const PlayerView& e, Vec input, const Observation& obs, Vec& aim, Vec* hitAt = nullptr) const {
        const Skill& sk = SKILLS[s];
        const int w = sk.windup;
        const double R = obs.radius;
        const Vec origin = selfAfter(me, input, w, R, obs.tick);
        const int age = std::max(0, obs.tick - e.sample_tick);
        const double perTick = sk.speed * DT;
        Vec pe = predictEnemy(e, age + w, R, e.sample_tick);
        double ft = norm(pe - origin) / perTick;
        for (int it = 0; it < 5; ++it) {
            const int n = age + w + int(std::lround(ft));
            pe = predictEnemy(e, n, R, e.sample_tick);
            ft = std::max(0.0, norm(pe - origin) - (sk.radius + BODY_R) * 0.5) / perTick;
        }
        const double dist = norm(pe - origin);
        if (dist > sk.range + (sk.radius + BODY_R) * 0.7) return 0;
        if (s != MAGMA_ORB && segmentBlocked(origin, pe, sk.radius)) return 0;
        const Vec dir = unit(pe - origin);
        if (norm2(dir) < EPS) return 0;
        aim = me.pos + dir * std::max(2.0, dist);
        if (hitAt) *hitAt = pe;
        const double F = enemyFreedom(e, age + w + int(std::lround(ft)));
        const double rh = sk.radius + BODY_R;
        return std::clamp((rh + 0.25) / (0.45 * F + 0.25), 0.0, 1.0);
    }
    double aimLightning(const PlayerView& me, const Observation& obs, Vec input, const std::vector<int>& enemies,
                        int tgt, Vec& aim) const {
        const double R = obs.radius;
        const Vec origin = selfAfter(me, input, 3, R, obs.tick);
        const auto& e = obs.players[tgt];
        const int age = std::max(0, obs.tick - e.sample_tick);
        const Vec pe = predictEnemy(e, age + 9, R, e.sample_tick);
        const Vec dir = unit(pe - origin);
        if (norm2(dir) < EPS) return 0;
        double range = SKILLS[LIGHTNING].range;
        for (const auto& w : physics::walls(info.map, origin, dir, 0, range)) range = std::min(range, w.time);
        const double along = dot(pe - origin, dir);
        if (along > range + (range < SKILLS[LIGHTNING].range - EPS ? 0.0 : 0.6)) return 0;
        aim = me.pos + dir * 6.0;
        double q = 0;
        for (int s : enemies) {
            const auto& o = obs.players[s];
            const int ag = std::max(0, obs.tick - o.sample_tick);
            const Vec po = predictEnemy(o, ag + 9, R, o.sample_tick);
            const double al = std::clamp(dot(po - origin, dir), 0.0, range);
            const double off = norm(po - (origin + dir * al));
            if (off > 1.2 || dot(po - origin, dir) > range + 0.6) continue;
            const double F = enemyFreedom(o, ag + 9);
            q += std::clamp((0.825 + 0.25 - off * 0.5) / (0.45 * F + 0.25), 0.0, 1.0);
        }
        return q;
    }

    // ---------- blink destination ----------
    bool chooseBlink(const PlayerView& me, const Observation& obs, double range, const std::vector<int>& enemies,
                     const std::vector<Vec>& eNow, Vec& target) const {
        const double R = obs.radius;
        const Vec origin = me.pos + me.knockback * DT;
        const Vec kbAfter = me.knockback * 0.88 * 0.4;
        double best = -1e18;
        bool found = false;
        for (int i = 0; i < 24; ++i) for (double frac : {1.0, 0.75, 0.5}) {
            const Vec L = me.pos + rotate(Vec{range * 0.97 * frac, 0}, 2 * PI * i / 24);
            const Vec land = physics::blink_landing(info.map, origin, L, range);
            const Vec fin = land + kbAfter * 0.42;
            const double m = std::min(margin(fin, ringAt(R, 12), obs.tick + 12), margin(land, R, obs.tick + 2));
            double sc = std::min(m, 5.0) * 12;
            for (int s : enemies) {
                const double d = norm(fin - eNow[s]);
                if (d < 6) sc -= (6 - d) * 3;
                const Vec dir = unit(fin - eNow[s]);
                sc -= std::max(0.0, 11.0 - escapeDist(fin, dir, ringAt(R, 12), obs.tick + 12, 12.0)) * 1.5;
            }
            if (sc > best) { best = sc; target = L; found = true; }
        }
        return found && best > 0;
    }

    int lavaForecast(const PlayerView& me, double R, int tick, int n, double& minM) const {
        Vec p = me.pos, kb = me.knockback;
        int lava = 0;
        minM = 1e9;
        for (int k = 0; k < n; ++k) {
            const double Rk = ringAt(R, k);
            const double m = margin(p, Rk, tick + k);
            if (m < 0) ++lava;
            minM = std::min(minM, m);
            const Vec in = safeDir(p, Rk, tick + k);
            double frac = norm2(kb) > 25 ? .3 : 1;
            if (tick + k < me.slow_end) frac *= selfSlow;
            Vec np = p + (in * (RUN_V * frac) + kb) * DT;
            if (!info.map.open(np)) np = p;
            kb = kb * fric(p, Rk, tick + k);
            if (norm2(kb) < .0025) kb = {};
            p = np;
        }
        return lava;
    }

    Action decide(const Observation& obs) {
        const auto& me = obs.self();
        Action act;
        act.target = me.pos + Vec{1, 0};
        if (!me.alive) return act;
        const int tick = obs.tick;
        const double R = obs.radius;
        const int N = int(obs.players.size());

        std::vector<int> enemies;
        for (const auto& p : obs.players) if (p.alive && p.team != me.team && p.seat != me.seat) enemies.push_back(p.seat);
        if (tick >= 0 && tick < MAX_TICKS + 16) { histPos[tick] = me.pos; histVel[tick] = me.velocity; }
        for (int s : enemies) {
            const auto& e = obs.players[s];
            if (e.cast >= 0 && prevCast[s] < 0) virts.push_back({s, e.sample_tick - 1, e.pos});
            prevCast[s] = e.cast;
        }
        virts.erase(std::remove_if(virts.begin(), virts.end(), [&](const Virt& v) { return v.tdec + 30 < tick; }), virts.end());
        std::vector<Vec> eNow(N);
        for (int s : enemies) {
            const auto& e = obs.players[s];
            eNow[s] = predictEnemy(e, std::max(0, tick - e.sample_tick), R, e.sample_tick);
            if (e.shield_end > 0 && e.shield_end - 10 > shieldStart[s]) shieldStart[s] = e.shield_end - 10;
        }
        for (int s = 0; s < SKILL_COUNT; ++s) if (!(have[s] || s == FIREBALL) || me.cd_end[s] > tick) readySince[s] = tick;
        if (enemies.empty()) {
            act.move = margin(me.pos, R, tick) < 2 ? safeDir(me.pos, R, tick) : Vec{};
            return act;
        }

        // target selection
        int tgt = enemies[0];
        double bestT = -1e18;
        for (int s : enemies) {
            const auto& e = obs.players[s];
            const double d = norm(eNow[s] - me.pos);
            const double m = margin(eNow[s], R, tick);
            double sc = -d * 1.0 + std::max(0.0, 8 - m) * 0.8 + (MAX_HP - e.hp) * 0.03;
            if (norm2(e.knockback) > 36) sc += 3;
            if (e.slow_end > e.sample_tick) sc += 3;
            if (sc > bestT) { bestT = sc; tgt = s; }
        }

        const std::vector<Threat> threats = collectThreats(obs, eNow);

        // strafe randomisation
        if (tick >= strafeFlipAt) {
            strafeSign = rnd() < 0.65 ? -strafeSign : strafeSign;
            strafeFlipAt = tick + 4 + int(rnd() * 9);
        }
        const Vec toMe = unit(me.pos - eNow[tgt]);
        const Vec perp = rotate(toMe, PI / 2) * double(strafeSign);

        // candidate moves
        std::vector<Vec> cands;
        cands.push_back({0, 0});
        for (int i = 0; i < 16; ++i) cands.push_back(rotate(Vec{1, 0}, 2 * PI * i / 16));
        for (int i = 0; i < 8; ++i) cands.push_back(rotate(Vec{0.5, 0}, 2 * PI * i / 8 + PI / 8));
        const int C = int(cands.size());
        std::vector<double> costNC(C), costC(C), thrNC(C), thrC(C);
        std::vector<int> hitNC(C), hitC(C);
        Vec path[HZ + 2];
        for (int c = 0; c < C; ++c) {
            const Vec in = cands[c];
            double base = 0;
            base -= STRAFE_W * dot(in, perp);
            if (norm2(in) < EPS) base += 6;
            // deviate from our own recent velocity (anti linear-prediction)
            base -= DEV_W * norm(in * RUN_V - me.velocity) / (2 * RUN_V);
            for (int pass = 0; pass < 2; ++pass) {
                simSelf(me, in, pass == 0 ? 0 : 3, HZ, R, tick, path);
                int fh = 1000;
                const double th = threatCost(path, HZ, threats, R, tick, fh);
                double lava = 0;
                for (int k = 1; k <= HZ; ++k) if (margin(path[k], ringAt(R, k), tick + k) < 0) lava += 9;
                const double pc = posCost(path[HZ], HZ, R, tick, obs, enemies, eNow, tgt) * 0.7 +
                                  posCost(path[HZ / 2], HZ / 2, R, tick, obs, enemies, eNow, tgt) * 0.3;
                const double total = base + th + lava + pc;
                if (pass == 0) { costNC[c] = total; thrNC[c] = th; hitNC[c] = fh; }
                else { costC[c] = total; thrC[c] = th; hitC[c] = fh; }
            }
        }
        int bNC = 0, bC = 0;
        for (int c = 1; c < C; ++c) {
            if (costNC[c] < costNC[bNC]) bNC = c;
            if (costC[c] < costC[bC]) bC = c;
        }
        act.move = cands[bNC];

        // shield: unavoidable imminent hit
        if (have[SHIELD] && me.cd_end[SHIELD] <= tick && hitNC[bNC] <= 2 && thrNC[bNC] > 30) {
            act.skill = SHIELD;
            act.target = me.pos + Vec{1, 0};
            return act;
        }

        const bool canCast = me.gcd_end <= tick && me.cast == -1 && me.rush_end <= tick;
        if (!canCast) return act;

        // emergency blink
        const int blinkSkill = (have[TELEPORT] && me.cd_end[TELEPORT] <= tick) ? TELEPORT
                             : (have[WIND_STEP] && me.cd_end[WIND_STEP] <= tick) ? WIND_STEP : -1;
        if (blinkSkill >= 0) {
            double minM;
            const int lava = lavaForecast(me, R, tick, 30, minM);
            const bool dodge = hitNC[bNC] <= DODGE_HIT && thrNC[bNC] > DODGE_TP;
            if (lava >= 6 || dodge) {
                Vec L;
                if (chooseBlink(me, obs, SKILLS[blinkSkill].range, enemies, eNow, L)) {
                    act.skill = blinkSkill;
                    act.target = L;
                    return act;
                }
            }
        }

        // blink onto a rune (heal 30 + halves cooldowns, including the blink itself)
        if (RUNE_TP && blinkSkill == TELEPORT && !obs.runes.empty()) {
            const Vec rp = obs.runes.front().pos;
            const double dr = norm(rp - me.pos);
            double dE = 1e9, minM;
            for (int s : enemies) dE = std::min(dE, norm(eNow[s] - rp));
            const bool calm = lavaForecast(me, R, tick, 20, minM) == 0 && minM > 1.0 && thrNC[bNC] < 20;
            if (calm && dr > 3.0 && dr < SKILLS[TELEPORT].range - 0.3 && dE > 2.0 &&
                margin(rp, ringAt(R, 10), tick + 10) > 2.0 && (me.hp < MAX_HP - 20 || dE < dr)) {
                act.skill = TELEPORT;
                act.target = rp;
                return act;
            }
        }

        // offensive casting
        const bool castOk = costC[bC] <= costNC[bNC] + 12 && thrC[bC] <= thrNC[bNC] + 10;
        if (!castOk) return act;
        const Vec mv = cands[bC];
        const auto& e = obs.players[tgt];
        const double dist = norm(eNow[tgt] - me.pos);
        const bool predictable = norm2(e.knockback) > 36 || e.slow_end > e.sample_tick + 2;
        const bool enemyShieldUp = enemyHas(tgt, SHIELD) && (e.shield_end > tick || tick + 6 >= shieldStart[tgt] + 90);
        auto ready = [&](int s) { return (s == FIREBALL || have[s]) && me.cd_end[s] <= tick; };

        // Lightning
        if (ready(LIGHTNING)) {
            Vec aim;
            const double q = aimLightning(me, obs, mv, enemies, tgt, aim);
            const int waited = tick - readySince[LIGHTNING];
            const double need = predictable ? 0.25 : (waited > 60 ? 0.45 : 0.6);
            if (q >= need) {
                act.move = mv; act.skill = LIGHTNING; act.target = aim;
                return act;
            }
        }
        // Meteor
        if (ready(METEOR)) {
            const int age = std::max(0, tick - e.sample_tick);
            const Vec pe = predictEnemy(e, age + 23, R, e.sample_tick);
            const Vec myAt = selfAfter(me, mv, 3, R, tick);
            const double F = enemyFreedom(e, age + 23);
            if (norm(pe - me.pos) <= SKILLS[METEOR].range && norm(myAt - pe) > 4.0 && (F < 3.6 || predictable || dist < 7)) {
                act.move = mv; act.skill = METEOR; act.target = pe;
                return act;
            }
        }
        // Fire mine (invisible to enemies until triggered)
        if (ready(FIRE_MINE)) {
            bool fused = false;
            for (const auto& m : obs.mines) if (m.owner == me.seat && m.detonate_at >= 0) fused = true;
            if (!fused) {
                const int age = std::max(0, tick - e.sample_tick);
                const Vec pe = predictEnemy(e, age + 3 + 9, R, e.sample_tick);
                Vec spot = pe;
                bool ok = norm(pe - me.pos) <= SKILLS[FIRE_MINE].range + 0.8;
                if (!obs.runes.empty()) {
                    const Vec rp = obs.runes.front().pos;
                    const double dEr = norm(eNow[tgt] - rp), dMr = norm(me.pos - rp);
                    if (dEr < dMr + 1.0 && dMr <= SKILLS[FIRE_MINE].range && dEr < 9.0) { spot = rp; ok = true; }
                }
                const Vec place = me.pos + limit(spot - me.pos, SKILLS[FIRE_MINE].range);
                if (ok && norm(spot - me.pos) > 2.5 && info.map.open(place, 0)) {
                    act.move = mv; act.skill = FIRE_MINE;
                    act.target = place;
                    return act;
                }
            }
        }
        // Frostbolt
        if (ready(FROSTBOLT) && !(enemyShieldUp && dist > 6.0)) {
            Vec aim;
            const double q = aimShot(FROSTBOLT, me, e, mv, obs, aim);
            if (q > 0 && (dist < 13.5 || predictable)) {
                act.move = mv; act.skill = FROSTBOLT; act.target = aim;
                return act;
            }
        }
        // Magma orb
        if (ready(MAGMA_ORB) && !(enemyShieldUp && dist > 6.0)) {
            Vec aim;
            const double q = aimShot(MAGMA_ORB, me, e, mv, obs, aim);
            if (q > 0 && (dist < 9.5 || (predictable && q > 0.3))) {
                act.move = mv; act.skill = MAGMA_ORB; act.target = aim;
                return act;
            }
        }
        // Fireball
        if (ready(FIREBALL) && !(enemyShieldUp && dist > 6.0)) {
            Vec aim;
            const double q = aimShot(FIREBALL, me, e, mv, obs, aim);
            if (q > 0 && (dist < 10.0 || (predictable && q > 0.3))) {
                act.move = mv; act.skill = FIREBALL; act.target = aim;
                return act;
            }
        }
        return act;
    }
};

WARLOCK_MAIN(Bot)
