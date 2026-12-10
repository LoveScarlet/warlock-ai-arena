"""Aggregate per-skill casts / hits / damage for seat 0 (our bot) vs the opponent over many duels.
usage: skillstats.py out.txt exe opp_exe seeds maps"""
import json
import os
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import itertools

ROOT = Path(__file__).resolve().parent.parent
NAMES = ["fireball", "frostbolt", "fire_mine", "drain", "shockwave", "rush", "lightning", "magma_orb",
         "meteor", "gravity", "swap", "shield", "teleport", "fire_barrage", "hook", "boomerang",
         "wind_step", "arcane_lance"]
cnt = itertools.count()


def one(exe, opp, map_name, seed, flip):
    n = next(cnt)
    replay = ROOT / "work" / "tmp" / f"ss{os.getpid()}_{n}.txt"
    stats = ROOT / "work" / "tmp" / f"ss{os.getpid()}_{n}.json"
    exes = [exe, opp] if not flip else [opp, exe]
    cmd = [str(ROOT / "arena.exe"), "--mode", "0", "--map", str(ROOT / "maps" / f"{map_name}.txt"),
           "--seed", str(seed), "--sandbox", "appcontainer", "--replay", str(replay), "--stats", str(stats),
           "--", *exes]
    subprocess.run(cmd, capture_output=True, check=False)
    me = 1 if flip else 0
    casts = defaultdict(int)
    hits = defaultdict(int)
    dmg = defaultdict(float)
    won = None
    ticks = 0
    with open(replay, encoding="utf-8") as f:
        next(f)
        for line in f:
            r = json.loads(line)
            t = r["type"]
            if t == "CAST_START" and r["skill"] >= 0:
                casts[(r["actor"] == me, r["skill"])] += 1
            elif t == "HIT" and r["skill"] >= 0 and r["actor"] != r["target"]:
                hits[(r["actor"] == me, r["skill"])] += 1
                dmg[(r["actor"] == me, r["skill"])] += r["value"]
            elif t == "REFLECT":
                dmg[(r["actor"] == me, "refl_" + r.get("detail", ""))] += 1
            elif t == "KILL_LAVA":
                dmg[(r["actor"] == me, "lavakill")] += 1
            elif t == "END":
                won = r["actor"] == me
                ticks = r["tick"]
    for p in (replay, stats):
        try:
            p.unlink()
        except OSError:
            pass
    return casts, hits, dmg, won, ticks


def main():
    out, exe, opp, seeds, maps = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5].split(",")
    jobs = [(m, s, fl) for m in maps for s in range(1, seeds + 1) for fl in (0, 1)]
    C, H, D = defaultdict(int), defaultdict(int), defaultdict(float)
    wins = 0
    total_ticks = 0
    with ThreadPoolExecutor(6) as ex:
        res = list(ex.map(lambda j: one(exe, opp, j[0], j[1], j[2]), jobs))
    for casts, hits, dmg, won, ticks in res:
        for k, v in casts.items():
            C[k] += v
        for k, v in hits.items():
            H[k] += v
        for k, v in dmg.items():
            D[k] += v
        wins += 1 if won else 0
        total_ticks += ticks
    lines = [f"games={len(res)} wins={wins} avg_ticks={total_ticks / max(1, len(res)):.0f}"]
    for who, label in ((True, "ME"), (False, "OPP")):
        lines.append(label)
        for s in range(18):
            c, h, d = C[(who, s)], H[(who, s)], D[(who, s)]
            if c or h:
                lines.append(f"  {NAMES[s]:13s} casts={c:4d} hits={h:4d} rate={h / max(1, c):.2f} dmg={d:7.1f}")
        lines.append(f"  lava kills by {label}: {int(D[(who, 'lavakill')])}")
        for key in ("refl_bounced", "refl_absorbed", "refl_wall", "refl_rush"):
            lines.append(f"  {key} by {label}: {int(D[(who, key)])}")
    Path(out).write_text("\n".join(lines), encoding="utf-8")


main()
