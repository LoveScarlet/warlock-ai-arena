"""Detailed tick-by-tick diagnostic of a replay file to see why shots miss and why we die."""
import json
import math
import sys
from pathlib import Path

SKILLS = [
    "FIREBALL", "FROSTBOLT", "FIRE_MINE", "DRAIN", "SHOCKWAVE", "RUSH", "LIGHTNING",
    "MAGMA_ORB", "METEOR", "GRAVITY", "SWAP", "SHIELD", "TELEPORT", "FIRE_BARRAGE",
    "HOOK", "BOOMERANG", "WIND_STEP", "ARCANE_LANCE"
]

def inspect(path, seat=0):
    frames = {}
    events = []
    with Path(path).open(encoding="utf-8") as f:
        hdr = json.loads(next(f))
        for line in f:
            r = json.loads(line)
            if r["type"] == "FRAME":
                frames[r["tick"]] = r
            else:
                events.append(r)

    print(f"=== {path} | map={hdr['map']} seed={hdr['seed']} ===")
    for i, b in enumerate(hdr.get("builds", [])):
        print(f"  seat {i}: {[SKILLS[x] for x in b]}")

    # Find death tick of `seat`
    death_t = max(frames.keys())
    for e in events:
        if e["type"] in ("KILL_LAVA", "KILL_SPELL") and e["target"] == seat:
            death_t = e["tick"]
            print(f"  DEATH of seat {seat}: t={e['tick']} type={e['type']} killer={e['actor']} skill={e['skill']}")

    print(f"\n--- Key events in last 140 ticks before t={death_t} ---")
    for e in events:
        if death_t - 140 <= e["tick"] <= death_t and e["type"] in ("HIT", "BLAST", "TELEPORT", "REFLECT", "INTERRUPT", "PICKUP", "KILL_LAVA", "KILL_SPELL"):
            sk = SKILLS[e["skill"]] if 0 <= e["skill"] < len(SKILLS) else str(e["skill"])
            print(f"  t={e['tick']:4d} {e['type']:10s} act={e['actor']} tgt={e['target']} sk={sk:12s} val={e['value']:5.1f} {e.get('detail','')}")

    print(f"\n--- Trajectory of seat {seat} around death (every 6 ticks) ---")
    for t in range(max(0, death_t - 120), death_t + 1, 6):
        fr = frames.get(t)
        if not fr: continue
        p = fr["players"][seat]
        r = fr["radius"]
        d0 = math.hypot(p["pos"][0], p["pos"][1])
        kb = math.hypot(p["knockback"][0], p["knockback"][1])
        print(f"  t={t:4d} ring={r:5.2f} | dist={d0:5.2f} (margin={r-d0:+5.2f}) hp={p['hp']:5.1f} kb={kb:4.1f} slow={p['slow_end']-t} cast={p['cast']}")

if __name__ == "__main__":
    inspect(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 0)
