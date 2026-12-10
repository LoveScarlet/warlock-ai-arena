"""Turn the experiment build (work/bot.cpp) into the clean submission source."""
import re
import sys

BUILD = sys.argv[1] if len(sys.argv) > 1 else "TELEPORT, LIGHTNING, FIRE_MINE"
FIRE_RANGE = sys.argv[2] if len(sys.argv) > 2 else "15.0"
SOFT = sys.argv[3] if len(sys.argv) > 3 else "0.56"
PATIENCE = sys.argv[4] if len(sys.argv) > 4 else "55"

s = open("work/bot.cpp", encoding="utf-8").read()

start = s.index("    Build choose_build(const GameInfo&) {")
end = s.index("    void init(const GameInfo& gi) {")
s = s[:start] + f"""    Build choose_build(const GameInfo&) {{
        // One fixed loadout for every map, mode and seat.
        return {{{BUILD}}};
    }}

""" + s[end:]

s = s.replace("""    double lead_factor(int skill) const {
        static const double narrow = std::getenv("LF_NARROW") ? std::atof(std::getenv("LF_NARROW")) : 1.0;
        static const double area = std::getenv("LF_AREA") ? std::atof(std::getenv("LF_AREA")) : 0.55;
        static const double beam = std::getenv("LF_BEAM") ? std::atof(std::getenv("LF_BEAM")) : 1.0;
        switch (skill) {
        case METEOR: case GRAVITY: case FIRE_MINE: return area;
        case LIGHTNING: return beam;
        default: return narrow;
        }
    }""", """    static double lead_factor(int skill) {
        switch (skill) {
        case METEOR: case GRAVITY: case FIRE_MINE: return 0.55;
        case LIGHTNING: return 1.0;
        default: return 0.5;   // half lead: covers "keeps going" and "stops", measured +18% damage
        }
    }""")

s = s.replace("""inline int patience_ticks() {
    static const int v = std::getenv("PATIENCE") ? std::atoi(std::getenv("PATIENCE")) : 55;
    return v;
}""", "")
s = s.replace("patience_ticks()", PATIENCE)

s = s.replace("""inline double envd(const char* k, double d) {
    const char* v = std::getenv(k);
    return v ? std::atof(v) : d;
}""", "")
s = s.replace('envd("SOFT", 0.56)', SOFT)
s = s.replace('envd("TW", 1.0)', "1.0")
s = s.replace('envd("FIRE_RANGE", 15.0)', FIRE_RANGE)
s = s.replace('envd("MINE_IN", 0.0)', "0.0")
s = s.replace('envd("AIM_BLOCK", 1.0) > 0.5', "false")
s = s.replace('static const bool block = false;', 'const bool block = false;')
s = s.replace("#include <cstdlib>\n", "")

assert "getenv" not in s, "env hooks left in submission"
open("submission/bot.cpp", "w", encoding="utf-8").write(s)
print("submission/bot.cpp written; build =", BUILD)
