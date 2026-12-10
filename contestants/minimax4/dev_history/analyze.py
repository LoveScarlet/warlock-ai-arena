"""Analyze a replay: per-skill cast/hit/damage for each seat + lava exposure."""
import json
import math
import sys
from collections import defaultdict

NAMES = ["fireball", "frostbolt", "fire_mine", "drain", "shockwave", "rush", "lightning",
         "magma_orb", "meteor", "gravity", "swap", "shield", "teleport", "fire_barrage",
         "hook", "boomerang", "wind_step", "arcane_lance"]


def analyze(path, me=0):
    recs = [json.loads(l) for l in open(path, encoding="utf-8")][1:]
    casts = defaultdict(lambda: defaultdict(int))
    hits = defaultdict(lambda: defaultdict(int))
    dmg = defaultdict(lambda: defaultdict(float))
    lava = defaultdict(int)
    hp_at = {}
    for r in recs:
        t = r["type"]
        if t == "CAST_START":
            casts[r["actor"]][r["skill"]] += 1
        elif t == "HIT":
            hits[r["actor"]][r["skill"]] += 1
            dmg[r["actor"]][r["skill"]] += r["value"]
        elif t == "FRAME":
            for p in r["players"]:
                if p["lava"]:
                    lava[p["seat"]] += 1
                hp_at[p["seat"]] = p["hp"]
    out = {}
    for seat in sorted(casts):
        rows = []
        for s in sorted(set(list(casts[seat]) + list(hits[seat]))):
            n = NAMES[s] if 0 <= s < len(NAMES) else f"s{s}"
            rows.append(f"{n}:{casts[seat][s]}c/{hits[seat][s]}h/{dmg[seat][s]:.0f}d")
        out[seat] = (rows, lava[seat], hp_at.get(seat, 0))
    return out


if __name__ == "__main__":
    for path in sys.argv[1:]:
        res = analyze(path)
        print(path)
        for seat, (rows, lv, hp) in res.items():
            print(f"  seat{seat} hp={hp:.0f} lavaTicks={lv} | " + " ".join(rows))
