"""Print compact full-state diagnostics from one locally generated replay."""
import argparse
import json
from pathlib import Path

ap = argparse.ArgumentParser()
ap.add_argument("file", type=Path)
ap.add_argument("--start", type=int, default=0)
ap.add_argument("--end", type=int, default=1500)
ap.add_argument("--step", type=int, default=10)
ap.add_argument("--seat", type=int, default=0)
args = ap.parse_args()
for line in args.file.open(encoding="utf-8"):
    r = json.loads(line)
    if r["type"] == "FRAME" and args.start <= r["tick"] <= args.end and r["tick"] % args.step == 0:
        p = r["players"][args.seat]
        others = [q for q in r["players"] if q["seat"] != args.seat and q["alive"]]
        near = min(others, key=lambda q: (q["pos"][0]-p["pos"][0])**2+(q["pos"][1]-p["pos"][1])**2) if others else None
        print(f"t={r['tick']:4} r={r['radius']:5.2f} p=({p['pos'][0]:6.2f},{p['pos'][1]:6.2f}) "
              f"v=({p['velocity'][0]:6.2f},{p['velocity'][1]:6.2f}) hp={p['hp']:6.1f} lava={p['lava']} "
              f"cast={p['cast']:2} enemy={None if near is None else tuple(round(x,2) for x in near['pos'])}")
