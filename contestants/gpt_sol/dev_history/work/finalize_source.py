"""Delete unreachable build branches and document inference boundaries."""
from pathlib import Path
import argparse

p = argparse.ArgumentParser()
p.add_argument("source")
a = p.parse_args()
path = Path(a.source)
s = path.read_text(encoding="utf-8")

s = s.replace("map->bridge_width > 0) {", "map->bridge_width > 0) {")
s = s.replace("map().bridge_width > .1) {", "map().bridge_width > .1 && map().bridge_length > .1) {")
s = s.replace("Vec input, aim, next;\n    bool follow = false;", "Vec input, aim;")
s = s.replace("aggression = 1, follow = 0, brace", "aggression = 1, brace")
s = s.replace(", const Vec* next = nullptr", "")
s = s.replace("        if (next) { result.next = *next; result.follow = true; }\n", "")
s = s.replace("            if (next && t >= 5 && t < 12) command = *next;\n", "")
s = s.replace("            if (t >= 6 && (!next || t >= 12)) {", "            if (t >= 6) {")
s = s.replace("(result.follow ? result.next : input) * (1.-blend)", "input * (1.-blend)")
s = s.replace("len(input - previous_input) * (goal.rune ? .19 : .28) +\n"
              "                             (result.follow ? .20 * len(input - result.next) + .13 : 0.);",
              "len(input - previous_input) * (goal.rune ? .19 : .28);")
s = s.replace("        std::array<Move, 5> leads;\n", "")
s = s.replace("            for (auto& lead : leads) if (estimate.cost < lead.cost && (lead.cost >= BIG || norm2(estimate.input - lead.input) > .025))\n"
              "                std::swap(estimate, lead);\n", "")
begin = s.index("        const bool tactical = best.impact")
end = s.index("        return best;", begin)
s = s[:begin] + s[end:]
s = s.replace("        const int blink = skill == TELEPORT || skill == WIND_STEP ? skill : -1;\n", "")
s = s.replace("        const bool new_shield = skill == SHIELD;\n", "")
s = s.replace("const int shield_for = new_shield ? 10 : std::max(0, self.shield_end - now());",
              "const int shield_for = std::max(0, self.shield_end - now());")
s = s.replace("skill >= 0 && !new_shield && skill != FIRE_BARRAGE", "skill >= 0")
s = s.replace("        int mobility_done = 0;\n", "")
begin = s.index("            if (blink >= 0 && t == SKILLS[blink].windup")
end = s.index("            if (skill == SHOCKWAVE", begin)
s = s[:begin] + s[end:]
s = s.replace("                if (mobility_done) command = input * .30 + next * .70;\n", "")
s = s.replace("                if (blink >= 0 && t == mobility_done - 1) continue;\n", "")
s = s.replace("        double blink_fail = blink >= 0 && !mobility_done ? 100. : 0.;",
              "        double stopped_rush = 0.;")
s = s.replace("blink_fail", "stopped_rush")
s = s.replace("            for (int skill : {RUSH}) if (ready(skill)) {\n                const auto& s = SKILLS[skill];",
              "            if (ready(RUSH)) {\n                constexpr int skill = RUSH;\n                const auto& s = SKILLS[skill];")
s = s.replace("                        if (skill == RUSH) cost -= 1.6;\n", "                        cost -= 1.6;\n")
s = s.replace("    void predict_enemies() {",
              "    // Opponents are stamped four ticks in the past. Keep several plausible controls\n"
              "    // and reweight them when their previously predicted positions become observable.\n"
              "    void predict_enemies() {")
s = s.replace("    void read_hazards() {",
              "    // Advance stale projectile samples through the public collision geometry.\n"
              "    // Warnings and our own projectiles already have their actual sample times.\n"
              "    void read_hazards() {")
s = s.replace("    void read_cast_cues() {",
              "    // Cast type and aim are hidden. These lanes are soft costs inferred from\n"
              "    // the public build, the cast animation and what the caster could have seen.\n"
              "    void read_cast_cues() {")
s = s.replace("    Vec waypoint(Vec from, Vec to, bool urgent) const {",
              "    // Visibility edges route around pillars. Reprice their ground at arrival time.\n"
              "    Vec waypoint(Vec from, Vec to, bool urgent) const {")
s = s.replace("    Move forecast_move(Vec input,", "    // Score both immediate impacts and where an evasive move leaves us after recoil.\n"
              "    Move forecast_move(Vec input,")
s = s.replace("    Build choose_build(const GameInfo&)", "    // One ten-gold build for both formats and every seat.\n"
              "    Build choose_build(const GameInfo&)")
s = s.replace("    Config cfg;", "    const Config cfg{};")
path.write_text(s, encoding="utf-8")

