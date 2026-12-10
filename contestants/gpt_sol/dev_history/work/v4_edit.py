from pathlib import Path

path = Path("work/bot.cpp")
s = path.read_text(encoding="utf-8")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:120])
    s = s.replace(old, new)

replace("    int until = -1, blast_tick = -1;", """    int until = -1, blast_tick = -1, clash_tick = PLAN + 4;
    double clash_survival = 1.;""")
replace("    int owner, skill;\n};\n\nstruct Cue", "    int owner, skill;\n    double probability = 1.;\n};\n\nstruct Cue")
replace("    double weight, width, time, speed;", "    double weight, width, time, speed;\n    bool beam;")
replace("    Vec input, aim;\n    int skill = -1;", "    Vec input, aim, next;\n    bool follow = false;\n    int skill = -1;")
replace("    double tempo = 1, rune = 1, avoid = 1, sit = 1, aggression = 1;",
        "    double tempo = 1, rune = 1, avoid = 1, sit = 1, aggression = 1, follow = 1;")

replace("""        for (const auto& e : enemies) {
            if (!e.live || e.cast_since < 0 || now() - e.cast_since > 8) continue;""",
        """        resolve_shot_risks();
        for (const auto& e : enemies) {
            if (!e.live || e.cast_since < 0 || now() - e.cast_since > 8) continue;""")
replace("""                const double intercept = fired + (gap / speed) / DT +
                                         (skill == LIGHTNING ? 4. : 0.);""",
        """                const double intercept = skill == LIGHTNING ? fired + 6. : fired + gap / (speed * DT);""")
replace("""                cues.push_back({source, target, weight, BODY_R + b.radius + .27, intercept - now(), speed});""",
        """                cues.push_back({source, target, weight, BODY_R + b.radius + .27, intercept - now(),
                                speed, skill == LIGHTNING});""")
replace("    double exposure(Vec p,", """    void resolve_shot_risks() {
        for (auto& a : traces) {
            if (!a.hostile) continue;
            for (const auto& b : traces) {
                if (a.shot.id == b.shot.id || info.teams[a.shot.owner] == info.teams[b.shot.owner] ||
                    a.shot.skill == SWAP || b.shot.skill == SWAP || a.uncertain || b.uncertain) continue;
                const int until = std::min({a.until, b.until, a.clash_tick - 1, 11});
                for (int t = 0; t <= until; ++t) {
                    const Vec d1 = a.pos[t] - b.pos[t];
                    const Vec d2 = a.pos[t + 1] - b.pos[t + 1];
                    if (physics::contact(d1, d2 - d1, a.shot.radius + b.shot.radius, 1.) >= INF) continue;
                    a.clash_tick = t;
                    // An uncertain stale shot or a prior body impact can invalidate the clash.
                    const double remain = clip(1. - double(b.shot.power) / std::max(1, a.shot.power));
                    a.clash_survival = .33 + .67 * remain;
                    if (a.shot.skill == FROSTBOLT && b.shot.power >= a.shot.power &&
                        norm2(a.pos[t] - me().pos) < 21.) {
                        hazards.push_back({(a.pos[t] + a.pos[t + 1]) * .5, {}, 2.2, 0., a.shot.damage,
                            a.shot.knockback, t + .5, a.shot.owner, FROSTBOLT, .43});
                    }
                    break;
                }
            }
            if (a.shot.skill != FROSTBOLT || alive_count <= 1) continue;
            bool sampled = false;
            for (int t = 0; t <= std::min(a.until, 12) && !sampled; ++t) {
                for (const auto& e : enemies) {
                    if (!e.live || e.view->team == info.teams[a.shot.owner]) continue;
                    const Vec offset = a.pos[t] - e.at(t).pos;
                    const Vec next = a.pos[t + 1] - e.at(t + 1).pos;
                    const double time = physics::contact(offset, next - offset, a.shot.radius + BODY_R, 1.);
                    if (time >= INF) continue;
                    const Vec where = a.pos[t] + (a.pos[t + 1] - a.pos[t]) * time;
                    if (norm2(where - me().pos) < 35.5)
                        hazards.push_back({where, {}, 2.2, 0., a.shot.damage, a.shot.knockback,
                            t + time, a.shot.owner, FROSTBOLT, .38});
                    sampled = true;
                    break;
                }
            }
        }
    }

    double exposure(Vec p,""")
replace("Move forecast_move(Vec input, Vec guide, int skill = -1, Vec aim = {}) const {",
        "Move forecast_move(Vec input, Vec guide, int skill = -1, Vec aim = {}, const Vec* next = nullptr) const {")
replace("        result.input = input;\n        result.skill", """        result.input = input;
        if (next) { result.next = *next; result.follow = true; }
        result.skill""")
replace("""            if (t >= 6) {
                const Vec point""", """            if (next && t >= 5 && t < 12) command = *next;
            if (t >= 6 && (!next || t >= 12)) {
                const Vec point""")
replace("                command = input * (1.-blend) + next * blend;",
        """                command = (result.follow ? result.next : input) * (1.-blend) + next * blend;""")
replace("        const auto& self = me();\n        Body b{self.pos, self.knockback, {}};", """        const auto& self = me();
        Body b{self.pos, self.knockback, {}};
        Vec clear_origin;""")
replace("            if (skill == RUSH && t == SKILLS[RUSH].windup", """            if (skill == SHOCKWAVE && t == SKILLS[SHOCKWAVE].windup) clear_origin = b.pos;
            if (skill == RUSH && t == SKILLS[RUSH].windup""")
replace("                const double chance = clip((r + uncertainty + .12 - d) / (.20 + uncertainty));",
        """                double chance = clip((r + uncertainty + .12 - d) / (.20 + uncertainty));
                if (t >= trace.clash_tick) chance *= trace.clash_survival;
                if (skill == SHOCKWAVE && t >= SKILLS[SHOCKWAVE].windup) {
                    const Vec pt = trace.pos[SKILLS[SHOCKWAVE].windup];
                    if (norm2(pt - clear_origin) < std::pow(SKILLS[SHOCKWAVE].radius + a.radius, 2)) {
                        chance *= a.power <= 2 && a.skill != FROSTBOLT ? .08 : .52;
                    }
                }""")
replace("                              * clip((r + drift - d) / (.17 + drift)) / (1 + .073 * t);",
        "                              * h.probability * clip((r + drift - d) / (.17 + drift)) / (1 + .073 * t);")
replace("const double longitudinal = dot(delta - cue.target, aim) - (t - cue.time) * DT * cue.speed;",
        "const double longitudinal = cue.beam ? .60 * (t - cue.time) : dot(delta - cue.target, aim) - (t - cue.time) * DT * cue.speed;")
replace("""        const double stick = (len(input - previous_input) * (goal.rune ? .17 : .23));""",
        """        const double stick = len(input - previous_input) * (goal.rune ? .19 : .28) +
                             (result.follow ? .20 * len(input - result.next) + .13 : 0.);""")
a = s.index("        Move best;\n        const auto try_move")
b = s.index("        return best;\n    }", a)
s = s[:a] + """        Move best;
        std::array<Move, 5> leads;
        const auto try_move = [&](Vec v) {
            Move estimate = forecast_move(v, guide, skill, aim);
            if (estimate.cost < best.cost) best = estimate;
            for (auto& lead : leads) if (estimate.cost < lead.cost && norm2(estimate.input - lead.input) > .025)
                std::swap(estimate, lead);
        };
        try_move({});
        try_move(previous_input);
        const Vec direct = goal.rune && len(guide - me().pos) < 1.0 ? Vec{} : unit(guide - me().pos);
        try_move(direct);
        try_move(direct * .50);
        if (refine) {
            try_move(rotate(previous_input, .26));
            try_move(rotate(previous_input, -.26));
        }
        for (int i = 0; i < 24; i += refine ? 3 : 1) try_move(dirs[i]);
        const bool tactical = best.impact > 1.2 || best.phantom > .85 || best.terrain > 1.3 ||
                              !map().walls.empty() && norm2(guide - me().pos) > 1.4;
        if (cfg.follow > 0. && !refine && tactical) {
            const double original_cost = best.cost;
            const int count = best.impact > 10. || best.terrain > 10. ? 5 : 3;
            for (int j = 0; j < count; ++j) {
                const auto& lead = leads[j];
                if (lead.cost > original_cost + 8.0 || lead.cost >= BIG) continue;
                const Vec next_to_goal = unit(guide - lead.early);
                for (Vec next : {next_to_goal, rotate(lead.input, .95), rotate(lead.input, -.95),
                                 unit(recovery_point(lead.early, 8) - lead.early)}) {
                    if (norm2(lead.input - next) < .10) continue;
                    const Move estimate = forecast_move(lead.input, guide, skill, aim, &next);
                    if (estimate.cost < best.cost) best = estimate;
                }
            }
        }
""" + s[b:]
path.write_text(s, encoding="utf-8")

