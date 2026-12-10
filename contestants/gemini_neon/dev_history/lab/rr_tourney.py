"""Round-robin tournament across compiled builds + sparring bots (1v1 + 4p FFA + hidden maps)."""
import concurrent.futures
import random
import sys
import time
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE))
from lab.eval import PUBLIC_MAPS, SYN_MAPS, SPARRING, run_one


def run_tournament(bot_paths, seeds=2, include_syn=True, workers=10):
    bots = [Path(b).resolve() for b in bot_paths]
    maps = list(PUBLIC_MAPS) + (list(SYN_MAPS) if include_syn else [])
    jobs = []
    # 1v1 full round-robin across all maps
    for i in range(len(bots)):
        for j in range(i + 1, len(bots)):
            for m in maps:
                for s in range(1, seeds + 1):
                    jobs.append((0, m, s, [bots[i], bots[j]], "none", None))
                    jobs.append((0, m, s + 50, [bots[j], bots[i]], "none", None))
    # 4p FFA balanced pods across all maps
    rng = random.Random(2026)
    n_pods = max(16, len(bots) * 2)
    for m in maps:
        for r_idx in range(seeds * 2):
            perm = list(bots)
            rng.shuffle(perm)
            for k in range(0, len(perm) - 3, 4):
                jobs.append((1, m, r_idx * 100 + k + 1, perm[k:k+4], "none", None))

    print(f"Running {len(jobs)} round-robin matches ({len(bots)} bots, {len(maps)} maps)...")
    t0 = time.time()
    dw = defaultdict(float); dg = defaultdict(int)
    fw = defaultdict(float); fg = defaultdict(int); fr = defaultdict(float)
    pub_dw = defaultdict(float); pub_dg = defaultdict(int)
    syn_dw = defaultdict(float); syn_dg = defaultdict(int)
    syn_names = {m.stem for m in SYN_MAPS}

    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
        for r in ex.map(run_one, jobs):
            if "error" in r:
                continue
            names = r["_bots"]
            n_win = sum(1 for x in r["players"] if x["rank"] == 1)
            is_syn = r["map"] in syn_names
            for p in r["players"]:
                nm = names[p["seat"]]
                w = (1.0 / n_win) if p["rank"] == 1 else 0.0
                if r["_mode"] == 0:
                    dw[nm] += w; dg[nm] += 1
                    if is_syn:
                        syn_dw[nm] += w; syn_dg[nm] += 1
                    else:
                        pub_dw[nm] += w; pub_dg[nm] += 1
                else:
                    fw[nm] += w; fg[nm] += 1; fr[nm] += p["rank"]
    print(f"Finished in {time.time() - t0:.1f}s\n")
    print(f"{'Bot':26s} | {'1v1 All':13s} | {'Pub 1v1':8s} | {'Syn 1v1':8s} | {'FFA 1st':13s} | {'AvgR':5s}")
    print("-" * 92)
    ranked = sorted({b.stem for b in bots}, key=lambda n: -(dw[n]/max(1,dg[n]) + 1.5*fw[n]/max(1,fg[n])))
    for nm in ranked:
        print(f"{nm:26s} | {dw[nm]:5.1f}/{dg[nm]:<3d} ({100*dw[nm]/max(1,dg[nm]):4.1f}%) | "
              f"{100*pub_dw[nm]/max(1,pub_dg[nm]):5.1f}%   | {100*syn_dw[nm]/max(1,syn_dg[nm]):5.1f}%   | "
              f"{fw[nm]:4.1f}/{fg[nm]:<3d} ({100*fw[nm]/max(1,fg[nm]):4.1f}%) | {fr[nm]/max(1,fg[nm]):4.2f}")


if __name__ == "__main__":
    run_tournament(sys.argv[1:], seeds=1, include_syn=True, workers=10)
