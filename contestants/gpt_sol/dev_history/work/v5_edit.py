from pathlib import Path

path = Path("work/bot.cpp")
s = path.read_text(encoding="utf-8")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:120])
    s = s.replace(old, new)

replace("double cost = BIG, impact = 0, urgent = 0, terrain = 0, phantom = 0;",
        "double cost = BIG, impact = 0, urgent = 0, terrain = 0, phantom = 0, interrupt = 0;")
replace("    Vec previous_input, anchor, last_guide;", "    Vec previous_input, anchor, last_guide, catch_pos;\n    bool can_catch = false;")
replace("    int focus = -1, old_focus = -1, alive_count = 0;", "    int focus = -1, old_focus = -1, alive_count = 0, anchor_tick = -100;")
replace("double tempo = 1, rune = 1, avoid = 1, sit = 1, aggression = 1, follow = 1;",
        "double tempo = 1, rune = 1, avoid = 1, sit = 1, aggression = 1, follow = 1, brace = 1, turn = 1;")

replace("        for (const auto& a : obs->projectiles) {", """        can_catch = false;
        double catch_cost = BIG;
        for (const auto& a : obs->projectiles) {""")
replace("""            if (a.skill == BOOMERANG && len(a.velocity) < 18.0) continue;""",
        """            if (a.skill == BOOMERANG && len(a.velocity) < 16.0) {
                if (a.owner != info.seat || norm2(a.velocity) < 1. ||
                    me().cd_end[BOOMERANG] <= now() + 15 || len(a.pos - me().pos) > 8.6) continue;
                const Vec direction = unit(a.velocity);
                const double ahead = dot(me().pos - a.pos, direction);
                const double distance = std::min({8.25, a.remaining - .1, std::max(0., ahead + .50)});
                const Vec target = a.pos + direction * distance;
                const double self_distance = len(target - me().pos);
                const double value = self_distance * .8 + .12 * distance;
                const double inside = surf.margin(target, int(distance / (DT * 10.5)) + 3);
                if (self_distance > 2.65 || inside < .6 ||
                    self_distance * 1.8 > distance + 1. || !map().open(target) ||
                    !clear_path(map(), me().pos, target, BODY_R) || value > catch_cost) continue;
                can_catch = true;
                catch_cost = value;
                catch_pos = target;
                continue;
            }
            if (a.skill == BOOMERANG && len(a.velocity) < 18.0) continue;""")

replace("        consider_anchor(at);\n        consider_anchor(anchor);", """        if (now() - anchor_tick < 3 && surf.margin(anchor, 32) > .8 && m > .55) {
            best_anchor = anchor;
            best_anchor_cost = 0.;
        } else {
        anchor_tick = now();
        consider_anchor(at);
        consider_anchor(anchor);""")
replace("        anchor = best_anchor;\n        Goal selected", """        }
        anchor = best_anchor;
        Goal selected""")
replace("        if (bridge_ending && surf.margin(at, 32) < .15 && !selected.rune)",
        """        if (can_catch && !selected.rune && surf.margin(at, 12) > 1.4 && len(at - catch_pos) < 2.9) {
            selected = {catch_pos, 2.65, false, false};
        }
        if (bridge_ending && surf.margin(at, 32) < .15 && !selected.rune)""")

replace("        std::array<Vec, PLAN + 1> points{}, kicks{};", """        std::array<Vec, PLAN + 1> points{}, kicks{};
        std::array<bool, PLAN> rush_active{};
        int grapple_tick = -1;
        Vec grapple_where;""")
replace("            if (skill == SHOCKWAVE && t == SKILLS[SHOCKWAVE].windup) clear_origin = b.pos;",
        """            if (skill == SHOCKWAVE && t == SKILLS[SHOCKWAVE].windup) clear_origin = b.pos;
            if (skill == HOOK && t == SKILLS[HOOK].windup && map().walls.size() > 0 && !locked(b.pos, t)) {
                const auto& hook = SKILLS[HOOK];
                const Vec heading = unit(aim - self.pos);
                const auto wall = first_wall(map(), b.pos, heading, hook.radius, hook.range);
                if (wall.t < hook.range) {
                    const Vec where = b.pos + heading * wall.t;
                    for (const auto& pillar : map().walls) {
                        if (norm2(where - pillar.pos) <= std::pow(pillar.radius + hook.radius + .04, 2)) {
                            grapple_tick = t + int(wall.t / hook.speed / DT);
                            grapple_where = where;
                            break;
                        }
                    }
                }
            }
            if (t == grapple_tick && !locked(b.pos, t)) b.knock += unit(grapple_where - b.pos) * 18.0;""")
a = s.index("            const Vec run = rushing ? rush_dir")
b = s.index("            b.knock = b.knock * f;", a)
s = s[:a] + """            const Vec walk = command * (RUN_V * speed_fraction(b.knock, t < cast_until, slow));
            rush_active[t] = rushing;
            if (rushing) {
                const Vec run = rush_dir * SKILLS[RUSH].speed;
                const Vec velocity = run + b.knock + b.pull;
                const auto wall = first_wall(map(), b.pos, velocity, BODY_R, DT);
                double time = std::min(DT, wall.t);
                Vec enemy_normal;
                bool body = false;
                for (const auto& enemy : enemies) if (enemy.live) {
                    const Vec ev = (enemy.at(t + 1).pos - enemy.at(t).pos) / DT;
                    const double r = (enemy.view->shield_end > now() + t ? BODY_R + SKILLS[SHIELD].radius
                                                                      : 2 * BODY_R) + SKILLS[RUSH].radius;
                    const double hit = physics::contact(b.pos - enemy.at(t).pos, velocity - ev, r, time);
                    if (hit < time) { time = hit; body = true; enemy_normal = unit(b.pos - enemy.at(t).pos); }
                }
                if (time < DT) {
                    advance_body(map(), b, run, time);
                    rush_for = t;
                    if (body && norm2(enemy_normal) > EPS) {
                        for (const auto& e : enemies) if (e.live && e.view->shield_end > now() + t &&
                                norm2(e.at(t).pos - b.pos) < 2.1) {
                            b.knock += enemy_normal * 6.;
                            break;
                        }
                    } else if (!body) {
                        b.knock = physics::along_wall(b.knock, wall.normal);
                        b.pull = physics::along_wall(b.pull, wall.normal);
                    }
                    advance_body(map(), b, walk, DT - time);
                } else advance_body(map(), b, run);
            } else advance_body(map(), b, walk);
""" + s[b:]
replace("double impact = 0, urgent = 0;", "double impact = 0, urgent = 0, interrupt = 0;")
replace("t < rush_for ? 0. : a.knockback", "rush_active[t] ? 0. : a.knockback")
replace("""                if (t < 4 && !shielded && chance > .45) soon = std::max(soon, cost * chance);""",
        """                if (t < 4 && !shielded && chance > .45) soon = std::max(soon, cost * chance);
                if (t < cast_until && !shielded && a.knockback > 0.)
                    interrupt = std::max(interrupt, chance * clip(cost / 22.));""")
replace("        result.phantom = phantom;", "        result.phantom = phantom;\n        result.interrupt = interrupt;")
replace("            spacing += (posture + (self.slow_end > now() ? .65 : 0.)) * risk * cfg.sit;",
        """            spacing += (posture + (self.slow_end > now() ? .65 : 0.)) * risk * cfg.sit * cfg.brace;""")
replace("        for (int i = 0; i < 24; i += refine ? 3 : 1) try_move(dirs[i]);", """        const int stride = refine ? 3 : map().walls.size() > 32 && alive_count > 2 ? 2 : 1;
        for (int i = 0; i < 24; i += stride) try_move(dirs[i]);
        if (stride == 2) {
            const Vec best_direction = best.input;
            try_move(rotate(best_direction, PI / 12.));
            try_move(rotate(best_direction, -PI / 12.));
        }""")
replace("        if (cfg.follow > 0. && !refine && tactical) {", 
        "        if (cfg.follow > 0. && !refine && tactical && (map().walls.size() <= 32 || best.impact > 4.0)) {")
replace("            weave_until = now() + 5 + int((roll >> 12) % 11);",
        "            weave_until = now() + std::max(4, int(cfg.turn * (5 + (roll >> 12) % 11)));")
replace("                            const double value = move.cost", "                            const double value = move.cost") if False else None
replace("""        if (!casting || defensive_gain > 19.) {""", """        if (casting && ready(HOOK) && move.terrain > 13. && !locked(me().pos, 0)) {
            double saved = defensive_gain;
            for (const auto& pillar : map().walls) {
                const double d = len(pillar.pos - me().pos);
                if (d < 1.2 || d > 11. || surf.margin(pillar.pos, 10) < .1) continue;
                if (dot(unit(pillar.pos - me().pos), unit(anchor - me().pos)) < .30) continue;
                const auto estimate = forecast_move(move.input, guide, HOOK, pillar.pos);
                const double value = move.cost - estimate.cost - 9. - estimate.interrupt * 15.;
                if (value > saved) { defense = estimate; saved = value; }
            }
            if (saved > defensive_gain) defensive_gain = saved;
        }

        if (!casting || defensive_gain > 19.) {""")
replace("            const double net = action.score - health_factor * risk;",
        "            const double net = action.score * (1. - .55 * while_casting.interrupt) - health_factor * risk;")
replace("struct ContestBot : arena_bot::Bot {\n    warlock::Build choose_build", """struct ContestBot : arena_bot::Bot {
    ContestBot() {
#ifdef TRIAL_CONFIG
        cfg = {cfg.build, TRIAL_CONFIG};
#endif
    }
    warlock::Build choose_build""")
path.write_text(s, encoding="utf-8")

