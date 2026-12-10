"""Batch duel/FFA tester: runs arena.exe directly and aggregates results."""
import argparse
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

WS = Path(__file__).resolve().parent
ARENA = WS / "arena.exe"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
_SEQ = 0


def run(bots, mode, mapname, seed, env=None, timeout=45):
    global _SEQ
    _SEQ += 1
    out = Path(tempfile.gettempdir()) / f"wl-{os.getpid()}-{_SEQ}-{mapname}-{seed}-{mode}"
    replay = out.with_suffix(".txt")
    stats = out.with_suffix(".json")
    cmd = [str(ARENA), "--mode", str(mode), "--map", str(WS / "maps" / f"{mapname}.txt"),
           "--seed", str(seed), "--sandbox", "none", "--replay", str(replay),
           "--stats", str(stats), "--", *map(str, bots)]
    e = dict(os.environ)
    if env:
        e.update(env)
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, env=e, timeout=timeout)
    except subprocess.TimeoutExpired:
        return None
    if r.returncode or not stats.is_file():
        return None
    with stats.open(encoding="utf-8") as f:
        s = json.load(f)
    for p in (replay, stats):
        try:
            p.unlink()
        except OSError:
            pass
    return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bot")
    ap.add_argument("--opp", nargs="*", default=None)
    ap.add_argument("--seeds", type=int, default=6)
    ap.add_argument("--maps", nargs="*", default=MAPS)
    ap.add_argument("--mode", default="duel", choices=["duel", "ffa", "both"])
    ap.add_argument("--build", default=None)
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()

    bot = Path(a.bot).resolve()
    sparring = [WS / "bots" / "sparring_frost_magma.exe", WS / "bots" / "sparring_shield_barrage.exe"]
    opps = [Path(o).resolve() for o in a.opp] if a.opp else sparring
    env = {"WARLOCK_BUILD": a.build} if a.build else None

    total_w = total_g = 0
    per = {}
    modes = ["duel", "ffa"] if a.mode == "both" else [a.mode]
    for mode in modes:
        m = 0 if mode == "duel" else 1
        for mapname in a.maps:
            for opp in opps:
                w = g = 0
                hp_sum = 0.0
                for seed in range(1, a.seeds + 1):
                    if mode == "duel":
                        bots = [bot, opp]
                    else:
                        bots = [bot, opp, opps[(opps.index(opp) + 1) % len(opps)], sparring[0]]
                        if bots[3] == opp:
                            bots[3] = sparring[1]
                    s = run(bots, m, mapname, seed, env)
                    if s is None:
                        print(f"FAIL {mode} {mapname} seed={seed}", file=sys.stderr)
                        continue
                    g += 1
                    me = next(p for p in s["players"] if p["seat"] == 0)
                    if me["rank"] == 1:
                        w += 1
                    hp_sum += me["hp"]
                per[(mode, mapname, opp.stem)] = (w, g, hp_sum / max(g, 1))
                total_w += w
                total_g += g
                if not a.quiet:
                    print(f"{mode:5s} {mapname:12s} {opp.stem:26s} {w}/{g}  avgHP={hp_sum/max(g,1):.0f}")
    print(f"TOTAL {total_w}/{total_g} = {100.0*total_w/max(total_g,1):.1f}%")


if __name__ == "__main__":
    main()
