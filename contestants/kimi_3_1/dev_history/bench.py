"""Local deterministic batch runner. All generated files stay in this directory."""
import argparse
import concurrent.futures
import json
import subprocess
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent
ARENA = ROOT / "arena.exe"
BOTS = ROOT / "bots"
OUT = ROOT / "build" / "bench"


def one(job):
    bot, mode, map_name, seed, layout, tag = job
    OUT.mkdir(parents=True, exist_ok=True)
    stem = OUT / f"{tag}-{mode}-{map_name}-{seed}-{layout}"
    opponents = [BOTS / "sparring_frost_magma.exe", BOTS / "sparring_shield_barrage.exe"]
    if mode == 0:
        names = ["bot", opponents[layout % 2]]
        if layout >= 2:
            names.reverse()
    else:
        if layout == 0:
            names = ["bot", opponents[0], opponents[1], opponents[0]]
        elif layout == 1:
            names = [opponents[0], "bot", opponents[1], opponents[1]]
        elif layout == 2:
            names = [opponents[0], opponents[1], "bot", opponents[0]]
        else:
            names = [opponents[1], opponents[0], opponents[1], "bot"]
    paths = [bot if name == "bot" else name for name in names]
    command = [str(ARENA), "--mode", str(mode), "--map", str(ROOT / "maps" / f"{map_name}.txt"),
               "--seed", str(seed), "--sandbox", "none", "--replay", str(stem.with_suffix(".txt")),
               "--stats", str(stem.with_suffix(".json")), "--", *map(str, paths)]
    run = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30)
    if run.returncode:
        return {"ok": False, "job": job[1:5], "error": run.stderr[-500:] + run.stdout[-500:]}
    data = json.loads(stem.with_suffix(".json").read_text(encoding="utf-8"))
    my_seat = names.index("bot")
    me = data["players"][my_seat]
    return {"ok": True, "mode": mode, "map": map_name, "seed": seed, "layout": layout,
            "rank": me["rank"], "hp": me["hp"], "damage": me["damage"],
            "lava_damage": me["lava_damage"], "ticks": data["ticks"],
            "spell_kills": me["spell_kills"], "lava_kills": me["lava_kills"],
            "timeouts": me["timeouts"], "bad_lines": me["bad_lines"], "fault": me["fault"],
            "file": str(stem.with_suffix(".txt"))}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bot", type=Path, default=ROOT / "submission" / "bot.exe")
    ap.add_argument("--seeds", type=int, nargs="+", default=[1, 2, 3])
    ap.add_argument("--maps", nargs="+", default=["caldera", "pillars", "twin_bridge", "glacier"])
    ap.add_argument("--modes", type=int, nargs="+", default=[0, 1])
    ap.add_argument("--tag", default="current")
    ap.add_argument("--workers", type=int, default=4)
    args = ap.parse_args()
    jobs = []
    for mode in args.modes:
        layouts = range(4) if mode == 0 else range(4)
        for map_name in args.maps:
            for seed in args.seeds:
                for layout in layouts:
                    jobs.append((args.bot.resolve(), mode, map_name, seed, layout, args.tag))
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as pool:
        for result in pool.map(one, jobs):
            results.append(result)
            if result["ok"]:
                print(f"m{result['mode']} {result['map']:11} s{result['seed']} L{result['layout']} "
                      f"rank={result['rank']} hp={result['hp']:5.1f} dmg={result['damage']:6.1f} "
                      f"lava={result['lava_damage']:5.1f} t={result['ticks']:4}", flush=True)
            else:
                print("ERROR", result, flush=True)
    groups = defaultdict(list)
    for r in results:
        if r["ok"]:
            groups[(r["mode"], r["map"])].append(r)
    print("\nSUMMARY")
    for key, rows in sorted(groups.items()):
        wins = sum(r["rank"] == 1 for r in rows)
        faults = sum(bool(r["fault"] or r["bad_lines"] or r["timeouts"]) for r in rows)
        print(f"mode={key[0]} map={key[1]:11} wins={wins}/{len(rows)} "
              f"avg_hp={sum(r['hp'] for r in rows)/len(rows):6.1f} "
              f"avg_dmg={sum(r['damage'] for r in rows)/len(rows):6.1f} faults={faults}")
    output = OUT / f"{args.tag}-summary.json"
    output.write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(f"Wrote {output}")


if __name__ == "__main__":
    main()
