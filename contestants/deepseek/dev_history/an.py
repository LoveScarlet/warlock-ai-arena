import json, sys
from pathlib import Path

p = Path(sys.argv[1]); seat = int(sys.argv[2]) if len(sys.argv) > 2 else 0
fr = []
ev = []
for ln in p.read_text(encoding="utf-8").splitlines()[1:]:
    r = json.loads(ln)
    (fr if r["type"] == "FRAME" else ev).append(r)
for r in ev:
    if r["type"] in ("HIT", "KILL_LAVA", "PICKUP", "RUNE_SPAWN", "TELEPORT", "REFLECT", "INTERRUPT"):
        q = r.get("pos", [0, 0])
        print(f"t={r['tick']:4d} {r['type']:9s} actor={r.get('actor')} skill={r.get('skill')} val={round(r.get('value',0),1):6} pos=({q[0]:6.1f},{q[1]:6.1f})")
print("--- lava exposure (every 6 ticks) ---")
for f in fr:
    me = f["players"][seat]
    if me["lava"] and f["tick"] % 6 == 0:
        print(f"t={f['tick']:4d} r={f['radius']:5.2f} pos=({me['pos'][0]:6.2f},{me['pos'][1]:6.2f}) kb=({me['knockback'][0]:6.2f},{me['knockback'][1]:6.2f}) hp={me['hp']:5.1f}")
