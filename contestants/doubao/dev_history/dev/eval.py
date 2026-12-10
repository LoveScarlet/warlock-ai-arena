#!/usr/bin/env python3
"""Parallel local evaluator for doubao warlock bot profiles (stdlib only)."""
import argparse, json, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build" / "eval"
BUILD.mkdir(parents=True, exist_ok=True)
GXX = r"C:\w64devkit\bin\g++.exe" if Path(r"C:\w64devkit\bin\g++.exe").exists() else "g++"
ARENA = ROOT / "arena.exe"
MAPS = {p.stem: p for p in (ROOT / "maps").glob("*.txt")}
FROST = ROOT / "bots" / "sparring_frost_magma.exe"
SHIELD = ROOT / "bots" / "sparring_shield_barrage.exe"
TEMPLATE = ROOT / "build" / "template.exe"


def compile_profile(n: int) -> Path:
    out = ROOT / "build" / f"p{n}.exe"
    cmd = [GXX, "-std=c++17", "-O2", "-ffp-contract=off", "-static",
           "-I", str(ROOT), f"-DPROFILE={n}", str(ROOT / "dev" / "bot.cpp"),
           "-o", str(out)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-3000:]); raise SystemExit(f"compile profile {n} failed")
    return out


def run_one(args):
    tag, mode, mapname, seed, bots, our_seat = args
    stats = BUILD / f"{tag}.json"
    replay = BUILD / f"{tag}.txt"
    cmd = [str(ARENA), "--mode", str(mode), "--map", str(MAPS[mapname]),
           "--seed", str(seed), "--sandbox", "none",
           "--replay", str(replay), "--stats", str(stats), "--", *map(str, bots)]
    try:
        subprocess.run(cmd, capture_output=True, timeout=60)
        j = json.loads(stats.read_text())
        me = j["players"][our_seat]
        return {"rank": me["rank"], "hp": me["hp"], "dealt": me["damage"],
                "sk": me["spell_kills"], "lk": me["lava_kills"],
                "ld": me["lava_damage"], "tick": j["ticks"],
                "fault": me.get("fault", ""), "bad": me.get("bad_lines", 0)}
    except Exception as e:
        return {"rank": 9, "error": str(e)[:120]}
    finally:
        try: replay.unlink()
        except OSError: pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--profiles", default="1,3,5,7")
    ap.add_argument("--seeds", type=int, default=6)
    ap.add_argument("--modes", default="duel,ffa")
    ap.add_argument("--maps", default=",".join(MAPS.keys()))
    ap.add_argument("--workers", type=int, default=8)
    ap.add_argument("--opp", default="both", choices=["both", "frost", "shield"])
    a = ap.parse_args()

    if not TEMPLATE.exists():
        subprocess.run([sys.executable, str(ROOT / "build.py"), str(ROOT / "template.cpp"),
                        "-o", str(TEMPLATE)], check=True)

    profiles = [int(x) for x in a.profiles.split(",")]
    mapnames = a.maps.split(",")
    modes = a.modes.split(",")
    opps = []
    if a.opp in ("both", "frost"): opps.append(("frost", FROST))
    if a.opp in ("both", "shield"): opps.append(("shield", SHIELD))

    jobs = []
    for p in profiles:
        exe = compile_profile(p)
        for mode in modes:
            if mode == "duel":
                for m in mapnames:
                    for s in range(1, a.seeds + 1):
                        for oname, opp in opps:
                            # both orientations
                            jobs.append((f"p{p}_d_{m}_{s}_{oname}_0", 0, m, s,
                                         [exe, opp], 0))
                            jobs.append((f"p{p}_d_{m}_{s}_{oname}_1", 0, m, s,
                                         [opp, exe], 1))
            else:
                for m in mapnames:
                    for s in range(1, a.seeds + 1):
                        fillers = [FROST, SHIELD, TEMPLATE]
                        seat = s % 4
                        bots = fillers[:]
                        bots.insert(seat, exe)
                        jobs.append((f"p{p}_f_{m}_{s}_{seat}", 1, m, s, bots, seat))

    print(f"{len(jobs)} jobs, {a.workers} workers")
    results = {}
    with ThreadPoolExecutor(max_workers=a.workers) as ex:
        for i, (job, res) in enumerate(zip(jobs, ex.map(run_one, jobs))):
            tag = job[0]
            # tag: p{N}_{d/f}_...
            pkey = tag.split("_")[0] + "_" + tag.split("_")[1]
            results.setdefault(pkey, []).append(res)
            if (i + 1) % 20 == 0:
                print(f"  {i+1}/{len(jobs)}")

    print("\n==== SUMMARY ====")
    for k, rs in sorted(results.items()):
        n = len(rs)
        wins = sum(1 for r in rs if r["rank"] == 1)
        avg_rank = sum(r["rank"] for r in rs) / n
        avg_dealt = sum(r.get("dealt", 0) for r in rs) / n
        lk = sum(r.get("lk", 0) for r in rs)
        ld = sum(r.get("ld", 0) for r in rs) / n
        faults = sum(1 for r in rs if r.get("fault") or r.get("bad") or r.get("error"))
        print(f"{k:5s} n={n:3d} win={wins/n:5.1%} avgRank={avg_rank:.2f} "
              f"dealt={avg_dealt:5.1f} lavaK={lk:3d} avgLavaTaken={ld:5.1f} fault={faults}")


if __name__ == "__main__":
    main()
