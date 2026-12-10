"""Local tournament harness for the warlock arena."""
import json
import os
import subprocess
import sys
from pathlib import Path

W = Path(__file__).resolve().parent
ARENA = W / "arena.exe"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
SPAR1 = W / "bots" / "sparring_frost_magma.exe"
SPAR2 = W / "bots" / "sparring_shield_barrage.exe"
TMP = W / "build" / "t"
TMP.mkdir(parents=True, exist_ok=True)


def run(bots, mapname, seed, mode):
    stats = TMP / f"s_{mapname}_{seed}_{mode}_{os.getpid()}.json"
    replay = TMP / f"r_{mapname}_{seed}_{mode}_{os.getpid()}.txt"
    cmd = [str(ARENA), "--mode", str(mode), "--map", str(W / "maps" / f"{mapname}.txt"),
           "--seed", str(seed), "--sandbox", "none",
           "--replay", str(replay), "--stats", str(stats), "--"] + [str(b) for b in bots]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0 or not stats.exists():
        return None
    with stats.open(encoding="utf-8") as f:
        d = json.load(f)
    stats.unlink(missing_ok=True)
    replay.unlink(missing_ok=True)
    return d


def duel(bot, opp, maps=MAPS, seeds=range(1, 5), verbose=False):
    tot = win = 0
    per = {}
    for mp in maps:
        w = n = 0
        for s in seeds:
            for seat in (0, 1):
                bots = [bot, opp] if seat == 0 else [opp, bot]
                d = run(bots, mp, s, 0)
                if d is None:
                    print("  !! run failed", mp, s, seat)
                    continue
                me = d["players"][seat]
                n += 1
                tot += 1
                if me["rank"] == 1:
                    w += 1
                    win += 1
                if verbose:
                    print(f"   {mp} seed={s} seat={seat} rank={me['rank']} hp={me['hp']:.0f} "
                          f"ticks={d['ticks']} dmg={me['damage']:.0f} lava={me['lava_damage']:.0f} "
                          f"fault={me['fault']!r} to={me['timeouts']} bad={me['bad_lines']}")
        per[mp] = (w, n)
    return win, tot, per


def ffa(bot, others, maps=MAPS, seeds=range(1, 5), seat=0):
    tot = win = 0
    per = {}
    for mp in maps:
        w = n = 0
        for s in seeds:
            bots = list(others)
            bots.insert(seat, bot)
            d = run(bots, mp, s, 1)
            if d is None:
                print("  !! run failed", mp, s)
                continue
            me = d["players"][seat]
            n += 1
            tot += 1
            if me["rank"] == 1:
                w += 1
                win += 1
        per[mp] = (w, n)
    return win, tot, per


if __name__ == "__main__":
    args = sys.argv[1:]
    bot = Path(args[0]) if args else W / "build" / "bot0.exe"
    mode = args[1] if len(args) > 1 else "both"
    if mode in ("both", "duel"):
        for name, opp in (("frost_magma", SPAR1), ("shield_barrage", SPAR2)):
            w, t, per = duel(bot, opp, seeds=range(1, 4))
            print(f"DUEL vs {name:14s} {w}/{t} = {100.0*w/max(1,t):.0f}%  " +
                  " ".join(f"{k[:5]}:{v[0]}/{v[1]}" for k, v in per.items()))
    if mode in ("both", "ffa"):
        w, t, per = ffa(bot, [SPAR1, SPAR2, SPAR1], seeds=range(1, 4))
        print(f"FFA  (1v3 sparring)  {w}/{t} = {100.0*w/max(1,t):.0f}%  " +
              " ".join(f"{k[:5]}:{v[0]}/{v[1]}" for k, v in per.items()))
