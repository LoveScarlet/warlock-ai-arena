"""Batch helpers: compile bot variants, run many matches in parallel, aggregate ranks."""
import argparse
import itertools
import json
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from build import compile_cpp  # noqa: E402

ARENA = ROOT / "arena.exe"
MAPS = ROOT / "maps"
TMP = ROOT / "work" / "tmp"
TMP.mkdir(parents=True, exist_ok=True)
BOTS = ROOT / "bots"
FROST = BOTS / "sparring_frost_magma.exe"
SHIELD = BOTS / "sparring_shield_barrage.exe"
ALL_MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]


COST = {"FROSTBOLT": 2, "FIRE_MINE": 2, "DRAIN": 2, "SHOCKWAVE": 4, "RUSH": 3, "LIGHTNING": 3,
        "MAGMA_ORB": 3, "METEOR": 4, "GRAVITY": 4, "SWAP": 3, "SHIELD": 5, "TELEPORT": 5,
        "FIRE_BARRAGE": 3, "HOOK": 3, "BOOMERANG": 2, "WIND_STEP": 2, "ARCANE_LANCE": 4}


def build_variant(name, skills, source=None, extra=()):
    """Compile submission/bot.cpp with a given shop build, e.g. ['LIGHTNING','METEOR','FROSTBOLT']."""
    if skills:
        total = sum(COST[s] for s in skills)
        if total > 10 or len(skills) > 3 or len(set(skills)) != len(skills):
            raise SystemExit(f"invalid build {skills}: cost {total}")
    source = Path(source) if source else ROOT / "submission" / "bot.cpp"
    out = ROOT / "work" / "bin" / f"{name}.exe"
    flags = [f"-DDEV_BUILD={','.join(skills)}", *extra] if skills else list(extra)
    out.parent.mkdir(parents=True, exist_ok=True)
    compile_cpp(source, out, flags)
    return out


_counter = itertools.count()


def run_match(exes, mode, map_name, seed, timeout=600):
    n = next(_counter)
    tag = f"m{os.getpid()}_{n}"
    replay = TMP / f"{tag}.txt"
    stats = TMP / f"{tag}.json"
    map_path = MAPS / f"{map_name}.txt"
    cmd = [str(ARENA), "--mode", str(mode), "--map", str(map_path), "--seed", str(seed),
           "--sandbox", "appcontainer", "--replay", str(replay), "--stats", str(stats),
           "--", *map(str, exes)]
    try:
        subprocess.run(cmd, check=False, capture_output=True, timeout=timeout)
        data = json.loads(stats.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001
        return {"error": repr(exc)}
    finally:
        for p in (replay, stats):
            try:
                p.unlink()
            except OSError:
                pass
    players = {p["seat"]: p for p in data["players"]}
    return {"ticks": data["ticks"], "players": players}


def duel_batch(a, b, maps, seeds, workers=6):
    """a vs b, swapping seats. Returns dict map -> [a_wins, b_wins, draws]."""
    jobs = []
    for m in maps:
        for s in seeds:
            jobs.append((m, s, 0))
            jobs.append((m, s, 1))

    def work(job):
        m, s, flip = job
        exes = [a, b] if flip == 0 else [b, a]
        r = run_match(exes, 0, m, s)
        return job, r

    res = {m: [0, 0, 0] for m in maps}
    faults = 0
    with ThreadPoolExecutor(workers) as ex:
        for job, r in ex.map(work, jobs):
            m, s, flip = job
            if "error" in r:
                print("ERR", job, r["error"])
                continue
            ra = r["players"][0 if flip == 0 else 1]
            rb = r["players"][1 if flip == 0 else 0]
            faults += (ra.get("timeouts", 0) or 0) + (1 if ra.get("fault") else 0)
            if ra["rank"] == 1 and rb["rank"] != 1:
                res[m][0] += 1
            elif rb["rank"] == 1 and ra["rank"] != 1:
                res[m][1] += 1
            else:
                res[m][2] += 1
    return res, faults


def ffa_batch(bots, maps, seeds, workers=6):
    """bots: list of exe paths (first is the one under test). Rotates seats. Returns score table."""
    n = len(bots)
    jobs = []
    for m in maps:
        for s in seeds:
            for rot in range(n):
                jobs.append((m, s, rot))

    def work(job):
        m, s, rot = job
        order = [(i + rot) % n for i in range(n)]  # seat k holds bots[order[k]]
        exes = [bots[i] for i in order]
        r = run_match(exes, 1, m, s)
        return job, order, r

    first = {m: 0 for m in maps}
    games = {m: 0 for m in maps}
    ranksum = {m: 0.0 for m in maps}
    wins_by_bot = [0] * n
    faults = 0
    with ThreadPoolExecutor(workers) as ex:
        for job, order, r in ex.map(work, jobs):
            m, s, rot = job
            if "error" in r:
                print("ERR", job, r["error"])
                continue
            games[m] += 1
            for seat, bi in enumerate(order):
                pr = r["players"][seat]
                if pr["rank"] == 1:
                    wins_by_bot[bi] += 1
                if bi == 0:
                    ranksum[m] += pr["rank"]
                    faults += (pr.get("timeouts", 0) or 0) + (1 if pr.get("fault") else 0)
                    if pr["rank"] == 1:
                        first[m] += 1
    return first, games, ranksum, wins_by_bot, faults


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    d = sub.add_parser("duel")
    d.add_argument("a")
    d.add_argument("b")
    d.add_argument("--maps", default=",".join(ALL_MAPS))
    d.add_argument("--seeds", type=int, default=4)
    d.add_argument("--seed0", type=int, default=1)
    d.add_argument("--workers", type=int, default=6)
    f = sub.add_parser("ffa")
    f.add_argument("bots", nargs="+")
    f.add_argument("--maps", default=",".join(ALL_MAPS))
    f.add_argument("--seeds", type=int, default=2)
    f.add_argument("--seed0", type=int, default=1)
    f.add_argument("--workers", type=int, default=6)
    args = ap.parse_args()
    t0 = time.time()
    maps = args.maps.split(",")
    seeds = range(args.seed0, args.seed0 + args.seeds)
    if args.cmd == "duel":
        res, faults = duel_batch(args.a, args.b, maps, seeds, args.workers)
        tw = tl = td = 0
        for m, (w, l, dr) in res.items():
            print(f"{m:12s} W{w} L{l} D{dr}")
            tw += w
            tl += l
            td += dr
        print(f"TOTAL W{tw} L{tl} D{td}  faults={faults}  ({time.time() - t0:.0f}s)")
    else:
        first, games, ranksum, wins, faults = ffa_batch(args.bots, maps, seeds, args.workers)
        tf = tg = 0
        for m in maps:
            g = games[m]
            print(f"{m:12s} wins {first[m]}/{g}  avg rank {ranksum[m] / max(1, g):.2f}")
            tf += first[m]
            tg += g
        print(f"TOTAL wins {tf}/{tg}  all-bot wins {wins}  faults={faults}  ({time.time() - t0:.0f}s)")


if __name__ == "__main__":
    main()
