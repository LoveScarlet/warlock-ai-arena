"""Parallel build tournament (v2)."""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

W = Path(__file__).resolve().parent
ARENA = W / "arena.exe"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
SPAR1 = W / "bots" / "sparring_frost_magma.exe"
SPAR2 = W / "bots" / "sparring_shield_barrage.exe"
BUILD = W / "build"
SRC = Path(sys.argv[1]) if len(sys.argv) > 1 else W / "submission" / "bot.cpp"


def compile_variant(idx):
    out = BUILD / f"v{idx}.exe"
    cmd = ["C:/w64devkit/bin/g++.exe", "-std=c++17", "-O2", "-ffp-contract=off", "-static",
           "-I", str(W), f"-DBUILD_IDX={idx}", str(SRC), "-o", str(out)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-3000:])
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
    subprocess.run(cmd, capture_output=True, text=True)
    try:
        d = json.loads(stats.read_text(encoding="utf-8"))
        stats.unlink(missing_ok=True)
        replay.unlink(missing_ok=True)
    except Exception:
        return None
    me = d["players"][seat]
    return (mapname + ("_ffa" if mode == 1 else "_duel"), me["rank"] == 1, me["damage"], me["lava_damage"], d["ticks"], me["hp"])


def evaluate(idx, exe, seeds, workers=7):
    jobs = []
    tag = f"{idx}_{os.getpid()}"
    for mp in MAPS:
        for s in seeds:
            for seat in (0, 1):
                jobs.append((([exe, SPAR1] if seat == 0 else [SPAR1, exe]), mp, s, 0, seat, f"{tag}_{mp}_{s}_{seat}_a"))
                jobs.append((([exe, SPAR2] if seat == 0 else [SPAR2, exe]), mp, s, 0, seat, f"{tag}_{mp}_{s}_{seat}_b"))
            for seat in (0, 2):
                b = [SPAR1, SPAR2, SPAR1]
                b.insert(seat, exe)
                jobs.append((b, mp, s, 1, seat, f"{tag}_{mp}_{s}_{seat}_f"))
    tot = win = 0
    dmg = lava = 0.0
    ticks = hp = 0
    per = {}
    with ThreadPoolExecutor(max_workers=workers) as ex:
        for res in ex.map(one, jobs):
            if res is None:
                continue
            tot += 1
            win += 1 if res[1] else 0
            dmg += res[2]
            lava += res[3]
            ticks += res[4]
            hp += res[5]
            per.setdefault(res[0], [0, 0])
            per[res[0]][1] += 1
            per[res[0]][0] += 1 if res[1] else 0
    return win, tot, dmg / max(1, tot), lava / max(1, tot), ticks / max(1, tot), per


if __name__ == "__main__":
    seeds = range(1, 3)
    for idx in [int(x) for x in sys.argv[2:]]:
        exe = compile_variant(idx)
        w, t, dmg, lava, tk, per = evaluate(idx, exe, seeds)
        print(f"build {idx:2d}: {w:3d}/{t:3d} = {100.0*w/max(1,t):5.1f}%  dmg={dmg:5.1f} lava={lava:5.1f} "
              f"ticks={tk:5.0f} | " + " ".join(f"{k[:5]}:{v[0]}/{v[1]}" for k, v in per.items()), flush=True)
