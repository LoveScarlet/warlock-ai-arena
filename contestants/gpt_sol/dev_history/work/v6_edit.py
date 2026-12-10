from pathlib import Path

path = Path("work/bot.cpp")
s = path.read_text(encoding="utf-8-sig")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:120])
    s = s.replace(old, new)

replace("    bool can_catch = false;", "    bool can_catch = false, can_brawl = false;")
replace("        old_ring = gi.initial_ring;", "        old_ring = gi.initial_ring;\n        can_brawl = learned(SHOCKWAVE);")
replace("        if (!solo) preferred += 1.85;", """        if (!solo) preferred += 1.85;
        if (can_brawl) {
            if (ready(SHOCKWAVE)) preferred -= solo ? .26 : .55;
            else preferred += .82 * clip((me().cd_end[SHOCKWAVE] - now() - 12.) / 40.);
        }""")
replace("""                const double reward = solo ? (1.60 + .6 * cfg.aggression) : 1.05 * cfg.aggression;
                selected = {site, reward, false, true};""",
        """                double reward = solo ? (1.60 + .6 * cfg.aggression) : 1.05 * cfg.aggression;
                if (can_brawl && ready(SHOCKWAVE) && m > 1.45 &&
                    (solo || (near < 4.9 && risk_now < .60))) reward += solo ? .93 : .55;
                selected = {site, reward, false, true};""")
replace("                    if (i != focus) value += std::max(0., 6.6 - len(p - enemies[i].at(8).pos)) * 1.05;",
        """                    if (i != focus) value += std::max(0., 6.6 - len(p - enemies[i].at(8).pos)) * 1.05;
                    if (can_brawl && i == focus && ready(SHOCKWAVE) &&
                        clear_path(map(), at, p, BODY_R + .035) && path_cost(at, p, d, 0, false) <= d + .35) {
                        value -= std::max(0., 1.25 - d * .17);
                    }""")
replace("        if (m < -1.1 && !selected.rune) selected = {anchor, 4.5, false, false};",
        """        if (m < -1.1 && !selected.rune) selected = {anchor, 4.5, false, false};
        if (alive == 1 && focus >= 0 && surf.ring > 3.3 && me().hp < 41. &&
            enemies[focus].view->hp > me().hp + 34. && m > .9 && near > 8.0 &&
            !selected.rune && !selected.aggressive) selected.reward *= .73;""")

replace("    Attack aim_projectile(int skill, const Move& move, const Enemy& e) const {",
        """    template<class Add>
    void bank_fireball(Vec origin, Vec target, Add add) const {
        const double radius = SKILLS[FIREBALL].radius;
        std::array<std::pair<double, Vec>, 4> good{};
        for (auto& p : good) p.first = BIG;
        for (const auto& wall : map().walls) {
            const double r = wall.radius + radius;
            const Vec from = origin - wall.pos, to = target - wall.pos;
            const double ds = len(from), dt = len(to);
            if (ds <= r + .02 || dt <= r + .02 || ds + dt - 2. * r > 16.95) continue;
            const Vec home = from / ds;
            const double bisector = std::atan2(cross(home, to), dot(home, to));
            const double visible_home = std::acos(clip(r / ds, -1., 1.));
            const double visible_to = std::acos(clip(r / dt, -1., 1.));
            double left = std::max(-visible_home, bisector - visible_to);
            double right = std::min(visible_home, bisector + visible_to);
            if (right - left < .014) continue;
            for (int pass = 0; pass < 11; ++pass) {
                const double angle = (left + right) * .5;
                const Vec n = rotate(home, angle), hit = wall.pos + n * r;
                const double derivative = dot(unit(hit - origin) + unit(hit - target), perp(n));
                if (derivative > 0.) right = angle;
                else left = angle;
            }
            const Vec n = rotate(home, (left + right) * .5);
            const Vec position = wall.pos + n * r;
            const Vec direction = unit(position - origin);
            const double route = len(position - origin) + len(position - target);
            const Vec reflect = direction - n * (2 * dot(direction, n));
            if (route > 17.1 || dot(n, direction) > -.04 || dot(reflect, unit(target - position)) < .989) continue;
            const auto impact = first_wall(map(), origin, direction, radius, len(position - origin) + .02);
            if (std::abs(impact.t - len(position - origin)) > .065) continue;
            if (!clear_path(map(), position + n * .0002, target, radius)) continue;
            std::pair<double, Vec> candidate{route, direction};
            for (auto& item : good) if (candidate.first < item.first) std::swap(candidate, item);
        }
        for (const auto& p : good) if (p.first < BIG) add(p.second);
    }

    Attack aim_projectile(int skill, const Move& move, const Enemy& e) const {""")
replace("""            for (int i = -6; i <= 6; ++i) if (i) add(rotate(to, i * .128));""", """            for (int i = -6; i <= 6; ++i) if (i) add(rotate(to, i * .128));
            if (distance < 13.9 && map().walls.size() <= 48) {
                const int t = std::min(LOOK, 6 + int(distance / (23.0 * DT)));
                bank_fireball(origin, e.at(t).pos, add);
                bank_fireball(origin, e.at(t + 2, 7).pos, add);
            }""")
replace("            if (skill == BOOMERANG && distance < 6.0) value.score += value.chance * 2.5;",
        """            if (skill == BOOMERANG && distance < 7.0) {
                const double return_lane = std::abs(cross(move.mid - origin, g));
                value.score += value.chance * (1.75 + 3.2 * clip((1.9 - return_lane) / 1.6));
            }""")
replace("""            score -= (1. - chance) * (std::max(0., -m_end) * 6. + 3.4);""",
        """            score -= (1. - chance) * (std::max(0., -m_end) * 7.2 + 3.4);
            if (m_end < 1.05 && chance < .83) score -= 4.3 * (1. - chance);
            if (alive_count > 1 && me().hp < 65. && surf.ring < 9.) score -= 2.3;""")
replace("""                if (alive_count > 1 && e.view->hp < 35. && attack.chance > .28) attack.score += 1.2;""",
        """                if (alive_count > 1 && e.view->hp < 35. && attack.chance > .28) attack.score += 1.2;
                if (can_brawl && ready(SHOCKWAVE) && skill != RUSH && e.view->seat == focus &&
                    norm2(e.at(4).pos - move.early) < 4.05 * 4.05 && attack.chance < .68) attack.score -= 2.8;""")
replace("        const double m = surf.margin(at);\n        const int alive = alive_count;",
        "        const double m = surf.margin(at);\n        const int alive = alive_count;")
a = s.index("        anchor_tick = now();\n        consider_anchor")
b = s.index("        }\n        anchor = best_anchor;", a)
s = s[:a] + "\n".join("    " + line for line in s[a:b].splitlines()) + "\n" + s[b:]
path.write_text(s, encoding="utf-8")

