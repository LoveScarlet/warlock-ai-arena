from pathlib import Path

path = Path("work/bot.cpp")
s = path.read_text(encoding="utf-8")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:130])
    s = s.replace(old, new)

replace("    bool can_catch = false, can_brawl = false;", """    bool can_catch = false, can_brawl = false;
    int returning_id = -1, returning_since = -100;
    Vec previous_boom;
    double ffa_hold = 0.;""")
replace("    std::array<int, SKILL_COUNT> attempt_tick{};",
        "    std::array<int, SKILL_COUNT> attempt_tick{};")
a = s.index("            if (a.skill == BOOMERANG && len(a.velocity) < 16.0)")
b = s.index("            if (norm2(a.pos - me().pos)", a)
s = s[:a] + """            if (a.skill == BOOMERANG) {
                const double speed = len(a.velocity);
                if (a.owner == info.seat && speed > 18.) {
                    returning_id = a.id;
                    returning_since = -100;
                    previous_boom = unit(a.velocity);
                }
                if (speed < 16.0) {
                    if (a.owner != info.seat || me().cd_end[BOOMERANG] <= now() + 15 ||
                        len(a.pos - me().pos) > 9.6) continue;
                    Vec direction = unit(a.velocity);
                    int delay = 0;
                    if (speed < 1.0) {
                        if (returning_id != a.id) continue;
                        if (returning_since < 0) returning_since = now();
                        delay = std::max(0, returning_since + 4 - now());
                        direction = previous_boom * -1.;
                    }
                    const double ahead = dot(me().pos - a.pos, direction);
                    const double reach = std::min(a.remaining - .12, 8.65);
                    for (double offset : {.15, .92, 1.65}) {
                        const double distance = clip(ahead + offset, .0, std::max(.0, reach));
                        const Vec target = a.pos + direction * distance;
                        const double self_distance = len(target - me().pos);
                        const double value = self_distance * .83 + .17 * distance;
                        const double inside = surf.margin(target, delay + int(distance / (DT * 10.5)) + 3);
                        const double run = (me().slow_end > now() ? self_slow : 1.);
                        if (self_distance > 3.05 || inside < .72 ||
                            (self_distance - .69) * 2.1 > (distance + delay * DT * 10.5) * run ||
                            !map().open(target) || !clear_path(map(), me().pos, target, BODY_R) || value > catch_cost) continue;
                        can_catch = true;
                        catch_cost = value;
                        catch_pos = target;
                    }
                    continue;
                }
            }
""" + s[b:]
replace("    void choose_goal() {", """    double crossed_fire(Vec position, int step) const {
        if (alive_count < 2) return 0.;
        double closest_foe = INF;
        double pressure = 0., flank = 0.;
        Vec strongest{};
        for (const auto& e : enemies) {
            if (!e.live) continue;
            const Vec origin = e.at(step).pos;
            const Vec ray = origin - position;
            const double distance = len(ray);
            if (distance > 12.0 || distance < .2) continue;
            double rival = 20.;
            for (const auto& f : enemies) {
                if (!f.live || f.view->team == e.view->team) continue;
                const Vec offset = f.at(step).pos - origin;
                if (norm2(offset) < rival * rival) rival = len(offset);
            }
            const bool see = clear_path(map(), origin, position, .33);
            const double focus = clip((rival + 2.7 - distance) / 5.25, .17, 1.);
            const double range = clip((12. - distance) / 7.5);
            const double weight = focus * range * (see ? 1. : e.repertoire[MAGMA_ORB] ? .77 : .27);
            pressure += weight;
            if (distance < closest_foe) { closest_foe = distance; strongest = ray / distance; }
            else flank += weight * clip((1 - dot(strongest, ray / distance)) * .64);
        }
        return (2.35 + 1.9 * ffa_hold) * std::max(0., pressure - .52) + (1.25 + ffa_hold) * flank;
    }

    void choose_goal() {""")
replace("        const bool solo = alive <= 1;", """        const bool solo = alive <= 1;
        double healthy = 0.;
        for (const auto& e : enemies) if (e.live) healthy += e.view->hp;
        healthy /= std::max(1, alive);
        ffa_hold = solo ? .0 : clip((me().hp - healthy + 17.) / 61., .0, 1.);
        if (me().hp < 46.) ffa_hold = std::max(.65, ffa_hold);""")
replace("            if (bridge_ending && !map().islands.empty()) {", """            if (!solo && d < 12.0) value += crossed_fire(p, 6);
            if (bridge_ending && !map().islands.empty()) {""")
replace("                if (value < site_cost) { site_cost = value; site = p; }", """                if (!solo) value += crossed_fire(p, 10) * .73;
                if (value < site_cost) { site_cost = value; site = p; }""")
replace("                const double reward = solo ? (1.60 + .6 * cfg.aggression)", 
        "                const double reward = solo ? (1.60 + .6 * cfg.aggression)") if False else None
replace("double reward = solo ? (1.60 + .6 * cfg.aggression) : 1.05 * cfg.aggression;",
        "double reward = solo ? (1.60 + .6 * cfg.aggression) : (1.09 - .21 * ffa_hold) * cfg.aggression;")
replace("        if (can_catch && !selected.rune && surf.margin(at, 12) > 1.4 && len(at - catch_pos) < 2.9) {",
        """        if (can_catch && !selected.rune && surf.margin(at, 12) > 1.4 && len(at - catch_pos) < 2.9 &&
            (solo || crossed_fire(catch_pos, 6) < crossed_fire(at, 6) + 1.3)) {""")
replace("        if (ready(SHIELD) && (me().slow_end", "        if (ready(SHIELD) && (me().slow_end")
replace("        Vec guide = waypoint(me().pos, goal.pos, surf.margin(me().pos) < 0.);",
        """        Vec guide = waypoint(me().pos, goal.pos, surf.margin(me().pos) < 0.);
        if (goal.aggressive && focus >= 0 && len(guide - goal.pos) < .2 && surf.margin(me().pos) > 1.0 &&
            !(can_brawl && ready(SHOCKWAVE))) {
            const Vec opponent = enemies[focus].at(3).pos, path = guide - me().pos;
            const Vec offset = opponent - me().pos, dir = unit(path);
            const double along = dot(offset, dir);
            if (along > .45 && along < len(path) - 1.1 && std::abs(cross(offset, dir)) < 2.25) {
                const Vec side = perp(dir) * (cross(offset, dir) > 0 ? 1. : -1.);
                const Vec option = opponent + side * 2.8 - dir * 1.1;
                if (surf.margin(option, 16) > .65 && map().open(option) && clear_path(map(), me().pos, option, BODY_R))
                    guide = option;
            }
        }""")
replace("            if (skill == RUSH && t == SKILLS[RUSH].windup",
        "            if (skill == RUSH && t == SKILLS[RUSH].windup")
path.write_text(s, encoding="utf-8")

