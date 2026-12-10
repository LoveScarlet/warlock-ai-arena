import json
import sys

fn = sys.argv[1]
t0 = int(sys.argv[2]) if len(sys.argv) > 2 else 0
t1 = int(sys.argv[3]) if len(sys.argv) > 3 else 9999

with open(fn, encoding="utf-8") as f:
    hdr = json.loads(next(f))
    for l in f:
        r = json.loads(l)
        if r["type"] == "FRAME":
            if t0 <= r["tick"] <= t1:
                p0, p1 = r["players"][0], r["players"][1]
                print(f"t={r['tick']:4d} r={r['radius']:5.2f} | "
                      f"p0=({p0['pos'][0]:6.2f},{p0['pos'][1]:6.2f}) hp={p0['hp']:5.1f} "
                      f"kb=({p0['knockback'][0]:5.1f},{p0['knockback'][1]:5.1f}) "
                      f"cast={p0['cast']:2d} slow={p0['slow_end']:4d} | "
                      f"p1=({p1['pos'][0]:6.2f},{p1['pos'][1]:6.2f}) hp={p1['hp']:5.1f}")
        elif t0 <= r["tick"] <= t1:
            print("  EVT", r["tick"], r["type"], "actor=", r["actor"], "skill=", r["skill"], "val=", r["value"], r["detail"])
