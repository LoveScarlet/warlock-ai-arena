import argparse
import concurrent.futures
import json
import subprocess
import sys
import tempfile
import time
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ARENA = ROOT / "arena.exe"
MAPS_DIR = ROOT / "maps"


def run_one(args):
    mode, map_path, seed, bots, sandbox = args
    with tempfile.TemporaryDirectory(dir=ROOT / "work" / "tmp") as td:
        td_path = Path(td)
        replay = td_path / "r.txt"
        stats = td_path / "s.json"
        cmd = [
            str(ARENA),
            "--mode", str(mode),
            "--map", str(map_path),
            "--seed", str(seed),
            "--sandbox", sandbox,
            "--replay", str(replay),
            "--stats", str(stats),
            "--",
            *[str(b) for b in bots],
        ]
        res = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if res.returncode != 0:
            return {"error": res.stderr or res.stdout, "map": map_path.stem, "seed": seed}
        with stats.open(encoding="utf-8") as f:
            data = json.load(f)
        return data


def eval_duel(bot_a: Path, bot_b: Path, maps, seeds, sandbox="none", workers=8):
    tasks = []
    for m in maps:
        for s in seeds:
            # Play both seat orientations to eliminate seat bias
            tasks.append((0, m, s, [bot_a, bot_b], sandbox))
            tasks.append((0, m, s, [bot_b, bot_a], sandbox))
    a_wins = defaultdict(int)
    b_wins = defaultdict(int)
    ties = defaultdict(int)
    a_dmg = defaultdict(float)
    b_dmg = defaultdict(float)
    a_timeouts = 0
    b_timeouts = 0
    with concurrent.futures.ProcessPoolExecutor(max_workers=workers) as ex:
        for idx, res in enumerate(ex.map(run_one, tasks)):
            if "error" in res:
                print("ERROR:", res["error"])
                continue
            mname = res["map"]
            is_a_seat0 = (idx % 2 == 0)
            p0, p1 = res["players"][0], res["players"][1]
            pa, pb = (p0, p1) if is_a_seat0 else (p1, p0)
            a_timeouts += pa["timeouts"] + pa["bad_lines"]
            b_timeouts += pb["timeouts"] + pb["bad_lines"]
            a_dmg[mname] += pa["damage"]
            b_dmg[mname] += pb["damage"]
            if pa["rank"] < pb["rank"]:
                a_wins[mname] += 1
            elif pb["rank"] < pa["rank"]:
                b_wins[mname] += 1
            else:
                ties[mname] += 1

    total_games = len(seeds) * 2
    tot_a = sum(a_wins.values())
    tot_b = sum(b_wins.values())
    tot_t = sum(ties.values())
    print(f"\n=== DUEL: {bot_a.stem} vs {bot_b.stem} ({len(maps)*total_games} games) ===")
    for m in maps:
        mn = m.stem
        print(f"  {mn:12s}: A={a_wins[mn]:2d} B={b_wins[mn]:2d} T={ties[mn]:2d} | A_dmg={a_dmg[mn]/total_games:.1f} B_dmg={b_dmg[mn]/total_games:.1f}")
    n = len(maps) * total_games
    print(f"  TOTAL       : A={tot_a}/{n} ({100*tot_a/n:.1f}%) | B={tot_b}/{n} ({100*tot_b/n:.1f}%) | T={tot_t} | faults(A={a_timeouts}, B={b_timeouts})")
    return tot_a / max(1, n)


def eval_ffa(bots, maps, seeds, sandbox="none", workers=8):
    tasks = []
    # Rotate seats across 4 permutations per seed to be completely seat-fair
    for m in maps:
        for s in seeds:
            for rot in range(len(bots)):
                rotated = bots[rot:] + bots[:rot]
                tasks.append((1, m, s, rotated, sandbox, rot))

    wins = defaultdict(lambda: defaultdict(int))
    ranks_sum = defaultdict(lambda: defaultdict(int))
    counts = defaultdict(int)
    faults = defaultdict(int)

    raw_tasks = [(t[0], t[1], t[2], t[3], t[4]) for t in tasks]
    with concurrent.futures.ProcessPoolExecutor(max_workers=workers) as ex:
        for task, res in zip(tasks, ex.map(run_one, raw_tasks)):
            if "error" in res:
                print("ERROR:", res["error"])
                continue
            rot = task[5]
            mname = res["map"]
            counts[mname] += 1
            for p in res["players"]:
                orig_idx = (p["seat"] + rot) % len(bots)
                bname = bots[orig_idx].stem
                ranks_sum[mname][orig_idx] += p["rank"]
                faults[bname] += p["timeouts"] + p["bad_lines"]
                if p["rank"] == 1:
                    wins[mname][orig_idx] += 1

    print(f"\n=== FFA ({len(bots)}p): {', '.join(b.stem for b in bots)} ===")
    tot_games = sum(counts.values())
    for i, b in enumerate(bots):
        tot_w = sum(wins[m.stem][i] for m in maps)
        tot_r = sum(ranks_sum[m.stem][i] for m in maps)
        per_map = " ".join(f"{m.stem}:{wins[m.stem][i]}/{counts[m.stem]}" for m in maps)
        print(f"  [{i}] {b.stem:26s}: 1st={tot_w:3d}/{tot_games} ({100*tot_w/tot_games:5.1f}%) avg_rank={tot_r/tot_games:.2f} | {per_map} | faults={faults[b.stem]}")


if __name__ == "__main__":
    (ROOT / "work" / "tmp").mkdir(parents=True, exist_ok=True)
    parser = argparse.ArgumentParser()
    parser.add_argument("cmd", choices=["duel", "ffa"])
    parser.add_argument("bots", nargs="+")
    parser.add_argument("--seeds", type=int, default=8)
    parser.add_argument("--sandbox", default="none")
    parser.add_argument("--maps", nargs="*", default=["caldera", "glacier", "pillars", "twin_bridge"])
    args = parser.parse_args()

    maps = [MAPS_DIR / f"{m}.txt" if not m.endswith(".txt") else Path(m) for m in args.maps]
    bots = [Path(b).resolve() for b in args.bots]
    seeds = list(range(1, args.seeds + 1))
    if args.cmd == "duel":
        eval_duel(bots[0], bots[1], maps, seeds, args.sandbox)
    else:
        eval_ffa(bots, maps, seeds, args.sandbox)
