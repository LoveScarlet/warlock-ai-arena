// Warlock AI Arena - entry
#include "warlock.hpp"

using namespace warlock;

#ifndef BUILD_IDX
#define BUILD_IDX 21   // RUSH + SHOCKWAVE + FIRE_MINE (9 gold) - final loadout
#endif

static Build pickBuild() {
    static const Build all[] = {
        {MAGMA_ORB, FROSTBOLT, TELEPORT},      // 0 : 10
        {MAGMA_ORB, FROSTBOLT, SHIELD},        // 1 : 10
        {MAGMA_ORB, FROSTBOLT, BOOMERANG},     // 2 : 7
        {MAGMA_ORB, FROSTBOLT, FIRE_MINE},     // 3 : 7
        {MAGMA_ORB, FROSTBOLT, RUSH},          // 4 : 8
        {MAGMA_ORB, FROSTBOLT, WIND_STEP},     // 5 : 7
        {MAGMA_ORB, FROSTBOLT, LIGHTNING},     // 6 : 8
        {MAGMA_ORB, FROSTBOLT, METEOR},        // 7 : 9
        {MAGMA_ORB, FROSTBOLT, HOOK},          // 8 : 8
        {MAGMA_ORB, FROSTBOLT, ARCANE_LANCE},  // 9 : 9
        {MAGMA_ORB, FROSTBOLT, SWAP},          // 10: 8
        {MAGMA_ORB, FROSTBOLT, DRAIN},         // 11: 7
        {MAGMA_ORB, FROSTBOLT, FIRE_BARRAGE},  // 12: 8
        {RUSH, SHOCKWAVE, MAGMA_ORB},          // 13: 10
        {RUSH, SHOCKWAVE, FROSTBOLT},          // 14: 9
        {FROSTBOLT, SHOCKWAVE, MAGMA_ORB},     // 15: 9
        {FROSTBOLT, METEOR, RUSH},             // 16: 9
        {FROSTBOLT, MAGMA_ORB, GRAVITY},       // 17: 9
        {MAGMA_ORB, BOOMERANG, SHIELD},        // 18: 10
        {FROSTBOLT, BOOMERANG, TELEPORT},      // 19: 9
        {MAGMA_ORB, BOOMERANG, TELEPORT},      // 20: 10
        {RUSH, SHOCKWAVE, FIRE_MINE},          // 21: 9
        {RUSH, SHOCKWAVE, WIND_STEP},          // 22: 9
        {RUSH, SHOCKWAVE, LIGHTNING},          // 23: 10
        {RUSH, SHOCKWAVE, HOOK},               // 24: 10
        {RUSH, SHOCKWAVE, BOOMERANG},          // 25: 9
        {RUSH, MAGMA_ORB, FIRE_MINE},          // 26: 8
        {RUSH, SHOCKWAVE, DRAIN},              // 27: 9
        {RUSH, SHOCKWAVE, SWAP},               // 28: 10
        {FROSTBOLT, METEOR, SHOCKWAVE},        // 29: 10
        {MAGMA_ORB, METEOR, FROSTBOLT},        // 30: 9
        {RUSH, SHOCKWAVE, MAGMA_ORB},          // 31: 10 (=13)
        {SHOCKWAVE, MAGMA_ORB, FIRE_MINE},     // 32: 9
        {RUSH, MAGMA_ORB, BOOMERANG},          // 33: 8
        {RUSH, MAGMA_ORB, FROSTBOLT},          // 34: 8 (=4)
    };
    return all[BUILD_IDX];
}

namespace {
inline double clampd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }
inline double kbDist(double kb) { return kb * DT / (1.0 - 0.88); }
}  // namespace

struct Bot {
    GameInfo info;
    Build chosen;
    int me = 0;

    Vec home{};
    double homeRing = -1e9;
    int homeTick = -100000;
    int homeBridge = -1;

    Build choose_build(const GameInfo& gi) {
        (void)gi;
        return pickBuild();  // fixed loadout, never adapts to mode / map / seat
    }

    void init(const GameInfo& gi) {
        info = gi;
        me = gi.seat;
        chosen = gi.builds.at(gi.seat);
    }

    bool has(int s) const { return std::find(chosen.begin(), chosen.end(), s) != chosen.end(); }
    bool safeAt(Vec p, double ring, int t) const { return info.map.safe(p, ring, t); }

    double clearance(Vec p, double ring, int t) const {
        if (!safeAt(p, ring, t)) return -1.0;
        static const double rr[4] = {1.0, 2.2, 3.8, 5.8};
        for (int k = 0; k < 4; ++k)
            for (int a = 0; a < 8; ++a)
                if (!safeAt(p + rotate(Vec{1, 0}, a * PI / 4.0) * rr[k], ring, t)) return rr[k] - 1.0;
        return 5.8;
    }

    Vec homePoint(double ring, int T, Vec from) {
        const int bridge = T < info.map.bridge_until ? 1 : 0;
        if (std::abs(ring - homeRing) < 0.2 && T - homeTick < 6 && bridge == homeBridge) return home;
        std::vector<Vec> cand;
        cand.push_back({0, 0});
        for (const auto& isl : info.map.islands) {
            const Vec toO = unit(Vec{0, 0} - isl.pos);
            for (double f : {0.0, 0.35, 0.65, 0.95}) cand.push_back(isl.pos + toO * (isl.radius * f));
        }
        for (int a = 0; a < 12; ++a)
            cand.push_back(rotate(Vec{ring * 0.5, 0}, 2 * PI * a / 12));
        Vec best{};
        double bs = -1e18;
        for (const Vec& c : cand) {
            const double cl = clearance(c, ring, T);
            if (cl < 0) continue;
            const double s = cl * 4.0 - norm(c) * 0.55 - 0.55 * norm(c - from);
            if (s > bs) { bs = s; best = c; }
        }
        home = best; homeRing = ring; homeTick = T; homeBridge = bridge;
        return home;
    }

    Action decide(const Observation& obs) {
        Action A;
        A.skill = -1;
        const PlayerView& S = obs.self();
        A.target = S.pos;
        if (!S.alive) return A;
        const int T = obs.tick;
        const double ring = obs.radius;
        const Map& M = info.map;

        struct Enemy { const PlayerView* v; Vec pos, vel; double d; bool slowed, shielded, casting; };
        std::vector<Enemy> en;
        for (const auto& p : obs.players) {
            if (!p.alive || p.team == S.team) continue;
            const double lag = std::max(0, T - p.sample_tick) * DT;
            Enemy e;
            e.v = &p;
            e.pos = p.pos + p.velocity * lag;
            e.vel = p.velocity;
            e.d = norm(e.pos - S.pos);
            e.slowed = p.slow_end > T;
            e.shielded = p.shield_end > T;
            e.casting = p.cast >= 0;
            en.push_back(e);
        }
        if (en.empty()) return A;
        std::sort(en.begin(), en.end(), [](const Enemy& a, const Enemy& b) { return a.d < b.d; });
        const Enemy& mainE = en[0];
        const Vec home = homePoint(ring, T, S.pos);

        struct Shot { Vec pos, vel; double r; int skill; int owner; };
        std::vector<Shot> shots;
        for (const auto& sh : obs.projectiles) {
            if (sh.owner < 0 || sh.owner >= (int)obs.players.size()) continue;
            if (obs.players[sh.owner].team == S.team) continue;
            const double lag = std::max(0, T - sh.sample_tick) * DT;
            shots.push_back({sh.pos + sh.velocity * lag, sh.velocity, sh.radius, sh.skill, sh.owner});
        }

        auto inEnemyField = [&](Vec p) {
            for (const auto& f : obs.fields) {
                if (f.owner < 0 || f.owner >= (int)obs.players.size()) continue;
                if (obs.players[f.owner].team == S.team) continue;
                if (f.end_tick <= T) continue;
                const double reach = f.radius + BODY_R;
                if (norm2(p - f.pos) <= reach * reach) return true;
            }
            return false;
        };

        // ================= movement =================
        const bool safeNow = safeAt(S.pos, ring, T);
        const Vec drift = S.knockback;
        double frac = 1.0;
        if (S.slow_end > T) frac *= 0.30;
        if (norm2(S.knockback) > RUN_V * RUN_V) frac *= 0.30;
        if (S.cast >= 0 && S.cast != FIRE_BARRAGE) frac *= 0.50;

        const bool ffa = info.mode != 0;
        double wantD = 9.0;
        if (has(MAGMA_ORB) && has(FROSTBOLT)) wantD = 10.0;
        if (has(SHOCKWAVE)) wantD = (S.cd_end[SHOCKWAVE] <= T && !ffa) ? 3.0 : 6.5;
        if (has(RUSH) && !has(SHOCKWAVE)) wantD = 6.0;
        if (ffa) wantD += 3.0;

        // pseudo-random jitter so our path is not trivially predictable
        std::uint32_t rs = (std::uint32_t)(S.seat * 2654435761u + (std::uint32_t)T * 2246822519u);
        rs ^= rs >> 13; rs *= 2654435761u; rs ^= rs >> 16;
        const double jit = ((rs & 1023) / 1023.0) * 2.0 - 1.0;

        const Vec toE = unit(mainE.pos - S.pos);
        Vec want = Vec{-toE.y, toE.x} * ((((T / 14) % 2) ? 1.0 : -1.0) + jit * 0.55);
        want += toE * clampd((mainE.d - wantD) * 0.32, -1.0, 1.0);
        const double clNow = clearance(S.pos, ring, T);
        if (clNow < 3.4) want += unit(home - S.pos) * ((3.4 - clNow) * 1.1);
        const double dHome = norm(S.pos - home);
        if (dHome > 2.0) want += unit(home - S.pos) * clampd((dHome - 2.0) * 0.25, 0.0, 1.4);
        // rune attraction
        const RuneView* pick = nullptr;
        double pickD = 1e9;
        for (const auto& r : obs.runes) {
            if (!safeAt(r.pos, ring, T)) continue;
            const double d = norm(r.pos - S.pos);
            if (d < pickD) { pickD = d; pick = &r; }
        }
        if (pick) {
            double w = 3.4 + (S.hp < 110 ? 1.6 : 0.0);
            if (pickD < 3.0) w += 2.5;
            want += unit(pick->pos - S.pos) * w;
        }
        want = norm2(want) > EPS ? unit(want) : Vec{};

        auto missMargin = [&](Vec vel) {
            double m = 1e9;
            for (const auto& s : shots) {
                if (s.skill == ARCANE_LANCE) continue;
                const Vec p0 = s.pos - S.pos;
                const Vec vr = s.vel - vel;
                const double a = norm2(vr);
                double t = a > 1e-9 ? -dot(p0, vr) / a : 0.0;
                t = clampd(t, 0.0, 0.70);
                const double d = norm(p0 + vr * t);
                m = std::min(m, d - (s.r + BODY_R));
            }
            return m;
        };

        Vec bestDir{};
        double bestScore = -1e18;
        const double horizon = 0.28;
        for (int i = 0; i < 16; ++i) {
            const Vec d = rotate(Vec{1, 0}, 2 * PI * i / 16.0);
            const Vec vel = d * (RUN_V * frac) + drift;
            const Vec mp = S.pos + vel * horizon;
            double sc = 30.0 * dot(d, want);
            const double cl = clearance(mp, ring, T + 8);
            if (cl < 0) sc -= 1400;
            else sc += 190.0 * std::min(cl, 3.0);
            if (!M.open(mp, BODY_R)) sc -= 700;
            const double mm = missMargin(vel);
            if (mm < 0.0) sc += 2600.0 * mm;
            else sc += 12.0 * std::min(mm, 2.0);
            for (const auto& e : en) {
                const double dd = norm(mp - e.pos);
                if (dd < 2.6) sc -= (2.6 - dd) * 95.0;
                if (ffa && dd < 6.5) sc -= (6.5 - dd) * 30.0;
                if (dd > 17.0) sc -= (dd - 17.0) * 2.0;
            }
            for (const auto& s : shots) {
                if (s.skill != ARCANE_LANCE) continue;
                const double dd = norm(mp - s.pos);
                if (dd < 3.5) sc -= (3.5 - dd) * 40.0;
            }
            for (const auto& w : obs.warnings) {
                if (w.owner >= 0 && w.owner < (int)obs.players.size() && obs.players[w.owner].team == S.team) continue;
                const double dm = norm(mp - w.pos);
                if (dm < w.radius + BODY_R + 0.4) sc -= 320;
            }
            for (const auto& m : obs.mines) {
                if (m.owner < 0 || m.owner >= (int)obs.players.size()) continue;
                if (obs.players[m.owner].team == S.team || m.detonate_at < 0) continue;
                const double dm = norm(mp - m.pos);
                if (dm < 2.4 + BODY_R + 0.4) sc -= 260;
            }
            if (inEnemyField(mp)) sc -= 150;
            if (sc > bestScore) { bestScore = sc; bestDir = d; }
        }
        A.move = bestDir;

        // ---------- lava recovery ----------
        const Vec fut = S.pos + drift * 0.5;
        const bool futBad = !safeAt(fut, ring, T + 10);
        const bool inField = inEnemyField(S.pos);
        auto canCast = [&](int s) {
            return has(s) && S.cd_end[s] <= T && S.gcd_end <= T && S.cast < 0 && S.rush_end <= T;
        };
        if ((!safeNow || futBad) && norm(fut - home) > 1.5) {
            if (canCast(TELEPORT) && !inField) { A.skill = TELEPORT; A.target = home; return A; }
            if (canCast(RUSH) && !inField) { A.skill = RUSH; A.target = home; return A; }
            if (canCast(WIND_STEP) && !inField) { A.skill = WIND_STEP; A.target = home; return A; }
        }

        // ---------- shield parry ----------
        if (has(SHIELD) && S.cd_end[SHIELD] <= T && S.shield_end <= T) {
            double tti = INF;
            for (const auto& s : shots) {
                if (s.skill == ARCANE_LANCE) continue;
                const double t = physics::contact(S.pos - s.pos, s.vel - S.velocity, s.r + BODY_R + 0.12, 0.6);
                if (t < tti) tti = t;
            }
            if (tti < 0.40) { A.skill = SHIELD; A.target = S.pos; return A; }
        }

        if (S.gcd_end > T || S.cast >= 0 || S.rush_end > T) return A;

        // ================= offence =================
        auto ready = [&](int s) { return has(s) && S.cd_end[s] <= T; };

        // Predict where an enemy will be `tau` seconds from now.  While it is being
        // knocked back its motion is deterministic (pure decaying impulse), so the
        // prediction is very accurate; free movement is down-weighted a little.
        auto predict = [&](const Enemy& e, double tau) {
            const int n = std::max(0, (int)std::lround(tau / DT));
            const double decay = (1.0 - std::pow(0.88, n)) / (1.0 - 0.88) * DT;
            const Vec kb = e.v->knockback;
            const Vec vol = e.vel - kb;
            const bool thrown = norm2(kb) > 9.0;
            return e.pos + kb * decay + vol * tau * (thrown ? 1.0 : 0.72);
        };
        auto intercept = [&](const Enemy& e, double speed, double windup) {
            double t = windup * DT + norm(e.pos - S.pos) / speed;
            for (int it = 0; it < 4; ++it) t = windup * DT + norm(predict(e, t) - S.pos) / speed;
            return predict(e, t);
        };
        auto hitProb = [&](const Enemy& e, double flight, double radius) {
            const double react = std::max(0.0, flight - 0.18);
            double mob = norm(e.vel - e.v->knockback);
            if (e.slowed) mob *= 0.30;
            if (e.casting) mob *= 0.55;
            if (norm2(e.v->knockback) > 9.0) mob *= 0.25;
            const double dodge = mob * react * 0.45;
            double p = 0.95 - 0.32 * dodge / (radius + 0.30);
            if (e.slowed) p += 0.22;
            if (norm2(e.v->knockback) > 9.0) p += 0.28;
            if (e.casting) p += 0.10;
            return clampd(p, 0.10, 0.95);
        };
        auto pushValue = [&](const Enemy& e, Vec dir, double kb) {
            const Vec land = e.pos + dir * kbDist(kb);
            return clearance(land, ring, T + 60) < 0 ? 60.0 : 0.0;
        };
        auto blockedShot = [&](Vec a, Vec b, double rad) {
            const Vec d = b - a;
            const double len = norm(d);
            if (len < EPS) return false;
            const Vec u = d / len;
            for (const auto& w : M.walls) {
                const Vec n = w.pos - a;
                const double along = dot(n, u);
                if (along <= 0.0 || along > len) continue;
                if (norm2(n - u * along) < (w.radius + rad) * (w.radius + rad)) return true;
            }
            return false;
        };
        auto clashRisk = [&](Vec dir, double power) {
            double risk = 0;
            for (const auto& s : shots) {
                const Vec rel = s.pos - S.pos;
                const double along = dot(rel, dir);
                if (along < 0.3 || along > 16.0) continue;
                const double perp = norm(rel - dir * along);
                if (perp < 1.3) risk += std::max(0.0, 2.5 - perp) * 0.5;
            }
            return std::min(1.0, risk / std::max(1.0, power));
        };

        bool frostAir = false;
        for (const auto& sh : obs.projectiles)
            if (sh.owner == S.seat && sh.skill == FROSTBOLT) frostAir = true;

        int ti = 0;
        double tv = -1e18;
        for (int i = 0; i < (int)en.size(); ++i) {
            const double v = (1.0 + (160.0 - en[i].v->hp) / 90.0) / (1.0 + en[i].d / 9.0) +
                             (safeAt(en[i].pos, ring, T) ? 0.0 : 0.6);
            if (v > tv) { tv = v; ti = i; }
        }
        const Enemy& e = en[ti];
        const double dist = e.d;

        struct Cand { double score; int skill; Vec target; };
        std::vector<Cand> cands;
        auto push = [&](double score, int skill, Vec target) {
            if (score > 0.01) cands.push_back({score, skill, target});
        };

        if (ready(MAGMA_ORB) && dist > 1.0 && dist < 17.6 && !e.shielded) {
            const Vec aim = intercept(e, SKILLS[MAGMA_ORB].speed, SKILLS[MAGMA_ORB].windup);
            const Vec dir = unit(aim - S.pos);
            const double ft = SKILLS[MAGMA_ORB].windup * DT + norm(aim - S.pos) / SKILLS[MAGMA_ORB].speed;
            double p = hitProb(e, ft, 0.62);
            if (frostAir) p = std::min(0.95, p + 0.30);
            p *= 1.0 - 0.55 * clashRisk(dir, 4.0);
            push(p * (14.0 + pushValue(e, dir, 44.0) * 1.6), MAGMA_ORB, aim);
        }
        if (ready(FROSTBOLT) && dist > 1.0 && dist < 19.0 && !e.shielded && !e.slowed) {
            const Vec aim = intercept(e, SKILLS[FROSTBOLT].speed, SKILLS[FROSTBOLT].windup);
            const Vec dir = unit(aim - S.pos);
            const double ft = SKILLS[FROSTBOLT].windup * DT + norm(aim - S.pos) / SKILLS[FROSTBOLT].speed;
            double p = hitProb(e, ft, 2.2);
            p *= 1.0 - 0.6 * clashRisk(dir, 1.0);
            push(p * 34.0, FROSTBOLT, aim);
        }
        if (S.cd_end[FIREBALL] <= T && dist > 1.0 && dist < 17.0 && !e.shielded) {
            const Vec aim = intercept(e, SKILLS[FIREBALL].speed, SKILLS[FIREBALL].windup);
            const Vec dir = unit(aim - S.pos);
            const double ft = SKILLS[FIREBALL].windup * DT + norm(aim - S.pos) / SKILLS[FIREBALL].speed;
            double p = hitProb(e, ft, 0.36);
            p *= 1.0 - 0.5 * clashRisk(dir, 2.0);
            if (blockedShot(S.pos, aim, 0.36)) p *= 0.15;
            push(p * (12.0 + pushValue(e, dir, 27.0) * 1.0), FIREBALL, aim);
        }
        if (ready(BOOMERANG) && dist > 1.5 && dist < 11.5 && !e.shielded) {
            const Vec aim = intercept(e, SKILLS[BOOMERANG].speed, SKILLS[BOOMERANG].windup);
            const Vec dir = unit(aim - S.pos);
            const double ft = SKILLS[BOOMERANG].windup * DT + norm(aim - S.pos) / SKILLS[BOOMERANG].speed;
            double p = hitProb(e, ft, 0.38);
            p *= 1.0 - 0.5 * clashRisk(dir, 2.0);
            if (blockedShot(S.pos, aim, 0.38)) p *= 0.2;
            push(p * (9.0 + pushValue(e, dir, 20.0) * 0.6) * 1.2, BOOMERANG, aim);
        }
        if (ready(LIGHTNING) && dist > 1.0 && dist < 15.5) {
            const Vec tp = predict(e, SKILLS[LIGHTNING].windup * DT + 0.30);
            const Vec dir = unit(tp - S.pos);
            bool blocked = false;
            for (const auto& w : M.walls) {
                const Vec n = w.pos - S.pos;
                const double along = dot(n, dir);
                if (along <= 0 || along > 16.0) continue;
                if (norm2(n - dir * along) < (w.radius + 0.35) * (w.radius + 0.35)) blocked = true;
            }
            if (!blocked) {
                double p = e.slowed ? 0.72 : 0.46;
                if (e.casting) p += 0.10;
                push(p * 30.0, LIGHTNING, tp);
            }
        }
        if (ready(METEOR) && dist < 17.0) {
            const Vec tp = predict(e, 0.55 + SKILLS[METEOR].windup * DT);
            double p = 0.24;
            if (e.slowed) p = 0.70;
            if (e.casting) p += 0.10;
            if (dist < 5.0) p += 0.10;
            p = std::min(p, 0.85);
            push(p * 44.0, METEOR, tp);
        }
        if (ready(FIRE_MINE) && dist < 6.8) {
            Vec tp = predict(e, 0.35);
            if (norm(tp - S.pos) > 6.4) tp = S.pos + unit(tp - S.pos) * 6.4;
            if (M.open(tp, 0)) push(26.0, FIRE_MINE, tp);
        }
        if (ready(HOOK) && dist > 1.5 && dist < 16.0) {
            const Vec aim = intercept(e, SKILLS[HOOK].speed, SKILLS[HOOK].windup);
            const Vec dir = unit(aim - S.pos);
            const double ft = SKILLS[HOOK].windup * DT + norm(aim - S.pos) / SKILLS[HOOK].speed;
            double p = hitProb(e, ft, 0.34);
            p *= 1.0 - 0.5 * clashRisk(dir, 2.0);
            if (blockedShot(S.pos, aim, 0.34)) p *= 0.2;
            push(p * 26.0, HOOK, aim);
        }
        if (ready(ARCANE_LANCE) && dist > 1.0 && dist < 12.0) {
            { Vec am = intercept(e, SKILLS[ARCANE_LANCE].speed, SKILLS[ARCANE_LANCE].windup);
              push(blockedShot(S.pos, am, 0.26) ? 5.0 : 26.0, ARCANE_LANCE, am); }
        }
        if (ready(FIRE_BARRAGE) && dist > 1.2 && dist < 9.5 && !e.shielded) {
            { Vec am = predict(e, 0.18);
              push(blockedShot(S.pos, am, 0.24) ? 4.0 : 26.0, FIRE_BARRAGE, am); }
        }
        if (ready(SHOCKWAVE)) {
            if (dist < 3.34) {
                const Vec dir = unit(e.pos - S.pos);
                double sc = 46.0 + pushValue(e, dir, 40.0) * 1.5;
                if (!safeAt(e.pos, ring, T)) sc += 30.0;
                push(sc, SHOCKWAVE, S.pos);
            } else {
                int near = 0;
                for (const auto& s : shots) if (norm(s.pos - S.pos) < 3.0) ++near;
                if (near >= 2) push(25.0, SHOCKWAVE, S.pos);
            }
        }
        if (ready(GRAVITY) && dist < 15.0 && dist > 2.0) {
            push(34.0, GRAVITY, predict(e, 0.35 + SKILLS[GRAVITY].windup * DT));
        }
        if (ready(DRAIN) && S.hp < 105.0 && dist > 10.0 && safeNow && norm2(drift) < 0.4) push(34.0, DRAIN, S.pos);
        if (ready(RUSH) && !e.shielded && dist > 1.4 && dist < 7.0) {
            const Vec dir = unit(e.pos - S.pos);
            double sc = 24.0 + pushValue(e, dir, 36.0) * 1.3;
            if (!safeAt(e.pos, ring, T)) sc += 25.0;
            if (ffa && e.v->hp > 60.0) sc *= 0.45;
            push(sc, RUSH, e.pos + dir * 6.0);
        }

        if (!cands.empty()) {
            auto best = cands[0];
            for (const auto& c : cands) if (c.score > best.score) best = c;
            A.skill = best.skill;
            A.target = best.target;
        }
        return A;
    }
};

WARLOCK_MAIN(Bot)
