import json
import sys
from collections import Counter

for fn in sys.argv[1:]:
    print("=== " + fn + " ===")
    with open(fn, encoding="utf-8") as f:
        hdr = json.loads(next(f))
        counts = Counter()
        by_actor = [Counter(), Counter()]
        hits_by_skill = [Counter(), Counter()]
        for l in f:
            r = json.loads(l)
            t = r["type"]
            if t == "FRAME":
                continue
            counts[t] += 1
            a = r["actor"]
            if a in (0, 1):
                by_actor[a][t] += 1
                if t == "HIT":
                    hits_by_skill[a][r["skill"]] += 1
    print("totals:", dict(counts))
    for s in (0, 1):
        print(f"  seat {s}: {dict(by_actor[s])} | hits_dealt_by_skill={dict(hits_by_skill[s])}")
