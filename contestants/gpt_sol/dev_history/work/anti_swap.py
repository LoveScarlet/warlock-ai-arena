from pathlib import Path
p = Path("work/staged.cpp")
s = p.read_text(encoding="utf-8")

def force(old, new):
    global s
    if s.count(old) != 1:
        raise ValueError(old[:100])
    s = s.replace(old, new)

force("            if (gap > 11.2 || gap < .43) continue;",
      """            const double swap_ground = std::min(surf.margin(e.at(0).pos), surf.margin(e.at(4).pos, 4));
            const bool exchange_threat = e.repertoire[SWAP] && swap_ground < -.55 && gap < 15.2 &&
                                         e.estimated_fire[SWAP] <= now() - 98;
            if ((gap > 11.2 && !exchange_threat) || gap < .43) continue;""")
force("skill != FROSTBOLT && skill != FIREBALL && skill != HOOK)) continue;",
      """skill != FROSTBOLT && skill != FIREBALL && skill != HOOK &&
                    !(skill == SWAP && exchange_threat))) continue;""")
force("                if (!observed && (gap > 8.2 || now() < 7 || e.last_attack > now() - 7)) continue;",
      """                if (!observed && !(skill == SWAP && exchange_threat) &&
                    (gap > 8.2 || now() < 7 || e.last_attack > now() - 7)) continue;""")
force("                const double risk = (skill == MAGMA_ORB || skill == HOOK ? 1.28 : skill == FROSTBOLT ? 1.1 : .78);",
      """                const double risk = skill == SWAP && exchange_threat ? 1.44 + .16 * clip(-swap_ground, 0., 7.)
                    : (skill == MAGMA_ORB || skill == HOOK ? 1.28 : skill == FROSTBOLT ? 1.1 : .78);""")
force("                const double anticipation = observed ? 1.0 : .24 * readiness;",
      "                const double anticipation = observed ? 1.0 : (skill == SWAP && exchange_threat ? .49 : .24) * readiness;")
force("                const Vec travel = limit(old.velocity, 11.);",
      "                const Vec travel = limit(old.velocity, 11.);")
force("                    const double weight = risk * anticipation * (lead == .96 ? 1. : .64) *\n"
      "                                          (1. + .57 * danger) * clip((13. - gap) / 6., .18, 1.0);",
      """                    const double distance_weight = skill == SWAP && exchange_threat
                        ? clip((18. - gap) / 7., .35, 1.) : clip((13. - gap) / 6., .18, 1.);
                    const double weight = risk * anticipation * (lead == .96 ? 1. : .64) *
                                          (1. + .57 * danger) * distance_weight;""")
force("        return danger * los * clip((16.5 - d) / 11., .08, 1.);",
      """        const double can_swap_from_lava = e.repertoire[SWAP] && e.estimated_fire[SWAP] < now() - 100
            ? .58 * clip(-surf.margin(source, t) / 3.) : .0;
        return (danger + can_swap_from_lava) * los * clip((16.5 - d) / 11., .08, 1.);""")
Path("work/swapaware.cpp").write_text(s, encoding="utf-8")

