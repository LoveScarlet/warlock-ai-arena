from pathlib import Path

s = Path("work/v5.cpp").read_text(encoding="utf-8-sig")
v = Path("work/v7.cpp").read_text(encoding="utf-8")

def section(src, start, end):
    a = src.index(start)
    b = src.index(end, a)
    return src[a:b]

for first, last in [
    ("struct Cue {", "struct Goal"),
    ("        resolve_shot_risks();", "    void resolve_shot_risks()"),
    ("        double phantom = 0.;", "        result.impact = impact;"),
]:
    s = s.replace(section(s, first, last), section(v, first, last))

s = s.replace("const double anticipation = observed ? 1.0 : .24 * readiness;",
              "const double anticipation = observed ? 1.0 : .15 * readiness;")
s = s.replace("cue.weight * 10.2 * precise", "cue.weight * (rush_active[t] ? 5.6 : 8.65) * precise")
s = s.replace("move.terrain > 7.5 || move.impact > 12. || (goal.rune",
              "move.terrain > 7.5 || move.impact > 12. || (move.phantom > 6.9 && move.terrain > 3.2) || (goal.rune")
s = s.replace("        if (m < -1.1 && !selected.rune) selected = {anchor, 4.5, false, false};",
"""        if (m < -1.1 && !selected.rune) selected = {anchor, 4.5, false, false};
        if (m < -.7 && norm2(me().knockback) < 4.0 && !selected.rune) {
            const Vec nearest = recovery_point(at, 3);
            if (map().open(nearest) && clear_path(map(), at, nearest, BODY_R) && len(nearest - at) + 1.15 < len(anchor - at) &&
                surf.margin(nearest, int(len(nearest - at) * 5)) > -.25) selected = {nearest, 4.7, false, false};
        }""")
Path("work/v9.cpp").write_text(s, encoding="utf-8")

