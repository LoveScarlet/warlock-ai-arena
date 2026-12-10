import json, sys
from pathlib import Path

p = Path(sys.argv[1])
seat = int(sys.argv[2]) if len(sys.argv) > 2 else 0
step = int(sys.argv[3]) if len(sys.argv) > 3 else 10
lines = p.read_text(encoding="utf-8").splitlines()
hdr = json.loads(lines[0])
frames = []
for ln in lines[1:]:
    r = json.loads(ln)
    if r["type"] == "FRAME":
        frames.append(r)
    elif r["type"] in ("HIT", "KILL_LAVA", "KILL_SPELL", "INTERRUPT", "END", "BLAST", "CLASH", "CAST_FIRE"):
        pass
print("map", hdr["map"], "seats", hdr["seats"], "builds", hdr["builds"])
prev = None
for f in frames:
    if f["tick"] % step: continue
    me = f["players"][seat]
    o = f["players"][1 - seat]
    print(f"t={f['tick']:4d} r={f['radius']:5.2f} me=({me['pos'][0]:6.2f},{me['pos'][1]:6.2f}) v=({me['velocity'][0]:5.2f},{me['velocity'][1]:5.2f}) "
          f"kb=({me['knockback'][0]:5.2f},{me['knockback'][1]:5.2f}) hp={me['hp']:5.1f} lava={int(me['lava'])} "
          f"opp=({o['pos'][0]:6.2f},{o['pos'][1]:6.2f}) ohp={o['hp']:5.1f}")
