// Warlock AI Arena bot (claude_sonnet).  Single self-contained C++17 file.
// Fixed build, MPC-style dodging, latency-aware aiming, ring/lava awareness.
#include "warlock.hpp"

using namespace warlock;

#ifndef DEV_BUILD
#define DEV_BUILD ARCANE_LANCE, RUSH, BOOMERANG
#endif

namespace {

constexpr int HZ = 20;
inline double sqr(double x) { return x * x; }

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed = 88172645463325252ULL) : s(seed ? seed : 1) {}
    std::uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    double uni() { return double(next() >> 11) / 9007199254740992.0; }
};

struct EnemyEst {
    int seat = -1;
    const PlayerView* v = nullptr;
    Vec pos;            // estimated position at the current tick
    double dist = 0;
    bool locked = false;   // cannot steer (big knockback / slowed)
    bool casting = false;
};

struct Threat {
    Vec p, v;
    double r = 0, life = 0, value = 0, kb = 0, speed = 0;
    int skill = 0, owner = -1;
    bool homing = false;
};

struct Blast {
    Vec pos;
    double reach = 0, value = 0, kb = 0;
    int k0 = 0, k1 = 0;       // active tick offsets (inclusive); instantaneous if k0 == k1
    bool lasting = false;
    double core = 0;
};

struct Plan {
    int skill = -1;
    Vec target;
    double score = -1e18;
    int windup = 0;
};

struct Bot {
    GameInfo info;
    Build chosen;
    bool have[SKILL_COUNT] = {};
    mutable Rng rng;
    const Observation* O = nullptr;

    int strafe_sign = 1, strafe_until = 0;
    Vec prev_dir;
    std::vector<EnemyEst> en;
    int tgt = -1;
    std::vector<Threat> threats;
    std::vector<Blast> blasts;
    double pref = 8.0;
    Vec best_path[HZ + 1];

    Build choose_build(const GameInfo&) { return Build{DEV_BUILD}; }

    void init(const GameInfo& gi) {
        info = gi;
        chosen = gi.builds.at(gi.seat);
        for (int s : chosen) if (s >= 0 && s < SKILL_COUNT) have[s] = true;
        rng = Rng(0x9e3779b97f4a7c15ULL * (gi.seat + 1) + gi.count * 7919ULL);
        pref = 8.0;
        if (have[RUSH] || have[SHOCKWAVE]) pref = 5.5;
        if (have[LIGHTNING] || have[METEOR] || have[MAGMA_ORB]) pref = std::max(pref, 7.5);
    }

    // ------------------------------------------------------------ geometry
    static double seg_dist(Vec a, Vec b, Vec c) {
        const Vec ab = b - a;
        const double L2 = norm2(ab);
        if (L2 < EPS) return norm(c - a);
        const double t = std::clamp(dot(c - a, ab) / L2, 0.0, 1.0);
        return norm(c - (a + ab * t));
    }
    bool wall_clear(Vec a, Vec b, double r) const {
        for (const auto& w : info.map.walls)
            if (seg_dist(a, b, w.pos) < w.radius + r) return false;
        return true;
    }
    double ring_at(int k) const {
        double r = O->radius;
        if (O->tick + k > 160) r -= 0.03 * k;
        return std::max(0.0, r);
    }
    double margin(Vec p, int k) const {
        double m = ring_at(k) - norm(p);
        const Map& mp = info.map;
        if (!mp.islands.empty()) {
            double best = -1e9;
            for (const auto& a : mp.islands) best = std::max(best, a.radius - norm(p - a.pos));
            if (O->tick + k < mp.bridge_until)
                best = std::max(best, std::min(mp.bridge_length - std::abs(p.x), mp.bridge_width - std::abs(p.y)));
            m = std::min(m, best);
        }
        return m;
    }
    double fric(Vec p, int k) const {
        return info.map.friction(p, ring_at(k), info.initial_ring, O->tick + k);
    }

    // ------------------------------------------------------------ enemy model
    Vec predict_pos(const PlayerView& e, int n) const {
        Vec pos = e.pos, kb = e.knockback;
        const bool dash = e.rush_end > e.sample_tick;
        Vec vol = e.velocity - e.knockback;
        if (!dash && norm(vol) > RUN_V * 1.02) vol = limit(vol, RUN_V);
        const double tau = (e.seat >= 0 && e.seat < MAX_PLAYERS) ? hist[e.seat].tau : 1.5;
        for (int k = 0; k < n; ++k) {
            const int t = e.sample_tick + k;
            double gain = 1.0;
            if (dash) gain = t < e.rush_end ? 1.0 : 0.0;
            else gain = std::exp(-k * DT / tau);
            Vec np = pos + (vol * gain + kb) * DT;
            if (!info.map.open(np)) {
                Vec nx{np.x, pos.y}, ny{pos.x, np.y};
                if (info.map.open(nx)) np = nx; else if (info.map.open(ny)) np = ny; else np = pos;
            }
            pos = np;
            kb = kb * info.map.friction(pos, O->radius, info.initial_ring, t);
            if (norm2(kb) < .0025) kb = {};
        }
        return pos;
    }
    // predicted impact point of a projectile fired after `windup` ticks
    Vec lead(const EnemyEst& e, Vec origin, double speed, int windup, double* tof = nullptr) const {
        const int stale = std::max(0, O->tick - e.v->sample_tick);
        double t = windup + norm(e.pos - origin) / speed / DT;
        Vec target = e.pos;
        for (int it = 0; it < 4; ++it) {
            target = predict_pos(*e.v, stale + int(std::lround(t)));
            t = windup + norm(target - origin) / speed / DT;
        }
        if (tof) *tof = t;
        return target;
    }

    struct Hist {
        int last_sample = -1, last_event = 0;
        Vec last_vol;
        double tau = 1.5;
        bool init = false;
    };
    Hist hist[MAX_PLAYERS];
    int shield_cast_tick[MAX_PLAYERS] = {-1000, -1000, -1000, -1000, -1000, -1000, -1000, -1000};
    int shield_end_seen[MAX_PLAYERS] = {0, 0, 0, 0, 0, 0, 0, 0};

    // can this enemy reflect our projectile right now? (it carries a shield whose cooldown has elapsed)
    bool shield_ready(int seat) const {
        if (seat < 0 || seat >= int(info.builds.size())) return false;
        const auto& b = info.builds[seat];
        if (std::find(b.begin(), b.end(), int(SHIELD)) == b.end()) return false;
        if (shield_uses[seat] == 0 && O->tick > 300) return false;  // never seen it used: do not hold back forever
        return O->tick - shield_cast_tick[seat] >= SKILLS[SHIELD].cooldown - 4;
    }
    int shield_uses[MAX_PLAYERS] = {0, 0, 0, 0, 0, 0, 0, 0};

    void update_history() {
        for (const auto& p : O->players) {
            if (p.seat < 0 || p.seat >= MAX_PLAYERS) continue;
            if (p.shield_end > p.sample_tick && p.shield_end != shield_end_seen[p.seat]) {
                shield_end_seen[p.seat] = p.shield_end;
                shield_cast_tick[p.seat] = p.shield_end - 10;
                ++shield_uses[p.seat];
            }
            Hist& h = hist[p.seat];
            if (p.sample_tick == h.last_sample) continue;
            const Vec vol = p.velocity - p.knockback;
            if (h.init && p.rush_end <= p.sample_tick) {
                if (norm(vol - h.last_vol) > 2.5) {
                    const double interval = std::clamp((p.sample_tick - h.last_event) * DT, 0.25, 4.0);
                    h.tau = 0.6 * h.tau + 0.4 * std::max(0.35, interval);
                    h.last_event = p.sample_tick;
                }
            } else if (!h.init) {
                h.last_event = p.sample_tick;
            }
            h.tau = std::max(h.tau, std::min(4.0, (p.sample_tick - h.last_event) * DT));
            h.last_vol = vol;
            h.last_sample = p.sample_tick;
            h.init = true;
        }
    }

    void build_enemies() {
        en.clear();
        update_history();
        const PlayerView& me = O->self();
        for (const auto& p : O->players) {
            if (p.seat == me.seat || p.team == me.team || !p.alive) continue;
            EnemyEst e;
            e.seat = p.seat;
            e.v = &p;
            e.pos = predict_pos(p, std::max(0, O->tick - p.sample_tick));
            e.dist = norm(e.pos - me.pos);
            e.locked = norm(p.knockback) > 6.0 || p.slow_end > O->tick;
            e.casting = p.cast >= 0;
            en.push_back(e);
        }
        tgt = -1;
        double best = 1e18;
        for (int i = 0; i < int(en.size()); ++i) {
            const double sc = en[i].dist - 0.03 * (MAX_HP - en[i].v->hp);
            if (sc < best) { best = sc; tgt = i; }
        }
    }

    void build_threats() {
        threats.clear();
        blasts.clear();
        const PlayerView& me = O->self();
        for (const auto& pr : O->projectiles) {
            if (O->players[pr.owner].team == me.team) continue;
            const double spd = norm(pr.velocity);
            if (spd < EPS) continue;
            const int age = std::max(0, O->tick - pr.sample_tick);
            Threat t;
            t.v = pr.velocity;
            t.p = pr.pos + pr.velocity * (DT * age);
            t.speed = spd;
            const double rem = pr.remaining - spd * DT * age;
            if (rem <= 0) continue;
            t.life = rem / spd / DT;
            t.r = pr.radius;
            t.skill = pr.skill;
            t.kb = pr.knockback;
            t.owner = pr.owner;
            t.homing = pr.skill == ARCANE_LANCE && !pr.reflected;
            // a boomerang with more than its 11.5 m outgoing range left is on its way back: harmless to non-owners
            if (pr.skill == BOOMERANG && pr.remaining > SKILLS[BOOMERANG].range + 0.05) continue;
            t.value = pr.damage + 0.5 * pr.knockback;
            if (pr.skill == FROSTBOLT) t.value += 14;
            if (pr.skill == HOOK) t.value += 20;
            if (pr.skill == SWAP) t.value = 10;
            threats.push_back(t);
        }
        for (const auto& w : O->warnings) {
            if (w.skill != METEOR) continue;
            Blast b;
            const bool mine = O->players[w.owner].team == me.team;
            b.pos = w.pos;
            b.reach = SKILLS[METEOR].radius + BODY_R + 0.15;
            b.k0 = b.k1 = std::max(0, w.fire_tick - O->tick);
            b.value = mine ? 9.0 : 40.0 + 0.5 * SKILLS[METEOR].knockback;
            b.kb = mine ? 9.0 : SKILLS[METEOR].knockback;
            blasts.push_back(b);
        }
        for (const auto& m : O->mines) {
            if (O->players[m.owner].team == me.team || m.detonate_at < 0) continue;
            Blast b;
            b.pos = m.pos;
            b.reach = SKILLS[FIRE_MINE].radius + BODY_R + 0.2;
            b.k0 = b.k1 = std::max(0, int(std::ceil(m.detonate_at - O->tick - EPS)));
            b.value = 12 + 0.5 * SKILLS[FIRE_MINE].knockback;
            b.kb = SKILLS[FIRE_MINE].knockback;
            blasts.push_back(b);
        }
        for (const auto& f : O->fields) {
            if (O->players[f.owner].team == me.team) continue;
            Blast b;
            b.pos = f.pos;
            b.reach = f.radius + BODY_R + 0.25;
            b.k0 = 0;
            b.k1 = std::max(0, int(std::ceil(f.end_at - O->tick - EPS)));
            b.lasting = true;
            b.value = 0.7;  // per tick inside
            b.kb = f.knockback;
            b.core = 1.2 + BODY_R + 0.2;
            blasts.push_back(b);
        }
    }

    // ------------------------------------------------------------ self motion
    void simulate(Vec input, int half_ticks, Vec* path) const {
        const PlayerView& me = O->self();
        Vec p = me.pos, kb = me.knockback;
        const bool slowed = me.slow_end > O->tick;
        const bool dashing = me.rush_end > O->tick;
        const Vec dash = dashing ? me.velocity - me.knockback : Vec{};
        path[0] = p;
        for (int k = 0; k < HZ; ++k) {
            double f = (k < half_ticks) ? 0.5 : 1.0;
            if (norm2(kb) > RUN_V * RUN_V) f = std::min(f, 0.30);
            if (slowed && O->tick + k < me.slow_end) f *= 0.30;
            Vec v = input * (RUN_V * f) + kb;
            if (dashing && O->tick + k < me.rush_end) v = dash + kb;
            Vec np = p + v * DT;
            if (!info.map.open(np)) {
                Vec nx{np.x, p.y}, ny{p.x, np.y};
                if (info.map.open(nx)) np = nx; else if (info.map.open(ny)) np = ny; else np = p;
            }
            p = np;
            kb = kb * fric(p, k);
            if (norm2(kb) < .0025) kb = {};
            path[k + 1] = p;
        }
    }

    double hit_cost(Vec at, Vec dir, double value, double kb, int k) const {
        double c = value;
        if (kb > 1.0 && norm2(dir) > EPS) {
            const double f = fric(at, k);
            const Vec pushed = at + unit(dir) * (kb * DT / std::max(0.05, 1.0 - f));
            const double m = margin(pushed, k + 8);
            if (m < 0.0) c += 120 + 25 * std::min(8.0, -m);
            else if (m < 2.0) c += 12 * (2.0 - m);
        }
        return c;
    }

    // projectile / blast danger for a candidate path; also reports the first hit tick
    double path_danger(const Vec* path, double rad_extra, int* first_hit = nullptr) const {
        double total = 0;
        int fh = 999;
        for (const auto& t : threats) {
            if (t.homing) {
                Vec lp = t.p;
                for (int k = 0; k < HZ && k < t.life; ++k) {
                    const Vec dir = unit(path[k] - lp);
                    const Vec lv = dir * t.speed;
                    const Vec myv = (path[k + 1] - path[k]) / DT;
                    if (physics::contact(lp - path[k], lv - myv, t.r + BODY_R + rad_extra, DT) < INF) {
                        total += hit_cost(path[k], lv, t.value, t.kb, k);
                        fh = std::min(fh, k);
                        break;
                    }
                    lp = lp + lv * DT;
                }
                continue;
            }
            for (int k = 0; k < HZ && k < t.life; ++k) {
                const Vec pp = t.p + t.v * (DT * k);
                const Vec myv = (path[k + 1] - path[k]) / DT;
                if (physics::contact(pp - path[k], t.v - myv, t.r + BODY_R + rad_extra + 0.08, DT) < INF) {
                    total += hit_cost(path[k], t.v, t.value, t.kb, k);
                    fh = std::min(fh, k);
                    break;
                }
            }
        }
        for (const auto& b : blasts) {
            if (!b.lasting) {
                if (b.k0 <= HZ) {
                    const int k = std::min(b.k0, HZ);
                    const double d = norm(path[k] - b.pos);
                    if (d < b.reach) {
                        total += hit_cost(path[k], path[k] - b.pos, b.value, b.kb, k);
                        fh = std::min(fh, k);
                    }
                }
            } else {
                for (int k = 0; k <= HZ && k <= b.k1; ++k) {
                    if (norm(path[k] - b.pos) < b.reach) total += b.value;
                }
                if (b.k1 <= HZ && norm(path[b.k1] - b.pos) < b.core) {
                    total += 30;
                    fh = std::min(fh, b.k1);
                }
            }
        }
        if (first_hit) *first_hit = fh;
        return total;
    }

    struct MoveEval {
        Vec dir;
        double cost = 1e18, danger = 0;
        int lava_frames = 0;
        int first_hit = 999;
        Vec path[HZ + 1];
    };

    double eval_path(const Vec* path, Vec input, MoveEval& out) const {
        double cost = 0;
        int lava = 0;
        for (int k = 1; k <= HZ; ++k) {
            const double m = margin(path[k], k);
            const double w = (k <= 10) ? 1.0 : 0.6;
            if (m < 0) { cost += w * (3.0 + 2.5 * std::min(6.0, -m)); ++lava; }
            else if (m < 3.5) cost += w * 0.12 * sqr(3.5 - m);
        }
        out.lava_frames = lava;
        int fh = 999;
        const double dg = path_danger(path, 0.0, &fh);
        out.danger = dg;
        out.first_hit = fh;
        cost += dg;
        const Vec pe = path[10];
        const PlayerView& me = O->self();
        if (tgt >= 0) {
            const EnemyEst& e = en[tgt];
            const int stale = std::max(0, O->tick - e.v->sample_tick);
            const Vec ep = predict_pos(*e.v, stale + 10);
            const double d = norm(pe - ep);
            const double rn = std::max(3.0, ring_at(10));
            const double want = std::min(en.size() >= 2 ? pref + 2.5 : pref, 0.55 * rn + 1.0);
            const double dd = d < want ? (want - d) * 0.5 : (d - want);
            cost += 2.0 * sqr(dd / 4.0);
            const double rme = norm(pe), ren = norm(ep);
            if (rme > ren) cost += 1.4 * (rme - ren);
            const Vec dir = unit(ep - me.pos);
            const Vec perp{-dir.y, dir.x};
            if (e.dist < 15.0) cost -= 2.2 * strafe_sign * dot(input, perp);
        }
        for (int i = 0; i < int(en.size()); ++i) {
            if (i == tgt) continue;
            const int stale = std::max(0, O->tick - en[i].v->sample_tick);
            const Vec ep = predict_pos(*en[i].v, stale + 10);
            const double d = norm(pe - ep);
            const double avoid = std::min(9.0, 0.5 * std::max(3.0, ring_at(10)));
            if (d < avoid) cost += 1.1 * (avoid - d);
        }
        cost += 22.0 * sqr(norm(pe) / std::max(3.0, ring_at(10)));
        // ring-out geometry: where would a hit send me / the enemy?
        for (int i = 0; i < int(en.size()); ++i) {
            const int stale = std::max(0, O->tick - en[i].v->sample_tick);
            const Vec ep = predict_pos(*en[i].v, stale + 10);
            const double d = norm(pe - ep);
            if (d > 14.0) continue;
            const double reach = (i == tgt ? 11.0 : 8.0);
            const double mm = margin(pe + unit(pe - ep) * reach, 14);
            if (mm < 0) cost += 7.0 + 1.6 * std::min(8.0, -mm);
            else if (mm < 3.0) cost += 1.5 * (3.0 - mm);
            if (i == tgt) {
                const double em = margin(ep + unit(ep - pe) * 11.0, 14);
                if (em < 0) cost -= 4.0 + 1.0 * std::min(8.0, -em);
            }
        }
        // runes
        if (!O->runes.empty()) {
            const RuneView& r = O->runes.front();
            double my_d = norm(me.pos - r.pos), en_d = 1e9;
            for (const auto& e : en) en_d = std::min(en_d, norm(e.pos - r.pos));
            if (my_d < en_d * 1.1 + 1.0) cost += 0.7 * norm(pe - r.pos);
        }
        cost += 0.25 * norm(input - prev_dir);
        cost += (rng.uni() - 0.5) * 0.25;
        return cost;
    }

    MoveEval choose_move(int half_ticks) {
        MoveEval best;
        Vec cands[40];
        int n = 0;
        cands[n++] = Vec{0, 0};
        for (int i = 0; i < 16; ++i) cands[n++] = rotate({1, 0}, 2 * PI * i / 16);
        for (int i = 0; i < 8; ++i) cands[n++] = rotate({0.5, 0}, 2 * PI * i / 8 + PI / 8);
        for (int i = 0; i < n; ++i) {
            MoveEval ev;
            ev.dir = cands[i];
            simulate(cands[i], half_ticks, ev.path);
            ev.cost = eval_path(ev.path, cands[i], ev);
            if (ev.cost < best.cost) best = ev;
        }
        return best;
    }

    // ------------------------------------------------------------ skills
    bool ready(int s) const { return have[s] && O->self().cd_end[s] <= O->tick; }
    bool can_cast() const {
        const PlayerView& me = O->self();
        return me.gcd_end <= O->tick && me.cast == -1 && me.rush_end <= O->tick;
    }
    bool in_enemy_field(Vec p) const {
        for (const auto& f : O->fields)
            if (O->players[f.owner].team != O->self().team && norm(p - f.pos) <= f.radius + BODY_R) return true;
        return false;
    }

    void consider(Plan& best, int skill, double score, Vec target, int windup) {
        if (score > best.score) { best.skill = skill; best.score = score; best.target = target; best.windup = windup; }
    }

    // earliest shield contact tick on the chosen path, or 999
    int shield_contact(const MoveEval& mv, double& value) const {
        int first = 999;
        value = 0;
        for (const auto& t : threats) {
            if (t.skill == BOOMERANG && false) continue;
            for (int k = 0; k < 10 && k < t.life; ++k) {
                Vec tp = t.p + t.v * (DT * k);
                Vec tv = t.v;
                if (t.homing) {
                    // approximate: homing lance approaches along straight line to us
                    Vec dir = unit(mv.path[k] - t.p);
                    tp = t.p + dir * (t.speed * DT * k);
                    tv = dir * t.speed;
                }
                const Vec myv = (mv.path[k + 1] - mv.path[k]) / DT;
                if (physics::contact(tp - mv.path[k], tv - myv, t.r + SKILLS[SHIELD].radius, DT) < INF) {
                    if (k < first) first = k;
                    value = std::max(value, t.value);
                    break;
                }
            }
        }
        return first;
    }

    Plan plan_cast(const MoveEval& base) {
        Plan best;
        const PlayerView& me = O->self();
        const Vec P = me.pos;
        // ---- shield (usable while casting)
        if (ready(SHIELD)) {
            double val = 0;
            const int k = shield_contact(base, val);
            if (k <= 8 && val >= 9.0 && (base.danger >= 3.0 || val >= 20.0))
                return Plan{SHIELD, P + Vec{1, 0}, 1000, 0};
        }
        if (!can_cast()) return best;
        const bool safe_now = margin(P, 0) > 0.2;
        // ---- escape blinks (a blink also removes 60% of the remaining knockback)
        if ((base.lava_frames >= 3 || !safe_now) && !in_enemy_field(P)) {
            const int sk = ready(TELEPORT) ? TELEPORT : (ready(WIND_STEP) ? WIND_STEP : -1);
            if (sk >= 0) {
                const double range = SKILLS[sk].range;
                const double f0 = fric(P, 2);
                const Vec kb_after = me.knockback * (std::pow(f0, 2) * 0.4);
                const Vec slide = kb_after * (DT / std::max(0.04, 1.0 - f0));
                Vec bestp = P;
                double bestm = -1e9;
                for (int i = 0; i < 16; ++i) {
                    for (double frac : {1.0, 0.65}) {
                        const Vec q = P + rotate({range * frac, 0}, 2 * PI * i / 16);
                        if (!info.map.open(q)) continue;
                        double m = margin(q + slide, 12);
                        m = std::min(m, margin(q, 3) + 1.0);
                        m -= 0.04 * norm(q);
                        if (m > bestm) { bestm = m; bestp = q; }
                    }
                }
                const Vec stay_end = P + me.knockback * (DT / std::max(0.04, 1.0 - f0));
                const double stay_m = std::min(margin(P, 3), margin(stay_end, 12));
                if (bestm > stay_m + 1.0 && bestm > 0.3) return Plan{sk, bestp, 900, 1};
            }
        }
        if (tgt < 0) return best;
        const EnemyEst& e = en[tgt];
        const int stale = std::max(0, O->tick - e.v->sample_tick);
        const double dist = e.dist;
        const bool locked = e.locked;
        const double lockb = locked ? 1.0 : 0.0;

        auto proj = [&](int s, double base_score, double max_d, bool wall_sensitive) {
            if (!ready(s)) return;
            const Skill& sk = SKILLS[s];
            double tof = 0;
            const Vec tp = lead(e, P, sk.speed, sk.windup, &tof);
            const double d = norm(tp - P);
            if (d > std::min(max_d, sk.range - 0.5) || d < 0.8) return;
            if (wall_sensitive && !wall_clear(P, tp, sk.radius)) return;
            double sc = base_score + 12 * lockb - 0.4 * d;
            // a ready enemy shield bounces heavy projectiles back at us: keep them for when it is on cooldown
            if (shield_ready(e.seat) && (s == MAGMA_ORB || s == HOOK || s == ARCANE_LANCE)) sc -= 30;
            consider(best, s, sc, P + unit(tp - P) * std::max(d, 1.0), sk.windup);
        };

        // knockback / combo skills
        if (ready(SHOCKWAVE)) {
            const Vec tp = predict_pos(*e.v, stale + 3);
            if (norm(tp - P) < SKILLS[SHOCKWAVE].radius + BODY_R - 0.3)
                consider(best, SHOCKWAVE, 92, P, SKILLS[SHOCKWAVE].windup);
        }
        if (ready(RUSH) && !in_enemy_field(P)) {
            const Vec tp = predict_pos(*e.v, stale + 5);
            const double d = norm(tp - P);
            if (d < 5.0 && d > 0.8) {
                const Vec dir = unit(tp - P);
                const Vec end = P + dir * (SKILLS[RUSH].range * 0.9);
                if (margin(end, 8) > 0.8 && wall_clear(P, end, BODY_R))
                    consider(best, RUSH, 86 + 6 * lockb, P + dir * d, SKILLS[RUSH].windup);
            }
        }
        if (ready(LIGHTNING)) {
            const Vec tp = predict_pos(*e.v, stale + SKILLS[LIGHTNING].windup + 6);
            const double d = norm(tp - P);
            if (d < 15.2 && d > 1.0 && wall_clear(P, tp, 0.1))
                consider(best, LIGHTNING, 72 + 16 * lockb - 0.3 * d, P + unit(tp - P) * std::max(d, 1.0), SKILLS[LIGHTNING].windup);
        }
        if (ready(METEOR)) {
            const Vec tp = predict_pos(*e.v, stale + SKILLS[METEOR].windup + 20);
            const double d = norm(tp - P);
            if (d < 16.5 && d > 4.2) {
                double sc = 40 + 38 * lockb + (e.casting ? 8 : 0);
                const double stay = norm(tp - e.pos);
                sc -= 4.0 * std::min(6.0, stay);
                consider(best, METEOR, sc, tp, SKILLS[METEOR].windup);
            }
        }
        proj(MAGMA_ORB, 66, 17.0, false);
        if (ready(ARCANE_LANCE) && dist < 11.0 && dist > 2.5 && wall_clear(P, e.pos, 0.3))
            consider(best, ARCANE_LANCE, 62 + 8 * lockb - (shield_ready(e.seat) ? 30 : 0), e.pos, SKILLS[ARCANE_LANCE].windup);
        if (ready(HOOK)) {
            const bool follow = ready(LIGHTNING) || ready(METEOR) || ready(RUSH) || ready(SHOCKWAVE) || ready(MAGMA_ORB);
            proj(HOOK, follow ? 60 : 46, 15.0, true);
        }
        proj(FROSTBOLT, e.v->slow_end > O->tick ? 20 : 56, 18.0, true);
        proj(FIRE_BARRAGE, 58, 9.0, true);
        proj(BOOMERANG, 50, 10.8, true);
        proj(FIREBALL, 50, 16.0, true);
        if (ready(SWAP) && safe_now == false) proj(SWAP, 30, 17.0, true);
        if (ready(GRAVITY)) {
            const Vec tp = predict_pos(*e.v, stale + SKILLS[GRAVITY].windup + 8);
            const double d = norm(tp - P);
            if (d < 14.0 && d > 3.0) consider(best, GRAVITY, 42 + 22 * lockb, tp, SKILLS[GRAVITY].windup);
        }
        if (ready(FIRE_MINE)) {
            const Vec tp = predict_pos(*e.v, stale + 14);
            Vec spot = tp;
            const double d = norm(tp - P);
            if (d > 6.6) spot = P + unit(tp - P) * 6.6;
            if (d < 9.0 && info.map.open(spot, 0) && margin(spot, 10) > 0.5 && norm(spot - P) > 2.2)
                consider(best, FIRE_MINE, 38 + 14 * lockb, spot, SKILLS[FIRE_MINE].windup);
        }
        if (ready(DRAIN) && me.hp < MAX_HP - 25 && dist > 11.0 && base.danger < 1.0 && margin(P, 6) > 2.5 &&
            O->projectiles.empty() && norm(me.knockback) < 0.1)
            consider(best, DRAIN, 30, P + Vec{1, 0}, SKILLS[DRAIN].windup);
        return best;
    }

    // ------------------------------------------------------------ main
    Action decide(const Observation& obs) {
        try {
            return decide_impl(obs);
        } catch (...) {
            Action a;
            const Vec c = obs.self().pos;
            a.move = norm(c) > 1.0 ? unit(c * -1.0) : Vec{};
            return a;
        }
    }

    Action decide_impl(const Observation& obs) {
        O = &obs;
        const PlayerView& me = obs.self();
        if (!me.alive) return {};
        if (obs.tick >= strafe_until) {
            strafe_sign = rng.uni() < 0.5 ? 1 : -1;
            strafe_until = obs.tick + 4 + int(rng.uni() * 9);
        }
        build_enemies();
        build_threats();

        MoveEval base = choose_move(me.cast != -1 && me.cast != FIRE_BARRAGE ? std::max(0, me.cast_end - obs.tick) : 0);
        if (me.cast == DRAIN) {
            Vec still[HZ + 1];
            simulate(Vec{}, 0, still);
            if (path_danger(still, 0.0) < 5.0 && margin(me.pos, 0) > 1.0) {
                prev_dir = {};
                return Action{};
            }
        }
        Plan plan = plan_cast(base);
        Action act;
        act.move = base.dir;
        MoveEval chosen_move = base;
        if (plan.skill >= 0) {
            const int half = (plan.skill == SHIELD || plan.skill == FIRE_BARRAGE) ? 0 : plan.windup;
            if (half > 0 && me.cast == -1) {
                MoveEval alt = choose_move(half);
                const bool escape = plan.skill == TELEPORT || plan.skill == WIND_STEP;
                if (escape || alt.danger <= base.danger + 8.0) chosen_move = alt;
                else plan.skill = -1;
            }
            if (plan.skill >= 0) {
                act.skill = plan.skill;
                act.target = plan.target;
                if (plan.skill == DRAIN) chosen_move.dir = Vec{};
            }
        }
        act.move = chosen_move.dir;
        if (plan.skill == DRAIN) act.move = {};
        prev_dir = act.move;
        return act;
    }
};

}  // namespace

WARLOCK_MAIN(Bot)
