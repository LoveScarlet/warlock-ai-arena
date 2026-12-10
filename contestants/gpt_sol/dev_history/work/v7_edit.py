from pathlib import Path

path = Path("work/bot.cpp")
s = path.read_text(encoding="utf-8")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:125])
    s = s.replace(old, new)

replace("    double weight, width, time, speed;\n    bool beam;",
        "    double weight, width, time, speed, release;\n    bool beam;")
a = s.index("        resolve_shot_risks();")
b = s.index("    void resolve_shot_risks()", a)
s = s[:a] + """        resolve_shot_risks();
        read_cast_cues();
    }

    void read_cast_cues() {
        for (const auto& e : enemies) {
            if (!e.live) continue;
            const double gap = len(me().pos - e.at(0).pos);
            if (gap > 11.2 || gap < .43) continue;
            const bool observed = e.cast_since >= 0 && now() - e.cast_since <= 8;
            const int cast = observed ? e.cast_since - 1 : now() - 1;
            const int sample = std::max(0, cast - DELAY);
            const auto& old = self_history[sample % self_history.size()];
            if (old.sample_tick != sample) continue;
            for (int skill : {FIREBALL, FROSTBOLT, LIGHTNING, MAGMA_ORB, BOOMERANG, HOOK, SWAP,
                              FIRE_BARRAGE, ARCANE_LANCE}) {
                if (!e.repertoire[skill] || (!observed && skill != MAGMA_ORB &&
                    skill != FROSTBOLT && skill != FIREBALL && skill != HOOK)) continue;
                if (!observed && (gap > 8.2 || now() < 7 || e.last_attack > now() - 7)) continue;
                const auto& b = SKILLS[skill];
                const int fired = cast + b.windup;
                const int last = e.estimated_fire[skill];
                if (last > cast - b.cooldown * .50) continue;
                if (gap > b.range + 1.0) continue;
                const double speed = skill == LIGHTNING ? 0. : b.speed;
                const Vec source = e.view->pos + e.view->velocity *
                                   (DT * std::clamp(fired - e.view->sample_tick, -4, 6));
                const double risk = (skill == MAGMA_ORB || skill == HOOK ? 1.28 : skill == FROSTBOLT ? 1.1 : .78);
                const double readiness = clip((cast - last - b.cooldown * .45) / (b.cooldown * .45), .2, 1.);
                const double anticipation = observed ? 1.0 : .24 * readiness;
                const Vec travel = limit(old.velocity, 11.);
                const double danger = clip(-surf.margin(me().pos + unit(me().pos - source) * 10.5, 16) / 6.);
                for (double lead : {.50, .96, 1.30}) {
                    double at = skill == LIGHTNING ? fired + 6. : fired + gap / (speed * DT);
                    Vec target = old.pos;
                    for (int k = 0; k < 2; ++k) {
                        target = old.pos + travel * (DT * lead * std::max(0., at - sample));
                        if (speed > 0.) at = fired + len(target - source) / (speed * DT);
                    }
                    if (at < now() - 1.6 || at > now() + 13.0) continue;
                    if (skill != MAGMA_ORB && !clear_path(map(), source, target, b.radius * .85)) continue;
                    const Vec dir = unit(target - source);
                    if (norm2(dir) < EPS) continue;
                    const double weight = risk * anticipation * (lead == .96 ? 1. : .64) *
                                          (1. + .57 * danger) * clip((13. - gap) / 6., .18, 1.0);
                    cues.push_back({source, dir, weight, BODY_R + b.radius + .30,
                                    at - now(), speed, double(fired - now()), skill == LIGHTNING});
                }
            }
        }
    }

""" + s[b:]
a = s.index("        double phantom = 0.;")
b = s.index("        result.impact = impact;", a)
s = s[:a] + """        double phantom = 0.;
        for (const auto& cue : cues) {
            const int start = std::max(0, int(std::floor(cue.time)) - 2);
            const int end = std::min(PLAN - 1, int(cue.time) + 3);
            double score = 0.;
            for (int t = start; t <= end; ++t) {
                if (t < shield_for || t + 1 < cue.release) continue;
                const Vec offset = points[t] - cue.target * (cue.speed * DT * (t - cue.release)) - cue.origin;
                const Vec dv = points[t + 1] - points[t] - cue.target * (cue.speed * DT);
                const double proj = dot(offset, cue.target);
                const double relative = norm2(dv) > EPS ? clip(-dot(offset, dv) / norm2(dv)) : .0;
                const double longitudinal = cue.beam ? .59 * (t - cue.time) :
                                                      proj + dot(dv, cue.target) * relative;
                const double lateral = std::abs(cross(offset + dv * relative, cue.target));
                if (cue.beam && dot(points[t] - cue.origin, cue.target) <= .08) continue;
                if (std::abs(longitudinal) > 2.2 || lateral >= cue.width + .84) continue;
                const double precise = clip((cue.width + .84 - lateral) / 1.36);
                const double timing = clip((2.2 - std::abs(longitudinal)) / 1.42);
                score = std::max(score, cue.weight * 10.2 * precise * timing / (1. + .045 * t));
            }
            phantom = std::max(phantom, score);
        }
""" + s[b:]
replace("        const bool new_shield = skill == SHIELD;", "        const bool new_shield = skill == SHIELD;")
replace("        if (m < -1.1 && !selected.rune) selected = {anchor, 4.5, false, false};",
        """        if (m < -1.1 && !selected.rune) selected = {anchor, 4.5, false, false};
        if (m < -.6 && norm2(me().knockback) < 4.0 && best_anchor_cost < BIG && !selected.rune) {
            const Vec nearest = recovery_point(at, 2);
            if (map().open(nearest) && clear_path(map(), at, nearest, BODY_R) && len(nearest - at) + .7 < len(anchor - at) &&
                surf.margin(nearest, int(len(nearest - at) * 5)) > -.33) selected = {nearest, 4.7, false, false};
        }""")
replace("        return {skill, target, me().pos, value - threshold(skill), clip(chance)};",
        """        const double certainty = target >= 0 ? clip(.48 + .90 * chance, .55, 1.) : 1.;
        return {skill, target, me().pos, value * certainty - threshold(skill), clip(chance)};""")
path.write_text(s, encoding="utf-8")

