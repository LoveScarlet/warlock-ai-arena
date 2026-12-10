"""Diagnose Warlock replay .txt files: hit rates, lava deaths, interrupts, skill stats."""
import json
import sys
from collections import Counter, defaultdict
from pathlib import Path

SKILLS = [
    "FIREBALL", "FROSTBOLT", "FIRE_MINE", "DRAIN", "SHOCKWAVE", "RUSH", "LIGHTNING",
    "MAGMA_ORB", "METEOR", "GRAVITY", "SWAP", "SHIELD", "TELEPORT", "FIRE_BARRAGE",
    "HOOK", "BOOMERANG", "WIND_STEP", "ARCANE_LANCE"
]

def sname(i):
    return SKILLS[i] if 0 <= i < len(SKILLS) else str(i)

def analyze(path):
    with Path(path).open(encoding="utf-8") as f:
        header = json.loads(next(f))
        casts = defaultdict(Counter)
        hits = defaultdict(Counter)
        dmg = defaultdict(lambda: defaultdict(float))
        reflects = Counter()
        interrupts = Counter()
        pickups = Counter()
        kills = []
        last_frame = None
        for line in f:
            r = json.loads(line)
            t = r["type"]
            if t == "FRAME":
                last_frame = r
            elif t == "CAST_START":
                casts[r["actor"]][sname(r["skill"])] += 1
            elif t == "HIT":
                hits[r["actor"]][sname(r["skill"])] += 1
                dmg[r["actor"]][sname(r["skill"])] += r["value"]
            elif t == "REFLECT" and r["detail"] == "bounced":
                reflects[r["actor"]] += 1
            elif t == "INTERRUPT":
                interrupts[r["target"]] += 1
            elif t == "PICKUP":
                pickups[r["actor"]] += 1
            elif t in ("KILL_LAVA", "KILL_SPELL"):
                kills.append((r["tick"], t, r["actor"], r["target"], sname(r["skill"])))
        print(f"Map={header['map']} Seed={header['seed']} Ticks={last_frame['tick'] if last_frame else 0}")
        for idx, b in enumerate(header.get("builds", [])):
            hp = last_frame["players"][idx]["hp"] if last_frame else -1
            bnames = [sname(x) for x in b]
            print(f"  Seat {idx} HP={hp:5.1f} Build={bnames} Refl={reflects[idx]} IntTaken={interrupts[idx]} Runes={pickups[idx]}")
            for sk, cnt in casts[idx].most_common():
                h = hits[idx][sk]
                d = dmg[idx][sk]
                print(f"     {sk:14s}: cast={cnt:2d} hit={h:2d} ({100*h/max(1,cnt):4.0f}%) dmg={d:5.1f}")
        print("  Kills:", kills)

if __name__ == "__main__":
    for p in sys.argv[1:]:
        analyze(p)
