from pathlib import Path

path = Path("work/bot.cpp")
s = path.read_text(encoding="utf-8-sig").replace("\n\n\n", "\n\n")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:130])
    s = s.replace(old, new)

replace("constexpr int LOOK = 36, BRANCHES = 7, PLAN = 20;", "constexpr int LOOK = 36, BRANCHES = 9, PLAN = 22;")
replace("    Vec drive, previous_drive, turn, sample_pos;", """    Vec drive, previous_drive, turn, sample_pos, average_drive;
    struct Prediction {
        int tick = -100;
        std::array<Vec, BRANCHES> pos{};
    };
    std::array<Prediction, 24> validation;
    std::array<double, BRANCHES> reliability{};
    std::array<int, SKILL_COUNT> estimated_fire{};
    std::array<bool, SKILL_COUNT> repertoire{};
    double predict_error = .45;""")
replace("    std::array<Vec, PLAN + 2> pos{};", "    std::array<Vec, PLAN + 2> pos{};")
replace("struct Goal {", """struct Cue {
    Vec origin, target;
    double weight, width, time, speed;
};

struct Goal {""")
replace("    std::vector<Hazard> hazards;", """    std::vector<Hazard> hazards;
    std::vector<Cue> cues;""")
replace("    std::array<PlayerView, DELAY + 3> self_history{};", "    std::array<PlayerView, 32> self_history{};")
replace("            enemies[i].has_shield = includes(SHIELD);", """            for (int s : b) enemies[i].repertoire[s] = true;
            enemies[i].estimated_fire.fill(-1000);
            enemies[i].has_shield = includes(SHIELD);""")
replace("                e.previous_drive = drive;\n                e.sample_pos = p.pos;", """                e.previous_drive = drive;
                auto& proof = e.validation[p.sample_tick % e.validation.size()];
                if (proof.tick == p.sample_tick) {
                    const bool impact = len(p.knockback) > 10. && p.sample_tick > 5;
                    double nearest = 50.;
                    for (int i = 0; i < BRANCHES; ++i) {
                        const double error = len(proof.pos[i] - p.pos);
                        nearest = std::min(nearest, error);
                        if (!impact) e.reliability[i] = e.reliability[i] * .96 +
                            .04 * std::exp(-error * error / 1.1);
                    }
                    if (!impact) e.predict_error = .96 * e.predict_error + .04 * std::min(nearest, 2.);
                }
                e.sample_pos = p.pos;""")
replace("            e.drive = drive;\n            Vec travel", """            e.drive = drive;
            e.average_drive = e.average_drive * .89 + drive * .11;
            Vec travel""")
replace("            e.mass = {.40, .145, .145, .10, .075, .075, .06};", """            e.mass = {.32, .11, .11, .08, .065, .065, .055, .085, .11};""")
replace("            std::array<Vec, BRANCHES> plans{{", """            Vec tactical = unit(recovery_point(p.pos, 4) - p.pos);
            if (norm2(tactical) < .01) {
                const Vec apparent = me().pos - me().velocity * (DT * DELAY);
                if (len(apparent - p.pos) > 5.5) tactical = unit(apparent - p.pos);
                else if (len(apparent - p.pos) < 2.5) tactical = unit(p.pos - apparent);
                else tactical = e.average_drive;
            }
            for (const auto& r : obs->runes) {
                if (norm2(r.pos - p.pos) < 55. && dot(r.pos - p.pos, drive) > 0.) {
                    tactical = unit(r.pos - p.pos);
                    break;
                }
            }
            std::array<Vec, BRANCHES> plans{{""")
replace("                drive * .17, lateral * .92, lateral * -.92, travel * -.82",
        "                drive * .17, lateral * .92, lateral * -.92, travel * -.82, e.average_drive, tactical")
replace("            const int age = now() - p.sample_tick;", """            double sum_mass = 0.;
            for (int i = 0; i < BRANCHES; ++i) {
                e.mass[i] *= .30 + e.reliability[i];
                sum_mass += e.mass[i];
            }
            for (auto& m : e.mass) m /= sum_mass;
            const int age = now() - p.sample_tick;""")
replace("""            }
        }
    }

    Vec projectile_step""", """            }
            const int record_tick = now() + 5;
            auto& record = e.validation[record_tick % e.validation.size()];
            record.tick = record_tick;
            for (int h = 0; h < BRANCHES; ++h) record.pos[h] = e.at(5, h).pos;
        }
    }

    Vec projectile_step""")
replace("        hazards.clear();", "        hazards.clear();\n        cues.clear();")
replace("                if (start > e.last_attack) { e.last_attack = start; e.last_attack_skill = a.skill; }",
        """                if (start > e.last_attack) { e.last_attack = start; e.last_attack_skill = a.skill; }
                e.estimated_fire[a.skill] = std::max(e.estimated_fire[a.skill], start);""")
replace("""        }
    }

    double exposure""", """        }
        for (const auto& e : enemies) {
            if (!e.live || e.cast_since < 0 || now() - e.cast_since > 8) continue;
            const int cast = e.cast_since - 1;
            const int sample = std::max(0, cast - DELAY);
            const auto& old = self_history[sample % self_history.size()];
            if (old.sample_tick != sample) continue;
            const Vec pos = e.at(0).pos;
            const double gap = len(me().pos - pos);
            if (gap > 11.5 || gap < .42) continue;
            for (int skill : {FIREBALL, FROSTBOLT, LIGHTNING, MAGMA_ORB, BOOMERANG, HOOK, SWAP,
                              FIRE_BARRAGE, ARCANE_LANCE}) {
                if (!e.repertoire[skill]) continue;
                const auto& b = SKILLS[skill];
                const int fired = cast + b.windup;
                if (e.estimated_fire[skill] > cast - b.cooldown / 3 &&
                    e.estimated_fire[skill] < fired - 2) continue;
                if (e.estimated_fire[skill] >= fired - 2) continue;
                if (gap > b.range + 1.0) continue;
                const double speed = skill == LIGHTNING ? 45. : b.speed;
                const double intercept = fired + (gap / speed) / DT +
                                         (skill == LIGHTNING ? 4. : 0.);
                if (intercept < now() - 1. || intercept > now() + 13.) continue;
                const Vec source = e.view->pos + e.view->velocity *
                                   (DT * std::clamp(fired - e.view->sample_tick, -4, 4));
                const Vec lead = old.pos + limit(old.velocity, 11.) * (DT * (intercept - sample));
                const Vec target = lead * .72 + old.pos * .28;
                if (skill != MAGMA_ORB && !clear_path(map(), source, target, b.radius * .8)) continue;
                if (norm2(target - source) < EPS) continue;
                const double weight = (skill == MAGMA_ORB ? .70 : skill == FROSTBOLT ? .52 : .48) *
                                      clip((12.5 - gap) / 5., .2, 1.);
                cues.push_back({source, target, weight, BODY_R + b.radius + .27, intercept - now(), speed});
            }
        }
    }

    double exposure""")
replace("        const auto stop = first_wall(map(), p, dir, BODY_R, 8.3);\n        const Vec displaced = p + dir * std::min(8.3, stop.t);",
        """        const double ice = surf.friction(p, info.initial_ring, t) > .90 ? 1.23 : 1.;
        const double heavy = e.repertoire[MAGMA_ORB] || e.repertoire[SHOCKWAVE] ? 10.9 : 8.1;
        const double push = heavy * ice;
        const auto stop = first_wall(map(), p, dir, BODY_R, push);
        const Vec displaced = p + dir * std::min(push, stop.t);""")
replace("        const double los = clear_path(map(), p, source, .29) ? 1. : .40;",
        "        const double los = clear_path(map(), p, source, .29) ? 1. : e.repertoire[MAGMA_ORB] ? .79 : .30;")
replace("        return danger * los * clip((15.5 - d) / 9., .06, 1.);",
        "        return danger * los * clip((16.5 - d) / 11., .08, 1.);")
replace("                if (!solo && d < 13.) {", "                if (!solo && d < 13.) {") if False else None
replace("""            if (!solo && d < 13.) {
                for (const auto& e : enemies) if (e.live) {
                    const double dist = len(e.at(6).pos - p);
                    value += 1.0 * std::max(0., 6.2 - dist) + 1.5 * exposure(p, e, 6);
                }
            }""", """            if (d < 13.) {
                for (const auto& e : enemies) if (e.live) {
                    const double dist = len(e.at(6).pos - p);
                    if (!solo) value += 1.0 * std::max(0., 6.2 - dist);
                    value += (solo ? 1.25 : 2.05) * exposure(p, e, 6);
                }
            }""")
replace("        preferred = (learned(SHOCKWAVE) ? 2.85 : learned(FIRE_BARRAGE) ? 3.85 : 4.6);",
        "        preferred = (learned(SHOCKWAVE) ? 2.80 : learned(FIRE_BARRAGE) ? 4.2 : 5.25);")
replace("        if (!solo) preferred += 1.45;", """        if (!solo) preferred += 1.85;
        if (solo && surf.ring < 6.7) preferred = std::max(3.15, preferred - .85);""")
replace("            double site_cost = BIG;\n            Vec site = at;", """            double site_cost = BIG;
            Vec site = at;
            const double risk_now = exposure(at, e, 0);
            const double health = clip((me().hp - e.view->hp) / 80., -.7, .7);""")
replace("            for (int h = -5; h <= 5; ++h) {\n                const Vec p = target + rotate(radial, h * .33) * preferred;",
        """            for (int h = -9; h <= 9; ++h) {
                const Vec p = target + rotate(radial, h * .32) * preferred;""")
replace("                    value += (i == focus ? .7 : 1.15) * exposure(p, enemies[i], 10);",
        """                    const double weight = (i == focus ? 2.05 : 2.75) + health * .95;
                    value += weight * exposure(p, enemies[i], 10);""")
replace("""                const double reward = solo ? (1.75 + .5 * cfg.aggression) : .98 * cfg.aggression;
                selected = {site, reward, false, true};""", """                const double reward = solo ? (1.60 + .6 * cfg.aggression) : 1.05 * cfg.aggression;
                selected = {site, reward, false, true};
                if (risk_now > .66 && surf.margin(anchor, 18) > surf.margin(site, 18) + 1.7 &&
                    exposure(anchor, e, 9) + .55 < exposure(site, e, 9) && len(at - anchor) < 7.) {
                    selected = {anchor, 2.75, false, false};
                }""")
replace("        const Vec full = knock / 0.12 * DT + direction * (push * .35);",
        """        const double ice = surf.friction(at, info.initial_ring, step) > .90 ? 1.22 : 1.;
        const Vec full = (knock / 0.12 * DT + direction * (push * .35)) * ice;""")
replace("        result.impact = impact;\n        result.urgent = urgent;", """        double phantom = 0.;
        for (const auto& cue : cues) {
            const Vec aim = unit(cue.target - cue.origin);
            const int start = std::max(0, int(cue.time) - 2);
            const int end = std::min(PLAN - 1, int(cue.time) + 3);
            double score = 0.;
            for (int t = start; t <= end; ++t) {
                if (t < shield_for) continue;
                const Vec delta = points[t] - cue.origin;
                if (dot(delta, aim) <= .08) continue;
                const double longitudinal = dot(delta - cue.target, aim) - (t - cue.time) * DT * cue.speed;
                const double lateral = std::abs(cross(delta, aim));
                if (std::abs(longitudinal) > 2.3 || lateral >= cue.width + .85) continue;
                score = std::max(score, cue.weight * 7.4 *
                    clip((cue.width + .85 - lateral) / 1.29) * clip((2.3 - std::abs(longitudinal)) / 1.5));
            }
            phantom = std::max(phantom, score);
        }
        result.impact = impact;
        result.urgent = urgent;""")
replace("""            if (num_enemies() > 1 && spacing < 20.) spacing += .65 * exposure(result.mid, e, 9);""",
        """            const double risk = exposure(result.mid, e, 9);
            const double posture = num_enemies() > 1 ? 1.8 : 1.42;
            spacing += (posture + (self.slow_end > now() ? .65 : 0.)) * risk * cfg.sit;""")
replace("        result.cost = land * cfg.sit + impact * cfg.avoid + zone + progress + stick + spacing + blink_fail;",
        "        result.cost = land * cfg.sit + (impact + phantom) * cfg.avoid + zone + progress + stick + spacing + blink_fail;")
replace("        const double fuzz = .16 + .021 * t;",
        "        const double fuzz = .16 + .021 * t + .18 * enemy.predict_error;")
replace("        const bool casting = can_cast();", "        const bool casting = can_cast() && me().cast != DRAIN;")
replace("        track_self();\n        predict_enemies();",
        """        track_self();
        if (me().cast == DRAIN && me().cast_end >= now() &&
            surf.margin(me().pos, 5) > .6 && norm2(me().knockback) < .0025) {
            return issue(Move{});
        }
        predict_enemies();""")
path.write_text(s, encoding="utf-8")


