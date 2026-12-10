"""Flatten the supplied public protocol and the locked strategy into one C++17 file."""
import argparse
from pathlib import Path


def drop(text, begin, end):
    a = text.index(begin)
    b = text.index(end, a)
    return text[:a] + text[b:]


def package(source, output, style, lite):
    api = Path("warlock.hpp").read_text(encoding="utf-8-sig")
    api = api[:api.index("class Arena {")]
    api = drop(api, "// The authority never consults", "namespace physics {")
    api = api.rstrip() + "\n} // namespace warlock\n#endif // WARLOCK_HPP\n"
    text = Path(source).read_text(encoding="utf-8-sig")
    text = text[text.index("namespace arena_bot {"):]
    text = text[:text.index("#ifndef WARLOCK_LAB")].rstrip() + "\n\nWARLOCK_MAIN(arena_bot::Bot)\n"
    text = text.replace("    Build build{FROSTBOLT, MAGMA_ORB, SHIELD};\n", "")
    if lite:
        text = text.replace("follow = 1,", "follow = 0,")
    skills = "SHOCKWAVE, BOOMERANG, RUSH" if style == "boom" else "MAGMA_ORB, GRAVITY, RUSH"
    text = text.replace("Build choose_build(const GameInfo&) { return cfg.build; }",
                        f"Build choose_build(const GameInfo&) {{ return {{{skills}}}; }}")
    text = text.replace("    std::array<int, SKILL_COUNT> attempt_tick{};\n", "")
    text = text.replace("        attempt_tick.fill(-1000);\n", "")
    text = text.replace("        if (skill >= 0) attempt_tick[skill] = now();\n", "")
    text = drop(text, "    Attack aim_barrage(", "    Attack aim_shockwave(")
    if style == "boom":
        text = drop(text, "    double gravity_value(", "    Attack aim_rush(")
        text = text.replace("                case LIGHTNING: attack = aim_lightning(move, e); break;\n", "")
        text = text.replace("                case GRAVITY: case FIRE_MINE: case METEOR: attack = aim_area(skill, move, e); break;\n", "")
    else:
        text = drop(text, "    Attack aim_shockwave(", "    double gravity_value(")
        text = drop(text, "            if (skill == SHOCKWAVE) {\n                nominate", "            for (const auto& e")
        text = text.replace("                case LIGHTNING: attack = aim_lightning(move, e); break;\n", "")
        text = text.replace("                case GRAVITY: case FIRE_MINE: case METEOR: attack = aim_area(skill, move, e); break;",
                            "                case GRAVITY: attack = aim_area(skill, move, e); break;")
    text = text.replace("                case FIRE_BARRAGE: attack = aim_barrage(move, e); break;\n", "")
    text = text.replace("if (candidate.skill == LIGHTNING) adjusted = aim_lightning(while_casting, e);\n                else if",
                        "if")
    text = drop(text, "        if (casting && ready(HOOK)", "        if (!casting || defensive_gain > 19.)")
    text = drop(text, "        if (me().cast == DRAIN && me().cast_end", "        predict_enemies();")
    text = drop(text, "        if (ready(DRAIN) && MAX_HP", "        const double health_factor")
    text = text.replace("            Move while_casting = candidate.skill == DRAIN ? forecast_move({}, guide, DRAIN, candidate.target)\n"
                        "                                                          : best_move(guide, candidate.skill, candidate.target, true);",
                        "            Move while_casting = best_move(guide, candidate.skill, candidate.target, true);")
    text = text.replace("const bool casting = can_cast() && me().cast != DRAIN;", "const bool casting = can_cast();")
    text = drop(text, "        if (ready(SHIELD) && (me().slow_end", "        if (casting && !locked(me().pos, 0)")
    text = text.replace("for (int skill : {TELEPORT, WIND_STEP, RUSH}) if (ready(skill))",
                        "for (int skill : {RUSH}) if (ready(skill))")
    text = text.replace("                        if (skill == WIND_STEP) cost += 1.6;\n", "")
    text = text.replace("                if (skill != RUSH) { test(goal.pos); test(guide); test(anchor); }\n", "")
    text = text.replace(" || skill == TELEPORT || skill == WIND_STEP || skill == SHIELD || skill == DRAIN", "")
    text = text.replace("        int grapple_tick = -1;\n        Vec grapple_where;\n", "")
    text = drop(text, "            if (skill == HOOK && t == SKILLS[HOOK].windup", "            if (skill == RUSH && t == SKILLS[RUSH].windup")
    text = text.replace("    int last_teleport = -100;\n", "")
    text = text.replace("    Vec drive, previous_drive, turn, sample_pos, average_drive;", "    Vec drive, previous_drive, turn, average_drive;")
    text = text.replace("                e.sample_pos = p.pos;\n", "")
    banner = """// Warlock AI Arena submission.
// The first section is the organizer's public protocol and collision helper code.
// The contestant policy starts in namespace arena_bot.

"""
    Path(output).write_text(banner + api + "\n" + text, encoding="utf-8")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("source")
    p.add_argument("output")
    p.add_argument("--style", choices=("boom", "magma"), default="boom")
    p.add_argument("--full-movement", action="store_true")
    a = p.parse_args()
    package(a.source, a.output, a.style, not a.full_movement)


if __name__ == "__main__":
    main()

