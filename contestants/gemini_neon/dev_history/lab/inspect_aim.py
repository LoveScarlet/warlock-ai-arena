import json
import math
import sys

path = sys.argv[1]
with open(path) as f:
    next(f)
    frames = {}
    evs = []
    for line in f:
        r = json.loads(line)
        if r["type"] == "FRAME":
            frames[r["tick"]] = r
        else:
            evs.append(r)

print("=== First 18 frames ===")
for t in range(0, 18):
    p0 = frames[t]["players"][0]
    p1 = frames[t]["players"][1]
    print(f"t={t:2d} p0=({p0['pos'][0]:6.2f},{p0['pos'][1]:6.2f}) v0=({p0['velocity'][0]:5.2f},{p0['velocity'][1]:5.2f}) | p1=({p1['pos'][0]:6.2f},{p1['pos'][1]:6.2f}) v1=({p1['velocity'][0]:5.2f},{p1['velocity'][1]:5.2f})")

print("\n=== Fireball casts & trajectories ===")
for e in evs:
    if e["type"] == "CAST_START" and e["actor"] == 0 and e["skill"] == 0:
        t = e["tick"]
        p0 = frames[t]["players"][0]
        p1 = frames[t]["players"][1]
        p1_old = frames[max(0, t - 4)]["players"][1]
        dx = p1["pos"][0] - p0["pos"][0]
        dy = p1["pos"][1] - p0["pos"][1]
        d = math.hypot(dx, dy)
        aim = e["direction"]
        ang_err = math.degrees(math.acos(max(-1.0, min(1.0, (aim[0]*dx + aim[1]*dy) / max(1e-9, d)))))
        print(f"t={t:4d} d={d:5.2f} aim=({aim[0]:+.3f},{aim[1]:+.3f}) true_dir=({dx/d:+.3f},{dy/d:+.3f}) err={ang_err:5.1f}deg | p1_old_v=({p1_old['velocity'][0]:+.2f},{p1_old['velocity'][1]:+.2f})")
