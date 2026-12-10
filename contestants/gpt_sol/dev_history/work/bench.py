"""Black-box tournament runner. It reads match results and never inspects bot binaries."""
import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from itertools import product
import json
from pathlib import Path
import subprocess
import time


ROOT = Path(__file__).resolve().parent.parent
MAPS = ("caldera", "glacier", "pillars", "twin_bridge")
FROST = "bots/sparring_frost_magma.exe"
SHIELD = "bots/sparring_shield_barrage.exe"
SEEDS = (1, 19, 127, 931, 8161, 25237, 83813, 209549, 961748927, 7318275058121)


def tasks(bot, other, maps, seeds, mode, mirror):
    for name, (n, seed) in product(maps, enumerate(seeds)):
        if mode in ("duel", "all"):
            for label, opp in other.items():
                for seat in range(2) if mirror else (n % 2,):
                    field = [bot, opp] if seat == 0 else [opp, bot]
                    yield name, seed, seat, label, field
        if mode in ("ffa", "all"):
            configs = [
                ("mix-f", [FROST, SHIELD, FROST]),
                ("mix-s", [SHIELD, FROST, SHIELD]),
            ]
            novel = [exe for label, exe in other.items() if label not in ("frost", "shield")]
            if novel:
                configs.append(("mix-own", [FROST, SHIELD, novel[n % len(novel)]]))
                if len(novel) >= 3:
                    configs.append(("all-own", [novel[(n + k) % len(novel)] for k in range(3)]))
            for offset, (label, opponents) in enumerate(configs):
                for seat in range(4) if mirror else ((n + offset) % 4,):
                    field = opponents.copy()
                    field.insert(seat, bot)
                    yield name, seed, seat, label, field


def run(task, directory, sandbox, keep):
    name, seed, seat, label, field = task
    stem = f"{name}-{label}-{seed}-{seat}"
    stats_path, replay = (directory / f"{stem}.{suffix}" for suffix in ("json", "txt"))
    referee = [str(ROOT / "arena.exe"), "--mode", str(int(len(field) == 4)), "--map",
               str(ROOT / "maps" / f"{name}.txt"), "--seed", str(seed), "--replay", str(replay),
               "--stats", str(stats_path), "--sandbox", sandbox, "--"]
    start = time.perf_counter()
    result = subprocess.run([*referee, *(str(ROOT / p) for p in field)], cwd=ROOT,
                            capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=100)
    seconds = time.perf_counter() - start
    if result.returncode:
        raise RuntimeError(f"{stem}: {result.returncode}\n{result.stdout}\n{result.stderr}")
    stats = json.loads(stats_path.read_text(encoding="utf-8"))
    p = stats["players"][seat]
    if not keep:
        replay.unlink(missing_ok=True)
    return {"map": name, "seed": seed, "seat": seat, "field": field, "kind": label,
            "seconds": round(seconds, 3), "ticks": stats["ticks"], **p,
            "rank1": sum(q["rank"] == 1 for q in stats["players"])}


def summarize(rows):
    groups = defaultdict(list)
    for r in rows:
        groups[r["map"], r["kind"]].append(r)
    for (m, k), group in sorted(groups.items()):
        n = len(group)
        rank = Counter(r["rank"] for r in group)
        wins = sum(r["rank"] == 1 and r["rank1"] == 1 for r in group)
        hp = sum(r["hp"] for r in group) / n
        fault = sum(int(r["timeouts"] + r["bad_lines"] > 0 or bool(r["fault"])) for r in group)
        print(f"{m:11s} {k:9s} {wins:3d}/{n:<3d} ranks={dict(sorted(rank.items()))!s:25s} "
              f"hp={hp:5.1f} fault={fault}")
    kinds = sorted({r["kind"] for r in rows})
    for k in kinds:
        group = [r for r in rows if r["kind"] == k]
        n = len(group)
        wins = sum(r["rank"] == 1 and r["rank1"] == 1 for r in group)
        rank = sum(r["rank"] for r in group) / n
        print(f"{k}: {wins}/{n}, avg rank {rank:.3f}")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("bot")
    p.add_argument("tag")
    p.add_argument("--seeds", type=int, default=3)
    p.add_argument("--offset", type=int, default=0)
    p.add_argument("--seed-list", type=int, nargs="+")
    p.add_argument("--jobs", type=int, default=2)
    p.add_argument("--maps", nargs="+", choices=MAPS, default=MAPS)
    p.add_argument("--mode", choices=("duel", "ffa", "all"), default="all")
    p.add_argument("--both-seats", action="store_true")
    p.add_argument("--keep", action="store_true")
    p.add_argument("--only-own", action="store_true")
    p.add_argument("--own", nargs="*", default=[])
    p.add_argument("--sandbox", default="appcontainer", choices=("appcontainer", "none"))
    args = p.parse_args()
    seq = args.seed_list or SEEDS[args.offset:args.offset + args.seeds]
    directory = ROOT / "work" / args.tag
    directory.mkdir(exist_ok=True)
    other = {} if args.only_own else {"frost": FROST, "shield": SHIELD}
    for name in args.own:
        label, exe = name.split("=", 1)
        other[label] = exe
    scenarios = list(tasks(args.bot, other, args.maps, seq, args.mode, args.both_seats))
    start = time.perf_counter()
    with ThreadPoolExecutor(args.jobs) as pool:
        rows = list(pool.map(lambda task: run(task, directory, args.sandbox, args.keep), scenarios))
    with (directory / "summary.json").open("w", encoding="utf-8") as stream:
        json.dump(rows, stream, indent=2)
    summarize(rows)
    print(f"{len(rows)} matches in {time.perf_counter() - start:.1f}s")


if __name__ == "__main__":
    main()

