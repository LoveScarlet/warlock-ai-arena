"""Parallel build tournament."""
import json
import os
import subprocess
import sys
import itertools
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

W = Path(__file__).resolve().parent
ARENA = W / "arena.exe"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
SPAR1 = W / "bots" / "sparring_frost_magma.exe"
SPAR2 = W / "bots" / "sparring_shield_barrage.exe"
BUILD = W / "build"


def compile_variant(idx, src=W / "submission" / "bot.cpp"):
    out = BUILD / f"v{idx}.exe"
    cmd = ["C:/w64devkit/bin/g++.exe", "-std=c++17", "-O2", "-ffp-contract=off", "-static",
           "-I", str(W), f"-DBUILD_IDX={idx}", str(src), "-o", str(out)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-2000:])
        raise SystemExit(1)
    return out


def one(args):
    bots, mapname, seed, mode, seat, tag = args
    stats = BUILD / "t" / f"q_{tag}.json"
    replay = BUILD / "t" / f"q_{tag}.txt"
    stats.parent.mkdir(parents=True, exist_ok=True)
    cmd = [str(ARENA), "--mode", str(mode), "--map", str(W / "maps" / f"{mapname}.txt"),
           "--seed", str(seed), "--sandbox", "none",
           "--replay", str(replay), "--stats", str(stats), "--"] + [str(b) for b in bots]
    r = subprocess.run(cmd, capture_output=True, text=True)
    try:
        d = json.loads(stats.read_text(encoding="utf-8"))
        stats.unlink(missing_ok=True)
        replay.unlink(missing_ok=True)
    except Exception:
        return None
    me = d["players"][seat]
    return (mapname, me["rank"] == 1, me["rank"], me["hp"], me["damage"], me["lava_damage"], d["ticks"])


def evaluate(idx, exe, seeds, maps=MAPS, workers=8):
    jobs = []
    tag = f"{idx}_{os.getpid()}"
    for mp in maps:
        for s in seeds:
            for seat in (0, 1):
                b = [exe, SPAR1] if seat == 0 else [SPAR1, exe]
                jobs.append((b, mp, s, 0, seat, f"{tag}_{mp}_{s}_{seat}_a"))
                b = [exe, SPAR2] if seat == 0 else [SPAR2, exe]
                jobs.append((b, mp, s, 0, seat, f"{tag}_{mp}_{s}_{seat}_b"))
            # ffa: 4 players, our seat rotates over 0 and 3
            for seat in (0, 2):
                b = [SPAR1, SPAR2, SPAR1, SPAR2]
                b.insert(seat, exe)
                jobs.append((b, mp, s, 1, seat, f"{tag}_{mp}_{s}_{seat}_f"))
    tot = win = 0
    dmg = lava = 0.0
    ticks = 0
    with ThreadPoolExecutor(max_workers=workers) as ex:
        for res in ex.map(one, jobs):
            if res is None:
                print("  fail")
                continue
            tot += 1
            win += 1 if res[1] else 0
            dmg += res[4]
            lava += res[5]
            ticks += res[6]
    return win, tot, dmg / max(1, tot), lava / max(1, tot), ticks / max(1, tot)


if __name__ == "__main__":
    which = [int(x) for x in sys.argv[1:]] or [0]
    if which and which[0] < 0:
        SRC = W / "build" / "snapA.cpp"; which = [-x for x in which]
    seeds = range(1, 3)
    for idx in which:
        exe = compile_variant(idx, SRC if "SRC" in dir() else W / "submission" / "bot.cpp")
        w, t, dmg, lava, tk = evaluate(idx, exe, seeds)
        print(f"build {idx:2d}: {w:3d}/{t:3d} = {100.0*w/max(1,t):5.1f}%   dmg={dmg:5.1f} lava={lava:5.1f} ticks={tk:6.0f}", flush=True)
