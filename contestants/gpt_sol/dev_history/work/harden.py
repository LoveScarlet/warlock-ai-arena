from pathlib import Path
p = Path("work/bot.cpp")
s = p.read_text(encoding="utf-8")
s = s.replace("!map().walls.empty() && norm2(guide - me().pos) > 1.4;", "(!map().walls.empty() && norm2(guide - me().pos) > 1.4);")
s = s.replace("norm2(estimate.input - lead.input) > .025)", "(lead.cost >= BIG || norm2(estimate.input - lead.input) > .025))")
a = s.index("                    if (a.shot.skill == FROSTBOLT && b.shot.power")
b = s.index("                    break;", a)
s = s[:a] + s[b:]
s = s.replace("chance *= a.power <= 2 && a.skill != FROSTBOLT ? .08 : .52;", "chance *= a.power <= 2 ? .08 : .52;")
p.write_text(s, encoding="utf-8")

