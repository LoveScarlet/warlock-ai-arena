"""Summarize a replay: periodic positions + key events.  usage: rp.py replay.txt out.txt [step]"""
import json
import sys

NAMES = ["fireball", "frostbolt", "fire_mine", "drain", "shockwave", "rush", "lightning", "magma_orb",
         "meteor", "gravity", "swap", "shield", "teleport", "fire_barrage", "hook", "boomerang",
         "wind_step", "arcane_lance"]


def main():
    path, out = sys.argv[1], sys.argv[2]
    step = int(sys.argv[3]) if len(sys.argv) > 3 else 20
    lines = []
    with open(path, encoding="utf-8") as f:
        header = json.loads(next(f))
        lines.append(f"{header['map']} seats={header['seats']} builds={header['builds']}")
        for line in f:
            r = json.loads(line)
            t = r["type"]
            if t == "FRAME":
                if r["tick"] % step == 0:
                    ps = " | ".join(
                        f"s{p['seat']} ({p['pos'][0]:6.1f},{p['pos'][1]:6.1f}) hp{p['hp']:5.1f}"
                        f"{' LAVA' if p.get('lava') else ''}{' kb%.0f' % (p['knockback'][0] ** 2 + p['knockback'][1] ** 2) ** 0.5 if (p['knockback'][0] ** 2 + p['knockback'][1] ** 2) > 4 else ''}"
                        for p in r["players"])
                    lines.append(f"t{r['tick']:4d} R{r['radius']:5.1f} {ps}")
            elif t in ("CAST_START", "CAST_FIRE"):
                if t == "CAST_START" and r["skill"] >= 0:
                    lines.append(f"   t{r['tick']} s{r['actor']} cast {NAMES[r['skill']]}")
            elif t in ("HIT", "KILL_SPELL", "KILL_LAVA", "END", "INTERRUPT", "REFLECT", "SWAP", "PICKUP", "TELEPORT"):
                sk = NAMES[r["skill"]] if 0 <= r.get("skill", -1) < len(NAMES) else "-"
                lines.append(f"   t{r['tick']} {t} actor={r['actor']} target={r['target']} {sk} val={r['value']:.1f} {r.get('detail', '')}")
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


main()
