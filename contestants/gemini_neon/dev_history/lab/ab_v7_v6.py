"""Head-to-head v7 vs v6 A/B test across all 8 maps (32 duels + 16 FFAs)."""
import concurrent.futures
import sys
import time
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE))
from lab.eval import PUBLIC_MAPS, SPARRING, run_one

HIDDEN_MAPS = [
    WORKSPACE / "lab" / "maps" / "syn_ice_ring.txt",
    WORKSPACE / "lab" / "maps" / "syn_archipelago.txt",
    WORKSPACE / "lab" / "maps" / "syn_donut.txt",
    WORKSPACE / "lab" / "maps" / "syn_fortress.txt",
]

v7 = WORKSPACE / "submission" / "bot.exe"
v6 = WORKSPACE / "lab" / "bot_v6.exe"
maps = list(PUBLIC_MAPS) + list(HIDDEN_MAPS)
jobs = []
for idx, m in enumerate(maps):
    for s in (101, 102):
        jobs.append((0, m, s + idx * 10, [v7, v6], "none", None))
        jobs.append((0, m, s + idx * 10 + 5, [v6, v7], "none", None))
    jobs.append((1, m, 300 + idx, [v7, v6, SPARRING[0], SPARRING[1]], "none", None))
    jobs.append((1, m, 350 + idx, [SPARRING[1], v6, SPARRING[0], v7], "none", None))

t0 = time.time()
d7 = d6 = f7 = f6 = 0.0
r7 = r6 = 0.0
with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
    for r in ex.map(run_one, jobs):
        if "error" in r: continue
        names = r["_bots"]
        n_win = sum(1 for x in r["players"] if x["rank"] == 1)
        for p in r["players"]:
            nm = names[p["seat"]]
            w = (1.0 / n_win) if p["rank"] == 1 else 0.0
            if r["_mode"] == 0:
                if nm == "bot": d7 += w
                elif nm == "bot_v6": d6 += w
            else:
                if nm == "bot": f7 += w; r7 += p["rank"]
                elif nm == "bot_v6": f6 += w; r6 += p["rank"]
print(f"Finished {len(jobs)} A/B matches in {time.time()-t0:.1f}s")
print(f"Direct 1v1 : v7={d7:.1f} vs v6={d6:.1f} ({100*d7/max(1,d7+d6):.1f}%)")
print(f"Shared FFA : v7 1st={f7:.1f}/16 (avgR={r7/16:.2f}) | v6 1st={f6:.1f}/16 (avgR={r6/16:.2f})")
