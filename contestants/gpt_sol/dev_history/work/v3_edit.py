from pathlib import Path

path = Path("work/bot.cpp")
s = path.read_text(encoding="utf-8")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:120])
    s = s.replace(old, new)

replace("double cost = BIG, impact = 0, urgent = 0, terrain = 0;",
        "double cost = BIG, impact = 0, urgent = 0, terrain = 0, phantom = 0;")

replace("    Vec previous_input, anchor;", "    Vec previous_input, anchor, last_guide;")
replace("    int focus = -1, old_focus = -1;", "    int focus = -1, old_focus = -1, alive_count = 0;")
replace("        const int alive = num_enemies();", "        const int alive = alive_count;")
replace("        predict_enemies();\n        read_hazards();",
        "        predict_enemies();\n        alive_count = num_enemies();\n        read_hazards();")

replace("            const double low_hp = clip((95. - e.view->hp) / 75.);", """            const double low_hp = clip((95. - e.view->hp) / 75.);
            const double reinforcement = clip((e.view->hp - me().hp) / 72., -.75, .9);""")
replace("            const double score = -d + 1.4 * los + 2.4 * low_hp + 1.2 * exposed + (i == old_focus ? 1.15 : 0.);",
        """            const double score = -d + 1.4 * los + (solo ? 2.4 : 1.35) * low_hp + 1.8 * exposed +
                                 (solo ? 0. : 1.1 * reinforcement) + (i == old_focus ? 1.05 : 0.);""")
replace("        if (solo && surf.ring < 6.7) preferred = std::max(3.15, preferred - .85);",
        """        if (solo && surf.ring < 6.7) preferred = std::max(2.45, preferred - .85);
        if (learned(GRAVITY) && ready(GRAVITY)) preferred += .5;
        if (learned(LIGHTNING) && !learned(SHOCKWAVE)) preferred += .28;
        if (!ready(SHIELD) && surf.ring < 7.5 && !solo) preferred += .4;""")
replace("            if (!melee && me().hp > e.view->hp + 35 && solo) preferred -= .35;",
        """            if (!melee && me().hp > e.view->hp + 35 && solo) preferred += .3;
            if (solo && e.view->hp + 40 < me().hp && surf.ring < 5.) preferred += .5;
            if (solo && e.view->hp > me().hp + 35 && surf.ring > 5.) preferred -= .48;""")
replace("                    value += weight * exposure(p, enemies[i], 10);", """                    value += weight * exposure(p, enemies[i], 10);
                    if (!solo && i != focus && len(p - enemies[i].at(8).pos) < 9.) {
                        const Vec first = unit(target - p);
                        const Vec second = unit(enemies[i].at(8).pos - p);
                        value += 1.7 * clip((1. - dot(first, second)) * .6) *
                                 clip((9. - len(p - enemies[i].at(8).pos)) / 4.);
                    }""")
replace("""                (!bridge_ending || surf.margin(site, 55) > 1.0)) {""",
        """                (!bridge_ending || surf.margin(site, 55) > 1.0)) {""")
replace("        result.impact = impact;\n        result.urgent = urgent;",
        "        result.impact = impact;\n        result.urgent = urgent;\n        result.phantom = phantom;")
replace("            if (num_enemies() > 1 && e.view->hp < 35.", "            if (alive_count > 1 && e.view->hp < 35.") if False else None
replace("spacing += clip(minimum - distance, 0., 4.0) * (num_enemies() > 1 ? .48 : .75);",
        "spacing += clip(minimum - distance, 0., 4.0) * (alive_count > 1 ? .48 : .75);")
replace("const double posture = num_enemies() > 1 ? 1.8 : 1.42;",
        "const double posture = alive_count > 1 ? 1.85 : 1.42;")
replace("        if (ready(SHIELD) && (me().slow_end", "        if (ready(SHIELD) && (me().slow_end")
replace("            bool incoming = move.impact > 2.35;",
        "            bool incoming = move.impact > 2.15 || (move.phantom > 3.0 && (move.terrain > 4. || me().hp < 45.));")
replace("""                if (saved > (move.urgent > 3. ? 2.9 : 6.4) && move.impact > estimate.impact + 2.) {""",
        """                const double reduction = move.impact - estimate.impact + .55 * (move.phantom - estimate.phantom);
                if (saved > (move.urgent > 3. ? 2.7 : 5.7) && reduction > 1.85) {""")

replace("""        double movement_loss""", """        double movement_loss""") if False else None
replace("        std::array<Vec, 19> aims{};", "        std::array<Vec, BRANCHES + 12> aims{};")
replace("aims[i + 7] = aims[0]", "aims[i + BRANCHES] = aims[0]")
replace("        const double out = std::max(0., -m_end) - std::max(0., -m) * .63;", """        const double out = std::max(0., -m_end) - std::max(0., -m) * .68;
        const double outbound = clip((1.8 - m) / 3.);
        const bool has_escape = enemy.repertoire[TELEPORT] || enemy.repertoire[WIND_STEP] ||
                                enemy.repertoire[RUSH];""")
replace("        double value = damage + .18 * push + clip(out * 4.9, -20., 55.);", """        double value = damage + .18 * push + clip(out * (has_escape ? 4.1 : 5.1), -20., 55.);
        if (outbound > .12 && push > 20. && m_end < -.8) value += outbound * (has_escape ? 3.5 : 6.5);
        for (const auto& f : obs->fields) {
            if (f.owner != info.seat || f.end_at < now() + hit || norm2(f.pos - e.pos) > 15.6) continue;
            if (skill == FROSTBOLT) value += 10.;
            const double after = len(f.pos - end);
            if (after < 1.7 && f.end_at < now() + hit + 15.) value += damage * 1.1;
            else if (after > 4.4 && f.end_at > now() + hit + 12. && out < 1.8) value -= 6.;
        }""")

replace("        const double since = clip((now() - me().cd_end[skill]) / 160.);",
        "        const double since = clip((now() - me().cd_end[skill]) / 180.);")
replace("        return cut[skill] * cfg.tempo * (1. - .26 * since);",
        "        return cut[skill] * cfg.tempo * (1. - .31 * since);")

replace("    Attack aim_area(int skill, const Move& move, const Enemy& target) const {", """    double gravity_value(Vec center, const Enemy& e, int h, int start) const {
        const Body& origin = e.at(start, h);
        const double initial = len(origin.pos - center);
        if (initial > 4.55) return 0.;
        const double radius = SKILLS[GRAVITY].radius + BODY_R;
        const Vec sampled = (e.at(start + 4, h).pos - origin.pos) / (4 * DT);
        const Vec natural = limit(sampled - origin.knock * .82, RUN_V);
        Body sim = origin;
        sim.pull = {};
        int pull_ticks = 0, inside = 0;
        double loss = 0.;
        for (int t = 0; t < 42; t += 3) {
            const Vec offset = sim.pos - center;
            const double d = len(offset);
            const bool bound = d < radius;
            if (bound) inside += 3;
            if (bound && pull_ticks < 26) {
                sim.pull = limit(sim.pull - unit(offset) * (11.5 * DT * 3), 5.5);
                pull_ticks += 3;
            } else {
                sim.pull = {};
                if (!bound && pull_ticks < 26) pull_ticks = 0;
            }
            const double m = surf.margin(sim.pos, start + t);
            if (m < 0. && bound) loss += 1.2;
            if (t > 18 && !bound && d > radius + 1.1) break;
            Vec flee = unit(offset);
            if (m < 1.1 && dot(flee, unit(recovery_point(sim.pos, start + t) - sim.pos)) < .05) {
                flee = unit(recovery_point(sim.pos, start + t + 4) - sim.pos);
            }
            // Allow the target to change course after the field becomes visible.
            const double blend = clip((t - 2.) / 11., 0., .88);
            Vec drive = natural * (1. - blend) + flee * (RUN_V * blend);
            const double slow = e.view->slow_end > now() + start + t ? e.slow : 1.;
            if (ready(FROSTBOLT) && initial < 1.9 && t > 8 && t < 28) drive = drive * .88;
            drive = drive * (norm2(sim.knock) > 25. ? .30 : slow);
            const double f = surf.friction(sim.pos, info.initial_ring, start + t);
            advance_body(map(), sim, drive, DT * 3);
            sim.knock = sim.knock * (f * f * f);
        }
        double value = inside * .46 + loss;
        const double core = len(sim.pos - center);
        value += clip((2.5 - core) * .72) * (12. + inside * .45);
        if (initial < 1.4) value += 4.2;
        if (inside > 14 && e.view->hp < 29.) value += 5.;
        return value * clip((radius + .6 - initial) / 1.15);
    }

    Attack aim_area(int skill, const Move& move, const Enemy& target) const {""")
replace("""                        const Vec v = e.at(fire + 4, h).pos - e.at(fire, h).pos;
                        const double effective = d + .60 * dot(v, unit(offset));
                        const double rate = e.mass[h] * clip((b.radius + BODY_R + .2 - effective) / .8);
                        const double speed = len(v) / (4 * DT);
                        const bool slow = e.view->slow_end > now() + fire + 8;
                        const double hold = clip(1.4 - (effective * .18 + speed * .074), .22, 1.);
                        const double value = 10.5 + 22.5 * hold + 3. * (slow ? 1. : 0.) +
                                             .8 * clip(2.4 - surf.margin(aim, fire), 0., 5.);
                        chance += rate;
                        score += rate * value;""",
        """                        const double value = gravity_value(aim, e, h, fire);
                        const double rate = e.mass[h] * clip((b.radius + BODY_R + .15 - d) / 1.1);
                        chance += rate;
                        score += e.mass[h] * value;""")
replace("            if (skill == METEOR && norm2(move.end - aim) < 3.5 * 3.5) score -= 18.;",
        """            if (skill == GRAVITY) {
                if (ready(FROSTBOLT) && chance > .55) score += 3.5;
                for (const auto& f : obs->fields)
                    if (f.owner == info.seat && f.end_at > now() + 17 && norm2(aim - f.pos) < 9.) score -= 4.5;
            }
            if (skill == METEOR && norm2(move.end - aim) < 3.5 * 3.5) score -= 18.;""")
replace("        if (ready(DRAIN) && MAX_HP", "        if (ready(DRAIN) && MAX_HP")
replace("        Vec guide = waypoint(me().pos, goal.pos, surf.margin(me().pos) < 0.);",
        """        Vec guide = waypoint(me().pos, goal.pos, surf.margin(me().pos) < 0.);
        if (!goal.rune && surf.margin(me().pos) > .85 && norm2(last_guide - guide) < .65 * .65 &&
            map().open(last_guide, BODY_R + .035)) guide = guide * .8 + last_guide * .2;
        last_guide = guide;""")

replace("        Attack best;\n        for (int skill : info.builds[info.seat]) {", """        std::array<Attack, 3> attacks;
        const auto nominate = [&](Attack a) {
            if (a.score <= 0. || a.skill < 0) return;
            for (auto& slot : attacks) if (a.score > slot.score) std::swap(a, slot);
        };
        for (int skill : info.builds[info.seat]) {""")
replace("                better(best, aim_shockwave(move));", "                nominate(aim_shockwave(move));")
replace("                if (num_enemies() > 1 && e.view->hp < 35. && attack.chance > .28)",
        "                if (alive_count > 1 && e.view->hp < 35. && attack.chance > .28)")
replace("                better(best, attack);\n            }\n        }\n        if (ready(DRAIN)",
        "                nominate(attack);\n            }\n        }\n        if (ready(DRAIN)")
replace("if (near > 4.8 || me().hp < 31.) better(best, {DRAIN, -1, me().pos, 8. + std::min(9., near), 1.});",
        "if (near > 4.8 || me().hp < 31.) nominate({DRAIN, -1, me().pos, 8. + std::min(9., near), 1.});")

begin = s.index("        const double best_opportunity =")
end = s.index("    }\n};", begin)
s = s[:begin] + """        const double health_factor = me().hp < 35. ? 1.18 : .85;
        Attack selected;
        Move selected_move;
        double utility = std::max(0., defensive_gain);
        for (const auto& candidate : attacks) {
            if (candidate.score <= utility) break;
            Move while_casting = candidate.skill == DRAIN ? forecast_move({}, guide, DRAIN, candidate.target)
                                                          : best_move(guide, candidate.skill, candidate.target, true);
            Attack action = candidate;
            if (candidate.seat >= 0 && norm2(while_casting.input - move.input) > .22 &&
                while_casting.terrain < move.terrain + 6.0 && SKILLS[candidate.skill].windup >= 2) {
                const auto& e = enemies[candidate.seat];
                Attack adjusted;
                if (candidate.skill == LIGHTNING) adjusted = aim_lightning(while_casting, e);
                else if (candidate.skill == RUSH) adjusted = aim_rush(while_casting, e);
                else if (SKILLS[candidate.skill].power > 0 && candidate.skill != FIRE_BARRAGE)
                    adjusted = aim_projectile(candidate.skill, while_casting, e);
                if (adjusted.skill == candidate.skill) {
                    action.target = adjusted.target;
                    action.score = .22 * action.score + .78 * adjusted.score;
                    if (candidate.skill == RUSH) {
                        while_casting = forecast_move(while_casting.input, guide, RUSH, action.target);
                    }
                }
            }
            const double risk = std::max(0., while_casting.cost - move.cost);
            const double net = action.score - health_factor * risk;
            if (net > utility && (while_casting.urgent < move.urgent + 14. || action.score > 25.)) {
                selected = action;
                selected_move = while_casting;
                utility = net;
            }
        }
        if (selected.skill >= 0) return issue(selected_move, selected.skill, selected.target);
        if (defensive_gain > 0.) return issue(defense, defense.skill, defense.aim);
        return issue(move);
""" + s[end:]
path.write_text(s, encoding="utf-8")

