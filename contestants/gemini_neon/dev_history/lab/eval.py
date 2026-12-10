"""Fast parallel match/tournament runner for Warlock AI Arena."""
import argparse
import concurrent.futures
import json
import os
import subprocess
import sys
import tempfile
import time
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
ARENA = WORKSPACE / "arena.exe"
PUBLIC_MAPS = [
    WORKSPACE / "maps" / "caldera.txt",
    WORKSPACE / "maps" / "glacier.txt",
    WORKSPACE / "maps" / "pillars.txt",
    WORKSPACE / "maps" / "twin_bridge.txt",
]
SYN_MAPS = [
    WORKSPACE / "lab" / "maps" / "syn_ice_ring.txt",
    WORKSPACE / "lab" / "maps" / "syn_archipelago.txt",
    WORKSPACE / "lab" / "maps" / "syn_labyrinth.txt",
    WORKSPACE / "lab" / "maps" / "syn_crater.txt",
    WORKSPACE / "lab" / "maps" / "syn_donut.txt",
    WORKSPACE / "lab" / "maps" / "syn_fortress.txt",
]
SPARRING = [
    WORKSPACE / "bots" / "sparring_frost_magma.exe",
    WORKSPACE / "bots" / "sparring_shield_barrage.exe",
]


def run_one(args):
    mode, map_path, seed, bot_paths, sandbox, keep_replay_dir = args
    with tempfile.TemporaryDirectory(prefix="wl_", dir=str(WORKSPACE / "lab")) as tmp:
        tmp_p = Path(tmp)
        replay = tmp_p / "r.txt"
        stats = tmp_p / "s.json"
        if keep_replay_dir:
            replay = Path(keep_replay_dir) / f"{map_path.stem}_m{mode}_s{seed}.txt"
            stats = Path(keep_replay_dir) / f"{map_path.stem}_m{mode}_s{seed}.json"
        cmd = [
            str(ARENA),
            "--mode", str(mode),
            "--map", str(map_path),
            "--seed", str(seed),
            "--sandbox", sandbox,
            "--replay", str(replay),
            "--stats", str(stats),
            "--",
            *[str(b) for b in bot_paths],
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0 or not stats.is_file():
            return {"error": f"rc={res.returncode} stderr={res.stderr[:200]}", "map": map_path.stem, "seed": seed}
        data = json.loads(stats.read_text(encoding="utf-8"))
        data["_seed"] = seed
        data["_mode"] = mode
        data["_bots"] = [Path(b).stem for b in bot_paths]
        return data


def eval_vs_sparring(bot_exe, seeds=4, include_syn=False, sandbox="none", workers=8):
    bot_exe = Path(bot_exe).resolve()
    maps = list(PUBLIC_MAPS) + (list(SYN_MAPS) if include_syn else [])
    jobs = []
    # 1v1 against both sparring bots (both seat orders)
    for m in maps:
        for sp in SPARRING:
            for s in range(1, seeds + 1):
                jobs.append((0, m, s, [bot_exe, sp], sandbox, None))
                jobs.append((0, m, s + 100, [sp, bot_exe], sandbox, None))
    # 4p FFA: bot vs 2x sparring_frost_magma + 1x sparring_shield_barrage, and vice versa
    for m in maps:
        for s in range(1, seeds + 1):
            lineup1 = [bot_exe, SPARRING[0], SPARRING[1], SPARRING[0]]
            shift = (s - 1) % 4
            lineup1 = lineup1[shift:] + lineup1[:shift]
            jobs.append((1, m, s, lineup1, sandbox, None))
            lineup2 = [bot_exe, SPARRING[1], SPARRING[0], SPARRING[1]]
            lineup2 = lineup2[shift:] + lineup2[:shift]
            jobs.append((1, m, s + 100, lineup2, sandbox, None))

    t0 = time.time()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
        for r in ex.map(run_one, jobs):
            results.append(r)
    dt = time.time() - t0

    bot_name = bot_exe.stem
    duel_by_map = defaultdict(lambda: [0, 0])  # wins, games
    duel_by_opp = defaultdict(lambda: [0, 0])
    ffa_by_map = defaultdict(lambda: [0, 0, 0.0])  # wins, games, rank_sum
    timeouts = 0
    bad_lines = 0
    faults = 0
    errors = 0

    for r in results:
        if "error" in r:
            errors += 1
            print("ERROR:", r["error"])
            continue
        mode = r["_mode"]
        mname = r["map"]
        # find our bot's seat
        my_seats = [i for i, b in enumerate(r["_bots"]) if b == bot_name]
        if not my_seats:
            continue
        seat = my_seats[0]
        p = next(x for x in r["players"] if x["seat"] == seat)
        timeouts += p["timeouts"]
        bad_lines += p["bad_lines"]
        if p["fault"]:
            faults += 1
        won = 1 if p["rank"] == 1 and sum(1 for x in r["players"] if x["rank"] == 1) == 1 else (
            0.5 if p["rank"] == 1 else 0
        )
        if mode == 0:
            opp = [b for i, b in enumerate(r["_bots"]) if i != seat][0]
            duel_by_map[mname][0] += won
            duel_by_map[mname][1] += 1
            duel_by_opp[opp][0] += won
            duel_by_opp[opp][1] += 1
        else:
            ffa_by_map[mname][0] += won
            ffa_by_map[mname][1] += 1
            ffa_by_map[mname][2] += p["rank"]

    print(f"\n=== EVAL {bot_name} ({len(jobs)} matches in {dt:.1f}s, sandbox={sandbox}) ===")
    tot_dw = sum(v[0] for v in duel_by_map.values())
    tot_dg = sum(v[1] for v in duel_by_map.values())
    print(f"1v1 OVERALL: {tot_dw:.1f}/{tot_dg} ({100*tot_dw/max(1,tot_dg):.1f}%)")
    for opp, (w, g) in sorted(duel_by_opp.items()):
        print(f"  vs {opp:26s}: {w:.1f}/{g} ({100*w/max(1,g):.1f}%)")
    for m in maps:
        mn = m.stem
        w, g = duel_by_map[mn]
        fw, fg, fr = ffa_by_map[mn]
        print(f"  map {mn:16s} | 1v1: {w:4.1f}/{g:<2d} ({100*w/max(1,g):5.1f}%) | FFA 1st: {fw:4.1f}/{fg:<2d} ({100*fw/max(1,fg):5.1f}%, avgRank={fr/max(1,fg):.2f})")
    tot_fw = sum(v[0] for v in ffa_by_map.values())
    tot_fg = sum(v[1] for v in ffa_by_map.values())
    tot_fr = sum(v[2] for v in ffa_by_map.values())
    print(f"FFA OVERALL: 1st={tot_fw:.1f}/{tot_fg} ({100*tot_fw/max(1,tot_fg):.1f}%), avgRank={tot_fr/max(1,tot_fg):.2f}")
    print(f"HEALTH: errors={errors} timeouts={timeouts} bad_lines={bad_lines} faults={faults}")


def run_rr(bot_exes, seeds=2, include_syn=False, sandbox="none", workers=8):
    bots = [Path(b).resolve() for b in bot_exes]
    maps = list(PUBLIC_MAPS) + (list(SYN_MAPS) if include_syn else [])
    jobs = []
    # 1v1 round robin (each pair on each map, both orders)
    for i in range(len(bots)):
        for j in range(i + 1, len(bots)):
            for m in maps:
                for s in range(1, seeds + 1):
                    jobs.append((0, m, s, [bots[i], bots[j]], sandbox, None))
                    jobs.append((0, m, s + 50, [bots[j], bots[i]], sandbox, None))
    # 4p FFA randomized balanced pods
    if len(bots) >= 4:
        import random
        rng = random.Random(42)
        for m in maps:
            for round_idx in range(seeds * 3):
                perm = list(bots)
                rng.shuffle(perm)
                for k in range(0, len(perm) - 3, 4):
                    pod = perm[k:k+4]
                    jobs.append((1, m, round_idx * 10 + k + 1, pod, sandbox, None))

    t0 = time.time()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
        for r in ex.map(run_one, jobs):
            results.append(r)
    dt = time.time() - t0

    duel_w = defaultdict(float)
    duel_g = defaultdict(int)
    ffa_w = defaultdict(float)
    ffa_g = defaultdict(int)
    ffa_r = defaultdict(float)
    h2h = defaultdict(lambda: [0.0, 0])

    for r in results:
        if "error" in r:
            continue
        mode = r["_mode"]
        names = r["_bots"]
        n_winners = sum(1 for x in r["players"] if x["rank"] == 1)
        for p in r["players"]:
            nm = names[p["seat"]]
            w = (1.0 / n_winners) if p["rank"] == 1 else 0.0
            if mode == 0:
                duel_w[nm] += w
                duel_g[nm] += 1
                opp = names[1 - p["seat"]]
                h2h[(nm, opp)][0] += w
                h2h[(nm, opp)][1] += 1
            else:
                ffa_w[nm] += w
                ffa_g[nm] += 1
                ffa_r[nm] += p["rank"]

    print(f"\n=== ROUND ROBIN ({len(bots)} bots, {len(jobs)} matches in {dt:.1f}s) ===")
    all_names = sorted({b.stem for b in bots}, key=lambda n: -(duel_w[n]/max(1,duel_g[n]) + 2.0*ffa_w[n]/max(1,ffa_g[n])))
    for nm in all_names:
        dw, dg = duel_w[nm], duel_g[nm]
        fw, fg, fr = ffa_w[nm], ffa_g[nm], ffa_r[nm]
        d_pct = 100 * dw / max(1, dg)
        f_pct = 100 * fw / max(1, fg)
        comb = 0.5 * d_pct + 0.5 * (f_pct * 2.0)  # rough combined index
        print(f"{nm:28s} | 1v1: {dw:5.1f}/{dg:<3d} ({d_pct:5.1f}%) | FFA 1st: {fw:4.1f}/{fg:<2d} ({f_pct:5.1f}%, avgR={fr/max(1,fg):.2f})")


def main():
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="cmd", required=True)
    p1 = sub.add_parser("sparring")
    p1.add_argument("bot")
    p1.add_argument("--seeds", type=int, default=3)
    p1.add_argument("--syn", action="store_true")
    p1.add_argument("--sandbox", default="none")
    p1.add_argument("--workers", type=int, default=8)

    p2 = sub.add_parser("rr")
    p2.add_argument("bots", nargs="+")
    p2.add_argument("--seeds", type=int, default=1)
    p2.add_argument("--syn", action="store_true")
    p2.add_argument("--sandbox", default="none")
    p2.add_argument("--workers", type=int, default=8)

    args = p.parse_args()
    if args.cmd == "sparring":
        eval_vs_sparring(args.bot, args.seeds, args.syn, args.sandbox, args.workers)
    elif args.cmd == "rr":
        run_rr(args.bots, args.seeds, args.syn, args.sandbox, args.workers)


if __name__ == "__main__":
    main()
